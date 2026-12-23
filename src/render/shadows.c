#include "render/shadows.h"
#include "rlgl.h"
#include <string.h>
#include <stdio.h>

// Lighting engine: GPU sun shadow map + BVH lamp/contact-AO visibility.
//
// Every frame the sun renders its blocker AABBs into a view-fitted 2048^2
// depth map. The lit fragment shader samples it with rotated PCF on LOW or
// percentage-closer soft shadows (blocker search + blocker-distance penumbra)
// on HIGH/ULTRA, where a deterministic two-ray contact-AO test also darkens
// crevices and ground contacts.
//
// Lamp shadows (and the sun fallback if the GPU map is unavailable) trace
// any-hit rays against an SAH BVH built from the same blockers, exactly like
// MC's shadowAll() AABB slab test. Because Nga-Strike has no terrain height
// variation, the boxes are the only occluders.
//
// Coordinate conventions
// ----------------------
//   The lit group is drawn with raylib immediate-mode calls, whose vertices
//   are already in world space; the batch only supplies the camera MVP. The
//   shader can therefore use `vertexPosition` directly as a world position.
//
//   Blockers live in a 2 x SHADOW_MAX_BVH_NODES RGBA32F texture, laid out as a
//   balanced binary BVH:
//     texel (0, node) = bounds min.xyz, left child (or -(leaf+1))
//     texel (1, node) = bounds max.xyz, right child (or leaf flags)
//   texelFetch avoids filtering (which would corrupt bounds) and keeps the
//   shader free of the GL 3.3 uniform-array component limit. Leaves carry the
//   same min/max as the original blocker texels, so traversal returns exactly
//   the same visible/hidden answer as the old linear loop.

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
// The boxes are stored as a BVH, so each ray first rejects whole clusters and
// only slab-tests the leaves it can reach. Internal node bounds are the union
// of their children; a node whose interval cannot overlap [0.05, maxT] is
// skipped. This is an exact acceleration, not a sampling change.
// The sun uses two jittered rays near the camera (MC uses fdist < 46 m) and
// one ray farther out. Lamps use a single ray per light.
static const char* kLitFS =
"#version 330\n"
"#define SL_MAX_LIGHTS 24\n"
"in vec3 vNormal;\n"
"in vec4 vColor;\n"
"in vec3 vWorldPos;\n"
"uniform vec3 sunDir;\n"
"uniform vec3 sunTax;\n"
"uniform vec3 sunTax2;\n"
"uniform vec3 sunColor;\n"
"uniform vec3 ambientSky;\n"
"uniform vec3 ambientGround;\n"
"uniform vec3 camPos;\n"
"uniform float shadowOn;\n"
"uniform float lampShadowOn;\n"
"uniform int shadowQuality;\n"
"uniform sampler2D blockerTex;\n"
"uniform sampler2D sunShadowTex;\n"
"uniform mat4 sunMatrix;\n"
"uniform float sunShadowOn;\n"
"uniform float sunDepthRange;\n"
"uniform float sunOrthoSize;\n"
"uniform vec3 sunRight;\n"
"uniform vec3 sunUp;\n"
"uniform int bvhNodes;\n"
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
"  if (bvhNodes <= 0) return 1.0;\n"
"  vec3 d = rd;\n"
"  if (abs(d.x) < 1e-6) d.x = (d.x < 0.0) ? -1e-6 : 1e-6;\n"
"  if (abs(d.y) < 1e-6) d.y = (d.y < 0.0) ? -1e-6 : 1e-6;\n"
"  if (abs(d.z) < 1e-6) d.z = (d.z < 0.0) ? -1e-6 : 1e-6;\n"
"  vec3 inv = 1.0/d;\n"
"  // Stackless depth-first walk: a node's positive meta value is the size\n"
"  // of its subtree, so a missed cluster jumps straight past it. Local\n"
"  // arrays are spilled per lane by software rasterizers, so this avoids\n"
"  // the old push/pop stack entirely. Internal children are contiguous:\n"
"  // the left child is ni+1 and the right index lives in mx.w.\n"
"  int ni = 0;\n"
"  for (int iter = 0; iter < 512; iter++) {\n"
"    vec4 mn = texelFetch(blockerTex, ivec2(0, ni), 0);\n"
"    vec4 mx = texelFetch(blockerTex, ivec2(1, ni), 0);\n"
"    vec3 a = (mn.xyz - ro)*inv;\n"
"    vec3 b = (mx.xyz - ro)*inv;\n"
"    vec3 lo = min(a, b);\n"
"    vec3 hi = max(a, b);\n"
"    float t0 = max(max(lo.x, lo.y), lo.z);\n"
"    float t1 = min(min(hi.x, hi.y), hi.z);\n"
"    // Conservative cluster cull: keep only intervals that can contain a\n"
"    // leaf hit in the original [0.05, maxT) window.\n"
"    bool span = (t1 > t0) && (t0 < maxT) && (t1 > 0.05);\n"
"    float meta = mn.w;\n"
"    if (meta < 0.0) {\n"
"      // Leaf: bounds are the blocker AABB, so this is the original slab\n"
"      // test. A ray that starts inside the box (the local body contains\n"
"      // the camera) must not count as blocked.\n"
"      if (span && t0 > 0.05 && (int(mx.w + 0.5) & mask) != 0) return 0.0;\n"
"      ni += 1;\n"
"    } else {\n"
"      if (span) { ni += 1; continue; }\n"
"      ni += int(meta + 0.5);\n"
"    }\n"
"    if (ni >= bvhNodes) break;\n"
"  }\n"
"  return 1.0;\n"
"}\n"
"// Same test for both jittered sun rays in one tree walk: the two directions\n"
"// differ by well under a degree, so they visit almost the same nodes. Fetch\n"
"// each node once, slab-test it against both rays, and stop as soon as each\n"
"// ray has found a blocker. The result is identical to two separate walks.\n"
"vec2 traceBoxes2(vec3 ro, vec3 rd1, vec3 rd2, float maxT, int mask) {\n"
"  if (bvhNodes <= 0) return vec2(1.0);\n"
"  vec3 d1 = rd1;\n"
"  if (abs(d1.x) < 1e-6) d1.x = (d1.x < 0.0) ? -1e-6 : 1e-6;\n"
"  if (abs(d1.y) < 1e-6) d1.y = (d1.y < 0.0) ? -1e-6 : 1e-6;\n"
"  if (abs(d1.z) < 1e-6) d1.z = (d1.z < 0.0) ? -1e-6 : 1e-6;\n"
"  vec3 d2 = rd2;\n"
"  if (abs(d2.x) < 1e-6) d2.x = (d2.x < 0.0) ? -1e-6 : 1e-6;\n"
"  if (abs(d2.y) < 1e-6) d2.y = (d2.y < 0.0) ? -1e-6 : 1e-6;\n"
"  if (abs(d2.z) < 1e-6) d2.z = (d2.z < 0.0) ? -1e-6 : 1e-6;\n"
"  vec3 inv1 = 1.0/d1;\n"
"  vec3 inv2 = 1.0/d2;\n"
"  bool hit1 = false;\n"
"  bool hit2 = false;\n"
"  int ni = 0;\n"
"  for (int iter = 0; iter < 512; iter++) {\n"
"    vec4 mn = texelFetch(blockerTex, ivec2(0, ni), 0);\n"
"    vec4 mx = texelFetch(blockerTex, ivec2(1, ni), 0);\n"
"    vec3 a = (mn.xyz - ro)*inv1;\n"
"    vec3 b = (mx.xyz - ro)*inv1;\n"
"    vec3 lo = min(a, b);\n"
"    vec3 hi = max(a, b);\n"
"    float t01 = max(max(lo.x, lo.y), lo.z);\n"
"    float t11 = min(min(hi.x, hi.y), hi.z);\n"
"    bool span1 = (t11 > t01) && (t01 < maxT) && (t11 > 0.05);\n"
"    a = (mn.xyz - ro)*inv2;\n"
"    b = (mx.xyz - ro)*inv2;\n"
"    lo = min(a, b);\n"
"    hi = max(a, b);\n"
"    float t02 = max(max(lo.x, lo.y), lo.z);\n"
"    float t12 = min(min(hi.x, hi.y), hi.z);\n"
"    bool span2 = (t12 > t02) && (t02 < maxT) && (t12 > 0.05);\n"
"    float meta = mn.w;\n"
"    if (meta < 0.0) {\n"
"      bool flags = (int(mx.w + 0.5) & mask) != 0;\n"
"      if (flags && span1 && t01 > 0.05) hit1 = true;\n"
"      if (flags && span2 && t02 > 0.05) hit2 = true;\n"
"      if (hit1 && hit2) return vec2(0.0);\n"
"      ni += 1;\n"
"    } else {\n"
"      if (span1 || span2) { ni += 1; continue; }\n"
"      ni += int(meta + 0.5);\n"
"    }\n"
"    if (ni >= bvhNodes) break;\n"
"  }\n"
"  return vec2(hit1 ? 0.0 : 1.0, hit2 ? 0.0 : 1.0);\n"
"}\n"
"float sunDepthAt(vec2 uv) {\n"
"  if (uv.x < 0.001 || uv.x > 0.999 || uv.y < 0.001 || uv.y > 0.999)\n"
"    return 1.0;\n"
"  return texture(sunShadowTex, uv).r;\n"
"}\n"
"float receiverDepthAt(vec3 sc, vec2 off, vec3 slope, float range) {\n"
"  // Move the receiver depth onto a neighbouring light texel so a tilted\n"
"  // surface is not self-shadowed by its own depth gradient.\n"
"  vec2 worldOff = off*sunOrthoSize;\n"
"  return sc.z + (worldOff.x*slope.x + worldOff.y*slope.y)/(slope.z*range);\n"
"}\n"
"vec2 vogelDisk(int i, int n) {\n"
"  float fi = float(i);\n"
"  float r = sqrt((fi + 0.5)/float(n));\n"
"  float a = fi*2.39996323;\n"
"  return vec2(cos(a), sin(a))*r;\n"
"}\n"
"float sunVisibility(vec3 hp, vec3 n, float camDist) {\n"
"  if (sunShadowOn > 0.5) {\n"
"    // GPU shadow map: project into light clip space and run percentage-\n"
"    // closer soft shadows. A blocker search estimates how far each caster\n"
"    // sits behind the receiver; that distance sets the penumbra width, so\n"
"    // contacts stay crisp while long shadows melt softly at their edges.\n"
"    vec4 lp = sunMatrix*vec4(hp + n*0.05, 1.0);\n"
"    vec3 sc = lp.xyz/lp.w*0.5 + 0.5;\n"
"    if (sc.z <= 0.0 || sc.z >= 1.0) return 1.0;\n"
"    vec2 edge = min(sc.xy, vec2(1.0) - sc.xy);\n"
"    float edgeFade = smoothstep(0.0, 0.020, min(edge.x, edge.y));\n"
"    if (edgeFade <= 0.001) return 1.0;\n"
"    vec2 texel = 1.0/vec2(textureSize(sunShadowTex, 0));\n"
"    float range = max(sunDepthRange, 1.0);\n"
"    // Normal offset plus a tiny world-scale depth bias. Sloped receivers are\n"
"    // corrected per tap below, so this does not need a large peter-panning\n"
"    // bias even at grazing sun angles.\n"
"    float bias = 0.022/range;\n"
"    vec3 slope = vec3(dot(n, sunRight), dot(n, sunUp),\n"
"                      max(dot(n, sunDir), 0.06));\n"
"    float vis = 1.0;\n"
"    if (shadowQuality <= 1) {\n"
"      // LOW: four-tap rotated PCF with a small fixed penumbra (no blocker\n"
"      // search), so even the cheapest tier gets soft edges.\n"
"      float sum = 0.0;\n"
"      for (int i = 0; i < 4; i++) {\n"
"        float a = 0.785398 + float(i)*1.570796;\n"
"        vec2 off = vec2(cos(a), sin(a))*texel*1.15;\n"
"        float rz = receiverDepthAt(sc, off, slope, range);\n"
"        float d = sunDepthAt(sc.xy + off);\n"
"        sum += (rz - bias > d) ? 0.0 : 1.0;\n"
"      }\n"
"      vis = sum*0.25;\n"
"    } else {\n"
"      float maxTexels = (shadowQuality >= 3) ? 26.0 : 20.0;\n"
"      int searchTaps = (shadowQuality >= 3) ? 12 : 8;\n"
"      float blockerSum = 0.0;\n"
"      float blockerCount = 0.0;\n"
"      // Always test the receiver texel first so thin poles and sharp\n"
"      // interiors never lose their core shadow to the sparse search.\n"
"      float dc = sunDepthAt(sc.xy);\n"
"      if (sc.z - bias > dc) {\n"
"        blockerSum += sc.z - dc;\n"
"        blockerCount += 1.0;\n"
"      }\n"
"      for (int i = 0; i < 12; i++) {\n"
"        if (i >= searchTaps) break;\n"
"        vec2 off = vogelDisk(i, searchTaps)*texel*maxTexels;\n"
"        vec2 uv = sc.xy + off;\n"
"        if (uv.x < 0.001 || uv.x > 0.999 || uv.y < 0.001 || uv.y > 0.999)\n"
"          continue;\n"
"        float rz = receiverDepthAt(sc, off, slope, range);\n"
"        float d = texture(sunShadowTex, uv).r;\n"
"        if (rz - bias > d) {\n"
"          blockerSum += rz - d;\n"
"          blockerCount += 1.0;\n"
"        }\n"
"      }\n"
"      if (blockerCount > 0.5) {\n"
"        float avgDepth = blockerSum/blockerCount;\n"
"        float blockerDist = avgDepth*range;\n"
"        float worldPerTexel = max(sunOrthoSize*texel.x, 0.0001);\n"
"        // Art-directed solar disk: ~2.6 deg angular spread gives visible\n"
"        // contact hardening; a 1.05 texel floor keeps literal contact edges\n"
"        // anti-aliased instead of razor sharp.\n"
"        float radius = clamp(blockerDist*0.045/worldPerTexel,\n"
"                             1.05, maxTexels);\n"
"        int filterTaps = (shadowQuality >= 3) ? 25 : 16;\n"
"        float sum = 0.0;\n"
"        for (int i = 0; i < 25; i++) {\n"
"          if (i >= filterTaps) break;\n"
"          vec2 off = vogelDisk(i, filterTaps)*texel*radius;\n"
"          float rz = receiverDepthAt(sc, off, slope, range);\n"
"          float d = sunDepthAt(sc.xy + off);\n"
"          sum += (rz - bias > d) ? 0.0 : 1.0;\n"
"        }\n"
"        vis = sum/float(filterTaps);\n"
"      }\n"
"    }\n"
"    return mix(1.0, vis, edgeFade);\n"
"  }\n"
"  vec3 tax = sunTax;\n"
"  vec3 tax2 = sunTax2;\n"
"  vec3 ro = hp + n*0.06;\n"
"  if (shadowQuality <= 1) return traceBoxes(ro, sunDir, 150.0, 1);\n"
"  float a = hash21(gl_FragCoord.xy);\n"
"  float b = hash21(gl_FragCoord.xy + 41.7);\n"
"  float o1 = (a - 0.5)*0.014;\n"
"  float o2 = (b - 0.5)*0.014;\n"
"  vec3 d1 = normalize(sunDir + tax*o1 + tax2*o2);\n"
"  if (camDist >= 46.0) return traceBoxes(ro, d1, 150.0, 1);\n"
"  vec3 d2 = normalize(sunDir - tax*o1 - tax2*o2);\n"
"  vec2 v = traceBoxes2(ro, d1, d2, 150.0, 1);\n"
"  return 0.5*(v.x + v.y);\n"
"}\n"
"float lampVisibility(vec3 hp, vec3 n, vec3 lp) {\n"
"  vec3 dv = lp - hp;\n"
"  float dl = length(dv);\n"
"  if (dl < 0.15) return 1.0;\n"
"  vec3 L = dv/dl;\n"
"  return traceBoxes(hp + n*0.06, L, dl - 0.10, 2);\n"
"}\n"
"float contactAO(vec3 hp, vec3 n) {\n"
"  if (shadowQuality < 2 || bvhNodes <= 0) return 1.0;\n"
"  // Deterministic cosine-weighted hemisphere rays against the same BVH the\n"
"  // lamp shadows use. No per-pixel hash: the same world point always gets\n"
"  // the same occlusion, so the dark contact line under walls, crates,\n"
"  // barrels and actors stays stable while moving instead of sparkling.\n"
"  vec3 upAxis = abs(n.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);\n"
"  vec3 T = normalize(cross(upAxis, n));\n"
"  vec3 B = cross(n, T);\n"
"  vec3 ro = hp + n*0.055;\n"
"  // Two deterministic rays keep the contact line soft and stable while\n"
"  // staying cheap enough for integrated GPUs; ULTRA widens the reach.\n"
"  int taps = 2;\n"
"  float reach = (shadowQuality >= 3) ? 1.85 : 1.30;\n"
"  float vis = 0.0;\n"
"  for (int i = 0; i < 4; i++) {\n"
"    if (i >= taps) break;\n"
"    float fi = float(i);\n"
"    float ang = fi*2.39996323 + 0.70;\n"
"    float spread = 0.48 + fi*0.13;\n"
"    vec3 dir = normalize(n + T*(cos(ang)*spread) + B*(sin(ang)*spread));\n"
"    vis += traceBoxes(ro, dir, reach, 1);\n"
"  }\n"
"  return vis/float(taps);\n"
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
"  vec3 hemi = mix(ambientGround, ambientSky, saturate(N.y*0.5 + 0.5));\n"
"  // Deep, coloured sun shadows: shadowed ambient drops and cools toward\n"
"  // sky fill, while a small warm bounce from sunlit masonry keeps the\n"
"  // shade from going flat blue. Lamps added below still fill the space.\n"
"  vec3 shadowAmb = hemi*vec3(0.74, 0.82, 0.97);\n"
"  float hemiUp = saturate(N.y*0.5 + 0.5);\n"
"  vec3 bounce = sunColor*(1.0 - sh)*(0.035*hemiUp + 0.012);\n"
"  vec3 amb = mix(shadowAmb + bounce, hemi, sh);\n"
"  float aoVis = 1.0;\n"
"  if (shadowOn > 0.5 && shadowQuality >= 2)\n"
"    aoVis = contactAO(vWorldPos, N);\n"
"  float wallness = 1.0 - abs(N.y);\n"
"  float baseAO = 1.0 - smoothstep(0.0, 1.9, vWorldPos.y);\n"
"  amb *= 1.0 - 0.18*wallness*baseAO;\n"
"  amb *= mix(0.70, 1.0, saturate(N.y*1.3 + 0.55));\n"
"  // Contact occlusion darkens ambient and lamp fill (not direct sun).\n"
"  amb *= mix(0.48, 1.0, aoVis);\n"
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
"    if (shadowOn > 0.5 && lampShadowOn > 0.5)\n"
"      lsh = lampVisibility(vWorldPos, N, lightPos[i]);\n"
"    vec3 radiance = lightColor[i]*att*lsh;\n"
"    col += albedo*radiance*(0.14*aoVis + 0.86*ndl);\n"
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
"  float sa = max(dot(vdir, sunDir), 0.0);\n"
"  float sa2 = sa*sa;\n"
"  float sunAmt = sa2*sa2*sa2;\n"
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

