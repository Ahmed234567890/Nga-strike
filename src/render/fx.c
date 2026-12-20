#include "render/fx.h"
#include "rlgl.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- Explosion asset atlas ------------------------------------------------
// The fireball/smoke flipbook is a CC0 asset (see assets/CREDITS.md). Frames
// 0-59 are the animated blast, 60-63 are white alpha masks used to tint dust
// and hot smoke without darkening the texture. If the PNG is missing the game
// falls back to a generated soft puff so a bare executable still runs.
static Texture2D gExploTex = { 0 };
static Texture2D gGlowTex = { 0 };
static Texture2D gRingTex = { 0 };
static Texture2D gScorchTex = { 0 };
static int gExploFrames = 1;
static int gExploCols = 1;
static int gExploRows = 1;
static int gExploCell = 128;

static Texture2D LoadFxTexture(const char* filename) {
    char a[512], b[512], c[512];
    snprintf(a, sizeof(a), "./assets/images/%s", filename);
    snprintf(b, sizeof(b), "./assets/%s", filename);
    snprintf(c, sizeof(c), "./%s", filename);
    if (FileExists(a)) return LoadTexture(a);
    if (FileExists(b)) return LoadTexture(b);
    if (FileExists(c)) return LoadTexture(c);
    if (FileExists(filename)) return LoadTexture(filename);
    return (Texture2D){ 0 };
}

static Texture2D MakeRadialGlow(int size) {
    Image img = GenImageColor(size, size, BLANK);
    Color* px = (Color*)img.data;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float dx = (x + 0.5f) / (float)size * 2.0f - 1.0f;
            float dy = (y + 0.5f) / (float)size * 2.0f - 1.0f;
            float r = sqrtf(dx * dx + dy * dy);
            float a = 1.0f - r;
            if (a < 0.0f) a = 0.0f;
            a = a * a * a;
            px[y * size + x] = (Color){ 255, 255, 255, (unsigned char)(a * 255.0f) };
        }
    }
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    if (t.id) SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    return t;
}

static Texture2D MakeShockRing(int size) {
    Image img = GenImageColor(size, size, BLANK);
    Color* px = (Color*)img.data;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float dx = (x + 0.5f) / (float)size * 2.0f - 1.0f;
            float dy = (y + 0.5f) / (float)size * 2.0f - 1.0f;
            float r = sqrtf(dx * dx + dy * dy);
            float band = expf(-powf((r - 0.72f) / 0.15f, 2.0f));
            float ang = atan2f(dy, dx);
            float n = 0.68f + 0.32f * (0.5f + 0.5f * sinf(ang * 13.0f + sinf(ang * 5.0f) * 2.0f + r * 10.0f));
            float edge = 1.0f - r;
            if (edge < 0.0f) edge = 0.0f;
            edge = fminf(1.0f, edge * 9.0f);
            float a = band * n * edge;
            px[y * size + x] = (Color){ 255, 255, 255, (unsigned char)(a * 245.0f) };
        }
    }
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    if (t.id) SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    return t;
}

// Irregular radial soot mask. Kept white so the existing decal colour drives
// the tint; the alpha channel shapes an uneven, soft-edged scorch mark.
static Texture2D MakeScorchTex(int size) {
    Image img = GenImageColor(size, size, BLANK);
    Color* px = (Color*)img.data;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float dx = (x + 0.5f) / (float)size * 2.0f - 1.0f;
            float dy = (y + 0.5f) / (float)size * 2.0f - 1.0f;
            float r = sqrtf(dx * dx + dy * dy);
            float ang = atan2f(dy, dx);
            float edge = 0.80f + 0.09f * sinf(ang * 3.0f + 1.1f)
                              + 0.06f * sinf(ang * 7.0f + 0.3f)
                              + 0.04f * sinf(ang * 13.0f + 2.0f);
            float a = ClampF((edge - r) / 0.42f, 0.0f, 1.0f);
            a = a * a * (3.0f - 2.0f * a);
            float rays = 0.68f + 0.32f * (0.5f + 0.5f * sinf(ang * 11.0f + r * 9.0f));
            float dense = ClampF(1.0f - r * 0.65f, 0.0f, 1.0f);
            float alpha = a * (0.55f + 0.45f * dense) * rays;
            if (r < 0.30f) alpha *= 0.85f + 0.15f * (0.5f + 0.5f * sinf(dx * 29.0f + dy * 37.0f));
            px[y * size + x] = (Color){ 255, 255, 255, (unsigned char)(ClampF(alpha, 0.0f, 1.0f) * 255.0f) };
        }
    }
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    if (t.id) SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    return t;
}

static void MakeFallbackAtlas(void) {
    const int S = 128;
    Image img = GenImageColor(S, S, BLANK);
    Color* px = (Color*)img.data;
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            float dx = (x + 0.5f) / (float)S * 2.0f - 1.0f;
            float dy = (y + 0.5f) / (float)S * 2.0f - 1.0f;
            float r = sqrtf(dx * dx + dy * dy);
            float a = 1.0f - r;
            if (a < 0.0f) a = 0.0f;
            a = a * a;
            float n = 0.72f + 0.28f * (0.5f + 0.5f * sinf(dx * 18.0f + dy * 13.0f));
            px[y * S + x] = (Color){ 235, 220, 200, (unsigned char)(a * n * 235.0f) };
        }
    }
    gExploTex = LoadTextureFromImage(img);
    UnloadImage(img);
    if (gExploTex.id) SetTextureFilter(gExploTex, TEXTURE_FILTER_BILINEAR);
    gExploFrames = 1;
    gExploCols = 1;
    gExploRows = 1;
    gExploCell = S;
}

