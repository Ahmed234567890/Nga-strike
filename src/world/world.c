#include "world/world.h"
#include <string.h>

// Fixed classic-scenery trees. They live outside the collision box list (the
// player walks through the leaves), but both the renderer and the ray-traced
// shadow blocker gather need the same positions.
static const Vector3 kClassicTrees[10] = {
    { -44, 0, -8 }, { -44, 0, 8 }, { 44, 0, 6 }, { 44, 0, -8 },
    { -8, 0, -44 }, { 10, 0, -44 }, { -12, 0, 44 }, { 8, 0, 44 },
    { -44, 0, -34 }, { 44, 0, 36 },
};

// ---- helpers (opaque-first rendering to avoid sort flicker) ----
static Color MixCol(Color a, Color b, float t) {
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    return (Color){
        (unsigned char)(a.r + (b.r - a.r) * t),
        (unsigned char)(a.g + (b.g - a.g) * t),
        (unsigned char)(a.b + (b.b - a.b) * t),
        255
    };
}

static Color FogShade(Color base, float dist) {
    // aerial perspective toward horizon color, opaque (no blending bugs)
    float f = (dist - 42.0f) / 65.0f;
    if (f < 0) f = 0;
    if (f > 0.75f) f = 0.75f;
    Color sky = { 170, 200, 225, 255 };
    return MixCol(base, sky, f);
}

static Color LightTop(Color base) {
    return (Color){
        (unsigned char)fminf(255, base.r * 1.14f + 10),
        (unsigned char)fminf(255, base.g * 1.14f + 10),
        (unsigned char)fminf(255, base.b * 1.14f + 8),
        255
    };
}

