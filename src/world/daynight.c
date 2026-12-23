#include "world/daynight.h"

#include <stdio.h>

typedef struct {
    float hour;
    Color horizon;
    Color zenith;
    Vector3 sun;
    Vector3 ambSky;
    Vector3 ambGnd;
} SkyKey;

// Hand-tuned keyframes around the historical noon palette so the day look is
// recognisable, with warm sunrise/sunset bands and a deep blue night.
static const SkyKey kKeys[] = {
    { 0.0f, { 10, 14, 28, 255 }, { 3, 5, 16, 255 },
      { 0.10f, 0.12f, 0.22f }, { 0.09f, 0.10f, 0.17f }, { 0.04f, 0.04f, 0.06f } },
    { 5.0f, { 34, 38, 66, 255 }, { 8, 14, 40, 255 },
      { 0.16f, 0.16f, 0.28f }, { 0.12f, 0.13f, 0.22f }, { 0.06f, 0.06f, 0.09f } },
    { 6.5f, { 232, 138, 82, 255 }, { 58, 84, 148, 255 },
      { 1.05f, 0.55f, 0.28f }, { 0.24f, 0.24f, 0.33f }, { 0.16f, 0.14f, 0.12f } },
    // Clear morning: by 08:00 the sky should already read as blue daylight,
    // not as an extended orange sunrise.
    { 8.0f, { 205, 220, 237, 255 }, { 64, 104, 202, 255 },
      { 1.12f, 0.98f, 0.78f }, { 0.33f, 0.39f, 0.52f }, { 0.25f, 0.22f, 0.19f } },
    { 12.0f, { 195, 215, 232, 255 }, { 72, 112, 208, 255 },
      { 1.16f, 1.03f, 0.84f }, { 0.36f, 0.43f, 0.55f }, { 0.27f, 0.24f, 0.21f } },
    // Hold the classic noon palette through mid-afternoon so the default
    // 14:00 look (the old fixed key light) is preserved exactly; the golden
    // hour then ramps in from 15:00 to 17:00.
    { 15.0f, { 195, 215, 232, 255 }, { 72, 112, 208, 255 },
      { 1.16f, 1.03f, 0.84f }, { 0.36f, 0.43f, 0.55f }, { 0.27f, 0.24f, 0.21f } },
    { 17.0f, { 220, 190, 170, 255 }, { 86, 108, 170, 255 },
      { 1.12f, 0.82f, 0.52f }, { 0.30f, 0.32f, 0.42f }, { 0.22f, 0.19f, 0.17f } },
    { 18.5f, { 238, 144, 78, 255 }, { 62, 94, 176, 255 },
      { 1.05f, 0.50f, 0.24f }, { 0.24f, 0.22f, 0.30f }, { 0.15f, 0.12f, 0.11f } },
    { 20.0f, { 72, 52, 74, 255 }, { 18, 22, 52, 255 },
      { 0.22f, 0.16f, 0.20f }, { 0.13f, 0.12f, 0.20f }, { 0.07f, 0.06f, 0.08f } },
    { 24.0f, { 10, 14, 28, 255 }, { 3, 5, 16, 255 },
      { 0.10f, 0.12f, 0.22f }, { 0.09f, 0.10f, 0.17f }, { 0.04f, 0.04f, 0.06f } },
};

#define KEY_COUNT ((int)(sizeof(kKeys) / sizeof(kKeys[0])))

void DayNight_Init(DayNight* dn, bool cycle, float startHour, float daySeconds) {
    dn->cycle = cycle;
    dn->hours = startHour;
    while (dn->hours < 0.0f) dn->hours += 24.0f;
    while (dn->hours >= 24.0f) dn->hours -= 24.0f;
    dn->daySeconds = daySeconds > 10.0f ? daySeconds : 300.0f;
}

void DayNight_Update(DayNight* dn, float dt) {
    if (!dn->cycle || dt <= 0.0f) return;
    dn->hours += dt * (24.0f / dn->daySeconds);
    while (dn->hours >= 24.0f) dn->hours -= 24.0f;
}

void DayNight_Evaluate(const DayNight* dn, DayNightLighting* out) {
    float h = dn->hours;
    while (h < 0.0f) h += 24.0f;
    while (h >= 24.0f) h -= 24.0f;

    int k = 0;
    while (k < KEY_COUNT - 2 && h > kKeys[k + 1].hour) k++;
    const SkyKey* a = &kKeys[k];
    const SkyKey* b = &kKeys[k + 1];
    float span = b->hour - a->hour;
    float t = span > 0.0001f ? ClampF((h - a->hour) / span, 0.0f, 1.0f) : 0.0f;

    out->skyHorizon = ColorLerp(a->horizon, b->horizon, t);
    out->skyZenith = ColorLerp(a->zenith, b->zenith, t);
    out->ambientSky = Vector3Lerp(a->ambSky, b->ambSky, t);
    out->ambientGround = Vector3Lerp(a->ambGnd, b->ambGnd, t);
    out->sunColor = Vector3Lerp(a->sun, b->sun, t);

    // East-west arc calibrated to the historical key light: at 14:00 the
    // direction normalises to exactly normalize(-90,70,90) (the old fixed sun
    // angle), so the afternoon shadows fall as they always did while the
    // morning/evening still sweep east-to-west with noon at ~42 degrees.
    float arc = (h - 6.0f) * PI / 12.0f;
    Vector3 sun = { 2.0f * cosf(arc), 0.898056f * sinf(arc), 1.0f };
    sun = Vector3Normalize(sun);
    out->glowDir = sun;
    out->moon = sun.y < 0.0f;
    out->sunDir = out->moon ? Vector3Scale(sun, -1.0f) : sun;
    if (out->sunDir.y < 0.02f) out->sunDir.y = 0.02f;
    out->sunDir = Vector3Normalize(out->sunDir);

    out->sunGlow = ClampF(sun.y * 5.0f + 0.25f, 0.0f, 1.0f);
    out->starAlpha = ClampF((-sun.y - 0.10f) * 4.0f, 0.0f, 1.0f);
    out->night = ClampF((-sun.y + 0.12f) * 3.2f, 0.0f, 1.0f);

    if (out->moon) {
        // Moonlight is cool and dim; the keyframe sun colour is a day value.
        out->sunColor = (Vector3){ 0.13f, 0.16f, 0.28f };
        out->ambientSky = Vector3Add(out->ambientSky,
                                    (Vector3){ 0.02f, 0.03f, 0.06f });
    }
}

void DayNight_ClockString(const DayNight* dn, char* out, int n) {
    float h = dn->hours;
    while (h < 0.0f) h += 24.0f;
    while (h >= 24.0f) h -= 24.0f;
    int hh = (int)h;
    int mm = (int)((h - (float)hh) * 60.0f);
    if (mm > 59) mm = 59;
    snprintf(out, (size_t)n, "%02d:%02d", hh, mm);
}
