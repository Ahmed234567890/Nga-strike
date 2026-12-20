#include "player/weapon.h"

void Weapon_Init(Weapon* w, int count) {
    Weapon defs[WEAPON_COUNT] = {
        // semi-auto: one click = one shot (autoFire=false)
        { "PISTOL", 12, 12, 96, 96, 0.16f, 1.2f, 34.0f, 95.0f,
          0.012f, 0.009f, 0.07f, 55.0f, 0.75f, 0.012f, 0.003f, 90.0f, false, false },
        { "AKR", 30, 30, 180, 180, 0.105f, 2.0f, 26.0f, 78.0f,
          0.016f, 0.010f, 0.085f, 48.0f, 0.55f, 0.022f, 0.008f, 100.0f, true, false },
        { "SNIPER", 5, 5, 25, 25, 1.25f, 2.6f, 120.0f, 400.0f,
          0.05f, 0.018f, 0.22f, 18.0f, 0.25f, 0.03f, 0.0008f, 220.0f, false, true },
        // pump shotgun: 8 pellets per shot, brutal up close, falls off hard
        { "SHOTGUN", 6, 6, 36, 36, 0.85f, 2.4f, 13.0f, 18.0f,
          0.055f, 0.020f, 0.16f, 60.0f, 0.35f, 0.085f, 0.060f, 60.0f, false, false },
    };
    int n = count < WEAPON_COUNT ? count : WEAPON_COUNT;
    for (int i = 0; i < n; i++) w[i] = defs[i];
}

float Weapon_ReloadTime(const Weapon* w, bool empty) {
    return empty ? w->reloadTime * 1.25f : w->reloadTime;
}

static float Smooth(float t) { t = ClampF(t, 0, 1); return t * t * (3 - 2 * t); }
static float Phase(float t, float a, float b) { return Smooth((t - a) / (b - a)); }

// Reload staging in normalised animation-clock space (0..1 across the whole
// reload). A tactical reload swaps the magazine and returns to the grip; an
// empty reload uses the extra time for a real charging-handle / slide cycle.
typedef struct {
    float reach, grab, release, clear, belt, raise, well, insert, slap;
    float charge, chargePeak, chargeRelease;
} ReloadBeats;

static const ReloadBeats RELOAD_TACTICAL = {
    0.05f, 0.14f, 0.20f, 0.32f, 0.44f, 0.56f,
    0.74f, 0.81f, 0.87f, 0.0f, 0.0f, 0.0f,
};
static const ReloadBeats RELOAD_EMPTY = {
    0.03f, 0.10f, 0.16f, 0.27f, 0.38f, 0.49f,
    0.64f, 0.70f, 0.75f, 0.81f, 0.90f, 0.96f,
};

static ReloadBeats ReloadBeats_Get(bool empty) {
    return empty ? RELOAD_EMPTY : RELOAD_TACTICAL;
}

bool Weapon_ReloadSeatCrossed(float prevT, float newT, bool empty) {
    float at = ReloadBeats_Get(empty).insert;
    return prevT < at && newT >= at;
}

bool Weapon_ReloadChargeCrossed(float prevT, float newT) {
    return prevT < RELOAD_EMPTY.charge && newT >= RELOAD_EMPTY.charge;
}

float Weapon_ReloadSeatTime(bool empty) {
    return ReloadBeats_Get(empty).insert;
}

float Weapon_ReloadChargeTime(bool empty) {
    return empty ? RELOAD_EMPTY.charge : 1.0f;
}

// Animation clock for idle micro-motion (set once per frame by Weapon_DrawViewmodel).
static float s_animTime = 0.0f;
// 0..1 ADS blend, used to drop viewmodel parts the camera would clip into.
static float s_adsBlend = 0.0f;

// Keyframed support-hand path in gun-local space; smoothstep between keys,
// plus a tiny per-segment bulge so hand moves read springy instead of linear.
typedef struct { float t; Vector3 p; } HandKey;
static Vector3 HandPath(const HandKey* k, int n, float t) {
    if (t <= k[0].t) return k[0].p;
    for (int i = 0; i < n - 1; i++) {
        if (t <= k[i + 1].t) {
            float f = ClampF((t - k[i].t) / (k[i + 1].t - k[i].t), 0.0f, 1.0f);
            Vector3 d = Vector3Subtract(k[i + 1].p, k[i].p);
            float len = Vector3Length(d);
            Vector3 p = Vector3Lerp(k[i].p, k[i + 1].p, Smooth(f));
            if (len > 0.05f)
                p = Vector3Add(p, Vector3Scale(d, sinf(f * PI) * 0.055f / len));
            return p;
        }
    }
    return k[n - 1].p;
}

// ---------------------------------------------------------------------------
// Shared viewmodel palette and blocky part helpers.
// ---------------------------------------------------------------------------
static const Color C_SKIN      = { 214, 164, 124, 255 };
static const Color C_SKIN_LIT  = { 232, 186, 146, 255 };
static const Color C_SKIN_DARK = { 174, 124,  90, 255 };
static const Color C_NAIL      = { 238, 206, 178, 255 };
static const Color C_SLEEVE    = {  58,  66,  52, 255 };
static const Color C_CUFF      = {  30,  34,  28, 255 };
static const Color C_STEEL     = {  96, 100, 106, 255 };
static const Color C_STEEL_LIT = { 132, 136, 142, 255 };
static const Color C_STEEL_DK  = {  54,  58,  64, 255 };
static const Color C_GUN       = {  46,  49,  54, 255 };
static const Color C_GUN_LIT   = {  64,  68,  74, 255 };
static const Color C_GUN_DK    = {  20,  22,  26, 255 };
static const Color C_BLACK     = {   9,  10,  12, 255 };
static const Color C_WOOD      = { 104,  66,  38, 255 };
static const Color C_WOOD_LIT  = { 126,  84,  50, 255 };
static const Color C_WOOD_DK   = {  70,  42,  22, 255 };
static const Color C_BRASS     = { 214, 172,  82, 255 };
static const Color C_TRITIUM   = { 150, 255, 130, 255 };
static const Color C_LENS      = {  60, 110, 160, 255 };
static const Color C_LENS_DARK = {  26,  34,  46, 255 };

static void Part(Vector3 c, Vector3 s, Color col) { DrawCubeV(c, s, col); }
static void Cyl(Vector3 a, Vector3 b, float r1, float r2, Color col) {
    DrawCylinderEx(a, b, r1, r2, 10, col);
}

// A hand made of a palm plus four two-segment fingers and a two-segment
// thumb. Everything is axis aligned in gun-local space, but the stacked,
// offset segments read as knuckles instead of one cube.
typedef struct {
    Vector3 palm;
    Vector3 palmSize;
    Vector3 knuckle;
    Vector3 stackStep;
    int     fingers;
    Vector3 seg1;
    Vector3 seg2;
    Vector3 thumbA;
    Vector3 thumbB;
    Vector3 wrist;
    Vector3 anchor;
    float   fingerTh;
    float   armTh;
    float   curl;        // 0 straight .. 1 wrapped around the grip
    float   triggerPull; // extra curl on the index finger (0..1)
} HandSpec;

static void DrawHandSpec(const HandSpec* h) {
    Part(h->palm, h->palmSize, C_SKIN);
    // Heel of the palm: a darker, slightly narrower block gives the hand a
    // wrist end instead of reading as one floating cube.
    Part(Vector3Add(h->palm, (Vector3){ 0, -h->palmSize.y * 0.42f,
                                        -h->palmSize.z * 0.10f }),
         (Vector3){ h->palmSize.x * 0.84f, h->palmSize.y * 0.28f,
                    h->palmSize.z * 0.80f }, C_SKIN_DARK);
    // knuckle ridge across the back of the hand
    Part(Vector3Add(h->palm, (Vector3){ 0, h->palmSize.y * 0.34f,
                                        h->palmSize.z * 0.30f }),
         (Vector3){ h->palmSize.x * 0.92f, h->palmSize.y * 0.18f,
                    h->palmSize.z * 0.24f }, C_SKIN_LIT);

    // Four fingers, each curling over two joints. The index finger takes the
    // trigger pull on top of the grip curl.
    for (int i = 0; i < h->fingers; i++) {
        Vector3 base = Vector3Add(h->knuckle, Vector3Scale(h->stackStep, (float)i));
        float curl = h->curl;
        if (i == 0) curl = ClampF(curl + h->triggerPull, 0.0f, 1.6f);
        float a1 = curl * 0.55f;
        float a2 = curl * 1.05f;
        Vector3 s1 = { h->seg1.x,
                       h->seg1.y * cosf(a1) - h->seg1.z * sinf(a1),
                       h->seg1.y * sinf(a1) + h->seg1.z * cosf(a1) };
        Vector3 mid = Vector3Add(base, s1);
        Vector3 s2 = { h->seg2.x,
                       h->seg2.y * cosf(a2) - h->seg2.z * sinf(a2),
                       h->seg2.y * sinf(a2) + h->seg2.z * cosf(a2) };
        Vector3 tip = Vector3Add(mid, s2);

        Part(base, (Vector3){ h->fingerTh * 1.18f, h->fingerTh * 1.12f,
                              h->fingerTh * 1.18f }, C_SKIN_LIT);
        DrawLimbBlocky(base, mid, h->fingerTh, C_SKIN);
        Part(mid, (Vector3){ h->fingerTh * 1.02f, h->fingerTh * 0.72f,
                             h->fingerTh * 1.02f }, C_SKIN_DARK);
        DrawLimbBlocky(mid, tip, h->fingerTh * 0.86f, C_SKIN_DARK);
        Part(tip, (Vector3){ h->fingerTh * 0.92f, h->fingerTh * 0.92f,
                             h->fingerTh * 0.92f }, C_SKIN);
        Part(Vector3Add(tip, (Vector3){ 0, h->fingerTh * 0.42f, 0 }),
             (Vector3){ h->fingerTh * 0.46f, h->fingerTh * 0.10f,
                        h->fingerTh * 0.52f }, C_NAIL);
    }
    // thumb, bent at the middle
    Vector3 thumbMid = Vector3Lerp(h->thumbA, h->thumbB, 0.55f);
    DrawLimbBlocky(h->thumbA, thumbMid, h->fingerTh * 1.12f, C_SKIN);
    DrawLimbBlocky(thumbMid, h->thumbB, h->fingerTh * 0.94f, C_SKIN_DARK);
    // bare wrist, rolled cuff, sleeve to the off-screen anchor
    Vector3 dir  = Vector3Normalize(Vector3Subtract(h->anchor, h->wrist));
    Vector3 mid  = Vector3Lerp(h->wrist, h->anchor, 0.30f);
    Vector3 cuffA = Vector3Add(mid, Vector3Scale(dir, -0.028f));
    Vector3 cuffB = Vector3Add(mid, Vector3Scale(dir,  0.028f));
    Part(h->wrist, (Vector3){ h->armTh * 0.92f, h->armTh * 0.92f, h->armTh * 0.92f }, C_SKIN_DARK);
    DrawLimbBlocky(h->wrist, mid, h->armTh * 0.82f, C_SKIN_DARK);
    DrawLimbBlocky(cuffA, cuffB, h->armTh * 1.30f, C_CUFF);
    DrawLimbBlocky(mid, h->anchor, h->armTh, C_SLEEVE);
}

