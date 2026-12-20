#include "physics/physworld.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef NGA_WITH_MUJOCO
#include <mujoco/mujoco.h>

typedef struct {
    bool  active;
    float yaw;
    double targetVX, targetVY;
    bool  jumpQueued;
    bool  grounded;
    int   qpos[3];
    int   dof[3];
    int   bodyId;
    int   geomId;
} PhysChar;

typedef struct {
    int    qpos;       // free joint: 3 pos + 4 quat
    int    dof;        // free joint: 3 linear + 3 angular
    int    bodyId;
    int    geomId;
    Vector3 home;      // game-space centre
    double pendingForce[3];
    double pendingTorque[3];
    bool   pending;
} PhysProp;

struct PhysWorld {
    mjModel* m;
    mjData*  d;
    int      playerSlots;
    int      enemySlots;
    int      propCount;
    float    limit;
    PhysChar players[PHYS_MAX_PLAYERS];
    PhysChar enemies[PHYS_MAX_ENEMIES];
    PhysProp props[PHYS_MAX_PROPS];
    double   accum;
};

static void phys_indent(FILE* f, int depth) {
    for (int i = 0; i < depth; i++) fputs("  ", f);
}

static void phys_write_char(FILE* f, char kind, int slot) {
    unsigned contype = (kind == 'p') ? 2u : 4u;
    unsigned group = (kind == 'p') ? 2u : 3u;
    phys_indent(f, 2);
    fprintf(f, "<body name=\"%c%d\" pos=\"0 0 0\">\n", kind, slot);
    phys_indent(f, 3);
    fprintf(f, "<joint name=\"%c%dx\" type=\"slide\" axis=\"1 0 0\"/>\n", kind, slot);
    phys_indent(f, 3);
    fprintf(f, "<joint name=\"%c%dy\" type=\"slide\" axis=\"0 1 0\"/>\n", kind, slot);
    phys_indent(f, 3);
    fprintf(f, "<joint name=\"%c%dz\" type=\"slide\" axis=\"0 0 1\"/>\n", kind, slot);
    phys_indent(f, 3);
    fprintf(f,
            "<geom name=\"%c%dg\" type=\"capsule\" size=\"%.4f %.4f\" "
            "mass=\"75\" contype=\"%u\" conaffinity=\"1\" group=\"%u\" "
            "friction=\"1.0 0.005 0.0001\"/>\n",
            kind, slot, (double)PHYS_RADIUS, (double)PHYS_HALF,
            contype, group);
    phys_indent(f, 2);
    fputs("</body>\n", f);
}

static bool phys_write_model(FILE* f, const WorldMap* world,
                             int players, int enemies,
                             const Vector3* propHomes, int propCount) {
    fputs("<mujoco model=\"nga_live\">\n", f);
    fputs("  <compiler angle=\"radian\"/>\n", f);
    fprintf(f,
            "  <option timestep=\"%.4f\" integrator=\"implicitfast\" "
            "gravity=\"0 0 %.1f\" iterations=\"50\"/>\n",
            (double)PHYS_TIMESTEP, (double)GRAVITY);
    fputs("  <worldbody>\n", f);
    fputs("    <geom name=\"ground\" type=\"plane\" size=\"300 300 0.1\" "
          "pos=\"0 0 0\" friction=\"1 0.005 0.0001\" "
          "contype=\"1\" conaffinity=\"0\"/>\n", f);

    for (int i = 0; i < world->boxCount; i++) {
        const Box* b = &world->boxes[i];
        if (b->halfExtents.x < 0.01f || b->halfExtents.y < 0.01f ||
            b->halfExtents.z < 0.01f) {
            continue;
        }
        fprintf(f,
                "    <geom name=\"wbox%d\" type=\"box\" "
                "pos=\"%.4f %.4f %.4f\" size=\"%.4f %.4f %.4f\" "
                "friction=\"1.0 0.005 0.0001\" "
                "contype=\"1\" conaffinity=\"0\"/>\n",
                i, b->center.x, -b->center.z, b->center.y,
                b->halfExtents.x, b->halfExtents.z, b->halfExtents.y);
    }

    for (int s = 0; s < players; s++) phys_write_char(f, 'p', s);
    for (int s = 0; s < enemies; s++) phys_write_char(f, 'e', s);

    // Dynamic props: free bodies so bullets, explosions and the player capsule
    // can shove and topple them. contype 8 / conaffinity 7 collides with the
    // world (1), players (2), enemies (4) and other props (8).
    for (int r = 0; r < propCount; r++) {
        Vector3 h = propHomes[r];
        phys_indent(f, 2);
        fprintf(f, "<body name=\"r%d\" pos=\"%.4f %.4f %.4f\">\n",
                r, (double)h.x, -(double)h.z, (double)h.y);
        phys_indent(f, 3);
        fprintf(f, "<freejoint name=\"r%dj\"/>\n", r);
        phys_indent(f, 3);
        fprintf(f,
                "<geom name=\"r%dg\" type=\"box\" size=\"0.5 0.5 0.5\" "
                "mass=\"28\" contype=\"8\" conaffinity=\"7\" group=\"4\" "
                "friction=\"0.85 0.005 0.0001\"/>\n", r);
        phys_indent(f, 2);
        fputs("</body>\n", f);
    }

    fputs("  </worldbody>\n", f);
    fputs("</mujoco>\n", f);
    return true;
}

