#include "render/shadows.h"
#include "rlgl.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// The lighting engine is deliberately self contained: three small GLSL
// programs (sun depth, radial point-light depth, forward lit) and a handful of
// render targets. Everything the game needs is uploaded once per frame through
// Shadow_ApplyLit, so gameplay code never has to know what a shadow map is.
//
// Coordinate conventions
// ----------------------
//   raylib/rlgl uploads vertex positions already transformed to world space
//   (the CPU batch applies the modelview), so both depth programs and the lit
//   shader can use `vertexPosition` directly as a world position.
//
//   Sun depth is stored as 1 - z_ndc packed into RGB. Larger = closer to the
//   sun. The lit shader reconstructs the same value and compares against it.
//
//   Point depth is stored as radial distance / lampFar packed into RGB. That
//   makes all six cube faces comparable without any face-axis reconstruction,
//   keeps bias in metres, and lets the static and dynamic atlases share one
//   sampler. Black (0.0) means "nothing here" and is treated as fully lit.

#if SHADOW_MAX_LIGHTS != 24
#error "kLitFS hard-codes SL_MAX_LIGHTS 24; keep SHADOW_MAX_LIGHTS in sync"
#endif

// ---------------------------------------------------------------------------
// Shaders
// ---------------------------------------------------------------------------

static const char* kSunVS =
"#version 330\n"
"layout(location = 0) in vec3 vertexPosition;\n"
"uniform mat4 mvp;\n"
"void main() { gl_Position = mvp*vec4(vertexPosition, 1.0); }\n";

// S = 1 - z01 packed across RGB with ALPHA = 1.0. The alpha MUST be 1.0: rlgl
// enables GL_BLEND globally, and packFloat's low-byte alpha would otherwise
// make every depth write alpha-blend with the background, silently destroying
// the packed value (map reads garbage -> everything "lit").
static const char* kSunFS =
"#version 330\n"
"vec4 packFloat(float v) {\n"
"  vec4 enc = vec4(1.0, 255.0, 65025.0, 16581375.0)*v;\n"
"  enc = fract(enc);\n"
"  enc -= enc.yzww*vec4(1.0/255.0, 1.0/255.0, 1.0/255.0, 0.0);\n"
"  return enc;\n"
"}\n"
"void main() { gl_FragColor = vec4(packFloat(1.0 - gl_FragCoord.z).rgb, 1.0); }\n";

static const char* kCubeVS =
"#version 330\n"
"layout(location = 0) in vec3 vertexPosition;\n"
"uniform mat4 mvp;\n"
"uniform vec3 lightPos;\n"
"out vec3 vWorld;\n"
"void main() {\n"
"  vWorld = vertexPosition;\n"
"  gl_Position = mvp*vec4(vertexPosition, 1.0);\n"
"}\n";

// Radial distance, not clip depth. Every face of every lamp uses the same
// [0, far] range, so the lit shader can compare dist/lampFar directly.
static const char* kCubeFS =
"#version 330\n"
"in vec3 vWorld;\n"
"uniform vec3 lightPos;\n"
"uniform float nearP;\n"
"uniform float farP;\n"
"vec4 packFloat(float v) {\n"
"  vec4 enc = vec4(1.0, 255.0, 65025.0, 16581375.0)*v;\n"
"  enc = fract(enc);\n"
"  enc -= enc.yzww*vec4(1.0/255.0, 1.0/255.0, 1.0/255.0, 0.0);\n"
"  return enc;\n"
"}\n"
"void main() {\n"
"  float d = length(vWorld - lightPos);\n"
"  float n = clamp((d - nearP)/max(farP - nearP, 0.001), 0.0015, 1.0);\n"
"  gl_FragColor = vec4(packFloat(n).rgb, 1.0);\n"
"}\n";

static const char* kLitVS =
"#version 330\n"
"layout(location = 0) in vec3 vertexPosition;\n"
"layout(location = 1) in vec2 vertexTexCoord;\n"
"layout(location = 2) in vec3 vertexNormal;\n"
"layout(location = 3) in vec4 vertexColor;\n"
"uniform mat4 mvp;\n"
"uniform mat4 lightVP;\n"
"uniform float normOffset;\n"
"out vec3 vNormal;\n"
"out vec4 vColor;\n"
"out vec4 vLightClip;\n"
"out vec3 vWorldPos;\n"
"void main() {\n"
"  vec3 N = normalize(vertexNormal);\n"
"  vNormal = N;\n"
"  vColor = vertexColor;\n"
"  vWorldPos = vertexPosition;\n"
"  vLightClip = lightVP*vec4(vertexPosition + N*normOffset, 1.0);\n"
"  gl_Position = mvp*vec4(vertexPosition, 1.0);\n"
"}\n";

