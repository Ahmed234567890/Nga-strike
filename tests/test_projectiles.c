// Projectile pipeline regression test.
//
// Includes game.c directly so the static fire/step helpers can be exercised
// without opening a window. Only pure simulation + data-structure code runs:
// audio calls are no-ops while the Audio struct is zeroed and no render pass
// is entered.
//
// Built twice:
//   tests/test_projectiles      - stub ragdolls
//   tests/test_projectiles_mj   - MuJoCo corpses are shootable

#include "../src/game/game.c"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);              \
            fprintf(stderr, __VA_ARGS__);                                      \
            fputc('\n', stderr);                                               \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static void ResetGame(Game* g) {
    memset(g, 0, sizeof(*g));
    Weapon_Init(g->weapons, WEAPON_COUNT);
    g->curWeapon = 1; // AKR
    g->camera.position = (Vector3){ 0.0f, 1.0f, 0.0f };
    g->camera.target = (Vector3){ 0.0f, 1.0f, 10.0f };
    g->player.position = (Vector3){ 0.0f, 0.0f, 0.0f };
    g->player.health = 100.0f;
}

static int ActiveProjectiles(const Game* g) {
    int n = 0;
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        if (g->projectiles[i].active) n++;
    }
    return n;
}

static void StepProjectiles(Game* g, int maxFrames) {
    for (int i = 0; i < maxFrames && ActiveProjectiles(g) > 0; i++)
        Game_UpdateProjectiles(g, 1.0f / 60.0f);
}

static void FireAt(Game* g, Vector3 dir, int weapon) {
    g->curWeapon = weapon;
    Vector3 from = g->camera.position;
    Game_SpawnProjectile(g, from, from, dir, weapon);
}

static void TestEnemyBodyShot(void) {
    Game g;
    ResetGame(&g);
    g.enemies[0].alive = true;
    g.enemies[0].health = 100.0f;
    g.enemies[0].maxHealth = 100.0f;
    g.enemies[0].position = (Vector3){ 0.0f, 0.9f, 10.0f };
    g.enemies[0].hasHelmet = false;

    FireAt(&g, (Vector3){ 0, 0, 1 }, 1);
    CHECK(ActiveProjectiles(&g) == 1, "one projectile spawned");
    StepProjectiles(&g, 240);
    CHECK(ActiveProjectiles(&g) == 0, "projectile resolved");
    CHECK(fabsf(g.enemies[0].health - 74.0f) < 0.01f,
          "AKR torso hit did 26, health %.1f", g.enemies[0].health);
    CHECK(g.hits == 1, "hit counter incremented, got %d", g.hits);
    CHECK(g.hitMarkerTimer > 0.0f, "hit marker shown");
    CHECK(g.enemies[0].alertTimer > 0.0f, "enemy alerted by the hit");
}

static void TestEnemyHeadshot(void) {
    Game g;
    ResetGame(&g);
    g.camera.position.y = 1.62f;
    g.camera.target.y = 1.62f;
    g.enemies[0].alive = true;
    g.enemies[0].health = 100.0f;
    g.enemies[0].maxHealth = 100.0f;
    g.enemies[0].position = (Vector3){ 0.0f, 0.9f, 10.0f };
    g.enemies[0].hasHelmet = false;

    FireAt(&g, (Vector3){ 0, 0, 1 }, 1);
    StepProjectiles(&g, 240);
    CHECK(fabsf(g.enemies[0].health - 22.0f) < 0.01f,
          "AKR head hit did 78, health %.1f", g.enemies[0].health);
    CHECK(g.headshots == 1, "headshot counted, got %d", g.headshots);
    CHECK(g.hitMarkerType == 2, "head hit marker type, got %d",
          g.hitMarkerType);
}

static void TestWorldWall(void) {
    Game g;
    ResetGame(&g);
    g.enemies[0].alive = true;
    g.enemies[0].health = 100.0f;
    g.enemies[0].position = (Vector3){ 0.0f, 0.9f, 10.0f };
    g.world.boxes[0] = (Box){
        .center = { 0.0f, 1.5f, 5.0f },
        .halfExtents = { 4.0f, 1.5f, 0.2f },
        .color = WHITE,
    };
    g.world.boxCount = 1;

    FireAt(&g, (Vector3){ 0, 0, 1 }, 1);
    StepProjectiles(&g, 240);
    CHECK(g.enemies[0].health == 100.0f, "wall shields the enemy");
    CHECK(g.decalCursor > 0, "wall impact left a decal");
    CHECK(g.hitMarkerTimer <= 0.0f, "world hit does not show a hit marker");
}