static bool phys_load_ids(PhysWorld* pw) {
    for (int s = 0; s < pw->playerSlots; s++) {
        char name[64];
        PhysChar* c = &pw->players[s];
        for (int axis = 0; axis < 3; axis++) {
            const char* suffix = axis == 0 ? "x" : (axis == 1 ? "y" : "z");
            snprintf(name, sizeof(name), "p%d%s", s, suffix);
            int jid = mj_name2id(pw->m, mjOBJ_JOINT, name);
            if (jid < 0) {
                TraceLog(LOG_WARNING, "PHYS: missing joint %s", name);
                return false;
            }
            c->qpos[axis] = pw->m->jnt_qposadr[jid];
            c->dof[axis] = pw->m->jnt_dofadr[jid];
        }
        snprintf(name, sizeof(name), "p%d", s);
        c->bodyId = mj_name2id(pw->m, mjOBJ_BODY, name);
        snprintf(name, sizeof(name), "p%dg", s);
        c->geomId = mj_name2id(pw->m, mjOBJ_GEOM, name);
        if (c->bodyId < 0 || c->geomId < 0) {
            TraceLog(LOG_WARNING, "PHYS: missing body/geom for player %d", s);
            return false;
        }
    }
    for (int s = 0; s < pw->enemySlots; s++) {
        char name[64];
        PhysChar* c = &pw->enemies[s];
        for (int axis = 0; axis < 3; axis++) {
            const char* suffix = axis == 0 ? "x" : (axis == 1 ? "y" : "z");
            snprintf(name, sizeof(name), "e%d%s", s, suffix);
            int jid = mj_name2id(pw->m, mjOBJ_JOINT, name);
            if (jid < 0) {
                TraceLog(LOG_WARNING, "PHYS: missing joint %s", name);
                return false;
            }
            c->qpos[axis] = pw->m->jnt_qposadr[jid];
            c->dof[axis] = pw->m->jnt_dofadr[jid];
        }
        snprintf(name, sizeof(name), "e%d", s);
        c->bodyId = mj_name2id(pw->m, mjOBJ_BODY, name);
        snprintf(name, sizeof(name), "e%dg", s);
        c->geomId = mj_name2id(pw->m, mjOBJ_GEOM, name);
        if (c->bodyId < 0 || c->geomId < 0) {
            TraceLog(LOG_WARNING, "PHYS: missing body/geom for enemy %d", s);
            return false;
        }
    }
    for (int r = 0; r < pw->propCount; r++) {
        char name[64];
        PhysProp* p = &pw->props[r];
        snprintf(name, sizeof(name), "r%dj", r);
        int jid = mj_name2id(pw->m, mjOBJ_JOINT, name);
        if (jid < 0) {
            TraceLog(LOG_WARNING, "PHYS: missing prop joint %s", name);
            return false;
        }
        p->qpos = pw->m->jnt_qposadr[jid];
        p->dof = pw->m->jnt_dofadr[jid];
        snprintf(name, sizeof(name), "r%d", r);
        p->bodyId = mj_name2id(pw->m, mjOBJ_BODY, name);
        snprintf(name, sizeof(name), "r%dg", r);
        p->geomId = mj_name2id(pw->m, mjOBJ_GEOM, name);
        if (p->bodyId < 0 || p->geomId < 0) {
            TraceLog(LOG_WARNING, "PHYS: missing body/geom for prop %d", r);
            return false;
        }
    }
    return true;
}

