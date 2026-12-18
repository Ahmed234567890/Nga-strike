#include "physics/ragdoll.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// Regression test for the cosmetic ragdoll layer.
//
// Built twice:
//   ninja tests/test_ragdoll      - no-op stubs, checks the safe NULL API
//   ninja tests/test_ragdoll_mj   - -DNGA_WITH_MUJOCO, checks real physics
//
// The MuJoCo variant uses a small synthetic map (ground + one wall) so the
// test does not depend on world generation.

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

static void TestNullSafety(void) {
    RagdollWorld* rw = Ragdoll_Create(NULL, 2);
    CHECK(rw == NULL, "create(NULL) must return NULL");

    Ragdoll_Destroy(NULL);
    Ragdoll_Clear(NULL);
    Ragdoll_Update(NULL, 0.016f);
    Ragdoll_Draw(NULL, true, 0.0f);

    RagdollStyle style = {
        .body = (Color){ 50, 80, 140, 255 },
        .pants = (Color){ 35, 40, 50, 255 },
        .skin = (Color){ 210, 165, 125, 255 },
        .dark = (Color){ 18, 20, 26, 255 },
        .helmet = (Color){ 60, 62, 60, 255 },
        .hasHelmet = true,
    };
    int slot = Ragdoll_Spawn(NULL, (Vector3){ 0, 0, 0 }, 0.0f,
                             (Vector3){ 0, 1, 0 }, (Vector3){ 1, 0, 0 },
                             10.0f, &style, 1u);
    CHECK(slot == -1, "spawn(NULL) must return -1");
    CHECK(Ragdoll_ActiveCount(NULL) == 0, "active count(NULL) must be 0");

    Vector3 p = { 0, 0, 0 };
    CHECK(!Ragdoll_DebugPelvis(NULL, 0, &p), "debug pelvis(NULL) must fail");
    Box boxes[8];
    CHECK(Ragdoll_GatherShadowBoxes(NULL, 0, boxes, 8) == 0,
          "shadow boxes(NULL) must return 0");

    Ray miss = { { 0, 0, 0 }, { 0, 1, 0 } };
    CHECK(Ragdoll_Raycast(NULL, miss, 10.0f, NULL, NULL, NULL, NULL) < 0.0f,
          "raycast(NULL) must miss");
    CHECK(!Ragdoll_ApplyImpulse(NULL, 0, (Vector3){ 0, 1, 0 },
                                (Vector3){ 0, 0, 1 }, 10.0f),
          "impulse(NULL) must fail");

    RagdollWorld* rebuilt = Ragdoll_Rebuild(NULL, NULL);
    CHECK(rebuilt == NULL, "rebuild(NULL) must stay NULL");
    Ragdoll_Destroy(rebuilt);
}

#ifdef NGA_WITH_MUJOCO

static WorldMap MakeTestMap(void) {
    WorldMap m;
    memset(&m, 0, sizeof(m));
    m.limit = 48.0f;
    m.boxCount = 3;

    m.boxes[0].center = (Vector3){ 0.0f, -0.5f, 0.0f };
    m.boxes[0].halfExtents = (Vector3){ 40.0f, 0.5f, 40.0f };
    m.boxes[1].center = (Vector3){ 4.0f, 1.5f, 0.0f };
    m.boxes[1].halfExtents = (Vector3){ 0.5f, 1.5f, 6.0f };
    // Degenerate box: the generator must skip it without failing the model.
    m.boxes[2].center = (Vector3){ -3.0f, 0.0f, -3.0f };
    m.boxes[2].halfExtents = (Vector3){ 0.0f, 0.0f, 0.0f };
    return m;
}