// Tilt the whole gun during a reload: lift it toward the chest, roll the mag
// well into view, and dip the muzzle. The old pose pushed the support hand
// below the bottom of the screen for the entire animation.
static void ReloadPose(float reloadT, Vector3* pos, float* roll, float* pitch) {
    if (reloadT <= 0.0f) return;
    float dip = sinf(ClampF(reloadT, 0.0f, 1.0f) * PI);
    pos->y += dip * 0.22f;
    pos->x += dip * 0.020f;
    pos->z += dip * 0.050f;
    *roll  += dip * 16.0f;
    *pitch += dip * -6.0f;
}

// Magazine seating jolt: tiny dip + roll kick as the fresh mag locks in.
static void ImpactJolt(float reloadT, float at, float strength,
                       Vector3* pos, float* roll, float* pitch) {
    if (reloadT <= 0.0f) return;
    float d = reloadT - at;
    float j = expf(-d * d * 150.0f) * strength;
    pos->y -= 0.020f * j;
    *roll  += 3.5f * j;
    *pitch += -2.2f * j;
}

// Per-weapon anchor points for the reload choreography. All positions are in
// gun-local space; the support hand carries the fresh magazine from the belt
// (off-screen) to the well and then slaps it home.
typedef struct {
    Vector3 support;    // normal support grip / fore-end
    Vector3 magGrab;    // palm on the old magazine
    Vector3 discard;    // hand low after ripping the old magazine free
    Vector3 belt;       // off-screen pouch position
    Vector3 charge;     // palm on slide / charging handle (empty reloads)
    Vector3 chargePull; // slide / handle fully cycled
    Vector3 magAnchor;  // centre of the seated magazine
    Vector3 handMagOffset; // fresh mag centre relative to the palm
    float wellDrop;     // mag centre distance below the well before insertion
    float slapDrop;     // palm distance below the mag anchor on the slap
} ReloadRig;

static Vector3 ReloadWellPalm(const ReloadRig* rig) {
    Vector3 p = Vector3Subtract(rig->magAnchor, rig->handMagOffset);
    p.y -= rig->wellDrop;
    return p;
}

static Vector3 ReloadSlapPalm(const ReloadRig* rig) {
    Vector3 p = rig->magAnchor;
    p.y -= rig->slapDrop;
    return p;
}

// Build the support-hand path for one reload. Both sequences share the same
// readable beats: grip -> mag -> pull -> discard -> belt -> carry -> well ->
// slap -> (empty only) charge -> grip.
static int ReloadHandKeys(HandKey* k, const ReloadRig* rig, const ReloadBeats* b,
                          bool empty, bool leftHandCharges) {
    Vector3 well = ReloadWellPalm(rig);
    Vector3 slap = ReloadSlapPalm(rig);
    int n = 0;
    k[n++] = (HandKey){ 0.0f, rig->support };
    k[n++] = (HandKey){ b->reach, rig->support };
    k[n++] = (HandKey){ b->grab, rig->magGrab };
    k[n++] = (HandKey){ b->release, rig->magGrab };
    k[n++] = (HandKey){ b->clear, rig->discard };
    k[n++] = (HandKey){ b->belt, rig->belt };
    k[n++] = (HandKey){ b->raise, rig->belt };
    k[n++] = (HandKey){ b->well, well };
    // The hand follows the mag home, then snaps up into the baseplate.
    k[n++] = (HandKey){ b->insert, slap };
    k[n++] = (HandKey){ b->slap, Vector3Add(slap, (Vector3){ 0, 0.012f, 0 }) };
    if (empty && leftHandCharges) {
        k[n++] = (HandKey){ b->charge, rig->charge };
        k[n++] = (HandKey){ b->chargePeak, rig->chargePull };
        k[n++] = (HandKey){ b->chargeRelease, rig->charge };
    }
    k[n++] = (HandKey){ 1.0f, rig->support };
    return n;
}

// Layered muzzle flash with a bright core, four petals and a forward cone.
static void DrawMuzzleFlash(Vector3 p, float scale, float timer) {
    if (timer <= 0.0f) return;
    float t = ClampF(timer / MUZZLE_FLASH_TIME, 0.0f, 1.0f);
    float r = scale * (0.70f + RandomFloat() * 0.45f) * (0.35f + 0.65f * t);
    DrawSphereEx(p, r * 1.7f, 8, 6, (Color){ 255, 168, 58, 190 });
    DrawSphereEx(p, r * 0.85f, 8, 6, (Color){ 255, 244, 214, 255 });
    Color petal = { 255, 208, 112, 220 };
    Part(Vector3Add(p, (Vector3){ 0, 0, -r * 1.7f }), (Vector3){ r * 0.9f, r * 0.9f, r * 2.8f }, (Color){ 255, 218, 130, 150 });
    Part(Vector3Add(p, (Vector3){  r * 1.9f, 0, 0 }), (Vector3){ r * 2.6f, r * 0.30f, r * 0.30f }, petal);
    Part(Vector3Add(p, (Vector3){ -r * 1.9f, 0, 0 }), (Vector3){ r * 2.6f, r * 0.30f, r * 0.30f }, petal);
    Part(Vector3Add(p, (Vector3){ 0,  r * 1.7f, 0 }), (Vector3){ r * 0.30f, r * 2.4f, r * 0.30f }, petal);
    Part(Vector3Add(p, (Vector3){ 0, -r * 1.7f, 0 }), (Vector3){ r * 0.30f, r * 2.4f, r * 0.30f }, petal);
    // thin smoke wisps drifting up and back
    for (int i = 0; i < 2; i++) {
        float a = 0.5f + (float)i * 0.7f;
        DrawSphereEx(Vector3Add(p, (Vector3){ sinf(a) * r * 1.2f, r * (1.2f + i * 0.9f), r * (1.5f + i) }),
                     r * (1.4f + i * 0.5f), 6, 5, (Color){ 150, 148, 142, 46 - i * 14 });
    }
}

// Spinning brass case thrown from the ejection port.
static void DrawShell(Vector3 start, float age, float side) {
    if (age < 0.0f || age > 0.42f) return;
    float t = age / 0.42f;
    Vector3 p = start;
    p.x += side * (0.06f + t * 0.20f);
    p.y += 0.05f + t * 0.20f - t * t * 0.34f;
    p.z += 0.03f + t * 0.10f;
    rlPushMatrix();
    rlTranslatef(p.x, p.y, p.z);
    rlRotatef(t * 900.0f, 0.7f, 1.0f, 0.3f);
    Part((Vector3){ 0, 0, 0 }, (Vector3){ 0.020f, 0.020f, 0.048f }, C_BRASS);
    rlPopMatrix();
}

// Dropped magazine: rotate around its own centre so it tumbles away instead
// of sliding down like a rigid sticker.
typedef void (*MagDrawFn)(Vector3 off);
static void DrawMagTumbled(MagDrawFn draw, Vector3 anchor, Vector3 off, float angle) {
    rlPushMatrix();
    rlTranslatef(anchor.x + off.x, anchor.y + off.y, anchor.z + off.z);
    rlRotatef(angle, 1, 0, 0);
    rlRotatef(angle * 0.45f, 0, 0, 1);
    rlTranslatef(-anchor.x, -anchor.y, -anchor.z);
    draw((Vector3){ 0, 0, 0 });
    rlPopMatrix();
}

// ---- magazine models -------------------------------------------------------
// Each helper draws the magazine in its seated position plus an offset, so the
// same model can be seated, carried by the support hand, or dropped clear.

static void DrawPistolMag(Vector3 off) {
    Vector3 c = Vector3Add((Vector3){ 0, -0.375f, 0.065f }, off);
    Part(c, (Vector3){ 0.074f, 0.165f, 0.110f }, C_GUN_DK);
    Part(Vector3Add(c, (Vector3){ 0, -0.093f, 0 }), (Vector3){ 0.082f, 0.022f, 0.124f }, C_STEEL_DK);
    Part(Vector3Add(c, (Vector3){ 0, -0.106f, 0 }), (Vector3){ 0.070f, 0.006f, 0.112f }, C_STEEL);
    for (int i = 0; i < 3; i++)
        Part(Vector3Add(c, (Vector3){ 0, 0.035f - i * 0.045f, 0.057f }),
             (Vector3){ 0.012f, 0.009f, 0.006f }, C_STEEL);
}

