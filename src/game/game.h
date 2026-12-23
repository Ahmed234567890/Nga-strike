#ifndef GAME_H
#define GAME_H

#include "common.h"
#include "core/audio.h"
#include "world/world.h"
#include "world/daynight.h"
#include "render/shadows.h"
#include "render/godrays.h"
#include "core/settings.h"
#include "net/net.h"
#include "physics/ragdoll.h"
#include "physics/physworld.h"

typedef struct {
    Player player;
    Weapon weapons[WEAPON_COUNT];
    int curWeapon;
    WorldMap world;
    WorldMode nextWorldMode;   // menu selection; only NEW MAP applies it
    uint32_t worldEpoch;
    Enemy enemies[MAX_ENEMIES];
    Barrel barrels[MAX_BARRELS];
    Prop props[MAX_PROPS];
    Pickup pickups[MAX_PICKUPS];
    DamageIndicator dmgInds[MAX_DAMAGE_INDICATORS];
    DamageNumber dmgNums[MAX_DAMAGE_NUMBERS];
    Particle particles[MAX_PARTICLES];
    Explosion explosions[MAX_EXPLOSIONS];
    Tracer tracers[MAX_TRACERS];
    Projectile projectiles[MAX_PROJECTILES];
    Decal decals[MAX_DECALS];
    int decalCursor;
    Audio audio;
    ShadowMap shadow;
    GodRays godRays;
    Camera3D camera;
    Camera3D viewCam;
    RenderTexture2D viewRT;
    bool viewRTok;
    float yaw, pitch;
    bool mousePrimed;    // first delta after cursor lock is ignored
    float adsBlend;
    bool adsActive;
    bool adsToggleOn;    // ADS toggle mode state
    bool sprintToggleOn; // sprint toggle mode state
    Vector2 sway;
    Vector2 bob;
    float bobTime;
    float footTimer;
    bool moving;
    float moveSpeed;     // horizontal speed (m/s) reported by Player_Update
    float sprintBlend;   // 0..1 sprint carry blend (fov kick, viewmodel pose)
    float recoilBack;
    float fireCd;
    float shotTimer;     // seconds since the last shot (large when idle)
    float muzzleTimer;
    bool reloading;
    float reloadTimer;
    float reloadTotal;
    float reloadPrevT;
    bool reloadPlayedInsert;
    bool reloadPlayedCharge;
    bool reloadEmpty;
    float switchTimer;
    Vector3 lastHitPos;
    float lastHitTimer;
    float damageFlash;
    float hitMarkerTimer;
    int hitMarkerType;
    float headshotBanner;
    int headshotStreak;
    float headshotStreakTimer;
    float trauma; // camera shake
    float dustTimer;
    bool paused;
    bool shouldQuit;
    int kills;
    int score;
    int shots;
    int hits;
    int headshots;
    int helmetPops;
    float gameTime;
    float sens;
    float masterVol;
    Settings set;
    DayNight dayNight;            // sun position / cycle clock
    DayNightLighting skyLight;    // evaluated once per frame for draw + lamps
    float landDip;   // viewmodel dip on landing
    // v3.1: static lamp positions cached at bake time (dynamic actor shadows
    // re-select the two nearest of these every frame) + explosion blast light
    Vector3 lampPos[SHADOW_MAX_MAP_LIGHTS];
    int lampCount;
    float boomTimer;
    Vector3 boomPos;
    // Runtime cheats. Solo only: Game_Update clears them as soon as a net
    // session is active. They are never written to nga.cfg.
    bool cheatFly;
    bool cheatOneHit;
    bool cheatGod;
    bool cheatInfAmmo;
    bool cheatSuperSpeed;
    bool cheatNoRecoil;
    // LAN multiplayer state (see net.h): NET_OFF keeps the whole game exactly
    // as single-player
    NetState net;
    // Optional MuJoCo ragdolls. NULL in the dependency-free build (stubs) or
    // when the model fails to load; every call site treats that as "off".
    RagdollWorld* ragdolls;
    // Live character physics (MuJoCo build only). NULL means Player_Update
    // falls back to the legacy kinematic controller.
    PhysWorld* phys;
} Game;

// initialSettings may be NULL to load nga.cfg inside Game_Init. main() loads
// the file first so command-line world/seed overrides are applied before the
// startup map is generated.
void Game_Init(Game* g, const Settings* initialSettings);
void Game_Update(Game* g, float dt);
void Game_Draw(Game* g);
void Game_Unload(Game* g);

// Toggle the AI bots at runtime: off despawns every enemy and stops spawns,
// on brings them back on staggered respawn timers.
void Game_SetAIActive(Game* g, bool active);
// Change the active bot cap (2..MAX_ENEMIES). Host/single-player only.
void Game_SetBotCount(Game* g, int count);
// Re-apply settings that live in the renderer: world grade, lamp shadows and
// fog density. Safe to call while the pause menu is open.
void Game_ApplyRenderSettings(Game* g);
// Push the audio toggles / SFX gain from Settings into the mixer.
void Game_ApplyAudioSettings(Game* g);

// Rebuild the arena and reset the round. Used by NEW MAP (host/single-player)
// and by clients when the host's map epoch changes.
void Game_NewMap(Game* g, WorldMode mode, uint32_t seed);
void Game_ApplyRemoteWorld(Game* g, int mode, uint32_t seed, uint32_t epoch,
                           uint64_t expectedHash);

// ---- Cheats (single-player only) ------------------------------------------
// The pause menu's cheat page calls these so toggling fly can sync the MuJoCo
// body before/after the free-flight controller runs.
void Game_SetCheatFly(Game* g, bool on);
void Game_CheatReset(Game* g);
void Game_CheatHeal(Game* g);
void Game_CheatKillAll(Game* g);

#endif