static void phys_park_char(PhysWorld* pw, PhysChar* c, int kind, int slot) {
    double z = 1000.0 + (double)kind * 100.0 + (double)slot * 3.0;
    pw->d->qpos[c->qpos[0]] = 0.0;
    pw->d->qpos[c->qpos[1]] = 0.0;
    pw->d->qpos[c->qpos[2]] = z;
    for (int axis = 0; axis < 3; axis++) pw->d->qvel[c->dof[axis]] = 0.0;
}

static void phys_park_all(PhysWorld* pw) {
    for (int s = 0; s < pw->playerSlots; s++)
        phys_park_char(pw, &pw->players[s], 0, s);
    for (int s = 0; s < pw->enemySlots; s++)
        phys_park_char(pw, &pw->enemies[s], 1, s);
}

static bool phys_grounded(const PhysWorld* pw, const PhysChar* c) {
    double pnt[3] = {
        pw->d->qpos[c->qpos[0]],
        pw->d->qpos[c->qpos[1]],
        pw->d->qpos[c->qpos[2]],
    };
    double vec[3] = { 0.0, 0.0, -1.0 };
    mjtByte group[6] = { 1, 0, 0, 0, 0, 0 };
    int gid = -1;
    double normal[3];
    double dist = mj_ray(pw->m, pw->d, pnt, vec, group, 1, c->bodyId,
                         &gid, normal);
    return dist >= 0.0 && dist <= (double)PHYS_CENTER + 0.10;
}

// World-only ray (group 0): ground plane and static map boxes. Player/enemy
// capsules live in groups 2/3 and are deliberately excluded.
static bool phys_world_ray(const PhysWorld* pw, const double pnt[3],
                           const double vec[3], double maxDist,
                           double* outDist, double* outNormal) {
    mjtByte group[6] = { 1, 0, 0, 0, 0, 0 };
    int gid = -1;
    double normal[3];
    double dist = mj_ray(pw->m, pw->d, pnt, vec, group, 1, -1, &gid, normal);
    if (dist < 0.0 || dist > maxDist) return false;
    if (outDist) *outDist = dist;
    if (outNormal) {
        outNormal[0] = normal[0];
        outNormal[1] = normal[1];
        outNormal[2] = normal[2];
    }
    return true;
}

