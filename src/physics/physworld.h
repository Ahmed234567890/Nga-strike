#ifndef PHYSWORLD_H
#define PHYSWORLD_H

#include "common.h"
#include "world/world.h"

// MuJoCo-backed live character physics. This is the "native" build path used
// by nga_strike_mj: players and (later) enemies are upright capsule bodies
// simulated against the same static world boxes as the ragdolls. The default
// dependency-free build compiles this file as stubs, so callers can always
// pass the pointer and fall back to the old kinematic controller.
//
// The capsule is built from three slide joints (X/Y/Z) instead of a free
// joint. That keeps a live character upright while still letting MuJoCo solve
// wall/ground contacts, which is exactly what an FPS character controller
// needs; rotation is reserved for the death ragdolls.

typedef struct PhysWorld PhysWorld;

#define PHYS_MAX_PLAYERS 4
#define PHYS_MAX_ENEMIES 6
#define PHYS_MAX_PROPS   8
#define PHYS_RADIUS      0.38f
#define PHYS_HALF        0.57f
// Distance from the capsule centre to the feet.
#define PHYS_CENTER      (PHYS_RADIUS + PHYS_HALF)
#define PHYS_TIMESTEP    0.002
// Maximum ledge height the capsule can step onto while walking. Matches the
// kinematic controller's PLAYER_STEP_UP so both builds traverse curbs/crates
// the same way.
#define PHYS_STEP_HEIGHT 0.55f

// playerSlots/enemySlots are clamped to PHYS_MAX_PLAYERS/PHYS_MAX_ENEMIES.
// Returns NULL when MuJoCo is unavailable or the generated model fails.
PhysWorld* Phys_Create(const WorldMap* world, int playerSlots, int enemySlots);
// Build a fresh world and destroy the old one. Returns the old world on
// failure so a map change never leaves the game without physics.
PhysWorld* Phys_Rebuild(PhysWorld* pw, const WorldMap* world);
void Phys_Destroy(PhysWorld* pw);

bool Phys_Available(const PhysWorld* pw);

// Move a character to a feet position. Slot 0 is the local player. Also marks
// the slot active and clears its velocity.
void Phys_TeleportPlayer(PhysWorld* pw, int slot, Vector3 feet, float yaw);

// Store this frame's movement intent. wish is a horizontal game-space
// direction (normalised by the caller), speed is the target m/s. jump is
// edge-triggered (Player_Jump). inputEnabled=false targets zero speed.
void Phys_SetPlayerInput(PhysWorld* pw, int slot, Vector3 wish, float speed,
                         bool sprint, bool jump, bool inputEnabled);

// Step all active bodies with a fixed 2 ms timestep, accumulating frame dt.
void Phys_Update(PhysWorld* pw, float dt);

// Read the simulated state back in game coordinates. Returns false when the
// slot is inactive or the physics world is unavailable.
bool Phys_GetPlayer(const PhysWorld* pw, int slot, Vector3* feet,
                    Vector3* velocity, bool* grounded);

// Ray against live player capsules only. Returns distance, or -1. outSlot is
// the player slot, outPoint/outNormal are game-space. Used by projectiles.
float Phys_RaycastPlayers(const PhysWorld* pw, Ray ray, float maxDist,
                          int* outSlot, Vector3* outPoint, Vector3* outNormal);

// ---- Dynamic props -------------------------------------------------------
// Destructible crates are free rigid bodies in the same MuJoCo model. The
// dependency-free build reports zero props and the queries are no-ops, so the
// gameplay layer can always call them.
int  Phys_PropCount(const PhysWorld* pw);
bool Phys_GetProp(const PhysWorld* pw, int id, Vector3* pos, Quaternion* rot,
                  Vector3* linVel);
void Phys_SetPropPose(PhysWorld* pw, int id, Vector3 pos, Quaternion rot);
// Impulse in kg*m/s at a world-space point: punched crates slide, spin and
// topple instead of teleporting.
void Phys_ApplyPropImpulse(PhysWorld* pw, int id, Vector3 impulse, Vector3 point);
// Remove a destroyed prop from the simulation (it respawns via SetPropPose).
void Phys_ParkProp(PhysWorld* pw, int id);

#endif