static void TestGroundImpact(void) {
    Game g;
    ResetGame(&g);
    g.camera.position = (Vector3){ 0.0f, 0.2f, 0.0f };
    g.camera.target = (Vector3){ 0.0f, 0.2f, 10.0f };

    FireAt(&g, (Vector3){ 0, 0, 1 }, 1);
    StepProjectiles(&g, 240);
    CHECK(ActiveProjectiles(&g) == 0, "ground stops the projectile");
    CHECK(g.decalCursor > 0, "ground impact left a decal");
}

static void TestLifeExpiry(void) {
    Game g;
    ResetGame(&g);
    // Aim straight up: no world, no body, no ground; the range timer must
    // retire the projectile.
    FireAt(&g, (Vector3){ 0, 1, 0 }, 1);
    StepProjectiles(&g, 240);
    CHECK(ActiveProjectiles(&g) == 0, "range expiry retires the projectile");
    CHECK(g.decalCursor == 0, "miss did not leave a decal");
}

static void TestCheatState(void) {
    Game g;
    ResetGame(&g);

    g.player.health = 3.0f;
    for (int i = 0; i < WEAPON_COUNT; i++) {
        g.weapons[i].ammoInMag = 0;
        g.weapons[i].ammoReserve = 0;
        g.weapons[i].magSize = 7 + i;
        g.weapons[i].reserveMax = 35 + i;
    }
    Game_CheatHeal(&g);
    CHECK(g.player.health == PLAYER_MAX_HEALTH, "heal restores health");
    for (int i = 0; i < WEAPON_COUNT; i++)
        CHECK(g.weapons[i].ammoInMag == g.weapons[i].magSize &&
              g.weapons[i].ammoReserve == g.weapons[i].reserveMax,
              "heal refills weapon %d", i);

    g.player.velocity = (Vector3){ 1, 2, 3 };
    Game_SetCheatFly(&g, true);
    CHECK(g.cheatFly && !g.player.grounded, "fly enables and clears ground state");
    CHECK(g.player.velocity.x == 0 && g.player.velocity.y == 0 &&
          g.player.velocity.z == 0, "fly entry cancels momentum");
    Game_SetCheatFly(&g, false);
    CHECK(!g.cheatFly, "fly disables");

    g.cheatOneHit = g.cheatGod = g.cheatInfAmmo = true;
    g.cheatSuperSpeed = g.cheatNoRecoil = true;
    g.player.speedMul = 1.85f;
    Game_CheatReset(&g);
    CHECK(!g.cheatFly && !g.cheatOneHit && !g.cheatGod && !g.cheatInfAmmo &&
          !g.cheatSuperSpeed && !g.cheatNoRecoil, "reset clears every cheat");
    CHECK(g.player.speedMul == 1.0f, "reset restores normal speed");

    g.net.active = true;
    Game_SetCheatFly(&g, true);
    CHECK(!g.cheatFly, "fly refused in a net session");
    g.net.active = false;

    for (int i = 0; i < 3; i++) {
        g.enemies[i].alive = true;
        g.enemies[i].health = 100.0f;
        g.enemies[i].position = (Vector3){ (float)i, 0.9f, 4.0f };
    }
    Game_CheatKillAll(&g);
    for (int i = 0; i < 3; i++)
        CHECK(!g.enemies[i].alive && g.enemies[i].health <= 0.0f,
              "kill-all drops enemy %d", i);
    CHECK(!g.enemies[3].alive, "kill-all leaves empty slots alone");
}

// Enemy hit resolution is shared by every weapon. One-hit kill must pop a
// helmet and still resolve as a lethal headshot; without the cheat the same
// helmet hit is absorbed.
static void TestOneHitKill(void) {
    Game g;
    ResetGame(&g);
    Enemy* e = &g.enemies[0];
    e->alive = true;
    e->health = 100.0f;
    e->position = (Vector3){ 0.0f, 0.9f, 10.0f };
    e->hasHelmet = true;

    Projectile p = { 0 };
    p.damage = 26.0f;
    p.headDamage = 78.0f;
    p.weapon = 1;
    p.origin = (Vector3){ 0.0f, 1.62f, 5.0f };
    Vector3 head = { 0.0f, 1.62f, 10.0f };
    Ray ray = { .position = p.origin, .direction = { 0, 0, 1 } };

    Game_ApplyBulletHit(&g, &p, BULLET_HIT_ENEMY, 0, true, head,
                        (Vector3){ 0, 1, 0 }, 5.0f, ray);
    CHECK(e->alive && fabsf(e->health - 100.0f) < 0.01f,
          "helmet absorbs a normal headshot");
    CHECK(!e->hasHelmet && g.helmetPops == 1, "helmet pops on a normal hit");

    e->hasHelmet = true;
    e->alive = true;
    e->health = 100.0f;
    g.cheatOneHit = true;
    Game_ApplyBulletHit(&g, &p, BULLET_HIT_ENEMY, 0, true, head,
                        (Vector3){ 0, 1, 0 }, 5.0f, ray);
    CHECK(!e->alive && e->health <= 0.0f, "one-hit kill drops a helmeted enemy");
    CHECK(!e->hasHelmet && g.helmetPops == 2, "one-hit kill pops the helmet too");
    CHECK(g.kills == 1 && g.headshots == 1, "kill and headshot counted");
    g.cheatOneHit = false;
}

