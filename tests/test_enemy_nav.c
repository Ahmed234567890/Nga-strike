#include "ai/enemy.h"
#include "world/world.h"
#include "player/player.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// Regression test for the bot stuck detector and coarse A* fallback. A bot is
// placed in a dead-end corridor facing the target through the end wall. Local
// steering cannot slide out, so after 1.25 s it must log AI STUCK, request a
// World_NavPath around the corridor and follow it back out.

static int failures;
static int stuckLogs;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);               \
            fprintf(stderr, __VA_ARGS__);                                      \
            fputc('\n', stderr);                                               \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static void CaptureLog(int level, const char* text, va_list args) {
    (void)level;
    char buf[512];
    vsnprintf(buf, sizeof(buf), text, args);
    if (strstr(buf, "AI STUCK")) {
        stuckLogs++;
        printf("captured: %s\n", buf);
    }
}

static void AddWall(WorldMap* m, Vector3 center, Vector3 half) {
    m->boxes[m->boxCount++] =
        (Box){ center, half, (Color){ 100, 100, 100, 255 } };
}

// 3x3 city-sized bounds are irrelevant here; only limit, boxes and the nav
// raster are used by Enemy_UpdateAll.
static void BuildNavGrid(WorldMap* m) {
    m->navCell = (2.0f * m->limit) / WORLD_NAV_DIM;
    m->navReady = true;
    Vector3 half = { 0.35f, 0.9f, 0.35f };
    for (int z = 0; z < WORLD_NAV_DIM; z++) {
        for (int x = 0; x < WORLD_NAV_DIM; x++) {
            Vector3 p = { -m->limit + ((float)x + 0.5f) * m->navCell, 0.9f,
                          -m->limit + ((float)z + 0.5f) * m->navCell };
            m->navBlocked[z * WORLD_NAV_DIM + x] =
                World_MoveCollides(p, half, m->boxes, m->boxCount);
        }
    }
}

static void SetupEnemy(Enemy* e, Vector3 position, Vector3 target) {
    Enemy_InitAll(e, 1, NULL, 0);
    e->position = position;
    e->spawnPoint = position;
    e->homePos = position;
    e->lastPos = position;
    e->alive = true;
    e->health = e->maxHealth = 100.0f;
    e->state = E_CHASE;
    e->alertTimer = 30.0f;
    e->lastSeenPos = target;
}

static void SetupTarget(Player* p, EnemyTarget* t, Vector3 position) {
    memset(p, 0, sizeof(*p));
    p->position = position;
    p->health = 100.0f;
    memset(t, 0, sizeof(*t));
    t->player = p;
    t->eye = (Vector3){ position.x, 1.6f, position.z };
    t->enemyId = -1;
}

static int RunFrames(Enemy* e, EnemyTarget* t, const WorldMap* m, int frames,
                     float* damageFlash, int* navFrames) {
    DamageIndicator inds[4];
    memset(inds, 0, sizeof(inds));
    int sawNav = 0;
    for (int i = 0; i < frames; i++) {
        float dt = 1.0f / 60.0f;
        Enemy_UpdateAll(e, 1, 1, t, 1, m->boxes, m->boxCount, m, m->limit,
                        m->enemySpawns, m->enemySpawnCount, NULL, dt, inds, 4,
                        damageFlash, (float)i * dt);
        if (e->navActive) {
            sawNav++;
            if (navFrames) (*navFrames)++;
        }
    }
    return sawNav;
}

