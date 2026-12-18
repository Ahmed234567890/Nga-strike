#include "physics/ragdoll.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef NGA_WITH_MUJOCO
#include <mujoco/mujoco.h>
#endif

#define RAG_PELVIS_HEIGHT 1.0f
#define RAG_LIFE           8.0f
#define RAG_FADE           1.2f
#define RAG_IMPULSE_TIME   0.03f
#define RAG_MAX_HINGES     24
#define RAG_TIMESTEP       0.002

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef enum {
    PART_PELVIS = 0,
    PART_CHEST,
    PART_HEAD,
    PART_SHOULDER_L,
    PART_ELBOW_L,
    PART_HAND_L,
    PART_SHOULDER_R,
    PART_ELBOW_R,
    PART_HAND_R,
    PART_HIP_L,
    PART_KNEE_L,
    PART_FOOT_L,
    PART_HIP_R,
    PART_KNEE_R,
    PART_FOOT_R,
    PART_COUNT,
} RagPart;

typedef enum {
    RAGCOL_BODY = 0,
    RAGCOL_PANTS,
    RAGCOL_SKIN,
    RAGCOL_DARK,
    RAGCOL_HELMET,
} RagColorRole;

typedef struct {
    int axis;       // 0 = X, 1 = Y, 2 = Z
    float lo, hi;
    float damping;
    float armature;
} RagJointDef;

typedef struct {
    const char* name;
    int parent;
    float px, py, pz;         // position relative to parent (MuJoCo, Z-up)
    int njoints;
    RagJointDef j[2];
    int capsule;              // 0 = box, 1 = capsule along -Z
    float gx, gy, gz;         // local geom offset (box center or capsule center)
    float hx, hy, hz;         // box half extents | capsule radius, - , half length
    float mass;
    RagColorRole color;
} RagPartDef;

#ifdef NGA_WITH_MUJOCO

// Forward is -Y in MuJoCo (the render transform maps -Y to the game's +Z).
// The proportions mirror the blocky enemy model closely enough that the
// transition from the animated pose to the ragdoll is hard to notice.
static const RagPartDef RAG_PARTS[PART_COUNT] = {
    [PART_PELVIS] = {
        "pelvis", -1, 0, 0, 0, 0, { { 0, 0, 0, 0, 0 }, { 0, 0, 0, 0, 0 } },
        0, 0, 0, 0, 0.17f, 0.11f, 0.10f, 12.0f, RAGCOL_PANTS,
    },
    [PART_CHEST] = {
        "chest", PART_PELVIS, 0, 0, 0.36f, 2,
        { { 0, -0.50f, 0.90f, 0.15f, 0.020f },
          { 2, -0.60f, 0.60f, 0.15f, 0.020f } },
        0, 0, 0, 0.20f, 0.20f, 0.12f, 0.20f, 16.0f, RAGCOL_BODY,
    },
    [PART_HEAD] = {
        "head", PART_CHEST, 0, 0, 0.40f, 2,
        { { 0, -0.60f, 0.60f, 0.10f, 0.010f },
          { 2, -0.70f, 0.70f, 0.10f, 0.010f } },
        0, 0, 0, 0.11f, 0.11f, 0.10f, 0.11f, 5.0f, RAGCOL_SKIN,
    },
    [PART_SHOULDER_L] = {
        "shoulderL", PART_CHEST, 0.25f, 0, 0.28f, 2,
        { { 0, -1.50f, 1.50f, 0.10f, 0.010f },
          { 1, -1.20f, 1.20f, 0.10f, 0.010f } },
        1, 0, 0, -0.15f, 0.055f, 0, 0.15f, 2.5f, RAGCOL_BODY,
    },
    [PART_ELBOW_L] = {
        "elbowL", PART_SHOULDER_L, 0, 0, -0.30f, 1,
        { { 0, -0.10f, 2.30f, 0.08f, 0.008f },
          { 0, 0, 0, 0, 0 } },
        1, 0, 0, -0.14f, 0.050f, 0, 0.14f, 2.0f, RAGCOL_BODY,
    },
    [PART_HAND_L] = {
        "handL", PART_ELBOW_L, 0, 0, -0.28f, 1,
        { { 0, -0.70f, 0.70f, 0.05f, 0.005f },
          { 0, 0, 0, 0, 0 } },
        0, 0, 0, -0.05f, 0.06f, 0.05f, 0.07f, 0.8f, RAGCOL_SKIN,
    },
    [PART_SHOULDER_R] = {
        "shoulderR", PART_CHEST, -0.25f, 0, 0.28f, 2,
        { { 0, -1.50f, 1.50f, 0.10f, 0.010f },
          { 1, -1.20f, 1.20f, 0.10f, 0.010f } },
        1, 0, 0, -0.15f, 0.055f, 0, 0.15f, 2.5f, RAGCOL_BODY,
    },
    [PART_ELBOW_R] = {
        "elbowR", PART_SHOULDER_R, 0, 0, -0.30f, 1,
        { { 0, -0.10f, 2.30f, 0.08f, 0.008f },
          { 0, 0, 0, 0, 0 } },
        1, 0, 0, -0.14f, 0.050f, 0, 0.14f, 2.0f, RAGCOL_BODY,
    },
    [PART_HAND_R] = {
        "handR", PART_ELBOW_R, 0, 0, -0.28f, 1,
        { { 0, -0.70f, 0.70f, 0.05f, 0.005f },
          { 0, 0, 0, 0, 0 } },
        0, 0, 0, -0.05f, 0.06f, 0.05f, 0.07f, 0.8f, RAGCOL_SKIN,
    },
    [PART_HIP_L] = {
        "hipL", PART_PELVIS, 0.13f, 0, -0.10f, 2,
        { { 0, -1.40f, 0.80f, 0.12f, 0.015f },
          { 1, -0.60f, 0.60f, 0.12f, 0.015f } },
        1, 0, 0, -0.22f, 0.070f, 0, 0.22f, 6.0f, RAGCOL_PANTS,
    },
    [PART_KNEE_L] = {
        "kneeL", PART_HIP_L, 0, 0, -0.44f, 1,
        { { 0, -0.05f, 2.30f, 0.10f, 0.010f },
          { 0, 0, 0, 0, 0 } },
        1, 0, 0, -0.205f, 0.060f, 0, 0.205f, 4.0f, RAGCOL_PANTS,
    },
    [PART_FOOT_L] = {
        "footL", PART_KNEE_L, 0, 0, -0.41f, 1,
        { { 0, -0.60f, 0.60f, 0.08f, 0.005f },
          { 0, 0, 0, 0, 0 } },
        0, 0, -0.05f, -0.045f, 0.07f, 0.12f, 0.045f, 1.5f, RAGCOL_DARK,
    },
    [PART_HIP_R] = {
        "hipR", PART_PELVIS, -0.13f, 0, -0.10f, 2,
        { { 0, -1.40f, 0.80f, 0.12f, 0.015f },
          { 1, -0.60f, 0.60f, 0.12f, 0.015f } },
        1, 0, 0, -0.22f, 0.070f, 0, 0.22f, 6.0f, RAGCOL_PANTS,
    },
    [PART_KNEE_R] = {
        "kneeR", PART_HIP_R, 0, 0, -0.44f, 1,
        { { 0, -0.05f, 2.30f, 0.10f, 0.010f },
          { 0, 0, 0, 0, 0 } },
        1, 0, 0, -0.205f, 0.060f, 0, 0.205f, 4.0f, RAGCOL_PANTS,
    },
    [PART_FOOT_R] = {
        "footR", PART_KNEE_R, 0, 0, -0.41f, 1,
        { { 0, -0.60f, 0.60f, 0.08f, 0.005f },
          { 0, 0, 0, 0, 0 } },
        0, 0, -0.05f, -0.045f, 0.07f, 0.12f, 0.045f, 1.5f, RAGCOL_DARK,
    },
};