// Destructible crate: bullets damage it, a lethal hit shatters it and starts
// the respawn timer. Runs in both builds (the stub crate is static).
static void TestPropShot(void) {
    Game g;
    ResetGame(&g);
    g.camera.position = (Vector3){ 0.0f, 0.5f, 0.0f };
    g.camera.target = (Vector3){ 0.0f, 0.5f, 10.0f };
    Prop* p = &g.props[0];
    p->alive = true;
    p->home = (Vector3){ 0.0f, 0.5f, 10.0f };
    p->position = p->home;
    p->rotation = QuaternionIdentity();
    p->half = (Vector3){ PROP_HALF, PROP_HALF, PROP_HALF };
    p->health = p->maxHealth = PROP_HEALTH;
    p->physId = -1;

    FireAt(&g, (Vector3){ 0, 0, 1 }, 1);
    StepProjectiles(&g, 240);
    CHECK(p->health < PROP_HEALTH - 1.0f, "crate took bullet damage (%.1f)",
          p->health);
    CHECK(g.hitMarkerTimer > 0.0f, "crate hit shows a hit marker");

    int scoreBefore = g.score;
    Game_DamageProp(&g, 0, 1000.0f, p->position, (Vector3){ 0, 0, 1 }, 0);
    CHECK(!p->alive, "crate shatters when health runs out");
    CHECK(p->respawnTimer > 0.0f, "shattered crate schedules a respawn");
    CHECK(g.score > scoreBefore, "crate destruction scores");
    printf("test_projectiles: crate takes damage and shatters\n");
}

// Shotgun: one shell, eight independent pellets with a real spread cone.
static void TestShotgunPelletSpread(void) {
    Game g;
    ResetGame(&g);
    g.curWeapon = 3;
    int before = g.weapons[3].ammoInMag;
    Game_Fire(&g, &g.weapons[3], (Vector3){ 0, 0, 1 });
    CHECK(g.weapons[3].ammoInMag == before - 1,
          "shotgun consumes exactly one shell (%d -> %d)",
          before, g.weapons[3].ammoInMag);
    CHECK(ActiveProjectiles(&g) == 8, "shotgun fires 8 pellets, got %d",
          ActiveProjectiles(&g));
    int distinct = 0;
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        if (!g.projectiles[i].active) continue;
        Vector3 v = Vector3Normalize(g.projectiles[i].velocity);
        for (int j = i + 1; j < MAX_PROJECTILES; j++) {
            if (!g.projectiles[j].active) continue;
            Vector3 o = Vector3Normalize(g.projectiles[j].velocity);
            if (Vector3Distance(v, o) > 1e-4f) distinct++;
        }
    }
    CHECK(distinct > 0, "shotgun pellets fan out instead of stacking");
    StepProjectiles(&g, 240);
    CHECK(ActiveProjectiles(&g) == 0, "all pellets resolve");
    printf("test_projectiles: shotgun spends one shell for 8 spread pellets\n");
}

// Hazard crate: a lethal hit detonates instead of just shattering.
static void TestExplosiveCrate(void) {
    Game g;
    ResetGame(&g);
    FX_InitExplosions(g.explosions, MAX_EXPLOSIONS);
    Prop* p = &g.props[2];
    p->alive = true;
    p->explosive = true;
    p->home = p->position = (Vector3){ 0.0f, 0.5f, 12.0f };
    p->half = (Vector3){ PROP_HALF, PROP_HALF, PROP_HALF };
    p->maxHealth = PROP_HEALTH;
    p->health = 1.0f;
    p->physId = -1;
    g.player.position = (Vector3){ 0.0f, 0.0f, 10.5f };
    g.player.health = 100.0f;

    Game_DamageProp(&g, 2, 50.0f, p->position, (Vector3){ 0, 0, 1 }, 0);
    CHECK(!p->alive, "explosive crate dies");
    int active = 0;
    for (int i = 0; i < MAX_EXPLOSIONS; i++) if (g.explosions[i].active) active++;
    CHECK(active > 0, "explosive crate spawns a blast");
    CHECK(g.player.health < 100.0f, "blast hurts the nearby player (%.1f)",
          g.player.health);
    printf("test_projectiles: explosive crate detonates\n");
}