// Slide joints cannot climb: MuJoCo resolves the capsule against the vertical
// face and horizontal velocity dies there. Detect a low ledge and lift the
// capsule onto it, mirroring the kinematic controller's PLAYER_STEP_UP.
// Requires a blocking low ray, a clear ray at step height, a roughly flat top
// under the leading edge, and headroom for the lift. Tall walls fail the
// clear-ray test, so this cannot be used to climb them.
static bool phys_try_step(PhysWorld* pw, PhysChar* c, double dx, double dy) {
    double x = pw->d->qpos[c->qpos[0]];
    double y = pw->d->qpos[c->qpos[1]];
    double z = pw->d->qpos[c->qpos[2]];
    double feet = z - (double)PHYS_CENTER;
    double fwd[3] = { dx, dy, 0.0 };

    double low[3] = { x, y, feet + 0.06 };
    if (!phys_world_ray(pw, low, fwd, (double)PHYS_RADIUS + 0.30,
                        NULL, NULL))
        return false;

    double high[3] = { x, y, feet + (double)PHYS_STEP_HEIGHT + 0.04 };
    if (phys_world_ray(pw, high, fwd, (double)PHYS_RADIUS + 0.30,
                       NULL, NULL))
        return false; // wall is taller than the step limit

    double probe[3] = {
        x + dx * ((double)PHYS_RADIUS + 0.04),
        y + dy * ((double)PHYS_RADIUS + 0.04),
        feet + (double)PHYS_STEP_HEIGHT + 0.10,
    };
    double down[3] = { 0.0, 0.0, -1.0 };
    double ddown = 0.0;
    double normal[3] = { 0 };
    if (!phys_world_ray(pw, probe, down, (double)PHYS_STEP_HEIGHT + 0.20,
                        &ddown, normal))
        return false;
    if (normal[2] < 0.5) return false; // slanted/vertical top

    double top = probe[2] - ddown;
    if (top <= feet + 0.02 || top > feet + (double)PHYS_STEP_HEIGHT + 0.02)
        return false;

    // The capsule must be able to rise by (top - feet).
    double head[3] = { x, y, z + (double)PHYS_CENTER };
    double up[3] = { 0.0, 0.0, 1.0 };
    if (phys_world_ray(pw, head, up, (top - feet) + 0.05, NULL, NULL))
        return false;

    pw->d->qpos[c->qpos[2]] = top + (double)PHYS_CENTER + 0.01;
    if (pw->d->qvel[c->dof[2]] < 0.0) pw->d->qvel[c->dof[2]] = 0.0;
    return true;
}

PhysWorld* Phys_Create(const WorldMap* world, int playerSlots, int enemySlots) {
    if (!world) return NULL;
    if (playerSlots < 0) playerSlots = 0;
    if (playerSlots > PHYS_MAX_PLAYERS) playerSlots = PHYS_MAX_PLAYERS;
    if (enemySlots < 0) enemySlots = 0;
    if (enemySlots > PHYS_MAX_ENEMIES) enemySlots = PHYS_MAX_ENEMIES;

    PhysWorld* pw = (PhysWorld*)calloc(1, sizeof(*pw));
    if (!pw) return NULL;
    pw->playerSlots = playerSlots;
    pw->enemySlots = enemySlots;
    pw->limit = world->limit > 0.0f ? world->limit : MAP_LIMIT;

    Vector3 propHomes[PHYS_MAX_PROPS];
    int propCount = World_GatherPropSpots(world, propHomes, PHYS_MAX_PROPS);
    pw->propCount = propCount;
    for (int r = 0; r < propCount; r++) pw->props[r].home = propHomes[r];

    char path[256];
    snprintf(path, sizeof(path), "/tmp/nga_live_%p.xml", (void*)pw);
    FILE* f = fopen(path, "w");
    if (!f) {
        TraceLog(LOG_WARNING, "PHYS: could not write %s", path);
        free(pw);
        return NULL;
    }
    phys_write_model(f, world, playerSlots, enemySlots, propHomes, propCount);
    fclose(f);

    char err[1024] = { 0 };
    pw->m = mj_loadXML(path, NULL, err, sizeof(err));
    remove(path);
    if (!pw->m) {
        TraceLog(LOG_WARNING, "PHYS: model load failed: %s", err);
        free(pw);
        return NULL;
    }
    pw->d = mj_makeData(pw->m);
    if (!pw->d || !phys_load_ids(pw)) {
        if (pw->d) mj_deleteData(pw->d);
        mj_deleteModel(pw->m);
        free(pw);
        return NULL;
    }

    phys_park_all(pw);
    mj_forward(pw->m, pw->d);
    TraceLog(LOG_INFO,
             "PHYS: live model loaded (%d players, %d enemies, %d props, "
             "%d boxes, nq=%d nv=%d)",
             playerSlots, enemySlots, propCount, world->boxCount,
             pw->m->nq, pw->m->nv);
    return pw;
}