#endif  // NGA_WITH_MUJOCO

typedef struct {
    bool  active;
    float age;
    float impulseTime;
    double force[3];
    double point[3];
    int    body;
    RagdollStyle style;
    uint32_t seed;
} RagSlot;

struct RagdollWorld {
#ifdef NGA_WITH_MUJOCO
    mjModel* m;
    mjData*  d;
    mjtNum*  scratch;
#endif
    int  maxSlots;
    int  hingeCount;
    int  bodyId[RAGDOLL_MAX_SLOTS][PART_COUNT];
    int  rootQpos[RAGDOLL_MAX_SLOTS];
    int  rootDof[RAGDOLL_MAX_SLOTS];
    int  hingeQpos[RAGDOLL_MAX_SLOTS][RAG_MAX_HINGES];
    int  hingeDof[RAGDOLL_MAX_SLOTS][RAG_MAX_HINGES];
    int  hingeJnt[RAGDOLL_MAX_SLOTS][RAG_MAX_HINGES];
    RagSlot slots[RAGDOLL_MAX_SLOTS];
    double accum;
};

#ifdef NGA_WITH_MUJOCO

static const Quaternion RAG_Q_M = { -0.70710678118654752f, 0.0f, 0.0f,
                                     0.70710678118654752f };

static const char* rag_axis_text(int axis) {
    return axis == 1 ? "0 1 0" : (axis == 2 ? "0 0 1" : "1 0 0");
}

static void rag_indent(FILE* f, int depth) {
    for (int i = 0; i < depth; i++) fputs("  ", f);
}

static float rag_rand01(uint32_t* state) {
    *state = (*state * 1664525u) + 1013904223u;
    return (float)((*state >> 8) & 0xFFFFFFu) / 16777216.0f;
}