static const char* kLitFS =
"#version 330\n"
"#define SL_MAX_LIGHTS 24\n"
"in vec3 vNormal;\n"
"in vec4 vColor;\n"
"in vec4 vLightClip;\n"
"in vec3 vWorldPos;\n"
"uniform vec3 sunDir;\n"
"uniform vec3 sunColor;\n"
"uniform vec3 ambientSky;\n"
"uniform vec3 ambientGround;\n"
"uniform vec3 camPos;\n"
"uniform sampler2D shadowMap;\n"
"uniform float shadowOn;\n"
"uniform vec2 texelSize;\n"
"uniform float bias;\n"
"uniform int softShadows;\n"
"uniform float penK;\n"
"uniform float penMax;\n"
"uniform float blkStride;\n"
"uniform float fogOn;\n"
"uniform vec3 fogColor;\n"
"uniform float fogStart;\n"
"uniform float fogRange;\n"
"uniform float fogMax;\n"
"uniform int lightCount;\n"
"uniform vec3 lightPos[SL_MAX_LIGHTS];\n"
"uniform vec3 lightColor[SL_MAX_LIGHTS];\n"
"uniform float lightRadius[SL_MAX_LIGHTS];\n"
"uniform sampler2D lampAtlas;\n"
"uniform int lampMap[SL_MAX_LIGHTS];\n"
"uniform vec2 lampTiles;\n"
"uniform float lampNear;\n"
"uniform float lampFar;\n"
"uniform sampler2D lampDyn;\n"
"uniform int lampDynSlot[SL_MAX_LIGHTS];\n"
"uniform vec2 lampDynTiles;\n"
"uniform float specK;\n"
"uniform float roughness;\n"
"uniform float sat;\n"
"uniform float contrast;\n"
"uniform float exposure;\n"
"out vec4 fragColor;\n"
"float saturate(float x) { return clamp(x, 0.0, 1.0); }\n"
"float hash21(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233)))*43758.5453); }\n"
"float unpackFloat(vec4 c) {\n"
"  return dot(c, vec4(1.0, 1.0/255.0, 1.0/65025.0, 1.0/16581375.0));\n"
"}\n"
"float shadowTap(vec2 uv, float sCur, float b) {\n"
"  if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) return 1.0;\n"
"  float sMap = unpackFloat(texture(shadowMap, uv));\n"
"  return step(sMap - b, sCur);\n"
"}\n"
"float pcf9(vec2 uv, float sCur, float b) {\n"
"  float sum = 0.0;\n"
"  for (int y = -1; y <= 1; y++)\n"
"    for (int x = -1; x <= 1; x++)\n"
"      sum += shadowTap(uv + vec2(float(x), float(y))*texelSize, sCur, b);\n"
"  return sum/9.0;\n"
"}\n"
"float pcf25(vec2 uv, float sCur, float pen, float b) {\n"
"  float ang = hash21(gl_FragCoord.xy)*6.2831853;\n"
"  vec2 cr = vec2(cos(ang), sin(ang));\n"
"  mat2 rot = mat2(cr.x, cr.y, -cr.y, cr.x);\n"
"  float sum = 0.0;\n"
"  for (int y = -2; y <= 2; y++)\n"
"    for (int x = -2; x <= 2; x++) {\n"
"      vec2 o = rot*vec2(float(x), float(y))*texelSize*pen;\n"
"      sum += shadowTap(uv + o, sCur, b);\n"
"    }\n"
"  return sum*0.04;\n"
"}\n"
"float sunPCSS(vec2 uv, float sCur, float b) {\n"
"  float c = shadowTap(uv, sCur, b);\n"
"  float q = shadowTap(uv + vec2(2.5, 0.0)*texelSize, sCur, b)\n"
"          + shadowTap(uv - vec2(2.5, 0.0)*texelSize, sCur, b)\n"
"          + shadowTap(uv + vec2(0.0, 2.5)*texelSize, sCur, b)\n"
"          + shadowTap(uv - vec2(0.0, 2.5)*texelSize, sCur, b);\n"
"  if (c + q >= 4.999) return 1.0;\n"
"  float blk = 0.0, cnt = 0.0;\n"
"  float ang = hash21(gl_FragCoord.xy + 17.0)*6.2831853;\n"
"  vec2 cr = vec2(cos(ang), sin(ang));\n"
"  mat2 rot = mat2(cr.x, cr.y, -cr.y, cr.x);\n"
"  for (int y = -2; y <= 2; y++)\n"
"    for (int x = -2; x <= 2; x++) {\n"
"      vec2 o = rot*vec2(float(x), float(y))*texelSize*blkStride;\n"
"      float sMap = unpackFloat(texture(shadowMap, uv + o));\n"
"      if (sMap > sCur + b) { blk += sMap - sCur; cnt += 1.0; }\n"
"    }\n"
"  if (cnt < 0.5) return 1.0;\n"
"  float pen = clamp((blk/cnt)*penK, 1.0, penMax);\n"
"  return pcf25(uv, sCur, pen, b);\n"
"}\n"
"float ggxD(float NoH, float a2) {\n"
"  float d = NoH*NoH*(a2 - 1.0) + 1.0;\n"
"  return a2/(3.14159265*d*d + 0.00001);\n"
"}\n"
"float smithG(float NoV, float NoL, float k) {\n"
"  float gv = NoV/(NoV*(1.0 - k) + k);\n"
"  float gl = NoL/(NoL*(1.0 - k) + k);\n"
"  return gv*gl;\n"
"}\n"
"vec3 fresnel(float u) {\n"
"  return vec3(0.04) + vec3(0.96)*pow(1.0 - u, 5.0);\n"
"}\n"
"// One six-face atlas lookup. tileBase is lamp*6; tileRes is the per-face\n"
"// resolution (256 static, 128 dynamic). Four rotated taps give a soft edge\n"
"// without the cost of a full 5x5 kernel; the static and dynamic results are\n"
"// combined with min() by the caller.\n"
"float pointShadow(sampler2D atlas, vec2 tiles, float tileBase, float tileRes,\n"
"                  vec3 worldPos, vec3 lpos, vec3 N) {\n"
"  vec3 dv = worldPos - lpos;\n"
"  float dist = length(dv);\n"
"  if (dist >= lampFar - 0.05) return 1.0;\n"
"  vec3 dir = dv/max(dist, 1e-4);\n"
"  float ax = abs(dir.x), ay = abs(dir.y), az = abs(dir.z);\n"
"  vec2 cuv; float face;\n"
"  if (ax >= ay && ax >= az) {\n"
"    face = dir.x > 0.0 ? 0.0 : 1.0;\n"
"    cuv = dir.x > 0.0 ? vec2(-dir.z, -dir.y)/ax : vec2(dir.z, -dir.y)/ax;\n"
"  } else if (ay >= az) {\n"
"    face = dir.y > 0.0 ? 2.0 : 3.0;\n"
"    cuv = dir.y > 0.0 ? vec2(dir.x, dir.z)/ay : vec2(dir.x, -dir.z)/ay;\n"
"  } else {\n"
"    face = dir.z > 0.0 ? 4.0 : 5.0;\n"
"    cuv = dir.z > 0.0 ? vec2(dir.x, -dir.y)/az : vec2(-dir.x, -dir.y)/az;\n"
"  }\n"
"  float ti = tileBase + face;\n"
"  vec2 tile = vec2(mod(ti, tiles.x), floor(ti/tiles.x));\n"
"  float edge = 1.5/tileRes;\n"
"  vec2 uv0 = clamp(cuv*0.5 + 0.5, vec2(edge), vec2(1.0 - edge));\n"
"  float sCur = clamp(dist/lampFar, 0.0, 1.0);\n"
"  float ndl = max(dot(N, -dir), 0.0);\n"
"  float b = 0.0032 + 0.0090*(1.0 - ndl);\n"
"  float ang = hash21(gl_FragCoord.xy + tileBase*3.7)*6.2831853;\n"
"  vec2 rr = vec2(cos(ang), sin(ang))*(1.15/tileRes);\n"
"  vec2 o1 = rr;\n"
"  vec2 o2 = vec2(-rr.y, rr.x);\n"
"  vec2 a = clamp(uv0 + o1, vec2(edge), vec2(1.0 - edge));\n"
"  vec2 b2 = clamp(uv0 - o1, vec2(edge), vec2(1.0 - edge));\n"
"  vec2 c = clamp(uv0 + o2, vec2(edge), vec2(1.0 - edge));\n"
"  vec2 d = clamp(uv0 - o2, vec2(edge), vec2(1.0 - edge));\n"
"  float sum = 0.0;\n"
"  sum += step(unpackFloat(texture(atlas, (tile + a)/tiles)) - b, sCur);\n"
"  sum += step(unpackFloat(texture(atlas, (tile + b2)/tiles)) - b, sCur);\n"
"  sum += step(unpackFloat(texture(atlas, (tile + c)/tiles)) - b, sCur);\n"
"  sum += step(unpackFloat(texture(atlas, (tile + d)/tiles)) - b, sCur);\n"
"  return sum*0.25;\n"
"}\n"
"void main() {\n"
"  vec3 N = normalize(vNormal);\n"
"  vec3 albedo = vColor.rgb;\n"
"  float ndlSun = max(dot(N, sunDir), 0.0);\n"
"  float sh = 1.0;\n"
"  if (shadowOn > 0.5 && vLightClip.w > 0.0) {\n"
"    vec3 ndc = vLightClip.xyz/max(vLightClip.w, 1e-5);\n"
"    vec2 uv = ndc.xy*0.5 + 0.5;\n"
"    float sCur = 1.0 - (ndc.z*0.5 + 0.5);\n"
"    if (ndc.z <= 1.0 && uv.x >= 0.0 && uv.x <= 1.0 && uv.y >= 0.0 && uv.y <= 1.0) {\n"
"      float b = bias*(1.0 + 3.0*(1.0 - ndlSun));\n"
"      sh = (softShadows == 1) ? sunPCSS(uv, sCur, b) : pcf9(uv, sCur, b);\n"
"      float fade = smoothstep(0.0, 0.065, uv.x)*(1.0 - smoothstep(0.935, 1.0, uv.x))\n"
"                 * smoothstep(0.0, 0.065, uv.y)*(1.0 - smoothstep(0.935, 1.0, uv.y));\n"
"      sh = mix(1.0, sh, fade);\n"
"    }\n"
"  }\n"
"  vec3 amb = mix(ambientGround, ambientSky, saturate(N.y*0.5 + 0.5));\n"
"  float wallness = 1.0 - abs(N.y);\n"
"  float baseAO = 1.0 - smoothstep(0.0, 1.9, vWorldPos.y);\n"
"  amb *= 1.0 - 0.22*wallness*baseAO;\n"
"  amb *= mix(0.70, 1.0, saturate(N.y*1.3 + 0.55));\n"
"  vec3 col = albedo*(amb + sunColor*ndlSun*sh);\n"
"  vec3 V = normalize(camPos - vWorldPos);\n"
"  float NoV = max(dot(N, V), 0.001);\n"
"  float a = max(roughness*roughness, 0.015);\n"
"  float a2 = a*a;\n"
"  float ks = a*0.5;\n"
"  if (ndlSun > 0.001 && sh > 0.001) {\n"
"    vec3 H = normalize(V + sunDir);\n"
"    float NoH = max(dot(N, H), 0.0);\n"
"    float VoH = max(dot(V, H), 0.0);\n"
"    float G = smithG(NoV, ndlSun, ks);\n"
"    float sp = ggxD(NoH, a2)*G/(4.0*NoV + 0.0001);\n"
"    col += sunColor*specK*sp*fresnel(VoH)*sh;\n"
"  }\n"
"  for (int i = 0; i < SL_MAX_LIGHTS; i++) {\n"
"    if (i >= lightCount) break;\n"
"    vec3 dv = lightPos[i] - vWorldPos;\n"
"    float d2 = dot(dv, dv);\n"
"    float r = lightRadius[i];\n"
"    if (d2 >= r*r) continue;\n"
"    float d = sqrt(d2);\n"
"    vec3 L = dv/max(d, 1e-4);\n"
"    float window = 1.0 - d2/(r*r);\n"
"    window *= window;\n"
"    float att = window/(1.0 + 0.45*d2);\n"
"    float ndl = max(dot(N, L), 0.0);\n"
"    float lsh = 1.0;\n"
"    int li = lampMap[i];\n"
"    int ds = lampDynSlot[i];\n"
"    if (li >= 0) lsh = pointShadow(lampAtlas, lampTiles, float(li)*6.0, 256.0,\n"
"                                   vWorldPos, lightPos[i], N);\n"
"    if (ds >= 0) lsh = min(lsh, pointShadow(lampDyn, lampDynTiles, float(ds)*6.0, 128.0,\n"
"                                            vWorldPos, lightPos[i], N));\n"
"    vec3 radiance = lightColor[i]*att*lsh;\n"
"    col += albedo*radiance*(0.14 + 0.86*ndl);\n"
"    vec3 H = normalize(V + L);\n"
"    float NoH = max(dot(N, H), 0.0);\n"
"    float VoH = max(dot(V, H), 0.0);\n"
"    float G = smithG(NoV, max(ndl, 0.02), ks);\n"
"    float sp = ggxD(NoH, a2)*G/(4.0*NoV + 0.0001);\n"
"    col += radiance*sp*fresnel(VoH)*0.60;\n"
"  }\n"
"  vec3 vd = vWorldPos - camPos;\n"
"  float camDist = length(vd);\n"
"  vec3 vdir = vd/max(camDist, 1e-4);\n"
"  float ff = clamp((camDist - fogStart)/max(fogRange, 0.001), 0.0, 1.0)*fogMax;\n"
"  float hf = exp(-max(vWorldPos.y, 0.0)*0.13)*(1.0 - exp(-camDist*0.025))*0.10;\n"
"  ff = clamp(ff + hf, 0.0, 1.0)*fogOn;\n"
"  float sunAmt = pow(max(dot(vdir, sunDir), 0.0), 6.0);\n"
"  vec3 fogCol = mix(fogColor, vec3(1.0, 0.82, 0.62), sunAmt*0.45);\n"
"  col = mix(col, fogCol, ff);\n"
"  col = max(col, vec3(0.0))*exposure;\n"
"  col = (col*(2.51*col + 0.03))/(col*(2.43*col + 0.59) + 0.14);\n"
"  col = clamp(col, 0.0, 1.0);\n"
"  float lum = dot(col, vec3(0.299, 0.587, 0.114));\n"
"  col = mix(vec3(lum), col, sat);\n"
"  col = (col - 0.5)*contrast + 0.5;\n"
"  col = pow(max(col, vec3(0.0)), vec3(0.94));\n"
"  float dith = hash21(gl_FragCoord.xy) - 0.5;\n"
"  col += dith*(1.0/255.0);\n"
"  fragColor = vec4(clamp(col, 0.0, 1.0), vColor.a);\n"
"}\n";

