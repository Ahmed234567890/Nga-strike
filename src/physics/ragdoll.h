#ifndef RAGDOLL_H
#define RAGDOLL_H

#include "common.h"
#include "world/world.h"
#include <stdint.h>

// MuJoCo-backed cosmetic ragdolls. The module is optional at build time:
// without NGA_WITH_MUJOCO every function is a safe no-op, so game.c can call
// it unconditionally and the normal dependency-free build still works.

typedef struct RagdollWorld RagdollWorld;

#define RAGDOLL_MAX_SLOTS 8

typedef struct {
    Color body;
    Color pants;
    Color skin;
    Color dark;
    Color helmet;
    bool  hasHelmet;
} RagdollStyle;

// world is used to emit static collision boxes into the MJCF. slots is clamped
// to RAGDOLL_MAX_SLOTS. Returns NULL when MuJoCo is unavailable or the
// generated model fails to load; callers must treat that as "feature off".
RagdollWorld* Ragdoll_Create(const WorldMap* world, int slots);
// Build a fresh world and destroy the old one. Returns the old world on
// failure so a map change never leaves the game without a usable pointer.
RagdollWorld* Ragdoll_Rebuild(RagdollWorld* rw, const WorldMap* world);
void Ragdoll_Destroy(RagdollWorld* rw);

// feet is the ground contact point (enemy position.y - 0.9, or player feet).
// yaw is the game-space yaw. hitPos/impulseDir/strength drive the hit impulse;
// strength is in N*s and is clamped internally. Returns the slot, or -1.
int  Ragdoll_Spawn(RagdollWorld* rw, Vector3 feet, float yaw, Vector3 hitPos,
                   Vector3 impulseDir, float strength, const RagdollStyle* style,
                   uint32_t seed);
void Ragdoll_Update(RagdollWorld* rw, float dt);
void Ragdoll_Draw(const RagdollWorld* rw, bool lit, float time);
void Ragdoll_Clear(RagdollWorld* rw);
int  Ragdoll_ActiveCount(const RagdollWorld* rw);

// Bullet interaction with corpses. Raycast returns the nearest hit distance
// (or -1) and reports the slot/part. ApplyImpulse wakes the body at hitPos and
// pushes it along impulseDir (game space, N*s). Both are cosmetic-only.
float Ragdoll_Raycast(const RagdollWorld* rw, Ray ray, float maxDist,
                      int* outSlot, int* outPart, Vector3* outPoint,
                      Vector3* outNormal);
bool Ragdoll_ApplyImpulse(RagdollWorld* rw, int slot, Vector3 hitPos,
                          Vector3 impulseDir, float strength);

// Test/diagnostic hook. Returns false when the slot is not active.
bool Ragdoll_DebugPelvis(const RagdollWorld* rw, int slot, Vector3* out);

// Pose-fitted shadow blockers for an active ragdoll: pelvis, chest, head,
// thighs and shins as world-space AABBs built from the simulated body poses.
// Returns the number of boxes written (0 for inactive slots / without MuJoCo).
int Ragdoll_GatherShadowBoxes(const RagdollWorld* rw, int slot, Box* out,
                              int max);

#endif
