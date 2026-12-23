#include "game/game.h"
#include "player/player.h"
#include "player/weapon.h"
#include "ai/enemy.h"
#include "world/pickup.h"
#include "render/damage_fx.h"
#include "render/fx.h"
#include "ui/ui.h"
#include "rlgl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum {
    BULLET_HIT_NONE = 0,
    BULLET_HIT_WORLD,
    BULLET_HIT_ENEMY,
    BULLET_HIT_PEER,
    BULLET_HIT_BARREL,
    BULLET_HIT_PROP,
    BULLET_HIT_RAGDOLL,
};

// Bullets arc slightly. Full gravity (-25) made pistol shots at 90 m drop
// almost 40 cm; this keeps the arc visible without fighting the crosshair.
#define BULLET_GRAVITY (-4.0f)

static void Game_UpdateProjectiles(Game* g, float dt);
static void Game_DrawProjectiles(const Game* g);
static void ExplodeBarrel(Game* g, int idx, Vector3 hitPos, int credit, bool fromNet);
static void Game_PropBlast(Game* g, int idx, Vector3 c, Vector3 hitPos,
                           bool fromNet, int credit);

static Vector3 ShotDir(const Game* g, const Weapon* w, Vector3 forward) {
    float spread = w->spreadHip + (w->spreadAds - w->spreadHip) * g->adsBlend;
    if (g->moving) spread *= 1.6f;
    if (g->sprintBlend > 0.3f) spread *= 1.5f;
    if (!g->player.grounded) spread *= 1.8f;
    if (g->muzzleTimer > 0) spread *= 1.25f;
    Vector3 up = { 0, 1, 0 };
    Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, up));
    Vector3 realUp = Vector3CrossProduct(right, forward);
    float a = RandomFloat() * 2.0f * PI;
    float r = sqrtf(RandomFloat()) * spread;
    Vector3 d = Vector3Add(forward, Vector3Scale(right, cosf(a) * r));
    d = Vector3Add(d, Vector3Scale(realUp, sinf(a) * r));
    return Vector3Normalize(d);
}

static void Barrels_Init(Barrel* b, const Vector3* spots, int n) {
    if (n > MAX_BARRELS) n = MAX_BARRELS;
    for (int i = 0; i < MAX_BARRELS; i++) {
        b[i].position = (Vector3){ 0, -1000.0f, 0 };
        b[i].radius = BARREL_RADIUS;
        b[i].health = BARREL_HEALTH;
        b[i].alive = (i < n && spots);
        if (b[i].alive) b[i].position = spots[i];
        b[i].respawnTimer = b[i].alive ? 0.0f : 1e9f;
        b[i].flash = 0;
    }
}

// ---- Destructible props --------------------------------------------------
// Crates live in the gameplay layer (health, respawn, hit feedback). When the
// MuJoCo build is active their transforms come from free rigid bodies in the
// physics world; otherwise they stay at their home spot but still shatter.
static BoundingBox PropBox(const Prop* p) {
    Matrix m = QuaternionToMatrix(p->rotation);
    Vector3 h = p->half;
    Vector3 ext = {
        fabsf(m.m0) * h.x + fabsf(m.m4) * h.y + fabsf(m.m8) * h.z,
        fabsf(m.m1) * h.x + fabsf(m.m5) * h.y + fabsf(m.m9) * h.z,
        fabsf(m.m2) * h.x + fabsf(m.m6) * h.y + fabsf(m.m10) * h.z,
    };
    return (BoundingBox){ Vector3Subtract(p->position, ext),
                          Vector3Add(p->position, ext) };
}

static void Props_Init(Game* g) {
    Vector3 homes[MAX_PROPS];
    int n = World_GatherPropSpots(&g->world, homes, MAX_PROPS);
    int physN = Phys_PropCount(g->phys);
    for (int i = 0; i < MAX_PROPS; i++) {
        Prop* p = &g->props[i];
        memset(p, 0, sizeof(*p));
        p->half = (Vector3){ PROP_HALF, PROP_HALF, PROP_HALF };
        p->rotation = QuaternionIdentity();
        p->maxHealth = PROP_HEALTH;
        p->health = PROP_HEALTH;
        p->alive = i < n;
        p->home = p->alive ? homes[i] : (Vector3){ 0.0f, -1000.0f, 0.0f };
        p->position = p->home;
        // Every third crate is a red hazard crate: destroying it detonates.
        p->explosive = p->alive && (i % 3) == 2;
        p->physId = i < physN ? i : -1;
        p->respawnTimer = p->alive ? 0.0f : 1e9f;
        if (p->alive && p->physId >= 0) {
            Vector3 pp, pv;
            Quaternion pr;
            if (Phys_GetProp(g->phys, p->physId, &pp, &pr, &pv)) {
                p->position = pp;
                p->rotation = pr;
                p->velocity = pv;
            }
        }
    }
}

static void Prop_Respawn(Game* g, Prop* p) {
    p->alive = true;
    p->health = p->maxHealth;
    p->flash = 0;
    p->respawnTimer = 0;
    p->position = p->home;
    p->rotation = QuaternionIdentity();
    p->velocity = (Vector3){ 0 };
    if (p->physId >= 0)
        Phys_SetPropPose(g->phys, p->physId, p->home, QuaternionIdentity());
}

static void Props_Update(Game* g, float dt) {
    bool client = g->net.active && g->net.mode == NET_CLIENT;
    bool clientMirror = client && g->net.psnapValid;
    for (int i = 0; i < MAX_PROPS; i++) {
        Prop* p = &g->props[i];
        if (p->flash > 0) p->flash -= dt;
        // With a host prop snapshot the client mirrors transforms/health and
        // must not simulate, destroy or respawn crates on its own.
        if (clientMirror) continue;
        if (!p->alive) {
            if (client || p->respawnTimer >= 1e8f) continue;
            p->respawnTimer -= dt;
            if (p->respawnTimer <= 0) {
                // Do not materialise a crate on top of any living player.
                bool blocked = Vector3Distance(g->player.position, p->home) < 3.0f;
                if (!blocked && g->net.active && g->net.mode == NET_HOST) {
                    for (int k = 0; k < NET_MAX_PLAYERS; k++) {
                        const NetPeer* peer = &g->net.peers[k];
                        if (!peer->used || peer->id == g->net.myId) continue;
                        if ((peer->flags & NETF_ALIVE) &&
                            Vector3Distance(peer->targetPos, p->home) < 3.0f) {
                            blocked = true;
                            break;
                        }
                    }
                }
                if (blocked)
                    p->respawnTimer = 1.5f;
                else
                    Prop_Respawn(g, p);
            }
            continue;
        }
        if (p->physId >= 0) {
            Vector3 pp, pv;
            Quaternion pr;
            if (Phys_GetProp(g->phys, p->physId, &pp, &pr, &pv)) {
                p->position = pp;
                p->rotation = pr;
                p->velocity = pv;
            } else {
                p->alive = false;
                p->respawnTimer = PROP_RESPAWN_TIME;
            }
        }
    }
}

// Authoritative crate damage (host or single-player). On a client this is a
// local prediction only: it plays the hit feedback and asks the host to apply
// the damage, so crate health/destruction can never diverge between peers.
static void Game_DamageProp(Game* g, int idx, float dmg, Vector3 hitPos,
                            Vector3 dir, int credit) {
    if (idx < 0 || idx >= MAX_PROPS) return;
    Prop* p = &g->props[idx];
    if (!p->alive) return;
    bool client = g->net.active && g->net.mode == NET_CLIENT;
    p->flash = 0.12f;
    FX_SpawnWoodSplinters(g->particles, MAX_PARTICLES, hitPos, 6);
    Audio_PlayHit(&g->audio, 1.22f + RandomFloat() * 0.10f);
    g->hitMarkerType = 1;
    g->hitMarkerTimer = HITMARKER_TIME;
    if (client) {
        Net_SendPropHit(&g->net, idx, dmg, hitPos, dir);
        return;
    }
    p->health -= dmg;
    if (p->physId >= 0 && Vector3LengthSqr(dir) > 1e-4f) {
        Vector3 imp = Vector3Scale(Vector3Normalize(dir), dmg * 1.1f);
        imp.y += dmg * 0.10f;
        Phys_ApplyPropImpulse(g->phys, p->physId, imp, hitPos);
    }
    if (p->health > 0) return;

    p->alive = false;
    p->respawnTimer = PROP_RESPAWN_TIME;
    FX_SpawnWoodSplinters(g->particles, MAX_PARTICLES, p->position, 24);
    FX_SpawnSmoke(g->particles, MAX_PARTICLES, p->position, 3);
    FX_AddDecal(g->decals, MAX_DECALS,
                (Vector3){ p->position.x, 0.10f, p->position.z }, 0.85f,
                (Color){ 74, 54, 32, 200 }, &g->decalCursor);
    Audio_PlayHit(&g->audio, 0.72f);
    // credit follows the player who caused the destruction; chain reactions
    // started by a remote client's shot must not pay the host instead.
    if (!g->net.active || credit == g->net.myId) g->score += 15;
    if (p->physId >= 0) Phys_ParkProp(g->phys, p->physId);
    if (p->explosive)
        Game_PropBlast(g, idx, p->position, hitPos, false, credit);
}

// Radial blast on crates: impulse the rigid bodies outward and up, damage by
// distance. Called from ExplodeBarrel so barrels chain into crates. Host/solo
// only: clients receive the resulting alive/pose state in the host snapshot.
static void Props_Blast(Game* g, Vector3 c, float radius, float power, int credit) {
    if (g->net.active && g->net.mode == NET_CLIENT) return;
    for (int i = 0; i < MAX_PROPS; i++) {
        Prop* p = &g->props[i];
        if (!p->alive) continue;
        float d = Vector3Distance(p->position, c);
        if (d > radius) continue;
        float fall = 1.0f - d / radius;
        Vector3 away = d > 0.01f
            ? Vector3Scale(Vector3Subtract(p->position, c), 1.0f / d)
            : (Vector3){ 0.0f, 1.0f, 0.0f };
        if (p->physId >= 0) {
            Vector3 imp = Vector3Scale(away, power * fall);
            imp.y += power * fall * 0.45f;
            Phys_ApplyPropImpulse(g->phys, p->physId, imp, p->position);
        }
        Game_DamageProp(g, i, BARREL_DAMAGE * 0.7f * fall, p->position, away, credit);
    }
}

static void DrawProps(const Game* g, float time, bool fakeBlobs) {
    for (int i = 0; i < MAX_PROPS; i++) {
        const Prop* p = &g->props[i];
        if (!p->alive) continue;
        if (fakeBlobs) {
            rlDrawRenderBatchActive();
            rlDisableDepthMask();
            DrawCylinder((Vector3){ p->position.x, 0.14f, p->position.z },
                         0.72f, 0.72f, 0.02f, 10, (Color){ 0, 0, 0, 60 });
            rlDrawRenderBatchActive();
            rlEnableDepthMask();
        }
        bool hot = p->flash > 0;
        Color wood = hot ? WHITE : p->explosive ? (Color){ 138, 46, 34, 255 }
                                               : (Color){ 132, 96, 58, 255 };
        Color dark = hot ? WHITE : p->explosive ? (Color){ 78, 24, 18, 255 }
                                               : (Color){ 88, 60, 34, 255 };
        Color steel = hot ? WHITE : (Color){ 70, 70, 74, 255 };
        Matrix rot = QuaternionToMatrix(p->rotation);
        rlPushMatrix();
        rlTranslatef(p->position.x, p->position.y, p->position.z);
        rlMultMatrixf((const float*)&rot);
        DrawCube((Vector3){ 0 }, 0.98f, 0.98f, 0.98f, wood);
        DrawCube((Vector3){ 0, 0.36f, 0 }, 1.02f, 0.10f, 1.02f, dark);
        DrawCube((Vector3){ 0, -0.36f, 0 }, 1.02f, 0.10f, 1.02f, dark);
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sz = -1; sz <= 1; sz += 2) {
                DrawCube((Vector3){ sx * 0.44f, 0, sz * 0.44f },
                         0.12f, 1.01f, 0.12f, dark);
                DrawCube((Vector3){ sx * 0.445f, 0.30f, sz * 0.445f },
                         0.10f, 0.10f, 0.10f, steel);
            }
        }
        // Damage cracks: dark chips grow as health drops.
        float hurt = 1.0f - ClampF(p->health / p->maxHealth, 0.0f, 1.0f);
        if (hurt > 0.25f) {
            DrawCube((Vector3){ 0.12f, 0.05f, 0.50f },
                     0.30f * hurt, 0.05f + 0.28f * hurt, 0.02f,
                     (Color){ 52, 34, 20, 255 });
        }
        if (p->explosive) {
            Color haz = hot ? WHITE : (Color){ 235, 190, 60, 255 };
            DrawCube((Vector3){ 0, 0.02f, 0.505f }, 0.72f, 0.15f, 0.02f, haz);
            DrawCube((Vector3){ 0, 0.02f, -0.505f }, 0.72f, 0.15f, 0.02f, haz);
            DrawSphereEx((Vector3){ 0, 0.44f, 0 }, 0.055f, 6, 4,
                         (Color){ 255, 60, 40, 255 });
        }
        rlPopMatrix();
        (void)time;
    }
}

static void Game_PrepareLighting(Game* g);

static void Game_ResetRoundState(Game* g, int spawnIndex);

static void Game_PlaceLocalPlayer(Game* g, int spawnIndex) {
    int n = WORLD_MAX_PLAYER_SPAWNS;
    if (spawnIndex < 0 || spawnIndex >= n) spawnIndex = 0;
    Vector3 sp = Net_SpawnPos(spawnIndex);
    if (!isfinite(sp.x) || !isfinite(sp.z) ||
        fabsf(sp.x) > g->world.limit + 2.0f || fabsf(sp.z) > g->world.limit + 2.0f) {
        sp = g->world.playerSpawns[spawnIndex];
    }
    sp.y = 0.0f;
    g->player.position = sp;
    g->player.velocity = (Vector3){ 0, 0, 0 };
    g->player.health = PLAYER_MAX_HEALTH;
    g->player.grounded = true;
    g->player.spawnProtect = 2.0f;
    g->yaw = Net_SpawnYaw(spawnIndex);
    g->pitch = 0;
    g->bob = (Vector2){ 0, 0 };
    g->bobTime = 0;
    g->adsBlend = 0;
    g->sprintBlend = 0;
    g->reloading = false;
    g->reloadTimer = 0;
    g->reloadTotal = 0;
    g->reloadPrevT = 0;
    g->reloadPlayedInsert = false;
    g->reloadPlayedCharge = false;
    g->reloadEmpty = false;
    g->fireCd = 0;
    g->shotTimer = 999.0f;
    g->switchTimer = 0;
    g->muzzleTimer = 0;
    g->recoilBack = 0;
    g->landDip = 0;
    g->trauma = 0;
    g->adsToggleOn = false;
    g->sprintToggleOn = false;
}

static void Game_LoadWorldEntities(Game* g) {
    Enemy_InitAll(g->enemies, MAX_ENEMIES, g->world.enemySpawns, g->world.enemySpawnCount);
    // The initial wave keeps the first N bots alive instead of staggering
    // them; only the extra slots above the chosen bot cap are parked.
    for (int i = g->set.botCount; i < MAX_ENEMIES; i++) {
        g->enemies[i].alive = false;
        g->enemies[i].health = 0;
        g->enemies[i].respawnTimer = 1e9f;
    }
    Barrels_Init(g->barrels, g->world.barrelSpots, g->world.barrelCount);
    Props_Init(g);
    Pickup_Init(g->pickups, g->world.pickupCount, g->world.pickupSpots, g->world.pickupTypes);
    // Clients mirror the host's enemy state, so keep the locally-generated
    // proxies dormant until the next snapshot (or welcome) fills them in.
    if (!g->set.aiEnabled || g->net.mode == NET_CLIENT)
        Enemy_SetActiveAll(g->enemies, MAX_ENEMIES, false);
    Net_SetSpawnLayout(g->world.playerSpawns, WORLD_MAX_PLAYER_SPAWNS);
}