static void rag_write_body(FILE* f, int slot, int part, int depth) {
    const RagPartDef* p = &RAG_PARTS[part];
    float px = p->px, py = p->py, pz = p->pz;
    if (part == PART_PELVIS) {
        // Park every slot far above the world until it is spawned. Inactive
        // slots are reset to this pose before each step, so they never fall
        // into the collision world or generate contacts.
        px = 0.0f;
        py = 0.0f;
        pz = 1000.0f + (float)slot * 3.0f;
    }

    rag_indent(f, depth);
    fprintf(f, "<body name=\"r%d_%s\" pos=\"%.4f %.4f %.4f\">\n",
            slot, p->name, px, py, pz);
    if (part == PART_PELVIS) {
        rag_indent(f, depth + 1);
        fprintf(f, "<freejoint name=\"r%d_root\"/>\n", slot);
    }

    unsigned contype = 1u << (2 + slot);
    unsigned conaffinity = 1u | contype;
    for (int j = 0; j < p->njoints; j++) {
        const RagJointDef* jd = &p->j[j];
        rag_indent(f, depth + 1);
        fprintf(f,
                "<joint name=\"r%d_%s_j%d\" type=\"hinge\" axis=\"%s\" "
                "range=\"%.4f %.4f\" damping=\"%.4f\" armature=\"%.4f\"/>\n",
                slot, p->name, j, rag_axis_text(jd->axis),
                jd->lo, jd->hi, jd->damping, jd->armature);
    }

    rag_indent(f, depth + 1);
    if (p->capsule) {
        fprintf(f,
                "<geom name=\"r%d_%s_g\" type=\"capsule\" "
                "fromto=\"0 0 0 0 0 %.4f\" size=\"%.4f\" mass=\"%.3f\" "
                "contype=\"%u\" conaffinity=\"%u\" "
                "friction=\"0.9 0.005 0.0001\"/>\n",
                slot, p->name, -2.0f * p->hz, p->hx,
                p->mass, contype, conaffinity);
    } else {
        fprintf(f,
                "<geom name=\"r%d_%s_g\" type=\"box\" "
                "pos=\"%.4f %.4f %.4f\" size=\"%.4f %.4f %.4f\" mass=\"%.3f\" "
                "contype=\"%u\" conaffinity=\"%u\" "
                "friction=\"0.9 0.005 0.0001\"/>\n",
                slot, p->name, p->gx, p->gy, p->gz,
                p->hx, p->hy, p->hz,
                p->mass, contype, conaffinity);
    }

    for (int child = 0; child < PART_COUNT; child++) {
        if (RAG_PARTS[child].parent == part)
            rag_write_body(f, slot, child, depth + 1);
    }

    rag_indent(f, depth);
    fputs("</body>\n", f);
}

static bool rag_write_model(FILE* f, const WorldMap* world, int slots) {
    fputs("<mujoco model=\"nga_ragdoll\">\n", f);
    fputs("  <compiler angle=\"radian\"/>\n", f);
    fprintf(f,
            "  <option timestep=\"%.4f\" integrator=\"implicitfast\" "
            "gravity=\"0 0 -9.81\" iterations=\"50\"/>\n", RAG_TIMESTEP);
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
                "friction=\"0.9 0.005 0.0001\" "
                "contype=\"1\" conaffinity=\"0\"/>\n",
                i, b->center.x, -b->center.z, b->center.y,
                b->halfExtents.x, b->halfExtents.z, b->halfExtents.y);
    }

    for (int s = 0; s < slots; s++) rag_write_body(f, s, PART_PELVIS, 2);

    fputs("  </worldbody>\n", f);
    fputs("</mujoco>\n", f);
    return true;
}

static bool rag_load_ids(RagdollWorld* rw) {
    rw->hingeCount = 0;
    for (int s = 0; s < rw->maxSlots; s++) {
        char name[96];

        snprintf(name, sizeof(name), "r%d_root", s);
        int root = mj_name2id(rw->m, mjOBJ_JOINT, name);
        if (root < 0) {
            TraceLog(LOG_WARNING, "RAGDOLL: missing joint %s", name);
            return false;
        }
        rw->rootQpos[s] = rw->m->jnt_qposadr[root];
        rw->rootDof[s] = rw->m->jnt_dofadr[root];

        for (int p = 0; p < PART_COUNT; p++) {
            snprintf(name, sizeof(name), "r%d_%s", s, RAG_PARTS[p].name);
            int body = mj_name2id(rw->m, mjOBJ_BODY, name);
            if (body < 0) {
                TraceLog(LOG_WARNING, "RAGDOLL: missing body %s", name);
                return false;
            }
            rw->bodyId[s][p] = body;
        }

        int h = 0;
        for (int p = 0; p < PART_COUNT; p++) {
            for (int k = 0; k < RAG_PARTS[p].njoints; k++) {
                snprintf(name, sizeof(name), "r%d_%s_j%d", s,
                         RAG_PARTS[p].name, k);
                int jid = mj_name2id(rw->m, mjOBJ_JOINT, name);
                if (jid < 0 || h >= RAG_MAX_HINGES) {
                    TraceLog(LOG_WARNING, "RAGDOLL: missing joint %s", name);
                    return false;
                }
                rw->hingeQpos[s][h] = rw->m->jnt_qposadr[jid];
                rw->hingeDof[s][h] = rw->m->jnt_dofadr[jid];
                rw->hingeJnt[s][h] = jid;
                h++;
            }
        }
        if (s == 0) rw->hingeCount = h;
        else if (h != rw->hingeCount) {
            TraceLog(LOG_WARNING, "RAGDOLL: inconsistent joint counts");
            return false;
        }
    }
    return true;
}

