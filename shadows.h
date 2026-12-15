#ifndef SHADOWS_H
#define SHADOWS_H

#include "common.h"

// Nga-Strike lighting engine v4.
//
// The whole lighting path is now one coherent forward renderer:
//
//   pass 1  sun shadow map       -- depth from the key light, PCSS filtered.
//   pass 2  map-light cube atlas -- every map light (barrels, street lamps,
//                                   accent floods) owns six 90-degree faces,
//                                   baked once with the static world.
//   pass 3  actor cube atlas     -- every map light gets a second, per-frame
//                                   six-face atlas with moving actors and
//                                   loose props. The shader takes the darker
//                                   of static/dynamic occlusion, so actors
//                                   cast real shadows in every light pool.
//   pass 4  lit world            -- sun + all map lights + transient lights,
//                                   GGX specular, hemisphere ambient, contact
//                                   AO, height fog and filmic tonemapping.
//
// The map itself is small (6 barrels + 4 street lamps + 2 accent floods = 12
// emitters), so all 12 are uploaded and shadowed every frame. There is no
// "nearest N" culling and no two-lamp special case: every light object in the
// map has its own shadow globally. Transient lights (muzzle flashes, barrel
// blasts) fill the remaining slots and are lit without a cube map.
//
// If any program fails to compile, the engine falls back to the default
// raylib shader and the game still runs.

#define SHADOW_MAX_LIGHTS        24
#define SHADOW_MAX_BAKED_LAMPS   12
#define SHADOW_DYN_LAMPS         SHADOW_MAX_BAKED_LAMPS
#define SHADOW_LAMP_TILE         256
#define SHADOW_DYN_TILE          128

typedef enum {
    SHADOW_QUAL_OFF   = 0,
    SHADOW_QUAL_LOW   = 1,   // 1024, PCF
    SHADOW_QUAL_HIGH  = 2,   // 2048, PCSS
    SHADOW_QUAL_ULTRA = 3,   // 4096, wide PCSS
} ShadowQuality;

typedef struct {
    Vector3 pos;
    Vector3 color;    // colour * intensity (can exceed 1)
    float   radius;   // world-space falloff radius
    int     lampIndex; // >=0: map-light index with baked/dynamic cube maps
    int     dynSlot;   // >=0: per-frame actor atlas slot (same index)
} PointLight;

typedef struct {
    bool  enabled;        // user toggle (F6 / settings)
    bool  available;      // programs + render targets alive
    int   quality;        // ShadowQuality
    int   mapSize;
    float halfSize;       // sun ortho half-extent
    float focusDist;      // how far ahead of the camera the volume leans
    float worldLimit;     // playable half-extent
    bool  fogEnabled;
    Vector3 fogColor;
    float fogStart, fogRange, fogMax;

    RenderTexture2D rt;   // sun shadow map
    unsigned int depthProg; // sun depth (1 - z packing)
    unsigned int cubeProg;  // radial cube-face depth
    unsigned int litProg;   // forward lighting
    int depthLocs[32];
    int cubeLocs[32];
    int litLocs[32];

    int locLightVP;
    int locSunDir;
    int locSunColor;
    int locAmbSky;
    int locAmbGnd;
    int locCamPos;
    int locShadowMap;
    int locShadowOn;
    int locTexel;
    int locBias;
    int locNormOff;
    int locSoft;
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
    int locLampAtlas;
    int locLampMap;
    int locLampTiles;
    int locLampNear;
    int locLampFar;
    int locLampDynTex;
    int locLampDynTiles;
    int locLampDynSlot;
    int locPenK;
    int locPenMax;
    int locBlkStride;
    int locCubeNear;
    int locCubeFar;
    int locCubeLightPos;

    bool  lampShadows;
    RenderTexture2D lampRT;  // static cube atlas: 3 cols x 2*count rows
    int   lampCount;
    float lampNear, lampFar;
    Vector3 lampPos[SHADOW_MAX_BAKED_LAMPS];

    RenderTexture2D lampDynRT; // per-frame actor cube atlas, all map lights
    bool  lampDynReady;

    Matrix lightView;
    Matrix lightProj;
    Matrix lightVP;
    Matrix savedProj;
    Matrix savedView;
    Vector3 sunDir;   // world-space direction TO the sun (normalized)
} ShadowMap;

void Shadow_Init(ShadowMap* s);
void Shadow_Unload(ShadowMap* s);

// Distance fog / world extents.
void Shadow_SetFog(ShadowMap* s, float start, float range, float max);
void Shadow_SetWorldLimit(ShadowMap* s, float limit);

// Quality tier (recreates the sun map if needed). quality 0 disables shadows.
void Shadow_SetQuality(ShadowMap* s, int quality);

// Bake every static map light into its own six-face cube atlas. The caster
// callback draws the static world only; the fixtures themselves must be
// excluded so a lamp does not occlude its own pool.
typedef void (*ShadowCasterFn)(void* user);
void Shadow_BakeLamps(ShadowMap* s, const Vector3* lampPos, int count,
                      ShadowCasterFn drawCasters, void* user);

// Per-frame dynamic pass. drawActors receives the map-light index and its
// position so it can skip that light's own barrel/fixture. Every lamp gets a
// refreshed six-face atlas; there is no distance cutoff.
typedef void (*ShadowActorCasterFn)(void* user, int lampIndex, Vector3 lightPos);
void Shadow_UpdateLampDyn(ShadowMap* s, Vector3 camPos, const Vector3* lampPos,
                          int lampCount, ShadowActorCasterFn drawActors,
                          void* user);

// Dynamic slot for a map light, or -1 when the actor atlas is unavailable.
int Shadow_LampDynSlot(const ShadowMap* s, int lampIndex);

// Re-center the sun volume ahead of the camera (texel snapped).
void Shadow_UpdateLight(ShadowMap* s, Vector3 camPos, Vector3 camForward);

// Sun caster pass.
void Shadow_BeginCasterPass(ShadowMap* s);
void Shadow_EndCasterPass(ShadowMap* s);

// Bind the forward lighting program and upload sun, map lights and transient
// lights. Call Shadow_Release after the lit group.
void Shadow_ApplyLit(ShadowMap* s, Vector3 camPos, const PointLight* lights,
                     int lightCount);
void Shadow_Release(ShadowMap* s);

#endif