PhysWorld* Phys_Rebuild(PhysWorld* pw, const WorldMap* world) {
    if (!pw) return Phys_Create(world, 1, 0);
    PhysWorld* next = Phys_Create(world, pw->playerSlots, pw->enemySlots);
    if (!next) return pw;
    Phys_Destroy(pw);
    return next;
}

void Phys_Destroy(PhysWorld* pw) {
    if (!pw) return;
    if (pw->d) mj_deleteData(pw->d);
    if (pw->m) mj_deleteModel(pw->m);
    free(pw);
}

bool Phys_Available(const PhysWorld* pw) {
    return pw != NULL;
}

void Phys_TeleportPlayer(PhysWorld* pw, int slot, Vector3 feet, float yaw) {
    if (!pw || slot < 0 || slot >= pw->playerSlots) return;
    PhysChar* c = &pw->players[slot];
    c->active = true;
    c->yaw = yaw;
    c->targetVX = 0.0;
    c->targetVY = 0.0;
    c->jumpQueued = false;
    c->grounded = false;

    pw->d->qpos[c->qpos[0]] = feet.x;
    pw->d->qpos[c->qpos[1]] = -feet.z;
    pw->d->qpos[c->qpos[2]] = feet.y + (double)PHYS_CENTER;
    for (int axis = 0; axis < 3; axis++) pw->d->qvel[c->dof[axis]] = 0.0;
    mj_forward(pw->m, pw->d);
}

void Phys_SetPlayerInput(PhysWorld* pw, int slot, Vector3 wish, float speed,
                         bool sprint, bool jump, bool inputEnabled) {
    (void)sprint;
    if (!pw || slot < 0 || slot >= pw->playerSlots) return;
    PhysChar* c = &pw->players[slot];
    if (!c->active) return;
    if (!inputEnabled) {
        c->targetVX = 0.0;
        c->targetVY = 0.0;
    } else {
        c->targetVX = (double)wish.x * (double)speed;
        c->targetVY = -(double)wish.z * (double)speed;
    }
    if (jump) c->jumpQueued = true;
}