void Game_Init(Game* g, const Settings* initialSettings) {
    memset(g, 0, sizeof(*g));
    if (initialSettings) g->set = *initialSettings;
    else Settings_Load(&g->set, "nga.cfg");
    g->nextWorldMode = (WorldMode)g->set.worldMode;
    DayNight_Init(&g->dayNight, g->set.dayNight, (float)g->set.timeOfDay,
                  (float)g->set.dayLength);
    Player_Init(&g->player);
    Weapon_Init(g->weapons, WEAPON_COUNT);
    g->curWeapon = 0;
    World_Generate(&g->world, (WorldMode)g->set.worldMode, g->set.worldSeed);
    g->ragdolls = Ragdoll_Create(&g->world, RAGDOLL_MAX_SLOTS);
    g->phys = Phys_Create(&g->world, 1, 0);
    g->worldEpoch = 1;
    DamageFX_Init(g->dmgInds, MAX_DAMAGE_INDICATORS, g->dmgNums, MAX_DAMAGE_NUMBERS);
    FX_LoadAssets();
    FX_Init(g->particles, MAX_PARTICLES, g->tracers, MAX_TRACERS, g->decals, MAX_DECALS);
    Audio_Init(&g->audio);
    Shadow_Init(&g->shadow);
    GodRays_Init(&g->godRays);
    g->sens = g->set.sens;
    g->masterVol = g->set.volume;
    Game_ApplyAudioSettings(g);
    Game_ApplyRenderSettings(g);
    SetMasterVolume(g->masterVol);

    g->camera.position = (Vector3){ 0, PLAYER_EYE_HEIGHT, 0 };
    g->camera.up = (Vector3){ 0, 1, 0 };
    g->camera.fovy = 70;
    g->camera.projection = CAMERA_PERSPECTIVE;

    g->viewCam.position = (Vector3){ 0, 0, 0 };
    g->viewCam.target = (Vector3){ 0, 0, -1 };
    g->viewCam.up = (Vector3){ 0, 1, 0 };
    g->viewCam.fovy = 70;
    g->viewCam.projection = CAMERA_PERSPECTIVE;

    g->viewRT = LoadRenderTexture(GetScreenWidth(), GetScreenHeight());
    g->viewRTok = (g->viewRT.id > 0);
    if (g->viewRTok) SetTextureFilter(g->viewRT.texture, TEXTURE_FILTER_BILINEAR);

    // Depth precision: default near=0.01/far=1000 makes layered ground
    // (0.02-0.06 apart) z-fight and pop at 30-50m. 0.08/400 is stable.
    rlSetClipPlanes(0.08, 400.0);

    g->sens = MOUSE_SENS;
    g->masterVol = 1.0f;
    g->footTimer = 0.35f;

    // LAN multiplayer bring-up (no-op when launched without --host/--join)
    Net_Init(&g->net);
    Net_SetWorld(&g->net, (uint8_t)g->world.mode, g->world.seed, g->worldEpoch,
                 World_LayoutHash(&g->world));
    Game_LoadWorldEntities(g);
    Game_PrepareLighting(g);

    if (g->net.mode == NET_CLIENT) {
        // world state (enemies/barrels/pickups) comes from the host snapshots
        for (int i = 0; i < MAX_ENEMIES; i++) g->enemies[i].alive = false;
    }
    Game_ResetRoundState(g, 0);
}

void Game_SetAIActive(Game* g, bool active) {
    g->set.aiEnabled = active;
    Enemy_SetActiveCount(g->enemies, MAX_ENEMIES, g->set.botCount, active);
    TraceLog(LOG_INFO, "AI enemies: %s (%d bots)", active ? "on" : "off",
             g->set.botCount);
}

void Game_SetBotCount(Game* g, int count) {
    if (g->net.mode == NET_CLIENT) return; // host authority
    if (count < 2) count = 2;
    if (count > MAX_ENEMIES) count = MAX_ENEMIES;
    if (count == g->set.botCount) return;
    g->set.botCount = count;
    Enemy_SetActiveCount(g->enemies, MAX_ENEMIES, count, g->set.aiEnabled);
    TraceLog(LOG_INFO, "AI bot count: %d%s", count,
             g->set.aiEnabled ? "" : " (AI is off)");
}

static int Game_LocalSpawnIndex(const Game* g) {
    if (g->net.mode == NET_CLIENT && g->net.myId > 0 && g->net.myId <= WORLD_MAX_PLAYER_SPAWNS)
        return g->net.myId - 1;
    return 0;
}

static void Game_ResetRoundState(Game* g, int spawnIndex) {
    Weapon_Init(g->weapons, WEAPON_COUNT);
    g->curWeapon = 0;
    Player_Init(&g->player);
    Game_PlaceLocalPlayer(g, spawnIndex);

    g->fireCd = 0;
    g->shotTimer = 999.0f;
    g->muzzleTimer = 0;
    g->reloading = false;
    g->reloadTimer = 0;
    g->reloadTotal = 0;
    g->reloadPrevT = 0;
    g->reloadPlayedInsert = false;
    g->reloadPlayedCharge = false;
    g->reloadEmpty = false;
    g->switchTimer = 0;
    g->adsActive = false;
    g->adsBlend = 0;
    g->sprintBlend = 0;
    g->recoilBack = 0;
    g->lastHitTimer = 0;
    g->damageFlash = 0;
    g->hitMarkerTimer = 0;
    g->hitMarkerType = 0;
    g->headshotBanner = 0;
    g->headshotStreak = 0;
    g->headshotStreakTimer = 0;
    g->trauma = 0;
    g->boomTimer = 0;
    g->landDip = 0;
    g->moving = false;
    g->moveSpeed = 0;
    g->footTimer = 0.35f;
    g->kills = 0;
    g->score = 0;
    g->shots = 0;
    g->hits = 0;
    g->headshots = 0;
    g->helmetPops = 0;
    g->gameTime = 0;
    g->decalCursor = 0;
    g->dustTimer = 0.12f;

    DamageFX_Init(g->dmgInds, MAX_DAMAGE_INDICATORS, g->dmgNums, MAX_DAMAGE_NUMBERS);
    FX_Init(g->particles, MAX_PARTICLES, g->tracers, MAX_TRACERS, g->decals, MAX_DECALS);
    FX_InitExplosions(g->explosions, MAX_EXPLOSIONS);
    Net_ResetRound(&g->net);
}

void Game_NewMap(Game* g, WorldMode mode, uint32_t seed) {
    if (g->net.mode == NET_CLIENT) return; // host authority
    if (mode != WORLD_CLASSIC && mode != WORLD_RANDOM && mode != WORLD_RANDOM_256)
        mode = WORLD_CLASSIC;
    World_Generate(&g->world, mode, seed);
    g->ragdolls = Ragdoll_Rebuild(g->ragdolls, &g->world);
    g->phys = Phys_Rebuild(g->phys, &g->world);
    g->worldEpoch++;
    g->nextWorldMode = mode;
    g->set.worldMode = (int)mode;
    g->set.worldSeed = g->world.seed ? g->world.seed : 1u;
    Settings_Save(&g->set, "nga.cfg");
    uint64_t hash = World_LayoutHash(&g->world);
    Net_SetWorld(&g->net, (uint8_t)mode, g->world.seed, g->worldEpoch, hash);
    Game_LoadWorldEntities(g);
    Game_PrepareLighting(g);
    Game_ResetRoundState(g, 0);
    TraceLog(LOG_INFO, "NEW MAP: mode=%d seed=%u epoch=%u (%d boxes, %d loot) hash=%016llx",
             (int)mode, g->world.seed, g->worldEpoch, g->world.boxCount,
             g->world.pickupCount, (unsigned long long)hash);
}

void Game_ApplyRemoteWorld(Game* g, int mode, uint32_t seed, uint32_t epoch,
                           uint64_t expectedHash) {
    if (g->net.mode != NET_CLIENT) return;
    if (mode < 0 || mode >= WORLD_MODE_COUNT) mode = 0;
    if (g->world.mode == (WorldMode)mode && g->world.seed == seed &&
        g->worldEpoch == epoch &&
        (expectedHash == 0 || World_LayoutHash(&g->world) == expectedHash))
        return;
    World_Generate(&g->world, (WorldMode)mode, seed);
    g->ragdolls = Ragdoll_Rebuild(g->ragdolls, &g->world);
    g->phys = Phys_Rebuild(g->phys, &g->world);
    g->worldEpoch = epoch;
    g->nextWorldMode = (WorldMode)mode;
    g->net.worldMode = (uint8_t)mode;
    g->net.worldSeed = seed;
    g->net.worldEpoch = epoch;
    uint64_t hash = World_LayoutHash(&g->world);
    if (expectedHash != 0 && hash != expectedHash) {
        TraceLog(LOG_WARNING,
                 "REMOTE MAP HASH MISMATCH: mode=%d seed=%u epoch=%u host=%016llx local=%016llx",
                 mode, seed, epoch, (unsigned long long)expectedHash,
                 (unsigned long long)hash);
        Net_Feed(&g->net, "MAP HASH MISMATCH");
    }
    Game_LoadWorldEntities(g);
    Game_PrepareLighting(g);
    Game_ResetRoundState(g, Game_LocalSpawnIndex(g));
    TraceLog(LOG_INFO, "REMOTE MAP: mode=%d seed=%u epoch=%u (%d boxes, %d loot) hash=%016llx",
             mode, seed, epoch, g->world.boxCount, g->world.pickupCount,
             (unsigned long long)hash);
}

// ---- Cosmetic death ragdolls (optional MuJoCo build) ----------------------
// Deaths spawn a locally simulated body. The simulation is eye candy only:
// it never feeds back into health, hitboxes, AI, scoring or networking.

static RagdollStyle EnemyRagdollStyle(const Enemy* e, int index) {
    RagdollStyle s;
    // Same palette as Enemy_DrawAll so the animated model and the ragdoll read
    // as the same soldier.
    s.body = e->elite ? (Color){ 90, 30, 32, 255 }
           : e->role == ROLE_RUSHER ? (Color){ 130, 75, 40, 255 }
           : e->role == ROLE_MARKSMAN ? (Color){ 45, 70, 60, 255 }
           : (index & 1) ? (Color){ 120, 60, 55, 255 }
                         : (Color){ 52, 82, 138, 255 };
    s.pants = (Color){ 38, 42, 52, 255 };
    s.skin = (Color){ 214, 168, 128, 255 };
    s.dark = (Color){ 18, 20, 26, 255 };
    s.helmet = e->elite ? (Color){ 90, 20, 20, 255 } : (Color){ 58, 60, 58, 255 };
    s.hasHelmet = e->hasHelmet;
    return s;
}

static RagdollStyle PlayerRagdollStyle(const Game* g) {
    RagdollStyle s;
    s.body = (g->net.active && g->net.myId > 0)
           ? Net_PlayerColor(g->net.myId) : (Color){ 52, 82, 138, 255 };
    s.pants = (Color){ 38, 42, 52, 255 };
    s.skin = (Color){ 214, 168, 128, 255 };
    s.dark = (Color){ 18, 20, 26, 255 };
    s.helmet = (Color){ 58, 60, 58, 255 };
    s.hasHelmet = false;
    return s;
}

// feet/yaw describe the pose the animated body had at the moment of death.
// impulseDir is in game space and points away from the shooter (or blast).
static void SpawnEnemyRagdoll(Game* g, int index, Vector3 hitPos,
                              Vector3 impulseDir, float strength) {
    if (!g->ragdolls || index < 0 || index >= MAX_ENEMIES) return;
    const Enemy* e = &g->enemies[index];
    RagdollStyle style = EnemyRagdollStyle(e, index);
    Vector3 feet = { e->position.x, e->position.y - 0.9f, e->position.z };
    uint32_t seed = (uint32_t)(index * 2654435761u)
                  ^ (uint32_t)(g->gameTime * 1000.0f)
                  ^ (uint32_t)(uintptr_t)e;
    Ragdoll_Spawn(g->ragdolls, feet, e->facing, hitPos, impulseDir, strength,
                  &style, seed);
}

static void SpawnPlayerRagdoll(Game* g) {
    if (!g->ragdolls) return;
    RagdollStyle style = PlayerRagdollStyle(g);
    Vector3 dir = { g->player.velocity.x, 0.25f, g->player.velocity.z };
    if (Vector3LengthSqr(dir) < 0.25f) {
        dir = (Vector3){ sinf(g->yaw), 0.25f, cosf(g->yaw) };
    }
    Vector3 hit = { g->player.position.x, g->player.position.y + 1.2f,
                    g->player.position.z };
    uint32_t seed = (uint32_t)(g->gameTime * 1000.0f)
                  ^ (uint32_t)(uintptr_t)g;
    Ragdoll_Spawn(g->ragdolls, g->player.position, g->yaw, hit, dir, 22.0f,
                  &style, seed);
}

// ---- Cheat helpers -------------------------------------------------------
// Toggling fly must hand the character back to the collision/physics layer at
// the current position; otherwise MuJoCo keeps simulating the old body and the
// next Player_Update snaps the camera back to it.
void Game_SetCheatFly(Game* g, bool on) {
    if (!g || g->net.active) on = false;
    if (g->cheatFly == on) return;
    g->cheatFly = on;
    g->player.velocity = (Vector3){ 0, 0, 0 };
    g->player.grounded = false;
    if (!on && g->phys)
        Phys_TeleportPlayer(g->phys, 0, g->player.position, g->yaw);
}

void Game_CheatReset(Game* g) {
    if (!g) return;
    Game_SetCheatFly(g, false);
    g->cheatOneHit = false;
    g->cheatGod = false;
    g->cheatInfAmmo = false;
    g->cheatSuperSpeed = false;
    g->cheatNoRecoil = false;
    g->player.speedMul = 1.0f;
}

void Game_CheatHeal(Game* g) {
    if (!g) return;
    g->player.health = PLAYER_MAX_HEALTH;
    for (int i = 0; i < WEAPON_COUNT; i++) {
        g->weapons[i].ammoInMag = g->weapons[i].magSize;
        g->weapons[i].ammoReserve = g->weapons[i].reserveMax;
    }
}

void Game_CheatKillAll(Game* g) {
    if (!g) return;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy* e = &g->enemies[i];
        if (!e->alive) continue;
        HitResult r = Enemy_ApplyDamage(e, 1000000.0f, HIT_TORSO);
        if (!r.killed) continue;
        Audio_PlayEnemyDie(&g->audio, 0.9f + RandomFloat() * 0.2f);
        FX_SpawnBlood(g->particles, MAX_PARTICLES, e->position, 10);
        FX_AddDecal(g->decals, MAX_DECALS,
                    (Vector3){ e->position.x, 0.10f, e->position.z },
                    0.5f, (Color){ 140, 10, 10, 180 }, &g->decalCursor);
        Vector3 ragDir = { sinf((float)i * 1.7f), 0.25f, cosf((float)i * 1.7f) };
        SpawnEnemyRagdoll(g, i, e->position, ragDir, 24.0f);
    }
}

static BoundingBox BarrelBox(const Barrel* b) {
    Vector3 h = { b->radius, 0.65f, b->radius };
    Vector3 c = { b->position.x, 0.65f, b->position.z };
    return (BoundingBox){ Vector3Subtract(c, h), Vector3Add(c, h) };
}