static void TestStuckInDeadEnd(void) {
    static WorldMap m;
    memset(&m, 0, sizeof(m));
    m.limit = 20.0f;
    AddWall(&m, (Vector3){ 0.0f, 1.5f, 2.0f }, (Vector3){ 2.0f, 1.5f, 0.5f });
    AddWall(&m, (Vector3){ -1.55f, 1.5f, -2.0f }, (Vector3){ 0.2f, 1.5f, 4.5f });
    AddWall(&m, (Vector3){ 1.55f, 1.5f, -2.0f }, (Vector3){ 0.2f, 1.5f, 4.5f });
    BuildNavGrid(&m);

    static Enemy e;
    static Player p;
    EnemyTarget t;
    SetupEnemy(&e, (Vector3){ 0.0f, 0.9f, 0.0f },
               (Vector3){ 0.0f, 0.0f, 5.0f });
    SetupTarget(&p, &t, (Vector3){ 0.0f, 0.0f, 5.0f });

    float flash = 0;
    int navFrames = 0;
    stuckLogs = 0;
    int sawNav = RunFrames(&e, &t, &m, 360, &flash, &navFrames);
    CHECK(stuckLogs >= 1, "stuck bot never logged AI STUCK");
    CHECK(sawNav > 0, "stuck bot never activated the nav fallback");
    CHECK(e.navCount > 0, "nav fallback produced no waypoints");
    CHECK(e.position.z < -1.0f,
          "bot did not follow the detour out of the dead end (z=%.2f)",
          e.position.z);
    printf("test_enemy_nav: stuck at end wall, %d nav frames, %d waypoints, "
           "detour reached z=%.1f\n", navFrames, e.navCount, e.position.z);
}

static void TestOpenFieldKeepsLocalSteering(void) {
    static WorldMap m;
    memset(&m, 0, sizeof(m));
    m.limit = 20.0f;
    BuildNavGrid(&m);

    static Enemy e;
    static Player p;
    EnemyTarget t;
    SetupEnemy(&e, (Vector3){ -4.0f, 0.9f, 0.0f }, (Vector3){ 4.0f, 0.0f, 0.0f });
    SetupTarget(&p, &t, (Vector3){ 4.0f, 0.0f, 0.0f });

    float flash = 0;
    Vector3 start = e.position;
    int sawNav = RunFrames(&e, &t, &m, 180, &flash, NULL);
    CHECK(sawNav == 0,
          "open-field bot requested A* fallback without being stuck");
    CHECK(Vector3Distance(e.position, start) > 0.1f,
          "open-field bot never moved");
    printf("test_enemy_nav: open field moved %.2fm without nav fallback\n",
           Vector3Distance(e.position, start));
}

static void TestActiveCountTransitions(void) {
    static Enemy e[6];
    Enemy_InitAll(e, 6, NULL, 0);

    // Lower the cap: slots above it are parked, the rest keep fighting.
    Enemy_SetActiveCount(e, 6, 4, true);
    CHECK(e[0].alive && e[3].alive, "lowering the cap killed active bots");
    CHECK(!e[4].alive && e[4].respawnTimer >= 1e9f,
          "slot above the cap was not parked");

    // Raise it again: existing bots must survive untouched; only the new
    // slots trickle back in.
    e[0].position = (Vector3){ 123.0f, 0.9f, 456.0f };
    e[0].health = 77.0f;
    Enemy_SetActiveCount(e, 6, 6, true);
    CHECK(e[0].alive && fabsf(e[0].health - 77.0f) < 0.01f &&
          e[0].position.x == 123.0f,
          "raising the cap reset an active bot");
    CHECK(!e[4].alive && e[4].respawnTimer > 0.0f && e[4].respawnTimer < 10.0f,
          "newly enabled slot did not get a stagger timer (%.2f)",
          e[4].respawnTimer);

    // AI off/on: active slots get staggered, extra slots stay parked.
    Enemy_SetActiveCount(e, 6, 3, false);
    CHECK(!e[0].alive && e[0].respawnTimer <= 0.0f,
          "AI off should clear the active timer");
    CHECK(e[5].respawnTimer >= 1e9f, "AI off should park extra slots");
    Enemy_SetActiveCount(e, 6, 3, true);
    CHECK(!e[0].alive && e[0].respawnTimer > 0.0f && e[0].respawnTimer < 10.0f,
          "AI on should stagger active slots (%.2f)", e[0].respawnTimer);
    CHECK(e[3].respawnTimer >= 1e9f, "AI on revived a slot above the cap");
    printf("test_enemy_nav: bot cap preserves active squad and parks extras\n");
}

