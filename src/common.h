#ifndef COMMON_H
#define COMMON_H

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stdbool.h>

// ---- Config ----
#define SCREEN_WIDTH         1280
#define SCREEN_HEIGHT        720
#define GROUND_SIZE          200.0f
#define MAP_LIMIT            48.0f
#define MOVE_SPEED           8.0f
#define MOUSE_SENS           0.003f
#define PLAYER_EYE_HEIGHT    2.0f
#define PLAYER_RADIUS        0.4f
#define PLAYER_MAX_HEALTH    100.0f
#define GRAVITY             -25.0f
#define JUMP_SPEED           9.0f
#define MUZZLE_FLASH_TIME    0.05f
#define ENEMY_MAX_HEALTH     100.0f
#define ENEMY_SPEED          2.8f
#define ENEMY_SHOOT_RANGE    20.0f
#define ENEMY_SHOOT_CD       1.35f
#define ENEMY_SHOOT_DMG      4.0f
#define ENEMY_AIM_TIME       0.6f
#define ENEMY_RESPAWN        4.0f
#define ENEMY_MELEE_RANGE    2.3f
#define ENEMY_MELEE_DMG      12.0f
#define ENEMY_MELEE_CD       1.0f
#define HITMARKER_TIME       0.32f
#define WEAPON_COUNT         4
#define MAX_ENEMIES          6

#define MAX_PICKUPS          20
#define MAX_DAMAGE_INDICATORS 8
#define MAX_DAMAGE_NUMBERS    16
#define MAX_PARTICLES         256
#define MAX_TRACERS           32
#define MAX_DECALS            64
#define MAX_EXPLOSIONS        6
#define EXPLOSION_FIRE_PUFFS  10
#define EXPLOSION_SMOKE_PUFFS 18
#define EXPLOSION_DUST_PUFFS  12
#define EXPLOSION_DEBRIS      18
#define EXPLOSION_SPARKS      36
#define EXPLOSION_ATLAS_FRAMES 64
#define EXPLOSION_ATLAS_COLS   8
#define EXPLOSION_ATLAS_ROWS   8
#define EXPLOSION_FLAME_FRAMES 60
#define BOOM_LIGHT_TIME       0.85f
#define PICKUP_RESPAWN_TIME   15.0f
#define PICKUP_HEALTH_AMOUNT  35.0f
#define PICKUP_AMMO_AMOUNT    45
#define PICKUP_RADIUS         1.4f
#define DAMAGE_INDICATOR_TIME 1.1f
#define DAMAGE_NUMBER_TIME    0.9f
#define MAX_BARRELS           6
#define BARREL_RADIUS         0.55f
#define BARREL_HEALTH         60.0f
#define BARREL_DAMAGE         170.0f
#define BARREL_BLAST          8.0f
#define BARREL_RESPAWN_TIME   18.0f
#define MAX_PROPS             8
#define PROP_HALF             0.50f
#define PROP_HEALTH           80.0f
#define PROP_RESPAWN_TIME     22.0f
#define PROP_BLAST_RADIUS     6.5f

typedef struct {
    Vector3 position;   // feet
    Vector3 velocity;
    bool    grounded;
    bool    jumpRequested; // edge-triggered, consumed by Player_Update
    float   health;
    float   spawnProtect; // seconds of damage immunity after (re)spawn
    float   speedMul;     // cheat/runtime move multiplier (1.0 = normal)
    // Slide: a short low-camera burst started with Ctrl while moving on the
    // ground. eyeOffset is fed to PlayerEyePos and the shadow silhouette.
    bool    sliding;
    float   slideTimer;
    float   slideCooldown;
    Vector3 slideDir;
    float   eyeOffset;
} Player;

typedef struct {
    Vector3 center;
    Vector3 halfExtents;
    Color   color;
} Box;

typedef struct {
    const char* name;
    int   magSize;
    int   ammoInMag;
    int   ammoReserve;
    int   reserveMax;
    float fireRate;
    float reloadTime;
    float bodyDamage;
    float headDamage;
    float recoilPitch;
    float recoilYaw;
    float recoilBack;
    float adsFov;
    float adsSens;
    float spreadHip;   // radians-ish cone
    float spreadAds;
    float range;
    bool  autoFire;
    bool  hasScope;
} Weapon;

typedef enum { PICKUP_AMMO, PICKUP_HEALTH } PickupType;

typedef struct {
    Vector3    position;
    PickupType type;
    bool       active;
    float      respawnTimer;
    float      bobTimer;
} Pickup;

typedef struct {
    Vector3 attackerPos;
    float   timer;
} DamageIndicator;

typedef struct {
    Vector3 position;
    float   damage;
    float   timer;
    int     type; // 0 body, 1 head, 2 kill
} DamageNumber;