static void ExplodeBarrel(Game* g, int idx, Vector3 hitPos, int credit, bool fromNet) {
    (void)fromNet;
    Barrel* b = &g->barrels[idx];
    if (!b->alive) return;
    b->alive = false;
    b->respawnTimer = BARREL_RESPAWN_TIME;
    Vector3 c = { b->position.x, 0.9f, b->position.z };
    FX_SpawnExplosion(g->explosions, MAX_EXPLOSIONS, g->particles, MAX_PARTICLES, c, 5);
    FX_AddDecal(g->decals, MAX_DECALS, (Vector3){ c.x, 0.10f, c.z }, 2.1f, (Color){ 14, 11, 9, 235 }, &g->decalCursor);
    Audio_PlayExplosion(&g->audio);
    g->trauma = fminf(1.0f, g->trauma + 1.0f);
    // bright blast light for a few frames: lights walls/enemies and is fed
    // into the lit shader as a forced point light (respects lamp shadows)
    g->boomTimer = BOOM_LIGHT_TIME;
    g->boomPos = c;
    (void)hitPos;
    // host (or single-player): enemies live here, damage them and tell clients
    bool clientSide = g->net.active && g->net.mode == NET_CLIENT;
    if (!clientSide) {
        Enemy_AlertAll(g->enemies, MAX_ENEMIES, c, 42.0f); // blast draws attention
        for (int i = 0; i < MAX_ENEMIES; i++) {
            Enemy* e = &g->enemies[i];
            if (!e->alive) continue;
            float d = Vector3Distance(e->position, c);
            if (d < BARREL_BLAST) {
                float dmg = BARREL_DAMAGE * (1.0f - d / BARREL_BLAST * 0.55f);
                HitResult r = Enemy_ApplyDamage(e, dmg, HIT_TORSO);
                FX_SpawnBlood(g->particles, MAX_PARTICLES, e->position, 8);
                DamageFX_SpawnNumber(g->dmgNums, MAX_DAMAGE_NUMBERS, e->position, dmg, r.killed ? 2 : 0);
                if (r.killed) {
                    Audio_PlayEnemyDie(&g->audio, 0.9f + RandomFloat() * 0.2f);
                    Vector3 ragDir = d > 0.01f
                        ? (Vector3){ (e->position.x - c.x) / d, 0.45f,
                                     (e->position.z - c.z) / d }
                        : (Vector3){ 0.0f, 1.0f, 0.0f };
                    SpawnEnemyRagdoll(g, i, e->position, ragDir,
                                      30.0f + 30.0f * (1.0f - d / BARREL_BLAST));
                    if (!g->net.active || credit == g->net.myId) {
                        g->kills++; g->score += e->elite ? 200 : 100;
                        g->hitMarkerType = 3; g->hitMarkerTimer = HITMARKER_TIME;
                    } else if (g->net.mode == NET_HOST) {
                        // a client shot this barrel: credit their scoreboard
                        Net_NotifyEnemyKilled(&g->net, credit, false, e->elite);
                    }
                }
            }
        }
    }
    // damage player
    float pd = Vector3Distance(g->player.position, c);
    if (pd < BARREL_BLAST) {
        float dmg = BARREL_DAMAGE * 0.60f * (1.0f - pd / BARREL_BLAST * 0.5f);
        if (Player_TakeDamage(&g->player, dmg)) {
            g->damageFlash = 0.6f;
            DamageFX_SpawnIndicator(g->dmgInds, MAX_DAMAGE_INDICATORS, c);
            PlaySoundPitched(g->audio.playerHurt, 0.8f);
        }
    }
    // chain other barrels
    for (int i = 0; i < MAX_BARRELS; i++) {
        if (i == idx || !g->barrels[i].alive) continue;
        Vector3 oc = { g->barrels[i].position.x, 0.9f, g->barrels[i].position.z };
        if (Vector3Distance(oc, c) < BARREL_BLAST * 0.9f) {
            g->barrels[i].health -= BARREL_DAMAGE;
            if (g->barrels[i].health <= 0) ExplodeBarrel(g, i, oc, credit, fromNet);
            else g->barrels[i].flash = 0.2f;
        }
    }
    // crates caught in the blast get shoved and splintered (host/solo)
    Props_Blast(g, c, BARREL_BLAST, 85.0f, credit);
    // host announces the blast so every peer replays it on their own world
    if (!fromNet && g->net.active && g->net.mode == NET_HOST)
        Net_NotifyBarrel(&g->net, idx, c);
}

// A hazard crate detonates when its health runs out: smaller than a barrel
// blast, but it chains barrels and other hazard crates. Host/solo runs the
// authoritative damage and broadcasts P_PROP_BLAST; a client replay uses
// fromNet=true and only plays FX + its own player splash (enemy, barrel and
// crate health all stay host-authoritative via events/snapshot).
static void Game_PropBlast(Game* g, int idx, Vector3 c, Vector3 hitPos,
                           bool fromNet, int credit) {
    const float R = PROP_BLAST_RADIUS;
    (void)hitPos;
    FX_SpawnExplosion(g->explosions, MAX_EXPLOSIONS, g->particles, MAX_PARTICLES, c, 4);
    FX_AddDecal(g->decals, MAX_DECALS, (Vector3){ c.x, 0.10f, c.z }, 1.6f,
                (Color){ 18, 13, 9, 225 }, &g->decalCursor);
    Audio_PlayExplosion(&g->audio);
    g->trauma = fminf(1.0f, g->trauma + 0.9f);
    g->boomTimer = BOOM_LIGHT_TIME * 0.8f;
    g->boomPos = c;

    bool clientSide = g->net.active && g->net.mode == NET_CLIENT;
    if (!clientSide) {
        Enemy_AlertAll(g->enemies, MAX_ENEMIES, c, 36.0f);
        for (int i = 0; i < MAX_ENEMIES; i++) {
            Enemy* e = &g->enemies[i];
            if (!e->alive) continue;
            float d = Vector3Distance(e->position, c);
            if (d >= R) continue;
            float dmg = 130.0f * (1.0f - d / R * 0.55f);
            HitResult r = Enemy_ApplyDamage(e, dmg, HIT_TORSO);
            FX_SpawnBlood(g->particles, MAX_PARTICLES, e->position, 8);
            DamageFX_SpawnNumber(g->dmgNums, MAX_DAMAGE_NUMBERS, e->position,
                                 dmg, r.killed ? 2 : 0);
            if (r.killed) {
                Audio_PlayEnemyDie(&g->audio, 0.9f + RandomFloat() * 0.2f);
                Vector3 ragDir = d > 0.01f
                    ? (Vector3){ (e->position.x - c.x) / d, 0.45f,
                                 (e->position.z - c.z) / d }
                    : (Vector3){ 0.0f, 1.0f, 0.0f };
                SpawnEnemyRagdoll(g, i, e->position, ragDir,
                                  30.0f + 28.0f * (1.0f - d / R));
                if (!g->net.active || credit == g->net.myId) {
                    g->kills++;
                    g->score += e->elite ? 200 : 100;
                    g->hitMarkerType = 3;
                    g->hitMarkerTimer = HITMARKER_TIME;
                } else if (g->net.mode == NET_HOST) {
                    Net_NotifyEnemyKilled(&g->net, credit, false, e->elite);
                }
            }
        }
    }
    if (!clientSide || fromNet) {
        float pd = Vector3Distance(g->player.position, c);
        if (pd < R) {
            float dmg = 110.0f * 0.60f * (1.0f - pd / R * 0.5f);
            if (Player_TakeDamage(&g->player, dmg)) {
                g->damageFlash = 0.6f;
                DamageFX_SpawnIndicator(g->dmgInds, MAX_DAMAGE_INDICATORS, c);
                PlaySoundPitched(g->audio.playerHurt, 0.8f);
            }
        }
    }
    if (!clientSide) {
        for (int i = 0; i < MAX_BARRELS; i++) {
            Barrel* b = &g->barrels[i];
            if (!b->alive) continue;
            Vector3 bc = { b->position.x, 0.9f, b->position.z };
            if (Vector3Distance(bc, c) >= R) continue;
            b->health -= 150.0f;
            if (b->health <= 0) ExplodeBarrel(g, i, bc, credit, false);
            else b->flash = 0.2f;
        }
        // other crates in range: shove and splinter (explosive ones may chain;
        // each crate is marked dead before its own recursion so depth <= 8)
        Props_Blast(g, c, R, 60.0f, credit);
        // host announces the blast so clients replay the FX and local splash
        if (!fromNet && g->net.active && g->net.mode == NET_HOST)
            Net_NotifyPropBlast(&g->net, idx, c);
    }
}

static float WeaponBulletSpeed(int weapon) {
    if (weapon == 0) return 320.0f;   // pistol
    if (weapon == 2) return 900.0f;   // sniper
    if (weapon == 3) return 380.0f;   // shotgun pellets
    return 560.0f;                    // AKR
}