static void DrawAKRMag(Vector3 off) {
    Part(Vector3Add((Vector3){ 0, -0.205f, -0.300f }, off),
         (Vector3){ 0.080f, 0.080f, 0.140f }, C_GUN_LIT);
    Part(Vector3Add((Vector3){ 0, -0.280f, -0.315f }, off),
         (Vector3){ 0.080f, 0.090f, 0.140f }, C_GUN);
    Part(Vector3Add((Vector3){ 0, -0.360f, -0.345f }, off),
         (Vector3){ 0.080f, 0.090f, 0.140f }, C_GUN);
    Part(Vector3Add((Vector3){ 0, -0.435f, -0.390f }, off),
         (Vector3){ 0.080f, 0.075f, 0.140f }, C_GUN);
    Part(Vector3Add((Vector3){ 0, -0.475f, -0.415f }, off),
         (Vector3){ 0.085f, 0.020f, 0.145f }, C_STEEL_DK);
    for (int i = 0; i < 3; i++)
        Part(Vector3Add((Vector3){ 0, -0.260f - i * 0.065f, -0.320f - i * 0.025f }, off),
             (Vector3){ 0.084f, 0.008f, 0.120f }, C_GUN_DK);
}

static void DrawSniperMag(Vector3 off) {
    Part(Vector3Add((Vector3){ 0, -0.230f, -0.250f }, off),
         (Vector3){ 0.070f, 0.160f, 0.140f }, C_GUN_DK);
    Part(Vector3Add((Vector3){ 0, -0.315f, -0.250f }, off),
         (Vector3){ 0.075f, 0.020f, 0.145f }, C_STEEL_DK);
    for (int i = 0; i < 2; i++)
        Part(Vector3Add((Vector3){ 0, -0.275f + i * 0.035f, -0.177f }, off),
             (Vector3){ 0.012f, 0.009f, 0.005f }, C_STEEL);
}

// ---------------------------------------------------------------------------
// PISTOL — service semi-auto. Local origin is the rear sight notch; the
// sight line is exactly y=0 so ADS can put it on the camera axis.
// ---------------------------------------------------------------------------
static void DrawPistolModel(float muzzleTimer, float reloadT, float shotAge,
                            bool emptyReload) {
    ReloadBeats beats = ReloadBeats_Get(emptyReload);
    ReloadRig rig = {
        .support = { -0.055f, -0.355f, 0.025f },
        .magGrab = { -0.020f, -0.470f, 0.060f },
        .discard = {  0.050f, -0.690f, 0.105f },
        .belt    = { -0.300f, -0.980f, 0.180f },
        .charge  = { -0.045f, -0.015f, 0.085f },
        .chargePull = { -0.045f, -0.015f, 0.180f },
        .magAnchor = { 0, -0.375f, 0.065f },
        .handMagOffset = { 0, -0.050f, 0.012f },
        .wellDrop = 0.185f,
        .slapDrop = 0.120f,
    };
    float rack = 0.0f;
    if (emptyReload && reloadT > beats.charge && reloadT < beats.chargeRelease) {
        rack = (reloadT < beats.chargePeak)
             ? Phase(reloadT, beats.charge, beats.chargePeak)
             : 1.0f - Phase(reloadT, beats.chargePeak, beats.chargeRelease);
    }
    float slideKick = 0.0f;
    if (shotAge >= 0.0f && shotAge < 0.075f) slideKick = 1.0f - shotAge / 0.075f;
    if (rack > slideKick) slideKick = rack;
    float triggerPull = (shotAge >= 0.0f && shotAge < 0.12f) ? expf(-shotAge * 24.0f) : 0.0f;
    float sz = slideKick * 0.075f;   // slide travel toward the shooter (+Z)

    HandKey keys[16];
    int keyCount = ReloadHandKeys(keys, &rig, &beats, emptyReload, true);
    Vector3 lHand = HandPath(keys, keyCount, reloadT);
    lHand.y += sinf(s_animTime * 1.7f) * 0.003f;

    // ---- frame, trigger group, grip ----
    Part((Vector3){ 0, -0.125f,  0.055f }, (Vector3){ 0.078f, 0.028f, 0.075f }, C_GUN);
    Part((Vector3){ 0, -0.145f, -0.165f }, (Vector3){ 0.090f, 0.060f, 0.380f }, C_GUN);
    Part((Vector3){ 0, -0.150f, -0.310f }, (Vector3){ 0.074f, 0.040f, 0.130f }, C_GUN_LIT);
    for (int i = 0; i < 3; i++)
        Part((Vector3){ 0, -0.172f, -0.265f - i * 0.040f }, (Vector3){ 0.076f, 0.006f, 0.014f }, C_GUN_DK);
    Part((Vector3){ 0, -0.210f, -0.275f }, (Vector3){ 0.054f, 0.018f, 0.018f }, C_GUN);
    Part((Vector3){ 0, -0.248f, -0.200f }, (Vector3){ 0.054f, 0.014f, 0.170f }, C_GUN);
    Part((Vector3){ 0, -0.218f, -0.115f }, (Vector3){ 0.054f, 0.052f, 0.016f }, C_GUN);
    Part((Vector3){ 0, -0.196f, -0.195f + triggerPull * 0.014f }, (Vector3){ 0.016f, 0.050f, 0.018f }, C_STEEL);
    // grip steps back as it goes down
    Part((Vector3){ 0, -0.225f, 0.020f }, (Vector3){ 0.084f, 0.105f, 0.130f }, C_GUN);
    Part((Vector3){ 0, -0.315f, 0.045f }, (Vector3){ 0.082f, 0.100f, 0.132f }, C_GUN);
    Part((Vector3){ 0, -0.400f, 0.070f }, (Vector3){ 0.080f, 0.090f, 0.126f }, C_GUN);
    for (int s = -1; s <= 1; s += 2) {
        Part((Vector3){ s * 0.043f, -0.315f, 0.048f }, (Vector3){ 0.006f, 0.165f, 0.095f }, C_GUN_LIT);
        for (int iy = 0; iy < 5; iy++)
            for (int iz = 0; iz < 3; iz++)
                Part((Vector3){ s * 0.047f, -0.255f - iy * 0.030f, 0.020f + iz * 0.028f },
                     (Vector3){ 0.004f, 0.012f, 0.012f }, C_GUN_DK);
    }
    for (int i = 0; i < 5; i++)
        Part((Vector3){ 0, -0.250f - i * 0.035f, 0.108f + i * 0.012f },
             (Vector3){ 0.070f, 0.010f, 0.006f }, C_GUN_DK);
    // hammer + beavertail + controls
    Part((Vector3){ 0, -0.052f + sz * 0.15f, 0.060f }, (Vector3){ 0.032f, 0.040f, 0.024f }, C_STEEL_DK);
    Part((Vector3){ 0, -0.032f + sz * 0.15f, 0.070f }, (Vector3){ 0.040f, 0.014f, 0.030f }, C_STEEL);
    Cyl((Vector3){ 0.048f, -0.128f, -0.060f }, (Vector3){ 0.060f, -0.128f, -0.060f }, 0.010f, 0.010f, C_STEEL);
    Part((Vector3){ -0.050f, -0.125f, -0.105f }, (Vector3){ 0.006f, 0.020f, 0.060f }, C_STEEL_DK);

    // ---- slide (reciprocates on every shot and during the reload rack) ----
    Vector3 sc = { 0, -0.070f, -0.200f + sz };
    Part(sc, (Vector3){ 0.100f, 0.098f, 0.460f }, C_GUN_LIT);
    Part(Vector3Add(sc, (Vector3){ 0, 0.049f, 0 }), (Vector3){ 0.086f, 0.010f, 0.440f }, C_STEEL);
    Part(Vector3Add(sc, (Vector3){ 0, -0.049f, 0 }), (Vector3){ 0.090f, 0.008f, 0.440f }, C_GUN_DK);
    for (int s = -1; s <= 1; s += 2)
        Part(Vector3Add(sc, (Vector3){ s * 0.051f, 0, 0 }), (Vector3){ 0.004f, 0.058f, 0.400f }, C_GUN);
    // ejection port, right side
    Part(Vector3Add(sc, (Vector3){ 0.052f, 0.012f, 0.085f }), (Vector3){ 0.008f, 0.046f, 0.120f }, C_GUN_DK);
    Part(Vector3Add(sc, (Vector3){ 0.055f, 0.010f, 0.080f }), (Vector3){ 0.004f, 0.030f, 0.090f }, C_STEEL_DK);
    // rear + front serrations
    for (int i = 0; i < 6; i++)
        for (int s = -1; s <= 1; s += 2)
            Part(Vector3Add(sc, (Vector3){ s * 0.052f, 0, 0.185f - i * 0.020f }),
                 (Vector3){ 0.005f, 0.060f, 0.007f }, C_GUN_DK);
    for (int i = 0; i < 4; i++)
        for (int s = -1; s <= 1; s += 2)
            Part(Vector3Add(sc, (Vector3){ s * 0.052f, 0, -0.155f - i * 0.020f }),
                 (Vector3){ 0.005f, 0.050f, 0.007f }, C_GUN_DK);
    // sights: rear notch tops and front post top all at local y=0
    for (int s = -1; s <= 1; s += 2) {
        Part(Vector3Add(sc, (Vector3){ s * 0.033f, 0.0595f, 0.200f }), (Vector3){ 0.020f, 0.021f, 0.030f }, C_STEEL_DK);
        Part(Vector3Add(sc, (Vector3){ s * 0.033f, 0.0595f, 0.184f }), (Vector3){ 0.007f, 0.007f, 0.003f }, WHITE);
    }
    Part(Vector3Add(sc, (Vector3){ 0, 0.0595f, -0.195f }), (Vector3){ 0.016f, 0.021f, 0.030f }, C_STEEL_DK);
    Part(Vector3Add(sc, (Vector3){ 0, 0.0595f, -0.211f }), (Vector3){ 0.007f, 0.007f, 0.003f }, C_TRITIUM);
    // barrel + muzzle
    Cyl(Vector3Add(sc, (Vector3){ 0, 0, -0.230f }), Vector3Add(sc, (Vector3){ 0, 0, -0.272f }), 0.033f, 0.032f, C_STEEL);
    Cyl(Vector3Add(sc, (Vector3){ 0, 0, -0.272f }), Vector3Add(sc, (Vector3){ 0, 0, -0.276f }), 0.022f, 0.022f, C_BLACK);
    Cyl(Vector3Add(sc, (Vector3){ 0, -0.032f, -0.225f }), Vector3Add(sc, (Vector3){ 0, -0.032f, -0.252f }), 0.012f, 0.012f, C_STEEL_DK);

    // ---- magazine: seated, being ripped out, carried, or slapped home ----
    bool reloading = reloadT > 0.0f;
    bool oldLoaded = !reloading || reloadT < beats.release;
    bool newLoaded = !reloading || reloadT >= beats.insert;
    if (oldLoaded) {
        DrawPistolMag((Vector3){ 0, 0, 0 });
    } else if (reloading && reloadT < beats.clear + 0.24f) {
        float pull = Phase(reloadT, beats.release, beats.clear);
        float fall = (reloadT > beats.clear) ? (reloadT - beats.clear) * 1.9f : 0.0f;
        Vector3 off = { 0.030f * pull, -(0.26f * pull + fall), 0.020f * pull };
        DrawMagTumbled(DrawPistolMag, rig.magAnchor, off, 16.0f * pull + fall * 70.0f);
    }
    if (reloading && reloadT >= beats.raise && reloadT < beats.insert) {
        // Fresh magazine rides in the support hand, then slides up out of it
        // into the well as the hand arrives at the baseplate.
        float carry = 1.0f - Phase(reloadT, beats.well, beats.insert);
        Vector3 carryOff = Vector3Subtract(Vector3Add(lHand, rig.handMagOffset),
                                           rig.magAnchor);
        DrawPistolMag(Vector3Scale(carryOff, carry));
    }
    if (!oldLoaded && newLoaded) DrawPistolMag((Vector3){ 0, 0, 0 });

    // ---- right hand on the grip ----
    HandSpec rh = {
        .palm = { 0.055f, -0.335f, 0.100f }, .palmSize = { 0.072f, 0.140f, 0.105f },
        .knuckle = { 0.045f, -0.278f, 0.040f }, .stackStep = { 0, -0.034f, 0 }, .fingers = 4,
        .seg1 = { -0.006f, -0.004f, -0.072f }, .seg2 = { -0.042f, -0.006f, -0.018f },
        .thumbA = { 0.024f, -0.248f, 0.118f }, .thumbB = { -0.046f, -0.272f, 0.022f },
        .wrist = { 0.082f, -0.412f, 0.140f }, .anchor = { 0.380f, -0.700f, 0.400f },
        .fingerTh = 0.027f, .armTh = 0.075f, .curl = 0.35f,
        .triggerPull = triggerPull
    };
    DrawHandSpec(&rh);

    // ---- left support hand, following the reload path ----
    HandSpec lh = rh;
    lh.palm = lHand;
    lh.palmSize = (Vector3){ 0.080f, 0.115f, 0.130f };
    lh.knuckle = Vector3Add(lHand, (Vector3){ 0.040f, 0.045f, -0.005f });
    lh.stackStep = (Vector3){ 0, -0.033f, 0 };
    lh.seg1 = (Vector3){ -0.006f, -0.004f, -0.070f };
    lh.seg2 = (Vector3){ 0.042f, -0.006f, -0.010f };
    lh.thumbA = Vector3Add(lHand, (Vector3){ -0.020f, 0.070f, 0.035f });
    lh.thumbB = Vector3Add(lHand, (Vector3){ -0.035f, 0.050f, -0.060f });
    lh.wrist = Vector3Add(lHand, (Vector3){ -0.030f, -0.075f, 0.040f });
    lh.anchor = (Vector3){ -0.400f, -0.720f, 0.280f };
    lh.fingerTh = 0.024f; lh.armTh = 0.070f;
    lh.curl = 0.50f; lh.triggerPull = 0.0f;
    DrawHandSpec(&lh);

    // ---- effects ----
    DrawMuzzleFlash(Vector3Add(sc, (Vector3){ 0, 0, -0.320f }), 0.055f, muzzleTimer);
    if (shotAge >= 0.0f && shotAge < 0.42f)
        DrawShell(Vector3Add(sc, (Vector3){ 0.055f, 0.020f, 0.070f }), shotAge, 1.0f);
}