typedef enum {
    E_PATROL = 0,
    E_CHASE  = 1,
    E_STRAFE = 2,
    E_COVER  = 3,
    E_FLEE   = 4,
} EnemyState;

typedef enum {
    ROLE_ASSAULT = 0,
    ROLE_MARKSMAN = 1,
    ROLE_RUSHER = 2,
} EnemyRole;

// Visible AI weapon models. Role decides the default, but every bot gets its
// own magazine/reload state so all of them animate reloads individually.
typedef enum {
    ENEMY_GUN_RIFLE = 0,
    ENEMY_GUN_SMG = 1,
    ENEMY_GUN_SNIPER = 2,
} EnemyGun;

typedef enum {
    HIT_MISS = -1,
    HIT_TORSO = 0,
    HIT_HEAD = 1,
    HIT_LEG = 2,
    HIT_HELMET = 3,
} HitZone;

#define ENEMY_NAV_POINTS 96

typedef struct {
    Vector3 position;   // center (y ~= 0.9)
    Vector3 spawnPoint;
    Vector3 homePos;
    Vector3 coverPos;
    bool    hasCoverPos;
    float   health;
    float   maxHealth;
    float   hurtTimer;
    float   flinchTimer;
    float   shootTimer;
    float   muzzleFlash;
    float   aimTimer;
    float   aimBlend;      // 0 = rifle at low ready, 1 = shouldered
    float   windupTimer;   // melee windup telegraph
    float   respawnTimer;
    float   deathTimer;    // corpse visible timer
    bool    alive;
    bool    hasHelmet;
    bool    elite;
    float   facing;        // yaw radians
    // AI
    EnemyState state;
    EnemyRole role;
    float   strafeDir;    // -1 / +1
    float   strafeTimer;
    int     burstLeft;
    float   burstTimer;
    float   meleeCd;
    float   alertTimer;   // >0 means player known
    float   visibleTimer; // continuous LOS time (reaction)
    float   walkPhase;
    float   speedMul;
    float   dmgMul;
    float   accMul;
    float   dodgeTimer;
    float   unstickTimer;
    Vector3 lastPos;
    float   stuckTimer;
    // Coarse A* fallback: only used after local steering fails repeatedly.
    Vector3 navPath[ENEMY_NAV_POINTS];
    int     navCount;
    int     navIndex;
    bool    navActive;
    Vector3 navGoal;
    float   navRepathTimer;
    float   stuckLogTimer;
    Vector3 lastSeenPos;   // where the player was last spotted (AI v2)
    float   suppressTimer; // suppression-fire cooldown (AI v2)
    int     seed;
    // Weapon / reload animation state. Clients mirror these from snapshots.
    int     gun;
    int     magAmmo;
    int     magSize;
    bool    reloading;
    float   reloadTimer;
    float   reloadTotal;
    float   reloadPhase;   // 0..1 visual phase (also sent to clients)
    float   gunKick;       // short recoil kick used by the draw code
} Enemy;

typedef struct {
    Vector3 position;   // feet center
    float   radius;
    float   health;
    bool    alive;
    float   respawnTimer;
    float   flash;
} Barrel;

// Destructible wooden crate. In the MuJoCo build the transform is simulated by
// a free rigid body (physId >= 0); otherwise the crate is static but still
// shatters from bullets and blasts.
typedef struct {
    Vector3    position;
    Vector3    home;
    Quaternion rotation;
    Vector3    half;
    Vector3    velocity;
    float      health;
    float      maxHealth;
    bool       alive;
    float      respawnTimer;
    float      flash;
    bool       explosive;   // red hazard crate: detonates when destroyed
    int        physId;
} Prop;

typedef struct {
    Vector3 position;
    Vector3 velocity;
    float   life;
    float   maxLife;
    float   size0;
    float   size1;
    Color   color;
    float   gravity;
    float   drag;
} Particle;

// ---- Explosion effects ----------------------------------------------------
// A barrel blast is more than a stack of coloured spheres: a rolling fireball,
// buoyant smoke, a ground shockwave, metal chunks and embers each follow their
// own motion. The fireball itself is a flipbook from a CC0 texture atlas; the
// puffs, debris and sparks are simulated in world space so the result still
// reads as 3D while the camera moves.

typedef struct {
    Vector3 position;
    Vector3 velocity;
    float   age;        // counts up from spawn, including the delay
    float   life;       // active duration after `delay`
    float   delay;      // stagger for smoke/dust
    float   size0;
    float   size1;
    float   rot;        // radians
    float   spin;
    float   drag;
    float   gravity;    // positive = buoyant smoke, negative = falling dust
    float   alpha;      // peak opacity
    int     frame;      // first atlas frame
    int     frameCount; // 1 = static sprite
    float   fps;        // frame advance for animated puffs
    Color   tint;
    bool    additive;
} ExplosionPuff;