static void Game_SpawnProjectile(Game* g, Vector3 start, Vector3 tracerFrom,
                                 Vector3 dir, int weaponIdx) {
    Weapon* w = &g->weapons[weaponIdx];
    float speed = WeaponBulletSpeed(weaponIdx);
    int slot = -1;
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        if (!g->projectiles[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        float oldest = 1e9f;
        for (int i = 0; i < MAX_PROJECTILES; i++) {
            if (g->projectiles[i].life < oldest) {
                oldest = g->projectiles[i].life;
                slot = i;
            }
        }
    }
    if (slot < 0) return;

    Projectile* p = &g->projectiles[slot];
    memset(p, 0, sizeof(*p));
    p->active = true;
    p->origin = tracerFrom;
    p->position = Vector3Add(start, Vector3Scale(dir, 0.02f));
    p->prevPosition = p->position;
    p->velocity = Vector3Scale(dir, speed);
    p->damage = w->bodyDamage;
    p->headDamage = w->headDamage;
    p->life = w->range / speed + 0.25f;
    p->weapon = weaponIdx;
}

// Apply a projectile impact. This is the old hitscan resolution, moved to the
// moment the simulated bullet actually arrives. Net ownership is unchanged:
// clients still report hits to the host through the same events.
static void Game_ApplyBulletHit(Game* g, Projectile* p, int hitType,
                                int hitIndex, bool headHit, Vector3 hitPos,
                                Vector3 hitNormal, float distance, Ray ray) {
    (void)hitNormal;
    if (hitType == BULLET_HIT_NONE) {
        FX_SpawnSmoke(g->particles, MAX_PARTICLES, p->origin, 1);
        return;
    }

    g->lastHitPos = hitPos;
    g->lastHitTimer = 0.35f;

    Color tc = p->weapon == 2 ? (Color){ 140, 200, 255, 255 }
             : p->weapon == 0 ? (Color){ 255, 225, 140, 255 }
                              : (Color){ 255, 185, 90, 255 };
    FX_AddTracer(g->tracers, MAX_TRACERS, p->origin, hitPos, tc);

    if (hitType == BULLET_HIT_PEER) {
        float dmg = headHit ? p->headDamage : p->damage;
        if (p->weapon != 2 && distance > 25.0f)
            dmg *= ClampF(1.0f - (distance - 25.0f) * 0.01f, 0.6f, 1.0f);
        g->hits++;
        FX_SpawnBlood(g->particles, MAX_PARTICLES, hitPos, headHit ? 12 : 6);
        DamageFX_SpawnNumber(g->dmgNums, MAX_DAMAGE_NUMBERS, hitPos, dmg,
                             headHit ? 1 : 0);
        g->hitMarkerType = headHit ? 2 : 1;
        g->hitMarkerTimer = HITMARKER_TIME;
        Net_SendDamageTo(&g->net, hitIndex, dmg, headHit, g->player.position,
                         g->net.myId);
        return;
    }

    if (hitType == BULLET_HIT_BARREL) {
        Barrel* b = &g->barrels[hitIndex];
        if (!b->alive) return;
        float bdmg = (p->weapon == 2) ? p->damage : p->damage * 0.9f;
        if (g->net.active && g->net.mode == NET_CLIENT) {
            b->flash = 0.15f;
            FX_SpawnSpark(g->particles, MAX_PARTICLES, hitPos, 5);
            Audio_PlayHit(&g->audio, 1.1f);
            Net_SendBarrelHit(&g->net, hitIndex, bdmg);
            g->hitMarkerType = 1;
            g->hitMarkerTimer = HITMARKER_TIME;
        } else {
            b->health -= bdmg;
            b->flash = 0.15f;
            FX_SpawnSpark(g->particles, MAX_PARTICLES, hitPos, 5);
            Audio_PlayHit(&g->audio, 1.1f);
            if (b->health <= 0)
                ExplodeBarrel(g, hitIndex, hitPos, g->net.myId, false);
            else {
                g->hitMarkerType = 1;
                g->hitMarkerTimer = HITMARKER_TIME;
            }
        }
        return;
    }

    if (hitType == BULLET_HIT_PROP) {
        if (hitIndex < 0 || hitIndex >= MAX_PROPS) return;
        Prop* pr = &g->props[hitIndex];
        if (!pr->alive) return;
        // Crates are cosmetic scoring targets, so a client keeps its own copy
        // (no authority conflict with the host's enemy/barrel state).
        float dmg = p->weapon == 2 ? p->damage * 1.6f : p->damage;
        Game_DamageProp(g, hitIndex, dmg, hitPos, ray.direction, g->net.myId);
        return;
    }

    if (hitType == BULLET_HIT_RAGDOLL) {
        Vector3 push = Vector3Add(Vector3Normalize(ray.direction),
                                  (Vector3){ 0.0f, 0.22f, 0.0f });
        float strength = p->weapon == 2 ? 55.0f
                       : (p->weapon == 0 ? 18.0f : 28.0f);
        Ragdoll_ApplyImpulse(g->ragdolls, hitIndex, hitPos, push, strength);
        FX_SpawnBlood(g->particles, MAX_PARTICLES, hitPos, 6);
        FX_AddDecal(g->decals, MAX_DECALS, hitPos, 0.06f,
                    (Color){ 110, 12, 12, 190 }, &g->decalCursor);
        Audio_PlayHit(&g->audio, 1.0f);
        g->hitMarkerType = 1;
        g->hitMarkerTimer = HITMARKER_TIME;
        return;
    }

    if (hitType == BULLET_HIT_WORLD) {
        Audio_PlayHit(&g->audio, 0.9f + RandomFloat() * 0.2f);
        FX_SpawnSpark(g->particles, MAX_PARTICLES, hitPos, 7);
        FX_SpawnSmoke(g->particles, MAX_PARTICLES, hitPos, 1);
        FX_AddDecal(g->decals, MAX_DECALS, hitPos, 0.05f,
                    (Color){ 20, 15, 10, 200 }, &g->decalCursor);
        return;
    }

    if (hitType != BULLET_HIT_ENEMY) return;
    if (hitIndex < 0 || hitIndex >= MAX_ENEMIES) return;
    Enemy* e = &g->enemies[hitIndex];
    if (!e->alive) return;

    BoundingBox hb = Enemy_HeadBox(e);
    RayCollision hh = GetRayCollisionBox(ray, hb);
    float segDist = Vector3Distance(ray.position, hitPos);
    HitZone zone = Enemy_ClassifyHit(e, hitPos, hh.hit,
                                     hh.hit ? hh.distance : 1e9f, segDist);
    float dmg = p->damage;
    if (zone == HIT_HEAD) dmg = p->headDamage;
    else if (zone == HIT_LEG) dmg = p->damage * 0.72f;
    else if (zone == HIT_HELMET) dmg = 12.0f;
    if (p->weapon != 2 && distance > 25.0f)
        dmg *= ClampF(1.0f - (distance - 25.0f) * 0.01f, 0.6f, 1.0f);

    // Solo one-hit-kill cheat: a helmet still pops, but the round carries
    // through and the hit resolves as a lethal headshot. Forcing the zone
    // away from HIT_HELMET is what stops Enemy_ApplyDamage from absorbing it.
    if (g->cheatOneHit && !g->net.active) {
        if (zone == HIT_HELMET && e->hasHelmet) {
            e->hasHelmet = false;
            g->helmetPops++;
            Vector3 hp = { e->position.x, e->position.y + 0.9f, e->position.z };
            FX_SpawnHelmetPop(g->particles, MAX_PARTICLES, hp);
            Audio_PlayHelmetPing(&g->audio);
        }
        zone = HIT_HEAD;
        dmg = fmaxf(e->health, 1.0f) + 1.0f;
    }

    if (g->net.active && g->net.mode == NET_CLIENT) {
        g->hits++;
        if (zone == HIT_HELMET) {
            FX_SpawnHelmetPop(g->particles, MAX_PARTICLES, hitPos);
            Audio_PlayHelmetPing(&g->audio);
            DamageFX_SpawnNumber(g->dmgNums, MAX_DAMAGE_NUMBERS, hitPos, 0, 0);
        } else if (zone == HIT_HEAD) {
            FX_SpawnHeadBlood(g->particles, MAX_PARTICLES, hitPos, 12);
            Audio_PlayHeadshot(&g->audio);
            DamageFX_SpawnNumber(g->dmgNums, MAX_DAMAGE_NUMBERS, hitPos, dmg, 1);
        } else {
            FX_SpawnBlood(g->particles, MAX_PARTICLES, hitPos,
                          zone == HIT_LEG ? 4 : 6);
            Audio_PlayEnemyHurt(&g->audio, 0.9f + RandomFloat() * 0.2f);
            DamageFX_SpawnNumber(g->dmgNums, MAX_DAMAGE_NUMBERS, hitPos, dmg, 0);
        }
        g->hitMarkerType = zone == HIT_HEAD ? 2 : 1;
        g->hitMarkerTimer = HITMARKER_TIME;
        Net_SendEnemyHit(&g->net, hitIndex, (int)zone, dmg, hitPos);
        return;
    }

    HitResult r = Enemy_ApplyDamage(e, dmg, zone);
    e->alertTimer = 3.5f;
    e->lastSeenPos = g->player.position;
    g->hits++;

    if (zone == HIT_HELMET && r.helmetPopped) {
        g->helmetPops++;
        Vector3 hp = { e->position.x, e->position.y + 0.9f, e->position.z };
        FX_SpawnHelmetPop(g->particles, MAX_PARTICLES, hp);
        FX_AddDecal(g->decals, MAX_DECALS, hitPos, 0.04f,
                    (Color){ 60, 60, 62, 220 }, &g->decalCursor);
        Audio_PlayHelmetPing(&g->audio);
        DamageFX_SpawnNumber(g->dmgNums, MAX_DAMAGE_NUMBERS, hitPos, 0, 0);
        g->hitMarkerType = 1;
        g->hitMarkerTimer = HITMARKER_TIME;
    } else {
        bool isHead = (zone == HIT_HEAD);
        if (isHead) {
            g->headshots++;
            g->headshotStreak++;
            g->headshotStreakTimer = 4.0f;
            g->headshotBanner = 1.4f;
            FX_SpawnHeadBlood(g->particles, MAX_PARTICLES, hitPos, 12);
            FX_AddDecal(g->decals, MAX_DECALS, hitPos, 0.09f,
                        (Color){ 150, 15, 15, 220 }, &g->decalCursor);
            Audio_PlayHeadshot(&g->audio);
        } else {
            FX_SpawnBlood(g->particles, MAX_PARTICLES, hitPos,
                          zone == HIT_LEG ? 4 : 6);
            if (!r.killed)
                Audio_PlayEnemyHurt(&g->audio, 0.9f + RandomFloat() * 0.2f);
        }
        bool killed = r.killed;
        int dtype = 0;
        if (killed && isHead) dtype = 2;
        else if (killed) dtype = 2;
        else if (isHead) dtype = 1;
        DamageFX_SpawnNumber(g->dmgNums, MAX_DAMAGE_NUMBERS, hitPos, dmg, dtype);
        if (killed) {
            Audio_PlayEnemyDie(&g->audio, 0.9f + RandomFloat() * 0.2f);
            Vector3 ragDir = Vector3Subtract(hitPos, p->origin);
            SpawnEnemyRagdoll(g, hitIndex, hitPos, ragDir,
                              p->weapon == 2 ? 55.0f : (isHead ? 34.0f : 24.0f));
            FX_SpawnBlood(g->particles, MAX_PARTICLES, e->position, 10);
            FX_AddDecal(g->decals, MAX_DECALS,
                        (Vector3){ e->position.x, 0.10f, e->position.z },
                        0.5f, (Color){ 140, 10, 10, 180 }, &g->decalCursor);
            g->kills++;
            int bonus = isHead ? 150 + g->headshotStreak * 25 : 100;
            if (e->elite) bonus += 100;
            g->score += bonus;
            g->hitMarkerType = isHead ? 4 : 3;
            g->trauma = fminf(1.0f, g->trauma + (isHead ? 0.18f : 0.1f));
            if (g->net.active && g->net.mode == NET_HOST)
                Net_NotifyEnemyKilled(&g->net, g->net.myId, isHead, e->elite);
        } else {
            g->hitMarkerType = isHead ? 2 : (zone == HIT_LEG ? 1 : 1);
        }
        g->hitMarkerTimer = HITMARKER_TIME;
    }
}

static void Game_UpdateProjectiles(Game* g, float dt) {
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        Projectile* p = &g->projectiles[i];
        if (!p->active) continue;

        p->prevPosition = p->position;
        p->velocity.y += BULLET_GRAVITY * dt;
        Vector3 next = Vector3Add(p->position,
                                  Vector3Scale(p->velocity, dt));
        Vector3 seg = Vector3Subtract(next, p->position);
        float segLen = Vector3Length(seg);
        if (segLen < 1e-5f) {
            p->life -= dt;
            if (p->life <= 0.0f) p->active = false;
            continue;
        }
        Vector3 dir = Vector3Scale(seg, 1.0f / segLen);
        Ray ray = { p->position, dir };

        float nearest = segLen;
        int hitType = BULLET_HIT_NONE;
        int hitIndex = -1;
        bool headHit = false;
        Vector3 hitPos = next;
        Vector3 hitNormal = { 0, 1, 0 };

        Vector3 wp = { 0 };
        float wd = World_RayHitBoxes(ray, g->world.boxes, g->world.boxCount, &wp);
        if (wd > 0.0f && wd < nearest) {
            nearest = wd;
            hitType = BULLET_HIT_WORLD;
            hitIndex = -1;
            headHit = false;
            hitPos = wp;
        }

        // The ground is a plane, not a collision box.
        if (next.y < 0.0f && p->position.y >= 0.0f) {
            float t = p->position.y / (p->position.y - next.y);
            float gd = segLen * t;
            if (gd < nearest) {
                nearest = gd;
                hitType = BULLET_HIT_WORLD;
                hitIndex = -1;
                headHit = false;
                hitPos = Vector3Lerp(p->position, next, t);
                hitNormal = (Vector3){ 0, 1, 0 };
            }
        }

        for (int e = 0; e < MAX_ENEMIES; e++) {
            if (!g->enemies[e].alive) continue;
            RayCollision rc = GetRayCollisionBox(ray, Enemy_BodyBox(&g->enemies[e]));
            if (rc.hit && rc.distance < nearest) {
                nearest = rc.distance;
                hitType = BULLET_HIT_ENEMY;
                hitIndex = e;
                headHit = false;
                hitPos = rc.point;
                hitNormal = rc.normal;
            }
        }

        if (g->net.active) {
            for (int n = 0; n < NET_MAX_PLAYERS; n++) {
                const NetPeer* peer = &g->net.peers[n];
                if (!peer->used || peer->id == g->net.myId ||
                    !(peer->flags & NETF_ALIVE)) continue;
                Vector3 bc = { peer->pos.x, peer->pos.y + 1.02f, peer->pos.z };
                Vector3 bh = { 0.38f, 0.95f, 0.32f };
                RayCollision rc = GetRayCollisionBox(
                    ray, (BoundingBox){ Vector3Subtract(bc, bh),
                                        Vector3Add(bc, bh) });
                if (!rc.hit || rc.distance >= nearest) continue;
                Vector3 hc = { peer->pos.x, peer->pos.y + 1.78f, peer->pos.z };
                Vector3 hh = { 0.19f, 0.19f, 0.17f };
                RayCollision rh = GetRayCollisionBox(
                    ray, (BoundingBox){ Vector3Subtract(hc, hh),
                                        Vector3Add(hc, hh) });
                bool head = rh.hit && rh.distance <= rc.distance + 0.05f;
                nearest = head ? rh.distance : rc.distance;
                hitType = BULLET_HIT_PEER;
                hitIndex = peer->id;
                headHit = head;
                hitPos = head ? rh.point : rc.point;
                hitNormal = head ? rh.normal : rc.normal;
            }
        }

        for (int b = 0; b < MAX_BARRELS; b++) {
            if (!g->barrels[b].alive) continue;
            RayCollision rc = GetRayCollisionBox(ray, BarrelBox(&g->barrels[b]));
            if (rc.hit && rc.distance < nearest) {
                nearest = rc.distance;
                hitType = BULLET_HIT_BARREL;
                hitIndex = b;
                headHit = false;
                hitPos = rc.point;
                hitNormal = rc.normal;
            }
        }

        for (int r = 0; r < MAX_PROPS; r++) {
            if (!g->props[r].alive) continue;
            RayCollision rc = GetRayCollisionBox(ray, PropBox(&g->props[r]));
            if (rc.hit && rc.distance < nearest) {
                nearest = rc.distance;
                hitType = BULLET_HIT_PROP;
                hitIndex = r;
                headHit = false;
                hitPos = rc.point;
                hitNormal = rc.normal;
            }
        }

        if (g->ragdolls) {
            int slot = -1, part = -1;
            Vector3 rp = { 0 }, rn = { 0 };
            float rd = Ragdoll_Raycast(g->ragdolls, ray, nearest, &slot, &part,
                                       &rp, &rn);
            if (rd > 0.0f && rd < nearest) {
                nearest = rd;
                hitType = BULLET_HIT_RAGDOLL;
                hitIndex = slot;
                headHit = false;
                hitPos = rp;
                hitNormal = rn;
            }
        }

        if (hitType != BULLET_HIT_NONE) {
            p->active = false;
            Game_ApplyBulletHit(g, p, hitType, hitIndex, headHit, hitPos,
                                hitNormal, p->distance + nearest, ray);
        } else {
            p->position = next;
            p->distance += segLen;
            p->life -= dt;
            if (p->life <= 0.0f) {
                Color tc = p->weapon == 2 ? (Color){ 140, 200, 255, 255 }
                         : p->weapon == 0 ? (Color){ 255, 225, 140, 255 }
                                          : (Color){ 255, 185, 90, 255 };
                FX_AddTracer(g->tracers, MAX_TRACERS, p->origin, p->position, tc);
                p->active = false;
            }
        }
    }
}

static void Game_DrawProjectiles(const Game* g) {
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        const Projectile* p = &g->projectiles[i];
        if (!p->active) continue;
        Color c = p->weapon == 2 ? (Color){ 150, 210, 255, 255 }
                : p->weapon == 0 ? (Color){ 255, 225, 140, 255 }
                : p->weapon == 3 ? (Color){ 255, 190, 110, 255 }
                                 : (Color){ 255, 185, 90, 255 };
        DrawLine3D(p->prevPosition, p->position, c);
        DrawSphereEx(p->position, 0.018f, 4, 3, c);
    }
}

static void Game_Fire(Game* g, Weapon* w, Vector3 forward) {
    g->fireCd = w->fireRate;
    g->shotTimer = 0.0f;
    g->muzzleTimer = MUZZLE_FLASH_TIME;
    if (!(g->cheatInfAmmo && !g->net.active)) w->ammoInMag--;
    g->shots++;
    g->net.pendingShot = true; // clients/host peers see a muzzle event this tick
    int pellets = (g->curWeapon == 3) ? 8 : 1;
    Audio_PlayShot(&g->audio, g->curWeapon,
                   g->curWeapon == 3 ? 0.72f + RandomFloat() * 0.05f
                                     : 0.96f + RandomFloat() * 0.08f);

    Vector3 dir = ShotDir(g, w, forward);
    Vector3 up = { 0, 1, 0 };
    Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, up));
    Vector3 muzzle = Vector3Add(g->camera.position, Vector3Scale(forward, 0.6f));
    muzzle = Vector3Add(muzzle, Vector3Scale(right, 0.12f));
    muzzle.y -= 0.08f;

    // The bullet starts at the eye so the crosshair is truthful, but its
    // tracer is drawn from the weapon muzzle.
    for (int i = 0; i < pellets; i++) {
        if (i > 0) dir = ShotDir(g, w, forward);
        Game_SpawnProjectile(g, g->camera.position, muzzle, dir, g->curWeapon);
    }

    Color tc = (g->curWeapon == 2) ? (Color){ 140, 200, 255, 255 }
             : (g->curWeapon == 3) ? (Color){ 255, 170, 90, 255 }
                                   : (Color){ 255, 220, 130, 255 };
    FX_AddTracer(g->tracers, MAX_TRACERS, muzzle,
                 Vector3Add(muzzle, Vector3Scale(dir, 0.45f)), tc);
    FX_SpawnMuzzleSmoke(g->particles, MAX_PARTICLES, muzzle, forward, 1);
    FX_SpawnCasing(g->particles, MAX_PARTICLES, muzzle, right);
    g->trauma = fminf(1.0f, g->trauma +
                      (g->curWeapon == 2 ? 0.22f
                       : g->curWeapon == 3 ? 0.20f : 0.06f));

    if (!(g->cheatNoRecoil && !g->net.active)) {
        g->pitch += w->recoilPitch * RandRange(0.9f, 1.3f);
        g->yaw += (RandomFloat() - 0.5f) * w->recoilYaw;
        g->recoilBack += w->recoilBack;
    }
    if (g->net.active && g->net.mode == NET_CLIENT) {
        // let the host's AI hear the shot (enemies are simulated there)
        Net_SendNoise(&g->net, g->player.position);
    } else {
        Enemy_AlertAll(g->enemies, MAX_ENEMIES, g->player.position, 42.0f);
    }
}

static void Game_StartReload(Game* g, Weapon* w) {
    g->reloading = true;
    g->reloadEmpty = (w->ammoInMag == 0);
    g->reloadTotal = Weapon_ReloadTime(w, g->reloadEmpty);
    g->reloadTimer = g->reloadTotal;
    g->reloadPrevT = 0;
    g->reloadPlayedInsert = false;
    g->reloadPlayedCharge = false;
    if (g->audio.weaponSounds)
        PlaySoundPitched(g->audio.reload, 0.95f + RandomFloat() * 0.1f);
}

// Snapshot-driven crate mirror for LAN clients: host pose/health/alive are
// authoritative. Entering the dead state plays the splinter/decal feedback
// (the hazard blast itself arrives as NEV_PROP_BLAST); spawning re-poses the
// local MuJoCo body at the host's transform so collisions stay in step.
static void Game_ApplyNetProps(Game* g) {
    if (!(g->net.active && g->net.mode == NET_CLIENT && g->net.psnapValid &&
          g->net.psnapDirty))
        return;
    g->net.psnapDirty = false;
    for (int i = 0; i < MAX_PROPS; i++) {
        const NetPropSnap* s = &g->net.psnap[i];
        Prop* p = &g->props[i];
        bool alive = (s->flags & NETPF_ALIVE) != 0;
        if (!alive) {
            if (p->alive) {
                p->alive = false;
                p->health = 0.0f;
                p->flash = 0.12f;
                p->respawnTimer = PROP_RESPAWN_TIME;
                FX_SpawnWoodSplinters(g->particles, MAX_PARTICLES, p->position, 24);
                FX_SpawnSmoke(g->particles, MAX_PARTICLES, p->position, 3);
                FX_AddDecal(g->decals, MAX_DECALS,
                            (Vector3){ p->position.x, 0.10f, p->position.z }, 0.85f,
                            (Color){ 74, 54, 32, 200 }, &g->decalCursor);
                Audio_PlayHit(&g->audio, 0.72f);
                if (p->physId >= 0) Phys_ParkProp(g->phys, p->physId);
            }
            continue;
        }
        if (!isfinite(s->x) || !isfinite(s->y) || !isfinite(s->z)) continue;
        p->alive = true;
        p->health = s->health;
        if (!(p->respawnTimer >= 1e8f)) p->respawnTimer = 0.0f;
        p->position = (Vector3){ s->x, s->y, s->z };
        Quaternion q = {
            (float)s->qx / 32767.0f,
            (float)s->qy / 32767.0f,
            (float)s->qz / 32767.0f,
            (float)s->qw / 32767.0f,
        };
        float ql = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        if (ql > 1e-5f) {
            q.x /= ql; q.y /= ql; q.z /= ql; q.w /= ql;
        } else {
            q = QuaternionIdentity();
        }
        p->rotation = q;
        p->velocity = (Vector3){ 0.0f, 0.0f, 0.0f };
        if (p->physId >= 0)
            Phys_SetPropPose(g->phys, p->physId, p->position, p->rotation);
    }
}