// ---------------------------------------------------------------------------
// AKR — wood-furniture assault rifle. Same sight-line convention as the
// pistol: rear notch and front post tops sit on local y=0.
// ---------------------------------------------------------------------------
static void DrawAKRModel(float muzzleTimer, float reloadT, float shotAge,
                         bool emptyReload) {
    ReloadBeats beats = ReloadBeats_Get(emptyReload);
    ReloadRig rig = {
        .support = { -0.070f, -0.145f, -0.720f },
        .magGrab = {  0.000f, -0.400f, -0.300f },
        .discard = {  0.055f, -0.680f, -0.150f },
        .belt    = { -0.300f, -0.980f, -0.100f },
        .charge  = {  0.080f, -0.015f, -0.300f },
        .chargePull = { 0.080f, -0.015f, -0.180f },
        .magAnchor = { 0, -0.325f, -0.345f },
        .handMagOffset = { 0, -0.055f, 0.015f },
        .wellDrop = 0.240f,
        .slapDrop = 0.205f,
    };
    float charge = 0.0f;
    if (emptyReload && reloadT > beats.charge && reloadT < beats.chargeRelease) {
        charge = (reloadT < beats.chargePeak)
               ? Phase(reloadT, beats.charge, beats.chargePeak)
               : 1.0f - Phase(reloadT, beats.chargePeak, beats.chargeRelease);
    }
    float boltKick = 0.0f;
    if (shotAge >= 0.0f && shotAge < 0.10f) boltKick = 1.0f - shotAge / 0.10f;
    if (charge > boltKick) boltKick = charge;
    float triggerPull = (shotAge >= 0.0f && shotAge < 0.12f) ? expf(-shotAge * 24.0f) : 0.0f;

    HandKey keys[16];
    int keyCount = ReloadHandKeys(keys, &rig, &beats, emptyReload, true);
    Vector3 lHand = HandPath(keys, keyCount, reloadT);
    lHand.y += sinf(s_animTime * 1.7f) * 0.003f;

    // ---- stock: low comb and slim buttpad; nothing above the sight line ----
    // At full ADS the eye is level with the receiver, so the stock (which sits
    // behind the sight) would fill the screen. Drop it, as FPS viewmodels do.
    if (s_adsBlend < 0.70f) {
        Part((Vector3){ 0, -0.105f, 0.200f }, (Vector3){ 0.090f, 0.110f, 0.280f }, C_WOOD);
        Part((Vector3){ 0, -0.130f, 0.350f }, (Vector3){ 0.090f, 0.130f, 0.120f }, C_WOOD);
        Part((Vector3){ 0, -0.145f, 0.415f }, (Vector3){ 0.095f, 0.130f, 0.025f }, C_WOOD_DK);
        Part((Vector3){ 0, -0.145f, 0.430f }, (Vector3){ 0.088f, 0.120f, 0.008f }, C_BLACK);
        Part((Vector3){ 0, -0.050f, 0.230f }, (Vector3){ 0.080f, 0.020f, 0.180f }, C_WOOD_LIT);
        Part((Vector3){ 0, -0.205f, 0.360f }, (Vector3){ 0.040f, 0.020f, 0.030f }, C_STEEL_DK);
    }

    // ---- receiver + top cover (kept well below the sight line) ----
    Part((Vector3){ 0, -0.125f, -0.220f }, (Vector3){ 0.088f, 0.120f, 0.580f }, C_GUN);
    Part((Vector3){ 0, -0.085f, -0.240f }, (Vector3){ 0.084f, 0.030f, 0.480f }, C_GUN_LIT);
    Part((Vector3){ 0, -0.070f, -0.240f }, (Vector3){ 0.064f, 0.008f, 0.460f }, C_STEEL_DK);
    for (int s = -1; s <= 1; s += 2) {
        Part((Vector3){ s * 0.050f, -0.100f, -0.220f }, (Vector3){ 0.006f, 0.140f, 0.540f }, C_GUN_DK);
        for (int i = 0; i < 3; i++)
            Cyl((Vector3){ s * 0.055f, -0.115f, -0.040f - i * 0.190f },
                (Vector3){ s * 0.061f, -0.115f, -0.040f - i * 0.190f }, 0.009f, 0.009f, C_STEEL);
    }
    Part((Vector3){ 0.052f, -0.060f, -0.220f }, (Vector3){ 0.008f, 0.075f, 0.160f }, C_GUN_DK);
    Part((Vector3){ 0.055f, -0.095f, -0.100f }, (Vector3){ 0.008f, 0.028f, 0.200f }, C_STEEL);
    // rear sight block, split leaf with a notch, front post all top out at y=0
    Part((Vector3){ 0, -0.055f, -0.020f }, (Vector3){ 0.072f, 0.060f, 0.085f }, C_STEEL_DK);
    for (int s = -1; s <= 1; s += 2)
        Part((Vector3){ s * 0.020f, -0.0125f, -0.060f }, (Vector3){ 0.020f, 0.025f, 0.100f }, C_STEEL);
    Part((Vector3){ 0, -0.018f, -0.060f }, (Vector3){ 0.020f, 0.004f, 0.100f }, C_BLACK);

    // ---- pistol grip + trigger group ----
    Part((Vector3){ 0, -0.210f, 0.100f }, (Vector3){ 0.078f, 0.105f, 0.110f }, C_WOOD_DK);
    Part((Vector3){ 0, -0.290f, 0.130f }, (Vector3){ 0.078f, 0.095f, 0.112f }, C_WOOD_DK);
    Part((Vector3){ 0, -0.365f, 0.158f }, (Vector3){ 0.078f, 0.075f, 0.100f }, C_WOOD_DK);
    for (int s = -1; s <= 1; s += 2)
        Part((Vector3){ s * 0.040f, -0.300f, 0.132f }, (Vector3){ 0.005f, 0.140f, 0.080f }, C_WOOD);
    Part((Vector3){ 0, -0.205f, -0.175f }, (Vector3){ 0.060f, 0.020f, 0.020f }, C_GUN);
    Part((Vector3){ 0, -0.245f, -0.100f }, (Vector3){ 0.060f, 0.018f, 0.175f }, C_GUN);
    Part((Vector3){ 0, -0.210f, -0.015f }, (Vector3){ 0.060f, 0.060f, 0.018f }, C_GUN);
    Part((Vector3){ 0, -0.190f, -0.105f + triggerPull * 0.014f }, (Vector3){ 0.018f, 0.055f, 0.018f }, C_STEEL);

    // ---- curved magazine: seated, ripped out, carried, slapped home ----
    bool reloading = reloadT > 0.0f;
    bool oldLoaded = !reloading || reloadT < beats.release;
    bool newLoaded = !reloading || reloadT >= beats.insert;
    if (oldLoaded) {
        DrawAKRMag((Vector3){ 0, 0, 0 });
    } else if (reloading && reloadT < beats.clear + 0.24f) {
        float pull = Phase(reloadT, beats.release, beats.clear);
        float fall = (reloadT > beats.clear) ? (reloadT - beats.clear) * 1.9f : 0.0f;
        Vector3 off = { 0.030f * pull, -(0.28f * pull + fall), 0.020f * pull };
        DrawMagTumbled(DrawAKRMag, rig.magAnchor, off, 18.0f * pull + fall * 70.0f);
    }
    if (reloading && reloadT >= beats.raise && reloadT < beats.insert) {
        float carry = 1.0f - Phase(reloadT, beats.well, beats.insert);
        Vector3 carryOff = Vector3Subtract(Vector3Add(lHand, rig.handMagOffset),
                                           rig.magAnchor);
        DrawAKRMag(Vector3Scale(carryOff, carry));
    }
    if (!oldLoaded && newLoaded) DrawAKRMag((Vector3){ 0, 0, 0 });

    // ---- barrel, gas system, handguards ----
    Cyl((Vector3){ 0, -0.075f, -0.500f }, (Vector3){ 0, -0.075f, -1.080f }, 0.024f, 0.021f, C_STEEL);
    Cyl((Vector3){ 0, -0.040f, -0.500f }, (Vector3){ 0, -0.040f, -0.960f }, 0.017f, 0.017f, C_STEEL);
    Part((Vector3){ 0, -0.050f, -0.720f }, (Vector3){ 0.070f, 0.060f, 0.340f }, C_WOOD);
    Part((Vector3){ 0, -0.026f, -0.720f }, (Vector3){ 0.074f, 0.010f, 0.330f }, C_WOOD_LIT);
    Part((Vector3){ 0, -0.130f, -0.720f }, (Vector3){ 0.100f, 0.100f, 0.380f }, C_WOOD);
    Part((Vector3){ 0, -0.145f, -0.720f }, (Vector3){ 0.106f, 0.060f, 0.300f }, C_WOOD_LIT);
    for (int i = 0; i < 2; i++)
        Part((Vector3){ 0, -0.185f, -0.660f - i * 0.100f }, (Vector3){ 0.106f, 0.008f, 0.070f }, C_WOOD_DK);
    Part((Vector3){ 0, -0.110f, -0.520f }, (Vector3){ 0.110f, 0.110f, 0.030f }, C_STEEL_DK);
    Part((Vector3){ 0, -0.110f, -0.920f }, (Vector3){ 0.105f, 0.105f, 0.030f }, C_STEEL_DK);
    Cyl((Vector3){ 0, -0.115f, -0.940f }, (Vector3){ 0, -0.115f, -1.100f }, 0.008f, 0.008f, C_STEEL_DK);
    // front sight block + protected post
    Part((Vector3){ 0, -0.062f, -1.060f }, (Vector3){ 0.080f, 0.095f, 0.100f }, C_STEEL_DK);
    for (int s = -1; s <= 1; s += 2)
        Part((Vector3){ s * 0.030f, 0.020f, -1.060f }, (Vector3){ 0.016f, 0.060f, 0.060f }, C_STEEL_DK);
    Part((Vector3){ 0, -0.020f, -1.060f }, (Vector3){ 0.010f, 0.040f, 0.012f }, C_STEEL);
    Part((Vector3){ 0, -0.006f, -1.066f }, (Vector3){ 0.006f, 0.008f, 0.004f }, C_TRITIUM);
    // slant brake
    Cyl((Vector3){ 0, -0.075f, -1.080f }, (Vector3){ 0, -0.075f, -1.180f }, 0.030f, 0.030f, C_GUN_DK);
    for (int i = 0; i < 3; i++)
        Part((Vector3){ 0, -0.075f, -1.100f - i * 0.028f }, (Vector3){ 0.065f, 0.018f, 0.012f }, C_GUN_DK);
    Cyl((Vector3){ 0, -0.075f, -1.180f }, (Vector3){ 0, -0.075f, -1.184f }, 0.018f, 0.018f, C_BLACK);

    // ---- bolt carrier + charging handle ----
    Part((Vector3){ 0.054f, -0.060f, -0.220f + boltKick * 0.090f }, (Vector3){ 0.006f, 0.040f, 0.100f }, C_STEEL_LIT);
    Part((Vector3){ 0.058f, -0.030f, -0.330f + boltKick * 0.090f }, (Vector3){ 0.050f, 0.022f, 0.080f }, C_STEEL);

    // ---- right hand on the pistol grip ----
    HandSpec rh = {
        .palm = { 0.050f, -0.300f, 0.160f }, .palmSize = { 0.075f, 0.130f, 0.100f },
        .knuckle = { 0.040f, -0.240f, 0.100f }, .stackStep = { 0, -0.032f, 0 }, .fingers = 4,
        .seg1 = { -0.006f, -0.004f, -0.070f }, .seg2 = { -0.040f, -0.006f, -0.010f },
        .thumbA = { 0.020f, -0.205f, 0.175f }, .thumbB = { -0.048f, -0.230f, 0.095f },
        .wrist = { 0.075f, -0.375f, 0.190f }, .anchor = { 0.400f, -0.700f, 0.420f },
        .fingerTh = 0.027f, .armTh = 0.078f, .curl = 0.35f,
        .triggerPull = triggerPull
    };
    DrawHandSpec(&rh);

    // ---- left hand on the handguard / reload path ----
    HandSpec lh = rh;
    lh.palm = lHand;
    lh.palmSize = (Vector3){ 0.055f, 0.100f, 0.160f };
    lh.knuckle = Vector3Add(lHand, (Vector3){ 0.050f, 0.055f, 0.060f });
    lh.stackStep = (Vector3){ 0, 0, -0.038f };
    lh.seg1 = (Vector3){ 0.045f, 0.000f, -0.005f };
    lh.seg2 = (Vector3){ 0.015f, -0.035f, 0.000f };
    lh.thumbA = Vector3Add(lHand, (Vector3){ -0.005f, 0.045f, 0.100f });
    lh.thumbB = Vector3Add(lHand, (Vector3){ -0.015f, 0.035f, -0.030f });
    lh.wrist = Vector3Add(lHand, (Vector3){ -0.030f, -0.025f, 0.120f });
    lh.anchor = (Vector3){ -0.420f, -0.600f, -0.320f };
    lh.fingerTh = 0.025f; lh.armTh = 0.070f;
    lh.curl = 0.50f; lh.triggerPull = 0.0f;
    DrawHandSpec(&lh);

    // ---- effects ----
    DrawMuzzleFlash((Vector3){ 0, -0.075f, -1.220f }, 0.085f, muzzleTimer);
    if (shotAge >= 0.0f && shotAge < 0.42f)
        DrawShell((Vector3){ 0.055f, -0.050f, -0.220f + boltKick * 0.090f }, shotAge, 1.0f);
}

