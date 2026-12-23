#include "world/daynight.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// Pure-math tests for the day/night clock: sun arc, moon fallback, palette and
// cycle speed. No window or renderer needed.

static int failures;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);               \
            fprintf(stderr, __VA_ARGS__);                                      \
            fputc('\n', stderr);                                               \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static bool Finite(Vector3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static void TestNoon(void) {
    DayNight dn;
    DayNight_Init(&dn, false, 12.0f, 300.0f);
    DayNightLighting l;
    DayNight_Evaluate(&dn, &l);
    CHECK(!l.moon, "noon should use the sun");
    CHECK(l.sunDir.y > 0.60f, "noon sun should be high (%.2f)", l.sunDir.y);
    CHECK(l.night < 0.01f, "noon should not be night (%.2f)", l.night);
    CHECK(l.starAlpha < 0.01f, "no stars at noon");
    CHECK(l.sunColor.x > l.sunColor.z, "noon sun should be warm");
    CHECK(l.skyHorizon.r > 150 && l.skyHorizon.g > 150,
          "noon horizon should be bright");
    CHECK(fabsf(Vector3Length(l.sunDir) - 1.0f) < 1e-4f, "noon sun dir normalised");
}

static void TestMidnight(void) {
    DayNight dn;
    DayNight_Init(&dn, false, 0.0f, 300.0f);
    DayNightLighting l;
    DayNight_Evaluate(&dn, &l);
    CHECK(l.moon, "midnight should use the moon");
    CHECK(l.sunDir.y > 0.0f, "moon must stay above the horizon");
    CHECK(l.night > 0.95f, "midnight should be fully night (%.2f)", l.night);
    CHECK(l.starAlpha > 0.95f, "stars at midnight (%.2f)", l.starAlpha);
    CHECK(l.skyZenith.b < 40 && l.skyHorizon.r < 40,
          "midnight sky should be dark");
    CHECK(Finite(l.sunDir) && Finite(l.sunColor) && Finite(l.ambientSky),
          "midnight lighting finite");
}

static void TestCycle(void) {
    DayNight dn;
    DayNight_Init(&dn, true, 6.0f, 240.0f);   // 4 min per day
    DayNight_Update(&dn, 60.0f);              // a quarter day
    CHECK(fabsf(dn.hours - 12.0f) < 0.01f, "quarter cycle should reach noon (%.2f)",
          dn.hours);
    DayNight_Update(&dn, 180.0f);             // wraps to 6:00 next day
    CHECK(fabsf(dn.hours - 6.0f) < 0.01f, "full cycle should wrap (%.2f)", dn.hours);
    dn.cycle = false;
    DayNight_Update(&dn, 60.0f);
    CHECK(fabsf(dn.hours - 6.0f) < 0.01f, "cycle off should freeze the clock");
}

static void TestArcAndClock(void) {
    DayNight dn;
    DayNight_Init(&dn, false, 8.0f, 300.0f);
    DayNightLighting a, b, noon;
    DayNight_Evaluate(&dn, &a);
    dn.hours = 16.0f;
    DayNight_Evaluate(&dn, &b);
    dn.hours = 12.0f;
    DayNight_Evaluate(&dn, &noon);
    CHECK(a.sunDir.y > 0.0f && b.sunDir.y > 0.0f, "daytime sun above horizon");
    CHECK(a.sunDir.x > 0.0f, "morning sun in the east");
    CHECK(b.sunDir.x < 0.0f, "afternoon sun in the west");
    CHECK(noon.sunDir.y > a.sunDir.y && noon.sunDir.y > b.sunDir.y,
          "noon sun is the highest");

    // 14:00 must reproduce the historical fixed key light normalize(-90,70,90)
    // so the classic shadow direction and depth are preserved.
    DayNightLighting classic;
    dn.hours = 14.0f;
    DayNight_Evaluate(&dn, &classic);
    Vector3 want = Vector3Normalize((Vector3){ -90.0f, 70.0f, 90.0f });
    CHECK(fabsf(classic.sunDir.x - want.x) < 0.002f &&
          fabsf(classic.sunDir.y - want.y) < 0.002f &&
          fabsf(classic.sunDir.z - want.z) < 0.002f,
          "14:00 sun matches classic (%.4f %.4f %.4f)",
          classic.sunDir.x, classic.sunDir.y, classic.sunDir.z);

    char clk[16];
    dn.hours = 14.5f;
    DayNight_ClockString(&dn, clk, sizeof(clk));
    CHECK(!strcmp(clk, "14:30"), "clock string %s", clk);
    dn.hours = 25.25f;
    DayNight_ClockString(&dn, clk, sizeof(clk));
    CHECK(!strcmp(clk, "01:15"), "clock wraps %s", clk);

    // Sanity over a full day: finite output at every step.
    for (int i = 0; i < 96; i++) {
        dn.hours = (float)i * 0.25f;
        DayNightLighting l;
        DayNight_Evaluate(&dn, &l);
        CHECK(Finite(l.sunDir) && Finite(l.sunColor) &&
              Finite(l.ambientSky) && Finite(l.ambientGround),
              "finite lighting at hour %.2f", dn.hours);
        CHECK(l.sunDir.y >= 0.0f, "light never comes from below at %.2f", dn.hours);
    }
}

int main(void) {
    TestNoon();
    TestMidnight();
    TestCycle();
    TestArcAndClock();
    if (failures) {
        fprintf(stderr, "test_daynight: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_daynight: sun arc, moon fallback, palette and cycle OK\n");
    return 0;
}
