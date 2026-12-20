#ifndef DAYNIGHT_H
#define DAYNIGHT_H

#include "common.h"

// Time-of-day model shared by the sky dome, fog and the lit shader. Pure math
// (no renderer state) so it can be unit tested without a window.
//
// hours runs 0..24. The sun follows a simple east-west arc; below the horizon
// the same direction is treated as moonlight so the world still gets soft
// blue shadows at night instead of turning pitch black.
typedef struct {
    float hours;
    bool  cycle;
    float daySeconds;   // real seconds for a full 24 h cycle
} DayNight;

typedef struct {
    Vector3 sunDir;        // active light direction (sun, or moon at night)
    Vector3 glowDir;       // actual sun direction (sky halo, may be below)
    Vector3 sunColor;      // colour * intensity
    Vector3 ambientSky;
    Vector3 ambientGround;
    Color   skyHorizon;
    Color   skyZenith;
    float   sunGlow;       // 0..1 halo strength around the sun
    float   starAlpha;     // 0..1
    float   night;         // 0 day .. 1 night (lamp boost)
    bool    moon;          // active light is the moon
} DayNightLighting;

void DayNight_Init(DayNight* dn, bool cycle, float startHour, float daySeconds);
void DayNight_Update(DayNight* dn, float dt);
void DayNight_Evaluate(const DayNight* dn, DayNightLighting* out);

// "14:35" for the HUD / settings readout.
void DayNight_ClockString(const DayNight* dn, char* out, int n);

#endif