static void TestShadowGatherParts(void) {
    static Game g;
    memset(&g, 0, sizeof(g));
    ResetGame(&g);
    g.world.mode = WORLD_RANDOM;
    g.world.limit = 100.0f;
    g.world.boxCount = 0;
    g.camera.position = (Vector3){ 0.0f, 1.6f, -10.0f };
    g.set.pointLights = true;
    Enemy_InitAll(g.enemies, MAX_ENEMIES, NULL, 0);

    ShadowBlocker out[SHADOW_MAX_BLOCKERS];
    int n = 0;
    GatherShadowBlockers(&g, out, &n);
    CHECK(n == 4 + MAX_ENEMIES * 4,
          "expected 4 local + %d enemy shadow parts, got %d",
          MAX_ENEMIES * 4, n);
    for (int i = 0; i < n; i++) {
        CHECK(out[i].box.halfExtents.x > 0.0f &&
              out[i].box.halfExtents.y > 0.0f &&
              out[i].box.halfExtents.z > 0.0f,
              "gathered shadow part %d degenerate", i);
        CHECK(out[i].box.halfExtents.y <= 0.45f,
              "gathered shadow part %d is still a full-body box (half %.2f)",
              i, out[i].box.halfExtents.y);
        if (i > 0)
            CHECK(BlockerDistSq(&out[i - 1].box, g.camera.position) <=
                  BlockerDistSq(&out[i].box, g.camera.position) + 1e-3f,
                  "gathered shadow parts are not sorted nearest-first at %d", i);
    }

    static NetPeer peer;
    memset(&peer, 0, sizeof(peer));
    peer.pos = (Vector3){ 2.0f, 0.0f, 3.0f };
    peer.yaw = 0.0f;
    peer.flags = NETF_ALIVE;
    Box remote[4];
    int rn = Net_GatherPlayerShadowBoxes(&peer, remote, 4);
    CHECK(rn == 4, "remote player silhouette should have 4 boxes, got %d", rn);
    CHECK(fabsf(remote[0].center.x - remote[1].center.x) > 0.2f,
          "remote player legs collapsed");
    peer.flags = 0;
    CHECK(Net_GatherPlayerShadowBoxes(&peer, remote, 4) == 0,
          "dead remote player emitted shadow blockers");
    printf("test_projectiles: actor shadow blockers split into body parts\n");
}

#ifdef NGA_WITH_MUJOCO
static void TestCorpseShot(void) {
    Game g;
    ResetGame(&g);

    WorldMap map;
    memset(&map, 0, sizeof(map));
    RagdollWorld* rw = Ragdoll_Create(&map, 1);
    CHECK(rw != NULL, "ragdoll world for corpse shot");
    if (!rw) return;

    RagdollStyle style = {
        .body = (Color){ 50, 80, 140, 255 },
        .pants = (Color){ 35, 40, 50, 255 },
        .skin = (Color){ 210, 165, 125, 255 },
        .dark = (Color){ 18, 20, 26, 255 },
        .helmet = (Color){ 60, 62, 60, 255 },
        .hasHelmet = false,
    };
    int slot = Ragdoll_Spawn(rw, (Vector3){ 0, 0, 10 }, 0.0f,
                             (Vector3){ 0, 1.0f, 10 },
                             (Vector3){ 0, 1, 0 }, 0.0f, &style, 3u);
    CHECK(slot == 0, "corpse spawned");
    for (int i = 0; i < 150; i++) Ragdoll_Update(rw, 1.0f / 60.0f);

    Vector3 pelvis = { 0 };
    CHECK(Ragdoll_DebugPelvis(rw, slot, &pelvis), "corpse pelvis readable");
    if (!isfinite(pelvis.y)) {
        Ragdoll_Destroy(rw);
        return;
    }

    g.ragdolls = rw;
    g.camera.position = (Vector3){ pelvis.x, pelvis.y, pelvis.z - 2.0f };
    g.camera.target = (Vector3){ pelvis.x, pelvis.y, pelvis.z + 2.0f };

    Vector3 before = pelvis;
    FireAt(&g, (Vector3){ 0, 0, 1 }, 1);
    StepProjectiles(&g, 240);
    CHECK(g.hitMarkerTimer > 0.0f, "corpse hit shows a hit marker");
    CHECK(g.hitMarkerType == 1, "corpse hit marker type, got %d",
          g.hitMarkerType);
    CHECK(g.enemies[0].health == 0.0f, "corpse hit did not damage enemies");

    for (int i = 0; i < 40; i++) Ragdoll_Update(rw, 1.0f / 60.0f);
    Vector3 after = { 0 };
    CHECK(Ragdoll_DebugPelvis(rw, slot, &after), "corpse still simulated");
    float moved = Vector3Distance(before, after);
    CHECK(moved > 0.02f, "bullet impulse moved the corpse (%.3f m)", moved);

    Ragdoll_Destroy(rw);
}
#endif