// Depth-only program for the GPU sun shadow pass. The fragment shader has no
// outputs; the rasterizer still writes depth into the attached depth texture.
static const char* kDepthVS =
"#version 330\n"
"layout(location = 0) in vec3 vertexPosition;\n"
"uniform mat4 mvp;\n"
"void main() { gl_Position = mvp*vec4(vertexPosition, 1.0); }\n";
static const char* kDepthFS =
"#version 330\n"
"void main() {}\n";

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

// ---------------------------------------------------------------------------
// CPU BVH build
// ---------------------------------------------------------------------------
// Nga-Strike has at most 208 blockers, so a simple median-split BVH is built
// from scratch each frame (a few microseconds). The shader traverses the same
// tree for every ray; cluster bounds reject most boxes before the slab test.

typedef struct {
    float mn[3], mx[3];
    int left, right;  // internal children, -1 on a leaf
    int leaf;         // input box index, -1 on an internal node
    int flags;
    int subtree;      // nodes in this subtree (internal escape distance)
} BlockerNode;

#define BVH_BINS 12

typedef struct {
    int count;
    float mn[3], mx[3];
} BvhBin;

static float BvhSurfaceArea(const float* mn, const float* mx) {
    float dx = mx[0] - mn[0];
    float dy = mx[1] - mn[1];
    float dz = mx[2] - mn[2];
    if (dx < 0) dx = 0;
    if (dy < 0) dy = 0;
    if (dz < 0) dz = 0;
    return 2.0f*(dx*dy + dx*dz + dy*dz);
}

