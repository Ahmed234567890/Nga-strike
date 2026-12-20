#ifndef SHADOWS_H
#define SHADOWS_H

#include "common.h"

// Nga-Strike lighting engine v5 -- ray-traced shadows, ported from MC.
//
// MC does not rasterize a shadow map. Its shade pass marches a terrain
// heightfield and then tests the same ray against a small list of dynamic
// spheres/AABBs. Visibility is binary, and the sun fires two jittered rays for
// nearby pixels (one far away) so edges get a cheap penumbra.
//
// Nga-Strike's arena is flat, so the heightfield part collapses to nothing:
// every static structure is already an AABB. The lit shader therefore traces
// the sun/lamp ray directly against:
//
//   * up to SHADOW_MAX_BLOCKERS world boxes near the camera (collision boxes
//     plus classic tree canopies/masts),
//   * barrels plus pose-fitted actor silhouettes (head, torso, legs for
//     people; pelvis, chest, head, thighs and shins for ragdolls) whose
//     AABBs are uploaded every frame,
//
// using exactly MC's slab test. No depth map, no cube atlas, no shadow-pass
// draw calls. The boxes are packed into an SAH BVH every frame; the shader
// walks it stacklessly (each internal node stores the size of its subtree, so
// a missed cluster jumps past it in one step) and only slab-tests leaves it
// can reach. The result is exactly the same any-hit test as the old linear
// loop with far fewer AABB tests per ray. F6 / quality 0 still keeps the sun,
// ambient and lamp lighting; it only stops the visibility rays.
//
// LOW uses one ray over the nearest 16 blockers, HIGH uses MC's two jittered
// rays over the nearest 64, ULTRA keeps the two rays but uploads every nearby
// blocker (up to 208). Lamps always use one ray and are only traced when the
// receiver is inside the light radius.

#define SHADOW_MAX_LIGHTS        24
#define SHADOW_MAX_MAP_LIGHTS    12   // stable slots: barrels, street + accent lamps
#define SHADOW_MAX_BLOCKERS     208
// A balanced binary BVH over 208 leaves needs at most 415 nodes; round up so
// the texture height stays a power of two.
#define SHADOW_MAX_BVH_NODES    512
// GPU sun shadow map (depth texture). 2048^2 over a ~110 m ortho box gives
// roughly 5 cm per texel; PCF hides the remaining stair-stepping.
#define SHADOW_SUNMAP_SIZE     2048

typedef enum {
    SHADOW_QUAL_OFF   = 0,
    SHADOW_QUAL_LOW   = 1,   // 1 sun ray, nearest 16 blockers
    SHADOW_QUAL_HIGH  = 2,   // MC's 2 jittered rays, nearest 64
    SHADOW_QUAL_ULTRA = 3,   // MC's 2 rays, all nearby blockers (up to 208)
} ShadowQuality;

typedef struct {
    Vector3 pos;
    Vector3 color;    // colour * intensity (can exceed 1)
    float   radius;   // world-space falloff radius
} PointLight;

// A blocker can be visible to the sun, to lamps, or both. Barrel lamps sit on
// top of their own barrel, so that barrel is sun-only: otherwise its own body
// would swallow the whole pool.
#define SHADOW_BLOCKER_SUN   1
#define SHADOW_BLOCKER_LAMP  2

typedef struct {
    Box box;
    int flags;
} ShadowBlocker;

