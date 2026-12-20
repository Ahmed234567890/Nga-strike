#include "player/player.h"
#include "core/audio.h"

void Player_Init(Player* p) {
    p->position = (Vector3){ 0, 0, 0 };
    p->velocity = (Vector3){ 0, 0, 0 };
    p->grounded = true;
    p->jumpRequested = false;
    p->health = PLAYER_MAX_HEALTH;
    p->spawnProtect = 0.0f;
    p->speedMul = 1.0f;
    p->sliding = false;
    p->slideTimer = 0.0f;
    p->slideCooldown = 0.0f;
    p->slideDir = (Vector3){ 0, 0, 1 };
    p->eyeOffset = 0.0f;
}

void Player_Respawn(Player* p) {
    p->position = (Vector3){ 0, 0, 0 };
    p->velocity = (Vector3){ 0, 0, 0 };
    p->grounded = true;
    p->jumpRequested = false;
    p->health = PLAYER_MAX_HEALTH;
    p->spawnProtect = 2.0f;
    p->speedMul = 1.0f;
    p->sliding = false;
    p->slideTimer = 0.0f;
    p->slideCooldown = 0.0f;
    p->eyeOffset = 0.0f;
}

void Player_Jump(Player* p) {
    if (!p->grounded) return;
    p->jumpRequested = true;
}

bool Player_TakeDamage(Player* p, float dmg) {
    if (p->spawnProtect > 0.0f) return false;
    if (p->health <= 0.0f) return false;
    p->health -= dmg;
    return true;
}