static void BvhBinAdd(BvhBin* bin, const ShadowBlocker* b, int index) {
    const Box* box = &b[index].box;
    float lo[3] = { box->center.x - box->halfExtents.x,
                    box->center.y - box->halfExtents.y,
                    box->center.z - box->halfExtents.z };
    float hi[3] = { box->center.x + box->halfExtents.x,
                    box->center.y + box->halfExtents.y,
                    box->center.z + box->halfExtents.z };
    bin->count++;
    for (int k = 0; k < 3; k++) {
        if (lo[k] < bin->mn[k]) bin->mn[k] = lo[k];
        if (hi[k] > bin->mx[k]) bin->mx[k] = hi[k];
    }
}

static void BvhLeafBounds(const ShadowBlocker* b, const int* ids, int n,
                          float* mn, float* mx) {
    mn[0] = mn[1] = mn[2] = 1e30f;
    mx[0] = mx[1] = mx[2] = -1e30f;
    for (int i = 0; i < n; i++) {
        const Box* box = &b[ids[i]].box;
        float lo[3] = { box->center.x - box->halfExtents.x,
                        box->center.y - box->halfExtents.y,
                        box->center.z - box->halfExtents.z };
        float hi[3] = { box->center.x + box->halfExtents.x,
                        box->center.y + box->halfExtents.y,
                        box->center.z + box->halfExtents.z };
        for (int k = 0; k < 3; k++) {
            if (lo[k] < mn[k]) mn[k] = lo[k];
            if (hi[k] > mx[k]) mx[k] = hi[k];
        }
    }
}

