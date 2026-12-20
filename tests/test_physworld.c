#include "physics/physworld.h"
#include "world/world.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", (msg)); failures++; } \
    else { printf("ok: %s\n", (msg)); } \
} while (0)

#ifdef NGA_WITH_MUJOCO
static void step(PhysWorld* pw, int frames) {
    for (int i = 0; i < frames; i++) Phys_Update(pw, 1.0f / 60.0f);
}
#endif

int main(void) {
    static WorldMap map;
    memset(&map, 0, sizeof(map));
    map.mode = WORLD_CLASSIC;
    map.seed = 1;
    map.limit = 48.0f;
    map.groundSize = 200.0f;

    printf("== physworld (%s) ==\n",
#ifdef NGA_WITH_MUJOCO
           "MuJoCo"
#else
           "stub"
#endif
    );

#ifdef NGA_WITH_MUJOCO
    PhysWorld* pw = Phys_Create(&map, 1, 0);
    CHECK(pw != NULL, "create live model");
    if (!pw) return 1;
    CHECK(Phys_Available(pw), "available");

    Vector3 feet = { 0 }, vel = { 0 };
    bool grounded = false;

    Phys_TeleportPlayer(pw, 0, (Vector3){ 0, 2, 0 }, 0);
    step(pw, 90);
    CHECK(Phys_GetPlayer(pw, 0, &feet, &vel, &grounded), "read player state");
    CHECK(fabsf(feet.y) < 0.15f, "falls to the ground plane");
    CHECK(grounded, "grounded after settling");
    CHECK(fabsf(feet.x) < 0.05f && fabsf(feet.z) < 0.05f, "no lateral drift");

    // Dynamic props: free rigid bodies that can be shoved, read back and
    // parked. Tested on the empty map before walls are added.
    int propN = Phys_PropCount(pw);
    CHECK(propN > 0, "map produced dynamic props");
    if (propN > 0) {
        Vector3 pp = { 0 }, pv = { 0 };
        Quaternion pr = { 0 };
        CHECK(Phys_GetProp(pw, 0, &pp, &pr, &pv), "read prop pose");
        step(pw, 60);
        CHECK(Phys_GetProp(pw, 0, &pp, &pr, &pv), "read settled prop pose");
        CHECK(pp.y > 0.30f && pp.y < 0.80f, "prop rests on the ground");
        Vector3 p0 = pp;
        Phys_ApplyPropImpulse(pw, 0, (Vector3){ 80, 25, 0 }, pp);
        step(pw, 30);
        CHECK(Phys_GetProp(pw, 0, &pp, &pr, &pv), "read pushed prop pose");
        CHECK(Vector3Distance(p0, pp) > 0.15f, "impulse moved the prop");
        Phys_ParkProp(pw, 0);
        CHECK(!Phys_GetProp(pw, 0, &pp, &pr, &pv), "parked prop is inactive");
        Phys_SetPropPose(pw, 0, p0, QuaternionIdentity());
        CHECK(Phys_GetProp(pw, 0, &pp, &pr, &pv), "prop restored at a pose");
        CHECK(Vector3Distance(p0, pp) < 0.05f, "restored pose matches");
    }

    // Wall: the capsule must stop before the box instead of tunnelling.
    map.boxes[0] = (Box){
        .center = { 3.0f, 1.5f, 0.0f },
        .halfExtents = { 0.25f, 1.5f, 2.0f },
        .color = WHITE,
    };
    // Low curb on +Z: the capsule must climb it (or the game needs a step
    // assist) instead of sticking at the front face.
    map.boxes[1] = (Box){
        .center = { 0.0f, 0.09f, 2.0f },
        .halfExtents = { 2.0f, 0.09f, 0.5f },
        .color = WHITE,
    };
    map.boxCount = 2;
    pw = Phys_Rebuild(pw, &map);
    CHECK(pw != NULL, "rebuild with wall and curb");
    if (!pw) return 1;

    Phys_TeleportPlayer(pw, 0, (Vector3){ 0, 0, 0 }, 0);
    step(pw, 30);
    Phys_SetPlayerInput(pw, 0, (Vector3){ 1, 0, 0 }, 8.0f,
                        false, false, true);
    step(pw, 120);
    CHECK(Phys_GetPlayer(pw, 0, &feet, &vel, &grounded), "read after wall move");
    CHECK(feet.x > 0.5f, "capsule moved toward the wall");
    CHECK(feet.x < 2.8f, "wall stops the capsule");

    // Curb: approach +Z at walking speed, then check the capsule is standing
    // on top while it crosses, and back on the ground after the far edge.
    Phys_TeleportPlayer(pw, 0, (Vector3){ 0, 0, 0 }, 0);
    step(pw, 30);
    Phys_SetPlayerInput(pw, 0, (Vector3){ 0, 0, 1 }, 8.0f,
                        false, false, true);
    step(pw, 25);
    CHECK(Phys_GetPlayer(pw, 0, &feet, &vel, &grounded), "read on curb");
    CHECK(feet.z > 1.4f, "capsule reached the curb");
    CHECK(feet.y > 0.10f, "capsule climbed the curb");
    step(pw, 90);
    CHECK(Phys_GetPlayer(pw, 0, &feet, &vel, &grounded), "read past curb");
    CHECK(feet.z > 3.5f, "capsule crossed the curb");
    CHECK(feet.y < 0.12f, "capsule came back down");

    // Jump from a settled stance.
    Phys_TeleportPlayer(pw, 0, (Vector3){ 0, 0, 0 }, 0);
    step(pw, 30);
    CHECK(Phys_GetPlayer(pw, 0, &feet, &vel, &grounded), "read before jump");
    float baseY = feet.y;
    Phys_SetPlayerInput(pw, 0, (Vector3){ 0, 0, 0 }, 0.0f,
                        false, true, true);
    step(pw, 20);
    CHECK(Phys_GetPlayer(pw, 0, &feet, &vel, &grounded), "read mid-jump");
    CHECK(feet.y > baseY + 0.5f, "jump raises the capsule");
    step(pw, 150);
    CHECK(Phys_GetPlayer(pw, 0, &feet, &vel, &grounded), "read after landing");
    CHECK(grounded, "lands and is grounded again");
    CHECK(fabsf(feet.y) < 0.2f, "lands back on the ground");

    // Raycast against the live capsule (projectile path).
    Ray ray = { { 0, 1.0f, -3.0f }, { 0, 0, 1 } };
    int slot = -1;
    Vector3 hp = { 0 }, hn = { 0 };
    float dist = Phys_RaycastPlayers(pw, ray, 10.0f, &slot, &hp, &hn);
    CHECK(dist > 0.0f, "ray hits the player capsule");
    CHECK(slot == 0, "ray reports player slot 0");
    CHECK(hp.z < -0.2f, "hit point is on the near capsule surface");

    Phys_Destroy(pw);
#else
    PhysWorld* pw = Phys_Create(&map, 1, 0);
    CHECK(pw == NULL, "stub create returns NULL");
    CHECK(!Phys_Available(pw), "stub reports unavailable");
    Phys_TeleportPlayer(pw, 0, (Vector3){ 0, 0, 0 }, 0);
    Phys_SetPlayerInput(pw, 0, (Vector3){ 1, 0, 0 }, 8.0f,
                        false, false, true);
    Phys_Update(pw, 1.0f / 60.0f);
    CHECK(!Phys_GetPlayer(pw, 0, NULL, NULL, NULL), "stub get returns false");
    CHECK(Phys_RaycastPlayers(pw, (Ray){ { 0 }, { 0, 0, 1 } }, 10.0f,
                              NULL, NULL, NULL) < 0.0f,
          "stub raycast returns -1");
    CHECK(Phys_PropCount(pw) == 0, "stub reports no props");
    CHECK(!Phys_GetProp(pw, 0, NULL, NULL, NULL), "stub prop get returns false");
    Phys_ApplyPropImpulse(pw, 0, (Vector3){ 1, 0, 0 }, (Vector3){ 0 });
    Phys_ParkProp(pw, 0);
    Phys_SetPropPose(pw, 0, (Vector3){ 0 }, (Quaternion){ 0 });
    Phys_Destroy(pw);
#endif

    if (failures) {
        printf("physworld: %d failure(s)\n", failures);
        return 1;
    }
    printf("physworld: all checks passed\n");
    return 0;
}