typedef struct {
    Vector3 position;
    Vector3 velocity;
    float   age;
    float   life;
    float   size;
    float   rx, ry, rz;
    float   spinX, spinY, spinZ;
    float   hot;        // 1 = still glowing, fades to cold metal
    Color   color;
} ExplosionDebris;

typedef struct {
    Vector3 position;
    Vector3 velocity;
    float   age;
    float   life;
    float   size;
    Color   color;
} ExplosionSpark;

typedef struct {
    bool    active;
    Vector3 origin;
    float   age;
    float   life;
    float   power;
    float   seed;
    ExplosionPuff   fire[EXPLOSION_FIRE_PUFFS];
    ExplosionPuff   smoke[EXPLOSION_SMOKE_PUFFS];
    ExplosionPuff   dust[EXPLOSION_DUST_PUFFS];
    ExplosionDebris debris[EXPLOSION_DEBRIS];
    ExplosionSpark  sparks[EXPLOSION_SPARKS];
} Explosion;

typedef struct {
    Vector3 start;
    Vector3 end;
    float   timer;
    float   maxTime;
    Color   color;
} Tracer;

#define MAX_PROJECTILES 64
typedef struct {
    bool    active;
    Vector3 position;
    Vector3 prevPosition;
    Vector3 origin;
    Vector3 velocity;
    float   damage;
    float   headDamage;
    float   life;
    float   distance;
    int     weapon;
} Projectile;

typedef struct {
    Vector3 position;
    float   timer;
    float   maxTime;
    float   size;
    Color   color;
} Decal;

// ---- Utils ----
static inline float RandomFloat(void) {
    return (float)GetRandomValue(0, 1000000) / 1000000.0f;
}

static inline float RandRange(float a, float b) {
    return a + (b - a) * RandomFloat();
}

static inline float ClampF(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

// Blocky straight limb from a to b (forearms, arms). Used by the player
// viewmodel and the enemy soldiers so big obvious hands/arms read on screen.
static inline void DrawLimbBlocky(Vector3 a, Vector3 b, float th, Color col) {
    Vector3 d = Vector3Subtract(b, a);
    float len = Vector3Length(d);
    if (len < 0.02f) return;
    float yaw   = atan2f(d.x, d.z) * RAD2DEG;
    float pitch = -asinf(ClampF(d.y / len, -1.0f, 1.0f)) * RAD2DEG;
    rlPushMatrix();
    rlTranslatef(a.x, a.y, a.z);
    rlRotatef(yaw, 0, 1, 0);
    rlRotatef(pitch, 1, 0, 0);
    DrawCubeV((Vector3){ 0, 0, len * 0.5f }, (Vector3){ th, th, len }, col);
    rlPopMatrix();
}

static inline bool AABBvsAABB(Vector3 aPos, Vector3 aHalf, Vector3 bPos, Vector3 bHalf) {
    return (fabsf(aPos.x - bPos.x) < aHalf.x + bHalf.x) &&
           (fabsf(aPos.y - bPos.y) < aHalf.y + bHalf.y) &&
           (fabsf(aPos.z - bPos.z) < aHalf.z + bHalf.z);
}

static inline Vector2 WorldToScreen(Vector3 worldPos, Camera3D cam, bool* visible) {
    Vector3 forward = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 right   = Vector3Normalize(Vector3CrossProduct(forward, cam.up));
    Vector3 up      = Vector3CrossProduct(right, forward);

    Vector3 toPoint = Vector3Subtract(worldPos, cam.position);

    float z = Vector3DotProduct(toPoint, forward);
    if (z <= 0.05f) {
        *visible = false;
        return (Vector2){ 0, 0 };
    }

    float x = Vector3DotProduct(toPoint, right);
    float y = Vector3DotProduct(toPoint, up);

    float fovRad = cam.fovy * DEG2RAD;
    float f = ((float)GetScreenHeight()) / (2.0f * tanf(fovRad * 0.5f));

    *visible = true;
    return (Vector2){
        (float)GetScreenWidth()  * 0.5f + (x / z) * f,
        (float)GetScreenHeight() * 0.5f - (y / z) * f
    };
}

static inline Vector3 EnemyBodyCenter(const Enemy* e) { return e->position; }
static inline Vector3 EnemyEyePos(const Enemy* e) {
    return (Vector3){ e->position.x, e->position.y + 0.55f, e->position.z };
}
static inline Vector3 PlayerEyePos(const Player* p) {
    return (Vector3){ p->position.x,
                      p->position.y + PLAYER_EYE_HEIGHT + p->eyeOffset,
                      p->position.z };
}

#endif // COMMON_H
