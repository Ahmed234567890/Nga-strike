#ifndef WORLD_H
#define WORLD_H

#include "common.h"
#include <stdint.h>

// The world is still a list of axis-aligned boxes, but the playable bounds and
// the count are now per-map. Classic uses the original handcrafted layout;
// RANDOM and RANDOM 256 are deterministic, validated cover arenas.
#define WORLD_MAX_BOXES        384
#define WORLD_MAX_PLAYER_SPAWNS 4
#define WORLD_MAX_STREET_LAMPS   4
#define WORLD_MAX_ACCENT_LAMPS   2
#define WORLD_MAX_LAMPS         12

#define WORLD_MAX_GRASS        140
#define WORLD_MAX_ROCKS         18
#define WORLD_MAX_PEBBLES      120
#define WORLD_MAX_SITES         16

// Coarse navigation grid used by bots when direct steering gets stuck. It is
// derived from the collision boxes, never serialized, and rebuilt with the map.
#define WORLD_NAV_DIM          128
#define WORLD_NAV_NODES        (WORLD_NAV_DIM * WORLD_NAV_DIM)
#define WORLD_NAV_MAX_POINTS    96

typedef enum {
    WORLD_CLASSIC = 0,
    WORLD_RANDOM = 1,
    WORLD_RANDOM_256 = 2,
    WORLD_MODE_COUNT = 3,
} WorldMode;

typedef struct {
    WorldMode mode;
    uint32_t  seed;
    float     limit;       // playable half-extent (48 for 100x100, 128 for 256x256)
    float     groundSize;  // visual ground plane size

    Box       boxes[WORLD_MAX_BOXES];
    int       boxCount;

    Vector3   playerSpawns[WORLD_MAX_PLAYER_SPAWNS];
    Vector3   enemySpawns[MAX_ENEMIES];
    int       enemySpawnCount;

    Vector3   barrelSpots[MAX_BARRELS];
    int       barrelCount;

    Vector3   pickupSpots[MAX_PICKUPS];
    PickupType pickupTypes[MAX_PICKUPS];
    int       pickupCount;

    Vector3   streetLamps[WORLD_MAX_STREET_LAMPS];
    int       streetLampCount;
    Vector3   accentLamps[WORLD_MAX_ACCENT_LAMPS];
    int       accentLampCount;

    // Ground colour details. Stored with the map so a random map's scenery and
    // collision layout always describe the same place.
    Vector3   grass[WORLD_MAX_GRASS];
    float     grassSize[WORLD_MAX_GRASS];
    int       grassCount;
    Vector3   rocks[WORLD_MAX_ROCKS];
    float     rockSize[WORLD_MAX_ROCKS];
    int       rockCount;
    Vector3   pebbles[WORLD_MAX_PEBBLES];
    float     pebbleSize[WORLD_MAX_PEBBLES];
    int       pebbleCount;

    // Random-city layout metadata. Roads and block pads are drawn from these,
    // and siteKinds lets the renderer paint parks/plazas differently without
    // storing extra geometry. Both modes rebuild identically from seed.
    int       cityCols;
    float     cityCoords[4];
    float     cityBlockHalf;
    float     cityRoadHalf;
    float     cityEdgeRoad;
    unsigned char siteKinds[WORLD_MAX_SITES];
    int       siteCount;

    // Coarse walkability raster for bot path fallback. navCell is the world
    // size of one cell; cell centers are at -limit + (index + 0.5) * navCell.
    unsigned char navBlocked[WORLD_NAV_NODES];
    float     navCell;
    bool      navReady;
} WorldMap;

// Deterministically build a map. The same mode+seed always produces the exact
// same boxes, spawns, loot and scenery on host and client.
void World_Generate(WorldMap* map, WorldMode mode, uint32_t seed);

// FNV-1a over the gameplay-relevant layout. Hosts send this in welcome and
// snapshot metadata so clients can detect a deterministic-generation mismatch.
uint64_t World_LayoutHash(const WorldMap* map);

// Coarse A* fallback for bots. Returns the number of waypoints written to
// outPath (0 means already at the goal). The path excludes the start point and
// ends at the goal (or the nearest walkable cell to it).
int World_NavPath(const WorldMap* map, Vector3 from, Vector3 to,
                  Vector3* outPath, int maxPoints);

// Lit group: ground, props, boxes and generated scenery. Visibility is
// frustum-culled; the shadow blocker list is gathered separately so offscreen
// geometry still casts the same shadows.
void World_DrawLit(const WorldMap* map, float time, Camera3D cam);
// Unlit lines: drawn with the default shader.
void World_DrawGrid(const WorldMap* map);
void World_DrawSun(Vector3 camPos, Vector3 sunDir, Color tint, float intensity);
void World_DrawSky(float time, Vector3 camPos, float limit, Vector3 sunDir,
                   Color horizon, Color zenith, float starAlpha, float sunGlow);

// Shadow blockers: collision boxes near camPos plus the classic trees and
// tower beacon that are presentation-only. Results are sorted nearest-first
// and capped at maxCount so the ray-traced shader gets the most useful boxes.
int World_GatherShadowBlockers(const WorldMap* map, Vector3 camPos, float radius,
                               Box* out, int maxCount);

// Collision helpers
bool World_MoveCollides(Vector3 pos, Vector3 half, const Box* boxes, int count);
float World_RayHitBoxes(Ray ray, const Box* boxes, int count, Vector3* outPoint);
bool World_LOS(Vector3 from, Vector3 to, const Box* boxes, int count);
float World_GroundHeightAt(float x, float z, const Box* boxes, int count);

// Deterministic destructible-prop anchors (feet positions, y = half height).
// Derived from the already-validated barrel/pickup spots plus the map seed, so
// the physics model and the gameplay prop list agree without extra state.
int World_GatherPropSpots(const WorldMap* map, Vector3* out, int max);

#endif