void Player_Update(Player* p, const Box* boxes, int boxCount, float mapLimit, float yaw,
                   float dt, bool ads, bool sprintWant, bool inputEnabled,
                   Vector2* bobOut, bool* movingOut, float* bobTime, float* speedOut,
                   PhysWorld* phys) {
    if (p->spawnProtect > 0.0f) p->spawnProtect -= dt;

    Vector3 flatForward = { sinf(yaw), 0.0f, cosf(yaw) };
    Vector3 right       = { -cosf(yaw), 0.0f, sinf(yaw) };

    Vector3 wish = { 0 };
    if (inputEnabled) {
        if (IsKeyDown(KEY_W)) wish = Vector3Add(wish, flatForward);
        if (IsKeyDown(KEY_S)) wish = Vector3Subtract(wish, flatForward);
        if (IsKeyDown(KEY_D)) wish = Vector3Add(wish, right);
        if (IsKeyDown(KEY_A)) wish = Vector3Subtract(wish, right);
    }
    bool hasInput = Vector3Length(wish) > 0.001f;
    if (hasInput) wish = Vector3Normalize(wish);

    // --- slide -----------------------------------------------------------
    // Ctrl while moving on the ground drops the camera and locks the travel
    // direction for a short burst. It ends early on jump, ADS, airborne or
    // timeout, then a small cooldown prevents slide-spam.
    if (p->slideCooldown > 0.0f) p->slideCooldown -= dt;
    bool ctrl = inputEnabled &&
        (IsKeyPressed(KEY_LEFT_CONTROL) || IsKeyPressed(KEY_RIGHT_CONTROL));
    if (!p->sliding && ctrl && p->grounded && !ads && p->slideCooldown <= 0.0f) {
        float spd = sqrtf(p->velocity.x * p->velocity.x +
                          p->velocity.z * p->velocity.z);
        if (hasInput || spd > PLAYER_WALK_SPEED * 0.7f) {
            Vector3 dir = hasInput ? wish
                                   : (Vector3){ sinf(yaw), 0.0f, cosf(yaw) };
            p->sliding = true;
            p->slideTimer = PLAYER_SLIDE_TIME;
            p->slideDir = Vector3Normalize(dir);
        }
    }
    if (p->sliding) {
        p->slideTimer -= dt;
        if (p->slideTimer <= 0.0f || !p->grounded || ads) {
            p->sliding = false;
            p->slideCooldown = 0.45f;
        }
    }

    // sprint only pushing forward, grounded, not aiming
    bool sprinting = sprintWant && hasInput && !ads && p->grounded &&
                     Vector3DotProduct(wish, flatForward) > 0.35f;
    if (p->sliding) sprinting = false;
    float maxSpeed = ads ? PLAYER_ADS_SPEED
                         : (sprinting ? PLAYER_SPRINT_SPEED : PLAYER_WALK_SPEED);
    if (p->sliding) {
        // Momentum bleeds off over the slide instead of cutting abruptly.
        float k = ClampF(p->slideTimer / PLAYER_SLIDE_TIME, 0.0f, 1.0f);
        maxSpeed = PLAYER_SLIDE_SPEED * (0.55f + 0.45f * k);
        wish = p->slideDir;
        hasInput = true;
    }
    float mul = (p->speedMul > 0.05f) ? p->speedMul : 1.0f;
    maxSpeed *= mul;

    if (phys) {
        // MuJoCo owns movement and collision. The game may teleport the player
        // (spawn/respawn/net correction); detect a large mismatch and sync.
        Vector3 pf = { 0 }, pv = { 0 };
        bool pg = false;
        bool have = Phys_GetPlayer(phys, 0, &pf, &pv, &pg);
        if (!have || Vector3Distance(pf, p->position) > 1.5f) {
            Phys_TeleportPlayer(phys, 0, p->position, yaw);
            p->velocity = (Vector3){ 0, 0, 0 };
            p->grounded = false;
        }
        if (p->jumpRequested && p->sliding) {
            p->sliding = false;
            p->slideCooldown = 0.35f;
        }
        Phys_SetPlayerInput(phys, 0, wish, maxSpeed, sprinting,
                            p->jumpRequested, inputEnabled);
        Phys_Update(phys, dt);
        if (Phys_GetPlayer(phys, 0, &pf, &pv, &pg)) {
            p->position = pf;
            p->velocity = pv;
            p->grounded = pg;
        }
        p->jumpRequested = false;
    } else {
        // Legacy kinematic controller: acceleration model, AABB sweeps and
        // auto step-up. Kept as the dependency-free fallback.
        if (p->jumpRequested) {
            if (p->grounded) {
                if (p->sliding) {
                    p->sliding = false;
                    p->slideCooldown = 0.35f;
                }
                p->velocity.y = JUMP_SPEED;
                p->grounded = false;
            }
            p->jumpRequested = false;
        }
        // acceleration model: exponential approach to target velocity. Grounded
        // input reaches ~90% speed in ~0.3s; releasing coasts to a stop; in the
        // air velocity is preserved (momentum) with only gentle steering.
        Vector2 vel = { p->velocity.x, p->velocity.z };
        if (p->grounded) {
            float rate = p->sliding ? 2.0f : (hasInput ? 7.5f : 6.0f);
            float f = 1.0f - expf(-rate * dt);
            vel.x += (wish.x * maxSpeed - vel.x) * f;
            vel.y += (wish.z * maxSpeed - vel.y) * f;
        } else if (hasInput) {
            float cur = sqrtf(vel.x*vel.x + vel.y*vel.y);
            if (cur < PLAYER_WALK_SPEED * 0.9f) cur = PLAYER_WALK_SPEED * 0.9f;
            float f = 1.0f - expf(-2.2f * dt);
            vel.x += (wish.x * cur - vel.x) * f;
            vel.y += (wish.z * cur - vel.y) * f;
        }
        p->velocity.x = vel.x;
        p->velocity.z = vel.y;

        Vector3 move = { p->velocity.x * dt, 0.0f, p->velocity.z * dt };

        p->velocity.y += GRAVITY * dt;

        Vector3 half = { PLAYER_RADIUS, PLAYER_EYE_HEIGHT * 0.5f, PLAYER_RADIUS };
        Vector3 center = { p->position.x, p->position.y + half.y, p->position.z };

        // X (with auto step-up on curbs/stairs)
        float nx = center.x + move.x;
        if (!World_MoveCollides((Vector3){ nx, center.y, center.z }, half, boxes, boxCount)) {
            center.x = nx;
        } else if (p->grounded && fabsf(move.x) > 1e-5f &&
                   !World_MoveCollides((Vector3){ nx, center.y + PLAYER_STEP_UP, center.z }, half, boxes, boxCount)) {
            center.x = nx;
            p->position.y += PLAYER_STEP_UP; // ground resolve snaps back down
        } else {
            p->velocity.x = 0;
        }
        // Z (with auto step-up)
        float nz = center.z + move.z;
        if (!World_MoveCollides((Vector3){ center.x, center.y, nz }, half, boxes, boxCount)) {
            center.z = nz;
        } else if (p->grounded && fabsf(move.z) > 1e-5f &&
                   !World_MoveCollides((Vector3){ center.x, center.y + PLAYER_STEP_UP, nz }, half, boxes, boxCount)) {
            center.z = nz;
            p->position.y += PLAYER_STEP_UP;
        } else {
            p->velocity.z = 0;
        }
        p->position.x = center.x;
        p->position.z = center.z;

        p->position.x = ClampF(p->position.x, -mapLimit, mapLimit);
        p->position.z = ClampF(p->position.z, -mapLimit, mapLimit);

        // Y (resolve highest ground, ceilings)
        p->position.y += p->velocity.y * dt;
        center.y = p->position.y + half.y;
        center.x = p->position.x;
        center.z = p->position.z;

        p->grounded = false;
        float bestTop = -1e9f;
        float bestBottom = 1e9f;
        bool hit = false;
        for (int i = 0; i < boxCount; i++) {
            if (AABBvsAABB(center, half, boxes[i].center, boxes[i].halfExtents)) {
                hit = true;
                float top = boxes[i].center.y + boxes[i].halfExtents.y;
                float bot = boxes[i].center.y - boxes[i].halfExtents.y;
                if (p->velocity.y <= 0.05f && top > bestTop) bestTop = top;
                if (p->velocity.y > 0.05f && bot < bestBottom) bestBottom = bot;
            }
        }
        if (hit) {
            if (p->velocity.y <= 0.05f && bestTop > -1e8f) {
                p->position.y = bestTop;
                p->velocity.y = 0;
                p->grounded = true;
            } else if (p->velocity.y > 0.05f && bestBottom < 1e8f) {
                p->position.y = bestBottom - PLAYER_EYE_HEIGHT - 0.001f;
                if (p->position.y < 0) p->position.y = 0;
                p->velocity.y = 0;
            }
        }
        if (p->position.y <= 0.0f) {
            p->position.y = 0;
            p->velocity.y = 0;
            p->grounded = true;
        }
        // keep the eye out of ceilings after a step-up nudge
        if (p->grounded && bestTop > -1e8f && p->position.y > bestTop + 0.01f) {
            p->position.y = bestTop;
        }
    }

    float hSpeed = sqrtf(p->velocity.x * p->velocity.x + p->velocity.z * p->velocity.z);
    bool moving = hSpeed > 0.6f;

    // Slide camera dip: fast down, slightly slower recovery.
    float eyeTarget = p->sliding ? -0.58f : 0.0f;
    p->eyeOffset += (eyeTarget - p->eyeOffset) * (1.0f - expf(-13.0f * dt));

    // head-bob values for viewmodel (phase scales with real speed)
    Vector2 bob = { 0, 0 };
    if (moving && p->grounded && !p->sliding) {
        *bobTime += dt * hSpeed;
        float amp = 0.0055f + 0.0035f * ClampF((hSpeed - PLAYER_WALK_SPEED) / 4.4f, 0.0f, 1.0f);
        bob.x = sinf(*bobTime * 1.0f) * amp;
        bob.y = fabsf(cosf(*bobTime * 1.0f)) * amp * 1.1f;
    } else {
        *bobTime = 0;
    }
    if (bobOut) *bobOut = bob;
    if (movingOut) *movingOut = moving;
    if (speedOut) *speedOut = hSpeed;
}