// Apply LAN events queued by net.c (all side effects live in game code).
static void Game_ApplyNetEvents(Game* g) {
    for (int ei = 0; ei < g->net.eventCount; ei++) {
        NetEvent* e = &g->net.events[ei];
        switch (e->type) {
        case NEV_DAMAGE: {
            if (g->net.localDead) break;
            if (Player_TakeDamage(&g->player, e->f0)) {
                g->damageFlash = fmaxf(g->damageFlash, 0.45f);
                DamageFX_SpawnIndicator(g->dmgInds, MAX_DAMAGE_INDICATORS, e->a);
                if (SoundLoaded(g->audio.playerHurt))
                    PlaySoundPitched(g->audio.playerHurt, 0.95f + RandomFloat() * 0.15f);
                g->trauma = fminf(1.0f, g->trauma + 0.2f);
                g->net.lastAttackerId = e->i1;
                g->net.lastAttackerTime = 5.0f;
                if (e->i1 <= 0 && g->net.mode == NET_CLIENT) {
                    // enemy damage: mirror the host sim's melee shove locally
                    // (the victim is dragged a little toward the striker)
                    Vector3 toE = Vector3Subtract(e->a, g->player.position);
                    toE.y = 0;
                    float sd = Vector3Length(toE);
                    if (sd > 0.01f && sd < ENEMY_MELEE_RANGE + 1.7f) {
                        Vector3 shove = Vector3Scale(toE, 1.4f * 0.18f / sd);
                        g->player.position.x = ClampF(g->player.position.x + shove.x, -MAP_LIMIT, MAP_LIMIT);
                        g->player.position.z = ClampF(g->player.position.z + shove.z, -MAP_LIMIT, MAP_LIMIT);
                    }
                }
            }
            break;
        }
        case NEV_ENEMY_HIT: {
            if (e->i0 < 0 || e->i0 >= MAX_ENEMIES) break;
            Enemy* en = &g->enemies[e->i0];
            if (!en->alive) break;
            HitZone zone = (e->i1 == HIT_HEAD) ? HIT_HEAD
                         : (e->i1 == HIT_LEG) ? HIT_LEG
                         : (e->i1 == HIT_HELMET) ? HIT_HELMET : HIT_TORSO;
            HitResult r = Enemy_ApplyDamage(en, e->f0, zone);
            FX_SpawnBlood(g->particles, MAX_PARTICLES, e->a, 6);
            DamageFX_SpawnNumber(g->dmgNums, MAX_DAMAGE_NUMBERS, e->a, e->f0,
                                 r.killed ? 2 : (zone == HIT_HEAD ? 1 : 0));
            if (r.killed) {
                Audio_PlayEnemyDie(&g->audio, 0.9f + RandomFloat() * 0.2f);
                FX_SpawnBlood(g->particles, MAX_PARTICLES, en->position, 10);
                Vector3 ragDir = Vector3Subtract(en->position, e->a);
                SpawnEnemyRagdoll(g, e->i0, e->a, ragDir,
                                  zone == HIT_HEAD ? 34.0f : 24.0f);
                FX_AddDecal(g->decals, MAX_DECALS, (Vector3){ en->position.x, 0.10f, en->position.z },
                            0.5f, (Color){ 140, 10, 10, 180 }, &g->decalCursor);
                Net_NotifyEnemyKilled(&g->net, e->i2, zone == HIT_HEAD, en->elite);
            }
            break;
        }
        case NEV_BARREL_HIT: {
            if (e->i0 < 0 || e->i0 >= MAX_BARRELS) break;
            Barrel* b = &g->barrels[e->i0];
            if (!b->alive) break;
            b->health -= e->f0;
            if (b->health <= 0) ExplodeBarrel(g, e->i0, (Vector3){ b->position.x, 0.9f, b->position.z }, e->i2, false);
            else b->flash = 0.2f;
            break;
        }
        case NEV_BARREL: {
            if (e->i0 < 0 || e->i0 >= MAX_BARRELS) break;
            ExplodeBarrel(g, e->i0, e->a, 0, true);
            break;
        }
        case NEV_REMOTE_SHOT: {
            FX_AddTracer(g->tracers, MAX_TRACERS, e->a, e->b, (Color){ 255, 214, 130, 190 });
            if (g->audio.weaponSounds && e->i0 >= 0 && e->i0 < WEAPON_COUNT &&
                SoundLoaded(g->audio.shotSounds[e->i0]))
                PlaySoundPitched(g->audio.shotSounds[e->i0], 0.92f + RandomFloat() * 0.12f);
            break;
        }
        case NEV_ENEMY_SHOT: {
            if (g->audio.weaponSounds && SoundLoaded(g->audio.shotAKR))
                PlaySoundPitched(g->audio.shotAKR, 1.05f + RandomFloat() * 0.1f);
            break;
        }
        case NEV_ENEMY_DIE: {
            Audio_PlayEnemyDie(&g->audio, 0.9f + RandomFloat() * 0.2f);
            FX_SpawnBlood(g->particles, MAX_PARTICLES, e->a, 10);
            if (e->i0 >= 0 && e->i0 < MAX_ENEMIES) {
                float ragAng = RandomFloat() * 2.0f * PI;
                Vector3 ragDir = { sinf(ragAng), 0.25f, cosf(ragAng) };
                SpawnEnemyRagdoll(g, e->i0, e->a, ragDir, 20.0f);
            }
            break;
        }
        case NEV_NOISE: {
            Enemy_AlertAll(g->enemies, MAX_ENEMIES, e->a, e->f0 > 1.0f ? e->f0 : 34.0f);
            break;
        }
        case NEV_PROP_HIT: {
            if (e->i0 < 0 || e->i0 >= MAX_PROPS) break;
            if (!(e->f0 >= 0.0f && e->f0 <= 1000.0f)) break;
            Game_DamageProp(g, e->i0, e->f0, e->a, e->b, e->i1);
            break;
        }
        case NEV_PROP_BLAST: {
            if (e->i0 < 0 || e->i0 >= MAX_PROPS) break;
            Game_PropBlast(g, e->i0, e->a, e->a, true, 0);
            break;
        }
        case NEV_MY_KILL: {
            bool head = e->i0 != 0;
            bool elite = e->i1 != 0;
            g->kills++;
            if (head) {
                // score this kill's headshot like the shooting host does:
                // count it into the streak first, then pay out the bonus
                g->headshots++;
                g->headshotStreak++;
                g->headshotStreakTimer = 4.0f;
                g->headshotBanner = 1.4f;
            }
            g->score += (head ? 150 + g->headshotStreak * 25 : 100) + (elite ? 100 : 0);
            g->hitMarkerType = head ? 4 : 3;
            g->hitMarkerTimer = HITMARKER_TIME;
            Audio_PlayEnemyDie(&g->audio, 0.9f + RandomFloat() * 0.2f);
            break;
        }
        default: break;
        }
    }
    g->net.eventCount = 0;
}