void Phys_Update(PhysWorld* pw, float dt) {
    if (!pw) return;
    double step = pw->m->opt.timestep;
    if (step <= 0.0) step = PHYS_TIMESTEP;
    pw->accum += (double)ClampF(dt, 0.0f, 0.05f);

    int nsteps = 0;
    while (pw->accum >= step && nsteps < 24) {
        for (int s = 0; s < pw->playerSlots; s++) {
            PhysChar* c = &pw->players[s];
            if (!c->active) {
                phys_park_char(pw, c, 0, s);
                continue;
            }
            double tvx = c->targetVX;
            double tvy = c->targetVY;
            bool hasInput = (tvx * tvx + tvy * tvy) > 1e-4;
            double rate = c->grounded ? (hasInput ? 9.0 : 12.0)
                                      : (hasInput ? 2.2 : 0.0);
            if (rate > 0.0) {
                double blend = 1.0 - exp(-rate * step);
                pw->d->qvel[c->dof[0]] +=
                    (tvx - pw->d->qvel[c->dof[0]]) * blend;
                pw->d->qvel[c->dof[1]] +=
                    (tvy - pw->d->qvel[c->dof[1]]) * blend;
            }
            if (c->jumpQueued) {
                if (c->grounded) {
                    pw->d->qvel[c->dof[2]] = (double)JUMP_SPEED;
                    c->grounded = false;
                }
                c->jumpQueued = false;
            }
        }
        for (int s = 0; s < pw->enemySlots; s++) {
            if (!pw->enemies[s].active)
                phys_park_char(pw, &pw->enemies[s], 1, s);
        }

        for (int r = 0; r < pw->propCount; r++) {
            PhysProp* p = &pw->props[r];
            if (!p->pending) continue;
            for (int k = 0; k < 3; k++) {
                pw->d->xfrc_applied[6 * p->bodyId + k] = p->pendingForce[k];
                pw->d->xfrc_applied[6 * p->bodyId + 3 + k] = p->pendingTorque[k];
            }
        }

        mj_step(pw->m, pw->d);

        for (int r = 0; r < pw->propCount; r++) {
            PhysProp* p = &pw->props[r];
            if (!p->pending) continue;
            for (int k = 0; k < 6; k++)
                pw->d->xfrc_applied[6 * p->bodyId + k] = 0.0;
            p->pendingForce[0] = p->pendingForce[1] = p->pendingForce[2] = 0.0;
            p->pendingTorque[0] = p->pendingTorque[1] = p->pendingTorque[2] = 0.0;
            p->pending = false;
        }

        for (int s = 0; s < pw->playerSlots; s++) {
            PhysChar* c = &pw->players[s];
            if (!c->active) continue;
            c->grounded = phys_grounded(pw, c);

            double x = pw->d->qpos[c->qpos[0]];
            double y = pw->d->qpos[c->qpos[1]];
            bool clamped = false;
            if (x < -pw->limit) { x = -pw->limit; clamped = true; }
            if (x >  pw->limit) { x =  pw->limit; clamped = true; }
            if (y < -pw->limit) { y = -pw->limit; clamped = true; }
            if (y >  pw->limit) { y =  pw->limit; clamped = true; }
            if (clamped) {
                pw->d->qpos[c->qpos[0]] = x;
                pw->d->qpos[c->qpos[1]] = y;
                pw->d->qvel[c->dof[0]] = 0.0;
                pw->d->qvel[c->dof[1]] = 0.0;
            }
            if (pw->d->qpos[c->qpos[2]] < -10.0) {
                pw->d->qpos[c->qpos[0]] = 0.0;
                pw->d->qpos[c->qpos[1]] = 0.0;
                pw->d->qpos[c->qpos[2]] = (double)PHYS_CENTER + 2.0;
                for (int axis = 0; axis < 3; axis++)
                    pw->d->qvel[c->dof[axis]] = 0.0;
                c->grounded = false;
            }

            // Step assist: if walking into a low ledge killed the horizontal
            // velocity, lift the capsule onto it. Tall walls fail the clear
            // ray inside phys_try_step, so this is not a wall climb.
            double tvx = c->targetVX;
            double tvy = c->targetVY;
            double want = sqrt(tvx * tvx + tvy * tvy);
            if (c->grounded && want > 0.5) {
                double vx = pw->d->qvel[c->dof[0]];
                double vy = pw->d->qvel[c->dof[1]];
                double got = sqrt(vx * vx + vy * vy);
                if (got < want * 0.45) {
                    double dx = tvx / want;
                    double dy = tvy / want;
                    if (phys_try_step(pw, c, dx, dy))
                        c->grounded = phys_grounded(pw, c);
                }
            }
        }

        pw->accum -= step;
        nsteps++;
    }
    if (pw->accum > step * 4.0) pw->accum = 0.0;
}

bool Phys_GetPlayer(const PhysWorld* pw, int slot, Vector3* feet,
                    Vector3* velocity, bool* grounded) {
    if (!pw || slot < 0 || slot >= pw->playerSlots) return false;
    const PhysChar* c = &pw->players[slot];
    if (!c->active) return false;
    double x = pw->d->qpos[c->qpos[0]];
    double y = pw->d->qpos[c->qpos[1]];
    double z = pw->d->qpos[c->qpos[2]];
    if (z > 500.0) return false;
    if (feet) {
        feet->x = (float)x;
        feet->y = (float)(z - (double)PHYS_CENTER);
        feet->z = (float)-y;
    }
    if (velocity) {
        velocity->x = (float)pw->d->qvel[c->dof[0]];
        velocity->y = (float)pw->d->qvel[c->dof[2]];
        velocity->z = (float)-pw->d->qvel[c->dof[1]];
    }
    if (grounded) *grounded = c->grounded;
    return true;
}