void FX_LoadAssets(void) {
    if (gExploTex.id || gGlowTex.id || gRingTex.id || gScorchTex.id) return;
    gExploTex = LoadFxTexture("fx_explosion.png");
    if (gExploTex.id && gExploTex.width % EXPLOSION_ATLAS_COLS == 0 &&
        gExploTex.height % EXPLOSION_ATLAS_ROWS == 0) {
        gExploCols = EXPLOSION_ATLAS_COLS;
        gExploRows = EXPLOSION_ATLAS_ROWS;
        gExploFrames = EXPLOSION_ATLAS_FRAMES;
        gExploCell = gExploTex.width / EXPLOSION_ATLAS_COLS;
        if (gExploTex.height / EXPLOSION_ATLAS_ROWS < gExploCell)
            gExploCell = gExploTex.height / EXPLOSION_ATLAS_ROWS;
        SetTextureFilter(gExploTex, TEXTURE_FILTER_BILINEAR);
        TraceLog(LOG_INFO, "FX: explosion atlas %dx%d, %d frames, %d px cells",
                 gExploTex.width, gExploTex.height, gExploFrames, gExploCell);
    } else {
        if (gExploTex.id) UnloadTexture(gExploTex);
        gExploTex = (Texture2D){ 0 };
        MakeFallbackAtlas();
        TraceLog(LOG_WARNING, "FX: missing assets/images/fx_explosion.png (using procedural fallback)");
    }
    gGlowTex = MakeRadialGlow(128);
    gRingTex = MakeShockRing(256);
    gScorchTex = MakeScorchTex(256);
}

void FX_UnloadAssets(void) {
    if (gExploTex.id) UnloadTexture(gExploTex);
    if (gGlowTex.id) UnloadTexture(gGlowTex);
    if (gRingTex.id) UnloadTexture(gRingTex);
    if (gScorchTex.id) UnloadTexture(gScorchTex);
    gExploTex = (Texture2D){ 0 };
    gGlowTex = (Texture2D){ 0 };
    gRingTex = (Texture2D){ 0 };
    gScorchTex = (Texture2D){ 0 };
    gExploFrames = 1;
    gExploCols = 1;
    gExploRows = 1;
    gExploCell = 128;
}

static Rectangle ExploFrameRect(int frame) {
    if (frame < 0) frame = 0;
    if (frame >= gExploFrames) frame = gExploFrames - 1;
    int col = frame % gExploCols;
    int row = frame / gExploCols;
    if (row >= gExploRows) row = gExploRows - 1;
    return (Rectangle){ (float)(col * gExploCell), (float)(row * gExploCell),
                        (float)gExploCell, (float)gExploCell };
}

void FX_InitExplosions(Explosion* e, int ec) {
    if (!e || ec <= 0) return;
    memset(e, 0, sizeof(Explosion) * (size_t)ec);
}

void FX_Init(Particle* p, int pc, Tracer* t, int tc, Decal* d, int dc) {
    for (int i = 0; i < pc; i++) p[i].life = 0;
    for (int i = 0; i < tc; i++) t[i].timer = 0;
    for (int i = 0; i < dc; i++) d[i].timer = 0;
}

static void SpawnOne(Particle* p, int pc, Vector3 pos, Vector3 vel,
                     float life, float s0, float s1, Color c, float grav, float drag) {
    int best = -1;
    for (int i = 0; i < pc; i++) {
        if (p[i].life <= 0.0f) { best = i; break; }
    }
    if (best < 0) {
        best = 0;
        for (int i = 1; i < pc; i++) if (p[i].life < p[best].life) best = i;
    }
    p[best].position = pos;
    p[best].velocity = vel;
    p[best].life = life;
    p[best].maxLife = life;
    p[best].size0 = s0;
    p[best].size1 = s1;
    p[best].color = c;
    p[best].gravity = grav;
    p[best].drag = drag;
}

void FX_SpawnSpark(Particle* p, int pc, Vector3 pos, int n) {
    for (int i = 0; i < n; i++) {
        Vector3 v = { RandRange(-5, 5), RandRange(0.5f, 6.0f), RandRange(-5, 5) };
        Color c = (i & 1) ? (Color){ 255, 210, 110, 255 } : (Color){ 255, 120, 40, 255 };
        if ((i % 5) == 0) c = (Color){ 255, 255, 240, 255 };
        SpawnOne(p, pc, pos, v, RandRange(0.15f, 0.5f), RandRange(0.03f, 0.075f), 0.01f, c, -11.0f, 1.2f);
    }
}

void FX_SpawnWoodSplinters(Particle* p, int pc, Vector3 pos, int n) {
    for (int i = 0; i < n; i++) {
        Vector3 v = { RandRange(-4.5f, 4.5f), RandRange(0.8f, 5.5f), RandRange(-4.5f, 4.5f) };
        Color c = (i & 3) == 0 ? (Color){ 168, 128, 78, 255 }
                : (i & 3) == 1 ? (Color){ 120, 86, 50, 255 }
                : (i & 3) == 2 ? (Color){ 92, 64, 38, 255 }
                               : (Color){ 205, 172, 122, 255 };
        SpawnOne(p, pc, pos, v, RandRange(0.35f, 0.8f), RandRange(0.035f, 0.085f),
                 0.02f, c, -14.0f, 0.9f);
    }
    // A little dust so the break reads as a burst, not a pile of dots.
    for (int i = 0; i < n / 3; i++) {
        Vector3 v = { RandRange(-0.7f, 0.7f), RandRange(0.3f, 1.2f), RandRange(-0.7f, 0.7f) };
        SpawnOne(p, pc, pos, v, RandRange(0.3f, 0.6f), 0.06f, 0.2f,
                 (Color){ 176, 156, 126, 120 }, 1.0f, 1.4f);
    }
}

void FX_SpawnBlood(Particle* p, int pc, Vector3 pos, int n) {    for (int i = 0; i < n; i++) {
        Vector3 v = { RandRange(-3.2f, 3.2f), RandRange(-0.5f, 3.8f), RandRange(-3.2f, 3.2f) };
        Color c = (i & 3) == 0 ? (Color){ 120, 8, 8, 255 } : (Color){ 185, 22, 22, 255 };
        SpawnOne(p, pc, pos, v, RandRange(0.25f, 0.6f), RandRange(0.045f, 0.095f), 0.015f, c, -13.0f, 0.8f);
    }
}

void FX_SpawnHeadBlood(Particle* p, int pc, Vector3 pos, int n) {
    for (int i = 0; i < n; i++) {
        Vector3 v = { RandRange(-4.5f, 4.5f), RandRange(0.0f, 5.0f), RandRange(-4.5f, 4.5f) };
        SpawnOne(p, pc, pos, v, RandRange(0.3f, 0.7f), RandRange(0.05f, 0.11f), 0.015f,
                 (Color){ 210, 30, 30, 255 }, -13.0f, 0.7f);
    }
    // fine mist
    for (int i = 0; i < n / 2; i++) {
        Vector3 v = { RandRange(-1.2f, 1.2f), RandRange(0.4f, 1.6f), RandRange(-1.2f, 1.2f) };
        SpawnOne(p, pc, pos, v, RandRange(0.5f, 1.0f), 0.10f, 0.30f,
                 (Color){ 160, 20, 20, 120 }, 0.8f, 1.6f);
    }
}