void Game_Update(Game* g, float dt) {
    if (dt > 0.05f) dt = 0.05f;
    if (dt < 0.00001f) dt = 0.00001f;

    // Cheats are a solo sandbox. As soon as a net session is live, drop every
    // toggle so a host/client cannot accidentally keep god mode or fly.
    if (g->net.active && (g->cheatFly || g->cheatOneHit || g->cheatGod ||
                          g->cheatInfAmmo || g->cheatSuperSpeed || g->cheatNoRecoil))
        Game_CheatReset(g);
    g->player.speedMul = (g->cheatSuperSpeed && !g->net.active) ? 1.85f : 1.0f;
    // God mode rides the existing spawn-protection gate. Enemies and barrels
    // route every hit through Player_TakeDamage, which rejects any damage
    // while spawnProtect is positive; topping it up each frame keeps that gate
    // closed without a second damage path.
    if (g->cheatGod && !g->net.active)
        g->player.spawnProtect = fmaxf(g->player.spawnProtect, 0.5f);

    if (IsKeyPressed(KEY_F11)) {
        ToggleFullscreen();
        g->set.fullscreen = IsWindowFullscreen();
        Settings_Save(&g->set, "nga.cfg");
    }
    if (IsKeyPressed(KEY_F6) && g->shadow.available) {
        g->shadow.enabled = !g->shadow.enabled;
        TraceLog(LOG_INFO, "shadows %s", g->shadow.enabled ? "on" : "off");
    }
    // ESC opens the settings menu. Single-player freezes the world behind it;
    // multiplayer keeps the net pump, host AI and snapshots running, so only
    // local gameplay input is suppressed while the overlay is up.
    if (IsKeyPressed(KEY_ESCAPE)) {
        g->paused = !g->paused;
        TraceLog(LOG_INFO, "menu %s (%s)", g->paused ? "opened" : "closed",
                 g->net.active ? "multiplayer: world keeps running"
                               : (g->paused ? "single-player: world paused"
                                            : "single-player: world resumes"));
        if (g->paused) { EnableCursor(); SetMasterVolume(g->masterVol * 0.25f); }
        else { DisableCursor(); g->mousePrimed = false; SetMasterVolume(g->masterVol); }
    }
    if (g->paused && !g->net.active) return; // SP: settings menu freezes the world

    bool menuOpen = g->paused; // MP only (SP returned above): keep the world live


    g->gameTime += dt;
    DayNight_Update(&g->dayNight, dt);
    g->trauma = fmaxf(0, g->trauma - dt * 1.6f);
    if (g->headshotBanner > 0) g->headshotBanner -= dt;
    if (g->headshotStreakTimer > 0) { g->headshotStreakTimer -= dt; if (g->headshotStreakTimer <= 0) g->headshotStreak = 0; }
    Weapon* w = &g->weapons[g->curWeapon];
    bool mpDead = g->net.active && g->net.localDead;

    if (!mpDead && !menuOpen) {
    int keys[WEAPON_COUNT] = { KEY_ONE, KEY_TWO, KEY_THREE, KEY_FOUR };
    for (int k = 0; k < WEAPON_COUNT; k++) {
        if (IsKeyPressed(keys[k]) && g->curWeapon != k) {
            g->curWeapon = k; w = &g->weapons[k];
            g->reloading = false; g->reloadTimer = 0;
            g->fireCd = 0.35f; g->shotTimer = 999.0f; g->switchTimer = 0.35f;
            break;
        }
    }
    float wheel = GetMouseWheelMove();
    if (wheel != 0) {
        int n = (g->curWeapon + (wheel > 0 ? WEAPON_COUNT - 1 : 1)) % WEAPON_COUNT;
        g->curWeapon = n; w = &g->weapons[n];
        g->reloading = false; g->reloadTimer = 0;
        g->fireCd = 0.35f; g->shotTimer = 999.0f; g->switchTimer = 0.35f;
    }
    }

    bool shiftHeld = !menuOpen && (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT));
    bool shiftPressed = !menuOpen && (IsKeyPressed(KEY_LEFT_SHIFT) || IsKeyPressed(KEY_RIGHT_SHIFT));
    bool adsPressed = !menuOpen && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
    bool sprintHeld;
    if (g->set.sprintMode == 1) {
        if (shiftPressed) g->sprintToggleOn = !g->sprintToggleOn;
        if (adsPressed) g->sprintToggleOn = false; // aiming cancels sprint
        sprintHeld = g->sprintToggleOn;
    } else {
        sprintHeld = shiftHeld;
        g->sprintToggleOn = false;
    }
    bool adsHeld;
    if (g->set.adsMode == 1) {
        if (adsPressed) g->adsToggleOn = !g->adsToggleOn;
        if (shiftPressed) g->adsToggleOn = false; // sprinting cancels ADS
        adsHeld = g->adsToggleOn;
    } else {
        adsHeld = !menuOpen && IsMouseButtonDown(MOUSE_BUTTON_RIGHT);
        g->adsToggleOn = false;
    }
    if (menuOpen || mpDead) {
        g->adsToggleOn = false;
        g->sprintToggleOn = false;
    }
    g->adsActive = !mpDead && !menuOpen && adsHeld && !sprintHeld && g->sprintBlend < 0.5f;
    float tblend = g->adsActive ? 1.0f : 0.0f;
    g->adsBlend += (tblend - g->adsBlend) * (1.0f - expf(-18.0f * dt));
    float baseFov = (float)g->set.fov;
    g->camera.fovy = baseFov + (w->adsFov - baseFov) * g->adsBlend + 4.0f * g->sprintBlend;

    float adsScale = 1.0f + ((float)g->set.adsSens / 100.0f - 1.0f) * g->adsBlend;
    float sensMult = (1.0f + (w->adsSens - 1.0f) * g->adsBlend) * adsScale;
    // Ignore the first delta after the cursor is grabbed and any warp-sized
    // delta (focus change, compositor recentre). Without this the camera can
    // snap down/around on launch or when the window regains focus.
    Vector2 md = { 0, 0 };
    if (!menuOpen && IsWindowFocused()) {
        Vector2 raw = GetMouseDelta();
        if (!g->mousePrimed) {
            g->mousePrimed = true;
        } else if (fabsf(raw.x) < 250.0f && fabsf(raw.y) < 250.0f) {
            md = raw;
        }
    } else {
        g->mousePrimed = false;
    }
    g->yaw -= md.x * g->sens * sensMult;
    g->pitch += (g->set.invertY ? md.y : -md.y) * g->sens * sensMult;
    g->pitch = ClampF(g->pitch, -1.5f, 1.5f);

    if (!mpDead && !menuOpen && IsKeyPressed(KEY_SPACE) && g->player.grounded) {
        Player_Jump(&g->player);
        PlaySoundPitched(g->audio.jump, 0.95f + RandomFloat() * 0.1f);
        FX_SpawnDirtKick(g->particles, MAX_PARTICLES, g->player.position, 4);
    }

    bool wasGrounded = g->player.grounded;
    float fallVy = g->player.velocity.y;
    bool sprintWant = sprintHeld && g->switchTimer <= 0.0f && !mpDead;
    if (mpDead) {
        g->moving = false;
        g->moveSpeed = 0.0f;
        g->player.velocity = (Vector3){ 0, 0, 0 };
    } else if (g->cheatFly && !g->net.active) {
        // Free-flight controller: look-relative 3D movement, collision-free.
        // Space climbs, CTRL descends, SHIFT boosts. Player.position stays the
        // feet position, so PlayerEyePos and the camera keep working.
        Vector3 forward3 = { cosf(g->pitch) * sinf(g->yaw), sinf(g->pitch),
                             cosf(g->pitch) * cosf(g->yaw) };
        Vector3 flatRight = { -cosf(g->yaw), 0.0f, sinf(g->yaw) };
        Vector3 wish = { 0, 0, 0 };
        if (!menuOpen) {
            if (IsKeyDown(KEY_W)) wish = Vector3Add(wish, forward3);
            if (IsKeyDown(KEY_S)) wish = Vector3Subtract(wish, forward3);
            if (IsKeyDown(KEY_D)) wish = Vector3Add(wish, flatRight);
            if (IsKeyDown(KEY_A)) wish = Vector3Subtract(wish, flatRight);
            if (IsKeyDown(KEY_SPACE)) wish.y += 1.0f;
            if (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL)) wish.y -= 1.0f;
        }
        float wishLen = Vector3Length(wish);
        float flySpeed = 13.0f * ((IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) ? 2.4f : 1.0f);
        if (wishLen > 0.001f) wish = Vector3Scale(wish, 1.0f / wishLen);
        Vector3 step = Vector3Scale(wish, flySpeed * dt);
        g->player.position = Vector3Add(g->player.position, step);
        float lim = g->world.limit;
        g->player.position.x = ClampF(g->player.position.x, -lim, lim);
        g->player.position.z = ClampF(g->player.position.z, -lim, lim);
        g->player.position.y = ClampF(g->player.position.y, 0.0f, 120.0f);
        g->player.velocity = Vector3Scale(wish, flySpeed);
        g->player.grounded = false;
        g->player.jumpRequested = false;
        g->moving = wishLen > 0.001f;
        g->moveSpeed = g->moving ? flySpeed : 0.0f;
        g->bob = (Vector2){ 0, 0 };
        g->bobTime = 0;
    } else {
        Player_Update(&g->player, g->world.boxes, g->world.boxCount, g->world.limit, g->yaw, dt,
                      g->adsActive, sprintWant, !menuOpen, &g->bob, &g->moving, &g->bobTime, &g->moveSpeed,
                      g->phys);
    }
    if (!g->set.viewBob) {
        g->bob = (Vector2){ 0, 0 };
        g->landDip = 0;
    }
    float sprintTarget = (g->moveSpeed > 9.2f && g->player.grounded) ? 1.0f : 0.0f;
    g->sprintBlend += (sprintTarget - g->sprintBlend) * (1.0f - expf(-9.0f * dt));
    // sprinting cancels a reload, like AAA shooters
    if (g->sprintBlend > 0.4f && g->reloading) { g->reloading = false; g->reloadTimer = 0; }
    // landing dip: viewmodel kicks down on hard landings
    if (!wasGrounded && g->player.grounded && fallVy < -8.0f)
        g->landDip = ClampF(-fallVy * 0.012f, 0.04f, 0.15f);
    g->landDip = fmaxf(0.0f, g->landDip - dt * 0.5f);

    if (g->moving && g->player.grounded) {
        float interval = ClampF(0.42f * (PLAYER_WALK_SPEED / fmaxf(g->moveSpeed, 5.0f)), 0.26f, 0.42f);
        g->footTimer += dt;
        if (g->footTimer >= interval) {
            g->footTimer = 0;
            if (g->audio.footstepSounds)
                PlaySoundPitched(g->audio.footstep,
                                 0.94f + RandomFloat() * 0.16f - g->sprintBlend * 0.10f);
            FX_SpawnDirtKick(g->particles, MAX_PARTICLES, g->player.position, 1 + (g->sprintBlend > 0.5f ? 1 : 0));
            // sprinting is loud: close enemies hear the footsteps
            if (g->sprintBlend > 0.5f)
                Enemy_AlertAll(g->enemies, MAX_ENEMIES, g->player.position, 13.0f);
        }
    } else g->footTimer = 0.35f;

    unsigned pmaskBefore = 0;
    for (int i = 0; i < g->world.pickupCount; i++) if (g->pickups[i].active) pmaskBefore |= 1u << i;
    if (!mpDead)
        Pickup_Update(g->pickups, g->world.pickupCount, &g->player, g->weapons, WEAPON_COUNT,
                      &g->audio, dt, g->particles, MAX_PARTICLES);
    if (g->net.active && g->net.mode == NET_CLIENT) {
        // locally consumed a pickup? ask the host to consume it for everyone
        for (int i = 0; i < g->world.pickupCount; i++) {
            if ((pmaskBefore >> i) & 1u) {
                if (!g->pickups[i].active) {
                    Net_RequestPickup(&g->net, i);
                    Net_NoteLocalPickup(&g->net, i);
                }
            }
        }
    }

    // barrels respawn + flash decay (respawn is host/single-player authority;
    // clients mirror the host's barrel mask instead)
    for (int i = 0; i < MAX_BARRELS; i++) {
        if (g->barrels[i].flash > 0) g->barrels[i].flash -= dt;
        if (!g->barrels[i].alive && !(g->net.active && g->net.mode == NET_CLIENT)) {
            g->barrels[i].respawnTimer -= dt;
            if (g->barrels[i].respawnTimer <= 0) {
                g->barrels[i].alive = true;
                g->barrels[i].health = BARREL_HEALTH;
            }
        }
    }
    // Destructible crates: pull simulated transforms back after the physics
    // step, then handle flash decay / respawn.
    Props_Update(g, dt);

    // ambient dust motes
    g->dustTimer -= dt;
    if (g->dustTimer <= 0) {
        g->dustTimer = 0.12f;
        FX_SpawnDustMote(g->particles, MAX_PARTICLES, g->player.position, 14.0f);
    }

    g->camera.position = PlayerEyePos(&g->player);
    // camera shake: smooth time-based sway (white-noise per frame at 200+ fps
    // looks like whole-scene flicker, so use layered sines instead)
    if (g->set.cameraShake && g->trauma > 0.01f) {
        float s = g->trauma * g->trauma * 0.22f;
        float t = g->gameTime * 61.0f;
        g->camera.position.x += sinf(t * 1.13f) * s * 0.5f + sinf(t * 2.71f) * s * 0.22f;
        g->camera.position.y += cosf(t * 1.71f) * s * 0.5f + sinf(t * 3.17f) * s * 0.22f;
    }
    Vector3 forward = { cosf(g->pitch) * sinf(g->yaw), sinf(g->pitch), cosf(g->pitch) * cosf(g->yaw) };
    g->camera.target = Vector3Add(g->camera.position, forward);

    g->fireCd -= dt;
    if (g->shotTimer < 998.0f) g->shotTimer += dt;
    g->muzzleTimer -= dt; g->lastHitTimer -= dt;
    if (g->boomTimer > 0) g->boomTimer -= dt;
    g->damageFlash -= dt; g->hitMarkerTimer -= dt; g->switchTimer -= dt;
    DamageFX_Update(g->dmgInds, g->dmgNums, MAX_DAMAGE_INDICATORS, MAX_DAMAGE_NUMBERS, dt);
    FX_Update(g->particles, MAX_PARTICLES, g->tracers, MAX_TRACERS, g->decals, MAX_DECALS, dt);
    FX_UpdateExplosions(g->explosions, MAX_EXPLOSIONS, dt);

    if (g->reloading) {
        float prevT = g->reloadPrevT;
        g->reloadTimer -= dt;
        float newT = 1.0f - (g->reloadTimer / g->reloadTotal);
        if (newT > 1) newT = 1;
        g->reloadPrevT = newT;
        if (!g->reloadPlayedInsert &&
            Weapon_ReloadSeatCrossed(prevT, newT, g->reloadEmpty)) {
            g->reloadPlayedInsert = true;
            Audio_PlayReloadClick(&g->audio, 1.35f);
        }
        if (!g->reloadPlayedCharge && g->reloadEmpty &&
            Weapon_ReloadChargeCrossed(prevT, newT)) {
            g->reloadPlayedCharge = true;
            Audio_PlayReloadClick(&g->audio, 0.78f);
        }
        if (g->reloadTimer <= 0) {
            int need = w->magSize - w->ammoInMag;
            int give = (need < w->ammoReserve) ? need : w->ammoReserve;
            w->ammoInMag += give; w->ammoReserve -= give;
            g->reloading = false;
            Audio_PlayReloadClick(&g->audio, 1.1f);
        }
    }
    if (!mpDead && !menuOpen && IsKeyPressed(KEY_R) && !g->reloading && w->ammoInMag < w->magSize && w->ammoReserve > 0) {
        Game_StartReload(g, w);
    }
    if (!mpDead && !menuOpen && w->ammoInMag == 0 && w->ammoReserve > 0 && !g->reloading) {
        if ((w->autoFire && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) || IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            Game_StartReload(g, w);
        }
    }

    bool wantFire = !mpDead && !menuOpen && (w->autoFire ? IsMouseButtonDown(MOUSE_BUTTON_LEFT) : IsMouseButtonPressed(MOUSE_BUTTON_LEFT));
    if (wantFire && g->fireCd <= 0 && !g->reloading && w->ammoInMag > 0 &&
        g->switchTimer <= 0 && g->sprintBlend < 0.5f)
        Game_Fire(g, w, forward);
    if (wantFire && w->ammoInMag == 0 && w->ammoReserve == 0 && g->fireCd <= 0) {
        g->fireCd = 0.3f;
        if (g->audio.weaponSounds) PlaySoundPitched(g->audio.reload, 1.6f);
    }

    float decay = 1.0f - expf(-14.0f * dt);
    g->recoilBack = Lerp(g->recoilBack, 0.0f, decay);
    Vector2 tgt = g->set.weaponSway
                    ? (Vector2){ -md.x * 0.0016f, -md.y * 0.0016f }
                    : (Vector2){ 0, 0 };
    g->sway.x += (tgt.x - g->sway.x) * (1.0f - expf(-10.0f * dt));
    g->sway.y += (tgt.y - g->sway.y) * (1.0f - expf(-10.0f * dt));

    // Enemy AI: single-player + host simulate it; clients mirror snapshots.
    // Each enemy picks its own target every frame: the local player plus one
    // stub Player per living remote peer (fed from their net state). With
    // infighting on, one stub per living bot also competes as a target; bot
    // stubs take damage from the AI, then that damage is applied to the real
    // enemy after the update. Clients see the results through snapshots.
    bool enemySim = (!g->net.active || g->net.mode == NET_HOST) && g->set.aiEnabled;
    if (enemySim) {
        enum { MAX_TARGETS = NET_MAX_PLAYERS + MAX_ENEMIES };
        EnemyTarget tgts[MAX_TARGETS];
        Player stubs[MAX_TARGETS];
        float beforeHp[MAX_TARGETS];
        int tgtIds[MAX_TARGETS];
        int nt = 0;
        tgts[nt].player = &g->player;
        tgts[nt].eye = PlayerEyePos(&g->player);
        tgts[nt].enemyId = -1;
        tgts[nt].moving = g->moving;
        tgts[nt].airborne = !g->player.grounded;
        tgts[nt].isLocal = true;
        tgtIds[nt] = -1;
        nt++;
        if (g->net.active && g->net.mode == NET_HOST) {
            for (int i = 0; i < NET_MAX_PLAYERS; i++) {
                const NetPeer* p = &g->net.peers[i];
                if (!p->used || p->id == g->net.myId) continue;
                if (!(p->flags & NETF_ALIVE)) continue;
                Player* st = &stubs[nt];
                *st = g->player;
                st->position = p->targetPos;
                st->velocity = (Vector3){ 0, 0, 0 };
                st->grounded = true;
                st->health = p->health;
                st->spawnProtect = 0;
                tgts[nt].player = st;
                tgts[nt].eye = PlayerEyePos(st);
                tgts[nt].enemyId = -1;
                tgts[nt].moving = (p->flags & NETF_MOVING) != 0;
                tgts[nt].airborne = false;
                tgts[nt].isLocal = false;
                tgtIds[nt] = p->id;
                nt++;
            }
        }
        if (g->set.infighting) {
            for (int i = 0; i < MAX_ENEMIES; i++) {
                const Enemy* e = &g->enemies[i];
                if (!e->alive) continue;
                Player* st = &stubs[nt];
                *st = g->player; // baseline fields, then override
                // Player.position is at the feet; enemy.position is body center.
                st->position = (Vector3){ e->position.x, e->position.y - 0.9f, e->position.z };
                st->velocity = (Vector3){ 0, 0, 0 };
                st->grounded = true;
                st->health = e->health;
                st->spawnProtect = 0; // bots must not inherit spawn protection
                tgts[nt].player = st;
                tgts[nt].eye = EnemyEyePos(e);
                tgts[nt].enemyId = i;
                // Bots strafe/advance constantly; treat their target as moving
                // so infighting does not become laser-accurate.
                tgts[nt].moving = true;
                tgts[nt].airborne = false;
                tgts[nt].isLocal = false;
                tgtIds[nt] = -1;
                nt++;
            }
        }
        for (int k = 0; k < nt; k++) beforeHp[k] = tgts[k].player->health;
        // Bots collide with, take cover behind and lose line of sight to live
        // crates just like static walls. The nav grid stays map-baked; local
        // steering + the stuck detector route around a crate when needed.
        Box aiBoxes[WORLD_MAX_BOXES + MAX_PROPS];
        int aiBoxCount = g->world.boxCount;
        if (aiBoxCount > WORLD_MAX_BOXES) aiBoxCount = WORLD_MAX_BOXES;
        if (aiBoxCount > 0)
            memcpy(aiBoxes, g->world.boxes,
                   (size_t)aiBoxCount * sizeof(Box));
        for (int i = 0; i < MAX_PROPS && aiBoxCount < WORLD_MAX_BOXES + MAX_PROPS; i++) {
            const Prop* pr = &g->props[i];
            if (!pr->alive) continue;
            BoundingBox bb = PropBox(pr);
            Vector3 ctr = Vector3Scale(Vector3Add(bb.min, bb.max), 0.5f);
            Vector3 ext = Vector3Scale(Vector3Subtract(bb.max, bb.min), 0.5f);
            aiBoxes[aiBoxCount++] = (Box){ ctr, ext, (Color){ 0, 0, 0, 0 } };
        }
        Enemy_UpdateAll(g->enemies, MAX_ENEMIES, g->set.botCount, tgts, nt,
                        aiBoxes, aiBoxCount, &g->world,
                        g->world.limit, g->world.enemySpawns,
                        g->world.enemySpawnCount, &g->audio, dt,
                        g->dmgInds, MAX_DAMAGE_INDICATORS,
                        &g->damageFlash, g->gameTime);
        for (int k = 0; k < nt; k++) {
            float dealt = beforeHp[k] - tgts[k].player->health;
            if (dealt <= 0.01f) continue;
            int eidx = tgts[k].enemyId;
            if (eidx >= 0) {
                // The AI shot a bot stub. Translate that health loss into real
                // enemy damage so health, death, respawn and snapshots stay in
                // one authoritative place.
                Enemy* victim = &g->enemies[eidx];
                if (!victim->alive) continue;
                HitResult r = Enemy_ApplyDamage(victim, dealt, HIT_TORSO);
                FX_SpawnBlood(g->particles, MAX_PARTICLES, victim->position,
                              r.killed ? 10 : 4);
                if (r.killed) {
                    Audio_PlayEnemyDie(&g->audio, 0.9f + RandomFloat() * 0.2f);
                    float ragAng = RandomFloat() * 2.0f * PI;
                    Vector3 ragDir = { sinf(ragAng), 0.25f, cosf(ragAng) };
                    SpawnEnemyRagdoll(g, eidx, victim->position, ragDir, 22.0f);
                    FX_AddDecal(g->decals, MAX_DECALS,
                                (Vector3){ victim->position.x, 0.10f, victim->position.z },
                                0.5f, (Color){ 140, 10, 10, 180 }, &g->decalCursor);
                    TraceLog(LOG_INFO, "AI infighting: bot %d was killed by another bot", eidx);
                }
                continue;
            }
            if (tgtIds[k] > 0) {
                // nearby strike direction for the victim's damage indicator
                Vector3 ap = tgts[k].player->position;
                float bd = 1e30f;
                for (int i = 0; i < MAX_ENEMIES; i++) {
                    if (!g->enemies[i].alive) continue;
                    float d = Vector3DistanceSqr(g->enemies[i].position, tgts[k].player->position);
                    if (d < bd) { bd = d; ap = g->enemies[i].position; }
                }
                Net_SendDamageTo(&g->net, tgtIds[k], dealt, false, ap, 0);
            }
        }
    }

    // death
    if (g->player.health <= 0) {
        if (g->net.active) {
            if (!g->net.localDead) {
                g->net.localDead = true;
                if (g->player.health < 0) g->player.health = 0; // keep the HUD sane
                g->net.respawnTimer = 3.0f;
                g->net.selfDeaths++;
                g->reloading = false;
                g->damageFlash = 1.0f;
                g->trauma = fminf(1.0f, g->trauma + 0.6f);
                SpawnPlayerRagdoll(g);
                int killer = (g->net.lastAttackerTime > 0) ? g->net.lastAttackerId : 0;
                Net_SendKill(&g->net, killer, 0, false);
            }
        } else {
            SpawnPlayerRagdoll(g);
            Player_Respawn(&g->player);
            for (int k = 0; k < WEAPON_COUNT; k++) {
                g->weapons[k].ammoInMag = g->weapons[k].magSize;
                g->weapons[k].ammoReserve = g->weapons[k].reserveMax;
            }
            g->reloading = false;
            g->damageFlash = 0.6f;
            g->headshotStreak = 0;
        }
    }
    if (g->net.active && g->net.localDead) {
        g->net.respawnTimer -= dt;
        if (g->net.respawnTimer <= 0) {
            // first spawn point not occupied by a living remote (falls back to
            // the round-robin pick when everyone is clustered)
            int sp = (g->net.myId - 1 + g->net.selfDeaths) % NET_MAX_PLAYERS;
            for (int k = 0; k < NET_MAX_PLAYERS; k++) {
                int c = (sp + k) % NET_MAX_PLAYERS;
                Vector3 cp = Net_SpawnPos(c);
                bool taken = false;
                for (int i = 0; i < NET_MAX_PLAYERS; i++) {
                    const NetPeer* pr = &g->net.peers[i];
                    if (!pr->used || pr->id == g->net.myId) continue;
                    if ((pr->flags & NETF_ALIVE) &&
                        Vector3Distance(pr->targetPos, cp) < 2.0f) { taken = true; break; }
                }
                if (!taken) { sp = c; break; }
            }
            Vector3 rp = Net_SpawnPos(sp);
            g->player.position = rp;
            g->player.velocity = (Vector3){ 0, 0, 0 };
            g->player.health = (float)PLAYER_MAX_HEALTH;
            g->player.spawnProtect = 2.0f;
            g->player.grounded = true;
            g->yaw = Net_SpawnYaw(sp);
            g->pitch = 0;
            for (int k = 0; k < WEAPON_COUNT; k++) {
                g->weapons[k].ammoInMag = g->weapons[k].magSize;
                g->weapons[k].ammoReserve = g->weapons[k].reserveMax;
            }
            g->net.localDead = false;
            g->net.lastAttackerId = 0;
            g->net.lastAttackerTime = 0;
        }
    }

    // ---- LAN: pump sockets + apply queued events ----
    if (g->net.active) {
        NetLocalState ls;
        ls.pos = g->player.position;
        ls.yaw = g->yaw;
        ls.pitch = g->pitch;
        ls.health = g->player.health;
        ls.weapon = g->curWeapon;
        ls.flags = 0;
        if (!g->net.localDead && g->player.health > 0) ls.flags |= NETF_ALIVE;
        if (g->net.pendingShot) ls.flags |= NETF_FIRING;
        if (g->sprintBlend > 0.5f) ls.flags |= NETF_SPRINT;
        if (g->adsActive) ls.flags |= NETF_ADS;
        if (g->moving) ls.flags |= NETF_MOVING;
        ls.kills = g->kills;
        ls.deaths = g->net.selfDeaths;
        Net_Update(&g->net, dt, &ls, g->enemies, MAX_ENEMIES,
                   g->pickups, g->world.pickupCount, g->barrels, MAX_BARRELS,
                   g->props, MAX_PROPS);
        if (g->net.mode == NET_CLIENT && g->net.worldChanged) {
            g->net.worldChanged = false;
            Game_ApplyRemoteWorld(g, g->net.worldMode, g->net.worldSeed,
                                  g->net.worldEpoch, g->net.worldHash);
            g->net.spawnApplied = true;
            g->net.pendingSpawn = Game_LocalSpawnIndex(g);
        }
        Game_ApplyNetProps(g);
        Game_ApplyNetEvents(g);
        // client spawn handshake: host assigned our spawn point
        if (g->net.mode == NET_CLIENT && g->net.connected && !g->net.spawnApplied) {
            int sp = g->net.pendingSpawn;
            Vector3 sp3 = Net_SpawnPos(sp);
            g->player.position = sp3;
            g->player.velocity = (Vector3){ 0, 0, 0 };
            g->player.health = (float)PLAYER_MAX_HEALTH;
            g->player.spawnProtect = 2.5f;
            g->player.grounded = true;
            g->yaw = Net_SpawnYaw(sp);
            g->pitch = 0;
            g->net.spawnApplied = true;
        }
    }

    // Cosmetic death bodies are simulated last so a kill spawned by gameplay
    // or a net event this frame gets its first physics step immediately.
    Game_UpdateProjectiles(g, dt);
    Ragdoll_Update(g->ragdolls, dt);
}