// ---------------------------------------------------------------------------
// Program helpers
// ---------------------------------------------------------------------------

static void FillLocs(int* dst, unsigned int prog,
                     const char* mvpName, const char* viewName,
                     const char* projName, const char* modelName,
                     const char* normalName) {
    // CRITICAL: start with everything -1 (glUniform* on location -1 is a
    // guaranteed silent no-op). DO NOT copy the default program's locations
    // here: rlDrawRenderBatch force-uploads glUniform4f(COLOR_DIFFUSE) and
    // glUniform1i(MAP_DIFFUSE) UNGUARDED on every flush, and a copied-in
    // default location is meaningless in this program - it lands on an
    // unrelated uniform (they sit inside our lightVP matrix / samplers)
    // and silently corrupts it mid-frame. Only the batch attributes and the
    // MVP uniform must stay live; the guarded matrix slots stay -1.
    for (int i = 0; i < 32; i++) dst[i] = -1;
    dst[RL_SHADER_LOC_VERTEX_POSITION] = 0;
    dst[RL_SHADER_LOC_VERTEX_TEXCOORD01] = 1;
    dst[RL_SHADER_LOC_VERTEX_NORMAL] = 2;
    dst[RL_SHADER_LOC_VERTEX_COLOR] = 3;
    dst[RL_SHADER_LOC_MATRIX_MVP] = rlGetLocationUniform(prog, mvpName);
    dst[RL_SHADER_LOC_MATRIX_VIEW] = viewName ? rlGetLocationUniform(prog, viewName) : -1;
    dst[RL_SHADER_LOC_MATRIX_PROJECTION] = projName ? rlGetLocationUniform(prog, projName) : -1;
    dst[RL_SHADER_LOC_MATRIX_MODEL] = modelName ? rlGetLocationUniform(prog, modelName) : -1;
    dst[RL_SHADER_LOC_MATRIX_NORMAL] = normalName ? rlGetLocationUniform(prog, normalName) : -1;
}