static void rag_park_slot(RagdollWorld* rw, int slot) {
    mjtNum* q = rw->d->qpos + rw->rootQpos[slot];
    q[0] = 0.0;
    q[1] = 0.0;
    q[2] = 1000.0 + (double)slot * 3.0;
    q[3] = 1.0;
    q[4] = 0.0;
    q[5] = 0.0;
    q[6] = 0.0;

    mjtNum* v = rw->d->qvel + rw->rootDof[slot];
    for (int i = 0; i < 6; i++) v[i] = 0.0;

    for (int h = 0; h < rw->hingeCount; h++) {
        rw->d->qpos[rw->hingeQpos[slot][h]] = 0.0;
        rw->d->qvel[rw->hingeDof[slot][h]] = 0.0;
    }
}

static void rag_set_pose(RagdollWorld* rw, int slot, Vector3 feet, float yaw,
                         uint32_t seed) {
    mjtNum* q = rw->d->qpos + rw->rootQpos[slot];
    q[0] = feet.x;
    q[1] = -feet.z;
    q[2] = feet.y + RAG_PELVIS_HEIGHT;
    float half = yaw * 0.5f;
    q[3] = cosf(half);
    q[4] = 0.0;
    q[5] = 0.0;
    q[6] = sinf(half);

    mjtNum* v = rw->d->qvel + rw->rootDof[slot];
    for (int i = 0; i < 6; i++) v[i] = 0.0;

    uint32_t rng = seed ? seed : 0x9E3779B9u;
    for (int h = 0; h < rw->hingeCount; h++) {
        int jid = rw->hingeJnt[slot][h];
        float a = (rag_rand01(&rng) - 0.5f) * 0.12f;
        if (jid >= 0 && rw->m->jnt_limited[jid]) {
            float lo = (float)rw->m->jnt_range[2 * jid];
            float hi = (float)rw->m->jnt_range[2 * jid + 1];
            a = ClampF(a, lo, hi);
        }
        rw->d->qpos[rw->hingeQpos[slot][h]] = a;
        rw->d->qvel[rw->hingeDof[slot][h]] = 0.0;
    }
}

RagdollWorld* Ragdoll_Create(const WorldMap* world, int slots) {
    if (!world) return NULL;
    if (slots < 1) slots = 1;
    if (slots > RAGDOLL_MAX_SLOTS) slots = RAGDOLL_MAX_SLOTS;

    RagdollWorld* rw = (RagdollWorld*)calloc(1, sizeof(*rw));
    if (!rw) return NULL;
    rw->maxSlots = slots;

    char path[768];
    const char* dir = GetApplicationDirectory();
    size_t dl = dir ? strlen(dir) : 0;
    const char* sep = (dl > 0 && dir[dl - 1] == '/') ? "" : "/";
    snprintf(path, sizeof(path), "%s%snga_ragdoll_%08x.xml",
             dir ? dir : "/tmp", sep,
             (unsigned)(GetTime() * 1000.0) ^ (unsigned)(uintptr_t)world);

    FILE* f = fopen(path, "wb");
    if (!f) {
        snprintf(path, sizeof(path), "/tmp/nga_ragdoll_%08x.xml",
                 (unsigned)(GetTime() * 1000.0) ^ (unsigned)(uintptr_t)world);
        f = fopen(path, "wb");
    }
    if (!f) {
        TraceLog(LOG_WARNING, "RAGDOLL: cannot write model file");
        free(rw);
        return NULL;
    }
    rag_write_model(f, world, slots);
    fclose(f);

    char err[2048] = "";
    double t0 = GetTime();
    rw->m = mj_loadXML(path, NULL, err, sizeof(err));
    remove(path);
    if (!rw->m) {
        TraceLog(LOG_WARNING, "RAGDOLL: MuJoCo model load failed: %s", err);
        free(rw);
        return NULL;
    }
    rw->d = mj_makeData(rw->m);
    rw->scratch = (mjtNum*)malloc((size_t)rw->m->nv * sizeof(mjtNum));
    if (!rw->d || !rw->scratch || !rag_load_ids(rw)) {
        TraceLog(LOG_WARNING, "RAGDOLL: MuJoCo data/init failed");
        if (rw->scratch) free(rw->scratch);
        if (rw->d) mj_deleteData(rw->d);
        mj_deleteModel(rw->m);
        free(rw);
        return NULL;
    }

    for (int s = 0; s < slots; s++) {
        rw->slots[s].active = false;
        rw->slots[s].body = rw->bodyId[s][PART_CHEST];
        rag_park_slot(rw, s);
    }
    mj_forward(rw->m, rw->d);

    TraceLog(LOG_INFO,
             "RAGDOLL: MuJoCo %s model: %d slots, %d bodies, %d boxes, "
             "nq=%d nv=%d in %.1f ms",
             mj_versionString(), slots, rw->m->nbody, world->boxCount,
             rw->m->nq, rw->m->nv, (GetTime() - t0) * 1000.0);
    return rw;
}