static float BlockerCenterAxis(const ShadowBlocker* b, int index, int axis) {
    const Vector3 c = b[index].box.center;
    return axis == 0 ? c.x : (axis == 1 ? c.y : c.z);
}

static void SortBlockerIds(const ShadowBlocker* b, int* ids, int n, int axis) {
    // Insertion sort: n <= 208 and the boxes are already spatially coherent.
    for (int i = 1; i < n; i++) {
        int key = ids[i];
        float kc = BlockerCenterAxis(b, key, axis);
        int j = i - 1;
        while (j >= 0 && BlockerCenterAxis(b, ids[j], axis) > kc) {
            ids[j + 1] = ids[j];
            j--;
        }
        ids[j + 1] = key;
    }
}

static int BvhBinIndex(const ShadowBlocker* b, int index, int axis,
                       float cmin, float scale) {
    float c = BlockerCenterAxis(b, index, axis);
    int bin = (int)((c - cmin)*scale);
    if (bin < 0) bin = 0;
    if (bin >= BVH_BINS) bin = BVH_BINS - 1;
    return bin;
}

static int BuildBlockerNode(BlockerNode* nodes, int* nodeCount,
                            const ShadowBlocker* blockers, int* ids, int n) {
    if (*nodeCount >= SHADOW_MAX_BVH_NODES) return -1;
    int ni = (*nodeCount)++;
    BlockerNode* node = &nodes[ni];
    BvhLeafBounds(blockers, ids, n, node->mn, node->mx);
    node->left = node->right = -1;
    node->leaf = -1;
    node->flags = 0;
    node->subtree = 1;
    if (n == 1) {
        node->leaf = ids[0];
        node->flags = blockers[ids[0]].flags;
        return ni;
    }

    // Binned surface-area heuristic. Median splitting is simpler, but long
    // walls make its cluster bounds overlap badly; SAH picks the split that
    // keeps child boxes tight, so rays reject more of the map per node test.
    float cmin[3] = { 1e30f, 1e30f, 1e30f };
    float cmax[3] = { -1e30f, -1e30f, -1e30f };
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < 3; k++) {
            float c = BlockerCenterAxis(blockers, ids[i], k);
            if (c < cmin[k]) cmin[k] = c;
            if (c > cmax[k]) cmax[k] = c;
        }
    }

    int bestAxis = 0;
    int bestSplit = -1;
    float bestCost = 1e30f;
    float bestCmin = 0.0f, bestScale = 0.0f;
    for (int axis = 0; axis < 3; axis++) {
        float span = cmax[axis] - cmin[axis];
        if (span < 1e-6f) continue;
        BvhBin bins[BVH_BINS];
        for (int k = 0; k < BVH_BINS; k++) {
            bins[k].count = 0;
            for (int a = 0; a < 3; a++) {
                bins[k].mn[a] = 1e30f;
                bins[k].mx[a] = -1e30f;
            }
        }
        float scale = (float)(BVH_BINS - 1)/span;
        for (int i = 0; i < n; i++)
            BvhBinAdd(&bins[BvhBinIndex(blockers, ids[i], axis, cmin[axis], scale)],
                      blockers, ids[i]);

        int leftCount[BVH_BINS];
        float leftMn[BVH_BINS][3], leftMx[BVH_BINS][3];
        int lc = 0;
        for (int k = 0; k < 3; k++) {
            leftMn[0][k] = 1e30f;
            leftMx[0][k] = -1e30f;
        }
        for (int b = 0; b < BVH_BINS; b++) {
            lc += bins[b].count;
            for (int k = 0; k < 3; k++) {
                leftMn[b][k] = (b > 0) ? leftMn[b - 1][k] : 1e30f;
                leftMx[b][k] = (b > 0) ? leftMx[b - 1][k] : -1e30f;
                if (bins[b].count > 0) {
                    if (bins[b].mn[k] < leftMn[b][k]) leftMn[b][k] = bins[b].mn[k];
                    if (bins[b].mx[k] > leftMx[b][k]) leftMx[b][k] = bins[b].mx[k];
                }
            }
            leftCount[b] = lc;
        }

        float rightMn[BVH_BINS][3], rightMx[BVH_BINS][3];
        int rightCount[BVH_BINS];
        int rc = 0;
        for (int b = BVH_BINS - 1; b >= 0; b--) {
            rc += bins[b].count;
            for (int k = 0; k < 3; k++) {
                rightMn[b][k] = (b < BVH_BINS - 1) ? rightMn[b + 1][k] : 1e30f;
                rightMx[b][k] = (b < BVH_BINS - 1) ? rightMx[b + 1][k] : -1e30f;
                if (bins[b].count > 0) {
                    if (bins[b].mn[k] < rightMn[b][k]) rightMn[b][k] = bins[b].mn[k];
                    if (bins[b].mx[k] > rightMx[b][k]) rightMx[b][k] = bins[b].mx[k];
                }
            }
            rightCount[b] = rc;
        }

        for (int b = 0; b < BVH_BINS - 1; b++) {
            if (leftCount[b] == 0 || rightCount[b + 1] == 0) continue;
            float cost = BvhSurfaceArea(leftMn[b], leftMx[b])*(float)leftCount[b] +
                         BvhSurfaceArea(rightMn[b + 1], rightMx[b + 1])*(float)rightCount[b + 1];
            if (cost < bestCost) {
                bestCost = cost;
                bestAxis = axis;
                bestSplit = b;
                bestCmin = cmin[axis];
                bestScale = scale;
            }
        }
    }

    int mid;
    if (bestSplit >= 0) {
        // Stable-ish in-place partition by the chosen bin plane.
        int i = 0, j = n - 1;
        while (i <= j) {
            if (BvhBinIndex(blockers, ids[i], bestAxis, bestCmin, bestScale) <= bestSplit) {
                i++;
            } else {
                int tmp = ids[i]; ids[i] = ids[j]; ids[j] = tmp;
                j--;
            }
        }
        mid = i;
    } else {
        int axis = 0;
        float best = node->mx[0] - node->mn[0];
        for (int k = 1; k < 3; k++) {
            float ext = node->mx[k] - node->mn[k];
            if (ext > best) { best = ext; axis = k; }
        }
        SortBlockerIds(blockers, ids, n, axis);
        mid = n / 2;
    }
    if (mid <= 0 || mid >= n) mid = n / 2;
    int left = BuildBlockerNode(nodes, nodeCount, blockers, ids, mid);
    int right = BuildBlockerNode(nodes, nodeCount, blockers, ids + mid, n - mid);
    node->left = left;
    node->right = right;
    // Children are written in DFS preorder immediately after the parent, so
    // the shader can walk left with ni+1 and skip a missed cluster with this
    // single count. node->left is always ni+1 by construction.
    node->subtree = *nodeCount - ni;
    return ni;
}