// ---------------------------------------------------------------------------
// SNIPER — bolt-action rifle with a scope. The local origin is the scope's
// optical axis, so ADS centres the optic on the camera axis.
// ---------------------------------------------------------------------------
static void DrawSniperModel(float muzzleTimer, float reloadT, float shotAge,
                            bool emptyReload) {
    ReloadBeats beats = ReloadBeats_Get(emptyReload);
    ReloadRig rig = {
        .support = { -0.060f, -0.200f, -0.880f },
        .magGrab = {  0.000f, -0.330f, -0.250f },
        .discard = {  0.045f, -0.560f, -0.110f },
        .belt    = { -0.300f, -0.950f, -0.050f },
        .charge  = {  0.060f, -0.070f, -0.200f },
        .chargePull = { 0.060f, -0.070f, -0.040f },
        .magAnchor = { 0, -0.245f, -0.250f },
        .handMagOffset = { 0, -0.050f, 0.000f },
        .wellDrop = 0.210f,
        .slapDrop = 0.130f,
    };
    // Bolt cycle after every shot. On an EMPTY reload the right hand runs the
    // bolt during the charge phase; a tactical reload leaves it alone.
    float boltT = -1.0f;
    if (shotAge >= 0.0f && shotAge < 0.55f) boltT = shotAge / 0.55f;
    if (emptyReload && reloadT > beats.charge && reloadT < beats.chargeRelease) {
        boltT = (reloadT - beats.charge) / (beats.chargeRelease - beats.charge);
    }
    float bLift = 0.0f, bBack = 0.0f, caseT = -1.0f;
    if (boltT >= 0.0f) {
        float up   = Phase(boltT, 0.02f, 0.16f);
        float down = Phase(boltT, 0.86f, 1.00f);
        bLift = up - down;
        float pull = Phase(boltT, 0.16f, 0.48f);
        float push = Phase(boltT, 0.62f, 0.88f);
        bBack = ClampF(pull - push, 0.0f, 1.0f);
        if (boltT > 0.18f && boltT < 0.62f) caseT = (boltT - 0.18f) / 0.44f;
    }
    float kick = (shotAge >= 0.0f && shotAge < 0.4f) ? expf(-shotAge * 16.0f) : 0.0f;
    float triggerPull = kick;

    HandKey keys[16];
    int keyCount = ReloadHandKeys(keys, &rig, &beats, emptyReload, false);
    Vector3 lHand = HandPath(keys, keyCount, reloadT);
    lHand.y += sinf(s_animTime * 1.7f) * 0.003f;

    // ---- stock, cheek riser, grip ----
    Part((Vector3){ 0, -0.100f, 0.220f }, (Vector3){ 0.110f, 0.140f, 0.300f }, C_WOOD);
    Part((Vector3){ 0, -0.030f, 0.220f }, (Vector3){ 0.115f, 0.050f, 0.250f }, C_WOOD_LIT);
    Part((Vector3){ 0, -0.135f, 0.430f }, (Vector3){ 0.100f, 0.130f, 0.025f }, C_WOOD_DK);
    Part((Vector3){ 0, -0.135f, 0.445f }, (Vector3){ 0.092f, 0.120f, 0.008f }, C_BLACK);
    Part((Vector3){ 0,  0.030f, 0.170f }, (Vector3){ 0.085f, 0.035f, 0.200f }, C_WOOD_LIT);
    Part((Vector3){ 0, -0.220f, 0.080f }, (Vector3){ 0.080f, 0.120f, 0.110f }, C_WOOD_DK);
    Part((Vector3){ 0, -0.310f, 0.110f }, (Vector3){ 0.080f, 0.100f, 0.110f }, C_WOOD_DK);
    for (int s = -1; s <= 1; s += 2)
        Part((Vector3){ s * 0.042f, -0.290f, 0.100f }, (Vector3){ 0.005f, 0.130f, 0.080f }, C_WOOD);

    // ---- receiver, rail, ejection port, trigger ----
    Part((Vector3){ 0, -0.090f, -0.280f }, (Vector3){ 0.100f, 0.170f, 0.620f }, C_GUN);
    Part((Vector3){ 0, -0.020f, -0.280f }, (Vector3){ 0.080f, 0.030f, 0.560f }, C_GUN_LIT);
    for (int i = 0; i < 6; i++)
        Part((Vector3){ 0, -0.002f, -0.060f - i * 0.090f }, (Vector3){ 0.070f, 0.012f, 0.050f }, C_STEEL_DK);
    Part((Vector3){ 0.052f, -0.080f, -0.230f }, (Vector3){ 0.008f, 0.080f, 0.200f }, C_GUN_DK);
    Part((Vector3){ 0.058f, -0.085f, -0.230f + bBack * 0.160f }, (Vector3){ 0.010f, 0.050f, 0.160f }, C_STEEL);
    Part((Vector3){ 0, -0.200f, -0.160f }, (Vector3){ 0.060f, 0.020f, 0.020f }, C_GUN);
    Part((Vector3){ 0, -0.240f, -0.090f }, (Vector3){ 0.060f, 0.018f, 0.160f }, C_GUN);
    Part((Vector3){ 0, -0.210f, -0.015f }, (Vector3){ 0.060f, 0.055f, 0.016f }, C_GUN);
    Part((Vector3){ 0, -0.190f, -0.095f + triggerPull * 0.014f }, (Vector3){ 0.018f, 0.050f, 0.018f }, C_STEEL);

    // ---- detachable box magazine ----
    bool reloading = reloadT > 0.0f;
    bool oldLoaded = !reloading || reloadT < beats.release;
    bool newLoaded = !reloading || reloadT >= beats.insert;
    if (oldLoaded) {
        DrawSniperMag((Vector3){ 0, 0, 0 });
    } else if (reloading && reloadT < beats.clear + 0.24f) {
        float pull = Phase(reloadT, beats.release, beats.clear);
        float fall = (reloadT > beats.clear) ? (reloadT - beats.clear) * 1.9f : 0.0f;
        Vector3 off = { 0.030f * pull, -(0.24f * pull + fall), 0.015f * pull };
        DrawMagTumbled(DrawSniperMag, rig.magAnchor, off, 16.0f * pull + fall * 70.0f);
    }
    if (reloading && reloadT >= beats.raise && reloadT < beats.insert) {
        float carry = 1.0f - Phase(reloadT, beats.well, beats.insert);
        Vector3 carryOff = Vector3Subtract(Vector3Add(lHand, rig.handMagOffset),
                                           rig.magAnchor);
        DrawSniperMag(Vector3Scale(carryOff, carry));
    }
    if (!oldLoaded && newLoaded) DrawSniperMag((Vector3){ 0, 0, 0 });

    // ---- barrel, muzzle brake, wooden fore-end, folded bipod ----
    Cyl((Vector3){ 0, -0.095f, -0.590f }, (Vector3){ 0, -0.095f, -1.240f }, 0.030f, 0.024f, C_STEEL);
    Cyl((Vector3){ 0, -0.095f, -1.240f }, (Vector3){ 0, -0.095f, -1.360f }, 0.038f, 0.038f, C_GUN_DK);
    for (int i = 0; i < 3; i++)
        Part((Vector3){ 0, -0.095f, -1.270f - i * 0.030f }, (Vector3){ 0.080f, 0.020f, 0.014f }, C_GUN_DK);
    Cyl((Vector3){ 0, -0.095f, -1.360f }, (Vector3){ 0, -0.095f, -1.365f }, 0.024f, 0.024f, C_BLACK);
    Part((Vector3){ 0, -0.170f, -0.880f }, (Vector3){ 0.110f, 0.130f, 0.420f }, C_WOOD);
    Part((Vector3){ 0, -0.200f, -0.880f }, (Vector3){ 0.115f, 0.070f, 0.360f }, C_WOOD_LIT);
    Part((Vector3){ 0, -0.240f, -0.950f }, (Vector3){ 0.080f, 0.040f, 0.080f }, C_STEEL_DK);
    for (int s = -1; s <= 1; s += 2)
        Part((Vector3){ s * 0.040f, -0.270f, -0.800f }, (Vector3){ 0.025f, 0.025f, 0.300f }, C_STEEL);

    // ---- scope: tube, bells, rings, turrets, magnification ring ----
    Cyl((Vector3){ 0, 0, -0.050f }, (Vector3){ 0, 0, -0.760f }, 0.036f, 0.036f, C_GUN_DK);
    Cyl((Vector3){ 0, 0, -0.760f }, (Vector3){ 0, 0, -0.870f }, 0.036f, 0.050f, C_GUN_DK);
    Cyl((Vector3){ 0, 0, -0.870f }, (Vector3){ 0, 0, -0.878f }, 0.046f, 0.046f, C_LENS);
    Cyl((Vector3){ 0, 0, -0.050f }, (Vector3){ 0, 0,  0.030f }, 0.036f, 0.044f, C_GUN_DK);
    Cyl((Vector3){ 0, 0,  0.030f }, (Vector3){ 0, 0,  0.036f }, 0.036f, 0.036f, C_LENS_DARK);
    Part((Vector3){ 0, -0.020f, -0.220f }, (Vector3){ 0.070f, 0.080f, 0.045f }, C_STEEL);
    Part((Vector3){ 0, -0.020f, -0.620f }, (Vector3){ 0.070f, 0.080f, 0.045f }, C_STEEL);
    Cyl((Vector3){ 0, 0.040f, -0.400f }, (Vector3){ 0, 0.070f, -0.400f }, 0.028f, 0.028f, C_GUN_DK);
    Cyl((Vector3){ 0.040f, 0, -0.400f }, (Vector3){ 0.070f, 0, -0.400f }, 0.028f, 0.028f, C_GUN_DK);
    Cyl((Vector3){ 0, 0, -0.120f }, (Vector3){ 0, 0, -0.155f }, 0.044f, 0.044f, C_GUN_DK);
    for (int i = 0; i < 6; i++) {
        float a = (float)i * PI / 3.0f;
        Part((Vector3){ cosf(a) * 0.042f, sinf(a) * 0.042f, -0.137f },
             (Vector3){ 0.012f, 0.012f, 0.030f }, C_GUN_DK);
    }
    Part((Vector3){ -0.020f, 0.020f, -0.400f }, (Vector3){ 0.012f, 0.012f, 0.240f }, (Color){ 180, 220, 255, 60 });

    // ---- bolt handle + knob ----
    Vector3 bp = { 0.060f, -0.075f + bLift * 0.040f, -0.200f + bBack * 0.160f };
    Part(bp, (Vector3){ 0.120f, 0.030f, 0.030f }, C_STEEL_LIT);
    DrawSphere(Vector3Add(bp, (Vector3){ 0.065f, 0, 0 }), 0.030f, C_STEEL_LIT);

    // ---- right hand: rides the grip, slides up to run the bolt ----
    HandSpec rh = {
        .palm = { 0.050f, -0.280f, 0.140f }, .palmSize = { 0.075f, 0.130f, 0.100f },
        .knuckle = { 0.040f, -0.220f, 0.080f }, .stackStep = { 0, -0.032f, 0 }, .fingers = 4,
        .seg1 = { -0.006f, -0.004f, -0.070f }, .seg2 = { -0.040f, -0.006f, -0.010f },
        .thumbA = { 0.020f, -0.190f, 0.160f }, .thumbB = { -0.048f, -0.215f, 0.075f },
        .wrist = { 0.075f, -0.360f, 0.180f }, .anchor = { 0.400f, -0.680f, 0.420f },
        .fingerTh = 0.027f, .armTh = 0.078f, .curl = 0.35f,
        .triggerPull = triggerPull
    };
    if (bLift > 0.001f) {
        Vector3 boltHand = Vector3Add(bp, (Vector3){ 0.020f, 0.010f, 0.0f });
        float g = ClampF(bLift * 1.35f, 0.0f, 1.0f);
        rh.palm    = Vector3Lerp(rh.palm, boltHand, g);
        rh.knuckle = Vector3Lerp(rh.knuckle, Vector3Add(boltHand, (Vector3){ -0.040f, 0.020f, 0.020f }), g);
        rh.wrist   = Vector3Lerp(rh.wrist, Vector3Add(boltHand, (Vector3){ 0.060f, -0.080f, 0.100f }), g);
    }
    DrawHandSpec(&rh);

    // ---- left hand under the fore-end / reload path ----
    HandSpec lh = rh;
    lh.palm = lHand;
    lh.palmSize = (Vector3){ 0.055f, 0.090f, 0.150f };
    lh.knuckle = Vector3Add(lHand, (Vector3){ 0.040f, 0.050f, 0.060f });
    lh.stackStep = (Vector3){ 0, 0, -0.038f };
    lh.seg1 = (Vector3){ 0.040f, 0.000f, -0.005f };
    lh.seg2 = (Vector3){ 0.015f, -0.030f, 0.000f };
    lh.thumbA = Vector3Add(lHand, (Vector3){ -0.010f, 0.040f, 0.080f });
    lh.thumbB = Vector3Add(lHand, (Vector3){ -0.020f, 0.030f, -0.050f });
    lh.wrist = Vector3Add(lHand, (Vector3){ -0.030f, -0.030f, 0.100f });
    lh.anchor = (Vector3){ -0.400f, -0.620f, -0.450f };
    lh.fingerTh = 0.025f; lh.armTh = 0.070f;
    lh.curl = 0.50f; lh.triggerPull = 0.0f;
    DrawHandSpec(&lh);

    // ---- effects ----
    DrawMuzzleFlash((Vector3){ 0, -0.095f, -1.400f }, 0.100f, muzzleTimer);
    if (caseT >= 0.0f) {
        Vector3 cp = { 0.058f + caseT * 0.20f,
                       -0.060f + caseT * 0.24f - caseT * caseT * 0.34f,
                       -0.210f + caseT * 0.14f };
        rlPushMatrix();
        rlTranslatef(cp.x, cp.y, cp.z);
        rlRotatef(caseT * 720.0f, 0.5f, 1.0f, 0.3f);
        Part((Vector3){ 0, 0, 0 }, (Vector3){ 0.040f, 0.040f, 0.080f }, C_BRASS);
        rlPopMatrix();
    }
}