RagdollWorld* Ragdoll_Rebuild(RagdollWorld* rw, const WorldMap* world) {
    int slots = rw ? rw->maxSlots : RAGDOLL_MAX_SLOTS;
    RagdollWorld* nw = Ragdoll_Create(world, slots);
    if (!nw) return rw;
    Ragdoll_Destroy(rw);
    return nw;
}

void Ragdoll_Destroy(RagdollWorld* rw) {
    if (!rw) return;
    if (rw->scratch) free(rw->scratch);
    if (rw->d) mj_deleteData(rw->d);
    if (rw->m) mj_deleteModel(rw->m);
    free(rw);
}

int Ragdoll_Spawn(RagdollWorld* rw, Vector3 feet, float yaw, Vector3 hitPos,
                  Vector3 impulseDir, float strength, const RagdollStyle* style,
                  uint32_t seed) {
    if (!rw) return -1;

    int slot = -1;
    for (int s = 0; s < rw->maxSlots; s++) {
        if (!rw->slots[s].active) { slot = s; break; }
    }
    if (slot < 0) {
        float oldest = -1.0f;
        for (int s = 0; s < rw->maxSlots; s++) {
            if (rw->slots[s].age > oldest) {
                oldest = rw->slots[s].age;
                slot = s;
            }
        }
    }
    if (slot < 0) return -1;

    RagSlot* sl = &rw->slots[slot];
    sl->active = true;
    sl->age = 0.0f;
    sl->impulseTime = RAG_IMPULSE_TIME;
    sl->seed = seed;
    if (style) sl->style = *style;
    else {
        sl->style = (RagdollStyle){
            .body = (Color){ 52, 82, 138, 255 },
            .pants = (Color){ 38, 42, 52, 255 },
            .skin = (Color){ 214, 168, 128, 255 },
            .dark = (Color){ 18, 20, 26, 255 },
            .helmet = (Color){ 58, 60, 58, 255 },
            .hasHelmet = false,
        };
    }

    rag_set_pose(rw, slot, feet, yaw, seed);
    mj_forward(rw->m, rw->d);

    double hx = hitPos.x, hy = -hitPos.z, hz = hitPos.y;
    int best = rw->bodyId[slot][PART_CHEST];
    double bestD = 1e30;
    for (int p = 0; p < PART_COUNT; p++) {
        int b = rw->bodyId[slot][p];
        double dx = rw->d->xpos[3 * b] - hx;
        double dy = rw->d->xpos[3 * b + 1] - hy;
        double dz = rw->d->xpos[3 * b + 2] - hz;
        double d = dx * dx + dy * dy + dz * dz;
        if (d < bestD) { bestD = d; best = b; }
    }
    sl->body = best;
    sl->point[0] = hx;
    sl->point[1] = hy;
    sl->point[2] = hz;

    double dx = impulseDir.x, dy = -impulseDir.z, dz = impulseDir.y;
    double len = sqrt(dx * dx + dy * dy + dz * dz);
    if (len < 1e-5 || !isfinite(len)) {
        dx = 0.0; dy = 1.0; dz = 0.0;
        len = 1.0;
    }
    dx /= len; dy /= len; dz /= len;

    float s = ClampF(strength, 0.0f, 400.0f);
    double fmag = (double)s / RAG_IMPULSE_TIME;
    if (fmag > 15000.0) fmag = 15000.0;
    sl->force[0] = dx * fmag;
    sl->force[1] = dy * fmag;
    sl->force[2] = dz * fmag;
    TraceLog(LOG_INFO, "RAGDOLL: slot %d spawned at %.1f %.1f %.1f (impulse %.0f N*s)",
             slot, feet.x, feet.y, feet.z, (double)s);
    return slot;
}

void Ragdoll_Update(RagdollWorld* rw, float dt) {
    if (!rw) return;
    int active = 0;
    for (int s = 0; s < rw->maxSlots; s++) if (rw->slots[s].active) active++;
    if (active == 0) return;

    double step = rw->m->opt.timestep;
    if (step <= 0.0) step = RAG_TIMESTEP;
    rw->accum += ClampF(dt, 0.0f, 0.05f);
    int nsteps = 0;
    while (rw->accum >= step && nsteps < 24) {
        for (int s = 0; s < rw->maxSlots; s++) {
            if (!rw->slots[s].active) rag_park_slot(rw, s);
        }
        memset(rw->d->qfrc_applied, 0, (size_t)rw->m->nv * sizeof(mjtNum));

        for (int s = 0; s < rw->maxSlots; s++) {
            RagSlot* sl = &rw->slots[s];
            if (!sl->active || sl->impulseTime <= 0.0f) continue;
            mjtNum zero[3] = { 0.0, 0.0, 0.0 };
            // mj_applyFT only writes the DOFs its Jacobian touches and leaves
            // the rest untouched, so the accumulator must be zeroed first.
            memset(rw->scratch, 0, (size_t)rw->m->nv * sizeof(mjtNum));
            mj_applyFT(rw->m, rw->d, sl->force, zero, sl->point, sl->body,
                       rw->scratch);
            for (int i = 0; i < rw->m->nv; i++)
                rw->d->qfrc_applied[i] += rw->scratch[i];
            sl->impulseTime -= (float)step;
        }

        mj_step(rw->m, rw->d);
        rw->accum -= step;
        nsteps++;
    }
    if (rw->accum > step * 4.0) rw->accum = 0.0;

    for (int s = 0; s < rw->maxSlots; s++) {
        RagSlot* sl = &rw->slots[s];
        if (!sl->active) continue;
        sl->age += dt;
        if (sl->age >= RAG_LIFE) {
            sl->active = false;
            sl->impulseTime = 0.0f;
        }
    }
}