void FX_SpawnSmoke(Particle* p, int pc, Vector3 pos, int n) {
    for (int i = 0; i < n; i++) {
        Vector3 v = { RandRange(-0.4f, 0.4f), RandRange(0.6f, 1.5f), RandRange(-0.4f, 0.4f) };
        SpawnOne(p, pc, pos, v, RandRange(0.4f, 0.9f), 0.08f, 0.24f,
                 (Color){ 200, 200, 200, 130 }, 1.2f, 1.2f);
    }
}

void FX_SpawnMuzzleSmoke(Particle* p, int pc, Vector3 pos, Vector3 dir, int n) {
    // Small and forward: the muzzle sits 0.6m from the camera, so big/long
    // smoke turns into screen-filling blobs when firing.
    for (int i = 0; i < n; i++) {
        Vector3 at = Vector3Add(pos, Vector3Scale(dir, 0.45f));
        Vector3 v = Vector3Add(Vector3Scale(dir, RandRange(1.5f, 2.5f)),
                                (Vector3){ RandRange(-0.3f, 0.3f), RandRange(0.2f, 0.7f), RandRange(-0.3f, 0.3f) });
        SpawnOne(p, pc, at, v, RandRange(0.25f, 0.45f), 0.04f, 0.12f,
                 (Color){ 210, 205, 195, 90 }, 1.5f, 2.0f);
    }
}

void FX_SpawnPickupBurst(Particle* p, int pc, Vector3 pos, Color color) {
    for (int i = 0; i < 14; i++) {
        float a = ((float)i / 14.0f) * 2.0f * PI;
        Vector3 v = { cosf(a) * 2.5f, 2.0f, sinf(a) * 2.5f };
        SpawnOne(p, pc, pos, v, RandRange(0.3f, 0.6f), 0.06f, 0.01f, color, -4.0f, 1.5f);
    }
}

void FX_SpawnCasing(Particle* p, int pc, Vector3 pos, Vector3 right) {
    Vector3 v = Vector3Add(Vector3Scale(right, RandRange(1.2f, 2.2f)),
                            (Vector3){ RandRange(-0.3f, 0.3f), RandRange(1.5f, 2.6f), RandRange(-0.3f, 0.3f) });
    SpawnOne(p, pc, pos, v, RandRange(0.5f, 0.9f), 0.035f, 0.03f,
             (Color){ 232, 190, 90, 255 }, -9.5f, 0.4f);
}

void FX_SpawnHelmetPop(Particle* p, int pc, Vector3 pos) {
    for (int i = 0; i < 8; i++) {
        Vector3 v = { RandRange(-3, 3), RandRange(2.0f, 5.0f), RandRange(-3, 3) };
        Color c = (i & 1) ? (Color){ 60, 62, 66, 255 } : (Color){ 95, 98, 105, 255 };
        SpawnOne(p, pc, pos, v, RandRange(0.4f, 0.8f), 0.07f, 0.05f, c, -11.0f, 0.6f);
    }
    FX_SpawnSpark(p, pc, pos, 4);
}