// Pack the tree into the shader's two-texel-per-node layout. Returns the number
// of nodes written (0 when there are no blockers).
static int BuildBlockerTexture(const ShadowBlocker* blockers, int count, float* data) {
    memset(data, 0, sizeof(float)*SHADOW_MAX_BVH_NODES*2*4);
    if (!blockers || count <= 0) return 0;
    if (count > SHADOW_MAX_BLOCKERS) count = SHADOW_MAX_BLOCKERS;

    BlockerNode nodes[SHADOW_MAX_BVH_NODES];
    int ids[SHADOW_MAX_BLOCKERS];
    for (int i = 0; i < count; i++) ids[i] = i;
    int nodeCount = 0;
    if (BuildBlockerNode(nodes, &nodeCount, blockers, ids, count) < 0) return 0;

    for (int i = 0; i < nodeCount; i++) {
        const BlockerNode* node = &nodes[i];
        float* mn = &data[i*8];
        float* mx = &data[i*8 + 4];
        mn[0] = node->mn[0]; mn[1] = node->mn[1]; mn[2] = node->mn[2];
        mx[0] = node->mx[0]; mx[1] = node->mx[1]; mx[2] = node->mx[2];
        if (node->leaf >= 0) {
            mn[3] = -(float)node->flags; // negative marks a leaf
            mx[3] = (float)node->flags;
        } else {
            mn[3] = (float)node->subtree; // skip distance when the ray misses
            mx[3] = (float)node->right;
        }
    }
    return nodeCount;
}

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
    s->lampShadows = true;
    s->exposure = 1.03f;
    s->contrast = 1.08f;
    s->saturation = 1.06f;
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
    s->locSunTax = rlGetLocationUniform(s->litProg, "sunTax");
    s->locSunTax2 = rlGetLocationUniform(s->litProg, "sunTax2");
    s->locSunColor = rlGetLocationUniform(s->litProg, "sunColor");
    s->locAmbSky = rlGetLocationUniform(s->litProg, "ambientSky");
    s->locAmbGnd = rlGetLocationUniform(s->litProg, "ambientGround");
    s->locCamPos = rlGetLocationUniform(s->litProg, "camPos");
    s->locShadowOn = rlGetLocationUniform(s->litProg, "shadowOn");
    s->locLampShadowOn = rlGetLocationUniform(s->litProg, "lampShadowOn");
    s->locQuality = rlGetLocationUniform(s->litProg, "shadowQuality");
    s->locBlockerTex = rlGetLocationUniform(s->litProg, "blockerTex");
    s->locBvhNodes = rlGetLocationUniform(s->litProg, "bvhNodes");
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
    s->locSunShadowTex = rlGetLocationUniform(s->litProg, "sunShadowTex");
    s->locSunMatrix = rlGetLocationUniform(s->litProg, "sunMatrix");
    s->locSunShadowOn = rlGetLocationUniform(s->litProg, "sunShadowOn");
    s->locSunDepthRange = rlGetLocationUniform(s->litProg, "sunDepthRange");
    s->locSunOrthoSize = rlGetLocationUniform(s->litProg, "sunOrthoSize");
    s->locSunRight = rlGetLocationUniform(s->litProg, "sunRight");
    s->locSunUp = rlGetLocationUniform(s->litProg, "sunUp");

    if (s->locSunDir < 0 || s->locBlockerTex < 0 ||
        s->locBvhNodes < 0 || s->locLightPos < 0) {
        TraceLog(LOG_WARNING, "Shadow uniforms missing; shadows disabled");
        s->available = false;
        s->enabled = false;
        return;
    }

    // ---- GPU sun shadow map ----
    // Depth texture + tiny colour attachment + depth-only program. The colour
    // attachment keeps the FBO complete on every desktop GL driver; it is
    // never sampled.
    s->sunAvailable = false;
    s->sunDepthTex = rlLoadTextureDepth(SHADOW_SUNMAP_SIZE, SHADOW_SUNMAP_SIZE, false);
    s->sunColorTex = rlLoadTexture(NULL, SHADOW_SUNMAP_SIZE, SHADOW_SUNMAP_SIZE,
                                  RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
    s->sunFbo = rlLoadFramebuffer();
    s->sunDepthProg = rlLoadShaderProgram(kDepthVS, kDepthFS);
    if (s->sunDepthTex && s->sunColorTex && s->sunFbo && s->sunDepthProg) {
        rlFramebufferAttach(s->sunFbo, s->sunColorTex,
                            RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
        rlFramebufferAttach(s->sunFbo, s->sunDepthTex,
                            RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
        if (rlFramebufferComplete(s->sunFbo)) {
            // CRITICAL: unused locations must be -1. rlDrawRenderBatch
            // unguarded-uploads the projection/view/model matrices whenever
            // their location is not -1; a zeroed array would point all of
            // them at uniform 0 and overwrite the depth pass's MVP with the
            // identity model matrix.
            for (int i = 0; i < 16; i++) s->sunDepthLocs[i] = -1;
            s->sunDepthLocs[RL_SHADER_LOC_MATRIX_MVP] =
                rlGetLocationUniform(s->sunDepthProg, "mvp");
            s->sunAvailable = s->sunDepthLocs[RL_SHADER_LOC_MATRIX_MVP] >= 0 &&
                              s->locSunShadowTex >= 0 && s->locSunMatrix >= 0 &&
                              s->locSunShadowOn >= 0 &&
                              s->locSunDepthRange >= 0 && s->locSunOrthoSize >= 0 &&
                              s->locSunRight >= 0 && s->locSunUp >= 0;
        }
    }
    if (!s->sunAvailable)
        TraceLog(LOG_WARNING, "GPU sun shadow map unavailable; sun stays ray-traced");
    else
        TraceLog(LOG_INFO, "GPU sun shadow map ready: %dx%d", SHADOW_SUNMAP_SIZE,
                 SHADOW_SUNMAP_SIZE);

    // 2 x N RGBA32F BVH texture. Two texels per node: bounds + child/flags.
    float zeros[SHADOW_MAX_BVH_NODES*2*4];
    memset(zeros, 0, sizeof(zeros));
    s->blockerTex = rlLoadTexture(zeros, 2, SHADOW_MAX_BVH_NODES,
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
    // Warm key light against a cool sky bounce. The sun/ambient ratio is what
    // gives the blocky world readable shadows: shadowed concrete keeps its
    // blue-grey bounce, sunlit faces clip toward warm white without washing
    // the entire frame out. Day/night overrides these in ApplyLit.
    s->sunColor = (Vector3){ 1.16f, 1.03f, 0.84f };
    s->ambientSky = (Vector3){ 0.36f, 0.43f, 0.55f };
    s->ambientGround = (Vector3){ 0.27f, 0.24f, 0.21f };
    Vector3 fogCol = s->fogColor;
    float fogStart = s->fogStart, fogRange = s->fogRange, fogMax = s->fogMax;
    float specK = 0.26f, rough = 0.42f;
    float sat = s->saturation, con = s->contrast, exposure = s->exposure;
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

    TraceLog(LOG_INFO, "Shadow engine ready: %d blocker slots (GPU sun map + BVH lamps)",
             SHADOW_MAX_BLOCKERS);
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
    TraceLog(LOG_INFO, "Shadow world: %.0f m half-extent (GPU sun map + BVH lamps)", limit);
}

void Shadow_SetQuality(ShadowMap* s, int quality) {
    if (!s || !s->available) return;
    if (quality < 0) quality = 0;
    if (quality > 3) quality = 3;
    s->quality = quality;
    s->enabled = (quality > 0);
    static const char* names[4] = {
        "off", "low (4-tap PCF)", "high (PCSS + contact AO)",
        "ultra (PCSS + wide contact AO)"
    };
    TraceLog(LOG_INFO, "Shadows: %s%s", names[quality],
             s->enabled ? " - GPU sun map + BVH lamp/AO" : " - lighting only");
}

// World grade (exposure/contrast/saturation) and optional lamp occlusion.
// Values are multipliers around 1.0; the defaults reproduce the historical
// look exactly. The program is bound only while the uniforms are uploaded;
// the values persist for every later lit draw.
void Shadow_SetGrade(ShadowMap* s, float exposure, float contrast, float saturation) {
    if (!s) return;
    s->exposure = 1.03f * ClampF(exposure, 0.5f, 1.5f);
    s->contrast = 1.08f * ClampF(contrast, 0.5f, 1.5f);
    s->saturation = 1.06f * ClampF(saturation, 0.0f, 1.5f);
    if (!s->available) return;
    rlDrawRenderBatchActive();
    rlEnableShader(s->litProg);
    if (s->locExposure >= 0)
        rlSetUniform(s->locExposure, &s->exposure, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locCon >= 0)
        rlSetUniform(s->locCon, &s->contrast, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locSat >= 0)
        rlSetUniform(s->locSat, &s->saturation, RL_SHADER_UNIFORM_FLOAT, 1);
    rlDisableShader();
    rlSetShader(rlGetShaderIdDefault(), rlGetShaderLocsDefault());
}

void Shadow_SetLampShadows(ShadowMap* s, bool on) {
    if (s) s->lampShadows = on;
}

void Shadow_SetSun(ShadowMap* s, Vector3 sunDir, Vector3 sunColor,
                   Vector3 ambientSky, Vector3 ambientGround) {
    if (!s) return;
    float len = Vector3Length(sunDir);
    s->sunDir = len > 1e-5f ? Vector3Scale(sunDir, 1.0f / len)
                           : (Vector3){ 0.0f, 1.0f, 0.0f };
    s->sunColor = sunColor;
    s->ambientSky = ambientSky;
    s->ambientGround = ambientGround;
}

void Shadow_SetBlockers(ShadowMap* s, const ShadowBlocker* blockers, int count) {
    if (!s || !s->blockerTex) return;
    if (count < 0) count = 0;
    if (count > SHADOW_MAX_BLOCKERS) count = SHADOW_MAX_BLOCKERS;

    float data[SHADOW_MAX_BVH_NODES*2*4];
    int nodes = BuildBlockerTexture(blockers, count, data);
    // Flush batched geometry first: rlUpdateTexture binds GL_TEXTURE_2D and
    // the pending batch may still be holding a font/prop texture on unit 0.
    rlDrawRenderBatchActive();
    if (nodes > 0) {
        rlUpdateTexture(s->blockerTex, 0, 0, 2, SHADOW_MAX_BVH_NODES,
                        RL_PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, data);
    }
    s->blockerCount = (nodes > 0) ? count : 0;
    s->bvhNodes = nodes;
}

void Shadow_RenderSunMap(ShadowMap* s, Camera3D cam,
                         const ShadowBlocker* blockers, int count) {
    if (!s || !s->sunAvailable || !blockers || count <= 0) return;
    if (count > SHADOW_MAX_BLOCKERS) count = SHADOW_MAX_BLOCKERS;

    // Fit the light's orthographic box to a tightened camera frustum. Fitting
    // the whole far plane of a 110-degree view made a >400 m box (~20 cm per
    // texel), so shadow edges went soft and stair-stepped. Pull the fit
    // distance in until the box half-width is at most `targetHalf` (~9 cm per
    // texel at 2048): wide FOVs trade only far-edge coverage for sharp
    // shadows where the player is actually looking.
    const float targetHalf = 95.0f;
    float farD = (s->worldLimit > 80.0f) ? 90.0f : 55.0f;
    const float nearD = 0.5f;
    float aspect = (GetScreenHeight() > 0)
        ? (float)GetScreenWidth() / (float)GetScreenHeight() : 1.0f;
    Vector3 fwd = Vector3Subtract(cam.target, cam.position);
    if (Vector3LengthSqr(fwd) < 1e-6f) fwd = (Vector3){ 0, 0, -1 };
    fwd = Vector3Normalize(fwd);
    Vector3 right = Vector3CrossProduct(fwd, cam.up);
    if (Vector3LengthSqr(right) < 1e-6f) right = (Vector3){ 1, 0, 0 };
    right = Vector3Normalize(right);
    Vector3 up = Vector3CrossProduct(right, fwd);
    Vector3 upHint = (fabsf(s->sunDir.y) > 0.98f) ? (Vector3){ 0, 0, 1 }
                                                 : (Vector3){ 0, 1, 0 };

    Vector3 corners[8];
    Matrix view = MatrixIdentity();
    float minX = 0.0f, maxX = 0.0f, minY = 0.0f, maxY = 0.0f;
    float minZ = 0.0f, maxZ = 0.0f;
    float half = 0.0f;
    for (int iter = 0; iter < 3; iter++) {
        int ci = 0;
        for (int f = 0; f < 2; f++) {
            float d = f ? farD : nearD;
            float hh = d * tanf(cam.fovy * 0.5f * DEG2RAD);
            float hw = hh * aspect;
            Vector3 c = Vector3Add(cam.position, Vector3Scale(fwd, d));
            corners[ci++] = Vector3Add(c, Vector3Add(Vector3Scale(right,  hw), Vector3Scale(up,  hh)));
            corners[ci++] = Vector3Add(c, Vector3Add(Vector3Scale(right, -hw), Vector3Scale(up,  hh)));
            corners[ci++] = Vector3Add(c, Vector3Add(Vector3Scale(right,  hw), Vector3Scale(up, -hh)));
            corners[ci++] = Vector3Add(c, Vector3Add(Vector3Scale(right, -hw), Vector3Scale(up, -hh)));
        }
        Vector3 center = Vector3Add(cam.position, Vector3Scale(fwd, farD * 0.5f));
        view = MatrixLookAt(Vector3Add(center, Vector3Scale(s->sunDir, 160.0f)),
                            center, upHint);
        minX = 1e9f; maxX = -1e9f; minY = 1e9f; maxY = -1e9f;
        minZ = 1e9f; maxZ = -1e9f;
        for (int i = 0; i < 8; i++) {
            Vector3 q = corners[i];
            float x = view.m0*q.x + view.m4*q.y + view.m8*q.z + view.m12;
            float y = view.m1*q.x + view.m5*q.y + view.m9*q.z + view.m13;
            float z = view.m2*q.x + view.m6*q.y + view.m10*q.z + view.m14;
            if (x < minX) minX = x;
            if (x > maxX) maxX = x;
            if (y < minY) minY = y;
            if (y > maxY) maxY = y;
            if (z < minZ) minZ = z;
            if (z > maxZ) maxZ = z;
        }
        half = fmaxf(maxX - minX, maxY - minY) * 0.5f;
        if (half <= targetHalf || farD <= 20.0f) break;
        farD = fmaxf(20.0f, farD * (targetHalf / half));
    }

    // Casters between the light and the visible frustum must still be inside
    // the depth range.
    minZ -= 100.0f;
    maxZ += 10.0f;
    float cx = (minX + maxX) * 0.5f;
    float cy = (minY + maxY) * 0.5f;
    if (half < 8.0f) half = 8.0f;
    // Snap the centre to whole texels to stop shadow shimmer while moving.
    float texel = (2.0f * half) / (float)SHADOW_SUNMAP_SIZE;
    cx = floorf(cx / texel) * texel;
    cy = floorf(cy / texel) * texel;
    half = ceilf(half / texel) * texel;
    Matrix proj = MatrixOrtho(cx - half, cx + half, cy - half, cy + half,
                              -maxZ, -minZ);
    s->sunVP = MatrixMultiply(view, proj);
    s->sunOrthoSize = 2.0f * half;
    s->sunDepthRange = maxZ - minZ;
    s->sunRight = (Vector3){ view.m0, view.m4, view.m8 };
    s->sunUp = (Vector3){ view.m1, view.m5, view.m9 };
    static bool fitLogged = false;
    if (!fitLogged) {
        fitLogged = true;
        TraceLog(LOG_INFO, "Sun shadow fit: far=%.1fm half=%.1fm texel=%.1fcm depth=%.0fm",
                 farD, half, texel * 100.0f, s->sunDepthRange);
    }

    rlDrawRenderBatchActive();
    unsigned int prevFbo = rlGetActiveFramebuffer();
    Matrix oldView = rlGetMatrixModelview();
    Matrix oldProj = rlGetMatrixProjection();

    rlEnableFramebuffer(s->sunFbo);
    rlViewport(0, 0, SHADOW_SUNMAP_SIZE, SHADOW_SUNMAP_SIZE);
    rlClearColor(255, 255, 255, 255);
    rlClearScreenBuffers();
    rlEnableDepthTest();
    rlEnableDepthMask();
    rlDisableColorBlend();
    rlDisableBackfaceCulling();
    rlSetShader(s->sunDepthProg, s->sunDepthLocs);
    rlSetMatrixModelview(view);
    rlSetMatrixProjection(proj);
    for (int i = 0; i < count; i++) {
        const Box* b = &blockers[i].box;
        if (b->halfExtents.x <= 0.0f || b->halfExtents.y <= 0.0f ||
            b->halfExtents.z <= 0.0f) continue;
        DrawCube(b->center, b->halfExtents.x * 2.0f, b->halfExtents.y * 2.0f,
                 b->halfExtents.z * 2.0f, WHITE);
    }
    rlDrawRenderBatchActive();
    rlDisableShader();
    rlSetShader(rlGetShaderIdDefault(), rlGetShaderLocsDefault());
    // Restore raylib's 2D defaults: the depth pass left depth testing on (which
    // would test the next 2D/3D draws against a stale depth buffer) and
    // blending off (which turns every alpha-blended glyph into a solid block).
    rlEnableColorBlend();
    rlDisableDepthTest();
    rlEnableDepthMask();
    rlSetMatrixModelview(oldView);
    rlSetMatrixProjection(oldProj);
    rlViewport(0, 0, GetScreenWidth(), GetScreenHeight());
    rlEnableFramebuffer(prevFbo);
}

void Shadow_ApplyLit(ShadowMap* s, Vector3 camPos, const PointLight* lights, int lightCount) {
    if (!s->available) return;
    rlSetShader(s->litProg, s->litLocs); // flushes pending default draws
    rlEnableShader(s->litProg);
    // Key light and its tangent basis change with the day/night clock.
    Vector3 sun = s->sunDir;
    if (s->locSunDir >= 0) rlSetUniform(s->locSunDir, &sun, RL_SHADER_UNIFORM_VEC3, 1);
    Vector3 sunTax = Vector3Normalize(Vector3Add(
        Vector3CrossProduct(sun, (Vector3){ 0.0f, 1.0f, 0.0f }),
        (Vector3){ 1e-4f, 0.0f, 0.0f }));
    Vector3 sunTax2 = Vector3CrossProduct(sun, sunTax);
    if (s->locSunTax >= 0) rlSetUniform(s->locSunTax, &sunTax, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locSunTax2 >= 0) rlSetUniform(s->locSunTax2, &sunTax2, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locSunColor >= 0)
        rlSetUniform(s->locSunColor, &s->sunColor, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locAmbSky >= 0)
        rlSetUniform(s->locAmbSky, &s->ambientSky, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locAmbGnd >= 0)
        rlSetUniform(s->locAmbGnd, &s->ambientGround, RL_SHADER_UNIFORM_VEC3, 1);
    // GPU sun shadow map (depth texture + light matrix). The ray path stays in
    // the shader as the fallback when the map is unavailable.
    float sunShadowOn = (s->enabled && s->sunAvailable) ? 1.0f : 0.0f;
    if (s->locSunShadowOn >= 0)
        rlSetUniform(s->locSunShadowOn, &sunShadowOn, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locSunMatrix >= 0) rlSetUniformMatrix(s->locSunMatrix, s->sunVP);
    if (s->locSunShadowTex >= 0 && s->sunDepthTex)
        rlSetUniformSampler(s->locSunShadowTex, s->sunDepthTex);
    if (s->locSunDepthRange >= 0)
        rlSetUniform(s->locSunDepthRange, &s->sunDepthRange, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locSunOrthoSize >= 0)
        rlSetUniform(s->locSunOrthoSize, &s->sunOrthoSize, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s->locSunRight >= 0)
        rlSetUniform(s->locSunRight, &s->sunRight, RL_SHADER_UNIFORM_VEC3, 1);
    if (s->locSunUp >= 0)
        rlSetUniform(s->locSunUp, &s->sunUp, RL_SHADER_UNIFORM_VEC3, 1);
    float shadowOn = (s->enabled) ? 1.0f : 0.0f;
    if (s->locShadowOn >= 0) rlSetUniform(s->locShadowOn, &shadowOn, RL_SHADER_UNIFORM_FLOAT, 1);
    float lampShadowOn = (s->enabled && s->lampShadows) ? 1.0f : 0.0f;
    if (s->locLampShadowOn >= 0)
        rlSetUniform(s->locLampShadowOn, &lampShadowOn, RL_SHADER_UNIFORM_FLOAT, 1);
    int quality = s->enabled ? s->quality : 0;
    if (s->locQuality >= 0) rlSetUniform(s->locQuality, &quality, RL_SHADER_UNIFORM_INT, 1);
    // The caller already applied the quality cap (nearest 16/64/208). The BVH
    // therefore contains exactly the leaves the old linear loop would test.
    int bvhNodes = s->enabled ? s->bvhNodes : 0;
    if (s->locBvhNodes >= 0) rlSetUniform(s->locBvhNodes, &bvhNodes, RL_SHADER_UNIFORM_INT, 1);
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
    if (s->sunDepthProg) { rlUnloadShaderProgram(s->sunDepthProg); s->sunDepthProg = 0; }
    if (s->sunFbo) {
        // rlUnloadFramebuffer deletes the depth attachment; the colour
        // attachment is ours to release.
        if (s->sunColorTex) rlUnloadTexture(s->sunColorTex);
        rlUnloadFramebuffer(s->sunFbo);
        s->sunFbo = 0;
        s->sunColorTex = 0;
        s->sunDepthTex = 0;
    }
    s->sunAvailable = false;
    s->available = false;
    s->enabled = false;
}