static Color rag_color_for(const RagdollStyle* st, RagColorRole role) {
    switch (role) {
    case RAGCOL_PANTS:  return st->pants;
    case RAGCOL_SKIN:   return st->skin;
    case RAGCOL_DARK:   return st->dark;
    case RAGCOL_HELMET: return st->helmet;
    case RAGCOL_BODY:
    default:            return st->body;
    }
}

static void rag_draw_box(Vector3 pos, Quaternion q, Vector3 size, Color color) {
    Matrix m = QuaternionToMatrix(q);
    m.m12 = pos.x;
    m.m13 = pos.y;
    m.m14 = pos.z;
    rlPushMatrix();
    rlMultMatrixf(MatrixToFloatV(m).v);
    DrawCubeV((Vector3){ 0.0f, 0.0f, 0.0f }, size, color);
    rlPopMatrix();
}

void Ragdoll_Draw(const RagdollWorld* rw, bool lit, float time) {
    (void)lit;
    (void)time;
    if (!rw) return;

    for (int s = 0; s < rw->maxSlots; s++) {
        const RagSlot* sl = &rw->slots[s];
        if (!sl->active) continue;
        float alpha = 1.0f;
        if (sl->age > RAG_LIFE - RAG_FADE)
            alpha = ClampF((RAG_LIFE - sl->age) / RAG_FADE, 0.0f, 1.0f);
        if (alpha <= 0.01f) continue;

        for (int p = 0; p < PART_COUNT; p++) {
            const RagPartDef* def = &RAG_PARTS[p];
            int b = rw->bodyId[s][p];
            const mjtNum* xp = &rw->d->xpos[3 * b];
            const mjtNum* xq = &rw->d->xquat[4 * b];

            Quaternion qm = { (float)xq[1], (float)xq[2], (float)xq[3],
                              (float)xq[0] };
            Quaternion qr = QuaternionMultiply(RAG_Q_M, qm);
            qr = QuaternionNormalize(qr);

            Vector3 base = { (float)xp[0], (float)xp[2], (float)-xp[1] };
            Vector3 local = { def->gx, def->gy, def->gz };
            Vector3 off = Vector3RotateByQuaternion(local, qr);
            Vector3 pos = Vector3Add(base, off);
            Vector3 size = { 2.0f * def->hx,
                             2.0f * (def->capsule ? def->hx : def->hy),
                             2.0f * def->hz };
            Color col = rag_color_for(&sl->style, def->color);
            col.a = (unsigned char)(255.0f * alpha);
            rag_draw_box(pos, qr, size, col);
        }

        if (sl->style.hasHelmet) {
            int b = rw->bodyId[s][PART_HEAD];
            const mjtNum* xp = &rw->d->xpos[3 * b];
            const mjtNum* xq = &rw->d->xquat[4 * b];
            Quaternion qm = { (float)xq[1], (float)xq[2], (float)xq[3],
                              (float)xq[0] };
            Quaternion qr = QuaternionNormalize(QuaternionMultiply(RAG_Q_M, qm));
            Vector3 base = { (float)xp[0], (float)xp[2], (float)-xp[1] };
            Vector3 local = { 0.0f, 0.0f, 0.20f };
            Vector3 pos = Vector3Add(base, Vector3RotateByQuaternion(local, qr));
            Vector3 size = { 0.26f, 0.24f, 0.10f };
            Color col = sl->style.helmet;
            col.a = (unsigned char)(255.0f * alpha);
            rag_draw_box(pos, qr, size, col);
        }
    }
}

void Ragdoll_Clear(RagdollWorld* rw) {
    if (!rw) return;
    for (int s = 0; s < rw->maxSlots; s++) {
        rw->slots[s].active = false;
        rw->slots[s].impulseTime = 0.0f;
        rw->slots[s].age = 0.0f;
        rag_park_slot(rw, s);
    }
    mj_forward(rw->m, rw->d);
}

int Ragdoll_ActiveCount(const RagdollWorld* rw) {
    if (!rw) return 0;
    int n = 0;
    for (int s = 0; s < rw->maxSlots; s++) if (rw->slots[s].active) n++;
    return n;
}