// World-space AABB for a box authored in an actor's yaw-rotated local frame.
// The center rotates exactly; the half extents grow conservatively so the
// result always contains the rotated part.
static Box PlayerYawBox(Vector3 origin, float yaw, float lx, float ly, float lz,
                        float hx, float hy, float hz) {
    float c = cosf(yaw), s = sinf(yaw);
    float ac = fabsf(c), as = fabsf(s);
    Box b;
    b.center.x = origin.x + lx*c + lz*s;
    b.center.y = origin.y + ly;
    b.center.z = origin.z - lx*s + lz*c;
    b.halfExtents.x = ac*hx + as*hz;
    b.halfExtents.y = hy;
    b.halfExtents.z = as*hx + ac*hz;
    b.color = (Color){ 0, 0, 0, 255 };
    return b;
}

// Split body silhouette: the single 0.72 x 1.9 m column hid lamps behind a
// whole rectangle. Head/torso/legs give a readable human shadow instead.
int Player_GatherShadowBoxes(const Player* p, float yaw, Box* out, int max) {
    if (!p || !out || max <= 0 || p->health <= 0.0f) return 0;
    Vector3 feet = p->position;
    float dip = ClampF(p->eyeOffset, -0.7f, 0.0f) * 0.85f; // slide crouch
    int n = 0;
    if (n < max) out[n++] = PlayerYawBox(feet, yaw, -0.15f, 0.43f, 0.0f, 0.105f, 0.43f, 0.12f);
    if (n < max) out[n++] = PlayerYawBox(feet, yaw,  0.15f, 0.43f, 0.0f, 0.105f, 0.43f, 0.12f);
    if (n < max) out[n++] = PlayerYawBox(feet, yaw,  0.00f, 1.24f + dip, 0.0f, 0.275f, 0.37f, 0.17f);
    if (n < max) out[n++] = PlayerYawBox(feet, yaw,  0.00f, 1.78f + dip, 0.0f, 0.15f, 0.15f, 0.14f);
    return n;
}