// Build a texel-snapped light view for the current focus point.
static void BuildLightMatrices(ShadowMap* s, Vector3 focus) {
    Vector3 z = s->sunDir;
    Vector3 upHint = (fabsf(z.y) > 0.95f) ? (Vector3){ 0, 0, 1 } : (Vector3){ 0, 1, 0 };
    Vector3 x = Vector3Normalize(Vector3CrossProduct(upHint, z));
    Vector3 y = Vector3CrossProduct(z, x);

    // snap the focus to the shadow texel grid along the light's x/y so
    // moving receivers do not crawl across texel boundaries (edge shimmer)
    float texel = (2.0f*s->halfSize)/(float)s->mapSize;
    float lx = Vector3DotProduct(x, focus);
    float ly = Vector3DotProduct(y, focus);
    lx = floorf(lx/texel)*texel + texel*0.5f;
    ly = floorf(ly/texel)*texel + texel*0.5f;

    float D = s->halfSize*2.0f + 60.0f;      // eye distance along the sun
    float lz = Vector3DotProduct(z, focus);
    Vector3 eye = Vector3Add(Vector3Add(Vector3Scale(x, lx), Vector3Scale(y, ly)),
                             Vector3Scale(z, lz + D));

    Matrix view = { 0 };
    view.m0 = x.x; view.m1 = y.x; view.m2 = z.x; view.m3 = 0;
    view.m4 = x.y; view.m5 = y.y; view.m6 = z.y; view.m7 = 0;
    view.m8 = x.z; view.m9 = y.z; view.m10 = z.z; view.m11 = 0;
    view.m12 = -Vector3DotProduct(x, eye);
    view.m13 = -Vector3DotProduct(y, eye);
    view.m14 = -Vector3DotProduct(z, eye);
    view.m15 = 1.0f;

    float h = s->halfSize;
    float margin = h*2.0f + 20.0f;
    s->lightView = view;
    s->lightProj = MatrixOrtho(-h, h, -h, h, D - margin, D + margin);
    // rlgl convention: MVP = modelview * projection
    s->lightVP = MatrixMultiply(s->lightView, s->lightProj);
}

static void SetQualityUniforms(ShadowMap* s) {
    rlDrawRenderBatchActive();
    rlEnableShader(s->litProg);
    float texel[2] = { 1.0f/(float)s->mapSize, 1.0f/(float)s->mapSize };
    int soft = (s->quality >= SHADOW_QUAL_HIGH) ? 1 : 0;
    float penK = 260.0f, penMax = 6.0f, blkStride = 2.0f;
    if (s->quality == SHADOW_QUAL_ULTRA) { penK = 520.0f; penMax = 10.0f; blkStride = 3.0f; }
    if (s->locTexel >= 0) rlSetUniform(s->locTexel, texel, RL_SHADER_UNIFORM_VEC2, 1);
    if (s->locSoft >= 0) rlSetUniform(s->locSoft, &soft, RL_SHADER_UNIFORM_INT, 1);
    if (s->locPenK >= 0) rlSetUniform(s->locPenK, &penK, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locPenMax >= 0) rlSetUniform(s->locPenMax, &penMax, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locBlkStride >= 0) rlSetUniform(s->locBlkStride, &blkStride, RL_SHADER_UNIFORM_FLOAT, 1);
    rlDisableShader();
    rlSetShader(rlGetShaderIdDefault(), rlGetShaderLocsDefault());
}

// Array uniforms are queried as "name" on most drivers, but GLSL only
// guarantees the "name[0]" spelling. Try both so a strict driver cannot leave
// every light slot at location -1 (which silently disables lamp lighting).
static int GetArrayLoc(unsigned int prog, const char* name) {
    int loc = rlGetLocationUniform(prog, name);
    if (loc < 0) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%s[0]", name);
        loc = rlGetLocationUniform(prog, buf);
    }
    return loc;
}

