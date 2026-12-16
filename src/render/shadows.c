#include "render/shadows.h"
#include "rlgl.h"
#include <string.h>
#include <stdio.h>

// Lighting engine v5: MC-style ray-traced visibility.
//
// The old engine rendered a sun depth map and a cube atlas for every lamp.
// This one renders no shadow passes at all. The lit fragment shader traces the
// shadow ray against the same AABBs the world uses for collision (plus the
// moving actors), exactly like MC's shadowAll() slab test. Because Nga-Strike
// has no terrain height variation, MC's heightfield march has no work to do
// here; the boxes are the only occluders.
//
// Coordinate conventions
// ----------------------
//   The lit group is drawn with raylib immediate-mode calls, whose vertices
//   are already in world space; the batch only supplies the camera MVP. The
//   shader can therefore use `vertexPosition` directly as a world position.
//
//   Blockers live in a 2 x SHADOW_MAX_BLOCKERS RGBA32F texture:
//     texel (0, i) = AABB min.xyz, flags
//     texel (1, i) = AABB max.xyz, flags
//   texelFetch avoids filtering (which would corrupt min/max) and keeps the
//   shader free of the GL 3.3 uniform-array component limit.

#if SHADOW_MAX_LIGHTS != 24
#error "kLitFS hard-codes SL_MAX_LIGHTS 24; keep SHADOW_MAX_LIGHTS in sync"
#endif

// ---------------------------------------------------------------------------
// Shaders
// ---------------------------------------------------------------------------

static const char* kLitVS =
"#version 330\n"
"layout(location = 0) in vec3 vertexPosition;\n"
"layout(location = 1) in vec2 vertexTexCoord;\n"
"layout(location = 2) in vec3 vertexNormal;\n"
"layout(location = 3) in vec4 vertexColor;\n"
"uniform mat4 mvp;\n"
"out vec3 vNormal;\n"
"out vec4 vColor;\n"
"out vec3 vWorldPos;\n"
"void main() {\n"
"  vNormal = normalize(vertexNormal);\n"
"  vColor = vertexColor;\n"
"  vWorldPos = vertexPosition;\n"
"  gl_Position = mvp*vec4(vertexPosition, 1.0);\n"
"}\n";