float Phys_RaycastPlayers(const PhysWorld* pw, Ray ray, float maxDist,
                          int* outSlot, Vector3* outPoint, Vector3* outNormal) {
    if (!pw) return -1.0f;
    double pnt[3] = { ray.position.x, -ray.position.z, ray.position.y };
    double vec[3] = { ray.direction.x, -ray.direction.z, ray.direction.y };
    double len = sqrt(vec[0] * vec[0] + vec[1] * vec[1] + vec[2] * vec[2]);
    if (len < 1e-8) return -1.0f;
    vec[0] /= len;
    vec[1] /= len;
    vec[2] /= len;

    mjtByte group[6] = { 0, 0, 1, 0, 0, 0 };
    int gid = -1;
    double normal[3];
    double dist = mj_ray(pw->m, pw->d, pnt, vec, group, 1, -1, &gid, normal);
    if (dist < 0.0 || dist > (double)maxDist) return -1.0f;

    int slot = -1;
    for (int s = 0; s < pw->playerSlots; s++) {
        if (pw->players[s].active && pw->players[s].geomId == gid) {
            slot = s;
            break;
        }
    }
    if (slot < 0) return -1.0f;
    if (outSlot) *outSlot = slot;
    if (outPoint) {
        outPoint->x = (float)(pnt[0] + vec[0] * dist);
        outPoint->y = (float)(pnt[2] + vec[2] * dist);
        outPoint->z = (float)-(pnt[1] + vec[1] * dist);
    }
    if (outNormal) {
        outNormal->x = (float)normal[0];
        outNormal->y = (float)normal[2];
        outNormal->z = (float)-normal[1];
    }
    return (float)dist;
}

int Phys_PropCount(const PhysWorld* pw) {
    return pw ? pw->propCount : 0;
}

bool Phys_GetProp(const PhysWorld* pw, int id, Vector3* pos, Quaternion* rot,
                  Vector3* linVel) {
    if (!pw || id < 0 || id >= pw->propCount) return false;
    const PhysProp* p = &pw->props[id];
    const double* q = &pw->d->qpos[p->qpos];
    if (q[2] > 500.0) return false; // parked (destroyed, waiting to respawn)
    if (pos) *pos = (Vector3){ (float)q[0], (float)q[2], (float)-q[1] };
    if (rot) {
        // MuJoCo quat is (w,x,y,z), raylib is (x,y,z,w); the y-up frame swap
        // maps (x,y,z) -> (x,z,-y).
        *rot = (Quaternion){ (float)q[4], (float)q[6], (float)-q[5], (float)q[3] };
    }
    if (linVel) {
        const double* v = &pw->d->qvel[p->dof];
        *linVel = (Vector3){ (float)v[0], (float)v[2], (float)-v[1] };
    }
    return true;
}

void Phys_SetPropPose(PhysWorld* pw, int id, Vector3 pos, Quaternion rot) {
    if (!pw || id < 0 || id >= pw->propCount) return;
    PhysProp* p = &pw->props[id];
    double* q = &pw->d->qpos[p->qpos];
    q[0] = pos.x;
    q[1] = -pos.z;
    q[2] = pos.y;
    q[3] = rot.w;
    q[4] = rot.x;
    q[5] = -rot.z;
    q[6] = rot.y;
    for (int k = 0; k < 6; k++) pw->d->qvel[p->dof + k] = 0.0;
    p->pending = false;
    for (int k = 0; k < 6; k++) pw->d->xfrc_applied[6 * p->bodyId + k] = 0.0;
    mj_forward(pw->m, pw->d);
}