static int FindExplosionSlot(Explosion* e, int ec) {
    int slot = -1;
    for (int i = 0; i < ec; i++) {
        if (!e[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        for (int i = 1; i < ec; i++)
            if (e[i].age > e[slot].age) slot = i;
    }
    return slot;
}

// GTA-style blast: a short white flash, an expanding rolling fireball, a hot
// dust ring, buoyant black smoke, metal chunks and embers. The flipbook
// supplies the organic fire/smoke silhouette; everything else is world-space
// so it keeps its volume as the camera circles the blast.
void FX_SpawnExplosion(Explosion* ex, int ec, Particle* p, int pc,
                       Vector3 pos, int power) {
    if (!ex || ec <= 0) return;
    int slot = FindExplosionSlot(ex, ec);
    Explosion* e = &ex[slot];
    memset(e, 0, sizeof(*e));
    e->active = true;
    e->origin = pos;
    e->age = 0.0f;
    e->life = 5.8f;
    e->power = (float)power;
    e->seed = RandomFloat() * 100.0f;

    float scale = ClampF((float)power / 5.0f, 0.70f, 2.0f);

    // Rolling fire puffs. Additive so they bloom over the scene and let the
    // dark smoke behind them read as silhouette.
    for (int i = 0; i < EXPLOSION_FIRE_PUFFS; i++) {
        ExplosionPuff* f = &e->fire[i];
        float a = ((float)i / (float)EXPLOSION_FIRE_PUFFS) * 2.0f * PI
                + RandRange(-0.38f, 0.38f);
        float rad = RandRange(0.05f, 0.85f) * scale;
        float sp = RandRange(1.2f, 4.8f) * scale;
        f->position = (Vector3){ pos.x + cosf(a) * rad,
                                 pos.y + RandRange(-0.15f, 0.85f),
                                 pos.z + sinf(a) * rad };
        f->velocity = (Vector3){ cosf(a) * sp,
                                 RandRange(1.4f, 6.2f) * scale,
                                 sinf(a) * sp };
        f->delay = RandRange(0.0f, 0.08f);
        f->life = RandRange(0.50f, 0.98f);
        f->size0 = RandRange(0.70f, 1.25f) * scale;
        f->size1 = RandRange(2.1f, 3.8f) * scale;
        f->rot = RandRange(0.0f, 2.0f * PI);
        f->spin = RandRange(-1.8f, 1.8f);
        f->drag = 2.0f;
        f->gravity = 1.4f;
        f->alpha = RandRange(0.60f, 0.90f);
        f->frame = 1 + (i * 7) % 11;   // 1..11: white core -> orange roll
        f->frameCount = 12;
        f->fps = RandRange(30.0f, 42.0f);
        f->tint = (Color){ 255,
                           (unsigned char)(175 + RandRange(0.0f, 45.0f)),
                           (unsigned char)(105 + RandRange(0.0f, 40.0f)), 255 };
        f->additive = true;
    }

    // Main billowing smoke cloud: dark, buoyant, long-lived. The first puffs
    // are close to the fire (warm), later ones rise into a taller column.
    for (int i = 0; i < EXPLOSION_SMOKE_PUFFS; i++) {
        ExplosionPuff* s = &e->smoke[i];
        float a = RandomFloat() * 2.0f * PI;
        float rad = RandRange(0.10f, 0.95f) * scale;
        float sp = RandRange(0.35f, 2.10f) * scale;
        s->position = (Vector3){ pos.x + cosf(a) * rad,
                                 pos.y + RandRange(-0.25f, 0.90f),
                                 pos.z + sinf(a) * rad };
        s->velocity = (Vector3){ cosf(a) * sp,
                                 RandRange(0.9f, 2.9f) * scale,
                                 sinf(a) * sp };
        s->delay = RandRange(0.0f, 0.32f);
        s->life = RandRange(2.7f, 4.9f);
        s->size0 = RandRange(0.95f, 1.60f) * scale;
        s->size1 = RandRange(3.4f, 5.6f) * scale;
        s->rot = RandRange(0.0f, 2.0f * PI);
        s->spin = RandRange(-0.30f, 0.30f);
        s->drag = 1.0f;
        s->gravity = RandRange(0.35f, 0.95f);
        s->alpha = RandRange(0.55f, 0.78f);
        s->frame = 30 + (i * 7) % 18;  // 30..47: dense to wispy smoke
        s->frameCount = 1;
        s->fps = 0.0f;
        unsigned char v = (unsigned char)(176 + RandRange(0.0f, 58.0f));
        s->tint = (Color){ v, (unsigned char)(v - 7), (unsigned char)(v - 14), 255 };
        s->additive = false;
    }
    // A few translucent hot-smoke puffs use the white mask frames so the
    // fire's warm underlight survives against the dark soot.
    for (int i = 0; i < 5; i++) {
        ExplosionPuff* s = &e->smoke[EXPLOSION_SMOKE_PUFFS - 1 - i];
        memset(s, 0, sizeof(*s));
        float a = RandomFloat() * 2.0f * PI;
        float rad = RandRange(0.15f, 0.75f) * scale;
        s->position = (Vector3){ pos.x + cosf(a) * rad,
                                 pos.y + RandRange(0.0f, 0.8f),
                                 pos.z + sinf(a) * rad };
        s->velocity = (Vector3){ cosf(a) * RandRange(0.3f, 1.2f),
                                 RandRange(0.6f, 1.8f), sinf(a) * RandRange(0.3f, 1.2f) };
        s->delay = RandRange(0.0f, 0.16f);
        s->life = RandRange(1.1f, 2.1f);
        s->size0 = RandRange(0.65f, 1.0f) * scale;
        s->size1 = RandRange(2.0f, 3.3f) * scale;
        s->rot = RandRange(0.0f, 2.0f * PI);
        s->spin = RandRange(-0.5f, 0.5f);
        s->drag = 1.4f;
        s->gravity = 0.45f;
        s->alpha = RandRange(0.26f, 0.40f);
        s->frame = 60 + (i % 4);       // white alpha masks
        s->frameCount = 1;
        s->fps = 0.0f;
        s->tint = (Color){ 150, 90, 52, 255 };
        s->additive = false;
    }

    // Ground-hugging dust ring. The puffs race outward at road height and
    // leave a hazy collar around the barrel.
    for (int i = 0; i < EXPLOSION_DUST_PUFFS; i++) {
        ExplosionPuff* d = &e->dust[i];
        float a = ((float)i / (float)EXPLOSION_DUST_PUFFS) * 2.0f * PI
                + RandRange(-0.22f, 0.22f);
        float rad = RandRange(0.35f, 0.80f) * scale;
        float sp = RandRange(4.4f, 10.5f) * scale;
        d->position = (Vector3){ pos.x + cosf(a) * rad,
                                 RandRange(0.10f, 0.28f),
                                 pos.z + sinf(a) * rad };
        d->velocity = (Vector3){ cosf(a) * sp,
                                 RandRange(0.45f, 2.1f) * scale,
                                 sinf(a) * sp };
        d->delay = RandRange(0.0f, 0.035f);
        d->life = RandRange(0.85f, 1.65f);
        d->size0 = RandRange(0.50f, 0.90f) * scale;
        d->size1 = RandRange(1.7f, 3.1f) * scale;
        d->rot = RandRange(0.0f, 2.0f * PI);
        d->spin = RandRange(-0.7f, 0.7f);
        d->drag = 2.6f;
        d->gravity = 0.20f;
        d->alpha = RandRange(0.30f, 0.46f);
        d->frame = 60 + (i % 4);
        d->frameCount = 1;
        d->fps = 0.0f;
        d->tint = (Color){ 195, 178, 152, 255 };
        d->additive = false;
    }

    // Heavy debris: barrel steel and dirt clods. They arc, spin, bounce and
    // settle while the smoke rises above them.
    for (int i = 0; i < EXPLOSION_DEBRIS; i++) {
        ExplosionDebris* d = &e->debris[i];
        float a = RandomFloat() * 2.0f * PI;
        float sp = RandRange(3.0f, 11.0f) * scale;
        d->position = (Vector3){ pos.x + cosf(a) * RandRange(0.0f, 0.35f),
                                 pos.y + RandRange(-0.35f, 0.75f),
                                 pos.z + sinf(a) * RandRange(0.0f, 0.35f) };
        d->velocity = (Vector3){ cosf(a) * sp,
                                 RandRange(3.5f, 12.5f) * scale,
                                 sinf(a) * sp };
        d->age = 0.0f;
        d->life = RandRange(2.6f, 4.6f);
        d->size = RandRange(0.055f, 0.170f);
        d->rx = RandRange(0.0f, 2.0f * PI);
        d->ry = RandRange(0.0f, 2.0f * PI);
        d->rz = RandRange(0.0f, 2.0f * PI);
        d->spinX = RandRange(-14.0f, 14.0f);
        d->spinY = RandRange(-14.0f, 14.0f);
        d->spinZ = RandRange(-14.0f, 14.0f);
        d->hot = (i < 5) ? RandRange(0.55f, 1.0f) : 0.0f;
        if ((i & 3) == 0) d->color = (Color){ 96, 44, 32, 255 };      // rusty red
        else if ((i & 3) == 1) d->color = (Color){ 88, 76, 58, 255 }; // dirty steel
        else if ((i & 3) == 2) d->color = (Color){ 118, 106, 88, 255 };// road crust
        else d->color = (Color){ 46, 44, 42, 255 };                   // soot
    }

    // Bright embers with long, thin streaks. These are separate from the
    // generic particle pool so they can use additive blending and streaks.
    for (int i = 0; i < EXPLOSION_SPARKS; i++) {
        ExplosionSpark* s = &e->sparks[i];
        float a = RandomFloat() * 2.0f * PI;
        float sp = RandRange(6.0f, 22.0f) * scale;
        s->position = (Vector3){ pos.x + RandRange(-0.15f, 0.15f),
                                 pos.y + RandRange(-0.25f, 0.55f),
                                 pos.z + RandRange(-0.15f, 0.15f) };
        s->velocity = (Vector3){ cosf(a) * sp * 0.85f,
                                 RandRange(-0.5f, 10.0f) * scale,
                                 sinf(a) * sp * 0.85f };
        s->age = 0.0f;
        s->life = RandRange(0.35f, 1.25f);
        s->size = RandRange(0.020f, 0.070f) * scale;
        if ((i % 6) == 0) s->color = (Color){ 255, 250, 225, 255 };
        else if ((i & 1)) s->color = (Color){ 255, 196, 85, 255 };
        else s->color = (Color){ 255, 112, 34, 255 };
    }

    // A little dirt kick ties the new system into the existing particle pool.
    if (p && pc > 0) {
        FX_SpawnDirtKick(p, pc, (Vector3){ pos.x, 0.10f, pos.z }, 10 + power * 2);
        FX_SpawnSpark(p, pc, pos, 6 + power);
    }
}

static void UpdatePuff(ExplosionPuff* puff, float dt) {
    if (puff->life <= 0.0f) return;
    puff->age += dt;
    if (puff->age < puff->delay) return;
    if (puff->age - puff->delay >= puff->life) {
        puff->life = 0.0f;
        return;
    }
    puff->velocity.y += puff->gravity * dt;
    float dr = 1.0f - ClampF(puff->drag * dt, 0.0f, 0.92f);
    puff->velocity = Vector3Scale(puff->velocity, dr);
    puff->position = Vector3Add(puff->position, Vector3Scale(puff->velocity, dt));
    puff->rot += puff->spin * dt;
    if (puff->position.y < 0.04f) {
        puff->position.y = 0.04f;
        if (puff->velocity.y < 0.0f) puff->velocity.y = 0.0f;
    }
}

void FX_UpdateExplosions(Explosion* ex, int ec, float dt) {
    if (!ex || ec <= 0) return;
    if (dt < 0.0f) dt = 0.0f;
    if (dt > 0.20f) dt = 0.20f;

    for (int i = 0; i < ec; i++) {
        Explosion* e = &ex[i];
        if (!e->active) continue;
        e->age += dt;
        if (e->age >= e->life) {
            e->active = false;
            continue;
        }
        for (int k = 0; k < EXPLOSION_FIRE_PUFFS; k++) UpdatePuff(&e->fire[k], dt);
        for (int k = 0; k < EXPLOSION_SMOKE_PUFFS; k++) UpdatePuff(&e->smoke[k], dt);
        for (int k = 0; k < EXPLOSION_DUST_PUFFS; k++) UpdatePuff(&e->dust[k], dt);

        for (int k = 0; k < EXPLOSION_DEBRIS; k++) {
            ExplosionDebris* d = &e->debris[k];
            if (d->life <= 0.0f) continue;
            d->age += dt;
            if (d->age >= d->life) { d->life = 0.0f; continue; }
            d->velocity.y -= 18.0f * dt;
            float dr = 1.0f - ClampF(0.45f * dt, 0.0f, 0.9f);
            d->velocity.x *= dr;
            d->velocity.z *= dr;
            d->position = Vector3Add(d->position, Vector3Scale(d->velocity, dt));
            d->rx += d->spinX * dt;
            d->ry += d->spinY * dt;
            d->rz += d->spinZ * dt;
            float rest = 0.055f + d->size * 0.45f;
            if (d->position.y < rest) {
                d->position.y = rest;
                if (d->velocity.y < -0.4f) {
                    d->velocity.y = -d->velocity.y * 0.34f;
                    d->velocity.x *= 0.66f;
                    d->velocity.z *= 0.66f;
                    d->spinX *= 0.62f;
                    d->spinY *= 0.62f;
                    d->spinZ *= 0.62f;
                } else {
                    d->velocity.y = 0.0f;
                    d->velocity.x *= 0.82f;
                    d->velocity.z *= 0.82f;
                }
            }
        }

        for (int k = 0; k < EXPLOSION_SPARKS; k++) {
            ExplosionSpark* s = &e->sparks[k];
            if (s->life <= 0.0f) continue;
            s->age += dt;
            if (s->age >= s->life) { s->life = 0.0f; continue; }
            s->velocity.y -= 16.0f * dt;
            float dr = 1.0f - ClampF(0.55f * dt, 0.0f, 0.9f);
            s->velocity = Vector3Scale(s->velocity, dr);
            s->position = Vector3Add(s->position, Vector3Scale(s->velocity, dt));
            if (s->position.y < 0.035f) {
                s->position.y = 0.035f;
                s->velocity.y = -s->velocity.y * 0.32f;
                s->velocity.x *= 0.55f;
                s->velocity.z *= 0.55f;
                if (fabsf(s->velocity.y) < 0.35f) s->life = 0.0f;
            }
        }
    }
}

// Flat ground-projected textured quad. DrawBillboardPro always faces the
// camera, which is wrong for shockwave/scorch marks; this keeps the texture
// in the XZ plane and winds the corners CCW as seen from above so backface
// culling (enabled by BeginMode3D) keeps the visible side.
static void DrawFlatTexturedQuad(Vector3 center, float half, float yaw,
                                 Texture2D tex, Color tint) {
    if (!tex.id || half <= 0.0f) return;
    float c = cosf(yaw), s = sinf(yaw);
    Vector3 ax = { c * half, 0.0f, s * half };
    Vector3 az = { -s * half, 0.0f, c * half };
    Vector3 a = Vector3Add(center, Vector3Add(Vector3Scale(ax, -1.0f), Vector3Scale(az, -1.0f)));
    Vector3 b = Vector3Add(center, Vector3Add(Vector3Scale(ax, -1.0f), az));
    Vector3 d = Vector3Add(center, Vector3Add(ax, az));
    Vector3 e = Vector3Add(center, Vector3Add(ax, Vector3Scale(az, -1.0f)));
    rlSetTexture(tex.id);
    rlBegin(RL_QUADS);
        rlColor4ub(tint.r, tint.g, tint.b, tint.a);
        rlTexCoord2f(0.0f, 0.0f); rlVertex3f(a.x, a.y, a.z);
        rlTexCoord2f(0.0f, 1.0f); rlVertex3f(b.x, b.y, b.z);
        rlTexCoord2f(1.0f, 1.0f); rlVertex3f(d.x, d.y, d.z);
        rlTexCoord2f(1.0f, 0.0f); rlVertex3f(e.x, e.y, e.z);
    rlEnd();
    rlSetTexture(0);
}

// The atlas band sits at ~0.72 of the texture's half-width, so enlarge the
// quad to make the visible ring match the requested world radius.
static void DrawGroundRing(Vector3 center, float radius, float yaw,
                           Color tint) {
    DrawFlatTexturedQuad(center, radius / 0.72f, yaw, gRingTex, tint);
}

static Rectangle ExploPuffFrame(const ExplosionPuff* p, float elapsed) {
    int frame = p->frame;
    if (p->frameCount > 1 && p->fps > 0.0f) {
        int advance = (int)(elapsed * p->fps);
        if (advance > p->frameCount - 1) advance = p->frameCount - 1;
        frame += advance;
    }
    return ExploFrameRect(frame);
}

static Color ExploPuffTint(const ExplosionPuff* p, float elapsed) {
    float u = ClampF(elapsed / p->life, 0.0f, 1.0f);
    float fin = ClampF(elapsed / 0.07f, 0.0f, 1.0f);
    float fade = powf(1.0f - u, 0.85f);
    Color c = p->tint;
    // White-mask puffs cool from warm dust to cold haze over their lifetime.
    if (p->frame >= EXPLOSION_FLAME_FRAMES) {
        c.r = (unsigned char)((float)c.r * (1.0f - 0.34f * u));
        c.g = (unsigned char)((float)c.g * (1.0f - 0.40f * u));
        c.b = (unsigned char)((float)c.b * (1.0f - 0.46f * u));
    }
    float a = p->alpha * fin * fade;
    c.a = (unsigned char)(ClampF(a, 0.0f, 1.0f) * 255.0f);
    return c;
}

// Alpha-blended explosion layers: hero flipbook, dust collar and the sorted
// smoke/dust billboards. Called with the batch flushed, depth mask off.
typedef struct { const ExplosionPuff* puff; float d2; } ExploSortItem;

static void ExploDrawBillboard(Camera3D cam, const ExplosionPuff* p,
                               float elapsed, Color tint) {
    float u = ClampF(elapsed / p->life, 0.0f, 1.0f);
    float grow = 1.0f - powf(1.0f - u, 2.5f);
    float size = p->size0 + (p->size1 - p->size0) * grow;
    if (size <= 0.01f || tint.a < 4) return;
    DrawBillboardPro(cam, gExploTex, ExploPuffFrame(p, elapsed), p->position,
                     (Vector3){ 0.0f, 1.0f, 0.0f },
                     (Vector2){ size, size }, (Vector2){ 0.5f, 0.5f },
                     p->rot, tint);
}

void FX_DrawExplosions(const Explosion* ex, int ec, Camera3D camera) {
    if (!ex || ec <= 0) return;
    bool any = false;
    for (int i = 0; i < ec; i++) if (ex[i].active) { any = true; break; }
    if (!any) return;
    if (!gExploTex.id) FX_LoadAssets();

    // ---- Opaque debris first: writes depth, so later smoke blends correctly
    for (int i = 0; i < ec; i++) {
        const Explosion* e = &ex[i];
        if (!e->active) continue;
        for (int k = 0; k < EXPLOSION_DEBRIS; k++) {
            const ExplosionDebris* d = &e->debris[k];
            if (d->life <= 0.0f || d->age >= d->life) continue;
            float u = ClampF(d->age / d->life, 0.0f, 1.0f);
            float shrink = 1.0f - ClampF((u - 0.82f) / 0.18f, 0.0f, 1.0f);
            float sz = d->size * shrink;
            if (sz < 0.004f) continue;
            Color col = d->color;
            float hot = d->hot * ClampF(1.0f - d->age / 1.1f, 0.0f, 1.0f);
            if (hot > 0.0f) {
                col.r = (unsigned char)ClampF((float)col.r + (255.0f - (float)col.r) * hot * 0.85f, 0.0f, 255.0f);
                col.g = (unsigned char)ClampF((float)col.g + (150.0f - (float)col.g) * hot * 0.70f, 0.0f, 255.0f);
                col.b = (unsigned char)ClampF((float)col.b + (48.0f - (float)col.b) * hot * 0.55f, 0.0f, 255.0f);
            }
            rlPushMatrix();
            rlTranslatef(d->position.x, d->position.y, d->position.z);
            rlRotatef(d->rx * RAD2DEG, 1.0f, 0.0f, 0.0f);
            rlRotatef(d->ry * RAD2DEG, 0.0f, 1.0f, 0.0f);
            rlRotatef(d->rz * RAD2DEG, 0.0f, 0.0f, 1.0f);
            DrawCube((Vector3){ 0, 0, 0 }, sz * 1.75f, sz * 1.10f, sz * 1.45f, col);
            // Tumbled barrel shards read better with a darker underside lip.
            DrawCubeWires((Vector3){ 0, 0, 0 }, sz * 1.75f, sz * 1.10f, sz * 1.45f,
                          (Color){ 26, 22, 18, 90 });
            rlPopMatrix();
        }
    }

    rlDrawRenderBatchActive();
    rlDisableDepthMask();

    // ---- Alpha pass: ground dust collar, hero flipbook, smoke billboards
    rlSetBlendMode(BLEND_ALPHA);
    for (int i = 0; i < ec; i++) {
        const Explosion* e = &ex[i];
        if (!e->active) continue;
        float scale = ClampF(e->power / 5.0f, 0.70f, 2.0f);
        float t = e->age;

        float q = t / 1.35f;
        if (q < 1.0f) {
            float a = (1.0f - q) * (1.0f - q) * 0.52f;
            Color c = { 196, 178, 150, (unsigned char)(a * 255.0f) };
            DrawGroundRing((Vector3){ e->origin.x, 0.105f, e->origin.z },
                           (0.9f + 7.4f * q) * scale, e->seed + q * 0.6f, c);
        }

        // Hero flipbook: the original 60-frame blast (white flash -> rolling
        // fireball -> black smoke -> wisps) plays as one large billboard.
        if (t < 2.55f) {
            int frame = (int)(t * 23.0f);
            if (frame > EXPLOSION_FLAME_FRAMES - 1) frame = EXPLOSION_FLAME_FRAMES - 1;
            float rise = 0.22f + 1.05f * (1.0f - expf(-t * 1.35f));
            Vector3 p = { e->origin.x, e->origin.y + rise, e->origin.z };
            float size = (2.0f + 5.1f * (1.0f - expf(-t * 2.6f))) * scale;
            float rot = sinf(t * 0.85f + e->seed) * 0.10f;
            int a = 255;
            if (t > 2.1f) a = (int)(255.0f * ClampF((2.55f - t) / 0.45f, 0.0f, 1.0f));
            Color tint = { 255, 252, 245, (unsigned char)a };
            DrawBillboardPro(camera, gExploTex, ExploFrameRect(frame), p,
                             (Vector3){ 0.0f, 1.0f, 0.0f },
                             (Vector2){ size, size }, (Vector2){ 0.5f, 0.5f },
                             rot, tint);
        }

        ExploSortItem items[EXPLOSION_SMOKE_PUFFS + EXPLOSION_DUST_PUFFS];
        int n = 0;
        for (int k = 0; k < EXPLOSION_SMOKE_PUFFS; k++) {
            const ExplosionPuff* p = &e->smoke[k];
            if (p->life <= 0.0f) continue;
            float elapsed = p->age - p->delay;
            if (elapsed < 0.0f || elapsed >= p->life) continue;
            items[n].puff = p;
            items[n].d2 = Vector3LengthSqr(Vector3Subtract(p->position, camera.position));
            n++;
        }
        for (int k = 0; k < EXPLOSION_DUST_PUFFS; k++) {
            const ExplosionPuff* p = &e->dust[k];
            if (p->life <= 0.0f) continue;
            float elapsed = p->age - p->delay;
            if (elapsed < 0.0f || elapsed >= p->life) continue;
            items[n].puff = p;
            items[n].d2 = Vector3LengthSqr(Vector3Subtract(p->position, camera.position));
            n++;
        }
        // Insertion sort: far puffs first for correct alpha layering.
        for (int a = 1; a < n; a++) {
            ExploSortItem key = items[a];
            int b = a - 1;
            while (b >= 0 && items[b].d2 < key.d2) {
                items[b + 1] = items[b];
                b--;
            }
            items[b + 1] = key;
        }
        for (int k = 0; k < n; k++) {
            const ExplosionPuff* p = items[k].puff;
            float elapsed = p->age - p->delay;
            ExploDrawBillboard(camera, p, elapsed, ExploPuffTint(p, elapsed));
        }
    }

    // ---- Additive pass: flash core, fire puffs, sparks, shockwave. Flush
    // before the blend-state change, then flush again before restoring it.
    rlDrawRenderBatchActive();
    rlSetBlendMode(BLEND_ADDITIVE);
    for (int i = 0; i < ec; i++) {
        const Explosion* e = &ex[i];
        if (!e->active) continue;
        float scale = ClampF(e->power / 5.0f, 0.70f, 2.0f);
        float t = e->age;

        // White-hot core then a broader warm bloom over the first 0.28 s.
        if (t < 0.13f) {
            float p = t / 0.13f;
            float a = (1.0f - p) * (1.0f - p);
            float size = (3.0f + 3.5f * p) * scale;
            Color c = { 255, 255, 250, (unsigned char)(a * 245.0f) };
            Rectangle src = { 0, 0, (float)gGlowTex.width, (float)gGlowTex.height };
            DrawBillboardPro(camera, gGlowTex, src, e->origin,
                             (Vector3){ 0, 1, 0 }, (Vector2){ size, size },
                             (Vector2){ 0.5f, 0.5f }, 0.0f, c);
        }
        if (t < 0.38f) {
            float p = t / 0.38f;
            float a = (1.0f - p) * (1.0f - p);
            float size = (4.5f + 6.0f * p) * scale;
            Color c = { 255, 212, 150, (unsigned char)(a * 190.0f) };
            Rectangle src = { 0, 0, (float)gGlowTex.width, (float)gGlowTex.height };
            DrawBillboardPro(camera, gGlowTex, src, e->origin,
                             (Vector3){ 0, 1, 0 }, (Vector2){ size, size },
                             (Vector2){ 0.5f, 0.5f }, 0.0f, c);
        }

        for (int k = 0; k < EXPLOSION_FIRE_PUFFS; k++) {
            const ExplosionPuff* p = &e->fire[k];
            if (p->life <= 0.0f) continue;
            float elapsed = p->age - p->delay;
            if (elapsed < 0.0f || elapsed >= p->life) continue;
            float u = ClampF(elapsed / p->life, 0.0f, 1.0f);
            float fin = ClampF(elapsed / 0.025f, 0.0f, 1.0f);
            float fade = powf(1.0f - u, 1.45f);
            Color c = p->tint;
            c.a = (unsigned char)(ClampF(p->alpha * fin * fade, 0.0f, 1.0f) * 255.0f);
            ExploDrawBillboard(camera, p, elapsed, c);
        }

        for (int k = 0; k < EXPLOSION_SPARKS; k++) {
            const ExplosionSpark* s = &e->sparks[k];
            if (s->life <= 0.0f || s->age >= s->life) continue;
            float u = ClampF(s->age / s->life, 0.0f, 1.0f);
            float speed = Vector3Length(s->velocity);
            if (speed < 0.15f) continue;
            float len = speed * 0.030f;
            if (len > 0.85f) len = 0.85f;
            if (len < 0.05f) len = 0.05f;
            Vector3 dir = Vector3Scale(s->velocity, 1.0f / speed);
            Vector3 tail = Vector3Subtract(s->position, Vector3Scale(dir, len));
            Color c = s->color;
            c.a = (unsigned char)((1.0f - u) * 240.0f);
            float r = s->size * 0.35f;
            if (r < 0.008f) r = 0.008f;
            DrawCylinderEx(tail, s->position, r * 0.45f, r, 4, c);
            DrawSphereEx(s->position, r * 1.35f, 4, 3, c);
        }

        float p = t / 0.42f;
        if (p < 1.0f) {
            float a = (1.0f - p) * (1.0f - p);
            Color c = { 255, 226, 186, (unsigned char)(a * 235.0f) };
            DrawGroundRing((Vector3){ e->origin.x, 0.12f, e->origin.z },
                           (0.8f + 9.6f * p) * scale, e->seed, c);
        }
    }

    rlDrawRenderBatchActive();
    rlSetBlendMode(BLEND_ALPHA);
    rlEnableDepthMask();
}

void FX_SpawnDustMote(Particle* p, int pc, Vector3 center, float range) {
    Vector3 pos = { center.x + RandRange(-range, range), RandRange(0.3f, 3.5f), center.z + RandRange(-range, range) };
    Vector3 v = { RandRange(-0.25f, 0.25f), RandRange(-0.05f, 0.12f), RandRange(-0.25f, 0.25f) };
    SpawnOne(p, pc, pos, v, RandRange(2.5f, 5.0f), 0.02f, 0.008f,
             (Color){ 255, 250, 235, 90 }, 0.05f, 0.1f);
}

void FX_SpawnDirtKick(Particle* p, int pc, Vector3 pos, int n) {
    for (int i = 0; i < n; i++) {
        Vector3 v = { RandRange(-1.5f, 1.5f), RandRange(0.8f, 2.5f), RandRange(-1.5f, 1.5f) };
        SpawnOne(p, pc, pos, v, RandRange(0.3f, 0.7f), RandRange(0.04f, 0.08f), 0.02f,
                 (Color){ 150, 130, 100, 200 }, -8.0f, 1.0f);
    }
}

void FX_AddTracer(Tracer* t, int tc, Vector3 a, Vector3 b, Color color) {
    // Guard degenerate beams: zero-length cylinders corrupt the render batch
    // and make later objects vanish for a frame. Point-blank needs no beam.
    if (!isfinite(a.x + a.y + a.z + b.x + b.y + b.z)) return;
    if (Vector3Distance(a, b) < 0.12f) return;
    int best = 0;
    for (int i = 0; i < tc; i++) {
        if (t[i].timer <= 0.0f) { best = i; break; }
        if (t[i].timer < t[best].timer) best = i;
    }
    t[best].start = a;
    t[best].end = b;
    t[best].timer = t[best].maxTime = 0.10f;
    t[best].color = color;
}

void FX_AddDecal(Decal* d, int dc, Vector3 pos, float size, Color color, int* cursor) {
    int i = (*cursor) % dc;
    (*cursor)++;
    d[i].position = pos;
    d[i].timer = d[i].maxTime = 25.0f;
    d[i].size = size;
    d[i].color = color;
}

void FX_Update(Particle* p, int pc, Tracer* t, int tc, Decal* d, int dc, float dt) {
    for (int i = 0; i < pc; i++) {
        if (p[i].life <= 0) continue;
        p[i].life -= dt;
        p[i].velocity.y += p[i].gravity * dt;
        float dr = 1.0f - ClampF(p[i].drag * dt, 0.0f, 0.9f);
        p[i].velocity = Vector3Scale(p[i].velocity, dr);
        p[i].position = Vector3Add(p[i].position, Vector3Scale(p[i].velocity, dt));
        if (p[i].position.y < 0.02f) { p[i].position.y = 0.02f; p[i].velocity.y *= -0.35f; p[i].velocity.x *= 0.7f; p[i].velocity.z *= 0.7f; }
    }
    for (int i = 0; i < tc; i++) if (t[i].timer > 0) t[i].timer -= dt;
    for (int i = 0; i < dc; i++) if (d[i].timer > 0) d[i].timer -= dt;
}

void FX_Draw(const Particle* p, int pc, const Tracer* t, int tc, const Decal* d, int dc) {
    // Transparent FX must not write depth: otherwise smoke/shadows erase
    // objects behind them and things pop in/out. Test stays on, write off.
    // CRITICAL: flush the render batch before touching GL state, otherwise
    // already-batched opaque geometry gets drawn with the new state and
    // flickers/disappears whenever the camera moves.
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    // Opaque-ish decals first as flattened slabs (no z-fight wires)
    for (int i = 0; i < dc; i++) {
        if (d[i].timer <= 0) continue;
        float a = ClampF(d[i].timer / d[i].maxTime, 0.0f, 1.0f);
        Color c = d[i].color;
        if (a < 0.25f) c.a = (unsigned char)(c.a * (a / 0.25f));
        Vector3 pos = d[i].position;
        pos.y += 0.08f; // lift above road (0.06) / shadow (0.14-0.15) layers
        if (c.a < 8) continue;
        // Large blast marks use a flat, irregular soot texture instead of a
        // half-buried sphere. Small bullet/blood decals stay spherical so
        // they still read on walls.
        if (d[i].size >= 0.8f && gScorchTex.id) {
            DrawFlatTexturedQuad(pos, d[i].size * 1.15f,
                                 (float)i * 2.39996f, gScorchTex, c);
        } else {
            DrawSphereEx(pos, d[i].size, 8, 5, c);
        }
    }
    for (int i = 0; i < tc; i++) {
        if (t[i].timer <= 0) continue;
        float a = t[i].timer / t[i].maxTime;
        if (a <= 0) continue;
        Color c = t[i].color;
        c.a = (unsigned char)(255 * a);
        float len = Vector3Distance(t[i].start, t[i].end);
        if (len < 0.12f || !isfinite(len)) continue;
        // thick beam (visible at high fps) + core line
        DrawCylinderEx(t[i].start, t[i].end, 0.02f, 0.02f, 6, c);
        DrawSphereEx(t[i].end, 0.045f + 0.04f * a, 8, 6, c);
    }
    for (int i = 0; i < pc; i++) {
        if (p[i].life <= 0) continue;
        float t01 = ClampF(p[i].life / p[i].maxLife, 0.0f, 1.0f);
        float s = p[i].size1 + (p[i].size0 - p[i].size1) * t01;
        if (s < 0.008f || !isfinite(s)) continue;
        Color c = p[i].color;
        c.a = (unsigned char)(c.a * ClampF(t01 * 1.5f, 0.0f, 1.0f));
        if (c.a < 6) continue;
        // low-seg spheres: 6x4 for small, 10x8 for large flashes (perf + less shimmer)
        if (s > 0.3f) DrawSphereEx(p[i].position, s, 10, 8, c);
        else DrawSphereEx(p[i].position, s, 6, 4, c);
    }
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
}

void FX_DrawShockwaves(const Tracer* t, int tc) {
    (void)t; (void)tc;
}