// ---------------------------------------------------------------------------
// SHOTGUN — pump-action, wood furniture, fat tube magazine. The sight line is
// the top of the receiver, so ADS lines the bead up with the camera axis.
// ---------------------------------------------------------------------------
static void DrawShotgunModel(float muzzleTimer, float reloadT, float shotAge,
                             bool emptyReload) {
    (void)emptyReload;
    float triggerPull = (shotAge >= 0.0f && shotAge < 0.14f)
        ? expf(-shotAge * 20.0f) : 0.0f;
    // Pump stroke after a shot: back, dwell, forward.
    float pump = 0.0f;
    if (shotAge >= 0.0f && shotAge < 0.55f) {
        float t = shotAge / 0.55f;
        pump = sinf(ClampF((t - 0.10f) / 0.80f, 0.0f, 1.0f) * PI) * 0.13f;
    }
    bool reloading = reloadT > 0.0f;
    float load = reloading ? reloadT : 0.0f;

    // ---- stock ----
    if (s_adsBlend < 0.70f) {
        Part((Vector3){ 0, -0.130f, 0.270f }, (Vector3){ 0.095f, 0.120f, 0.300f }, C_WOOD);
        Part((Vector3){ 0, -0.165f, 0.420f }, (Vector3){ 0.100f, 0.140f, 0.140f }, C_WOOD);
        Part((Vector3){ 0, -0.180f, 0.490f }, (Vector3){ 0.105f, 0.140f, 0.028f }, C_WOOD_DK);
        Part((Vector3){ 0, -0.070f, 0.290f }, (Vector3){ 0.085f, 0.020f, 0.220f }, C_WOOD_LIT);
        Part((Vector3){ 0, -0.230f, 0.400f }, (Vector3){ 0.045f, 0.022f, 0.040f }, C_STEEL_DK);
    }

    // ---- receiver ----
    Part((Vector3){ 0, -0.120f, -0.110f }, (Vector3){ 0.100f, 0.140f, 0.420f }, C_GUN);
    Part((Vector3){ 0, -0.045f, -0.110f }, (Vector3){ 0.092f, 0.035f, 0.380f }, C_GUN_LIT);
    Part((Vector3){ 0, -0.025f, -0.110f }, (Vector3){ 0.060f, 0.008f, 0.340f }, C_STEEL_DK);
    for (int s = -1; s <= 1; s += 2)
        Part((Vector3){ s * 0.052f, -0.120f, -0.110f }, (Vector3){ 0.006f, 0.120f, 0.400f }, C_GUN_DK);
    // ejection port + lifter
    Part((Vector3){ 0.052f, -0.095f, -0.060f }, (Vector3){ 0.008f, 0.060f, 0.150f }, C_STEEL);
    Part((Vector3){ 0, -0.200f, -0.090f }, (Vector3){ 0.070f, 0.018f, 0.190f }, C_GUN);

    // ---- barrel + magazine tube ----
    Cyl((Vector3){ 0, -0.030f, -0.300f }, (Vector3){ 0, -0.030f, -1.210f },
        0.030f, 0.026f, C_STEEL);
    Cyl((Vector3){ 0, -0.030f, -1.210f }, (Vector3){ 0, -0.030f, -1.220f },
        0.023f, 0.023f, C_BLACK);
    Cyl((Vector3){ 0, -0.120f, -0.330f }, (Vector3){ 0, -0.120f, -1.040f },
        0.024f, 0.024f, C_STEEL_DK);
    Cyl((Vector3){ 0, -0.120f, -1.040f }, (Vector3){ 0, -0.120f, -1.060f },
        0.028f, 0.028f, C_STEEL);
    // barrel/tube clamp
    Part((Vector3){ 0, -0.075f, -0.980f }, (Vector3){ 0.070f, 0.110f, 0.030f }, C_STEEL_DK);

    // ---- sliding pump handguard ----
    float pz = -0.640f + pump;
    Part((Vector3){ 0, -0.115f, pz }, (Vector3){ 0.098f, 0.115f, 0.300f }, C_WOOD);
    Part((Vector3){ 0, -0.055f, pz }, (Vector3){ 0.092f, 0.020f, 0.280f }, C_WOOD_LIT);
    for (int i = 0; i < 5; i++)
        Part((Vector3){ 0, -0.130f, pz - 0.110f + (float)i * 0.055f },
             (Vector3){ 0.102f, 0.070f, 0.016f }, C_WOOD_DK);

    // ---- bead sight ----
    Part((Vector3){ 0, 0.0f, -1.185f }, (Vector3){ 0.012f, 0.020f, 0.014f }, C_STEEL);
    Part((Vector3){ 0, 0.012f, -1.185f }, (Vector3){ 0.009f, 0.008f, 0.010f }, C_TRITIUM);

    // ---- trigger group + right hand ----
    Part((Vector3){ 0, -0.220f, 0.030f }, (Vector3){ 0.070f, 0.030f, 0.170f }, C_GUN);
    Part((Vector3){ 0, -0.175f, 0.075f }, (Vector3){ 0.016f, 0.050f, 0.016f }, C_STEEL);
    HandSpec rh = {
        .palm = { 0.050f, -0.300f, 0.150f }, .palmSize = { 0.075f, 0.130f, 0.100f },
        .knuckle = { 0.040f, -0.240f, 0.090f }, .stackStep = { 0, -0.032f, 0 }, .fingers = 4,
        .seg1 = { -0.006f, -0.004f, -0.070f }, .seg2 = { -0.040f, -0.006f, -0.010f },
        .thumbA = { 0.020f, -0.205f, 0.165f }, .thumbB = { -0.048f, -0.230f, 0.085f },
        .wrist = { 0.075f, -0.375f, 0.180f }, .anchor = { 0.400f, -0.700f, 0.420f },
        .fingerTh = 0.027f, .armTh = 0.078f, .curl = 0.35f,
        .triggerPull = triggerPull
    };
    DrawHandSpec(&rh);

    // ---- left hand: rides the pump, feeds shells during a reload ----
    Vector3 lHand = { -0.020f, -0.175f, pz + 0.020f };
    if (reloading) {
        // reach to the belt, carry a shell to the port, then slap the pump
        float reach = Phase(load, 0.10f, 0.30f) * (1.0f - Phase(load, 0.62f, 0.80f));
        Vector3 belt = { 0.020f, -0.420f, 0.020f };
        Vector3 port = { 0.030f, -0.150f, -0.060f };
        lHand = Vector3Lerp(lHand, belt, reach);
        float seat = Phase(load, 0.45f, 0.62f) * (1.0f - Phase(load, 0.70f, 0.85f));
        lHand = Vector3Lerp(lHand, port, seat);
        if (load > 0.85f) lHand.z += sinf((load - 0.85f) / 0.15f * PI) * 0.08f;
    }
    HandSpec lh = rh;
    lh.palm = lHand;
    lh.palmSize = (Vector3){ 0.055f, 0.095f, 0.155f };
    lh.knuckle = Vector3Add(lHand, (Vector3){ 0.045f, 0.050f, 0.060f });
    lh.stackStep = (Vector3){ 0, 0, -0.038f };
    lh.seg1 = (Vector3){ 0.042f, 0.000f, -0.005f };
    lh.seg2 = (Vector3){ 0.015f, -0.032f, 0.000f };
    lh.thumbA = Vector3Add(lHand, (Vector3){ -0.008f, 0.042f, 0.090f });
    lh.thumbB = Vector3Add(lHand, (Vector3){ -0.018f, 0.032f, -0.040f });
    lh.wrist = Vector3Add(lHand, (Vector3){ -0.030f, -0.028f, 0.110f });
    lh.anchor = (Vector3){ -0.410f, -0.620f, -0.380f };
    lh.fingerTh = 0.025f; lh.armTh = 0.070f;
    lh.curl = 0.50f; lh.triggerPull = 0.0f;
    DrawHandSpec(&lh);

    // ---- effects ----
    DrawMuzzleFlash((Vector3){ 0, -0.030f, -1.280f }, 0.120f, muzzleTimer);
    if (shotAge >= 0.0f && shotAge < 0.42f)
        DrawShell((Vector3){ 0.058f, -0.095f, -0.050f }, shotAge, 1.0f);
    // red hull being loaded during a reload
    if (reloading && load > 0.30f && load < 0.66f) {
        float gt = Phase(load, 0.30f, 0.66f);
        Vector3 sp = Vector3Lerp((Vector3){ 0.020f, -0.420f, 0.020f },
                                 (Vector3){ 0.030f, -0.170f, -0.070f }, gt);
        Part(sp, (Vector3){ 0.026f, 0.026f, 0.058f }, (Color){ 150, 30, 26, 255 });
        Part(Vector3Add(sp, (Vector3){ 0, 0, 0.030f }),
             (Vector3){ 0.028f, 0.028f, 0.012f }, C_BRASS);
    }
}