static void DrawBarrels(const Barrel* barrels, int n, float time, bool fakeBlobs) {
    for (int i = 0; i < n; i++) {
        const Barrel* b = &barrels[i];
        if (!b->alive) continue;
        Vector3 p = { b->position.x, 0, b->position.z };
        if (fakeBlobs) {
            rlDrawRenderBatchActive();
            rlDisableDepthMask();
            DrawCylinder((Vector3){ p.x, 0.14f, p.z }, 0.65f, 0.65f, 0.02f, 12, (Color){ 0, 0, 0, 60 });
            rlDrawRenderBatchActive();
            rlEnableDepthMask();
        }
        bool hot = b->flash > 0;
        Color body = hot ? WHITE : (Color){ 170, 40, 30, 255 };
        Color dark = (Color){ 90, 20, 16, 255 };
        Color band = (Color){ 230, 200, 60, 255 };
        DrawCylinderEx((Vector3){ p.x, 0.06f, p.z }, (Vector3){ p.x, 0.10f, p.z }, 0.62f, 0.65f, 12, (Color){ 60, 55, 50, 255 });
        DrawCylinder((Vector3){ p.x, 0.75f, p.z }, b->radius, b->radius, 1.3f, 14, body);
        DrawCube((Vector3){ p.x, 1.42f, p.z }, b->radius * 1.7f, 0.06f, b->radius * 1.7f, dark); // lid
        DrawCylinder((Vector3){ p.x, 1.05f, p.z }, b->radius * 1.01f, b->radius * 1.01f, 0.12f, 14, band);
        DrawCylinder((Vector3){ p.x, 0.45f, p.z }, b->radius * 1.01f, b->radius * 1.01f, 0.12f, 14, band);
        // hazard diamonds (offset outward to avoid coplanar flicker)
        DrawCube((Vector3){ p.x, 0.75f, p.z + b->radius + 0.02f }, 0.22f, 0.22f, 0.02f, (Color){ 240, 200, 60, 255 });
        DrawCube((Vector3){ p.x, 0.75f, p.z - b->radius - 0.02f }, 0.22f, 0.22f, 0.02f, (Color){ 240, 200, 60, 255 });
        // opaque status lamp (no transparent halo = no sorting pop)
        float pulse = 0.5f + 0.5f * sinf(time * 3.0f + (float)i * 1.7f);
        Color lamp = (b->health < BARREL_HEALTH * 0.5f) ? (Color){ 255, 60, 30, 255 } : (Color){ 255, 160, 60, 255 };
        DrawSphereEx((Vector3){ p.x, 1.50f, p.z }, 0.06f + pulse * 0.015f, 8, 6, lamp);
    }
}

// Per-frame retrace set. Static collision boxes and classic scenery are
// gathered by world.c; barrels, enemies, remote players, ragdolls and the
// local body are appended as moving blockers. The final list is sorted
// nearest-first so the quality caps always keep the boxes most likely to
// shadow what the camera can see. A barrel that owns a map light is sun-only:
// the lamp sits in its lid, so letting that body occlude the lamp would
// swallow the whole pool (the old cube bake excluded it too).
static float BlockerDistSq(const Box* b, Vector3 p) {
    float dx = fabsf(p.x - b->center.x) - b->halfExtents.x;
    float dy = fabsf(p.y - b->center.y) - b->halfExtents.y;
    float dz = fabsf(p.z - b->center.z) - b->halfExtents.z;
    if (dx < 0) dx = 0;
    if (dy < 0) dy = 0;
    if (dz < 0) dz = 0;
    return dx*dx + dy*dy + dz*dz;
}

static void SortBlockersNear(ShadowBlocker* b, int n, Vector3 p) {
    for (int i = 1; i < n; i++) {
        ShadowBlocker key = b[i];
        float kd = BlockerDistSq(&key.box, p);
        int j = i - 1;
        while (j >= 0 && BlockerDistSq(&b[j].box, p) > kd) {
            b[j + 1] = b[j];
            j--;
        }
        b[j + 1] = key;
    }
}

// Moving actors can contribute up to 104 pose-fitted boxes: local body 4,
// 6 enemies x 4, 3 remote players x 4, 8 crates x 1 and 8 ragdolls x 7.
#define SHADOW_ACTOR_BLOCKERS 104

static void AppendShadowBoxes(ShadowBlocker* out, int* outCount,
                              const Box* boxes, int count, int flags) {
    for (int i = 0; i < count && *outCount < SHADOW_MAX_BLOCKERS; i++) {
        out[*outCount].box = boxes[i];
        out[*outCount].flags = flags;
        (*outCount)++;
    }
}

static void GatherShadowBlockers(Game* g, ShadowBlocker* out, int* outCount) {
    int n = 0;
    int staticCap = SHADOW_MAX_BLOCKERS - SHADOW_ACTOR_BLOCKERS;
    if (staticCap < 0) staticCap = 0;
    Box boxes[SHADOW_MAX_BLOCKERS];
    float radius = (g->world.limit > 80.0f) ? 96.0f : 80.0f;
    int sn = World_GatherShadowBlockers(&g->world, g->camera.position, radius,
                                        boxes, staticCap);
    for (int i = 0; i < sn && n < SHADOW_MAX_BLOCKERS; i++) {
        out[n].box = boxes[i];
        out[n].flags = SHADOW_BLOCKER_SUN | SHADOW_BLOCKER_LAMP;
        n++;
    }

    // Local body: split into head/torso/legs so lamps behind the camera cast a
    // human silhouette instead of one 1.9 m column covering the whole pool.
    if (g->player.health > 0.0f) {
        Box parts[4];
        int pn = Player_GatherShadowBoxes(&g->player, g->yaw, parts, 4);
        AppendShadowBoxes(out, &n, parts, pn,
                          SHADOW_BLOCKER_SUN | SHADOW_BLOCKER_LAMP);
    }

    for (int i = 0; i < MAX_BARRELS && n < SHADOW_MAX_BLOCKERS; i++) {
        const Barrel* b = &g->barrels[i];
        if (!b->alive) continue;
        ShadowBlocker sb;
        sb.box.center = (Vector3){ b->position.x, 0.78f, b->position.z };
        sb.box.halfExtents = (Vector3){ 0.68f, 0.78f, 0.68f };
        sb.box.color = (Color){ 0, 0, 0, 255 };
        sb.flags = SHADOW_BLOCKER_SUN;
        if (!g->set.pointLights || i >= g->lampCount)
            sb.flags |= SHADOW_BLOCKER_LAMP;
        out[n++] = sb;
    }

    for (int i = 0; i < MAX_PROPS && n < SHADOW_MAX_BLOCKERS; i++) {
        const Prop* p = &g->props[i];
        if (!p->alive) continue;
        BoundingBox bb = PropBox(p);
        ShadowBlocker sb;
        sb.box.center = Vector3Scale(Vector3Add(bb.min, bb.max), 0.5f);
        sb.box.halfExtents = Vector3Scale(Vector3Subtract(bb.max, bb.min), 0.5f);
        sb.box.color = (Color){ 0, 0, 0, 255 };
        sb.flags = SHADOW_BLOCKER_SUN | SHADOW_BLOCKER_LAMP;
        out[n++] = sb;
    }

    for (int i = 0; i < MAX_ENEMIES && n < SHADOW_MAX_BLOCKERS; i++) {
        Box parts[4];
        int en = Enemy_GatherShadowBoxes(&g->enemies[i], parts, 4);
        AppendShadowBoxes(out, &n, parts, en,
                          SHADOW_BLOCKER_SUN | SHADOW_BLOCKER_LAMP);
    }

    if (g->net.active) {
        for (int i = 0; i < NET_MAX_PLAYERS && n < SHADOW_MAX_BLOCKERS; i++) {
            const NetPeer* p = &g->net.peers[i];
            if (!p->used || p->id == g->net.myId) continue;
            Box parts[4];
            int rn = Net_GatherPlayerShadowBoxes(p, parts, 4);
            AppendShadowBoxes(out, &n, parts, rn,
                              SHADOW_BLOCKER_SUN | SHADOW_BLOCKER_LAMP);
        }
    }

    if (g->ragdolls) {
        for (int i = 0; i < RAGDOLL_MAX_SLOTS && n < SHADOW_MAX_BLOCKERS; i++) {
            Vector3 pelvis;
            if (!Ragdoll_DebugPelvis(g->ragdolls, i, &pelvis)) continue;
            if (Vector3DistanceSqr(pelvis, g->camera.position) > 96.0f*96.0f) continue;
            Box parts[7];
            int rn = Ragdoll_GatherShadowBoxes(g->ragdolls, i, parts, 7);
            AppendShadowBoxes(out, &n, parts, rn,
                              SHADOW_BLOCKER_SUN | SHADOW_BLOCKER_LAMP);
        }
    }

    // Nearest-first: the LOW/HIGH caps keep the closest boxes instead of
    // whatever order the world happened to store.
    SortBlockersNear(out, n, g->camera.position);
    *outCount = n;
}

static void Game_ApplyAtmosphere(Game* g) {
    // Base falloff depends on arena size; the density option scales it around
    // the historical normal value (light = longer/weaker, dense = shorter).
    bool big = g->world.limit > 80.0f;
    float start = big ? 105.0f : 42.0f;
    float range = big ? 140.0f : 65.0f;
    float max = big ? 0.62f : 0.78f;
    if (g->set.fogDensity == 0) {
        range *= 1.5f;
        max *= 0.78f;
    } else if (g->set.fogDensity == 2) {
        range *= 0.60f;
        max = fminf(0.95f, max * 1.18f);
    }
    Shadow_SetFog(&g->shadow, start, range, max);
}

void Game_ApplyRenderSettings(Game* g) {
    Shadow_SetGrade(&g->shadow, g->set.exposure / 100.0f,
                    g->set.contrast / 100.0f, g->set.saturation / 100.0f);
    Shadow_SetLampShadows(&g->shadow, g->set.lampShadows);
    Game_ApplyAtmosphere(g);
}

void Game_ApplyAudioSettings(Game* g) {
    g->audio.sfxVolume = g->set.sfxVolume;
    g->audio.footstepSounds = g->set.footstepSounds;
    g->audio.weaponSounds = g->set.weaponSounds;
    g->audio.hitSounds = g->set.hitSounds;
    g->audio.enemySounds = g->set.enemySounds;
    g->audio.explosionSounds = g->set.explosionSounds;
    g->audio.pickupSounds = g->set.pickupSounds;
    Audio_SetVolumes(&g->audio);
}

static void Game_PrepareLighting(Game* g) {
    if (!g->shadow.available) return;
    // Stable slots: barrel i is ALWAYS lamp i, street lamps start at
    // MAX_BARRELS and accents after them. The lit shader only needs the
    // positions, but keeping the layout fixed keeps light colours attached to
    // the same fixture when a barrel dies and respawns.
    int n = 0;
    for (int i = 0; i < MAX_BARRELS && n < SHADOW_MAX_MAP_LIGHTS; i++) {
        if (i < g->world.barrelCount) {
            Vector3 bp = g->world.barrelSpots[i];
            g->lampPos[n++] = (Vector3){ bp.x, 1.5f, bp.z };
        } else {
            g->lampPos[n++] = (Vector3){ 0.0f, -1000.0f, 0.0f };
        }
    }
    // Reserve every layout slot, including the ones a small random map leaves
    // empty, so accent floods never slide down into a street-lamp slot.
    for (int i = 0; i < WORLD_MAX_STREET_LAMPS && n < SHADOW_MAX_MAP_LIGHTS; i++) {
        if (i < g->world.streetLampCount)
            g->lampPos[n++] = g->world.streetLamps[i];
        else
            g->lampPos[n++] = (Vector3){ 0.0f, -1000.0f, 0.0f };
    }
    for (int i = 0; i < WORLD_MAX_ACCENT_LAMPS && n < SHADOW_MAX_MAP_LIGHTS; i++) {
        if (i < g->world.accentLampCount)
            g->lampPos[n++] = g->world.accentLamps[i];
        else
            g->lampPos[n++] = (Vector3){ 0.0f, -1000.0f, 0.0f };
    }
    g->lampCount = n;
    Shadow_SetWorldLimit(&g->shadow, g->world.limit);
    // Match the atmosphere to the arena size, then apply the density option.
    Game_ApplyAtmosphere(g);
}