float Ragdoll_Raycast(const RagdollWorld* rw, Ray ray, float maxDist,
                      int* outSlot, int* outPart, Vector3* outPoint,
                      Vector3* outNormal) {
    if (!rw || maxDist <= 0.0f) return -1.0f;
    Vector3 dir = Vector3Normalize(ray.direction);
    if (Vector3LengthSqr(dir) < 0.5f) return -1.0f;

    float best = maxDist;
    int bestSlot = -1, bestPart = -1;
    Vector3 bestPoint = { 0 }, bestNormal = { 0 };

    for (int s = 0; s < rw->maxSlots; s++) {
        if (!rw->slots[s].active) continue;
        for (int p = 0; p < PART_COUNT; p++) {
            const RagPartDef* def = &RAG_PARTS[p];
            int b = rw->bodyId[s][p];

            // Match Ragdoll_Draw exactly: body frame -> game frame with the
            // same RAG_Q_M rotation, then offset the geom centre in the
            // rotated local frame.
            Quaternion qm = {
                (float)rw->d->xquat[4 * b + 1],
                (float)rw->d->xquat[4 * b + 2],
                (float)rw->d->xquat[4 * b + 3],
                (float)rw->d->xquat[4 * b],
            };
            Quaternion q = QuaternionNormalize(QuaternionMultiply(RAG_Q_M, qm));
            Quaternion inv = { -q.x, -q.y, -q.z, q.w };

            Vector3 base = {
                (float)rw->d->xpos[3 * b],
                (float)rw->d->xpos[3 * b + 2],
                (float)-rw->d->xpos[3 * b + 1],
            };
            Vector3 c = { def->gx, def->gy, def->gz };
            Vector3 center = Vector3Add(base, Vector3RotateByQuaternion(c, q));

            Vector3 lo = Vector3RotateByQuaternion(
                Vector3Subtract(ray.position, center), inv);
            Vector3 ld = Vector3RotateByQuaternion(dir, inv);
            Ray local = { lo, ld };

            Vector3 h;
            if (def->capsule) {
                h = (Vector3){ def->hx, def->hx, def->hz };
            } else {
                h = (Vector3){ def->hx, def->hy, def->hz };
            }
            if (h.x < 0.005f || h.z < 0.005f) continue;

            RayCollision rc = GetRayCollisionBox(
                local, (BoundingBox){ Vector3Negate(h), h });
            if (rc.hit && rc.distance < best) {
                best = rc.distance;
                bestSlot = s;
                bestPart = p;
                bestPoint = Vector3Add(ray.position,
                                       Vector3Scale(dir, rc.distance));
                bestNormal = Vector3RotateByQuaternion(rc.normal, q);
            }
        }
    }

    if (bestSlot < 0) return -1.0f;
    if (outSlot) *outSlot = bestSlot;
    if (outPart) *outPart = bestPart;
    if (outPoint) *outPoint = bestPoint;
    if (outNormal) *outNormal = bestNormal;
    return best;
}

bool Ragdoll_ApplyImpulse(RagdollWorld* rw, int slot, Vector3 hitPos,
                          Vector3 impulseDir, float strength) {
    if (!rw || slot < 0 || slot >= rw->maxSlots) return false;
    RagSlot* sl = &rw->slots[slot];
    if (!sl->active) return false;

    double hx = hitPos.x, hy = -hitPos.z, hz = hitPos.y;
    int best = rw->bodyId[slot][PART_CHEST];
    double bestD = 1e30;
    for (int p = 0; p < PART_COUNT; p++) {
        int b = rw->bodyId[slot][p];
        double dx = rw->d->xpos[3 * b] - hx;
        double dy = rw->d->xpos[3 * b + 1] - hy;
        double dz = rw->d->xpos[3 * b + 2] - hz;
        double d = dx * dx + dy * dy + dz * dz;
        if (d < bestD) { bestD = d; best = b; }
    }

    double dx = impulseDir.x, dy = -impulseDir.z, dz = impulseDir.y;
    double len = sqrt(dx * dx + dy * dy + dz * dz);
    if (len < 1e-5 || !isfinite(len)) {
        dx = 0.0; dy = 0.0; dz = 1.0;
        len = 1.0;
    }
    dx /= len; dy /= len; dz /= len;

    float s = ClampF(strength, 0.0f, 400.0f);
    double fmag = (double)s / RAG_IMPULSE_TIME;
    if (fmag > 15000.0) fmag = 15000.0;

    sl->body = best;
    sl->point[0] = hx;
    sl->point[1] = hy;
    sl->point[2] = hz;
    sl->force[0] = dx * fmag;
    sl->force[1] = dy * fmag;
    sl->force[2] = dz * fmag;
    sl->impulseTime = RAG_IMPULSE_TIME;
    return true;
}

bool Ragdoll_DebugPelvis(const RagdollWorld* rw, int slot, Vector3* out) {
    if (!rw || slot < 0 || slot >= rw->maxSlots || !rw->slots[slot].active)
        return false;
    int b = rw->bodyId[slot][PART_PELVIS];
    if (out) {
        out->x = (float)rw->d->xpos[3 * b];
        out->y = (float)rw->d->xpos[3 * b + 2];
        out->z = (float)-rw->d->xpos[3 * b + 1];
    }
    return true;
}