// Load a cube depth program's constant uniforms. The program must be active.
static void SetCubeUniforms(ShadowMap* s, Vector3 eye) {
    if (s->locCubeNear >= 0) rlSetUniform(s->locCubeNear, &s->lampNear, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locCubeFar >= 0) rlSetUniform(s->locCubeFar, &s->lampFar, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locCubeLightPos >= 0) rlSetUniform(s->locCubeLightPos, &eye, RL_SHADER_UNIFORM_VEC3, 1);
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void Shadow_Init(ShadowMap* s) {
    memset(s, 0, sizeof(*s));
    s->enabled = true;
    s->fogEnabled = true;
    s->fogColor = (Vector3){ 0.765f, 0.843f, 0.910f };
    s->fogStart = 42.0f;
    s->fogRange = 65.0f;
    s->fogMax = 0.78f;
    s->quality = SHADOW_QUAL_ULTRA;
    s->halfSize = 52.0f;
    s->focusDist = 17.0f;
    s->worldLimit = 50.0f;
    s->lampNear = 0.16f;
    s->lampFar = 28.0f;
    // Three-quarter key light from the south-west. The classic spawn faces
    // north, so the old north-east sun backlit every wall in view and cast
    // its shadows away from the camera. This angle lights the road-facing
    // walls and throws readable shadows across the street.
    s->sunDir = Vector3Normalize((Vector3){ -90.0f, 70.0f, 90.0f });

    s->depthProg = rlLoadShaderProgram(kSunVS, kSunFS);
    s->cubeProg = rlLoadShaderProgram(kCubeVS, kCubeFS);
    s->litProg = rlLoadShaderProgram(kLitVS, kLitFS);
    if (s->depthProg == 0 || s->litProg == 0) {
        TraceLog(LOG_WARNING, "Shadow programs failed to compile; shadows disabled");
        s->available = false;
        s->enabled = false;
        return;
    }
    if (s->cubeProg == 0) {
        TraceLog(LOG_WARNING, "Point-light cube program failed to compile; lamp shadows disabled");
        s->lampShadows = false;
    }
    s->available = true;

    FillLocs(s->depthLocs, s->depthProg, "mvp", NULL, NULL, NULL, NULL);
    FillLocs(s->cubeLocs, s->cubeProg, "mvp", NULL, NULL, NULL, NULL);
    FillLocs(s->litLocs, s->litProg, "mvp", NULL, NULL, NULL, NULL);

    s->locLightVP = rlGetLocationUniform(s->litProg, "lightVP");
    s->locSunDir = rlGetLocationUniform(s->litProg, "sunDir");
    s->locSunColor = rlGetLocationUniform(s->litProg, "sunColor");
    s->locAmbSky = rlGetLocationUniform(s->litProg, "ambientSky");
    s->locAmbGnd = rlGetLocationUniform(s->litProg, "ambientGround");
    s->locCamPos = rlGetLocationUniform(s->litProg, "camPos");
    s->locShadowMap = rlGetLocationUniform(s->litProg, "shadowMap");
    s->locShadowOn = rlGetLocationUniform(s->litProg, "shadowOn");
    s->locTexel = rlGetLocationUniform(s->litProg, "texelSize");
    s->locBias = rlGetLocationUniform(s->litProg, "bias");
    s->locNormOff = rlGetLocationUniform(s->litProg, "normOffset");
    s->locSoft = rlGetLocationUniform(s->litProg, "softShadows");
    s->locFogOn = rlGetLocationUniform(s->litProg, "fogOn");
    s->locFogColor = rlGetLocationUniform(s->litProg, "fogColor");
    s->locFogStart = rlGetLocationUniform(s->litProg, "fogStart");
    s->locFogRange = rlGetLocationUniform(s->litProg, "fogRange");
    s->locFogMax = rlGetLocationUniform(s->litProg, "fogMax");
    s->locLightCount = rlGetLocationUniform(s->litProg, "lightCount");
    s->locLightPos = GetArrayLoc(s->litProg, "lightPos");
    s->locLightColor = GetArrayLoc(s->litProg, "lightColor");
    s->locLightRadius = GetArrayLoc(s->litProg, "lightRadius");
    s->locSpecK = rlGetLocationUniform(s->litProg, "specK");
    s->locRough = rlGetLocationUniform(s->litProg, "roughness");
    s->locSat = rlGetLocationUniform(s->litProg, "sat");
    s->locCon = rlGetLocationUniform(s->litProg, "contrast");
    s->locExposure = rlGetLocationUniform(s->litProg, "exposure");
    s->locLampAtlas = rlGetLocationUniform(s->litProg, "lampAtlas");
    s->locLampMap = GetArrayLoc(s->litProg, "lampMap");
    s->locLampTiles = rlGetLocationUniform(s->litProg, "lampTiles");
    s->locLampNear = rlGetLocationUniform(s->litProg, "lampNear");
    s->locLampFar = rlGetLocationUniform(s->litProg, "lampFar");
    s->locPenK = rlGetLocationUniform(s->litProg, "penK");
    s->locPenMax = rlGetLocationUniform(s->litProg, "penMax");
    s->locBlkStride = rlGetLocationUniform(s->litProg, "blkStride");
    s->locLampDynTex = rlGetLocationUniform(s->litProg, "lampDyn");
    s->locLampDynTiles = rlGetLocationUniform(s->litProg, "lampDynTiles");
    s->locLampDynSlot = GetArrayLoc(s->litProg, "lampDynSlot");

    if (s->cubeProg) {
        s->locCubeNear = rlGetLocationUniform(s->cubeProg, "nearP");
        s->locCubeFar = rlGetLocationUniform(s->cubeProg, "farP");
        s->locCubeLightPos = rlGetLocationUniform(s->cubeProg, "lightPos");
    }

    // per-frame actor atlas: SHADOW_DYN_LAMPS lamps x 6 faces, 3 tiles/row
    s->lampDynRT = LoadRenderTexture(SHADOW_DYN_TILE*3,
                                     SHADOW_DYN_TILE*2*SHADOW_DYN_LAMPS);
    if (s->lampDynRT.id) {
        SetTextureFilter(s->lampDynRT.texture, TEXTURE_FILTER_POINT);
        rlTextureParameters(s->lampDynRT.texture.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
        rlTextureParameters(s->lampDynRT.texture.id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
    }
    s->lampDynReady = false;

    // static uniforms (bound once; program must be active for upload)
    rlDrawRenderBatchActive();
    rlEnableShader(s->litProg);
    Vector3 sun = s->sunDir;
    // Warm key light against a cool sky bounce. The sun/ambient ratio is what
    // gives the blocky world readable shadows: shadowed concrete keeps its
    // blue-grey bounce, sunlit faces clip toward warm white without washing
    // the entire frame out.
    Vector3 sunCol = { 1.16f, 1.03f, 0.84f };
    Vector3 ambSky = { 0.36f, 0.43f, 0.55f };
    Vector3 ambGnd = { 0.27f, 0.24f, 0.21f };
    Vector3 fogCol = s->fogColor;
    float bias = 0.00030f;
    float normOff = 0.035f;
    float fogStart = s->fogStart, fogRange = s->fogRange, fogMax = s->fogMax;
    float specK = 0.26f, rough = 0.42f, sat = 1.06f, con = 1.08f, exposure = 1.03f;
    if (s->locSunDir >= 0) rlSetUniform(s->locSunDir, &sun, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locSunColor >= 0) rlSetUniform(s->locSunColor, &sunCol, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locAmbSky >= 0) rlSetUniform(s->locAmbSky, &ambSky, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locAmbGnd >= 0) rlSetUniform(s->locAmbGnd, &ambGnd, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locFogColor >= 0) rlSetUniform(s->locFogColor, &fogCol, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locBias >= 0) rlSetUniform(s->locBias, &bias, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locNormOff >= 0) rlSetUniform(s->locNormOff, &normOff, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locFogStart >= 0) rlSetUniform(s->locFogStart, &fogStart, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locFogRange >= 0) rlSetUniform(s->locFogRange, &fogRange, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locFogMax >= 0) rlSetUniform(s->locFogMax, &fogMax, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locSpecK >= 0) rlSetUniform(s->locSpecK, &specK, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locRough >= 0) rlSetUniform(s->locRough, &rough, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locSat >= 0) rlSetUniform(s->locSat, &sat, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locCon >= 0) rlSetUniform(s->locCon, &con, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locExposure >= 0) rlSetUniform(s->locExposure, &exposure, RL_SHADER_UNIFORM_FLOAT, 1);
    rlDisableShader();
    rlSetShader(rlGetShaderIdDefault(), rlGetShaderLocsDefault());

    if (s->locLightVP < 0 || s->locShadowMap < 0 || s->locLightPos < 0) {
        TraceLog(LOG_WARNING, "Shadow uniforms missing; shadows disabled");
        s->available = false;
        s->enabled = false;
        return;
    }

    Shadow_SetQuality(s, SHADOW_QUAL_ULTRA);
    BuildLightMatrices(s, (Vector3){ 0, 1, 0 });
}

int Shadow_LampDynSlot(const ShadowMap* s, int lampIndex) {
    if (!s->lampDynReady || lampIndex < 0 || lampIndex >= s->lampCount) return -1;
    return lampIndex < SHADOW_DYN_LAMPS ? lampIndex : -1;
}

void Shadow_BakeLamps(ShadowMap* s, const Vector3* lampPos, int count,
                      ShadowCasterFn drawCasters, void* user) {
    if (!s->available || !s->cubeProg || !drawCasters) return;
    if (count > SHADOW_MAX_BAKED_LAMPS) count = SHADOW_MAX_BAKED_LAMPS;
    if (count <= 0) {
        s->lampShadows = false;
        s->lampCount = 0;
        return;
    }

    const int TILE = SHADOW_LAMP_TILE;
    int W = TILE*3;
    int H = TILE*2*count;
    if (s->lampRT.id) UnloadRenderTexture(s->lampRT);
    s->lampRT = LoadRenderTexture(W, H);
    if (s->lampRT.id == 0) {
        TraceLog(LOG_WARNING, "Lamp shadow atlas allocation failed; lamp shadows off");
        s->lampShadows = false;
        return;
    }
    SetTextureFilter(s->lampRT.texture, TEXTURE_FILTER_POINT);
    rlTextureParameters(s->lampRT.texture.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
    rlTextureParameters(s->lampRT.texture.id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);

    s->lampCount = count;
    for (int i = 0; i < count; i++) s->lampPos[i] = lampPos[i];

    Matrix savedProj = rlGetMatrixProjection();
    Matrix savedView = rlGetMatrixModelview();

    rlDrawRenderBatchActive();
    rlEnableDepthTest();
    rlEnableDepthMask();
    rlDisableScissorTest();
    rlSetShader(s->cubeProg, s->cubeLocs);
    rlEnableShader(s->cubeProg);
    SetCubeUniforms(s, (Vector3){ 0, 0, 0 });

    BeginTextureMode(s->lampRT);
    // Clear the whole atlas exactly once. glClear ignores glViewport, so a
    // clear inside the per-face loop would wipe every previously rendered
    // face (the old bake did exactly that and silently kept only the last
    // tile). Distinct faces own distinct pixels, so one clear is enough.
    ClearBackground(BLACK);

    static const Vector3 fdirs[6] = {
        { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }
    };
    static const Vector3 fups[6] = {
        { 0, -1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }, { 0, -1, 0 }, { 0, -1, 0 }
    };
    Matrix proj = MatrixPerspective(90.0*DEG2RAD, 1.0f, s->lampNear, s->lampFar);
    for (int L = 0; L < count; L++) {
        // Flush the previous lamp's last face BEFORE changing lightPos: the
        // cube program reads lightPos at flush time, so updating it first
        // would bake one face per lamp with the next lamp's origin.
        rlDrawRenderBatchActive();
        Vector3 eye = s->lampPos[L];
        SetCubeUniforms(s, eye);
        for (int face = 0; face < 6; face++) {
            // rlgl batches vertices and applies one MVP per flush, so two
            // faces in one batch would replay under the last face's view (the
            // old code did exactly that: only the final tile was valid).
            if (face > 0) rlDrawRenderBatchActive();
            int tile = L*6 + face;
            rlViewport((tile % 3)*TILE, (tile / 3)*TILE, TILE, TILE);
            Matrix view = MatrixLookAt(eye, Vector3Add(eye, fdirs[face]), fups[face]);
            rlSetMatrixProjection(proj);
            rlSetMatrixModelview(view);
            drawCasters(user);
        }
    }
    rlDrawRenderBatchActive(); // flush the last face while its FBO is bound

    rlDisableShader();
    rlSetShader(rlGetShaderIdDefault(), rlGetShaderLocsDefault());
    EndTextureMode();
    rlSetMatrixProjection(savedProj);
    rlSetMatrixModelview(savedView);
    s->lampShadows = true;
    TraceLog(LOG_INFO, "Lamp shadows baked: %d lights, atlas %dx%d", count, W, H);
}

void Shadow_UpdateLampDyn(ShadowMap* s, Vector3 camPos, const Vector3* lampPos,
                          int lampCount, ShadowActorCasterFn drawActors,
                          void* user) {
    (void)camPos;
    s->lampDynReady = false;
    if (!s->available || !s->enabled || !s->lampShadows || !s->cubeProg ||
        !drawActors || s->lampDynRT.id == 0)
        return;

    int n = lampCount < SHADOW_DYN_LAMPS ? lampCount : SHADOW_DYN_LAMPS;
    if (n <= 0) return;

    int T = SHADOW_DYN_TILE;
    Matrix savedProj = rlGetMatrixProjection();
    Matrix savedView = rlGetMatrixModelview();

    rlDrawRenderBatchActive();
    rlEnableDepthTest();
    rlEnableDepthMask();
    rlDisableScissorTest();
    rlSetShader(s->cubeProg, s->cubeLocs);
    rlEnableShader(s->cubeProg);
    SetCubeUniforms(s, (Vector3){ 0, 0, 0 });

    BeginTextureMode(s->lampDynRT);
    ClearBackground(BLACK); // empty depth = lit (same convention as the bake)

    static const Vector3 fdirs[6] = {
        { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }
    };
    static const Vector3 fups[6] = {
        { 0, -1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }, { 0, -1, 0 }, { 0, -1, 0 }
    };
    Matrix proj = MatrixPerspective(90.0*DEG2RAD, 1.0f, s->lampNear, s->lampFar);
    for (int L = 0; L < n; L++) {
        rlDrawRenderBatchActive(); // flush the previous lamp with its own lightPos
        Vector3 eye = lampPos[L];
        SetCubeUniforms(s, eye);
        for (int face = 0; face < 6; face++) {
            if (face > 0) rlDrawRenderBatchActive(); // flush previous face matrix
            int tile = L*6 + face;
            rlViewport((tile % 3)*T, (tile / 3)*T, T, T);
            Matrix view = MatrixLookAt(eye, Vector3Add(eye, fdirs[face]), fups[face]);
            rlSetMatrixProjection(proj);
            rlSetMatrixModelview(view);
            drawActors(user, L, eye);
        }
    }
    rlDrawRenderBatchActive(); // flush the last face while its FBO is bound

    rlDisableShader();
    rlSetShader(rlGetShaderIdDefault(), rlGetShaderLocsDefault());
    EndTextureMode();
    rlSetMatrixProjection(savedProj);
    rlSetMatrixModelview(savedView);
    s->lampDynReady = true;
}

void Shadow_SetFog(ShadowMap* s, float start, float range, float max) {
    if (!s) return;
    if (start < 1.0f) start = 1.0f;
    if (range < 1.0f) range = 1.0f;
    if (max < 0.0f) max = 0.0f;
    if (max > 1.0f) max = 1.0f;
    s->fogStart = start;
    s->fogRange = range;
    s->fogMax = max;
}

void Shadow_SetWorldLimit(ShadowMap* s, float limit) {
    if (!s) return;
    if (limit < 20.0f) limit = 20.0f;
    s->worldLimit = limit;
    // The 256 m city needs a wider box so shadows still cover the street the
    // player is standing in. Classic stays at the tighter, higher-detail box.
    s->halfSize = (limit > 80.0f) ? 64.0f : 52.0f;
    TraceLog(LOG_INFO, "Shadow volume: world %.0f m, half-extent %.0f m",
             limit, s->halfSize);
}

void Shadow_Unload(ShadowMap* s) {
    if (s->depthProg) { rlUnloadShaderProgram(s->depthProg); s->depthProg = 0; }
    if (s->cubeProg) { rlUnloadShaderProgram(s->cubeProg); s->cubeProg = 0; }
    if (s->litProg) { rlUnloadShaderProgram(s->litProg); s->litProg = 0; }
    if (s->rt.id) UnloadRenderTexture(s->rt);
    if (s->lampRT.id) UnloadRenderTexture(s->lampRT);
    if (s->lampDynRT.id) UnloadRenderTexture(s->lampDynRT);
    s->available = false;
    s->enabled = false;
}

void Shadow_SetQuality(ShadowMap* s, int quality) {
    if (!s->available) return;
    if (quality < 0) quality = 0;
    if (quality > 3) quality = 3;
    s->quality = quality;
    s->enabled = (quality > 0);
    if (quality == 0) return;

    int size = 1024;
    if (quality == SHADOW_QUAL_HIGH) size = 2048;
    else if (quality == SHADOW_QUAL_ULTRA) size = 4096;

    if (size != s->mapSize) {
        if (s->rt.id) UnloadRenderTexture(s->rt);
        s->rt = LoadRenderTexture(size, size);
        if (s->rt.id == 0 && size > 1024) { // fall back on allocation failure
            s->rt = LoadRenderTexture(1024, 1024);
            size = 1024;
        }
        if (s->rt.id == 0) {
            TraceLog(LOG_WARNING, "Shadow map allocation failed; shadows disabled");
            s->available = false;
            s->enabled = false;
            return;
        }
        SetTextureFilter(s->rt.texture, TEXTURE_FILTER_POINT);
        rlTextureParameters(s->rt.texture.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
        rlTextureParameters(s->rt.texture.id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
        s->mapSize = size;
    }
    SetQualityUniforms(s);
}

void Shadow_UpdateLight(ShadowMap* s, Vector3 camPos, Vector3 camForward) {
    if (!s->available) return;
    Vector3 f = { camForward.x, 0.0f, camForward.z };
    if (Vector3Length(f) < 0.001f) f = (Vector3){ 0, 0, -1 };
    f = Vector3Normalize(f);
    // Follow the player anywhere on the map. The old +-38 clamp was sized for
    // the 100 m arena and left players on the 256 m city with no shadows at
    // all once they walked past the middle.
    float lim = (s->worldLimit > 1.0f) ? s->worldLimit : 50.0f;
    Vector3 focus = {
        ClampF(camPos.x + f.x*s->focusDist, -lim, lim),
        1.0f,
        ClampF(camPos.z + f.z*s->focusDist, -lim, lim)
    };
    BuildLightMatrices(s, focus);
}

void Shadow_BeginCasterPass(ShadowMap* s) {
    if (!s->available || !s->enabled) return;
    // Save current matrices; they are restored verbatim at End (no stack).
    s->savedProj = rlGetMatrixProjection();
    s->savedView = rlGetMatrixModelview();
    // Hermetic depth state for the map: never inherit test/mask leftovers
    // from the previous frame's transparent draws (rlgl sets GL_LEQUAL in
    // rlglInit and nothing here ever changes the depth function).
    rlDrawRenderBatchActive();
    rlEnableDepthTest();
    rlEnableDepthMask();
    rlDisableScissorTest();
    rlSetShader(s->depthProg, s->depthLocs); // flushes pending draws first
    BeginTextureMode(s->rt);
    ClearBackground(BLACK); // = far depth under our packing convention
    // Light POV set directly: no push/pop, so rlgl's transform flag can
    // never get stuck on (a stuck flag bakes a stale matrix into every
    // later vertex and blanks the world+HUD - see git history).
    rlSetMatrixProjection(s->lightProj);
    rlSetMatrixModelview(s->lightView);
}

void Shadow_EndCasterPass(ShadowMap* s) {
    if (!s->available || !s->enabled) return;
    rlDrawRenderBatchActive();
    rlDisableShader();
    rlSetShader(rlGetShaderIdDefault(), rlGetShaderLocsDefault());
    EndTextureMode();
    rlSetMatrixProjection(s->savedProj);
    rlSetMatrixModelview(s->savedView);
}

void Shadow_ApplyLit(ShadowMap* s, Vector3 camPos, const PointLight* lights, int lightCount) {
    if (!s->available) return;
    rlSetShader(s->litProg, s->litLocs); // flushes pending default draws
    rlEnableShader(s->litProg);
    if (s->locLightVP >= 0) rlSetUniformMatrix(s->locLightVP, s->lightVP);
    float shadowOn = (s->enabled && s->rt.id) ? 1.0f : 0.0f;
    if (s->locShadowOn >= 0) rlSetUniform(s->locShadowOn, &shadowOn, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locShadowMap >= 0 && s->rt.id) {
        // rlSetUniformSampler registers the texture in rlgl's batch state
        // (activeTextureId[]) so every flush rebinds it to the sampler unit
        // rlgl picked before drawing. A raw rlActiveTextureSlot +
        // rlEnableTexture bind does NOT survive the batch pipeline.
        rlSetUniformSampler(s->locShadowMap, s->rt.texture.id);
    }
    float c[3] = { camPos.x, camPos.y, camPos.z };
    if (s->locCamPos >= 0) rlSetUniform(s->locCamPos, c, RL_SHADER_UNIFORM_VEC3, 1);
    float fogOn = s->fogEnabled ? 1.0f : 0.0f;
    if (s->locFogOn >= 0) rlSetUniform(s->locFogOn, &fogOn, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locFogColor >= 0) rlSetUniform(s->locFogColor, &s->fogColor, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locFogStart >= 0) rlSetUniform(s->locFogStart, &s->fogStart, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locFogRange >= 0) rlSetUniform(s->locFogRange, &s->fogRange, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locFogMax >= 0) rlSetUniform(s->locFogMax, &s->fogMax, RL_SHADER_UNIFORM_FLOAT, 1);

    int n = lightCount;
    if (n < 0) n = 0;
    if (n > SHADOW_MAX_LIGHTS) n = SHADOW_MAX_LIGHTS;
    if (s->locLightCount >= 0) rlSetUniform(s->locLightCount, &n, RL_SHADER_UNIFORM_INT, 1);
    if (n > 0) {
        float pos[SHADOW_MAX_LIGHTS*3], col[SHADOW_MAX_LIGHTS*3], rad[SHADOW_MAX_LIGHTS];
        for (int i = 0; i < n; i++) {
            pos[i*3+0] = lights[i].pos.x; pos[i*3+1] = lights[i].pos.y; pos[i*3+2] = lights[i].pos.z;
            col[i*3+0] = lights[i].color.x; col[i*3+1] = lights[i].color.y; col[i*3+2] = lights[i].color.z;
            rad[i] = lights[i].radius;
        }
        if (s->locLightPos >= 0) rlSetUniform(s->locLightPos, pos, RL_SHADER_UNIFORM_VEC3, n);
        if (s->locLightColor >= 0) rlSetUniform(s->locLightColor, col, RL_SHADER_UNIFORM_VEC3, n);
        if (s->locLightRadius >= 0) rlSetUniform(s->locLightRadius, rad, RL_SHADER_UNIFORM_FLOAT, n);
    }

    // baked lamp shadows: bind atlas + per-light lamp mapping. Always upload
    // the map (all -1 when unavailable) so stale uniform values can never
    // make a light sample the atlas by accident.
    if (s->locLampMap >= 0) {
        int map[SHADOW_MAX_LIGHTS];
        for (int i = 0; i < SHADOW_MAX_LIGHTS; i++) {
            int li = (s->enabled && s->lampShadows && i < n) ? lights[i].lampIndex : -1;
            if (li < 0 || li >= s->lampCount) li = -1;
            map[i] = li;
        }
        rlSetUniform(s->locLampMap, map, RL_SHADER_UNIFORM_INT, SHADOW_MAX_LIGHTS);
    }
    if (s->enabled && s->lampShadows && s->lampRT.id && s->locLampAtlas >= 0) {
        rlSetUniformSampler(s->locLampAtlas, s->lampRT.texture.id);
        float tiles[2] = { 3.0f, (float)(s->lampCount*2) };
        if (s->locLampTiles >= 0) rlSetUniform(s->locLampTiles, tiles, RL_SHADER_UNIFORM_VEC2, 1);
        if (s->locLampNear >= 0) rlSetUniform(s->locLampNear, &s->lampNear, RL_SHADER_UNIFORM_FLOAT, 1);
        if (s->locLampFar >= 0) rlSetUniform(s->locLampFar, &s->lampFar, RL_SHADER_UNIFORM_FLOAT, 1);
    }
    // per-frame actor shadows for every map light that has a dynamic slot
    if (s->locLampDynSlot >= 0) {
        int slots[SHADOW_MAX_LIGHTS];
        for (int i = 0; i < SHADOW_MAX_LIGHTS; i++) {
            int ds = (s->enabled && s->lampDynReady && i < n) ? lights[i].dynSlot : -1;
            if (ds < 0 || ds >= SHADOW_DYN_LAMPS) ds = -1;
            slots[i] = ds;
        }
        rlSetUniform(s->locLampDynSlot, slots, RL_SHADER_UNIFORM_INT, SHADOW_MAX_LIGHTS);
    }
    if (s->enabled && s->lampDynReady && s->lampDynRT.id && s->locLampDynTex >= 0) {
        rlSetUniformSampler(s->locLampDynTex, s->lampDynRT.texture.id);
        float dtiles[2] = { 3.0f, (float)(SHADOW_DYN_LAMPS*2) };
        if (s->locLampDynTiles >= 0) rlSetUniform(s->locLampDynTiles, dtiles, RL_SHADER_UNIFORM_VEC2, 1);
    }
}

void Shadow_Release(ShadowMap* s) {
    if (!s->available) return;
    // flush lit draws under the default shader; the sampler registration
    // expires with the next flush, and all later texture binds (viewmodel
    // RT, font glyphs) use unit 0 as usual.
    rlActiveTextureSlot(0);
    rlDisableShader();
    rlSetShader(rlGetShaderIdDefault(), rlGetShaderLocsDefault());
}