// Collect every map light plus the handful of transient lights (muzzle
// flashes, barrel blasts, enemy muzzle flashes). The lit shader tests each
// lamp only when the receiver is inside its radius, so distant map lights cost
// a distance check rather than a visibility ray.
static void GatherLights(Game* g, PointLight* out, int* count) {
    *count = 0;
    if (!g->set.pointLights) return;
    int n = 0;
    Vector3 camPos = g->camera.position;
    // Lamps read stronger after dusk; the sun/moon ambient drops instead.
    float nightBoost = 1.0f + g->skyLight.night * 0.55f;

    // Map lights first. The lamp slot stays stable, so a dead or respawning
    // barrel can never shift a street lamp onto a different fixture.
    for (int i = 0; i < MAX_BARRELS && n < SHADOW_MAX_LIGHTS; i++) {
        const Barrel* b = &g->barrels[i];
        if (!b->alive || i >= g->lampCount) continue;
        PointLight l;
        l.pos = g->lampPos[i];
        l.color = (b->health < BARREL_HEALTH * 0.5f)
                ? (Vector3){ 2.10f, 0.55f, 0.22f }
                : (Vector3){ 2.35f, 1.30f, 0.48f };
        l.color = Vector3Scale(l.color, nightBoost);
        l.radius = 4.8f;
        out[n++] = l;
    }
    int streetBase = MAX_BARRELS;
    for (int i = 0; i < g->world.streetLampCount && n < SHADOW_MAX_LIGHTS; i++) {
        int li = streetBase + i;
        PointLight l;
        l.pos = (li < g->lampCount) ? g->lampPos[li] : g->world.streetLamps[i];
        l.color = (Vector3){ 1.35f, 1.52f, 2.10f }; // cool moonlight-white
        l.color = Vector3Scale(l.color, nightBoost);
        l.radius = 10.5f;
        out[n++] = l;
    }
    int accentBase = MAX_BARRELS + WORLD_MAX_STREET_LAMPS;
    for (int i = 0; i < g->world.accentLampCount && n < SHADOW_MAX_LIGHTS; i++) {
        int li = accentBase + i;
        PointLight l;
        l.pos = (li < g->lampCount) ? g->lampPos[li] : g->world.accentLamps[i];
        l.color = (i == 0) ? (Vector3){ 0.75f, 2.20f, 2.80f }  // cyan flood
                           : (Vector3){ 1.65f, 1.15f, 2.75f }; // violet flood
        l.color = Vector3Scale(l.color, nightBoost);
        l.radius = (i == 0) ? 13.0f : 12.0f;
        out[n++] = l;
    }

    // Transient lights fill the remaining slots. They are intentionally kept
    // after the map lights so a busy firefight can never evict a street lamp.
    if (g->muzzleTimer > 0 && n < SHADOW_MAX_LIGHTS) {
        Vector3 fwd = Vector3Normalize(Vector3Subtract(g->camera.target, g->camera.position));
        Vector3 p = Vector3Add(camPos, Vector3Scale(fwd, 1.0f));
        p.y -= 0.15f;
        PointLight l;
        l.pos = p;
        l.color = (Vector3){ 4.20f, 2.80f, 1.30f };
        l.radius = 9.0f;
        out[n++] = l;
    }
    if (g->boomTimer > 0 && n < SHADOW_MAX_LIGHTS) {
        // barrel explosion blast: white-hot at ignition, then a decaying
        // orange flicker with a little noise so walls pulse like firelight.
        float rel = ClampF(g->boomTimer / BOOM_LIGHT_TIME, 0.0f, 1.0f);
        float age = BOOM_LIGHT_TIME - g->boomTimer;
        float fade = powf(rel, 1.6f);
        float flick = 0.84f + 0.20f * sinf(age * 54.0f) * cosf(age * 21.0f)
                    + 0.10f * sinf(age * 127.0f + 1.3f);
        if (flick < 0.42f) flick = 0.42f;
        float inten = fade * flick;
        PointLight l;
        l.pos = g->boomPos;
        l.color = (Vector3){ 7.5f * inten, 3.6f * inten, 0.9f * inten };
        l.radius = 20.0f + 6.0f * rel;
        out[n++] = l;
    }
    for (int i = 0; i < MAX_ENEMIES && n < SHADOW_MAX_LIGHTS; i++) {
        const Enemy* e = &g->enemies[i];
        if (!e->alive || e->muzzleFlash <= 0) continue;
        Vector3 d = { sinf(e->facing), 0, cosf(e->facing) };
        PointLight l;
        l.pos = (Vector3){ e->position.x + d.x * 1.2f, e->position.y + 0.15f,
                           e->position.z + d.z * 1.2f };
        l.color = (Vector3){ 3.80f, 2.50f, 1.20f };
        l.radius = 8.0f;
        out[n++] = l;
    }

    *count = n;
}

void Game_Draw(Game* g) {
    Weapon* w = &g->weapons[g->curWeapon];
    bool scoped = w->hasScope && g->adsBlend > 0.7f;

    // One sky/light evaluation per frame feeds the lit shader, the fog, the
    // sky dome and the lamp boost, so all of them agree on the hour.
    DayNight_Evaluate(&g->dayNight, &g->skyLight);
    Shadow_SetSun(&g->shadow, g->skyLight.sunDir, g->skyLight.sunColor,
                  g->skyLight.ambientSky, g->skyLight.ambientGround);
    Color fogC = ColorLerp(g->skyLight.skyHorizon, g->skyLight.skyZenith, 0.35f);
    g->shadow.fogColor = (Vector3){ (float)fogC.r / 255.0f,
                                    (float)fogC.g / 255.0f,
                                    (float)fogC.b / 255.0f };

    BeginDrawing();
    // NOTE: do NOT draw any fullscreen 2D quad here before BeginMode3D.
    // A pre-3D fullscreen gradient was found (via spin+screenshot bisection)
    // to corrupt world rendering: dark ground, missing walls with floating
    // details, flicker/pop when the camera moves. Plain clear is safe.
    // Matches the sky dome horizon band so the void below the ground edge
    // never shows a color seam.
    ClearBackground(g->skyLight.skyHorizon);

    // Sun shadows rasterise into the GPU shadow map and sample with PCF/PCSS;
    // lamps and contact AO trace the BVH built from this frame's world/actor
    // AABBs. F6/quality 0 skips shadow sampling but keeps sun, ambient and
    // point lighting.
    bool shadowOn = g->shadow.available && g->shadow.enabled;
    bool lit = g->shadow.available;
    Vector3 camFwd = Vector3Normalize(Vector3Subtract(g->camera.target, g->camera.position));
    if (shadowOn) {
        ShadowBlocker blockers[SHADOW_MAX_BLOCKERS];
        int nb = 0;
        GatherShadowBlockers(g, blockers, &nb);
        // The laptop GPU rasterises every nearby caster into the sun depth
        // map. This is independent of the ray quality cap: LOW still gets a
        // full (PCF-filtered) sun shadow, while the BVH below is only used by
        // lamp rays and contact AO.
        Shadow_RenderSunMap(&g->shadow, g->camera, blockers, nb);
        // Quality caps use the nearest-first order from the gather: the BVH
        // then contains exactly the boxes the old shader loop would test.
        int cap = g->shadow.quality == SHADOW_QUAL_LOW ? 16 :
                  g->shadow.quality == SHADOW_QUAL_HIGH ? 64 : SHADOW_MAX_BLOCKERS;
        if (nb > cap) nb = cap;
        Shadow_SetBlockers(&g->shadow, blockers, nb);
        static bool blockerLog = false;
        if (!blockerLog) {
            blockerLog = true;
            TraceLog(LOG_INFO, "Shadow blockers: %d uploaded (cap %d)", nb, cap);
        }
    }

    rlSetClipPlanes(0.08, 400.0);
    BeginMode3D(g->camera);
    // Sky first, exactly as the original pass: the dome, skyline, clouds and
    // sun write their opaque depth before the lit world. The additive halo is
    // drawn after the dome so it blends against it (drawing it before lets the
    // dome overwrite the glow), and every later lit draw still depth-tests
    // against it.
    World_DrawSky(g->gameTime, g->camera.position, g->world.limit,
                  g->skyLight.glowDir, g->skyLight.skyHorizon,
                  g->skyLight.skyZenith, g->skyLight.starAlpha,
                  g->skyLight.sunGlow);
    if (g->skyLight.moon)
        World_DrawSun(g->camera.position, g->skyLight.sunDir,
                      (Color){ 180, 198, 232, 255 }, 0.45f);
    else
        World_DrawSun(g->camera.position, g->skyLight.sunDir,
                      (Color){ 255, 236, 200, 255 }, g->skyLight.sunGlow);
    World_DrawGrid(&g->world);
    if (lit) {
        PointLight lights[SHADOW_MAX_LIGHTS];
        int nl = 0;
        GatherLights(g, lights, &nl);
        g->shadow.fogEnabled = g->set.fog;
        Shadow_ApplyLit(&g->shadow, g->camera.position, lights, nl);
    }
    World_DrawLit(&g->world, g->gameTime, g->camera);
    DrawBarrels(g->barrels, MAX_BARRELS, g->gameTime, !shadowOn);
    DrawProps(g, g->gameTime, !shadowOn);
    Pickup_Draw(g->pickups, MAX_PICKUPS, g->camera.position);
    Enemy_DrawAll(g->enemies, MAX_ENEMIES, g->player.position,
                  g->camera.position, camFwd, g->gameTime, !shadowOn,
                  g->ragdolls == NULL);
    Ragdoll_Draw(g->ragdolls, true, g->gameTime);
    Net_DrawBodies(&g->net, g->gameTime, true); // remote players (lit pass)
    if (lit) Shadow_Release(&g->shadow);
    Game_DrawProjectiles(g);
    FX_DrawExplosions(g->explosions, MAX_EXPLOSIONS, g->camera);
    FX_Draw(g->particles, MAX_PARTICLES, g->tracers, MAX_TRACERS, g->decals, MAX_DECALS);
    if (g->lastHitTimer > 0) {
        float t = g->lastHitTimer / 0.35f;
        float pulse = 0.05f + 0.05f * sinf(t * 40.0f);
        DrawSphereEx(g->lastHitPos, pulse + 0.02f, 8, 6, (Color){ 255, 80, 40, 255 });
    }
    EndMode3D();

    // Screen-space sun shafts: resolve the world depth buffer, ray-march the
    // live sun shadow map at half resolution and additively composite the
    // radially-blurred shafts before the viewmodel/HUD. No-op when the
    // setting is off, at night, or if the driver rejected the targets.
    GodRays_Draw(&g->godRays, &g->shadow, g->camera, &g->skyLight,
                 g->shadow.quality, g->set.godRays && shadowOn,
                 0.08f, 400.0f);

    // Viewmodel keeps a fixed FOV. Letting it follow the world ADS zoom
    // (down to 48 degrees for the AKR) magnifies the stock into the camera.
    g->viewCam.fovy = 62.0f;
    if (!scoped) {
        float spreadPx = 6.0f + (w->spreadHip * 900.0f) * (1.0f - g->adsBlend) + (g->moving ? 6.0f : 0.0f);
        UI_DrawCrosshair(spreadPx, g->adsActive, false, g->set.crosshair);

        if (g->viewRTok) {
            float reloadT = 0;
            if (g->reloading) reloadT = ClampF(g->reloadPrevT, 0, 1);
            Vector3 voff = { g->sway.x + g->bob.x, g->sway.y + g->bob.y - g->landDip, g->recoilBack };
            // strafe lag: viewmodel rolls a few degrees opposite to the slide
            float lat = -g->player.velocity.x * cosf(g->yaw) + g->player.velocity.z * sinf(g->yaw);
            float moveRoll = ClampF(lat * 1.15f, -6.0f, 6.0f) * (1.0f - g->adsBlend);
            BeginTextureMode(g->viewRT);
            ClearBackground(BLANK);
            rlSetClipPlanes(0.05, 60.0);
            // first-person legs under the REAL world camera so they line up
            // with the ground and platforms (skipped while scoped)
            BeginMode3D(g->camera);
            Player_DrawLegs(&g->player, g->yaw, g->bobTime, g->moveSpeed,
                            g->player.grounded, g->adsBlend);
            EndMode3D();
            BeginMode3D(g->viewCam);
            // shotAge drives per-shot viewmodel animation (shell ejection,
            // slide/bolt travel, pump and sniper bolt cycle) independently of
            // the fire cooldown, so it keeps ageing past the next shot.
            float shotAge = g->shotTimer >= 0.0f ? g->shotTimer : 999.0f;
            float switchT = ClampF(g->switchTimer / 0.35f, 0.0f, 1.0f);
            if (g->set.viewmodel)
                Weapon_DrawViewmodel(g->curWeapon, voff, g->muzzleTimer, reloadT,
                                     g->reloading && g->reloadEmpty, g->adsBlend,
                                     g->gameTime, g->sprintBlend, moveRoll,
                                     shotAge, switchT,
                                     ClampF(-g->player.eyeOffset / 0.58f, 0.0f, 1.0f));
            EndMode3D();
            EndTextureMode();
            rlSetClipPlanes(0.08, 400.0);
            DrawTexturePro(g->viewRT.texture,
                (Rectangle){ 0, 0, (float)g->viewRT.texture.width, -(float)g->viewRT.texture.height },
                (Rectangle){ 0, 0, (float)GetScreenWidth(), (float)GetScreenHeight() },
                (Vector2){ 0, 0 }, 0, WHITE);
        }
    } else {
        Weapon_DrawScopeOverlay();
    }

    // Blast flash: a short screen-space white-amber wash scaled by distance.
    // It sits after the viewmodel so the whole frame flashes, but before the
    // HUD so vitals and ammo stay readable.
    if (g->set.screenFlash) {
        float flash = 0.0f;
        for (int i = 0; i < MAX_EXPLOSIONS; i++) {
            const Explosion* e = &g->explosions[i];
            if (!e->active || e->age >= 0.18f) continue;
            float d = Vector3Distance(e->origin, g->camera.position);
            float atten = ClampF(1.0f - d / 36.0f, 0.0f, 1.0f);
            float a = 1.0f - e->age / 0.18f;
            a = a * a * atten;
            if (a > flash) flash = a;
        }
        if (flash > 0.002f) {
            int sw = GetScreenWidth(), sh = GetScreenHeight();
            DrawRectangle(0, 0, sw, sh,
                          (Color){ 255, 243, 220, (unsigned char)(flash * 205.0f) });
        }
    }

    UI_DrawDamageVignette(g->damageFlash, g->player.health, g->set.lowHpVignette);
    // subtle vignette (post-3D overlay: cannot affect world rendering)
    if (g->set.vignette) {
        int sw = GetScreenWidth(), sh = GetScreenHeight();
        DrawRectangleGradientH(0, 0, 90, sh, (Color){ 0, 0, 0, 70 }, (Color){ 0, 0, 0, 0 });
        DrawRectangleGradientH(sw - 90, 0, 90, sh, (Color){ 0, 0, 0, 0 }, (Color){ 0, 0, 0, 70 });
        DrawRectangleGradientV(0, 0, sw, 70, (Color){ 0, 0, 0, 50 }, (Color){ 0, 0, 0, 0 });
        DrawRectangleGradientV(0, sh - 90, sw, 90, (Color){ 0, 0, 0, 0 }, (Color){ 0, 0, 0, 60 });
    }

    if (g->set.damageIndicators)
        DamageFX_DrawIndicators(g->dmgInds, MAX_DAMAGE_INDICATORS, &g->player, g->yaw);
    if (g->set.damageNumbers)
        DamageFX_DrawNumbers(g->dmgNums, MAX_DAMAGE_NUMBERS, g->camera);
    if (g->set.hitMarkers)
        Weapon_DrawHitMarker(g->hitMarkerTimer, g->hitMarkerType);
    const char* worldName = g->world.mode == WORLD_CLASSIC ? "CLASSIC"
                          : g->world.mode == WORLD_RANDOM ? "RANDOM 100" : "RANDOM 256";
    UI_DrawHUD(&g->player, w, g->weapons, g->curWeapon, g->reloading,
               g->reloading ? g->reloadPrevT : 0,
               g->reloading && g->reloadEmpty,
               g->kills, g->score, g->gameTime, g->adsBlend, g->net.active,
               worldName, g->set.showFps);
    UI_DrawNetHud(&g->net, g->camera, g->gameTime, g->kills, g->set.killFeed);
    if (g->set.headshotBanner)
        UI_DrawHeadshotBanner(g->headshotBanner, g->headshotStreak, g->headshots);

    if (g->paused) {
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), (Color){ 0, 0, 0, 120 });
        UI_DrawPauseMenu(&g->paused, &g->shouldQuit, g);
        if (!g->paused) SetMasterVolume(g->masterVol);
    }
    EndDrawing();
}

void Game_Unload(Game* g) {
    Ragdoll_Destroy(g->ragdolls);
    g->ragdolls = NULL;
    Phys_Destroy(g->phys);
    g->phys = NULL;
    Net_Shutdown(&g->net);
    Shadow_Unload(&g->shadow);
    GodRays_Unload(&g->godRays);
    FX_UnloadAssets();
    Audio_Unload(&g->audio);
    if (g->viewRTok) { UnloadRenderTexture(g->viewRT); g->viewRTok = false; }
}