// The visibility test is a direct port of MC's shadowAll() AABB branch:
//   i1 = (min - o)/rd; i2 = (max - o)/rd
//   t0 = max(min(i1,i2)); t1 = min(max(i1,i2))
//   blocked when t1 > t0 && t0 > 0.05 && t0 < maxT
// The sun uses two jittered rays near the camera (MC uses fdist < 46 m) and
// one ray farther out. Lamps use a single ray per light.
static const char* kLitFS =
"#version 330\n"
"#define SL_MAX_LIGHTS 24\n"
"in vec3 vNormal;\n"
"in vec4 vColor;\n"
"in vec3 vWorldPos;\n"
"uniform vec3 sunDir;\n"
"uniform vec3 sunColor;\n"
"uniform vec3 ambientSky;\n"
"uniform vec3 ambientGround;\n"
"uniform vec3 camPos;\n"
"uniform float shadowOn;\n"
"uniform int shadowQuality;\n"
"uniform sampler2D blockerTex;\n"
"uniform int blockerCount;\n"
"uniform float fogOn;\n"
"uniform vec3 fogColor;\n"
"uniform float fogStart;\n"
"uniform float fogRange;\n"
"uniform float fogMax;\n"
"uniform int lightCount;\n"
"uniform vec3 lightPos[SL_MAX_LIGHTS];\n"
"uniform vec3 lightColor[SL_MAX_LIGHTS];\n"
"uniform float lightRadius[SL_MAX_LIGHTS];\n"
"uniform float specK;\n"
"uniform float roughness;\n"
"uniform float sat;\n"
"uniform float contrast;\n"
"uniform float exposure;\n"
"out vec4 fragColor;\n"
"float saturate(float x) { return clamp(x, 0.0, 1.0); }\n"
"float hash21(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233)))*43758.5453); }\n"
"float traceBoxes(vec3 ro, vec3 rd, float maxT, int mask) {\n"
"  if (blockerCount <= 0) return 1.0;\n"
"  vec3 d = rd;\n"
"  if (abs(d.x) < 1e-6) d.x = (d.x < 0.0) ? -1e-6 : 1e-6;\n"
"  if (abs(d.y) < 1e-6) d.y = (d.y < 0.0) ? -1e-6 : 1e-6;\n"
"  if (abs(d.z) < 1e-6) d.z = (d.z < 0.0) ? -1e-6 : 1e-6;\n"
"  vec3 inv = 1.0/d;\n"
"  for (int i = 0; i < blockerCount; i++) {\n"
"    vec4 mn = texelFetch(blockerTex, ivec2(0, i), 0);\n"
"    vec4 mx = texelFetch(blockerTex, ivec2(1, i), 0);\n"
"    if ((int(mx.w + 0.5) & mask) == 0) continue;\n"
"    vec3 a = (mn.xyz - ro)*inv;\n"
"    vec3 b = (mx.xyz - ro)*inv;\n"
"    vec3 lo = min(a, b);\n"
"    vec3 hi = max(a, b);\n"
"    float t0 = max(max(lo.x, lo.y), lo.z);\n"
"    float t1 = min(min(hi.x, hi.y), hi.z);\n"
"    if (t1 > t0 && t0 > 0.05 && t0 < maxT) return 0.0;\n"
"  }\n"
"  return 1.0;\n"
"}\n"
"float sunVisibility(vec3 hp, vec3 n, float camDist) {\n"
"  vec3 tax = normalize(cross(sunDir, vec3(0.0, 1.0, 0.0)) + vec3(1e-4, 0.0, 0.0));\n"
"  vec3 tax2 = cross(sunDir, tax);\n"
"  vec3 ro = hp + n*0.06;\n"
"  if (shadowQuality <= 1) return traceBoxes(ro, sunDir, 150.0, 1);\n"
"  float a = hash21(gl_FragCoord.xy);\n"
"  float b = hash21(gl_FragCoord.xy + 41.7);\n"
"  float o1 = (a - 0.5)*0.014;\n"
"  float o2 = (b - 0.5)*0.014;\n"
"  vec3 d1 = normalize(sunDir + tax*o1 + tax2*o2);\n"
"  if (camDist >= 46.0) return traceBoxes(ro, d1, 150.0, 1);\n"
"  vec3 d2 = normalize(sunDir - tax*o1 - tax2*o2);\n"
"  return 0.5*(traceBoxes(ro, d1, 150.0, 1) +\n"
"              traceBoxes(ro, d2, 150.0, 1));\n"
"}\n"
"float lampVisibility(vec3 hp, vec3 n, vec3 lp) {\n"
"  vec3 dv = lp - hp;\n"
"  float dl = length(dv);\n"
"  if (dl < 0.15) return 1.0;\n"
"  vec3 L = dv/dl;\n"
"  return traceBoxes(hp + n*0.06, L, dl - 0.10, 2);\n"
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
"void main() {\n"
"  vec3 N = normalize(vNormal);\n"
"  vec3 albedo = vColor.rgb;\n"
"  vec3 toCam = vWorldPos - camPos;\n"
"  float camDist = length(toCam);\n"
"  float ndlSun = max(dot(N, sunDir), 0.0);\n"
"  float ndlSunD = pow(ndlSun, 0.78);\n"
"  float sh = 1.0;\n"
"  if (shadowOn > 0.5 && ndlSun > 0.003)\n"
"    sh = sunVisibility(vWorldPos, N, camDist);\n"
"  vec3 amb = mix(ambientGround, ambientSky, saturate(N.y*0.5 + 0.5));\n"
"  float wallness = 1.0 - abs(N.y);\n"
"  float baseAO = 1.0 - smoothstep(0.0, 1.9, vWorldPos.y);\n"
"  amb *= 1.0 - 0.22*wallness*baseAO;\n"
"  amb *= mix(0.70, 1.0, saturate(N.y*1.3 + 0.55));\n"
"  vec3 col = albedo*(amb + sunColor*ndlSunD*sh);\n"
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
"    if (shadowOn > 0.5) lsh = lampVisibility(vWorldPos, N, lightPos[i]);\n"
"    vec3 radiance = lightColor[i]*att*lsh;\n"
"    col += albedo*radiance*(0.14 + 0.86*ndl);\n"
"    vec3 H = normalize(V + L);\n"
"    float NoH = max(dot(N, H), 0.0);\n"
"    float VoH = max(dot(V, H), 0.0);\n"
"    float G = smithG(NoV, max(ndl, 0.02), ks);\n"
"    float sp = ggxD(NoH, a2)*G/(4.0*NoV + 0.0001);\n"
"    col += radiance*sp*fresnel(VoH)*0.60;\n"
"  }\n"
"  vec3 vdir = toCam/max(camDist, 1e-4);\n"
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
    // unrelated uniform and silently corrupts it mid-frame. Only the batch
    // attributes and the MVP uniform must stay live.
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
    s->worldLimit = 50.0f;
    // Three-quarter key light from the south-west. The classic spawn faces
    // north, so the old north-east sun backlit every wall in view and cast
    // its shadows away from the camera. This angle lights the road-facing
    // walls and throws readable shadows across the street.
    s->sunDir = Vector3Normalize((Vector3){ -90.0f, 70.0f, 90.0f });

    s->litProg = rlLoadShaderProgram(kLitVS, kLitFS);
    if (s->litProg == 0) {
        TraceLog(LOG_WARNING, "Shadow program failed to compile; lighting falls back");
        s->available = false;
        s->enabled = false;
        return;
    }
    s->available = true;

    FillLocs(s->litLocs, s->litProg, "mvp", NULL, NULL, NULL, NULL);

    s->locSunDir = rlGetLocationUniform(s->litProg, "sunDir");
    s->locSunColor = rlGetLocationUniform(s->litProg, "sunColor");
    s->locAmbSky = rlGetLocationUniform(s->litProg, "ambientSky");
    s->locAmbGnd = rlGetLocationUniform(s->litProg, "ambientGround");
    s->locCamPos = rlGetLocationUniform(s->litProg, "camPos");
    s->locShadowOn = rlGetLocationUniform(s->litProg, "shadowOn");
    s->locQuality = rlGetLocationUniform(s->litProg, "shadowQuality");
    s->locBlockerTex = rlGetLocationUniform(s->litProg, "blockerTex");
    s->locBlockerCount = rlGetLocationUniform(s->litProg, "blockerCount");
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

    if (s->locSunDir < 0 || s->locBlockerTex < 0 || s->locBlockerCount < 0 ||
        s->locLightPos < 0) {
        TraceLog(LOG_WARNING, "Shadow uniforms missing; shadows disabled");
        s->available = false;
        s->enabled = false;
        return;
    }

    // 2 x N RGBA32F blocker texture. Two texels per box: min + flags, max.
    float zeros[SHADOW_MAX_BLOCKERS*2*4];
    memset(zeros, 0, sizeof(zeros));
    s->blockerTex = rlLoadTexture(zeros, 2, SHADOW_MAX_BLOCKERS,
                                  RL_PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, 1);
    if (s->blockerTex == 0) {
        TraceLog(LOG_WARNING, "Shadow blocker texture allocation failed; shadows disabled");
        s->available = false;
        s->enabled = false;
        return;
    }
    rlTextureParameters(s->blockerTex, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
    rlTextureParameters(s->blockerTex, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
    rlTextureParameters(s->blockerTex, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
    rlTextureParameters(s->blockerTex, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
    s->blockerCount = 0;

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
    float fogStart = s->fogStart, fogRange = s->fogRange, fogMax = s->fogMax;
    float specK = 0.26f, rough = 0.42f, sat = 1.06f, con = 1.08f, exposure = 1.03f;
    if (s->locSunDir >= 0) rlSetUniform(s->locSunDir, &sun, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locSunColor >= 0) rlSetUniform(s->locSunColor, &sunCol, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locAmbSky >= 0) rlSetUniform(s->locAmbSky, &ambSky, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locAmbGnd >= 0) rlSetUniform(s->locAmbGnd, &ambGnd, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locFogColor >= 0) rlSetUniform(s->locFogColor, &fogCol, RL_SHADER_UNIFORM_VEC3, 1);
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

    TraceLog(LOG_INFO, "Ray-traced shadows ready: %d blocker slots", SHADOW_MAX_BLOCKERS);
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
    TraceLog(LOG_INFO, "Shadow world: %.0f m half-extent (ray-traced, no volume)", limit);
}

void Shadow_SetQuality(ShadowMap* s, int quality) {
    if (!s || !s->available) return;
    if (quality < 0) quality = 0;
    if (quality > 3) quality = 3;
    s->quality = quality;
    s->enabled = (quality > 0);
    static const char* names[4] = { "off", "low (1 ray)", "high (2 rays)", "ultra (2 rays)" };
    TraceLog(LOG_INFO, "Shadows: %s%s", names[quality],
             s->enabled ? " - ray traced" : " - lighting only");
}

void Shadow_SetBlockers(ShadowMap* s, const ShadowBlocker* blockers, int count) {
    if (!s || !s->blockerTex) return;
    if (count < 0) count = 0;
    if (count > SHADOW_MAX_BLOCKERS) count = SHADOW_MAX_BLOCKERS;

    float data[SHADOW_MAX_BLOCKERS*2*4];
    memset(data, 0, sizeof(data));
    for (int i = 0; i < count; i++) {
        const Box* b = &blockers[i].box;
        float flags = (float)blockers[i].flags;
        float* mn = &data[i*8];
        float* mx = &data[i*8 + 4];
        mn[0] = b->center.x - b->halfExtents.x;
        mn[1] = b->center.y - b->halfExtents.y;
        mn[2] = b->center.z - b->halfExtents.z;
        mn[3] = flags;
        mx[0] = b->center.x + b->halfExtents.x;
        mx[1] = b->center.y + b->halfExtents.y;
        mx[2] = b->center.z + b->halfExtents.z;
        mx[3] = flags;
    }
    // Flush batched geometry first: rlUpdateTexture binds GL_TEXTURE_2D and
    // the pending batch may still be holding a font/prop texture on unit 0.
    rlDrawRenderBatchActive();
    rlUpdateTexture(s->blockerTex, 0, 0, 2, SHADOW_MAX_BLOCKERS,
                    RL_PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, data);
    s->blockerCount = count;
}

void Shadow_ApplyLit(ShadowMap* s, Vector3 camPos, const PointLight* lights, int lightCount) {
    if (!s->available) return;
    rlSetShader(s->litProg, s->litLocs); // flushes pending default draws
    rlEnableShader(s->litProg);
    float shadowOn = (s->enabled) ? 1.0f : 0.0f;
    if (s->locShadowOn >= 0) rlSetUniform(s->locShadowOn, &shadowOn, RL_SHADER_UNIFORM_FLOAT, 1);
    int quality = s->enabled ? s->quality : 0;
    if (s->locQuality >= 0) rlSetUniform(s->locQuality, &quality, RL_SHADER_UNIFORM_INT, 1);
    // Lower tiers test fewer of the nearest blockers. Classic fits entirely in
    // HIGH/ULTRA; LOW is the cheap tier for weak GPUs and software GL.
    int blockerCap = SHADOW_MAX_BLOCKERS;
    if (quality == SHADOW_QUAL_LOW) blockerCap = 16;
    else if (quality == SHADOW_QUAL_HIGH) blockerCap = 64;
    int blockerCount = s->enabled ? s->blockerCount : 0;
    if (blockerCount > blockerCap) blockerCount = blockerCap;
    if (s->locBlockerCount >= 0) rlSetUniform(s->locBlockerCount, &blockerCount, RL_SHADER_UNIFORM_INT, 1);
    if (s->locBlockerTex >= 0 && s->blockerTex) {
        // rlSetUniformSampler registers the texture in rlgl's batch state
        // (activeTextureId[]) so every flush rebinds it to the sampler unit
        // rlgl picked before drawing. A raw rlActiveTextureSlot +
        // rlEnableTexture bind does NOT survive the batch pipeline.
        rlSetUniformSampler(s->locBlockerTex, s->blockerTex);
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

void Shadow_Unload(ShadowMap* s) {
    if (s->litProg) { rlUnloadShaderProgram(s->litProg); s->litProg = 0; }
    if (s->blockerTex) { rlUnloadTexture(s->blockerTex); s->blockerTex = 0; }
    s->available = false;
    s->enabled = false;
}