static void TestShadowSilhouette(void) {
    static Enemy e[2];
    Enemy_InitAll(e, 1, NULL, 0);
    e[0].facing = 0.0f;
    e[0].walkPhase = 0.0f;
    e[0].aimTimer = 0.0f;
    e[0].burstLeft = 0;
    e[0].state = E_PATROL;
    e[0].position = (Vector3){ 5.0f, 0.9f, -3.0f };

    Box parts[8];
    int n = Enemy_GatherShadowBoxes(&e[0], parts, 8);
    CHECK(n == 4, "enemy silhouette should have 4 boxes, got %d", n);
    float minY = 1e9f, maxY = -1e9f, minX = 1e9f, maxX = -1e9f;
    for (int i = 0; i < n; i++) {
        CHECK(parts[i].halfExtents.x > 0.0f && parts[i].halfExtents.y > 0.0f &&
              parts[i].halfExtents.z > 0.0f,
              "enemy shadow part %d has degenerate extents", i);
        minY = fminf(minY, parts[i].center.y - parts[i].halfExtents.y);
        maxY = fmaxf(maxY, parts[i].center.y + parts[i].halfExtents.y);
        minX = fminf(minX, parts[i].center.x - parts[i].halfExtents.x);
        maxX = fmaxf(maxX, parts[i].center.x + parts[i].halfExtents.x);
    }
    CHECK(minY > -0.05f && minY < 0.10f, "enemy feet not at ground: %.2f", minY);
    CHECK(maxY > 1.80f && maxY < 1.95f, "enemy head height wrong: %.2f", maxY);
    CHECK(maxX - minX > 0.45f && maxX - minX < 0.65f,
          "enemy silhouette width wrong: %.2f", maxX - minX);

    // Leg boxes sit apart horizontally when facing +Z, and separate along Z
    // after a 90 degree turn.
    CHECK(parts[0].center.x < parts[1].center.x,
          "enemy legs collapsed into one column");
    e[0].facing = PI * 0.5f;
    n = Enemy_GatherShadowBoxes(&e[0], parts, 8);
    CHECK(n == 4 && fabsf(parts[0].center.x - parts[1].center.x) < 0.01f &&
          fabsf(parts[0].center.z - parts[1].center.z) > 0.15f,
          "enemy silhouette did not rotate with facing");

    // Cover crouch lowers the silhouette; dead bots emit no blockers.
    float headY = parts[3].center.y;
    e[0].state = E_COVER;
    n = Enemy_GatherShadowBoxes(&e[0], parts, 8);
    CHECK(n == 4 && parts[3].center.y < headY - 0.10f,
          "enemy cover crouch did not lower shadow parts");
    CHECK(Enemy_GatherShadowBoxes(&e[0], parts, 2) == 2,
          "enemy silhouette ignored max count");
    CHECK(Enemy_GatherShadowBoxes(&e[0], parts, 0) == 0,
          "enemy silhouette ignored zero max");
    e[0].alive = false;
    CHECK(Enemy_GatherShadowBoxes(&e[0], parts, 8) == 0,
          "dead enemy emitted shadow blockers");

    // Local player silhouette: same split body, feet-anchored.
    static Player p;
    Player_Init(&p);
    p.position = (Vector3){ -2.0f, 0.0f, 4.0f };
    Box pb[8];
    int pn = Player_GatherShadowBoxes(&p, 0.0f, pb, 8);
    CHECK(pn == 4, "player silhouette should have 4 boxes, got %d", pn);
    CHECK(fabsf(pb[1].center.x - pb[0].center.x) > 0.2f,
          "player legs collapsed");
    CHECK(pb[3].center.y + pb[3].halfExtents.y > 1.85f,
          "player head too low");
    p.position = (Vector3){ 0.0f, 0.0f, 0.0f };
    p.health = 0.0f;
    CHECK(Player_GatherShadowBoxes(&p, 0.0f, pb, 8) == 0,
          "dead local player emitted shadow blockers");

    printf("test_enemy_nav: pose-fitted actor shadows split into head/torso/legs\n");
}

int main(void) {
    SetTraceLogCallback(CaptureLog);
    TestStuckInDeadEnd();
    TestOpenFieldKeepsLocalSteering();
    TestActiveCountTransitions();
    TestShadowSilhouette();
    if (failures) {
        fprintf(stderr, "test_enemy_nav: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_enemy_nav: stuck detection and A* fallback OK\n");
    return 0;
}