static void World_Classic(WorldMap* map) {
    Color colConcrete  = (Color){ 120, 115, 105, 255 };
    Color colConcrete2 = (Color){ 140, 135, 125, 255 };
    Color colWood      = (Color){ 130,  80,  50, 255 };
    Color colWoodDark  = (Color){  70,  40,  22, 255 };
    Color colWoodCrate = (Color){ 120,  80,  50, 255 };
    Color colPillar    = (Color){ 110, 100,  90, 255 };
    Color colRailing   = (Color){  60,  58,  54, 255 };

    Box b[] = {
        // --- arena boundary ---
        { {   0, 3, -50 }, { 50, 3, 0.5 }, colConcrete },
        { {   0, 3,  50 }, { 50, 3, 0.5 }, colConcrete },
        { {  50, 3,   0 }, { 0.5, 3, 50 }, colConcrete },
        { { -50, 3,   0 }, { 0.5, 3, 50 }, colConcrete },

        // --- central signal tower: column, observation deck, mast ---
        { { 0, 3.10, 0 }, { 1.60, 3.10, 1.60 }, colPillar },
        { { 0, 6.35, 0 }, { 2.30, 0.15, 2.30 }, colConcrete2 },
        { { 0, 8.20, 0 }, { 0.22, 1.70, 0.22 }, colRailing },
        { { -3.0, 0.45, -3.0 }, { 0.70, 0.45, 0.70 }, (Color){ 122, 110, 82, 255 } },
        { {  3.0, 0.45, -3.0 }, { 0.70, 0.45, 0.70 }, (Color){ 122, 110, 82, 255 } },
        { {  3.0, 0.45,  3.0 }, { 0.70, 0.45, 0.70 }, (Color){ 122, 110, 82, 255 } },
        { { -3.0, 0.45,  3.0 }, { 0.70, 0.45, 0.70 }, (Color){ 122, 110, 82, 255 } },

        // --- north-west hangar: doors open toward the centre ---
        { { -27.0, 1.90, -33.0 }, { 6.50, 1.90, 0.30 }, colWood },
        { { -33.5, 1.90, -27.5 }, { 0.30, 1.90, 5.80 }, colWood },
        { { -31.25, 1.90, -22.0 }, { 2.25, 1.90, 0.30 }, colWood },
        { { -22.75, 1.90, -22.0 }, { 2.25, 1.90, 0.30 }, colWood },
        { { -20.5, 1.90, -31.25 }, { 0.30, 1.90, 2.25 }, colWood },
        { { -20.5, 1.90, -22.75 }, { 0.30, 1.90, 2.25 }, colWood },
        { { -27.0, 3.95, -27.5 }, { 7.00, 0.15, 6.50 }, colWoodDark },
        { { -30.5, 0.75, -30.5 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { -30.5, 2.25, -30.5 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { -23.0, 0.75, -30.5 }, { 0.75, 0.75, 0.75 }, colWoodCrate },

        // --- south-east hangar: mirror of the north-west ---
        { { 27.0, 1.90, 33.0 }, { 6.50, 1.90, 0.30 }, colWood },
        { { 33.5, 1.90, 27.5 }, { 0.30, 1.90, 5.80 }, colWood },
        { { 31.25, 1.90, 22.0 }, { 2.25, 1.90, 0.30 }, colWood },
        { { 22.75, 1.90, 22.0 }, { 2.25, 1.90, 0.30 }, colWood },
        { { 20.5, 1.90, 31.25 }, { 0.30, 1.90, 2.25 }, colWood },
        { { 20.5, 1.90, 22.75 }, { 0.30, 1.90, 2.25 }, colWood },
        { { 27.0, 3.95, 27.5 }, { 7.00, 0.15, 6.50 }, colWoodDark },
        { { 30.5, 0.75, 30.5 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { 30.5, 2.25, 30.5 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { 23.0, 0.75, 30.5 }, { 0.75, 0.75, 0.75 }, colWoodCrate },

        // --- north-east container yard: two containers in an L ---
        { { 26.0, 1.30, -33.0 }, { 3.00, 1.30, 1.20 }, (Color){ 46, 86, 120, 255 } },
        { { 33.0, 1.30, -28.0 }, { 1.20, 1.30, 3.00 }, (Color){ 128, 52, 44, 255 } },
        { { 23.5, 0.75, -28.0 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { 23.5, 2.25, -28.0 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { 29.5, 0.75, -26.0 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { 28.0, 0.60, -23.0 }, { 1.80, 0.60, 0.25 }, colConcrete2 },
        { { 22.0, 0.70, -25.0 }, { 1.10, 0.70, 0.50 }, (Color){ 52, 78, 60, 255 } },
        { { 22.0, 1.42, -25.0 }, { 1.15, 0.06, 0.55 }, (Color){ 40, 60, 46, 255 } },

        // --- south-west container yard: mirror of the north-east ---
        { { -26.0, 1.30, 33.0 }, { 3.00, 1.30, 1.20 }, (Color){ 46, 86, 120, 255 } },
        { { -33.0, 1.30, 28.0 }, { 1.20, 1.30, 3.00 }, (Color){ 128, 52, 44, 255 } },
        { { -23.5, 0.75, 28.0 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { -23.5, 2.25, 28.0 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { -29.5, 0.75, 26.0 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { -28.0, 0.60, 23.0 }, { 1.80, 0.60, 0.25 }, colConcrete2 },
        { { -22.0, 0.70, 25.0 }, { 1.10, 0.70, 0.50 }, (Color){ 52, 78, 60, 255 } },
        { { -22.0, 1.42, 25.0 }, { 1.15, 0.06, 0.55 }, (Color){ 40, 60, 46, 255 } },

        // --- staggered concrete cover on the four centre lanes ---
        { { -2.5, 0.60, -14.0 }, { 2.20, 0.60, 0.30 }, colConcrete2 },
        { {  2.0, 0.60,  -9.0 }, { 1.50, 0.60, 0.30 }, colConcrete2 },
        { {  2.5, 0.60,  14.0 }, { 2.20, 0.60, 0.30 }, colConcrete2 },
        { { -2.0, 0.60,   9.0 }, { 1.50, 0.60, 0.30 }, colConcrete2 },
        { { 14.0, 0.60,   2.5 }, { 0.30, 0.60, 2.20 }, colConcrete2 },
        { {  9.0, 0.60,  -2.0 }, { 0.30, 0.60, 1.50 }, colConcrete2 },
        { { -14.0, 0.60, -2.5 }, { 0.30, 0.60, 2.20 }, colConcrete2 },
        { { -9.0, 0.60,   2.0 }, { 0.30, 0.60, 1.50 }, colConcrete2 },

        // --- spawn gates: flanking barriers keep the centre line open ---
        { {  -5.0, 0.65, -36.0 }, { 1.90, 0.65, 0.35 }, colConcrete },
        { {   5.0, 0.65, -36.0 }, { 1.90, 0.65, 0.35 }, colConcrete },
        { {  -5.0, 0.65,  36.0 }, { 1.90, 0.65, 0.35 }, colConcrete },
        { {   5.0, 0.65,  36.0 }, { 1.90, 0.65, 0.35 }, colConcrete },
        { {  36.0, 0.65,  -5.0 }, { 0.35, 0.65, 1.90 }, colConcrete },
        { {  36.0, 0.65,   5.0 }, { 0.35, 0.65, 1.90 }, colConcrete },
        { { -36.0, 0.65,  -5.0 }, { 0.35, 0.65, 1.90 }, colConcrete },
        { { -36.0, 0.65,   5.0 }, { 0.35, 0.65, 1.90 }, colConcrete },
        { {  16.0, 0.75,  16.0 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { -16.0, 0.75, -16.0 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { {  16.0, 0.75, -16.0 }, { 0.75, 0.75, 0.75 }, colWoodCrate },
        { { -16.0, 0.75,  16.0 }, { 0.75, 0.75, 0.75 }, colWoodCrate },

        // --- accent floods mounted on the north and south walls ---
        { { -26.0, 3.20, -49.36 }, { 1.60, 0.50, 0.14 }, (Color){ 150, 232, 255, 255 } },
        { {  26.0, 3.20,  49.36 }, { 1.60, 0.50, 0.14 }, (Color){ 190, 182, 255, 255 } },
    };

    int n = (int)(sizeof(b) / sizeof(b[0]));
    if (n > WORLD_MAX_BOXES) n = WORLD_MAX_BOXES;
    for (int i = 0; i < n; i++) map->boxes[i] = b[i];
    map->boxCount = n;

    // Metadata used by spawning, loot, lighting and net sync. The layout is
    // point-symmetric: each spawn, yard, hangar and lane has a mirror.
    Vector3 players[WORLD_MAX_PLAYER_SPAWNS] = {
        {   0.0f, 0.0f, -42.0f }, {  42.0f, 0.0f,   0.0f },
        {   0.0f, 0.0f,  42.0f }, { -42.0f, 0.0f,   0.0f },
    };
    for (int i = 0; i < WORLD_MAX_PLAYER_SPAWNS; i++) map->playerSpawns[i] = players[i];

    Vector3 enemies[MAX_ENEMIES] = {
        { -27.0f, 0.9f, -17.0f }, {  27.0f, 0.9f,  17.0f },
        {  18.0f, 0.9f, -27.0f }, { -18.0f, 0.9f,  27.0f },
        {  35.0f, 0.9f, -10.0f }, { -35.0f, 0.9f,  10.0f },
    };
    for (int i = 0; i < MAX_ENEMIES; i++) map->enemySpawns[i] = enemies[i];
    map->enemySpawnCount = MAX_ENEMIES;

    Vector3 barrels[MAX_BARRELS] = {
        { -8, 0, 6 }, { 8, 0, -6 }, { -18, 0, 14 },
        { 18, 0, -14 }, { -20, 0, -5 }, { 20, 0, 5 },
    };
    for (int i = 0; i < MAX_BARRELS; i++) map->barrelSpots[i] = barrels[i];
    map->barrelCount = MAX_BARRELS;

    Vector3 pickups[MAX_PICKUPS] = {
        { -27.0f, 1.0f, -29.0f }, { 27.0f, 1.0f, 29.0f },
        {  26.0f, 1.0f, -27.0f }, { -26.0f, 1.0f, 27.0f },
        {   5.0f, 1.0f, -16.0f }, { -5.0f, 1.0f, 16.0f },
        {   5.0f, 1.0f,   5.0f }, { -5.0f, 1.0f, -5.0f },
    };
    PickupType kinds[MAX_PICKUPS] = {
        PICKUP_HEALTH, PICKUP_HEALTH, PICKUP_AMMO, PICKUP_AMMO,
        PICKUP_AMMO, PICKUP_AMMO, PICKUP_HEALTH, PICKUP_AMMO,
    };
    for (int i = 0; i < 8; i++) {
        map->pickupSpots[i] = pickups[i];
        map->pickupTypes[i] = kinds[i];
    }
    map->pickupCount = 8;

    Vector3 street[WORLD_MAX_STREET_LAMPS] = {
        { -14, 4.6f, -14 }, { 14, 4.6f, -14 }, { -14, 4.6f, 14 }, { 14, 4.6f, 14 },
    };
    for (int i = 0; i < WORLD_MAX_STREET_LAMPS; i++) map->streetLamps[i] = street[i];
    map->streetLampCount = WORLD_MAX_STREET_LAMPS;

    Vector3 accents[WORLD_MAX_ACCENT_LAMPS] = {
        { -26, 3.2f, -48.8f }, { 26, 3.2f, 48.8f },
    };
    for (int i = 0; i < WORLD_MAX_ACCENT_LAMPS; i++) map->accentLamps[i] = accents[i];
    map->accentLampCount = WORLD_MAX_ACCENT_LAMPS;

    map->mode = WORLD_CLASSIC;
    map->seed = 0;
    map->limit = 48.0f;
    map->groundSize = GROUND_SIZE;
}

// ---------------------------------------------------------------------------
// Deterministic random arenas
// ---------------------------------------------------------------------------

typedef struct {
    float x, z, r;
} ReservedSpot;

static uint32_t s_rng;

static uint32_t RngU32(void) {
    // mulberry32: small, deterministic and good enough for 2D layout.
    uint32_t z = (s_rng += 0x9E3779B9u);
    z ^= z >> 16;
    z *= 0x7FEB352Du;
    z ^= z >> 15;
    z *= 0x846CA68Bu;
    z ^= z >> 16;
    return z;
}

static float RngF(float a, float b) {
    return a + (b - a) * (float)(RngU32() >> 8) * (1.0f / 16777216.0f);
}

static int RngI(int a, int b) {
    if (b <= a) return a;
    return a + (int)(RngU32() % (uint32_t)(b - a + 1));
}

static bool BoxesOverlapExpanded(Box a, Box b, float clearance) {
    return fabsf(a.center.x - b.center.x) < a.halfExtents.x + b.halfExtents.x + clearance &&
           fabsf(a.center.y - b.center.y) < a.halfExtents.y + b.halfExtents.y + clearance &&
           fabsf(a.center.z - b.center.z) < a.halfExtents.z + b.halfExtents.z + clearance;
}

static bool BoxClearOfReserved(Box b, const ReservedSpot* zones, int zoneCount, float clearance) {
    for (int i = 0; i < zoneCount; i++) {
        float dx = fabsf(b.center.x - zones[i].x) - b.halfExtents.x;
        float dz = fabsf(b.center.z - zones[i].z) - b.halfExtents.z;
        if (dx < 0) dx = 0;
        if (dz < 0) dz = 0;
        float rr = zones[i].r + clearance;
        if (dx * dx + dz * dz < rr * rr) return false;
    }
    return true;
}

static bool BoxInsideBounds(Box b, float limit) {
    return fabsf(b.center.x) + b.halfExtents.x < limit - 1.5f &&
           fabsf(b.center.z) + b.halfExtents.z < limit - 1.5f;
}

static void AddBox(WorldMap* map, Box b) {
    if (map->boxCount >= WORLD_MAX_BOXES) return;
    map->boxes[map->boxCount++] = b;
}

static void Reserve(ReservedSpot* zones, int* count, Vector3 p, float radius) {
    if (*count >= 128) return;
    zones[*count] = (ReservedSpot){ p.x, p.z, radius };
    (*count)++;
}

static bool PointClearOfReserved(float x, float z, const ReservedSpot* zones, int count, float radius) {
    for (int i = 0; i < count; i++) {
        float dx = x - zones[i].x, dz = z - zones[i].z;
        float rr = zones[i].r + radius;
        if (dx * dx + dz * dz < rr * rr) return false;
    }
    return true;
}

static bool ConnectivityOk(const WorldMap* map) {
    enum { GRID_MAX = 130 };
    static unsigned char blocked[GRID_MAX * GRID_MAX];
    static unsigned char seen[GRID_MAX * GRID_MAX];
    static int queue[GRID_MAX * GRID_MAX];
    const float cell = 2.0f;
    const float start = -map->limit + 2.0f;
    int n = (int)((2.0f * (map->limit - 2.0f)) / cell);
    if (n > GRID_MAX) n = GRID_MAX;
    if (n < 8) return false;
    memset(blocked, 0, (size_t)n * n);
    memset(seen, 0, (size_t)n * n);

    for (int z = 0; z < n; z++) {
        for (int x = 0; x < n; x++) {
            float wx = start + ((float)x + 0.5f) * cell;
            float wz = start + ((float)z + 0.5f) * cell;
            Vector3 p = { wx, 0.9f, wz };
            Vector3 half = { 0.42f, 0.85f, 0.42f };
            blocked[z * n + x] = World_MoveCollides(p, half, map->boxes, map->boxCount) ? 1 : 0;
        }
    }

    int sx = (int)(((map->playerSpawns[0].x) - start) / cell);
    int sz = (int)(((map->playerSpawns[0].z) - start) / cell);
    if (sx < 0 || sz < 0 || sx >= n || sz >= n) return false;
    int head = 0, tail = 0;
    if (blocked[sz * n + sx]) return false;
    seen[sz * n + sx] = 1;
    queue[tail++] = sz * n + sx;
    const int dirs[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    while (head < tail) {
        int id = queue[head++];
        int cx = id % n, cz = id / n;
        for (int d = 0; d < 4; d++) {
            int nx = cx + dirs[d][0], nz = cz + dirs[d][1];
            if (nx < 0 || nz < 0 || nx >= n || nz >= n) continue;
            int ni = nz * n + nx;
            if (seen[ni] || blocked[ni]) continue;
            seen[ni] = 1;
            queue[tail++] = ni;
        }
    }

    // Every spawn, barrel, lamp and loot point must be reachable from player 0.
    Vector3 checks[4 + MAX_ENEMIES + MAX_BARRELS + MAX_PICKUPS + WORLD_MAX_STREET_LAMPS];
    int cc = 0;
    for (int i = 0; i < WORLD_MAX_PLAYER_SPAWNS; i++) checks[cc++] = map->playerSpawns[i];
    for (int i = 0; i < map->enemySpawnCount; i++) checks[cc++] = map->enemySpawns[i];
    for (int i = 0; i < map->barrelCount; i++) checks[cc++] = map->barrelSpots[i];
    for (int i = 0; i < map->pickupCount; i++) checks[cc++] = map->pickupSpots[i];
    for (int i = 0; i < map->streetLampCount; i++) checks[cc++] = map->streetLamps[i];
    for (int i = 0; i < cc; i++) {
        int cx = (int)((checks[i].x - start) / cell);
        int cz = (int)((checks[i].z - start) / cell);
        bool found = false;
        for (int dz = -2; dz <= 2 && !found; dz++) {
            for (int dx = -2; dx <= 2 && !found; dx++) {
                int x = cx + dx, z = cz + dz;
                if (x < 0 || z < 0 || x >= n || z >= n) continue;
                if (seen[z * n + x]) found = true;
            }
        }
        if (!found) return false;
    }
    return true;
}

static bool CoverCandidateOk(const WorldMap* map, const Box* cand, int n,
                              const ReservedSpot* zones, int zoneCount) {
    for (int i = 0; i < n; i++) {
        if (!BoxInsideBounds(cand[i], map->limit)) return false;
        if (!BoxClearOfReserved(cand[i], zones, zoneCount, 0.55f)) return false;
        for (int j = 0; j < map->boxCount; j++) {
            float gap = 0.65f;
            if (BoxesOverlapExpanded(cand[i], map->boxes[j], gap)) return false;
        }
        // Site plans deliberately stack and attach pieces (roof lips, canopies,
        // rooftop units). Exact contact is not an intersection, and 24-bit
        // float rounding can turn a shared face into a 1e-7 m "overlap", so
        // allow a small negative tolerance for intra-plan checks.
        for (int j = i + 1; j < n; j++) {
            if (BoxesOverlapExpanded(cand[i], cand[j], -0.02f)) return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Random city generator
//
// The layout is a road grid with a designed site in every block. Sites are
// built inside their block footprint, gates face the surrounding streets and
// the centre of every road stays clear. That means connectivity is guaranteed
// by construction instead of being rescued by scattering filler cover.
// ---------------------------------------------------------------------------

typedef struct {
    bool large;
    int cols;
    float coords[4];
    float blockHalf;
    float siteHalf;
    float roadHalf;
    float edgeRoad;
} CityLayout;

typedef struct {
    Box boxes[40];
    int n;
    Vector3 gates[8];
    int gateCount;
    Vector3 loot[4];
    int lootCount;
} SitePlan;

typedef struct {
    Vector3 p;
    int alongZ;
} CurbSpot;

static CityLayout CityLayout_For(WorldMode mode) {
    CityLayout c;
    memset(&c, 0, sizeof(c));
    c.large = (mode == WORLD_RANDOM_256);
    c.cols = c.large ? 4 : 3;
    if (c.large) {
        c.coords[0] = -96.0f; c.coords[1] = -32.0f;
        c.coords[2] = 32.0f;  c.coords[3] = 96.0f;
        c.blockHalf = 25.0f;
        c.siteHalf = 23.0f;
        c.roadHalf = 7.0f;
        c.edgeRoad = 124.5f;
    } else {
        c.coords[0] = -30.0f; c.coords[1] = 0.0f; c.coords[2] = 30.0f;
        c.blockHalf = 11.0f;
        c.siteHalf = 9.2f;
        c.roadHalf = 4.0f;
        c.edgeRoad = 44.5f;
    }
    return c;
}

static int CityRoads(const CityLayout* city, float* out) {
    int n = city->cols - 1;
    for (int i = 0; i < n; i++) out[i] = (city->coords[i] + city->coords[i + 1]) * 0.5f;
    return n;
}

static bool OpenSpot(const WorldMap* map, Vector3 p, float radius,
                     const ReservedSpot* zones, int zoneCount, float clearance) {
    p.y = 0.9f;
    Vector3 half = { radius, 0.9f, radius };
    if (World_MoveCollides(p, half, map->boxes, map->boxCount)) return false;
    if (!PointClearOfReserved(p.x, p.z, zones, zoneCount, clearance)) return false;
    if (fabsf(p.x) < 3.0f && fabsf(p.z) < 3.0f) return false;
    return true;
}

// ---- site plan primitives -------------------------------------------------

static void SiteAdd(SitePlan* s, Vector3 center, Vector3 half, Color color) {
    if (s->n >= (int)(sizeof(s->boxes) / sizeof(s->boxes[0]))) return;
    s->boxes[s->n++] = (Box){ center, half, color };
}

static void SiteGate(SitePlan* s, Vector3 p) {
    if (s->gateCount >= (int)(sizeof(s->gates) / sizeof(s->gates[0]))) return;
    s->gates[s->gateCount++] = p;
}

static void SiteLoot(SitePlan* s, Vector3 p) {
    if (s->lootCount >= (int)(sizeof(s->loot) / sizeof(s->loot[0]))) return;
    p.y = 1.0f;
    s->loot[s->lootCount++] = p;
}

static void SiteWallX(SitePlan* s, float x0, float x1, float z, float t, float h, Color c) {
    if (x1 - x0 < 0.35f) return;
    SiteAdd(s, (Vector3){ (x0 + x1) * 0.5f, h * 0.5f, z },
            (Vector3){ (x1 - x0) * 0.5f, h * 0.5f, t * 0.5f }, c);
}

static void SiteWallZ(SitePlan* s, float x, float z0, float z1, float t, float h, Color c) {
    if (z1 - z0 < 0.35f) return;
    SiteAdd(s, (Vector3){ x, h * 0.5f, (z0 + z1) * 0.5f },
            (Vector3){ t * 0.5f, h * 0.5f, (z1 - z0) * 0.5f }, c);
}

// Builds four perimeter walls with optional gate openings. Side 0/1 are the
// -Z/+Z walls (running along X); side 2/3 are the -X/+X walls (running along Z).
static void SiteRect(SitePlan* s, Vector3 c, float hx, float hz, float t, float h,
                     int gateMask, float gateW, Color col) {
    for (int side = 0; side < 4; side++) {
        bool alongX = (side < 2);
        float a = alongX ? c.x - hx : c.z - hz + t;
        float b = alongX ? c.x + hx : c.z + hz - t;
        if (b - a < 0.4f) continue;
        float fixed = alongX
            ? c.z + ((side == 0) ? -hz : hz)
            : c.x + ((side == 2) ? -hx : hx);
        if (gateMask & (1 << side)) {
            float span = b - a;
            float gw = gateW;
            if (gw > span * 0.78f) gw = span * 0.78f;
            float gc = (a + b) * 0.5f + RngF(-span * 0.16f, span * 0.16f);
            if (alongX) {
                SiteWallX(s, a, gc - gw * 0.5f, fixed, t, h, col);
                SiteWallX(s, gc + gw * 0.5f, b, fixed, t, h, col);
                SiteGate(s, (Vector3){ gc, 0.0f, fixed });
            } else {
                SiteWallZ(s, fixed, a, gc - gw * 0.5f, t, h, col);
                SiteWallZ(s, fixed, gc + gw * 0.5f, b, t, h, col);
                SiteGate(s, (Vector3){ fixed, 0.0f, gc });
            }
        } else if (alongX) {
            SiteWallX(s, a, b, fixed, t, h, col);
        } else {
            SiteWallZ(s, fixed, a, b, t, h, col);
        }
    }
}

static void SiteCrateStack(SitePlan* s, Vector3 at, bool alongX, Color col) {
    const float half = 0.75f;
    const float gap = 0.02f;
    int count = RngI(1, 2);
    for (int i = 0; i < count; i++) {
        float off = (count == 1) ? 0.0f : (i == 0 ? -1.0f : 1.0f) * (half + gap * 0.5f);
        SiteAdd(s, (Vector3){ at.x + (alongX ? off : 0.0f), half,
                              at.z + (alongX ? 0.0f : off) },
                (Vector3){ half, half, half }, col);
    }
    if (RngI(0, 1) == 0) {
        SiteAdd(s, (Vector3){ at.x, half * 3.0f + gap, at.z },
                (Vector3){ half, half, half }, col);
    }
}

static void SiteCompound(SitePlan* s, Vector3 c, float H, bool large) {
    Color wall = (Color){ 118, 112, 102, 255 };
    Color wall2 = (Color){ 139, 133, 122, 255 };
    Color wood = (Color){ 118, 78, 46, 255 };
    float h = H * RngF(0.84f, 0.96f);
    float wh = large ? RngF(3.5f, 4.4f) : RngF(3.0f, 3.8f);
    int gateSide = RngI(0, 3);
    int gateMask = (1 << gateSide) | (1 << ((gateSide + 2) & 3));
    float gw = large ? RngF(6.4f, 7.8f) : RngF(4.6f, 5.6f);
    SiteRect(s, c, h, h, 0.72f, wh, gateMask, gw, wall);
    bool gatesAlongZ = (gateSide < 2);
    // A small solid guardhouse gives compounds a building silhouette and a
    // hard piece of interior cover instead of leaving a bare walled yard.
    float ghx = large ? 2.2f : 1.5f;
    float ghz = large ? 1.8f : 1.3f;
    float ghh = large ? 1.6f : 1.25f;
    float gx = gatesAlongZ ? c.x + h * 0.70f : c.x - h * 0.70f;
    float gz = gatesAlongZ ? c.z + h * 0.70f : c.z - h * 0.70f;
    SiteAdd(s, (Vector3){ gx, ghh, gz }, (Vector3){ ghx, ghh, ghz }, wall2);
    SiteAdd(s, (Vector3){ gx, ghh * 2.0f + 0.11f, gz },
            (Vector3){ ghx + 0.18f, 0.07f, ghz + 0.18f }, wall);
    if (gatesAlongZ) {
        SiteCrateStack(s, (Vector3){ c.x - h * 0.55f, 0.0f, c.z - h * 0.50f },
                       false, wood);
        SiteCrateStack(s, (Vector3){ c.x + h * 0.55f, 0.0f, c.z + h * 0.25f },
                       true, wood);
        SiteAdd(s, (Vector3){ c.x + h * 0.55f, 0.45f, c.z - h * 0.62f },
                (Vector3){ h * 0.22f, 0.45f, 0.45f }, wall2);
        SiteLoot(s, (Vector3){ c.x - h * 0.56f, 0.0f, c.z + h * 0.55f });
        SiteLoot(s, (Vector3){ c.x + h * 0.56f, 0.0f, c.z });
    } else {
        SiteCrateStack(s, (Vector3){ c.x - h * 0.25f, 0.0f, c.z - h * 0.55f },
                       true, wood);
        SiteCrateStack(s, (Vector3){ c.x + h * 0.25f, 0.0f, c.z + h * 0.55f },
                       false, wood);
        SiteAdd(s, (Vector3){ c.x - h * 0.55f, 0.45f, c.z + h * 0.55f },
                (Vector3){ 0.45f, 0.45f, h * 0.22f }, wall2);
        SiteLoot(s, (Vector3){ c.x + h * 0.55f, 0.0f, c.z - h * 0.56f });
        SiteLoot(s, (Vector3){ c.x, 0.0f, c.z + h * 0.56f });
    }
}

static void SiteWarehouse(SitePlan* s, Vector3 c, float H, bool large) {
    Color wall = (Color){ 93, 99, 104, 255 };
    Color wall2 = (Color){ 116, 120, 124, 255 };
    Color wood = (Color){ 122, 82, 48, 255 };
    float hx = H * RngF(0.86f, 0.96f);
    float hz = H * RngF(0.66f, 0.82f);
    if (RngI(0, 1)) { float t = hx; hx = hz; hz = t; }
    float wh = large ? RngF(4.2f, 5.2f) : RngF(3.5f, 4.2f);
    int gateSide = RngI(0, 3);
    int gateMask = (1 << gateSide) | (1 << ((gateSide + 2) & 3));
    float gw = large ? RngF(6.0f, 7.4f) : RngF(4.2f, 5.2f);
    SiteRect(s, c, hx, hz, 0.80f, wh, gateMask, gw, wall);
    bool gatesAlongZ = (gateSide < 2);
    if (gatesAlongZ) {
        SiteCrateStack(s, (Vector3){ c.x - hx * 0.55f, 0.0f, c.z - hz * 0.34f },
                       false, wood);
        SiteCrateStack(s, (Vector3){ c.x + hx * 0.55f, 0.0f, c.z + hz * 0.34f },
                       true, wood);
        SiteCrateStack(s, (Vector3){ c.x - hx * 0.55f, 0.0f, c.z + hz * 0.34f },
                       false, wood);
        SiteAdd(s, (Vector3){ c.x + hx * 0.86f, 0.6f, c.z },
                (Vector3){ 0.34f, 0.6f, hz * 0.30f }, wall2);
        SiteLoot(s, (Vector3){ c.x, 0.0f, c.z });
        SiteLoot(s, (Vector3){ c.x, 0.0f, c.z + hz * 0.55f });
    } else {
        SiteCrateStack(s, (Vector3){ c.x - hx * 0.34f, 0.0f, c.z - hz * 0.55f },
                       true, wood);
        SiteCrateStack(s, (Vector3){ c.x + hx * 0.34f, 0.0f, c.z + hz * 0.55f },
                       false, wood);
        SiteCrateStack(s, (Vector3){ c.x + hx * 0.34f, 0.0f, c.z - hz * 0.55f },
                       true, wood);
        SiteAdd(s, (Vector3){ c.x, 0.6f, c.z + hz * 0.86f },
                (Vector3){ hx * 0.30f, 0.6f, 0.32f }, wall2);
        SiteLoot(s, (Vector3){ c.x, 0.0f, c.z });
        SiteLoot(s, (Vector3){ c.x + hx * 0.55f, 0.0f, c.z });
    }
}

static void SiteContainerYard(SitePlan* s, Vector3 c, float H, bool large) {
    Color cols[4] = {
        { 46, 79, 104, 255 }, { 118, 54, 44, 255 },
        { 54, 86, 62, 255 }, { 119, 94, 48, 255 },
    };
    float hx = H * 0.90f;
    float hz = H * 0.90f;
    bool alongX = RngI(0, 1) != 0;
    float len = large ? RngF(7.0f, 9.0f) : RngF(3.6f, 4.6f);
    float wid = large ? 1.30f : 1.05f;
    float hgt = large ? 1.25f : 1.05f;
    float dLong = large ? hx * 0.59f : hx * 0.58f;
    float dSide = large ? hz * 0.50f : hz * 0.49f;
    for (int row = -1; row <= 1; row += 2) {
        for (int col = -1; col <= 1; col++) {
            float ox = alongX ? (float)col * dLong : (float)row * dSide;
            float oz = alongX ? (float)row * dSide : (float)col * dLong;
            // Leave one side of the central loading square open. The old
            // version boxed it in with containers and crates, which looked
            // fine from above but made centre loot unreachable on foot.
            if (fabsf(ox) < 0.1f && oz > 0.0f) continue;
            Vector3 half = alongX ? (Vector3){ len * 0.5f, hgt, wid }
                                  : (Vector3){ wid, hgt, len * 0.5f };
            Color colr = cols[((row + 1) + (col + 1) * 2) % 4];
            SiteAdd(s, (Vector3){ c.x + ox, hgt, c.z + oz }, half, colr);
            if (col == 0 && row == -1) {
                SiteAdd(s, (Vector3){ c.x + ox, hgt * 3.0f + 0.03f, c.z + oz },
                        half, colr);
            }
        }
    }
    SiteCrateStack(s, (Vector3){ c.x - hx * 0.88f, 0.0f, c.z - hz * 0.86f },
                   true, (Color){ 120, 80, 48, 255 });
    SiteCrateStack(s, (Vector3){ c.x + hx * 0.88f, 0.0f, c.z + hz * 0.86f },
                   false, (Color){ 120, 80, 48, 255 });
    SiteLoot(s, (Vector3){ c.x, 0.0f, c.z });
    SiteLoot(s, (Vector3){ c.x + (alongX ? 0.0f : dSide * 0.55f), 0.0f,
                            c.z + (alongX ? dSide * 0.55f : 0.0f) });
}

static void SiteRuin(SitePlan* s, Vector3 c, float H, bool large) {
    Color wall = (Color){ 117, 111, 101, 255 };
    Color wall2 = (Color){ 137, 129, 117, 255 };
    float hx = H * RngF(0.82f, 0.94f);
    float hz = H * RngF(0.74f, 0.88f);
    float wh = large ? RngF(3.6f, 4.8f) : RngF(2.8f, 3.7f);
    float t = 0.72f;
    SiteWallX(s, c.x - hx, c.x + hx, c.z - hz, t, wh, wall);
    SiteWallZ(s, c.x + hx, c.z - hz + t, c.z + hz, t, wh, wall);
    float gw = large ? RngF(5.2f, 7.0f) : RngF(3.8f, 4.8f);
    float gc = c.z + RngF(-hz * 0.20f, hz * 0.20f);
    SiteWallZ(s, c.x - hx, c.z - hz + t, gc - gw * 0.5f, t, wh, wall);
    SiteWallZ(s, c.x - hx, gc + gw * 0.5f, c.z + hz, t, wh, wall);
    SiteGate(s, (Vector3){ c.x - hx, 0.0f, gc });
    float sg = large ? 4.4f : 3.2f;
    SiteWallX(s, c.x - hx + t, c.x - sg * 0.5f, c.z + hz, t, 0.75f, wall2);
    SiteWallX(s, c.x + sg * 0.5f, c.x + hx - t, c.z + hz, t, 0.75f, wall2);
    SiteAdd(s, (Vector3){ c.x + hx * 0.42f, 0.42f, c.z - hz * 0.45f },
            (Vector3){ hx * 0.16f, 0.42f, hz * 0.12f }, wall2);
    SiteAdd(s, (Vector3){ c.x - hx * 0.42f, 0.30f, c.z + hz * 0.30f },
            (Vector3){ hx * 0.12f, 0.30f, hz * 0.16f }, wall2);
    SiteLoot(s, (Vector3){ c.x, 0.0f, c.z });
    SiteLoot(s, (Vector3){ c.x - hx * 0.40f, 0.0f, c.z + hz * 0.48f });
}

static void SiteCheckpoint(SitePlan* s, Vector3 c, float H, bool large) {
    Color concrete = (Color){ 126, 121, 111, 255 };
    Color concrete2 = (Color){ 145, 138, 127, 255 };
    Color sand = (Color){ 122, 110, 82, 255 };
    float w = H * 0.84f;
    float gap = large ? 5.4f : 4.2f;
    SiteWallX(s, c.x - w, c.x - gap * 0.5f, c.z - 2.0f, 0.55f, 1.15f, concrete2);
    SiteWallX(s, c.x + gap * 0.5f, c.x + w, c.z - 2.0f, 0.55f, 1.15f, concrete2);
    SiteWallX(s, c.x - w * 0.82f, c.x - gap * 0.65f, c.z + 3.0f, 0.55f, 1.0f, concrete);
    SiteWallX(s, c.x + gap * 0.65f, c.x + w * 0.82f, c.z + 3.0f, 0.55f, 1.0f, concrete);
    SiteAdd(s, (Vector3){ c.x + w * 0.62f, 1.35f, c.z - H * 0.42f },
            (Vector3){ 1.25f, 1.35f, 1.25f }, concrete);
    SiteAdd(s, (Vector3){ c.x - w * 0.55f, 0.32f, c.z + H * 0.20f },
            (Vector3){ 1.45f, 0.32f, 0.55f }, sand);
    SiteCrateStack(s, (Vector3){ c.x - w * 0.62f, 0.0f, c.z - H * 0.38f },
                   true, (Color){ 120, 80, 48, 255 });
    SiteLoot(s, (Vector3){ c.x, 0.0f, c.z + 1.0f });
    SiteLoot(s, (Vector3){ c.x + w * 0.55f, 0.0f, c.z + H * 0.16f });
}

static void SitePlaza(SitePlan* s, Vector3 c, float H, bool large) {
    (void)large;
    Color stone = (Color){ 138, 136, 128, 255 };
    Color stone2 = (Color){ 158, 154, 144, 255 };
    Color green = (Color){ 76, 112, 70, 255 };
    Color wood = (Color){ 108, 78, 50, 255 };
    float hx = H * 0.92f, hz = H * 0.92f;
    SiteAdd(s, (Vector3){ c.x, 0.15f, c.z }, (Vector3){ 1.7f, 0.15f, 1.7f }, stone2);
    SiteAdd(s, (Vector3){ c.x, 1.35f, c.z }, (Vector3){ 0.78f, 1.05f, 0.78f }, stone);
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            SiteAdd(s, (Vector3){ c.x + sx * hx * 0.52f, 0.52f,
                                  c.z + sz * hz * 0.52f },
                    (Vector3){ 1.25f, 0.52f, 0.72f }, green);
        }
    }
    for (int sx = -1; sx <= 1; sx += 2) {
        SiteAdd(s, (Vector3){ c.x + sx * hx * 0.34f, 0.28f, c.z },
                (Vector3){ 0.80f, 0.28f, 0.34f }, wood);
        SiteAdd(s, (Vector3){ c.x, 0.28f, c.z + sx * hz * 0.34f },
                (Vector3){ 0.34f, 0.28f, 0.80f }, wood);
    }
    SiteLoot(s, (Vector3){ c.x + hx * 0.34f, 0.0f, c.z + hz * 0.34f });
    SiteLoot(s, (Vector3){ c.x - hx * 0.34f, 0.0f, c.z - hz * 0.30f });
}

static void SiteMarket(SitePlan* s, Vector3 c, float H, bool large) {
    (void)large;
    Color wood = (Color){ 118, 82, 48, 255 };
    Color fabric[3] = {
        { 142, 60, 52, 255 }, { 50, 82, 116, 255 }, { 58, 100, 70, 255 },
    };
    float hx = H * 0.88f, hz = H * 0.86f;
    int ci = 0;
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            float x = c.x + sx * hx * 0.42f;
            float z0 = c.z + sz * hz * 0.40f;
            SiteAdd(s, (Vector3){ x, 1.10f, z0 + sz * 0.55f },
                    (Vector3){ 1.20f, 1.10f, 0.10f }, wood);
            SiteAdd(s, (Vector3){ x, 0.40f, z0 - sz * 0.35f },
                    (Vector3){ 1.20f, 0.40f, 0.35f }, wood);
            SiteAdd(s, (Vector3){ x, 2.31f, z0 },
                    (Vector3){ 1.30f, 0.07f, 0.85f }, fabric[ci % 3]);
            ci++;
        }
    }
    SiteCrateStack(s, (Vector3){ c.x, 0.0f, c.z }, true,
                   (Color){ 120, 80, 48, 255 });
    SiteLoot(s, (Vector3){ c.x + hx * 0.32f, 0.0f, c.z });
    SiteLoot(s, (Vector3){ c.x - hx * 0.32f, 0.0f, c.z });
}

static void SiteConstruction(SitePlan* s, Vector3 c, float H, bool large) {
    (void)large;
    Color concrete = (Color){ 128, 122, 111, 255 };
    Color steel = (Color){ 91, 97, 103, 255 };
    float hx = H * 0.88f, hz = H * 0.86f;
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            SiteAdd(s, (Vector3){ c.x + sx * hx * 0.62f, 2.20f,
                                  c.z + sz * hz * 0.62f },
                    (Vector3){ 0.30f, 2.20f, 0.30f }, concrete);
        }
    }
    for (int sz = -1; sz <= 1; sz += 2) {
        SiteWallX(s, c.x - hx * 0.46f, c.x + hx * 0.46f,
                  c.z + sz * hz * 0.85f, 0.32f, 0.90f, concrete);
    }
    for (int sz = -1; sz <= 1; sz += 2) {
        SiteAdd(s, (Vector3){ c.x, 4.32f, c.z + sz * hz * 0.62f },
                (Vector3){ hx * 0.62f - 0.36f, 0.18f, 0.24f }, steel);
    }
    SiteCrateStack(s, (Vector3){ c.x - hx * 0.18f, 0.0f, c.z + hz * 0.48f },
                   false, (Color){ 124, 84, 50, 255 });
    SiteAdd(s, (Vector3){ c.x + hx * 0.36f, 0.18f, c.z - hz * 0.20f },
            (Vector3){ hx * 0.20f, 0.18f, 0.18f }, steel);
    SiteAdd(s, (Vector3){ c.x - hx * 0.48f, 0.55f, c.z - hz * 0.55f },
            (Vector3){ 0.55f, 0.55f, 1.25f }, concrete);
    SiteLoot(s, (Vector3){ c.x, 0.0f, c.z });
    SiteLoot(s, (Vector3){ c.x + hx * 0.35f, 0.0f, c.z + hz * 0.42f });
}

// Solid mid-rise office block. Most old sites were walled yards with an empty
// middle; this kind gives the skyline a real building mass, a forecourt with
// planters/crates, and a hard piece of cover that can be fought around.
static void SiteBlock(SitePlan* s, Vector3 c, float H, bool large) {
    Color facades[4] = {
        { 132, 126, 116, 255 }, { 112, 120, 126, 255 },
        { 146, 132, 112, 255 }, { 120, 112, 104, 255 },
    };
    Color facade = facades[RngI(0, 3)];
    Color trim = (Color){ 78, 80, 84, 255 };
    Color steel = (Color){ 94, 100, 106, 255 };
    Color planter = (Color){ 104, 96, 80, 255 };
    float hx = large ? H * 0.46f : H * 0.50f;
    float hz = large ? H * 0.38f : H * 0.43f;
    float bh = large ? RngF(7.5f, 11.0f) : RngF(5.5f, 7.5f);
    float ox = (large ? H * 0.20f : H * 0.18f) * ((RngI(0, 1) != 0) ? 1.0f : -1.0f);
    float oz = (large ? H * 0.12f : H * 0.10f) * ((RngI(0, 1) != 0) ? 1.0f : -1.0f);
    Vector3 bc = { c.x + ox, 0.0f, c.z + oz };

    SiteAdd(s, (Vector3){ bc.x, bh, bc.z }, (Vector3){ hx, bh, hz }, facade);
    // Roof lip, stair core, plant units and antenna. All touch instead of
    // overlapping, so CoverCandidateOk's strict overlap test stays happy.
    float roof = bh * 2.0f;
    SiteAdd(s, (Vector3){ bc.x, roof + 0.10f, bc.z },
            (Vector3){ hx + 0.12f, 0.10f, hz + 0.12f }, trim);
    SiteAdd(s, (Vector3){ bc.x + hx * 0.42f, roof + 0.20f + 0.55f, bc.z - hz * 0.20f },
            (Vector3){ 0.75f, 0.55f, 0.85f }, steel);
    SiteAdd(s, (Vector3){ bc.x - hx * 0.30f, roof + 0.20f + 0.62f, bc.z + hz * 0.32f },
            (Vector3){ 0.55f, 0.62f, 0.55f }, steel);
    SiteAdd(s, (Vector3){ bc.x, roof + 0.20f + 1.55f, bc.z },
            (Vector3){ 0.07f, 1.55f, 0.07f }, trim);

    // Entrance canopy faces the open forecourt. The renderer paints ground
    // floor doors on the broad faces, so this reads as the staff entrance.
    float doorSide = (ox >= 0.0f) ? -1.0f : 1.0f;
    SiteAdd(s, (Vector3){ bc.x + doorSide * (hx + 0.62f), 2.55f, bc.z },
            (Vector3){ 0.62f, 0.11f, hz * 0.42f }, trim);

    // Forecourt furniture. Keep the centre walkable and leave a gap to the
    // canopy so the entrance never becomes a dead end.
    float fx = bc.x + doorSide * (hx + 2.10f);
    SiteAdd(s, (Vector3){ fx, 0.42f, bc.z - hz * 0.72f },
            (Vector3){ 0.55f, 0.42f, 0.55f }, planter);
    SiteAdd(s, (Vector3){ fx, 0.42f, bc.z + hz * 0.72f },
            (Vector3){ 0.55f, 0.42f, 0.55f }, planter);
    SiteWallZ(s, fx + doorSide * 0.85f, bc.z - hz * 0.30f,
              bc.z + hz * 0.30f, 0.30f, 0.72f, facade);
    // Crates sit against the rear face, fully outside the footprint. The old
    // 0.90*hz offset buried their inner half inside the building, which made
    // every office-block plan fail the self-overlap test.
    SiteCrateStack(s, (Vector3){ bc.x - ox * 0.30f, 0.0f,
                                bc.z - hz - 0.85f }, true,
                   (Color){ 118, 80, 48, 255 });
    SiteLoot(s, (Vector3){ fx - doorSide * 0.55f, 0.0f, bc.z });
    // Outside the rear face: 0.92*hz sat inside the building footprint, so
    // this loot slot was always rejected.
    SiteLoot(s, (Vector3){ bc.x + ox * 0.15f, 0.0f, bc.z + hz + 0.95f });
}

// Landmark monument: stepped tower in an open plaza. Used as the centre site
// on the small city and as a roundabout monument at the central intersection
// of the 256 map, giving players a fixed orientation point.
static void SiteLandmark(SitePlan* s, Vector3 c, float H, bool large) {
    Color stone = (Color){ 143, 137, 124, 255 };
    Color stone2 = (Color){ 164, 156, 140, 255 };
    Color metal = (Color){ 86, 92, 98, 255 };
    Color hedge = (Color){ 72, 106, 66, 255 };
    Color wood = (Color){ 108, 78, 50, 255 };
    float k = large ? 1.32f : 1.0f;
    float baseHalf = H * 0.27f * k;
    float lowerH = H * 0.18f * k;
    float midHalf = baseHalf * 0.62f;
    float midH = H * 0.44f * k;
    float topHalf = baseHalf * 0.30f;
    float topH = H * 0.25f * k;
    float bottom = 0.0f;
    SiteAdd(s, (Vector3){ c.x, bottom + lowerH, c.z },
            (Vector3){ baseHalf, lowerH, baseHalf }, stone);
    bottom += lowerH * 2.0f + 0.01f;
    SiteAdd(s, (Vector3){ c.x, bottom + midH, c.z },
            (Vector3){ midHalf, midH, midHalf }, stone2);
    bottom += midH * 2.0f + 0.01f;
    SiteAdd(s, (Vector3){ c.x, bottom + topH, c.z },
            (Vector3){ topHalf, topH, topHalf }, stone);
    bottom += topH * 2.0f + 0.01f;
    float antH = large ? 2.2f : 1.6f;
    SiteAdd(s, (Vector3){ c.x, bottom + antH, c.z },
            (Vector3){ 0.07f, antH, 0.07f }, metal);
    bottom += antH * 2.0f + 0.01f;
    SiteAdd(s, (Vector3){ c.x, bottom + 0.20f, c.z },
            (Vector3){ 0.20f, 0.20f, 0.20f }, (Color){ 190, 70, 54, 255 });

    // Low, non-blocking plaza furniture at the diagonals. The monument base
    // itself is the hard cover; the planters soften the silhouette.
    float ring = H * 0.62f;
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            SiteAdd(s, (Vector3){ c.x + sx * ring, 0.46f, c.z + sz * ring },
                    (Vector3){ 0.72f, 0.46f, 0.72f }, hedge);
        }
    }
    for (int sx = -1; sx <= 1; sx += 2) {
        SiteAdd(s, (Vector3){ c.x + sx * ring * 0.72f, 0.30f, c.z },
                (Vector3){ 0.38f, 0.30f, 0.78f }, wood);
        SiteAdd(s, (Vector3){ c.x, 0.30f, c.z + sx * ring * 0.72f },
                (Vector3){ 0.78f, 0.30f, 0.38f }, wood);
    }
    SiteLoot(s, (Vector3){ c.x + ring * 0.90f, 0.0f, c.z + ring * 0.30f });
    SiteLoot(s, (Vector3){ c.x - ring * 0.30f, 0.0f, c.z - ring * 0.90f });
}

static void SiteCompact(SitePlan* s, Vector3 c, float H) {
    Color stone = (Color){ 138, 136, 128, 255 };
    Color green = (Color){ 76, 112, 70, 255 };
    float r = H * 0.46f;
    SiteAdd(s, (Vector3){ c.x, 1.15f, c.z }, (Vector3){ 0.80f, 1.15f, 0.80f }, stone);
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            SiteAdd(s, (Vector3){ c.x + sx * r, 0.50f, c.z + sz * r },
                    (Vector3){ 1.15f, 0.50f, 0.70f }, green);
        }
    }
    SiteLoot(s, (Vector3){ c.x + r, 0.0f, c.z });
    SiteLoot(s, (Vector3){ c.x - r, 0.0f, c.z });
}

// The 256 map uses 46 m superblocks. One perimeter site leaves a huge empty
// yard in the middle, so give each large block two or three solid mid-rise
// buildings at the diagonals. They are added only when clear of the site plan,
// keeping the existing gate/cover geometry intact and the layout deterministic.
static void SiteFillBlock(SitePlan* s, Vector3 c, float H) {
    if (H < 16.0f) return;
    Color facades[4] = {
        { 128, 120, 108, 255 }, { 114, 120, 122, 255 },
        { 140, 128, 110, 255 }, { 118, 112, 106, 255 },
    };
    Color steel = (Color){ 88, 94, 100, 255 };
    Vector3 spots[4] = {
        { c.x - H * 0.55f, 0.0f, c.z - H * 0.55f },
        { c.x + H * 0.55f, 0.0f, c.z + H * 0.55f },
        { c.x + H * 0.55f, 0.0f, c.z - H * 0.55f },
        { c.x - H * 0.55f, 0.0f, c.z + H * 0.55f },
    };
    int start = RngI(0, 3);
    int built = 0;
    for (int i = 0; i < 4 && built < 3; i++) {
        Vector3 p = spots[(start + i) & 3];
        float w = RngF(5.4f, 8.2f);
        float d = RngF(5.4f, 8.2f);
        float h = RngF(5.0f, 9.4f);
        Box b = { { p.x, h, p.z }, { w * 0.5f, h, d * 0.5f },
                  facades[RngI(0, 3)] };
        bool clear = true;
        for (int k = 0; k < s->n && clear; k++)
            if (BoxesOverlapExpanded(b, s->boxes[k], 0.35f)) clear = false;
        if (!clear) continue;
        SiteAdd(s, b.center, b.halfExtents, b.color);
        // A rooftop unit breaks the flat skyline and reads at street level.
        SiteAdd(s, (Vector3){ p.x + w * 0.18f, h * 2.0f + 0.57f, p.z - d * 0.14f },
                (Vector3){ 0.75f, 0.55f, 0.85f }, steel);
        built++;
    }
}

static int SiteKindFor(bool large, int prev) {
    static const unsigned char tableLarge[18] = {
        0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6, 7, 7, 9, 9,
    };
    static const unsigned char tableSmall[18] = {
        0, 0, 0, 1, 2, 2, 2, 3, 3, 4, 4, 5, 5, 5, 6, 7, 9, 9,
    };
    int kind = large ? tableLarge[RngI(0, 17)] : tableSmall[RngI(0, 17)];
    if (kind == prev && RngI(0, 99) < 70) {
        kind = (kind + 1 + RngI(0, 6)) % 10;
        if (kind == 8) kind = 9; // 8 is the compact fallback, not a block kind
    }
    return kind;
}

static void BuildSite(SitePlan* s, Vector3 c, float H, int kind, bool large) {
    memset(s, 0, sizeof(*s));
    switch (kind) {
        case 0: SiteCompound(s, c, H, large); break;
        case 1: SiteWarehouse(s, c, H, large); break;
        case 2: SiteContainerYard(s, c, H, large); break;
        case 3: SiteRuin(s, c, H, large); break;
        case 4: SiteCheckpoint(s, c, H, large); break;
        case 5: SitePlaza(s, c, H, large); break;
        case 6: SiteMarket(s, c, H, large); break;
        case 7: SiteConstruction(s, c, H, large); break;
        case 9: SiteBlock(s, c, H, large); break;
        case 10: SiteLandmark(s, c, H, large); break;
        default: SiteCompact(s, c, H); break;
    }
    if (large) SiteFillBlock(s, c, H);
}

// ---- road-side furniture --------------------------------------------------

static void CurbAdd(CurbSpot* spots, int* count, int cap, float x, float z, int alongZ) {
    if (*count >= cap) return;
    spots[*count].p = (Vector3){ x, 0.0f, z };
    spots[*count].alongZ = alongZ;
    (*count)++;
}

static int CollectCurbSpots(const WorldMap* map, const CityLayout* city,
                            CurbSpot* out, int cap) {
    float roads[4];
    int rn = CityRoads(city, roads);
    int n = 0;
    float step = city->large ? 9.0f : 7.0f;
    float lo = -map->limit + 10.0f;
    float hi = map->limit - 10.0f;
    float clear = city->roadHalf + 4.2f;
    float curbOffset = city->roadHalf + 0.20f;
    for (int r = 0; r < rn; r++) {
        for (int side = -1; side <= 1; side += 2) {
            float px = roads[r] + (float)side * curbOffset;
            for (float z = lo; z <= hi; z += step) {
                bool near = false;
                for (int k = 0; k < rn; k++) {
                    if (fabsf(z - roads[k]) < clear) { near = true; break; }
                }
                if (!near) CurbAdd(out, &n, cap, px, z, 1);
            }
            float pz = roads[r] + (float)side * curbOffset;
            for (float x = lo; x <= hi; x += step) {
                bool near = false;
                for (int k = 0; k < rn; k++) {
                    if (fabsf(x - roads[k]) < clear) { near = true; break; }
                }
                if (!near) CurbAdd(out, &n, cap, x, pz, 0);
            }
        }
    }
    // A perimeter road ring makes the outermost blocks read as a real city
    // edge rather than a wall sitting directly behind the buildings. Curb
    // furniture sits on the block side of that ring, not in the traffic lane.
    float edge = city->edgeRoad;
    float edgeCurb = edge - 3.5f - 0.20f;
    for (int sx = -1; sx <= 1; sx += 2) {
        float px = (float)sx * edgeCurb;
        for (float z = lo; z <= hi; z += step) {
            bool near = false;
            for (int k = 0; k < rn; k++) {
                if (fabsf(z - roads[k]) < clear) { near = true; break; }
            }
            if (!near) CurbAdd(out, &n, cap, px, z, 1);
        }
    }
    for (int sz = -1; sz <= 1; sz += 2) {
        float pz = (float)sz * edgeCurb;
        for (float x = lo; x <= hi; x += step) {
            bool near = false;
            for (int k = 0; k < rn; k++) {
                if (fabsf(x - roads[k]) < clear) { near = true; break; }
            }
            if (!near) CurbAdd(out, &n, cap, x, pz, 0);
        }
    }
    return n;
}

static const Color C_CITY_PLANTER = { 102, 82, 60, 255 };

static int BuildStreetProp(Box* out, CurbSpot spot, int type) {
    Color concrete2 = (Color){ 146, 140, 129, 255 };
    Color wood = (Color){ 120, 80, 48, 255 };
    Color red = (Color){ 118, 53, 45, 255 };
    Color green = (Color){ 54, 86, 60, 255 };
    Color dark = (Color){ 53, 55, 60, 255 };
    Color carCols[4] = {
        { 104, 106, 110, 255 }, { 77, 86, 97, 255 },
        { 105, 76, 66, 255 }, { 68, 88, 75, 255 },
    };
    bool az = spot.alongZ != 0;
    int n = 0;
    if (type == 0) {
        float len = RngF(3.2f, 5.0f) * 0.5f;
        float h = RngF(1.0f, 1.35f);
        out[n++] = (Box){ { spot.p.x, h * 0.5f, spot.p.z },
                         { az ? 0.24f : len, h * 0.5f, az ? len : 0.24f },
                         concrete2 };
    } else if (type == 1) {
        float half = 0.75f;
        int count = RngI(1, 2);
        for (int i = 0; i < count; i++) {
            float off = (count == 1) ? 0.0f : (i == 0 ? -0.76f : 0.76f);
            out[n++] = (Box){ { spot.p.x + (az ? 0.0f : off), half,
                                spot.p.z + (az ? off : 0.0f) },
                              { half, half, half }, wood };
        }
        if (RngI(0, 1) == 0) {
            out[n++] = (Box){ { spot.p.x, half * 3.0f + 0.02f, spot.p.z },
                              { half, half, half }, wood };
        }
    } else if (type == 2) {
        out[n++] = (Box){ { spot.p.x, 0.50f, spot.p.z },
                         { az ? 0.50f : 0.95f, 0.50f, az ? 0.95f : 0.50f },
                         green };
        out[n++] = (Box){ { spot.p.x, 1.06f, spot.p.z },
                         { az ? 0.53f : 1.00f, 0.06f, az ? 1.00f : 0.53f },
                         dark };
    } else if (type == 3) {
        Color c = carCols[RngI(0, 3)];
        out[n++] = (Box){ { spot.p.x, 0.55f, spot.p.z },
                         { az ? 0.85f : 2.0f, 0.55f, az ? 2.0f : 0.85f }, c };
        out[n++] = (Box){ { spot.p.x, 1.32f, spot.p.z },
                         { az ? 0.75f : 1.0f, 0.22f, az ? 1.0f : 0.75f }, dark };
    } else if (type == 4) {
        out[n++] = (Box){ { spot.p.x, 0.32f, spot.p.z },
                         { az ? 0.42f : 1.35f, 0.32f, az ? 1.35f : 0.42f },
                         (Color){ 122, 110, 82, 255 } };
    } else if (type == 5) {
        out[n++] = (Box){ { spot.p.x, 0.62f, spot.p.z },
                         { az ? 0.38f : 1.8f, 0.62f, az ? 1.8f : 0.38f },
                         red };
    } else {
        // Tree planter: the renderer grows a trunk/canopy from this marker
        // box, so sidewalk greenery still casts a collision footprint.
        out[n++] = (Box){ { spot.p.x, 0.25f, spot.p.z },
                         { 0.55f, 0.25f, 0.55f }, C_CITY_PLANTER };
    }
    return n;
}

static void ShuffleCurbs(CurbSpot* spots, int n) {
    for (int i = n - 1; i > 0; i--) {
        int j = RngI(0, i);
        CurbSpot t = spots[i]; spots[i] = spots[j]; spots[j] = t;
    }
}

// ---- populating the city --------------------------------------------------

static int GenerateSites(WorldMap* map, const CityLayout* city,
                         ReservedSpot* zones, int* zoneCount,
                         Vector3* siteLoot, int* siteLootCount, int lootCap) {
    int grid = city->cols;
    int placed = 0;
    int prevKind = -1;
    map->siteCount = grid * grid;
    for (int gz = 0; gz < grid; gz++) {
        for (int gx = 0; gx < grid; gx++) {
            int idx = gz * grid + gx;
            map->siteKinds[idx] = 255;
            float jitter = city->large ? 0.9f : 0.35f;
            Vector3 c = { city->coords[gx] + RngF(-jitter, jitter), 0.0f,
                          city->coords[gz] + RngF(-jitter, jitter) };
            bool centreSite = !city->large && gx == grid / 2 && gz == grid / 2;
            int kind = centreSite ? 10 : SiteKindFor(city->large, prevKind);
            bool done = false;
            for (int attempt = 0; attempt < 4 && !done; attempt++) {
                SitePlan plan;
                int useKind = (attempt == 0) ? kind : (kind + attempt * 2 + 1) % 10;
                if (useKind == 8) useKind = 9;
                BuildSite(&plan, c, city->siteHalf, useKind, city->large);
                if (plan.n < 2) continue;
                if (!CoverCandidateOk(map, plan.boxes, plan.n, zones, *zoneCount)) continue;
                for (int i = 0; i < plan.n; i++) AddBox(map, plan.boxes[i]);
                float gateR = city->large ? 4.2f : 3.0f;
                for (int i = 0; i < plan.gateCount; i++) {
                    if (*zoneCount < 126) {
                        zones[*zoneCount] = (ReservedSpot){ plan.gates[i].x,
                                                            plan.gates[i].z,
                                                            gateR };
                        (*zoneCount)++;
                    }
                }
                for (int i = 0; i < plan.lootCount && *siteLootCount < lootCap; i++) {
                    if (OpenSpot(map, plan.loot[i], 0.32f, zones, *zoneCount, 0.45f)) {
                        siteLoot[*siteLootCount] = plan.loot[i];
                        (*siteLootCount)++;
                    }
                }
                map->siteKinds[idx] = (unsigned char)useKind;
                prevKind = useKind;
                placed++;
                done = true;
            }
            if (!done) {
                SitePlan plan;
                BuildSite(&plan, c, city->siteHalf, 8, city->large);
                if (plan.n >= 2 && CoverCandidateOk(map, plan.boxes, plan.n, zones, *zoneCount)) {                    for (int i = 0; i < plan.n; i++) AddBox(map, plan.boxes[i]);
                    for (int i = 0; i < plan.lootCount && *siteLootCount < lootCap; i++) {
                        if (OpenSpot(map, plan.loot[i], 0.32f, zones, *zoneCount, 0.45f)) {
                            siteLoot[*siteLootCount] = plan.loot[i];
                            (*siteLootCount)++;
                        }
                    }
                    map->siteKinds[idx] = 8;
                    placed++;
                }
            }
        }
    }
    return placed;
}

static void GenerateStreetProps(WorldMap* map, const CityLayout* city,
                                const ReservedSpot* zones, int zoneCount,
                                CurbSpot* curbs, int curbCount) {
    int target = city->large ? 42 : 22;
    int placed = 0;
    for (int i = 0; i < curbCount && placed < target; i++) {
        int type = RngI(0, 6);
        Box cand[4];
        int n = BuildStreetProp(cand, curbs[i], type);
        if (!CoverCandidateOk(map, cand, n, zones, zoneCount)) continue;
        for (int k = 0; k < n; k++) AddBox(map, cand[k]);
        placed++;
    }
}

static void PlaceLamps(WorldMap* map, CityLayout* city,
                       const ReservedSpot* zones, int zoneCount,
                       CurbSpot* curbs, int curbCount) {
    int target = WORLD_MAX_STREET_LAMPS;
    Vector3 bases[WORLD_MAX_STREET_LAMPS] = { 0 };
    int start = curbCount > 0 ? RngI(0, curbCount - 1) : 0;
    for (int i = 0; i < curbCount && map->streetLampCount < target; i++) {
        CurbSpot s = curbs[(start + i) % curbCount];
        if (!OpenSpot(map, s.p, 0.30f, zones, zoneCount, 1.4f)) continue;
        float minD = city->large ? 30.0f : 15.0f;
        bool far = true;
        for (int k = 0; k < map->streetLampCount; k++) {
            float dx = s.p.x - bases[k].x, dz = s.p.z - bases[k].z;
            if (dx * dx + dz * dz < minD * minD) { far = false; break; }
        }
        if (!far) continue;
        int id = map->streetLampCount;
        bases[id] = s.p;
        map->streetLamps[id] = (Vector3){ s.p.x, 4.6f, s.p.z };
        map->streetLampCount++;
    }
}

static void PlaceBarrels(WorldMap* map, const CityLayout* city,
                         ReservedSpot* zones, int* zoneCount,
                         const Vector3* siteLoot, int siteLootCount,
                         CurbSpot* curbs, int curbCount) {
    int target = MAX_BARRELS;
    int placed = 0;
    float minD = city->large ? 18.0f : 9.0f;
    for (int attempt = 0; attempt < 180 && placed < target; attempt++) {
        Vector3 p;
        bool useSite = (siteLootCount > 0) && (RngI(0, 2) != 0);
        if (useSite) {
            p = siteLoot[RngI(0, siteLootCount - 1)];
        } else if (curbCount > 0) {
            p = curbs[RngI(0, curbCount - 1)].p;
        } else {
            continue;
        }
        if (!OpenSpot(map, p, 0.48f, zones, *zoneCount, 1.5f)) continue;
        bool far = true;
        for (int i = 0; i < placed; i++) {
            float dx = p.x - map->barrelSpots[i].x;
            float dz = p.z - map->barrelSpots[i].z;
            if (dx * dx + dz * dz < minD * minD) { far = false; break; }
        }
        if (!far) continue;
        p.y = 0.0f;
        map->barrelSpots[placed] = p;
        placed++;
        Reserve(zones, zoneCount, p, 2.4f);
    }
    map->barrelCount = placed;
}

static float PickupMinDistance(const CityLayout* city) {
    return city->large ? 11.0f : 6.0f;
}

static void PlacePickups(WorldMap* map, const CityLayout* city,
                         ReservedSpot* zones, int* zoneCount,
                         const Vector3* siteLoot, int siteLootCount,
                         CurbSpot* curbs, int curbCount) {
    int target = city->large ? 20 : 8;
    float minD = PickupMinDistance(city);
    int siteOrder[WORLD_MAX_SITES * 2];
    int siteOrderCount = siteLootCount;
    if (siteOrderCount > (int)(sizeof(siteOrder) / sizeof(siteOrder[0]))) {
        siteOrderCount = (int)(sizeof(siteOrder) / sizeof(siteOrder[0]));
    }
    for (int i = 0; i < siteOrderCount; i++) siteOrder[i] = i;
    for (int i = siteOrderCount - 1; i > 0; i--) {
        int j = RngI(0, i);
        int t = siteOrder[i]; siteOrder[i] = siteOrder[j]; siteOrder[j] = t;
    }
    int siteCursor = 0;
    int roadCursor = curbCount > 0 ? RngI(0, curbCount - 1) : 0;
    for (int i = 0; i < target; i++) {
        bool got = false;
        for (int tries = 0; tries < 8 && !got; tries++) {
            Vector3 p;
            bool wantSite = (i % 3) != 2;
            if (wantSite && siteCursor < siteOrderCount) {
                p = siteLoot[siteOrder[siteCursor++]];
            } else if (curbCount > 0) {
                p = curbs[roadCursor % curbCount].p;
                roadCursor++;
            } else if (siteCursor < siteOrderCount) {
                p = siteLoot[siteOrder[siteCursor++]];
            } else {
                break;
            }
            if (!OpenSpot(map, p, 0.35f, zones, *zoneCount, 1.5f)) continue;
            bool far = true;
            for (int k = 0; k < map->pickupCount; k++) {
                float dx = p.x - map->pickupSpots[k].x;
                float dz = p.z - map->pickupSpots[k].z;
                if (dx * dx + dz * dz < minD * minD) { far = false; break; }
            }
            if (!far) continue;
            p.y = 1.0f;
            map->pickupSpots[map->pickupCount] = p;
            map->pickupTypes[map->pickupCount] =
                ((i % 4) == 0) ? PICKUP_HEALTH : PICKUP_AMMO;
            map->pickupCount++;
            Reserve(zones, zoneCount, p, 2.3f);
            got = true;
        }
        if (!got) {
            float margin = 5.0f;
            for (int attempt = 0; attempt < 700 && !got; attempt++) {
                float x = RngF(-map->limit + margin, map->limit - margin);
                float z = RngF(-map->limit + margin, map->limit - margin);
                Vector3 p = { x, 0.0f, z };
                if (!OpenSpot(map, p, 0.35f, zones, *zoneCount, 1.2f)) continue;
                bool far = true;
                for (int k = 0; k < map->pickupCount; k++) {
                    float dx = p.x - map->pickupSpots[k].x;
                    float dz = p.z - map->pickupSpots[k].z;
                    if (dx * dx + dz * dz < minD * minD) { far = false; break; }
                }
                if (!far) continue;
                p.y = 1.0f;
                map->pickupSpots[map->pickupCount] = p;
                map->pickupTypes[map->pickupCount] =
                    ((i % 4) == 0) ? PICKUP_HEALTH : PICKUP_AMMO;
                map->pickupCount++;
                Reserve(zones, zoneCount, p, 2.3f);
                got = true;
            }
        }
    }
}

static void SafeOpenFallback(WorldMap* map, const ReservedSpot* zonesIn, int zoneCountIn) {
    // Rebuild a deliberately simple but real arena. The retry loop almost
    // always finds a connected city, but if it doesn't we must not leave the
    // half-built site metadata, loot and lamps from the failed attempt behind.
    ReservedSpot zones[128];
    int zoneCount = zoneCountIn < 128 ? zoneCountIn : 128;
    memcpy(zones, zonesIn, sizeof(ReservedSpot) * (size_t)zoneCount);
    map->boxCount = 4; // sealed boundary walls are always the first four boxes
    map->barrelCount = 0;
    map->pickupCount = 0;
    map->streetLampCount = 0;
    map->accentLampCount = 0;
    for (int i = 0; i < map->siteCount; i++) map->siteKinds[i] = 8;

    // Two loose rings of street cover, never a closed wall.
    for (int i = 0; i < 18; i++) {
        float a = (float)i * (2.0f * PI / 18.0f) + 0.31f;
        float r = map->limit * (0.34f + 0.11f * (float)(i % 3));
        CurbSpot spot = { { cosf(a) * r, 0.0f, sinf(a) * r }, (i & 1) };
        Box cand[4];
        int n = BuildStreetProp(cand, spot, i % 7);
        if (!CoverCandidateOk(map, cand, n, zones, zoneCount)) continue;
        for (int k = 0; k < n; k++) AddBox(map, cand[k]);
    }

    // Lamps on a wide ring so the fallback still reads as a lit arena.
    for (int i = 0; i < 24 && map->streetLampCount < WORLD_MAX_STREET_LAMPS; i++) {
        float a = (float)i * (2.0f * PI / 24.0f) + 0.17f;
        float r = map->limit * 0.60f;
        Vector3 p = { cosf(a) * r, 0.0f, sinf(a) * r };
        if (!OpenSpot(map, p, 0.30f, zones, zoneCount, 1.2f)) continue;
        int id = map->streetLampCount;
        map->streetLamps[id] = (Vector3){ p.x, 4.6f, p.z };
        map->streetLampCount++;
        Reserve(zones, &zoneCount, p, 1.4f);
    }

    // Barrels and pickups spread around the open middle.
    for (int i = 0; i < 90 && map->barrelCount < MAX_BARRELS; i++) {
        float a = (float)i * 2.3999632f;
        float r = map->limit * (0.22f + 0.42f * (float)((i * 7) % 11) / 11.0f);
        Vector3 p = { cosf(a) * r, 0.0f, sinf(a) * r };
        if (!OpenSpot(map, p, 0.48f, zones, zoneCount, 1.2f)) continue;
        map->barrelSpots[map->barrelCount++] = p;
        Reserve(zones, &zoneCount, p, 2.4f);
    }
    int targetPickups = (map->mode == WORLD_RANDOM_256) ? 20 : 8;
    for (int i = 0; i < 240 && map->pickupCount < targetPickups; i++) {
        float a = (float)i * 2.3999632f + 0.7f;
        float r = map->limit * (0.18f + 0.60f * (float)((i * 5) % 13) / 13.0f);
        Vector3 p = { cosf(a) * r, 0.0f, sinf(a) * r };
        if (!OpenSpot(map, p, 0.35f, zones, zoneCount, 1.2f)) continue;
        p.y = 1.0f;
        map->pickupSpots[map->pickupCount] = p;
        map->pickupTypes[map->pickupCount] =
            ((i % 4) == 0) ? PICKUP_HEALTH : PICKUP_AMMO;
        map->pickupCount++;
        Reserve(zones, &zoneCount, p, 2.3f);
    }
}

static bool City_OnRoad(const WorldMap* map, float x, float z) {
    if (map->cityCols <= 0) return false;
    float r = map->cityRoadHalf + 0.45f;
    for (int i = 0; i + 1 < map->cityCols; i++) {
        float road = (map->cityCoords[i] + map->cityCoords[i + 1]) * 0.5f;
        if (fabsf(x - road) < r || fabsf(z - road) < r) return true;
    }
    float edge = map->cityEdgeRoad;
    if (fabsf(fabsf(x) - edge) < 4.0f || fabsf(fabsf(z) - edge) < 4.0f) return true;
    return false;
}

static bool City_NearLoot(const WorldMap* map, float x, float z, float radius) {
    for (int i = 0; i < map->pickupCount; i++) {
        float dx = x - map->pickupSpots[i].x, dz = z - map->pickupSpots[i].z;
        if (dx * dx + dz * dz < radius * radius) return true;
    }
    for (int i = 0; i < map->barrelCount; i++) {
        float dx = x - map->barrelSpots[i].x, dz = z - map->barrelSpots[i].z;
        if (dx * dx + dz * dz < radius * radius) return true;
    }
    for (int i = 0; i < map->streetLampCount; i++) {
        float dx = x - map->streetLamps[i].x, dz = z - map->streetLamps[i].z;
        if (dx * dx + dz * dz < radius * radius) return true;
    }
    return false;
}

static void AddRandomDecor(WorldMap* map) {
    int grassTarget = (map->mode == WORLD_RANDOM_256) ? 120 : 80;
    int rockTarget  = (map->mode == WORLD_RANDOM_256) ? 15 : 9;
    int pebTarget   = (map->mode == WORLD_RANDOM_256) ? 100 : 64;
    float inner = map->limit - 2.0f;

    for (int i = 0; i < grassTarget * 3 && map->grassCount < grassTarget; i++) {
        float x = RngF(-inner, inner), z = RngF(-inner, inner);
        if (City_OnRoad(map, x, z) || City_NearLoot(map, x, z, 1.2f)) continue;
        Vector3 p = { x, 0.16f, z };
        Vector3 half = { 0.08f, 0.10f, 0.08f };
        if (World_MoveCollides(p, half, map->boxes, map->boxCount)) continue;
        map->grass[map->grassCount] = p;
        map->grassSize[map->grassCount] = RngF(0.09f, 0.18f);
        map->grassCount++;
    }
    for (int i = 0; i < rockTarget * 6 && map->rockCount < rockTarget; i++) {
        float x = RngF(-inner, inner), z = RngF(-inner, inner);
        if (City_OnRoad(map, x, z) || City_NearLoot(map, x, z, 1.6f)) continue;
        Vector3 p = { x, 0.0f, z };
        Vector3 half = { 0.5f, 0.5f, 0.5f };
        if (World_MoveCollides(p, half, map->boxes, map->boxCount)) continue;
        map->rocks[map->rockCount] = p;
        map->rockSize[map->rockCount] = RngF(0.45f, 0.9f);
        map->rockCount++;
    }
    for (int i = 0; i < pebTarget * 3 && map->pebbleCount < pebTarget; i++) {
        float x = RngF(-inner, inner), z = RngF(-inner, inner);
        Vector3 p = { x, 0.09f, z };
        Vector3 half = { 0.06f, 0.06f, 0.06f };
        if (World_MoveCollides(p, half, map->boxes, map->boxCount)) continue;
        map->pebbles[map->pebbleCount] = p;
        map->pebbleSize[map->pebbleCount] = RngF(0.06f, 0.16f);
        map->pebbleCount++;
    }
}

static void RotateSpawnSet(Vector3* spawns, int count, uint32_t seed) {
    if (count <= 1) return;
    int rot = (int)(seed % (uint32_t)count);
    Vector3 tmp[8];
    if (count > 8) count = 8;
    for (int i = 0; i < count; i++) tmp[i] = spawns[(i + rot) % count];
    for (int i = 0; i < count; i++) spawns[i] = tmp[i];
}

static void World_Random_Attempt(WorldMap* map, WorldMode mode, uint32_t seed, int retry) {
    memset(map, 0, sizeof(*map));
    map->mode = mode;
    map->seed = seed ? seed : 1u;
    map->limit = (mode == WORLD_RANDOM_256) ? 128.0f : 48.0f;
    map->groundSize = map->limit * 2.0f + 24.0f;
    CityLayout city = CityLayout_For(mode);
    map->cityCols = city.cols;
    for (int i = 0; i < city.cols; i++) map->cityCoords[i] = city.coords[i];
    map->cityBlockHalf = city.blockHalf;
    map->cityRoadHalf = city.roadHalf;
    map->cityEdgeRoad = city.edgeRoad;
    s_rng = map->seed;
    (void)RngU32();

    // Sealed boundary. Sites stay inside their blocks, so this wall is just
    // the final playable edge and never doubles as level geometry.
    float wallH = 3.2f;
    float L = map->limit;
    AddBox(map, (Box){ { 0, wallH, -L }, { L, wallH, 0.5f }, (Color){ 120, 115, 105, 255 } });
    AddBox(map, (Box){ { 0, wallH,  L }, { L, wallH, 0.5f }, (Color){ 120, 115, 105, 255 } });
    AddBox(map, (Box){ {  L, wallH, 0 }, { 0.5f, wallH, L }, (Color){ 120, 115, 105, 255 } });
    AddBox(map, (Box){ { -L, wallH, 0 }, { 0.5f, wallH, L }, (Color){ 120, 115, 105, 255 } });

    if (mode == WORLD_RANDOM_256) {
        Vector3 players[WORLD_MAX_PLAYER_SPAWNS] = {
            { -64, 0.0f, -64 }, { 64, 0.0f, -64 }, { 64, 0.0f, 64 }, { -64, 0.0f, 64 },
        };
        for (int i = 0; i < WORLD_MAX_PLAYER_SPAWNS; i++) map->playerSpawns[i] = players[i];
        Vector3 enemies[MAX_ENEMIES] = {
            { -64, 0.9f, 0 }, { 64, 0.9f, 0 }, { 0, 0.9f, -64 },
            { 0, 0.9f, 64 }, { -32, 0.9f, -32 }, { 32, 0.9f, 32 },
        };
        RotateSpawnSet(enemies, MAX_ENEMIES, map->seed);
        for (int i = 0; i < MAX_ENEMIES; i++) map->enemySpawns[i] = enemies[i];
    } else {
        Vector3 players[WORLD_MAX_PLAYER_SPAWNS] = {
            { 0, 0.0f, 45 }, { 45, 0.0f, 0 }, { 0, 0.0f, -45 }, { -45, 0.0f, 0 },
        };
        for (int i = 0; i < WORLD_MAX_PLAYER_SPAWNS; i++) map->playerSpawns[i] = players[i];
        Vector3 enemies[MAX_ENEMIES] = {
            { -15, 0.9f, -30 }, { 15, 0.9f, 30 }, { 30, 0.9f, 15 },
            { -30, 0.9f, -15 }, { 15, 0.9f, -15 }, { -15, 0.9f, 15 },
        };
        RotateSpawnSet(enemies, MAX_ENEMIES, map->seed);
        for (int i = 0; i < MAX_ENEMIES; i++) map->enemySpawns[i] = enemies[i];
    }
    map->enemySpawnCount = MAX_ENEMIES;

    ReservedSpot zones[128];
    int zc = 0;
    for (int i = 0; i < WORLD_MAX_PLAYER_SPAWNS; i++)
        Reserve(zones, &zc, map->playerSpawns[i], 5.0f);
    for (int i = 0; i < map->enemySpawnCount; i++)
        Reserve(zones, &zc, map->enemySpawns[i], 3.6f);

    CurbSpot curbs[512];
    int curbCount = CollectCurbSpots(map, &city, curbs, 512);
    ShuffleCurbs(curbs, curbCount);

    Vector3 siteLoot[WORLD_MAX_SITES * 2];
    int siteLootCount = 0;

    // The 4x4 city has no centre block, so the landmark sits in the central
    // intersection as a roundabout monument: fixed orientation point, hard
    // cover at the hottest crossing, and 5 m of road left on every side.
    if (mode == WORLD_RANDOM_256) {
        SitePlan landmark;
        BuildSite(&landmark, (Vector3){ 0, 0, 0 }, 9.0f, 10, true);
        for (int i = 0; i < landmark.n; i++) AddBox(map, landmark.boxes[i]);
        Reserve(zones, &zc, (Vector3){ 0, 0, 0 }, 5.8f);
    }

    int sites = GenerateSites(map, &city, zones, &zc, siteLoot, &siteLootCount,
                              (int)(sizeof(siteLoot) / sizeof(siteLoot[0])));
    GenerateStreetProps(map, &city, zones, zc, curbs, curbCount);
    PlaceLamps(map, &city, zones, zc, curbs, curbCount);
    PlaceBarrels(map, &city, zones, &zc, siteLoot, siteLootCount, curbs, curbCount);
    PlacePickups(map, &city, zones, &zc, siteLoot, siteLootCount, curbs, curbCount);

    bool connected = ConnectivityOk(map);
    if (!connected && retry < 4) {
        // A gate can still be narrowed by a badly placed prop. Retrying the
        // complete city from a derived seed is deterministic, so host and
        // clients continue to build byte-identical maps.
        uint32_t next = map->seed ^ (0x9E3779B9u * (uint32_t)(retry + 1));
        World_Random_Attempt(map, mode, next, retry + 1);
        map->seed = seed ? seed : 1u;
        return;
    }
    if (!connected) {
        TraceLog(LOG_WARNING, "WORLD: city connectivity failed after retries; using open cover fallback");
        SafeOpenFallback(map, zones, zc);
    }

    AddRandomDecor(map);
    TraceLog(LOG_INFO,
             "WORLD: city mode=%d seed=%u limit=%.0f sites=%d boxes=%d pickups=%d barrels=%d lamps=%d",
             (int)mode, map->seed, map->limit, sites, map->boxCount,
             map->pickupCount, map->barrelCount, map->streetLampCount);
}

// ---------------------------------------------------------------------------
// Layout checksum, bot navigation grid and A* fallback
// ---------------------------------------------------------------------------

static uint64_t HashBytes(uint64_t h, const void* data, size_t n) {
    const unsigned char* p = (const unsigned char*)data;
    for (size_t i = 0; i < n; i++) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static uint64_t HashU32(uint64_t h, uint32_t v) {
    return HashBytes(h, &v, sizeof(v));
}

static uint64_t HashF32(uint64_t h, float v) {
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    return HashU32(h, bits);
}

static uint64_t HashVec3(uint64_t h, Vector3 v) {
    h = HashF32(h, v.x);
    h = HashF32(h, v.y);
    return HashF32(h, v.z);
}

uint64_t World_LayoutHash(const WorldMap* map) {
    if (!map) return 0;
    uint64_t h = 14695981039346656037ULL;
    h = HashU32(h, (uint32_t)map->mode);
    h = HashU32(h, map->seed);
    h = HashF32(h, map->limit);
    h = HashU32(h, (uint32_t)map->boxCount);
    for (int i = 0; i < map->boxCount; i++) {
        h = HashVec3(h, map->boxes[i].center);
        h = HashVec3(h, map->boxes[i].halfExtents);
    }
    for (int i = 0; i < WORLD_MAX_PLAYER_SPAWNS; i++)
        h = HashVec3(h, map->playerSpawns[i]);
    h = HashU32(h, (uint32_t)map->enemySpawnCount);
    for (int i = 0; i < map->enemySpawnCount; i++)
        h = HashVec3(h, map->enemySpawns[i]);
    h = HashU32(h, (uint32_t)map->barrelCount);
    for (int i = 0; i < map->barrelCount; i++)
        h = HashVec3(h, map->barrelSpots[i]);
    h = HashU32(h, (uint32_t)map->pickupCount);
    for (int i = 0; i < map->pickupCount; i++) {
        h = HashVec3(h, map->pickupSpots[i]);
        h = HashU32(h, (uint32_t)map->pickupTypes[i]);
    }
    h = HashU32(h, (uint32_t)map->streetLampCount);
    for (int i = 0; i < map->streetLampCount; i++)
        h = HashVec3(h, map->streetLamps[i]);
    h = HashU32(h, (uint32_t)map->accentLampCount);
    for (int i = 0; i < map->accentLampCount; i++)
        h = HashVec3(h, map->accentLamps[i]);
    h = HashU32(h, (uint32_t)map->siteCount);
    for (int i = 0; i < map->siteCount; i++)
        h = HashU32(h, (uint32_t)map->siteKinds[i]);
    for (int i = 0; i < 4; i++)
        h = HashF32(h, map->cityCoords[i]);
    h = HashF32(h, map->cityBlockHalf);
    h = HashF32(h, map->cityRoadHalf);
    h = HashF32(h, map->cityEdgeRoad);
    return h;
}

// Rasterize the collision geometry into the coarse grid. This is O(box area),
// not O(cells * boxes), which keeps map generation cheap even on 256x256.
static void World_BuildNav(WorldMap* map) {
    memset(map->navBlocked, 0, sizeof(map->navBlocked));
    map->navCell = (map->limit * 2.0f) / (float)WORLD_NAV_DIM;
    map->navReady = false;
    if (map->limit <= 0.01f || map->navCell <= 0.01f) return;

    const float origin = -map->limit;
    const float radius = 0.38f;
    for (int i = 0; i < map->boxCount; i++) {
        const Box* b = &map->boxes[i];
        float top = b->center.y + b->halfExtents.y;
        float bottom = b->center.y - b->halfExtents.y;
        if (top <= 0.0f || bottom >= 1.80f) continue; // overhead canopy/roof
        float minX = b->center.x - b->halfExtents.x - radius;
        float maxX = b->center.x + b->halfExtents.x + radius;
        float minZ = b->center.z - b->halfExtents.z - radius;
        float maxZ = b->center.z + b->halfExtents.z + radius;
        int x0 = (int)ceilf((minX - origin) / map->navCell - 0.5f);
        int x1 = (int)floorf((maxX - origin) / map->navCell - 0.5f);
        int z0 = (int)ceilf((minZ - origin) / map->navCell - 0.5f);
        int z1 = (int)floorf((maxZ - origin) / map->navCell - 0.5f);
        if (x0 < 0) x0 = 0;
        if (z0 < 0) z0 = 0;
        if (x1 >= WORLD_NAV_DIM) x1 = WORLD_NAV_DIM - 1;
        if (z1 >= WORLD_NAV_DIM) z1 = WORLD_NAV_DIM - 1;
        for (int z = z0; z <= z1; z++) {
            float cz = origin + ((float)z + 0.5f) * map->navCell;
            for (int x = x0; x <= x1; x++) {
                float cx = origin + ((float)x + 0.5f) * map->navCell;
                if (cx >= minX && cx <= maxX && cz >= minZ && cz <= maxZ)
                    map->navBlocked[z * WORLD_NAV_DIM + x] = 1;
            }
        }
    }
    map->navReady = true;
}

static bool NavCellBlocked(const WorldMap* map, int x, int z) {
    if (!map || !map->navReady) return true;
    if (x < 0 || z < 0 || x >= WORLD_NAV_DIM || z >= WORLD_NAV_DIM) return true;
    return map->navBlocked[z * WORLD_NAV_DIM + x] != 0;
}

static void NavWorldToCell(const WorldMap* map, Vector3 p, int* outX, int* outZ) {
    float cell = map->navCell;
    int x = (int)floorf((p.x + map->limit) / cell);
    int z = (int)floorf((p.z + map->limit) / cell);
    if (x < 0) x = 0;
    if (z < 0) z = 0;
    if (x >= WORLD_NAV_DIM) x = WORLD_NAV_DIM - 1;
    if (z >= WORLD_NAV_DIM) z = WORLD_NAV_DIM - 1;
    *outX = x;
    *outZ = z;
}

static bool NavNearestOpen(const WorldMap* map, int cx, int cz, int* outX, int* outZ) {
    if (!NavCellBlocked(map, cx, cz)) {
        *outX = cx;
        *outZ = cz;
        return true;
    }
    for (int r = 1; r <= 8; r++) {
        int best = -1;
        int bestD = 0;
        for (int z = cz - r; z <= cz + r; z++) {
            for (int x = cx - r; x <= cx + r; x++) {
                if (x < 0 || z < 0 || x >= WORLD_NAV_DIM || z >= WORLD_NAV_DIM) continue;
                if (x > cx - r && x < cx + r && z > cz - r && z < cz + r) continue;
                if (NavCellBlocked(map, x, z)) continue;
                int d = (x - cx) * (x - cx) + (z - cz) * (z - cz);
                if (best < 0 || d < bestD) {
                    best = z * WORLD_NAV_DIM + x;
                    bestD = d;
                }
            }
        }
        if (best >= 0) {
            *outX = best % WORLD_NAV_DIM;
            *outZ = best / WORLD_NAV_DIM;
            return true;
        }
    }
    return false;
}

static float NavG[WORLD_NAV_NODES];
static int NavCame[WORLD_NAV_NODES];
static unsigned char NavClosed[WORLD_NAV_NODES];
static int NavHeap[WORLD_NAV_NODES * 8];
static int NavHeapCount;
static int NavGoalNode;

static float NavHeuristic(int a, int b) {
    int ax = a % WORLD_NAV_DIM, az = a / WORLD_NAV_DIM;
    int bx = b % WORLD_NAV_DIM, bz = b / WORLD_NAV_DIM;
    int dx = ax > bx ? ax - bx : bx - ax;
    int dz = az > bz ? az - bz : bz - az;
    int mn = dx < dz ? dx : dz;
    int mx = dx > dz ? dx : dz;
    return (float)(mx - mn) + 1.41421356f * (float)mn;
}

static void NavHeapPush(int id) {
    int i = NavHeapCount++;
    while (i > 0) {
        int parent = (i - 1) / 2;
        int a = NavHeap[parent];
        float fa = NavG[a] + NavHeuristic(a, NavGoalNode);
        float fb = NavG[id] + NavHeuristic(id, NavGoalNode);
        if (fa < fb || (fa == fb && a < id)) break;
        NavHeap[i] = a;
        i = parent;
    }
    NavHeap[i] = id;
}

static int NavHeapPop(void) {
    int top = NavHeap[0];
    int last = NavHeap[--NavHeapCount];
    int i = 0;
    while (true) {
        int child = i * 2 + 1;
        if (child >= NavHeapCount) break;
        if (child + 1 < NavHeapCount) {
            int a = NavHeap[child], b = NavHeap[child + 1];
            float fa = NavG[a] + NavHeuristic(a, NavGoalNode);
            float fb = NavG[b] + NavHeuristic(b, NavGoalNode);
            if (fb < fa || (fb == fa && b < a)) child++;
        }
        int a = NavHeap[child];
        float fa = NavG[a] + NavHeuristic(a, NavGoalNode);
        float fl = NavG[last] + NavHeuristic(last, NavGoalNode);
        if (fl < fa || (fl == fa && last < a)) break;
        NavHeap[i] = a;
        i = child;
    }
    if (NavHeapCount > 0) NavHeap[i] = last;
    return top;
}

static bool NavSegmentClear(const WorldMap* map, Vector3 a, Vector3 b) {
    float dx = b.x - a.x, dz = b.z - a.z;
    float dist = sqrtf(dx * dx + dz * dz);
    int steps = (int)(dist / (map->navCell * 0.35f)) + 1;
    // Include the endpoint: a target can sit in a blocked clearance cell even
    // when it is not inside a collision box. Treating it as clear because the
    // endpoint sample was skipped makes nav paths end inside occupied cells.
    for (int i = 1; i <= steps; i++) {
        float t = (float)i / (float)steps;
        int cx, cz;
        NavWorldToCell(map, (Vector3){ a.x + dx * t, 0.9f, a.z + dz * t }, &cx, &cz);
        if (NavCellBlocked(map, cx, cz)) return false;
    }
    return true;
}

int World_NavPath(const WorldMap* map, Vector3 from, Vector3 to,
                  Vector3* outPath, int maxPoints) {
    if (!map || !map->navReady || !outPath || maxPoints <= 0) return 0;
    int sx, sz, gx, gz;
    NavWorldToCell(map, from, &sx, &sz);
    NavWorldToCell(map, to, &gx, &gz);
    if (!NavNearestOpen(map, sx, sz, &sx, &sz)) return 0;
    if (!NavNearestOpen(map, gx, gz, &gx, &gz)) return 0;
    int start = sz * WORLD_NAV_DIM + sx;
    int goal = gz * WORLD_NAV_DIM + gx;
    if (start == goal) return 0;

    for (int i = 0; i < WORLD_NAV_NODES; i++) {
        NavG[i] = 1e30f;
        NavCame[i] = -1;
        NavClosed[i] = 0;
    }
    NavHeapCount = 0;
    NavGoalNode = goal;
    NavG[start] = 0.0f;
    NavHeapPush(start);

    static const int dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
    static const int dz[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    bool found = false;
    while (NavHeapCount > 0) {
        int cur = NavHeapPop();
        if (NavClosed[cur]) continue;
        NavClosed[cur] = 1;
        if (cur == goal) { found = true; break; }
        int cx = cur % WORLD_NAV_DIM, cz = cur / WORLD_NAV_DIM;
        for (int d = 0; d < 8; d++) {
            int nx = cx + dx[d], nz = cz + dz[d];
            if (NavCellBlocked(map, nx, nz)) continue;
            if (dx[d] && dz[d] &&
                (NavCellBlocked(map, cx + dx[d], cz) ||
                 NavCellBlocked(map, cx, cz + dz[d]))) continue;
            int ni = nz * WORLD_NAV_DIM + nx;
            if (NavClosed[ni]) continue;
            float step = (dx[d] && dz[d]) ? 1.41421356f : 1.0f;
            float ng = NavG[cur] + step;
            if (ng >= NavG[ni]) continue;
            NavG[ni] = ng;
            NavCame[ni] = cur;
            NavHeapPush(ni);
        }
    }
    if (!found) return 0;

    static int nodes[WORLD_NAV_NODES];
    int nodeCount = 0;
    for (int n = goal; n >= 0 && nodeCount < WORLD_NAV_NODES; n = NavCame[n])
        nodes[nodeCount++] = n;
    // nodes are goal..start; reverse to start..goal for smoothing.
    static Vector3 raw[WORLD_NAV_NODES];
    int rawCount = 0;
    for (int i = nodeCount - 1; i >= 0; i--) {
        int n = nodes[i];
        int x = n % WORLD_NAV_DIM, z = n / WORLD_NAV_DIM;
        raw[rawCount++] = (Vector3){
            -map->limit + ((float)x + 0.5f) * map->navCell, 0.9f,
            -map->limit + ((float)z + 0.5f) * map->navCell,
        };
    }

    int outCount = 0;
    int anchor = 0;
    while (anchor < rawCount - 1 && outCount < maxPoints) {
        int next = rawCount - 1;
        while (next > anchor + 1 && !NavSegmentClear(map, raw[anchor], raw[next]))
            next--;
        if (next <= anchor) break;
        outPath[outCount++] = raw[next];
        anchor = next;
    }
    if (outCount > 0) {
        Vector3 last = outPath[outCount - 1];
        if (NavSegmentClear(map, last, to) &&
            !World_MoveCollides((Vector3){ to.x, 0.9f, to.z },
                                (Vector3){ 0.35f, 0.9f, 0.35f },
                                map->boxes, map->boxCount))
            outPath[outCount - 1] = (Vector3){ to.x, 0.9f, to.z };
    }
    return outCount;
}

static void World_Random(WorldMap* map, WorldMode mode, uint32_t seed) {
    World_Random_Attempt(map, mode, seed, 0);
    map->seed = seed ? seed : 1u;
}

void World_Generate(WorldMap* map, WorldMode mode, uint32_t seed) {
    if (!map) return;
    if (mode == WORLD_CLASSIC) {
        memset(map, 0, sizeof(*map));
        World_Classic(map);
        World_BuildNav(map);
        TraceLog(LOG_INFO, "WORLD: classic layout (%d boxes, %d pickups) hash=%016llx",
                 map->boxCount, map->pickupCount,
                 (unsigned long long)World_LayoutHash(map));
        return;
    }
    if (mode != WORLD_RANDOM && mode != WORLD_RANDOM_256) mode = WORLD_RANDOM;
    World_Random(map, mode, seed);
    World_BuildNav(map);
    TraceLog(LOG_INFO, "WORLD: layout hash=%016llx",
             (unsigned long long)World_LayoutHash(map));
}

// Closest-distance from a point to an AABB (0 when inside).
static float ShadowBoxDistSq(const Box* b, Vector3 p) {
    float dx = fabsf(p.x - b->center.x) - b->halfExtents.x;
    float dy = fabsf(p.y - b->center.y) - b->halfExtents.y;
    float dz = fabsf(p.z - b->center.z) - b->halfExtents.z;
    if (dx < 0) dx = 0;
    if (dy < 0) dy = 0;
    if (dz < 0) dz = 0;
    return dx*dx + dy*dy + dz*dz;
}

typedef struct {
    Box box;
    float d2;
} ShadowCand;

static void ShadowCand_Insert(ShadowCand* cand, int* n, int cap, Box box, float d2) {
    if (*n < cap) {
        int i = (*n)++;
        while (i > 0 && cand[i-1].d2 > d2) {
            cand[i] = cand[i-1];
            i--;
        }
        cand[i].box = box;
        cand[i].d2 = d2;
        return;
    }
    if (d2 >= cand[cap-1].d2) return;
    int i = cap - 1;
    while (i > 0 && cand[i-1].d2 > d2) {
        cand[i] = cand[i-1];
        i--;
    }
    cand[i].box = box;
    cand[i].d2 = d2;
}

int World_GatherShadowBlockers(const WorldMap* map, Vector3 camPos, float radius,
                               Box* out, int maxCount) {
    enum { SHADOW_CAND_MAX = 256 };
    if (!map || !out || maxCount <= 0) return 0;
    if (maxCount > SHADOW_CAND_MAX) maxCount = SHADOW_CAND_MAX;
    if (radius < 1.0f) radius = 1.0f;
    float radius2 = radius*radius;
    ShadowCand cand[SHADOW_CAND_MAX];
    int n = 0;

    for (int i = 0; i < map->boxCount; i++) {
        Box b = map->boxes[i];
        // Fully underground/zero-size boxes can never occlude a ray.
        if (b.halfExtents.x <= 0.001f || b.halfExtents.y <= 0.001f ||
            b.halfExtents.z <= 0.001f) continue;
        float d2 = ShadowBoxDistSq(&b, camPos);
        if (d2 <= radius2) ShadowCand_Insert(cand, &n, maxCount, b, d2);
    }

    if (map->mode == WORLD_CLASSIC) {
        // Trees are presentation-only (no collision), so add a trunk and a
        // canopy AABB per tree. Canopy tops are ~4.7 m; use the widest sphere
        // footprint so their shadows match the canopies World_DrawLit draws.
        for (int i = 0; i < 10; i++) {
            Vector3 t = kClassicTrees[i];
            Box trunk = {
                { t.x, 1.05f, t.z }, { 0.30f, 1.05f, 0.30f },
                (Color){ 92, 62, 40, 255 }
            };
            Box canopy = {
                { t.x, 3.20f, t.z }, { 1.70f, 1.60f, 1.70f },
                (Color){ 54, 112, 54, 255 }
            };
            float dt = ShadowBoxDistSq(&trunk, camPos);
            if (dt <= radius2) ShadowCand_Insert(cand, &n, maxCount, trunk, dt);
            float dc = ShadowBoxDistSq(&canopy, camPos);
            if (dc <= radius2) ShadowCand_Insert(cand, &n, maxCount, canopy, dc);
        }
        // Antenna beacon above the collision mast.
        Box beacon = {
            { 0.0f, 11.10f, 0.0f }, { 0.28f, 0.35f, 0.28f },
            (Color){ 255, 86, 62, 255 }
        };
        float db = ShadowBoxDistSq(&beacon, camPos);
        if (db <= radius2) ShadowCand_Insert(cand, &n, maxCount, beacon, db);
    }

    for (int i = 0; i < n; i++) out[i] = cand[i].box;
    return n;
}

bool World_MoveCollides(Vector3 pos, Vector3 half, const Box* boxes, int count) {
    for (int i = 0; i < count; i++) {
        if (AABBvsAABB(pos, half, boxes[i].center, boxes[i].halfExtents)) return true;
    }
    return false;
}

float World_RayHitBoxes(Ray ray, const Box* boxes, int count, Vector3* outPoint) {
    float nearest = 1e9f;
    bool found = false;
    for (int i = 0; i < count; i++) {
        BoundingBox bb = {
            Vector3Subtract(boxes[i].center, boxes[i].halfExtents),
            Vector3Add(boxes[i].center, boxes[i].halfExtents)
        };
        RayCollision rc = GetRayCollisionBox(ray, bb);
        if (rc.hit && rc.distance < nearest) {
            nearest = rc.distance;
            if (outPoint) *outPoint = rc.point;
            found = true;
        }
    }
    return found ? nearest : -1.0f;
}

bool World_LOS(Vector3 from, Vector3 to, const Box* boxes, int count) {
    Vector3 d = Vector3Subtract(to, from);
    float dist = Vector3Length(d);
    if (dist < 0.001f) return true;
    Ray r = { from, Vector3Scale(d, 1.0f / dist) };
    for (int i = 0; i < count; i++) {
        BoundingBox bb = {
            Vector3Subtract(boxes[i].center, boxes[i].halfExtents),
            Vector3Add(boxes[i].center, boxes[i].halfExtents)
        };
        RayCollision rc = GetRayCollisionBox(r, bb);
        if (rc.hit && rc.distance < dist - 0.35f) return false;
    }
    return true;
}

float World_GroundHeightAt(float x, float z, const Box* boxes, int count) {
    float h = 0.0f;
    Vector3 pHalf = { PLAYER_RADIUS, 0.05f, PLAYER_RADIUS };
    for (int i = 0; i < count; i++) {
        float top = boxes[i].center.y + boxes[i].halfExtents.y;
        if (top <= 0.02f || top > 6.0f) continue;
        Vector3 c = { x, top + 0.06f, z };
        if (AABBvsAABB(c, pHalf, boxes[i].center, boxes[i].halfExtents)) {
            if (top > h) h = top;
        }
    }
    return h;
}

// Opaque box with CPU sun shading. No transparent planes here (fixes
// flicker). Distance fog moved to the shadow-lit shader (per-pixel, matches
// barrels/enemies/pickups now that the whole lit group shares it).
static uint32_t BoxHash(const Box* b, uint32_t salt) {
    uint32_t h = 2166136261u ^ salt;
    uint32_t v;
    memcpy(&v, &b->center.x, sizeof(v)); h = (h ^ v) * 16777619u;
    memcpy(&v, &b->center.y, sizeof(v)); h = (h ^ v) * 16777619u;
    memcpy(&v, &b->center.z, sizeof(v)); h = (h ^ v) * 16777619u;
    memcpy(&v, &b->halfExtents.x, sizeof(v)); h = (h ^ v) * 16777619u;
    memcpy(&v, &b->halfExtents.z, sizeof(v)); h = (h ^ v) * 16777619u;
    return h;
}

static void DrawWindowGrid(const Box* b) {
    Vector3 size = { b->halfExtents.x * 2.0f, b->halfExtents.y * 2.0f,
                     b->halfExtents.z * 2.0f };
    if (size.y < 3.6f) return;
    float bottom = b->center.y - b->halfExtents.y;
    float top = b->center.y + b->halfExtents.y;
    float yLo = bottom + 1.8f;
    float yHi = top - 0.8f;
    if (yHi < yLo) yHi = yLo;
    int rows = (int)((yHi - yLo) / 2.0f) + 1;
    if (rows < 1) rows = 1;
    if (rows > 8) rows = 8;

    // Two broad faces (normal X) span Z. Two broad faces (normal Z) span X.
    // Thin walls only draw on their wide face; solid blocks get all four.
    for (int axis = 0; axis < 2; axis++) {
        float faceWidth = axis == 0 ? size.z : size.x;
        if (faceWidth < 1.35f) continue;
        int cols = (int)(faceWidth / 1.9f);
        if (cols < 1) cols = 1;
        if (cols > 8) cols = 8;
        float lo = -faceWidth * 0.5f + 0.7f;
        float hi = faceWidth * 0.5f - 0.7f;
        if (hi < lo) { lo = 0.0f; hi = 0.0f; }
        for (int side = -1; side <= 1; side += 2) {
            float plane = (axis == 0 ? b->center.x + side * (b->halfExtents.x + 0.025f)
                                     : b->center.z + side * (b->halfExtents.z + 0.025f));
            for (int r = 0; r < rows; r++) {
                float y = (rows == 1) ? (yLo + yHi) * 0.5f
                                      : yLo + (yHi - yLo) * (float)r / (float)(rows - 1);
                for (int c = 0; c < cols; c++) {
                    float u = (cols == 1) ? (lo + hi) * 0.5f
                                          : lo + (hi - lo) * (float)c / (float)(cols - 1);
                    uint32_t h = BoxHash(b, (uint32_t)(axis * 2 + (side > 0)) * 977u +
                                            (uint32_t)(r * 31 + c * 7) + 3u);
                    Color glass;
                    unsigned m = h % 12u;
                    if (m < 2u) glass = (Color){ 224, 190, 118, 255 };
                    else if (m < 9u) glass = (Color){ 118, 154, 184, 255 };
                    else glass = (Color){ 31, 42, 54, 255 };
                    Vector3 frame = axis == 0
                        ? (Vector3){ plane, y, b->center.z + u }
                        : (Vector3){ b->center.x + u, y, plane };
                    Vector3 fs = axis == 0 ? (Vector3){ 0.045f, 1.02f, 0.82f }
                                           : (Vector3){ 0.82f, 1.02f, 0.045f };
                    Vector3 gs = axis == 0 ? (Vector3){ 0.055f, 0.78f, 0.60f }
                                           : (Vector3){ 0.60f, 0.78f, 0.055f };
                    DrawCube(frame, fs.x, fs.y, fs.z, (Color){ 26, 29, 33, 255 });
                    Vector3 gp = frame;
                    if (axis == 0) gp.x += (float)side * 0.006f;
                    else gp.z += (float)side * 0.006f;
                    DrawCube(gp, gs.x, gs.y, gs.z, glass);
                }
            }
        }
    }

    // Ground-floor door on the two broad X faces of a solid building. The
    // office site's canopy sits over one of them; both read as entrances.
    if (size.y > 5.5f && size.x > 2.5f && size.z > 2.5f) {
        for (int side = -1; side <= 1; side += 2) {
            DrawCube((Vector3){ b->center.x + side * (b->halfExtents.x + 0.02f),
                                bottom + 1.20f, b->center.z },
                     0.06f, 2.40f, 1.30f, (Color){ 22, 24, 27, 255 });
            DrawCube((Vector3){ b->center.x + side * (b->halfExtents.x + 0.035f),
                                bottom + 2.32f, b->center.z },
                     0.05f, 0.10f, 1.55f, (Color){ 168, 158, 138, 255 });
        }
    }
}

static void DrawBoxEnhanced(Box b, Vector3 camPos) {
    (void)camPos;
    Vector3 size = { b.halfExtents.x * 2.0f, b.halfExtents.y * 2.0f, b.halfExtents.z * 2.0f };
    Color base = b.color;
    bool isCrate = (fabsf(size.x - 1.5f) < 0.1f && fabsf(size.y - 1.5f) < 0.1f);
    bool isWall = (size.y > 2.5f && (size.x < 1.2f || size.z < 1.2f));

    DrawCube(b.center, size.x, size.y, size.z, base);
    // opaque sun cap: sits PROUD (+0.025, spans +0.010..+0.040). A bottom
    // exactly coplanar with the face shimmers/vanishes when moving.
    if (size.x > 0.5f && size.z > 0.5f) {
        Vector3 cap = { b.center.x, b.center.y + b.halfExtents.y + 0.025f, b.center.z };
        DrawCube(cap, size.x * 0.98f, 0.03f, size.z * 0.98f, LightTop(b.color));
    }
    // opaque grime footing, slightly wider (1.02x) so sides never coplanar
    float bottom = b.center.y - b.halfExtents.y;
    if (bottom < 3.0f) {
        DrawCube((Vector3){ b.center.x, bottom + 0.10f, b.center.z },
                 size.x * 1.02f, 0.20f, size.z * 1.02f,
                 (Color){ 45, 38, 30, 255 });
    }
    DrawCubeWires(b.center, size.x, size.y, size.z, (Color){ 0, 0, 0, 110 });

    if (isCrate) {
        Vector3 fz = { b.center.x, b.center.y, b.center.z + b.halfExtents.z + 0.02f };
        DrawCube(fz, size.x * 0.92f, 0.11f, 0.03f, (Color){ 70, 42, 24, 255 });
        DrawCube((Vector3){ b.center.x, b.center.y, b.center.z - b.halfExtents.z - 0.02f },
                 size.x * 0.92f, 0.11f, 0.03f, (Color){ 70, 42, 24, 255 });
        for (int k = -1; k <= 1; k += 2)
            for (int j = -1; j <= 1; j += 2)
                DrawSphereEx((Vector3){ b.center.x + k * size.x * 0.38f, b.center.y + j * size.y * 0.38f,
                                        b.center.z + b.halfExtents.z + 0.02f }, 0.028f, 6, 5,
                             (Color){ 40, 26, 14, 255 });
    }
    if (isWall && size.y > 2.5f) {
        DrawCube((Vector3){ b.center.x, b.center.y + b.halfExtents.y - 0.12f, b.center.z },
                 size.x + 0.10f, 0.18f, size.z + 0.10f, (Color){ 60, 36, 20, 255 });
    }
    // Solid mid-rise blocks get a floor band every 2.8 m. Without it the
    // shadowed faces read as one nearly black slab; the proud bands catch the
    // ambient term and give the building a readable number of storeys.
    bool isSolid = size.y > 5.0f && size.x > 2.4f && size.z > 2.4f;
    if (isSolid) {
        Color band = {
            (unsigned char)(base.r + 28 > 255 ? 255 : base.r + 28),
            (unsigned char)(base.g + 25 > 255 ? 255 : base.g + 25),
            (unsigned char)(base.b + 19 > 255 ? 255 : base.b + 19),
            255,
        };
        for (float y = bottom + 2.8f; y < b.center.y + b.halfExtents.y - 0.5f;
             y += 2.8f) {
            DrawCube((Vector3){ b.center.x, y, b.center.z },
                     size.x + 0.05f, 0.14f, size.z + 0.05f, band);
        }
    }
    DrawWindowGrid(&b);
}

// Smooth vertical gradient dome around the camera (unlit, opaque). Drawn
// with the default shader BEFORE the lit group: gives the sky a modern
// top-down gradient instead of a single flat clear color. The sun's half of
// the dome gets a warm halo so the visible sun agrees with the shadow light.
static const float kSkyEle[7] = { -5.0f, 3.0f, 12.0f, 24.0f, 42.0f, 62.0f, 90.0f };
static const unsigned char kSkyCols[7][3] = {
    { 195, 215, 232 }, // below horizon
    { 200, 218, 236 },
    { 205, 222, 242 },
    { 188, 210, 240 }, // 24 deg
    { 150, 182, 236 }, // 42 deg
    { 108, 148, 228 }, // 62 deg
    {  72, 112, 208 }, // zenith
};

static Color SkyColorAt(int ring, float az, float ele, Vector3 sunDir,
                        Color horizon, Color zenith, float sunGlow) {
    // Keep the historical gradient shape and recolour it for the time of
    // day with a per-channel gain derived from the palette relative to the
    // classic noon ramp. At noon the gain is exactly 1, so the sky is
    // pixel-identical to the old fixed palette instead of being blended away
    // from it; dawn/dusk/night tint the same curve instead of replacing it.
    float t = ClampF((kSkyEle[ring] + 5.0f) / 67.0f, 0.0f, 1.0f);
    float w = powf(t, 0.85f);
    static const float kBaseH[3] = { 195.0f, 215.0f, 232.0f };
    static const float kBaseZ[3] = {  72.0f, 112.0f, 208.0f };
    const float pal[3] = {
        (float)horizon.r + ((float)zenith.r - (float)horizon.r) * w,
        (float)horizon.g + ((float)zenith.g - (float)horizon.g) * w,
        (float)horizon.b + ((float)zenith.b - (float)horizon.b) * w,
    };
    float rgb[3];
    for (int i = 0; i < 3; i++) {
        float baseRef = kBaseH[i] + (kBaseZ[i] - kBaseH[i]) * w;
        float gain = baseRef > 1.0f ? pal[i] / baseRef : 0.0f;
        float c = (float)kSkyCols[ring][i] * gain;
        if (c < 0.0f) c = 0.0f;
        if (c > 255.0f) c = 255.0f;
        rgb[i] = c;
    }
    Vector3 d = { cosf(ele)*cosf(az), sinf(ele), cosf(ele)*sinf(az) };
    float sd = Vector3DotProduct(d, sunDir);
    if (sd < 0.0f) sd = 0.0f;
    // Tight halo + a faint broad wash. The billboard below supplies the
    // bright core, so the dome only needs to warm the surrounding sky.
    float glow = (powf(sd, 24.0f)*0.55f + powf(sd, 6.0f)*0.055f) * sunGlow;
    float horizonGlow = expf(-fabsf(ele)*6.0f);
    float g = glow + horizonGlow*0.06f*sd;
    if (g > 1.0f) g = 1.0f;
    Color c = { (unsigned char)(rgb[0] + 0.5f),
                (unsigned char)(rgb[1] + 0.5f),
                (unsigned char)(rgb[2] + 0.5f), 255 };
    c.r = (unsigned char)((float)c.r + (255.0f - (float)c.r)*g);
    c.g = (unsigned char)((float)c.g + (232.0f - (float)c.g)*g);
    c.b = (unsigned char)((float)c.b + (200.0f - (float)c.b)*g);
    return c;
}

// One soft radial sprite, generated once, used for the sun bloom. Drawing
// camera-facing quads with this texture avoids the hard concentric rings a
// stack of additive spheres produces.
static Texture2D gSunGlow = { 0 };

static Texture2D GetSunGlow(void) {
    if (gSunGlow.id) return gSunGlow;
    const int S = 128;
    Image img = GenImageColor(S, S, BLANK);
    Color* px = (Color*)img.data;
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            float dx = (x + 0.5f)/(float)S*2.0f - 1.0f;
            float dy = (y + 0.5f)/(float)S*2.0f - 1.0f;
            float r = sqrtf(dx*dx + dy*dy);
            float a = 1.0f - r;
            if (a < 0.0f) a = 0.0f;
            a = a*a*a;
            px[y*S + x] = (Color){ 255, 236, 202, (unsigned char)(a*255.0f) };
        }
    }
    gSunGlow = LoadTextureFromImage(img);
    UnloadImage(img);
    if (gSunGlow.id) SetTextureFilter(gSunGlow, TEXTURE_FILTER_BILINEAR);
    return gSunGlow;
}

static void DrawSunGlow(Vector3 center, Vector3 dir, float size, Color tint) {
    Texture2D tex = GetSunGlow();
    if (!tex.id) return;
    Vector3 f = Vector3Normalize(dir);
    // Build a camera-facing basis from the sun direction alone. The glow is a
    // distant sprite, so a billboard perpendicular to the view ray is exact
    // enough and avoids needing the camera in this function.
    Vector3 upHint = { 0, 1, 0 };
    if (fabsf(f.y) > 0.98f) upHint = (Vector3){ 0, 0, 1 };
    Vector3 right = Vector3Normalize(Vector3CrossProduct(f, upHint));
    Vector3 up = Vector3CrossProduct(right, f);
    float h = size*0.5f;
    Vector3 p0 = Vector3Add(center, Vector3Add(Vector3Scale(right, -h), Vector3Scale(up, -h)));
    Vector3 p1 = Vector3Add(center, Vector3Add(Vector3Scale(right,  h), Vector3Scale(up, -h)));
    Vector3 p2 = Vector3Add(center, Vector3Add(Vector3Scale(right,  h), Vector3Scale(up,  h)));
    Vector3 p3 = Vector3Add(center, Vector3Add(Vector3Scale(right, -h), Vector3Scale(up,  h)));
    rlSetTexture(tex.id);
    rlBegin(RL_QUADS);
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);
    rlTexCoord2f(0, 0); rlVertex3f(p0.x, p0.y, p0.z);
    rlTexCoord2f(1, 0); rlVertex3f(p1.x, p1.y, p1.z);
    rlTexCoord2f(1, 1); rlVertex3f(p2.x, p2.y, p2.z);
    rlTexCoord2f(0, 1); rlVertex3f(p3.x, p3.y, p3.z);
    rlEnd();
    rlSetTexture(0);
}

static void DrawSkyDome(Vector3 camPos, Vector3 sunDir, Color horizon,
                        Color zenith, float sunGlow) {
    const int SEG = 40;
    const float R = 350.0f;
    rlBegin(RL_TRIANGLES);
    for (int r = 0; r < 5; r++) {
        float e0 = kSkyEle[r] * DEG2RAD, e1 = kSkyEle[r + 1] * DEG2RAD;
        float r0 = R * cosf(e0), y0 = R * sinf(e0);
        float r1 = R * cosf(e1), y1 = R * sinf(e1);
        for (int s = 0; s < SEG; s++) {
            float a0 = (float)s / (float)SEG * 2.0f * PI;
            float a1 = (float)(s + 1) / (float)SEG * 2.0f * PI;
            float x00 = camPos.x + r0 * cosf(a0), z00 = camPos.z + r0 * sinf(a0);
            float x01 = camPos.x + r0 * cosf(a1), z01 = camPos.z + r0 * sinf(a1);
            float x10 = camPos.x + r1 * cosf(a0), z10 = camPos.z + r1 * sinf(a0);
            float x11 = camPos.x + r1 * cosf(a1), z11 = camPos.z + r1 * sinf(a1);
            Color c00 = SkyColorAt(r, a0, e0, sunDir, horizon, zenith, sunGlow);
            Color c01 = SkyColorAt(r, a1, e0, sunDir, horizon, zenith, sunGlow);
            Color c10 = SkyColorAt(r + 1, a0, e1, sunDir, horizon, zenith, sunGlow);
            Color c11 = SkyColorAt(r + 1, a1, e1, sunDir, horizon, zenith, sunGlow);
            rlColor4ub(c00.r, c00.g, c00.b, 255); rlVertex3f(x00, y0, z00);
            rlColor4ub(c01.r, c01.g, c01.b, 255); rlVertex3f(x01, y0, z01);
            rlColor4ub(c10.r, c10.g, c10.b, 255); rlVertex3f(x10, y1, z10);
            rlColor4ub(c11.r, c11.g, c11.b, 255); rlVertex3f(x11, y1, z11);
            rlColor4ub(c10.r, c10.g, c10.b, 255); rlVertex3f(x10, y1, z10);
            rlColor4ub(c01.r, c01.g, c01.b, 255); rlVertex3f(x01, y0, z01);
        }
    }
    // zenith cap
    Color cz = SkyColorAt(6, 0.0f, PI*0.5f, sunDir, horizon, zenith, sunGlow);
    for (int s = 0; s < SEG; s++) {
        float a0 = (float)s / (float)SEG * 2.0f * PI;
        float a1 = (float)(s + 1) / (float)SEG * 2.0f * PI;
        float e1 = kSkyEle[5] * DEG2RAD;
        float r1 = R * cosf(e1), y1 = R * sinf(e1);
        Color c0 = SkyColorAt(5, a0, e1, sunDir, horizon, zenith, sunGlow);
        Color c1 = SkyColorAt(5, a1, e1, sunDir, horizon, zenith, sunGlow);
        rlColor4ub(cz.r, cz.g, cz.b, 255);
        rlVertex3f(camPos.x, R, camPos.z);
        rlColor4ub(c0.r, c0.g, c0.b, 255);
        rlVertex3f(camPos.x + r1 * cosf(a0), y1, camPos.z + r1 * sinf(a0));
        rlColor4ub(c1.r, c1.g, c1.b, 255);
        rlVertex3f(camPos.x + r1 * cosf(a1), y1, camPos.z + r1 * sinf(a1));
    }
    rlEnd();
}

// Deterministic star field on the upper dome. Only drawn at night. Stars sit
// at 330 m, inside the 350 m opaque dome, so the points depth-test in front of
// it instead of being hidden.
static void DrawStars(Vector3 camPos, float alpha) {
    if (alpha <= 0.01f) return;
    unsigned rng = 0x9e3779b9u;
    for (int i = 0; i < 150; i++) {
        rng = rng * 1664525u + 1013904223u;
        float u = (float)(rng >> 8) / 16777216.0f;
        rng = rng * 1664525u + 1013904223u;
        float v = (float)(rng >> 8) / 16777216.0f;
        float ele = (0.06f + 0.90f * v) * PI * 0.5f;
        float az = u * 2.0f * PI;
        Vector3 p = { camPos.x + cosf(ele) * cosf(az) * 330.0f,
                      sinf(ele) * 330.0f,
                      camPos.z + cosf(ele) * sinf(az) * 330.0f };
        unsigned char a = (unsigned char)(alpha * (110.0f + 145.0f * v));
        Color sc = { 232, 238, 255, a };
        if (v > 0.86f) DrawSphereEx(p, 0.8f, 4, 3, sc);
        else DrawPoint3D(p, sc);
    }
}

// Sun disc and layered additive halo, placed along the same direction the lit
// shader uses. This keeps the visible sun aligned with sun shadows on every map
// size (the old fixed L*1.75 position drifted on the 256 m map).
//
// Drawn after the opaque sky backdrop so the additive halo blends against the
// dome, exactly as the original sky pass did. Depth testing against the world
// (and the dome/clouds) is unchanged, so closer geometry still occludes it.
void World_DrawSun(Vector3 camPos, Vector3 sunDir, Color tint, float intensity) {
    if (intensity <= 0.02f) return;
    Vector3 sunPos = Vector3Add(camPos, Vector3Scale(sunDir, 300.0f));
    // Soft bloom first (depth-mask off so the quads layer), then the opaque
    // disc. The halo is drawn before the disc so the bright core sits on top
    // instead of leaving a hole in the glow.
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    Color glow1 = { tint.r, tint.g, tint.b, (unsigned char)(44.0f * intensity) };
    Color glow2 = { tint.r, tint.g, tint.b, (unsigned char)(120.0f * intensity) };
    DrawSunGlow(sunPos, sunDir, 64.0f, glow1);
    DrawSunGlow(sunPos, sunDir, 30.0f, glow2);
    EndBlendMode();
    rlEnableDepthMask();
    DrawSphereEx(sunPos, 4.0f + 3.0f * intensity, 16, 12, tint);
}

static Color DimColor(Color c, float k) {
    return (Color){ (unsigned char)((float)c.r * k),
                    (unsigned char)((float)c.g * k),
                    (unsigned char)((float)c.b * k), c.a };
}

void World_DrawSky(float time, Vector3 camPos, float limit, Vector3 sunDir,
                   Color horizon, Color zenith, float starAlpha, float sunGlow) {
    DrawSkyDome(camPos, sunDir, horizon, zenith, sunGlow);
    DrawStars(camPos, starAlpha);
    float L = limit;
    float skyLum = ((float)horizon.r + horizon.g + horizon.b) / (3.0f * 255.0f);
    float dim = 0.22f + 0.78f * ClampF(skyLum * 1.35f, 0.0f, 1.0f);
    Color mcol = DimColor(FogShade((Color){ 100, 116, 142, 255 }, 110.0f), dim);
    Color mhi = DimColor(FogShade((Color){ 160, 175, 195, 255 }, 110.0f), dim);
    DrawCube((Vector3){ -L - 22, 6, -L - 10 }, 30, 14, 8, mcol);
    DrawCube((Vector3){ -L - 22, 9.5f, -L - 10 }, 30, 1.2f, 8.2f, mhi);
    DrawCube((Vector3){ L + 18, 5, -L - 18 }, 36, 12, 10, mcol);
    DrawCube((Vector3){ L + 18, 8.2f, -L - 18 }, 36, 1.0f, 10.2f, mhi);
    DrawCube((Vector3){ -L - 18, 5, L + 18 }, 34, 11, 9, mcol);
    DrawCube((Vector3){ L + 22, 6, L + 14 }, 28, 13, 8, mcol);

    // Opaque horizon band (replaces transparent haze cubes)
    float band = L + 20.0f;
    float bw = 2.0f * band + 50.0f;
    DrawCube((Vector3){ 0, 2.2f, -band }, bw, 4.5f, 1.2f, horizon);
    DrawCube((Vector3){ 0, 2.2f,  band }, bw, 4.5f, 1.2f, horizon);
    DrawCube((Vector3){ -band, 2.2f, 0 }, 1.2f, 4.5f, bw, horizon);
    DrawCube((Vector3){  band, 2.2f, 0 }, 1.2f, 4.5f, bw, horizon);

    // Opaque clouds (fixes transparent sphere sorting)
    float span = 2.0f * (L + 25.0f);
    for (int i = 0; i < 8; i++) {
        float sp = 0.5f + 0.16f * (float)i;
        float x = fmodf((float)i * 31.0f + time * sp * 2.2f, span) - span * 0.5f;
        float z = -L * 0.7f + (float)(i % 4) * (L * 0.45f);
        float y = 25.0f + (float)(i % 4) * 3.2f;
        Color c = DimColor((Color){ 252, 253, 255, 255 }, dim);
        Color sh = DimColor((Color){ 218, 226, 236, 255 }, dim);
        DrawSphereEx((Vector3){ x, y - 0.55f, z }, 3.3f, 12, 8, sh);
        DrawSphereEx((Vector3){ x, y, z }, 3.2f, 12, 8, c);
        DrawSphereEx((Vector3){ x + 3.1f, y - 0.4f, z }, 2.3f, 10, 8, c);
        DrawSphereEx((Vector3){ x - 3.1f, y - 0.5f, z }, 2.0f, 10, 8, c);
    }
    for (int i = 0; i < 5; i++) {
        float bx = fmodf((float)i * 53.0f + time * (3.0f + i), span) - span * 0.5f;
        float by = 20.0f + sinf(time * 0.7f + i * 1.7f) * 1.5f;
        float bz = -L * 0.55f + (i % 3) * (L * 0.45f);
        float flap = sinf(time * 9.0f + i * 2.0f) * 0.35f;
        Vector3 p = { bx, by, bz };
        DrawLine3D((Vector3){ p.x - 0.6f, p.y + flap, p.z }, p, BLACK);
        DrawLine3D(p, (Vector3){ p.x + 0.6f, p.y + flap, p.z }, BLACK);
    }
}

// Layered heights: ground 0 -> patches 0.01 -> roads 0.06 top -> dashes 0.08
// -> shadows 0.10 -> decals 0.12. No coplanar planes.
// Conservative view-frustum culling for presentation geometry. A box that is
// completely outside the camera pyramid cannot contribute a pixel, but its
// window grid can still cost hundreds of immediate-mode cubes. The box's
// support radius along each plane keeps the test exact at the edges (no
// popping): only boxes fully behind a plane are skipped.
typedef struct {
    Vector3 n;
    float d;
} CullPlane;

typedef struct {
    CullPlane p[6];
} CullFrustum;

static void Cull_Build(CullFrustum* f, Camera3D cam) {
    const float nearZ = 0.08f;
    const float farZ = 400.0f;
    Vector3 F = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 R = Vector3Normalize(Vector3CrossProduct(F, cam.up));
    Vector3 U = Vector3CrossProduct(R, F);
    float aspect = (GetScreenHeight() > 0)
                 ? (float)GetScreenWidth() / (float)GetScreenHeight() : 1.0f;
    float halfV = tanf(cam.fovy * DEG2RAD * 0.5f);
    float halfH = halfV * aspect;

    f->p[0].n = F;
    f->p[0].d = -Vector3DotProduct(F, cam.position) - nearZ;
    f->p[1].n = Vector3Negate(F);
    f->p[1].d = Vector3DotProduct(F, cam.position) + farZ;
    f->p[2].n = Vector3Normalize(Vector3Add(R, Vector3Scale(F, halfH)));
    f->p[2].d = -Vector3DotProduct(f->p[2].n, cam.position);
    f->p[3].n = Vector3Normalize(Vector3Subtract(Vector3Scale(F, halfH), R));
    f->p[3].d = -Vector3DotProduct(f->p[3].n, cam.position);
    f->p[4].n = Vector3Normalize(Vector3Add(U, Vector3Scale(F, halfV)));
    f->p[4].d = -Vector3DotProduct(f->p[4].n, cam.position);
    f->p[5].n = Vector3Normalize(Vector3Subtract(Vector3Scale(F, halfV), U));
    f->p[5].d = -Vector3DotProduct(f->p[5].n, cam.position);
}

static bool Cull_Box(const CullFrustum* f, Vector3 center, Vector3 half) {
    if (!f) return true;
    for (int i = 0; i < 6; i++) {
        float r = fabsf(f->p[i].n.x)*half.x +
                  fabsf(f->p[i].n.y)*half.y +
                  fabsf(f->p[i].n.z)*half.z;
        if (Vector3DotProduct(f->p[i].n, center) + f->p[i].d < -r)
            return false;
    }
    return true;
}

static bool Cull_Sphere(const CullFrustum* f, Vector3 center, float radius) {
    if (!f) return true;
    for (int i = 0; i < 6; i++) {
        if (Vector3DotProduct(f->p[i].n, center) + f->p[i].d < -radius)
            return false;
    }
    return true;
}

static void DrawClassicProps(const WorldMap* map, float time, Vector3 camPos) {
    (void)camPos;
    // roads as thin opaque boxes (no z-fight)
    DrawCube((Vector3){ 0, 0.03f, 0 }, 96, 0.06f, 7, (Color){ 60, 60, 64, 255 });
    DrawCube((Vector3){ 0, 0.03f, 0 }, 7, 0.06f, 96, (Color){ 60, 60, 64, 255 });
    DrawCube((Vector3){ 0, 0.065f, 0 }, 0.6f, 0.015f, 0.6f, (Color){ 70, 70, 74, 255 });
    for (int k = -6; k <= 6; k++) {
        if (k == 0) continue;
        DrawCube((Vector3){ (float)k * 7.0f, 0.068f, 0 }, 2.6f, 0.015f, 0.30f, (Color){ 232, 202, 82, 255 });
        DrawCube((Vector3){ 0, 0.068f, (float)k * 7.0f }, 0.30f, 0.015f, 2.6f, (Color){ 232, 202, 82, 255 });
    }
    DrawCube((Vector3){ 0, 0.05f, 4.2f }, 96, 0.04f, 0.9f, (Color){ 172, 170, 162, 255 });
    DrawCube((Vector3){ 0, 0.05f, -4.2f }, 96, 0.04f, 0.9f, (Color){ 172, 170, 162, 255 });
    DrawCube((Vector3){ 4.2f, 0.05f, 0 }, 0.9f, 0.04f, 96, (Color){ 172, 170, 162, 255 });
    DrawCube((Vector3){ -4.2f, 0.05f, 0 }, 0.9f, 0.04f, 96, (Color){ 172, 170, 162, 255 });

    // Central signal tower: glass bands, a hazard stripe under the deck,
    // antenna arms and a slowly pulsing red beacon. Collision is the plain
    // three-box stack in the layout; this is all presentation.
    for (int k = -1; k <= 1; k += 2) {
        for (int row = 0; row < 2; row++) {
            float wy = 4.65f + (float)row * 0.70f;
            DrawCube((Vector3){ k * 1.615f, wy, 0 }, 0.03f, 0.50f, 2.10f,
                     (Color){ 30, 40, 54, 255 });
            DrawCube((Vector3){ 0, wy, k * 1.615f }, 2.10f, 0.50f, 0.03f,
                     (Color){ 30, 40, 54, 255 });
        }
        DrawCube((Vector3){ k * 1.615f, 6.02f, 0 }, 0.03f, 0.26f, 3.10f,
                 (Color){ 168, 62, 46, 255 });
        DrawCube((Vector3){ 0, 6.02f, k * 1.615f }, 3.10f, 0.26f, 0.03f,
                 (Color){ 168, 62, 46, 255 });
    }
    // lit panes on the south face, proud of the glass band
    DrawCube((Vector3){ -0.55f, 4.65f, 1.640f }, 0.62f, 0.28f, 0.02f,
             (Color){ 158, 200, 222, 255 });
    DrawCube((Vector3){  0.55f, 5.35f, 1.640f }, 0.62f, 0.28f, 0.02f,
             (Color){ 185, 214, 228, 255 });
    // deck railing
    for (int k = -1; k <= 1; k += 2) {
        DrawCube((Vector3){ 0, 6.58f, k * 2.22f }, 4.54f, 0.16f, 0.08f,
                 (Color){ 52, 54, 56, 255 });
        DrawCube((Vector3){ k * 2.22f, 6.58f, 0 }, 0.08f, 0.16f, 4.54f,
                 (Color){ 52, 54, 56, 255 });
    }
    // mast arms + antenna + beacon
    DrawCube((Vector3){ 0, 7.25f, 0 }, 1.70f, 0.05f, 0.05f, (Color){ 58, 60, 63, 255 });
    DrawCube((Vector3){ 0, 8.35f, 0 }, 1.10f, 0.05f, 0.05f, (Color){ 58, 60, 63, 255 });
    DrawCylinderEx((Vector3){ 0, 9.90f, 0 }, (Vector3){ 0, 11.10f, 0 },
                   0.045f, 0.018f, 6, (Color){ 58, 60, 63, 255 });
    float beacon = 0.5f + 0.5f * sinf(time * 2.4f);
    DrawCube((Vector3){ 0, 11.20f, 0 }, 0.20f, 0.24f, 0.20f, (Color){ 255, 86, 62, 255 });
    DrawSphereEx((Vector3){ 0, 11.20f, 0 }, 0.18f + beacon * 0.10f, 8, 6,
                 (Color){ 255, 120, 90, 255 });

    for (int i = 0; i < map->streetLampCount; i++) {
        Vector3 base = { map->streetLamps[i].x, 0.0f, map->streetLamps[i].z };
        DrawCylinderEx(base, (Vector3){ base.x, 0.15f, base.z }, 0.30f, 0.34f, 8, (Color){ 50, 50, 55, 255 });
        DrawCylinderEx((Vector3){ base.x, 0.12f, base.z }, (Vector3){ base.x, 4.6f, base.z }, 0.09f, 0.09f, 8, (Color){ 45, 46, 50, 255 });
        DrawCube((Vector3){ base.x, 4.7f, base.z }, 0.72f, 0.18f, 0.36f, (Color){ 40, 41, 45, 255 });
        Vector3 bulb = { base.x + 0.2f, 4.55f, base.z };
        DrawSphereEx(bulb, 0.14f, 10, 8, (Color){ 255, 250, 220, 255 });
    }

    for (int i = 0; i < 10; i++) {
        Vector3 t = kClassicTrees[i];
        float sway = sinf(time * 1.1f + (float)i * 1.3f) * 0.07f;
        DrawCylinderEx((Vector3){ t.x, 0, t.z }, (Vector3){ t.x, 0.14f, t.z }, 0.62f, 0.68f, 8, (Color){ 60, 50, 40, 255 });
        DrawCylinderEx((Vector3){ t.x, 0.1f, t.z }, (Vector3){ t.x, 2.1f, t.z }, 0.20f, 0.30f, 7, (Color){ 92, 62, 40, 255 });
        DrawCylinderEx((Vector3){ t.x, 2.0f, t.z }, (Vector3){ t.x + 0.7f, 2.9f, t.z + 0.3f }, 0.10f, 0.14f, 6, (Color){ 92, 62, 40, 255 });
        Color leaf = (Color){ 54 + (i % 3) * 9, 112 + (i % 2) * 12, 54, 255 };
        Color leaf2 = (Color){ 42, 92, 44, 255 };
        Color leafHi = (Color){ 96, 155, 84, 255 };
        DrawSphereEx((Vector3){ t.x + sway, 3.0f, t.z }, 1.55f, 12, 8, leaf);
        DrawSphereEx((Vector3){ t.x + 0.9f + sway, 2.4f, t.z + 0.4f }, 1.05f, 10, 8, leaf2);
        DrawSphereEx((Vector3){ t.x - 0.8f + sway, 2.5f, t.z - 0.3f }, 0.95f, 10, 8, leaf);
        DrawSphereEx((Vector3){ t.x + sway * 1.4f, 3.75f, t.z }, 0.8f, 10, 8, leafHi);
    }
    static Vector3 rocks[8];
    static bool rinit = false;
    if (!rinit) {
        rinit = true;
        for (int i = 0; i < 8; i++) rocks[i] = (Vector3){ RandRange(-46, 46), 0, RandRange(-46, 46) };
    }
    for (int i = 0; i < 8; i++) {
        Vector3 r = rocks[i];
        if (fabsf(r.x) < 6 || fabsf(r.z) < 6) continue;
        float s = 0.5f + (i % 3) * 0.15f;
        DrawSphereEx((Vector3){ r.x, s * 0.35f, r.z }, s, 9, 6, (Color){ 126, 123, 116, 255 });
        DrawSphereEx((Vector3){ r.x + 0.32f, 0.16f, r.z + 0.2f }, 0.30f, 8, 6, (Color){ 146, 143, 136, 255 });
        DrawSphereEx((Vector3){ r.x - 0.2f, s * 0.72f, r.z }, s * 0.45f, 8, 6, (Color){ 155, 152, 145, 255 });
    }
    static Vector3 grass[150];
    static bool ginit = false;
    if (!ginit) {
        ginit = true;
        for (int i = 0; i < 150; i++) grass[i] = (Vector3){ RandRange(-47, 47), 0.16f, RandRange(-47, 47) };
    }
    for (int i = 0; i < 150; i++) {
        if (fabsf(grass[i].x) < 4.6f || fabsf(grass[i].z) < 4.6f) continue;
        float s = 0.10f + (i % 4) * 0.03f;
        Color gc = (i & 1) ? (Color){ 88, 142, 72, 255 } : (Color){ 112, 157, 82, 255 };
        DrawCubeV(grass[i], (Vector3){ s, 0.24f, s }, gc);
        DrawCubeV((Vector3){ grass[i].x, grass[i].y + 0.14f, grass[i].z }, (Vector3){ s * 0.55f, 0.10f, s * 0.55f },
                  (Color){ 142, 182, 102, 255 });
    }
}

static float Hash01(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return (float)(x >> 8) * (1.0f / 16777216.0f);
}

// Pavement hierarchy for random maps: block pads and curb rings first, then
// asphalt roads, then lane paint. All geometry is opaque and sits a few
// millimetres above the previous layer, so there is no coplanar flicker.
static void DrawCityGround(const WorldMap* map, const CullFrustum* cull) {
    if (map->cityCols <= 0) return;
    const float L = map->limit;
    const float bh = map->cityBlockHalf;
    const float rw = map->cityRoadHalf * 2.0f;
    Color sidewalk = (Color){ 151, 147, 137, 255 };
    Color sidewalk2 = (Color){ 160, 155, 144, 255 };
    Color curb = (Color){ 181, 177, 166, 255 };
    Color asphalt = (Color){ 57, 59, 64, 255 };
    Color dash = (Color){ 224, 196, 92, 255 };
    int grid = map->cityCols;
    for (int gz = 0; gz < grid; gz++) {
        for (int gx = 0; gx < grid; gx++) {
            float cx = map->cityCoords[gx];
            float cz = map->cityCoords[gz];
            if (!Cull_Box(cull, (Vector3){ cx, 0.02f, cz },
                          (Vector3){ bh + 0.2f, 0.10f, bh + 0.2f })) continue;
            int kind = map->siteKinds[gz * grid + gx];
            Color pad = (kind == 5 || kind == 8 || kind == 10) ? (Color){ 89, 119, 81, 255 }
                       : (kind == 6) ? (Color){ 153, 140, 118, 255 }
                       : (kind == 7) ? (Color){ 139, 126, 101, 255 }
                       : (kind == 9) ? (Color){ 157, 153, 143, 255 }
                       : ((gx + gz) & 1) ? sidewalk : sidewalk2;
            DrawCube((Vector3){ cx, 0.002f, cz }, bh * 2.0f, 0.020f, bh * 2.0f, pad);
            if (kind == 5 || kind == 8) {
                Color path = (Color){ 164, 159, 147, 255 };
                DrawCube((Vector3){ cx, 0.014f, cz }, bh * 1.55f, 0.012f, 2.3f, path);
                DrawCube((Vector3){ cx, 0.014f, cz }, 2.3f, 0.012f, bh * 1.55f, path);
            }
            DrawCube((Vector3){ cx, 0.015f, cz - bh }, bh * 2.0f, 0.030f, 0.18f, curb);
            DrawCube((Vector3){ cx, 0.015f, cz + bh }, bh * 2.0f, 0.030f, 0.18f, curb);
            DrawCube((Vector3){ cx - bh, 0.015f, cz }, 0.18f, 0.030f, bh * 2.0f, curb);
            DrawCube((Vector3){ cx + bh, 0.015f, cz }, 0.18f, 0.030f, bh * 2.0f, curb);
        }
    }
    float roads[4];
    int rn = map->cityCols - 1;
    for (int i = 0; i < rn; i++) {
        roads[i] = (map->cityCoords[i] + map->cityCoords[i + 1]) * 0.5f;
    }
    for (int i = 0; i < rn; i++) {
        DrawCube((Vector3){ roads[i], 0.010f, 0 }, rw, 0.030f, L * 2.0f, asphalt);
        DrawCube((Vector3){ 0, 0.010f, roads[i] }, L * 2.0f, 0.030f, rw, asphalt);
    }
    float edge = map->cityEdgeRoad;
    DrawCube((Vector3){  edge, 0.010f, 0 }, 7.0f, 0.030f, L * 2.0f, asphalt);
    DrawCube((Vector3){ -edge, 0.010f, 0 }, 7.0f, 0.030f, L * 2.0f, asphalt);
    DrawCube((Vector3){ 0, 0.010f,  edge }, L * 2.0f, 0.030f, 7.0f, asphalt);
    DrawCube((Vector3){ 0, 0.010f, -edge }, L * 2.0f, 0.030f, 7.0f, asphalt);
    for (int i = 0; i < rn; i++) {
        for (float z = -L + 12.0f; z <= L - 12.0f; z += 12.0f) {
            bool near = false;
            for (int k = 0; k < rn; k++) {
                if (fabsf(z - roads[k]) < map->cityRoadHalf + 2.0f) { near = true; break; }
            }
            if (!near) {
                if (Cull_Sphere(cull, (Vector3){ roads[i], 0.04f, z }, 2.0f))
                    DrawCube((Vector3){ roads[i], 0.040f, z }, 0.16f, 0.012f, 3.0f, dash);
            }
        }
        for (float x = -L + 12.0f; x <= L - 12.0f; x += 12.0f) {
            bool near = false;
            for (int k = 0; k < rn; k++) {
                if (fabsf(x - roads[k]) < map->cityRoadHalf + 2.0f) { near = true; break; }
            }
            if (!near) {
                if (Cull_Sphere(cull, (Vector3){ x, 0.04f, roads[i] }, 2.0f))
                    DrawCube((Vector3){ x, 0.040f, roads[i] }, 3.0f, 0.012f, 0.16f, dash);
            }
        }
    }
    // Zebra crossings on every internal intersection. These are paint only:
    // a few centimetres above the asphalt and below the curb tops.
    Color zebra = (Color){ 205, 202, 190, 255 };
    float zebraOff = map->cityRoadHalf + 1.05f;
    for (int a = 0; a < rn; a++) {
        for (int b = 0; b < rn; b++) {
            float ix = roads[a], iz = roads[b];
            if (!Cull_Sphere(cull, (Vector3){ ix, 0.05f, iz }, zebraOff + 4.0f)) continue;
            for (int side = -1; side <= 1; side += 2) {
                float z0 = iz + (float)side * zebraOff;
                float x0 = ix + (float)side * zebraOff;
                for (int k = -2; k <= 2; k++) {
                    DrawCube((Vector3){ ix + (float)k * 1.25f, 0.046f, z0 },
                             0.58f, 0.012f, 2.0f, zebra);
                    DrawCube((Vector3){ x0, 0.046f, iz + (float)k * 1.25f },
                             2.0f, 0.012f, 0.58f, zebra);
                }
            }
        }
    }
}

static void DrawRandomGroundPatches(const WorldMap* map, const CullFrustum* cull) {
    float range = map->limit * 0.78f;
    for (int i = 0; i < 6; i++) {
        float x = (Hash01(map->seed + (uint32_t)i * 977u) * 2.0f - 1.0f) * range;
        float z = (Hash01(map->seed + (uint32_t)i * 1597u + 31u) * 2.0f - 1.0f) * range;
        float w = 18.0f + Hash01(map->seed + (uint32_t)i * 71u) * 38.0f;
        float h = 14.0f + Hash01(map->seed + (uint32_t)i * 131u) * 30.0f;
        if (!Cull_Sphere(cull, (Vector3){ x, 0.0f, z }, fmaxf(w, h) * 0.75f)) continue;
        Color c = (i & 1) ? (Color){ 168, 148, 112, 255 } : (Color){ 172, 160, 118, 255 };
        DrawPlane((Vector3){ x, -0.012f - (float)i * 0.0002f, z }, (Vector2){ w, h }, c);
    }
}

static void DrawRandomProps(const WorldMap* map, float time, Vector3 camPos) {
    (void)camPos;
    const float L = map->limit;

    // Street lamps are map-owned, so a reshuffled world never leaves a light
    // floating where the old post used to stand.
    for (int i = 0; i < map->streetLampCount; i++) {
        float x = map->streetLamps[i].x, z = map->streetLamps[i].z;
        DrawCylinderEx((Vector3){ x, 0, z }, (Vector3){ x, 0.15f, z }, 0.30f, 0.34f, 8,
                       (Color){ 50, 50, 55, 255 });
        DrawCylinderEx((Vector3){ x, 0.12f, z }, (Vector3){ x, 4.6f, z }, 0.09f, 0.09f, 8,
                       (Color){ 45, 46, 50, 255 });
        DrawCube((Vector3){ x, 4.7f, z }, 0.72f, 0.18f, 0.36f, (Color){ 40, 41, 45, 255 });
        DrawSphereEx((Vector3){ x + 0.2f, 4.55f, z }, 0.14f, 10, 8,
                     (Color){ 255, 250, 220, 255 });
    }

    // Pebbles and rocks are below knee height; they are scenery, not cover.
    for (int i = 0; i < map->pebbleCount; i++) {
        Vector3 p = map->pebbles[i];
        float s = map->pebbleSize[i];
        DrawCubeV(p, (Vector3){ s, 0.07f, s }, (Color){ 122, 107, 87, 255 });
    }
    for (int i = 0; i < map->rockCount; i++) {
        Vector3 r = map->rocks[i];
        float s = map->rockSize[i];
        DrawSphereEx((Vector3){ r.x, s * 0.35f, r.z }, s, 9, 6, (Color){ 126, 123, 116, 255 });
        DrawSphereEx((Vector3){ r.x + s * 0.4f, s * 0.18f, r.z + s * 0.24f }, s * 0.45f, 8, 6,
                     (Color){ 146, 143, 136, 255 });
        DrawSphereEx((Vector3){ r.x - s * 0.25f, s * 0.72f, r.z }, s * 0.42f, 8, 6,
                     (Color){ 155, 152, 145, 255 });
    }
    for (int i = 0; i < map->grassCount; i++) {
        Vector3 g = map->grass[i];
        float s = map->grassSize[i];
        float sway = sinf(time * 1.7f + (float)i * 0.7f) * 0.015f;
        Color gc = (i & 1) ? (Color){ 88, 142, 72, 255 } : (Color){ 112, 157, 82, 255 };
        DrawCubeV((Vector3){ g.x + sway, g.y, g.z }, (Vector3){ s, 0.24f, s }, gc);
        DrawCubeV((Vector3){ g.x + sway * 2.0f, g.y + 0.14f, g.z },
                  (Vector3){ s * 0.55f, 0.10f, s * 0.55f }, (Color){ 142, 182, 102, 255 });
    }
    // Tree planters are tagged by their exact marker colour/size. A trunk and
    // canopy grow from the collision box, so sidewalk greenery reads as a
    // street tree while the planter still blocks movement.
    for (int i = 0; i < map->boxCount; i++) {
        const Box* b = &map->boxes[i];
        if (b->color.r != C_CITY_PLANTER.r || b->color.g != C_CITY_PLANTER.g ||
            b->color.b != C_CITY_PLANTER.b) continue;
        if (fabsf(b->halfExtents.x - 0.55f) > 0.01f ||
            fabsf(b->halfExtents.y - 0.25f) > 0.01f ||
            fabsf(b->halfExtents.z - 0.55f) > 0.01f) continue;
        float x = b->center.x, z = b->center.z;
        float base = b->center.y + b->halfExtents.y;
        float sway = sinf(time * 1.25f + (float)i * 0.9f) * 0.04f;
        DrawCylinderEx((Vector3){ x, base, z }, (Vector3){ x + sway * 0.4f, base + 1.9f, z },
                       0.09f, 0.13f, 6, (Color){ 90, 62, 40, 255 });
        Color leaf = (i & 1) ? (Color){ 70, 120, 58, 255 } : (Color){ 88, 138, 64, 255 };
        Color leafHi = (Color){ 120, 168, 82, 255 };
        DrawSphereEx((Vector3){ x + sway, base + 2.35f, z }, 0.95f, 9, 7, leaf);
        DrawSphereEx((Vector3){ x + sway + 0.55f, base + 2.0f, z + 0.20f }, 0.62f, 8, 6, leaf);
        DrawSphereEx((Vector3){ x + sway - 0.45f, base + 2.65f, z - 0.15f }, 0.55f, 8, 6, leafHi);
    }
    (void)L;
}

void World_DrawLit(const WorldMap* map, float time, Camera3D cam) {
    if (!map) return;
    Vector3 camPos = cam.position;
    CullFrustum cull;
    Cull_Build(&cull, cam);
    // Props are drawn unculled, in their original order. raylib's cylinders
    // emit no normals and inherit the last one, so skipping a lamp/tree would
    // change the shading of every cylinder after it. Buildings and windows are
    // the expensive geometry and keep their frustum cull.
    //
    // The flat ground goes last: drawn first it would shade every pixel under
    // a building before the building overwrites it, and on the ray-traced
    // lighting path that means a full screen of shadow rays thrown away.
    if (map->mode == WORLD_CLASSIC) {
        DrawClassicProps(map, time, camPos);
        static bool init = false;
        static Vector3 peb[110];
        static float pebS[110];
        if (!init) {
            init = true;
            for (int i = 0; i < 110; i++) {
                peb[i] = (Vector3){ RandRange(-47, 47), 0.09f, RandRange(-47, 47) };
                pebS[i] = RandRange(0.06f, 0.17f);
            }
        }
        for (int i = 0; i < 110; i++) {
            if (fabsf(peb[i].x) < 4.2f || fabsf(peb[i].z) < 4.2f) continue;
            DrawCubeV(peb[i], (Vector3){ pebS[i], 0.07f, pebS[i] }, (Color){ 122, 107, 87, 255 });
        }
    } else {
        // Match the normal state the original order left before the props:
        // city ground ends on a DrawCube (-X), patches-only maps end on a
        // DrawPlane (+Y). The first lamps are cylinders and inherit it.
        if (map->cityCols > 0) rlNormal3f(-1.0f, 0.0f, 0.0f);
        else rlNormal3f(0.0f, 1.0f, 0.0f);
        DrawRandomProps(map, time, camPos);
    }
    // Layout order is preserved on purpose: reordering neighbouring wall
    // panels changes which face wins a sub-pixel depth tie and draws bright
    // one-pixel seams along shared edges. Culling already removes most of the
    // hidden geometry, so keep the exact original rasterisation order.
    for (int i = 0; i < map->boxCount; i++) {
        const Box* b = &map->boxes[i];
        if (!Cull_Box(&cull, b->center, b->halfExtents)) continue;
        DrawBoxEnhanced(*b, camPos);
    }

    // Flat ground last. NOTE: DrawGrid draws at y=0, so ground must sit BELOW
    // it (y=-0.02) or the two coplanar surfaces z-fight and flicker whenever
    // the camera moves.
    float gs = map->groundSize;
    DrawPlane((Vector3){ 0, -0.02f, 0 }, (Vector2){ gs, gs },
              (Color){ 178, 160, 122, 255 });
    if (map->mode == WORLD_CLASSIC) {
        // Large soft variation (few big quads = no moire shimmer)
        DrawPlane((Vector3){ -20, -0.012f, -10 }, (Vector2){ 34, 24 }, (Color){ 168, 148, 112, 255 });
        DrawPlane((Vector3){ 22, -0.012f, 18 }, (Vector2){ 28, 22 }, (Color){ 172, 160, 118, 255 });
        DrawPlane((Vector3){ 5, -0.011f, -30 }, (Vector2){ 42, 17 }, (Color){ 165, 148, 112, 255 });
    } else {
        // Patches sit below the painted city slabs, so the order inside this
        // group is unchanged; only the group moved behind the buildings.
        DrawRandomGroundPatches(map, &cull);
        DrawCityGround(map, &cull);
    }

    // raylib's DrawCylinder emits no vertex normals, so every lit cylinder
    // (barrels, lamp posts, actor limbs) inherits whatever normal was set
    // last. The old order drew the ground before the boxes, so all post-world
    // draws inherited DrawCube's final left-face normal (-X). The ground group
    // above ends on a DrawPlane (+Y); restore the old state or the +Y normal
    // leaks into the barrels and turns their flat v5 shading into a bright
    // top-lit stripe. This is a state restore, not a lighting change.
    rlNormal3f(-1.0f, 0.0f, 0.0f);
}

// Grid lines carry no reliable normals: keep them on the default shader.
void World_DrawGrid(const WorldMap* map) {
    if (!map) return;
    // Random maps have painted roads and sidewalk pads; the 2 m debug grid
    // would cut straight through the asphalt and make the city read as a
    // testing range.
    if (map->mode != WORLD_CLASSIC) return;
    int slices = (int)(map->groundSize / 2.0f);
    if (slices < 24) slices = 24;
    if (slices > 180) slices = 180;
    DrawGrid(slices, 2.0f);
}

// Destructible crates are anchored to places the generator already validated
// as walkable (barrel and pickup spots), offset by a seeded angle so every map
// gets a different but reproducible arrangement. The MuJoCo model and the
// gameplay prop list both call this, so they always agree.
int World_GatherPropSpots(const WorldMap* map, Vector3* out, int max) {
    if (!map || !out || max <= 0) return 0;
    const float half = 0.52f;
    Vector3 probe = { half, half, half };
    Vector3 anchors[WORLD_MAX_BOXES];
    int anchorCount = 0;
    for (int i = 0; i < map->barrelCount && anchorCount < WORLD_MAX_BOXES; i++)
        anchors[anchorCount++] = map->barrelSpots[i];
    for (int i = 0; i < map->pickupCount && anchorCount < WORLD_MAX_BOXES; i++)
        anchors[anchorCount++] = map->pickupSpots[i];
    if (anchorCount == 0) {
        anchors[anchorCount++] = (Vector3){ 0.0f, 0.0f, 0.0f };
        anchors[anchorCount++] = (Vector3){ map->limit * 0.45f, 0.0f, 0.0f };
        anchors[anchorCount++] = (Vector3){ 0.0f, 0.0f, -map->limit * 0.45f };
    }

    uint32_t rng = map->seed * 1664525u + 1013904223u;
    int n = 0;
    for (int i = 0; i < anchorCount && n < max; i++) {
        for (int tries = 0; tries < 8; tries++) {
            rng = rng * 1664525u + 1013904223u;
            float a = (float)(rng >> 24) * (2.0f * PI / 256.0f);
            float r = 2.2f + (float)((rng >> 8) & 15u) * 0.22f;
            Vector3 c = { anchors[i].x + cosf(a) * r, half,
                          anchors[i].z + sinf(a) * r };
            if (fabsf(c.x) > map->limit - 2.0f ||
                fabsf(c.z) > map->limit - 2.0f) continue;
            if (World_MoveCollides(c, probe, map->boxes, map->boxCount)) continue;
            bool clear = true;
            for (int k = 0; k < n; k++) {
                if (Vector3Distance(out[k], c) < 2.6f) { clear = false; break; }
            }
            if (!clear) continue;
            for (int b = 0; b < map->barrelCount; b++) {
                if (Vector3Distance(c, map->barrelSpots[b]) < 1.8f) { clear = false; break; }
            }
            if (!clear) continue;
            out[n++] = c;
            break;
        }
    }
    return n;
}