void Weapon_DrawViewmodel(int index, Vector3 off, float muzzleTimer, float reloadT,
                          bool emptyReload, float adsBlend, float time,
                          float sprintBlend, float moveRoll, float shotAge,
                          float switchT, float slideBlend) {
    s_animTime = time;
    float ab = ClampF(adsBlend, 0.0f, 1.0f);
    s_adsBlend = ab;
    float sl = ClampF(slideBlend, 0.0f, 1.0f);
    float damp = 1.0f - ab * 0.82f;
    float sc = 1.0f - sprintBlend;
    ReloadBeats beats = ReloadBeats_Get(emptyReload);

    // Hip and ADS anchors are the local sight-line origin. In ADS the sight
    // sits exactly on the camera axis, so the crosshair is the point of aim.
    Vector3 hip = { 0.355f, -0.381f, -1.450f };
    Vector3 ads = { 0.000f,  0.000f, -1.100f };
    float hipYaw = 5.0f, hipPitch = 1.0f;
    if (index == 1) {
        hip = (Vector3){ 0.300f, -0.340f, -1.258f };
        ads = (Vector3){ 0.000f,  0.000f, -1.060f };
        hipYaw = 4.0f; hipPitch = 0.8f;
    } else if (index == 2) {
        hip = (Vector3){ 0.280f, -0.320f, -1.340f };
        ads = (Vector3){ 0.000f,  0.000f, -1.020f };
        hipYaw = 3.5f; hipPitch = 0.6f;
    } else if (index == 3) {
        hip = (Vector3){ 0.310f, -0.350f, -1.300f };
        ads = (Vector3){ 0.000f,  0.000f, -1.040f };
        hipYaw = 4.5f; hipPitch = 0.9f;
    }

    Vector3 pos = Vector3Lerp(hip, ads, ab);
    pos.x += off.x * damp;
    pos.y += off.y * damp;
    pos.z += off.z;
    // breathing at rest, heavier runner sway while sprinting
    pos.x += cosf(time * 1.3f) * 0.0026f * damp * sc;
    pos.y += sinf(time * 1.7f) * 0.0032f * damp * sc;
    pos.x += sinf(time * 6.2f) * 0.010f * sprintBlend;
    pos.y += fabsf(cosf(time * 6.2f)) * 0.008f * sprintBlend;
    // sprint: drop the muzzle and pull the gun toward the body
    pos.y -= 0.130f * sprintBlend;
    pos.x += 0.050f * sprintBlend;
    pos.z += 0.060f * sprintBlend;
    // weapon switch: rise from below with a little roll
    pos.y -= 0.320f * switchT;
    pos.x += 0.060f * switchT;

    float roll = 0.0f, pitch = 0.0f;
    ReloadPose(reloadT, &pos, &roll, &pitch);
    ImpactJolt(reloadT, beats.insert, 1.0f, &pos, &roll, &pitch);
    ImpactJolt(reloadT, beats.slap, 0.32f, &pos, &roll, &pitch);

    float recoil = 0.0f, recoilSide = 0.0f, recoilBack = 0.0f;
    if (shotAge >= 0.0f && shotAge < 0.6f) {
        // Two-stage spring: a sharp punch that decays fast plus a slower
        // settle, so the gun snaps back instead of sliding home linearly.
        float kick = expf(-shotAge * 26.0f);
        float settle = expf(-shotAge * 6.5f);
        float base = (index == 0 ? 3.4f : index == 1 ? 2.6f
                    : index == 3 ? 5.2f : 1.3f);
        recoil = base * (0.62f * kick + 0.38f * settle);
        recoilSide = ((index & 1) ? -1.0f : 1.0f) * kick * 1.1f;
        recoilBack = kick * (index == 3 ? 0.045f : 0.022f);
    }
    pos.z += recoilBack;
    // Combat slide: drop and cant the gun while the camera dips.
    pos.y -= 0.145f * sl;
    pos.x += 0.055f * sl;
    pos.z += 0.030f * sl;
    roll += 20.0f * sl;
    pitch += -13.0f * sl;

    rlPushMatrix();
    rlTranslatef(pos.x, pos.y, pos.z);
    rlRotatef(hipYaw * (1.0f - ab), 0, 1, 0);
    rlRotatef(hipPitch * (1.0f - ab), 1, 0, 0);
    // rotations below pivot around the grip so recoil/reload/sprint arc
    // naturally instead of swinging the whole gun around the camera.
    rlTranslatef(0, -0.22f, 0.05f);
    rlRotatef(roll + recoilSide + moveRoll * (1.0f - ab) + 13.0f * sprintBlend + 14.0f * switchT, 0, 0, 1);
    rlRotatef(pitch + recoil - 22.0f * sprintBlend - 28.0f * switchT, 1, 0, 0);
    // swing the muzzle outboard while sprinting so the gun reads in profile
    // instead of pointing its buttpad at the camera
    rlRotatef(26.0f * sprintBlend, 0, 1, 0);
    rlRotatef(-18.0f * switchT, 0, 1, 0); // new weapon swings in from the side
    rlTranslatef(0, 0.22f, -0.05f);

    if (index == 0) DrawPistolModel(muzzleTimer, reloadT, shotAge, emptyReload);
    else if (index == 1) DrawAKRModel(muzzleTimer, reloadT, shotAge, emptyReload);
    else if (index == 2) DrawSniperModel(muzzleTimer, reloadT, shotAge, emptyReload);
    else DrawShotgunModel(muzzleTimer, reloadT, shotAge, emptyReload);
    rlPopMatrix();
}