// First-person legs. Drawn with the world camera inside the viewmodel
// render target, so they plant on the real ground. Alpha fades when aiming.
void Player_DrawLegs(const Player* p, float yaw, float bobTime, float speed,
                     bool grounded, float adsBlend) {
    if (adsBlend > 0.55f) return;
    unsigned char a = 255;
    if (adsBlend > 0.10f)
        a = (unsigned char)(255.0f - ClampF((adsBlend - 0.10f) / 0.45f, 0.0f, 1.0f) * 235.0f);
    if (a < 24) return;

    Color pants    = (Color){ 58, 62, 74, a };
    Color pantsDk  = (Color){ 41, 44, 53, a };
    Color boot     = (Color){ 36, 31, 27, a };
    Color sole     = (Color){ 20, 19, 18, a };
    Color knee     = (Color){ 31, 33, 40, a };
    Color strap    = (Color){ 28, 30, 36, a };

    float hs = speed;
    float amp = grounded ? ClampF(0.14f + hs * 0.048f, 0.10f, 0.78f) : 0.0f;
    float swingScale = grounded ? ClampF(hs / PLAYER_WALK_SPEED, 0.0f, 1.55f) : 0.0f;
    float slide = ClampF(-p->eyeOffset / 0.58f, 0.0f, 1.0f);

    rlPushMatrix();
    rlTranslatef(p->position.x, p->position.y, p->position.z);
    rlRotatef(yaw * RAD2DEG, 0, 1, 0);
    for (int leg = 0; leg < 2; leg++) {
        float sideX = (leg == 0) ? -0.16f : 0.16f;
        float swing;
        if (!grounded) {
            swing = (leg == 0) ? -0.42f : 0.30f; // tucked in the air
        } else {
            swing = sinf(bobTime + (leg == 0 ? PI : 0.0f)) * amp * swingScale;
        }
        if (slide > 0.01f) {
            // Slide: hips drop, lead leg shoots forward, trailing leg tucks.
            float pose = (leg == 0) ? -1.15f : 0.55f;
            swing = swing * (1.0f - slide) + pose * slide;
        }
        rlPushMatrix();
        rlTranslatef(sideX, 0.94f - 0.32f * slide, 0.0f); // hip joint
        rlRotatef(swing * RAD2DEG, 1, 0, 0);
        // hip/pelvis mass + thigh
        DrawCubeV((Vector3){ 0, -0.02f, 0 }, (Vector3){ 0.225f, 0.14f, 0.24f }, strap);
        DrawCubeV((Vector3){ 0, -0.24f, 0.015f }, (Vector3){ 0.195f, 0.44f, 0.215f }, pants);
        rlTranslatef(0, -0.48f, 0);
        rlRotatef(-swing * 1.30f * RAD2DEG, 1, 0, 0); // shin stays near vertical
        // knee pad + shin
        DrawCubeV((Vector3){ 0, 0.015f, 0.075f }, (Vector3){ 0.175f, 0.165f, 0.15f }, knee);
        DrawCubeV((Vector3){ 0, -0.19f, -0.015f }, (Vector3){ 0.175f, 0.38f, 0.195f }, pantsDk);
        // boot + sole
        DrawCubeV((Vector3){ 0, -0.385f, 0.055f }, (Vector3){ 0.19f, 0.15f, 0.30f }, boot);
        DrawCubeV((Vector3){ 0, -0.462f, 0.06f }, (Vector3){ 0.205f, 0.05f, 0.325f }, sole);
        rlPopMatrix();
    }
    rlPopMatrix();
}