void Phys_ApplyPropImpulse(PhysWorld* pw, int id, Vector3 impulse, Vector3 point) {
    if (!pw || id < 0 || id >= pw->propCount) return;
    PhysProp* p = &pw->props[id];
    if (pw->d->qpos[p->qpos + 2] > 500.0) return;
    double step = pw->m->opt.timestep;
    if (step <= 0.0) step = PHYS_TIMESTEP;
    double f[3] = { impulse.x, -impulse.z, impulse.y };
    const double* com = &pw->d->xipos[3 * p->bodyId];
    double pt[3] = { point.x, -point.z, point.y };
    double r[3] = { pt[0] - com[0], pt[1] - com[1], pt[2] - com[2] };
    double tq[3] = {
        r[1] * f[2] - r[2] * f[1],
        r[2] * f[0] - r[0] * f[2],
        r[0] * f[1] - r[1] * f[0],
    };
    // xfrc_applied is a force for the next step; impulse / timestep reproduces
    // the requested momentum change exactly once.
    for (int k = 0; k < 3; k++) {
        p->pendingForce[k] += f[k] / step;
        p->pendingTorque[k] += tq[k] / step;
    }
    p->pending = true;
}

void Phys_ParkProp(PhysWorld* pw, int id) {
    if (!pw || id < 0 || id >= pw->propCount) return;
    PhysProp* p = &pw->props[id];
    double* q = &pw->d->qpos[p->qpos];
    q[0] = 0.0;
    q[1] = 0.0;
    q[2] = 1000.0 + (double)id * 3.0;
    q[3] = 1.0;
    q[4] = q[5] = q[6] = 0.0;
    for (int k = 0; k < 6; k++) pw->d->qvel[p->dof + k] = 0.0;
    p->pending = false;
    for (int k = 0; k < 6; k++) pw->d->xfrc_applied[6 * p->bodyId + k] = 0.0;
}

#else  // !NGA_WITH_MUJOCO

struct PhysWorld { int unused; };

PhysWorld* Phys_Create(const WorldMap* world, int playerSlots, int enemySlots) {
    (void)world; (void)playerSlots; (void)enemySlots;
    return NULL;
}
PhysWorld* Phys_Rebuild(PhysWorld* pw, const WorldMap* world) {
    (void)pw; (void)world;
    return NULL;
}
void Phys_Destroy(PhysWorld* pw) { (void)pw; }
bool Phys_Available(const PhysWorld* pw) { (void)pw; return false; }
void Phys_TeleportPlayer(PhysWorld* pw, int slot, Vector3 feet, float yaw) {
    (void)pw; (void)slot; (void)feet; (void)yaw;
}
void Phys_SetPlayerInput(PhysWorld* pw, int slot, Vector3 wish, float speed,
                         bool sprint, bool jump, bool inputEnabled) {
    (void)pw; (void)slot; (void)wish; (void)speed; (void)sprint; (void)jump;
    (void)inputEnabled;
}
void Phys_Update(PhysWorld* pw, float dt) { (void)pw; (void)dt; }
bool Phys_GetPlayer(const PhysWorld* pw, int slot, Vector3* feet,
                    Vector3* velocity, bool* grounded) {
    (void)pw; (void)slot; (void)feet; (void)velocity; (void)grounded;
    return false;
}
float Phys_RaycastPlayers(const PhysWorld* pw, Ray ray, float maxDist,
                          int* outSlot, Vector3* outPoint, Vector3* outNormal) {
    (void)pw; (void)ray; (void)maxDist; (void)outSlot; (void)outPoint;
    (void)outNormal;
    return -1.0f;
}
int Phys_PropCount(const PhysWorld* pw) { (void)pw; return 0; }
bool Phys_GetProp(const PhysWorld* pw, int id, Vector3* pos, Quaternion* rot,
                  Vector3* linVel) {
    (void)pw; (void)id; (void)pos; (void)rot; (void)linVel;
    return false;
}
void Phys_SetPropPose(PhysWorld* pw, int id, Vector3 pos, Quaternion rot) {
    (void)pw; (void)id; (void)pos; (void)rot;
}
void Phys_ApplyPropImpulse(PhysWorld* pw, int id, Vector3 impulse, Vector3 point) {
    (void)pw; (void)id; (void)impulse; (void)point;
}
void Phys_ParkProp(PhysWorld* pw, int id) { (void)pw; (void)id; }

#endif  // NGA_WITH_MUJOCO