void Weapon_DrawScopeOverlay(void) {
    int sw = GetScreenWidth();
    int sh = GetScreenHeight();
    float scopeSize = (float)sh * 0.86f;
    float left   = (sw - scopeSize) * 0.5f;
    float top    = (sh - scopeSize) * 0.5f;
    float right  = left + scopeSize;
    float bottom = top + scopeSize;
    DrawRectangle(0, 0, sw, (int)top, BLACK);
    DrawRectangle(0, (int)bottom, sw, sh - (int)bottom, BLACK);
    DrawRectangle(0, (int)top, (int)left, (int)scopeSize, BLACK);
    DrawRectangle((int)right, (int)top, sw - (int)right, (int)scopeSize, BLACK);
    Vector2 center = { sw * 0.5f, sh * 0.5f };
    float r = scopeSize * 0.5f;
    DrawCircleLinesV(center, r, BLACK);
    DrawCircleLinesV(center, r - 2.0f, (Color){ 60, 60, 60, 255 });
    DrawCircleLinesV(center, r - 4.0f, (Color){ 25, 25, 25, 255 });
    DrawCircleV(center, r - 6, (Color){ 120, 160, 200, 14 });
    float glint = sinf((float)GetTime() * 0.8f) * r * 0.15f;
    DrawCircleV((Vector2){ center.x - r * 0.25f + glint * 0.2f, center.y - r * 0.28f }, r * 0.10f, (Color){ 255, 255, 255, 16 });
    // range ticks glow
    Color lineCol = (Color){ 15, 15, 15, 255 };
    DrawLine((int)(center.x - r + 6), (int)center.y, (int)(center.x - 8), (int)center.y, lineCol);
    DrawLine((int)(center.x + 8), (int)center.y, (int)(center.x + r - 6), (int)center.y, lineCol);
    DrawLine((int)center.x, (int)(center.y - r + 6), (int)center.x, (int)(center.y - 8), lineCol);
    DrawLine((int)center.x, (int)(center.y + 8), (int)center.x, (int)(center.y + r - 6), lineCol);
    for (int i = 1; i <= 5; i++) {
        int o = i * 22;
        DrawLine((int)(center.x - 4), (int)(center.y + o), (int)(center.x + 4), (int)(center.y + o), lineCol);
        DrawLine((int)(center.x - 4), (int)(center.y - o), (int)(center.x + 4), (int)(center.y - o), lineCol);
        DrawLine((int)(center.x + o), (int)(center.y - 4), (int)(center.x + o), (int)(center.y + 4), lineCol);
        DrawLine((int)(center.x - o), (int)(center.y - 4), (int)(center.x - o), (int)(center.y + 4), lineCol);
    }
    DrawCircleV(center, 1.8f, (Color){ 220, 40, 40, 255 });
    DrawCircleV(center, 4.5f, (Color){ 220, 40, 40, 60 });
}

void Weapon_DrawHitMarker(float timer, int type) {
    if (timer <= 0.0f) return;
    float t = timer / HITMARKER_TIME;
    unsigned char a = (unsigned char)(255 * t);
    int cx = GetScreenWidth() / 2;
    int cy = GetScreenHeight() / 2;
    Color col; float size, gap, thick;
    if (type == 4)      { col = (Color){ 255, 60, 60, a };   size = 22 + (1-t)*10; gap = 7; thick = 3.5f; } // headshot kill
    else if (type == 3) { col = (Color){ 255, 70, 70, a };   size = 18 + (1-t)*8; gap = 6; thick = 3.0f; }
    else if (type == 2) { col = (Color){ 255, 215, 70, a };  size = 15 + (1-t)*5; gap = 5; thick = 2.5f; }
    else                { col = (Color){ 245, 245, 245, a }; size = 11; gap = 4; thick = 2.0f; }
    Vector2 c = { (float)cx, (float)cy };
    DrawLineEx((Vector2){ c.x - size, c.y - size }, (Vector2){ c.x - gap, c.y - gap }, thick, col);
    DrawLineEx((Vector2){ c.x + size, c.y - size }, (Vector2){ c.x + gap, c.y - gap }, thick, col);
    DrawLineEx((Vector2){ c.x - size, c.y + size }, (Vector2){ c.x - gap, c.y + gap }, thick, col);
    DrawLineEx((Vector2){ c.x + size, c.y + size }, (Vector2){ c.x + gap, c.y + gap }, thick, col);
    if (type == 4 || type == 2) {
        // skull dot for headshots
        DrawCircleV(c, 3.0f, col);
    }
}