typedef struct {
    bool  enabled;        // user toggle (F6 / settings)
    bool  available;      // program + blocker texture alive
    int   quality;        // ShadowQuality
    float worldLimit;     // playable half-extent (diagnostics / future use)
    bool  fogEnabled;
    Vector3 fogColor;
    float fogStart, fogRange, fogMax;
    bool  lampShadows;    // trace lamp visibility rays (sun stays governed by enabled)
    float exposure, contrast, saturation; // world grade multipliers

    unsigned int litProg;   // forward lighting + ray-traced visibility
    int litLocs[32];

    unsigned int blockerTex; // 2 x SHADOW_MAX_BVH_NODES RGBA32F BVH nodes
    int blockerCount;        // leaf boxes (0 = no visibility rays)
    int bvhNodes;            // packed node count (traversal bound)

    int locSunDir;
    int locSunTax;    // sun tangent basis, precomputed on the CPU
    int locSunTax2;
    int locSunColor;
    int locAmbSky;
    int locAmbGnd;
    int locCamPos;
    int locShadowOn;
    int locLampShadowOn;
    int locQuality;
    int locBlockerTex;
    int locBvhNodes;
    int locFogOn;
    int locFogColor;
    int locFogStart;
    int locFogRange;
    int locFogMax;
    int locLightCount;
    int locLightPos;
    int locLightColor;
    int locLightRadius;
    int locSpecK;
    int locRough;
    int locSat;
    int locCon;
    int locExposure;

    Vector3 sunDir;   // world-space direction TO the sun (normalized)
    Vector3 sunColor; // colour * intensity, uploaded every frame
    Vector3 ambientSky;
    Vector3 ambientGround;

    // GPU sun shadow map (depth texture rasterised from the blocker AABBs).
    bool  sunAvailable;
    unsigned int sunFbo;
    unsigned int sunDepthTex;
    unsigned int sunColorTex;
    unsigned int sunDepthProg;
    int   sunDepthLocs[16];  // only RL_SHADER_LOC_MATRIX_MVP is filled
    Matrix sunVP;            // world -> light clip
    int   locSunShadowTex;
    int   locSunMatrix;
    int   locSunShadowOn;
} ShadowMap;

void Shadow_Init(ShadowMap* s);
void Shadow_Unload(ShadowMap* s);

// Distance fog / world extents.
void Shadow_SetFog(ShadowMap* s, float start, float range, float max);
void Shadow_SetWorldLimit(ShadowMap* s, float limit);

// Quality tier. quality 0 disables visibility rays, not lighting.
void Shadow_SetQuality(ShadowMap* s, int quality);

// World grade around the historical defaults (1.0 = unchanged) and the
// optional lamp visibility rays. Sun visibility is still governed by
// Shadow_SetQuality / the enabled flag.
void Shadow_SetGrade(ShadowMap* s, float exposure, float contrast, float saturation);
void Shadow_SetLampShadows(ShadowMap* s, bool on);
// Day/night: move the key light and re-tint sun/ambient. Applied on the next
// Shadow_ApplyLit (the light is uploaded per frame, not baked at init).
void Shadow_SetSun(ShadowMap* s, Vector3 sunDir, Vector3 sunColor,
                   Vector3 ambientSky, Vector3 ambientGround);

// Upload this frame's blockers. Called once before the lit pass; the boxes are
// packed into a BVH and read with texelFetch, so there is no uniform-array size
// limit and each ray tests only the nodes it can actually reach.
void Shadow_SetBlockers(ShadowMap* s, const ShadowBlocker* blockers, int count);

// GPU sun shadow pass: rasterises this frame's blocker boxes into a depth map
// from the sun's point of view. The orthographic light box is fitted to the
// camera frustum (and texel-snapped) so the map follows the view and stays
// sharp as the player turns. Call once per frame before the lit pass;
// Shadow_ApplyLit then samples it with PCF instead of walking the BVH for the
// sun. Lamp rays and the AO ray keep using the BVH.
void Shadow_RenderSunMap(ShadowMap* s, Camera3D cam,
                         const ShadowBlocker* blockers, int count);

// Bind the forward lighting program and upload sun, map lights and transient
// lights. Call Shadow_Release after the lit group.
void Shadow_ApplyLit(ShadowMap* s, Vector3 camPos, const PointLight* lights,
                     int lightCount);
void Shadow_Release(ShadowMap* s);

#endif