static bool Finite(Vector3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static void StepFor(RagdollWorld* rw, float seconds, float dt) {
    int n = (int)(seconds / dt) + 1;
    for (int i = 0; i < n; i++) Ragdoll_Update(rw, dt);
}

static void TestPhysics(void) {
    WorldMap map = MakeTestMap();
    RagdollWorld* rw = Ragdoll_Create(&map, 2);
    CHECK(rw != NULL, "MuJoCo world must load");
    if (!rw) return;

    CHECK(Ragdoll_ActiveCount(rw) == 0, "new world must start empty");

    RagdollStyle style = {
        .body = (Color){ 50, 80, 140, 255 },
        .pants = (Color){ 35, 40, 50, 255 },
        .skin = (Color){ 210, 165, 125, 255 },
        .dark = (Color){ 18, 20, 26, 255 },
        .helmet = (Color){ 60, 62, 60, 255 },
        .hasHelmet = true,
    };

    int s0 = Ragdoll_Spawn(rw, (Vector3){ 0.0f, 0.0f, 0.0f }, 0.0f,
                           (Vector3){ 0.0f, 1.2f, 0.0f },
                           (Vector3){ 1.0f, 0.2f, 0.0f }, 60.0f, &style, 123u);
    CHECK(s0 >= 0, "first spawn must succeed, got %d", s0);
    CHECK(Ragdoll_ActiveCount(rw) == 1, "one active ragdoll expected");

    Vector3 pelvis = { 0, 0, 0 };
    CHECK(Ragdoll_DebugPelvis(rw, s0, &pelvis), "spawned slot must be readable");
    CHECK(Finite(pelvis), "spawn pelvis must be finite");
    CHECK(fabsf(pelvis.y - 1.0f) < 0.35f, "spawn pelvis y %.3f not near 1.0",
          pelvis.y);

    // Let the body fall and settle. 3 s is plenty for a 2 m drop.
    StepFor(rw, 3.0f, 1.0f / 120.0f);
    CHECK(Ragdoll_DebugPelvis(rw, s0, &pelvis), "slot must still be active");
    CHECK(Finite(pelvis), "settled pelvis must be finite");
    CHECK(pelvis.y > -0.05f && pelvis.y < 2.0f,
          "pelvis y %.3f out of ground range", pelvis.y);
    CHECK(fabsf(pelvis.x) < 20.0f && fabsf(pelvis.z) < 20.0f,
          "ragdoll escaped the test map: %.2f %.2f", pelvis.x, pelvis.z);

    // Pose-fitted shadow boxes: 7 body segments around the settled corpse.
    Box shadow[8];
    int shadowCount = Ragdoll_GatherShadowBoxes(rw, s0, shadow, 8);
    CHECK(shadowCount == 7, "ragdoll silhouette should have 7 boxes, got %d",
          shadowCount);
    for (int i = 0; i < shadowCount; i++) {
        CHECK(Finite(shadow[i].center) &&
              shadow[i].halfExtents.x > 0.0f &&
              shadow[i].halfExtents.y > 0.0f &&
              shadow[i].halfExtents.z > 0.0f,
              "ragdoll shadow box %d invalid", i);
        CHECK(Vector3Distance(shadow[i].center, pelvis) < 3.0f,
              "ragdoll shadow box %d far from pelvis", i);
    }
    CHECK(Ragdoll_GatherShadowBoxes(rw, s0, shadow, 3) == 3,
          "ragdoll silhouette ignored max count");

    // Slots are bounded: a third spawn must recycle, not overflow.
    int s1 = Ragdoll_Spawn(rw, (Vector3){ -2.0f, 0.0f, 1.0f }, 1.2f,
                           (Vector3){ -2.0f, 1.0f, 1.0f },
                           (Vector3){ 0.0f, 1.0f, 0.0f }, 10.0f, NULL, 7u);
    int s2 = Ragdoll_Spawn(rw, (Vector3){ 6.0f, 0.0f, 2.0f }, -0.4f,
                           (Vector3){ 6.0f, 1.0f, 2.0f },
                           (Vector3){ -1.0f, 0.0f, 0.0f }, 10.0f, NULL, 9u);
    CHECK(s1 >= 0 && s2 >= 0, "recycled spawns must return slots");
    CHECK(Ragdoll_ActiveCount(rw) == 2, "slot count must stay at the cap");

    // Extreme impulse: clamped internally, must not produce NaN/inf or fling
    // the body under the floor.
    int s3 = Ragdoll_Spawn(rw, (Vector3){ 0.0f, 0.0f, -4.0f }, 2.0f,
                           (Vector3){ 0.0f, 1.1f, -4.0f },
                           (Vector3){ 1.0f, 0.0f, 0.0f }, 100000.0f, &style, 99u);
    CHECK(s3 >= 0, "high impulse spawn must succeed");
    StepFor(rw, 2.0f, 1.0f / 60.0f);
    CHECK(Ragdoll_DebugPelvis(rw, s3, &pelvis), "high impulse slot active");
    CHECK(Finite(pelvis), "high impulse produced a non-finite pelvis");
    CHECK(pelvis.y > -0.5f, "high impulse pushed pelvis under floor: %.3f",
          pelvis.y);
    CHECK(fabsf(pelvis.x) < 80.0f && fabsf(pelvis.z) < 80.0f,
          "high impulse escaped the map: %.1f %.1f", pelvis.x, pelvis.z);

    // Lifetime: 8 s of updates must expire every slot, and expired slots must
    // report inactive (they are parked far above the world, not simulated).
    StepFor(rw, 8.5f, 0.05f);
    CHECK(Ragdoll_ActiveCount(rw) == 0, "ragdolls must expire after 8 s");
    CHECK(!Ragdoll_DebugPelvis(rw, s3, &pelvis), "expired slot must be inactive");

    Ragdoll_Clear(rw);
    CHECK(Ragdoll_ActiveCount(rw) == 0, "clear must remove all ragdolls");
    CHECK(Ragdoll_GatherShadowBoxes(rw, s0, shadow, 8) == 0,
          "cleared slot still emitted shadow boxes");

    Ragdoll_Destroy(rw);
}

static void TestBulletInteraction(void) {
    WorldMap map = MakeTestMap();
    RagdollWorld* rw = Ragdoll_Create(&map, 1);
    CHECK(rw != NULL, "bullet test world must load");
    if (!rw) return;

    RagdollStyle style = {
        .body = (Color){ 50, 80, 140, 255 },
        .pants = (Color){ 35, 40, 50, 255 },
        .skin = (Color){ 210, 165, 125, 255 },
        .dark = (Color){ 18, 20, 26, 255 },
        .helmet = (Color){ 60, 62, 60, 255 },
        .hasHelmet = false,
    };
    int slot = Ragdoll_Spawn(rw, (Vector3){ 0, 0, 0 }, 0.0f,
                             (Vector3){ 0, 1.0f, 0 },
                             (Vector3){ 0, 1, 0 }, 0.0f, &style, 3u);
    CHECK(slot == 0, "bullet test spawn must succeed");
    StepFor(rw, 2.5f, 1.0f / 60.0f);

    Vector3 pelvis = { 0 };
    CHECK(Ragdoll_DebugPelvis(rw, slot, &pelvis), "pelvis readable before shot");
    CHECK(Finite(pelvis), "pelvis finite before shot");

    // Fire horizontally through the settled body at pelvis height.
    Ray ray = { { pelvis.x, pelvis.y, pelvis.z - 2.0f }, { 0, 0, 1 } };
    int hitSlot = -1, hitPart = -1;
    Vector3 hitPoint = { 0 }, hitNormal = { 0 };
    float dist = Ragdoll_Raycast(rw, ray, 5.0f, &hitSlot, &hitPart,
                                 &hitPoint, &hitNormal);
    CHECK(dist > 0.0f && dist < 2.2f, "ray hits corpse, dist %.3f", dist);
    CHECK(hitSlot == slot, "ray reports corpse slot %d, got %d", slot, hitSlot);
    CHECK(hitPart >= 0 && hitPart < 15, "ray reports a valid part");
    CHECK(Finite(hitPoint) && Finite(hitNormal), "hit point/normal finite");
    CHECK(hitPoint.z > pelvis.z - 2.0f && hitPoint.z < pelvis.z + 0.6f,
          "hit point lies on the body, z %.2f", hitPoint.z);

    // A short max distance must not reach the corpse.
    CHECK(Ragdoll_Raycast(rw, ray, 0.5f, NULL, NULL, NULL, NULL) < 0.0f,
          "short raycast must miss");

    // Impulse pushes the corpse away from the shooter; it must move.
    Vector3 before = pelvis;
    CHECK(Ragdoll_ApplyImpulse(rw, slot, hitPoint, (Vector3){ 0, 0.1f, 1 },
                               120.0f),
          "impulse on active corpse must apply");
    StepFor(rw, 0.6f, 1.0f / 60.0f);
    Vector3 after = { 0 };
    CHECK(Ragdoll_DebugPelvis(rw, slot, &after), "pelvis readable after shot");
    CHECK(Finite(after), "impulse kept the pelvis finite");
    float moved = Vector3Distance(before, after);
    CHECK(moved > 0.05f, "impulse moved the corpse (%.3f m)", moved);

    CHECK(!Ragdoll_ApplyImpulse(rw, 7, hitPoint, (Vector3){ 0, 0, 1 }, 10.0f),
          "impulse on an invalid slot must fail");

    Ragdoll_Clear(rw);
    CHECK(!Ragdoll_ApplyImpulse(rw, slot, hitPoint, (Vector3){ 0, 0, 1 }, 10.0f),
          "impulse on a cleared slot must fail");

    Ragdoll_Destroy(rw);
}

static void TestRebuild(void) {
    WorldMap map = MakeTestMap();
    RagdollWorld* rw = Ragdoll_Create(&map, 2);
    CHECK(rw != NULL, "rebuild source world must load");
    if (!rw) return;

    RagdollStyle style = {
        .body = (Color){ 90, 40, 40, 255 },
        .pants = (Color){ 30, 30, 30, 255 },
        .skin = (Color){ 200, 160, 120, 255 },
        .dark = (Color){ 10, 10, 10, 255 },
        .helmet = (Color){ 50, 50, 50, 255 },
        .hasHelmet = false,
    };
    Ragdoll_Spawn(rw, (Vector3){ 0, 0, 0 }, 0, (Vector3){ 0, 1, 0 },
                  (Vector3){ 0, 1, 0 }, 5.0f, &style, 1u);

    WorldMap map2 = MakeTestMap();
    map2.boxCount = 1;
    RagdollWorld* rw2 = Ragdoll_Rebuild(rw, &map2);
    CHECK(rw2 != NULL, "rebuild must return a usable world");
    CHECK(Ragdoll_ActiveCount(rw2) == 0, "rebuilt world must start empty");

    Ragdoll_Destroy(rw2);
}

static void TestRealMap(void) {
    // The synthetic map is tiny; a 256x256 city has hundreds of collision
    // boxes and is the real load the game asks MuJoCo to compile.
    WorldMap map;
    World_Generate(&map, WORLD_RANDOM_256, 12345u);
    RagdollWorld* rw = Ragdoll_Create(&map, 4);
    CHECK(rw != NULL, "256x256 map model must load (%d boxes)", map.boxCount);
    if (!rw) return;

    RagdollStyle style = {
        .body = (Color){ 50, 80, 140, 255 },
        .pants = (Color){ 35, 40, 50, 255 },
        .skin = (Color){ 210, 165, 125, 255 },
        .dark = (Color){ 18, 20, 26, 255 },
        .helmet = (Color){ 60, 62, 60, 255 },
        .hasHelmet = true,
    };
    Vector3 feet = map.playerSpawns[0];
    int s = Ragdoll_Spawn(rw, feet, 0.7f,
                          (Vector3){ feet.x, feet.y + 1.2f, feet.z },
                          (Vector3){ 1.0f, 0.2f, 0.0f }, 30.0f, &style, 5u);
    CHECK(s >= 0, "spawn on the real map must succeed");

    StepFor(rw, 2.5f, 1.0f / 60.0f);
    Vector3 pelvis;
    CHECK(Ragdoll_DebugPelvis(rw, s, &pelvis), "real map slot must stay active");
    CHECK(Finite(pelvis), "real map pelvis must be finite");
    CHECK(pelvis.y > -0.2f, "real map pelvis under ground: %.2f", pelvis.y);
    CHECK(fabsf(pelvis.x) < map.limit + 30.0f &&
          fabsf(pelvis.z) < map.limit + 30.0f,
          "real map pelvis escaped: %.1f %.1f", pelvis.x, pelvis.z);

    Ragdoll_Destroy(rw);
}

#endif  // NGA_WITH_MUJOCO

int main(void) {
    TestNullSafety();

#ifdef NGA_WITH_MUJOCO
    TestPhysics();
    TestBulletInteraction();
    TestRebuild();
    TestRealMap();
#else
    printf("ragdoll stubs: MuJoCo build disabled, physics tests skipped\n");
#endif

    if (failures) {
        fprintf(stderr, "%d ragdoll test(s) failed\n", failures);
        return 1;
    }
    printf("ragdoll tests passed\n");
    return 0;
}