// Explosion state is pure simulation data (the flipbook only loads during a
// real render pass). Verify the pool fills, expires and never overruns.
static void TestExplosionLifecycle(void) {
    Game g;
    memset(&g, 0, sizeof(g));
    FX_InitExplosions(g.explosions, MAX_EXPLOSIONS);
    int active = 0;
    for (int i = 0; i < MAX_EXPLOSIONS; i++) if (g.explosions[i].active) active++;
    CHECK(active == 0, "explosion pool starts empty");

    Vector3 at = { 2.0f, 0.9f, -3.0f };
    FX_SpawnExplosion(g.explosions, MAX_EXPLOSIONS, g.particles, MAX_PARTICLES, at, 5);
    active = 0;
    for (int i = 0; i < MAX_EXPLOSIONS; i++) if (g.explosions[i].active) active++;
    CHECK(active == 1, "one explosion becomes active, got %d", active);
    const Explosion* e = &g.explosions[0];
    CHECK(e->life > 0.0f, "explosion has a lifetime");
    CHECK(e->fire[0].life > 0.0f, "fire puffs spawned");
    CHECK(e->smoke[0].life > 0.0f, "smoke puffs spawned");
    CHECK(e->debris[0].life > 0.0f, "debris spawned");
    CHECK(e->sparks[0].life > 0.0f, "sparks spawned");

    for (int i = 0; i < 8 * 60; i++) FX_UpdateExplosions(g.explosions, MAX_EXPLOSIONS, 1.0f / 60.0f);
    active = 0;
    for (int i = 0; i < MAX_EXPLOSIONS; i++) if (g.explosions[i].active) active++;
    CHECK(active == 0, "explosion expires after its lifetime");

    // Overfill the pool: active count must stay bounded and positions finite.
    for (int s = 0; s < MAX_EXPLOSIONS + 4; s++) {
        Vector3 p = { (float)s, 0.9f, -(float)s };
        FX_SpawnExplosion(g.explosions, MAX_EXPLOSIONS, g.particles, MAX_PARTICLES, p, 4);
    }
    active = 0;
    for (int i = 0; i < MAX_EXPLOSIONS; i++) {
        if (!g.explosions[i].active) continue;
        active++;
        CHECK(isfinite(g.explosions[i].origin.x + g.explosions[i].origin.z),
              "explosion origin stays finite");
        CHECK(isfinite(g.explosions[i].debris[0].velocity.x),
              "debris velocity stays finite");
    }
    CHECK(active == MAX_EXPLOSIONS,
          "overfilled pool keeps exactly %d slots, got %d", MAX_EXPLOSIONS, active);
    for (int i = 0; i < 10 * 60; i++) FX_UpdateExplosions(g.explosions, MAX_EXPLOSIONS, 1.0f / 60.0f);
    active = 0;
    for (int i = 0; i < MAX_EXPLOSIONS; i++) if (g.explosions[i].active) active++;
    CHECK(active == 0, "overfilled pool expires cleanly");
}

int main(void) {
    printf("== projectiles (%s) ==\n",
#ifdef NGA_WITH_MUJOCO
           "MuJoCo"
#else
           "stub"
#endif
    );

    TestEnemyBodyShot();
    TestEnemyHeadshot();
    TestWorldWall();
    TestGroundImpact();
    TestLifeExpiry();
    TestExplosionLifecycle();
    TestCheatState();
    TestOneHitKill();
    TestPropShot();
    TestShotgunPelletSpread();
    TestExplosiveCrate();
    TestShadowGatherParts();
#ifdef NGA_WITH_MUJOCO
    TestCorpseShot();
#else
    printf("corpse-shot test skipped: MuJoCo build disabled\n");
#endif

    if (failures) {
        fprintf(stderr, "%d projectile test(s) failed\n", failures);
        return 1;
    }
    printf("projectile tests passed\n");
    return 0;
}