// World AABB for one simulated part. Box geoms and capsules are both reduced
// to their local AABB, then rotated by MuJoCo's body frame so fallen limbs
// keep their pose in the shadow. MuJoCo is Z-up and faces -Y; game space maps
// (x, y, z) -> (x, z, -y).
static void rag_part_shadow_box(const RagdollWorld* rw, int slot, int part,
                                Box* out) {
    int b = rw->bodyId[slot][part];
    const RagPartDef* p = &RAG_PARTS[part];
    float lc[3], lh[3];
    if (p->capsule) {
        lc[0] = 0.0f; lc[1] = 0.0f; lc[2] = -p->hz;
        lh[0] = p->hx; lh[1] = p->hx; lh[2] = p->hz + p->hx;
    } else {
        lc[0] = p->gx; lc[1] = p->gy; lc[2] = p->gz;
        lh[0] = p->hx; lh[1] = p->hy; lh[2] = p->hz;
    }
    const mjtNum* xp = &rw->d->xpos[3 * b];
    const mjtNum* xm = &rw->d->xmat[9 * b];
    float c[3], h[3];
    for (int i = 0; i < 3; i++) {
        c[i] = (float)(xp[i] + xm[i * 3 + 0] * lc[0] +
                       xm[i * 3 + 1] * lc[1] + xm[i * 3 + 2] * lc[2]);
        h[i] = (float)(fabs(xm[i * 3 + 0]) * lh[0] +
                       fabs(xm[i * 3 + 1]) * lh[1] +
                       fabs(xm[i * 3 + 2]) * lh[2]);
    }
    out->center = (Vector3){ c[0], c[2], -c[1] };
    out->halfExtents = (Vector3){ h[0], h[2], h[1] };
    out->color = (Color){ 0, 0, 0, 255 };
}

int Ragdoll_GatherShadowBoxes(const RagdollWorld* rw, int slot, Box* out,
                              int max) {
    if (!rw || !out || max <= 0 || slot < 0 || slot >= rw->maxSlots ||
        !rw->slots[slot].active)
        return 0;
    static const int kParts[] = {
        PART_PELVIS, PART_CHEST, PART_HEAD,
        PART_HIP_L, PART_HIP_R, PART_KNEE_L, PART_KNEE_R,
    };
    int n = 0;
    for (int i = 0; i < (int)(sizeof(kParts) / sizeof(kParts[0])) && n < max;
         i++) {
        Box box;
        rag_part_shadow_box(rw, slot, kParts[i], &box);
        if (!isfinite(box.center.x) || !isfinite(box.center.y) ||
            !isfinite(box.center.z) || !isfinite(box.halfExtents.x) ||
            !isfinite(box.halfExtents.y) || !isfinite(box.halfExtents.z))
            continue;
        out[n++] = box;
    }
    return n;
}

#else // !NGA_WITH_MUJOCO

RagdollWorld* Ragdoll_Create(const WorldMap* world, int slots) {
    (void)world;
    (void)slots;
    return NULL;
}

RagdollWorld* Ragdoll_Rebuild(RagdollWorld* rw, const WorldMap* world) {
    (void)world;
    return rw;
}

void Ragdoll_Destroy(RagdollWorld* rw) { (void)rw; }

int Ragdoll_Spawn(RagdollWorld* rw, Vector3 feet, float yaw, Vector3 hitPos,
                  Vector3 impulseDir, float strength, const RagdollStyle* style,
                  uint32_t seed) {
    (void)rw; (void)feet; (void)yaw; (void)hitPos; (void)impulseDir;
    (void)strength; (void)style; (void)seed;
    return -1;
}

void Ragdoll_Update(RagdollWorld* rw, float dt) { (void)rw; (void)dt; }
void Ragdoll_Draw(const RagdollWorld* rw, bool lit, float time) {
    (void)rw; (void)lit; (void)time;
}
void Ragdoll_Clear(RagdollWorld* rw) { (void)rw; }
int Ragdoll_ActiveCount(const RagdollWorld* rw) { (void)rw; return 0; }
float Ragdoll_Raycast(const RagdollWorld* rw, Ray ray, float maxDist,
                      int* outSlot, int* outPart, Vector3* outPoint,
                      Vector3* outNormal) {
    (void)rw; (void)ray; (void)maxDist; (void)outSlot; (void)outPart;
    (void)outPoint; (void)outNormal;
    return -1.0f;
}
bool Ragdoll_ApplyImpulse(RagdollWorld* rw, int slot, Vector3 hitPos,
                          Vector3 impulseDir, float strength) {
    (void)rw; (void)slot; (void)hitPos; (void)impulseDir; (void)strength;
    return false;
}
bool Ragdoll_DebugPelvis(const RagdollWorld* rw, int slot, Vector3* out) {
    (void)rw; (void)slot; (void)out;
    return false;
}
int Ragdoll_GatherShadowBoxes(const RagdollWorld* rw, int slot, Box* out,
                              int max) {
    (void)rw; (void)slot; (void)out; (void)max;
    return 0;
}

#endif // NGA_WITH_MUJOCO
