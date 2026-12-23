#include "core/settings.h"
#include "world/world.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// In-repo regression tests for nga.cfg parsing, sanitising and round-trips.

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

static const char* kTestPath = "tests/.settings_test.cfg";

static void WriteText(const char* path, const char* text) {
    FILE* f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "FAIL: cannot write %s\n", path);
        failures++;
        return;
    }
    fputs(text, f);
    fclose(f);
}

static void TestDefaults(void) {
    Settings s;
    Settings_Default(&s);
    CHECK(s.resIndex == 0, "default resIndex %d", s.resIndex);
    CHECK(!s.fullscreen && !s.vsync, "default window flags");
    CHECK(s.shadowQuality == 3, "default shadows %d", s.shadowQuality);
    CHECK(s.fov == 70, "default fov %d", s.fov);
    CHECK(fabsf(s.sens - MOUSE_SENS) < 1e-7f, "default sens %.6f", s.sens);
    CHECK(fabsf(s.volume - 1.0f) < 1e-7f, "default volume %.3f", s.volume);
    CHECK(s.pointLights && s.fog, "default lights/fog");
    CHECK(s.aiEnabled && !s.infighting, "default ai/infighting");
    CHECK(s.worldMode == WORLD_CLASSIC, "default world %d", s.worldMode);
    CHECK(s.worldSeed == 1u, "default seed %u", s.worldSeed);
    CHECK(s.dayNight && s.timeOfDay == 14 && s.dayLength == 300,
          "default day/night %d %d %d", s.dayNight, s.timeOfDay, s.dayLength);
    CHECK(s.fpsLimit == 0 && s.msaa && s.lampShadows && s.godRays,
          "default fps/msaa/lamp shadows/god rays");
    CHECK(s.fogDensity == 1 && s.exposure == 100 && s.contrast == 100 &&
          s.saturation == 100, "default atmosphere/grade");
    CHECK(s.crosshair == 0 && s.showFps && s.viewBob && s.cameraShake &&
          s.weaponSway && s.viewmodel, "default video extras");
    CHECK(s.hitMarkers && s.damageNumbers && s.damageIndicators &&
          s.headshotBanner && s.lowHpVignette && s.screenFlash &&
          s.vignette && s.killFeed, "default feedback toggles");
    CHECK(fabsf(s.sfxVolume - 1.0f) < 1e-7f &&
          s.footstepSounds && s.weaponSounds && s.hitSounds &&
          s.enemySounds && s.explosionSounds && s.pickupSounds,
          "default audio toggles");
    CHECK(!s.invertY && s.adsMode == 0 && s.adsSens == 100 &&
          s.sprintMode == 0 && s.botCount == MAX_ENEMIES,
          "default controls/bot count");
}

static void TestRoundTrip(void) {
    Settings in, out;
    Settings_Default(&in);
    in.resIndex = 2;
    in.fullscreen = true;
    in.vsync = true;
    in.shadowQuality = 1;
    in.fov = 95;
    in.sens = 0.00731f;
    in.volume = 0.375f;
    in.pointLights = false;
    in.fog = false;
    in.aiEnabled = false;
    in.infighting = true;
    in.worldMode = WORLD_RANDOM_256;
    in.worldSeed = 4000000000u;
    in.dayNight = false;
    in.timeOfDay = 21;
    in.dayLength = 600;
    in.fpsLimit = 144;
    in.msaa = false;
    in.lampShadows = false;
    in.godRays = false;
    in.fogDensity = 2;
    in.exposure = 118;
    in.contrast = 84;
    in.saturation = 116;
    in.crosshair = 2;
    in.showFps = false;
    in.viewBob = false;
    in.cameraShake = false;
    in.weaponSway = false;
    in.viewmodel = false;
    in.hitMarkers = false;
    in.damageNumbers = false;
    in.damageIndicators = false;
    in.headshotBanner = false;
    in.lowHpVignette = false;
    in.screenFlash = false;
    in.vignette = false;
    in.killFeed = false;
    in.sfxVolume = 0.425f;
    in.footstepSounds = false;
    in.weaponSounds = false;
    in.hitSounds = false;
    in.enemySounds = false;
    in.explosionSounds = false;
    in.pickupSounds = false;
    in.invertY = true;
    in.adsMode = 1;
    in.adsSens = 135;
    in.sprintMode = 1;
    in.botCount = 3;

    Settings_Save(&in, kTestPath);
    Settings_Load(&out, kTestPath);
    remove(kTestPath);

    CHECK(out.resIndex == in.resIndex, "resIndex round-trip");
    CHECK(out.fullscreen == in.fullscreen, "fullscreen round-trip");
    CHECK(out.vsync == in.vsync, "vsync round-trip");
    CHECK(out.shadowQuality == in.shadowQuality, "shadows round-trip");
    CHECK(out.fov == in.fov, "fov round-trip");
    CHECK(fabsf(out.sens - in.sens) < 1e-5f, "sens round-trip %.7f vs %.7f",
          out.sens, in.sens);
    CHECK(fabsf(out.volume - in.volume) < 1e-3f,
          "volume round-trip %.4f vs %.4f", out.volume, in.volume);
    CHECK(out.pointLights == in.pointLights, "lights round-trip");
    CHECK(out.fog == in.fog, "fog round-trip");
    CHECK(out.aiEnabled == in.aiEnabled, "ai round-trip");
    CHECK(out.infighting == in.infighting, "infighting round-trip");
    CHECK(out.worldMode == in.worldMode, "world round-trip");
    CHECK(out.worldSeed == in.worldSeed, "seed round-trip %u vs %u",
          out.worldSeed, in.worldSeed);
    CHECK(out.dayNight == in.dayNight && out.timeOfDay == in.timeOfDay &&
          out.dayLength == in.dayLength, "day/night round-trip %d %d %d",
          out.dayNight, out.timeOfDay, out.dayLength);
    CHECK(out.fpsLimit == in.fpsLimit, "fps limit round-trip");
    CHECK(out.msaa == in.msaa, "msaa round-trip");
    CHECK(out.lampShadows == in.lampShadows, "lamp shadows round-trip");
    CHECK(out.godRays == in.godRays, "god rays round-trip");
    CHECK(out.fogDensity == in.fogDensity, "fog density round-trip");
    CHECK(out.exposure == in.exposure && out.contrast == in.contrast &&
          out.saturation == in.saturation, "grade round-trip");
    CHECK(out.crosshair == in.crosshair && out.showFps == in.showFps &&
          out.viewBob == in.viewBob && out.cameraShake == in.cameraShake &&
          out.weaponSway == in.weaponSway && out.viewmodel == in.viewmodel,
          "video extras round-trip");
    CHECK(out.hitMarkers == in.hitMarkers &&
          out.damageNumbers == in.damageNumbers &&
          out.damageIndicators == in.damageIndicators &&
          out.headshotBanner == in.headshotBanner &&
          out.lowHpVignette == in.lowHpVignette &&
          out.screenFlash == in.screenFlash && out.vignette == in.vignette &&
          out.killFeed == in.killFeed, "feedback round-trip");
    CHECK(fabsf(out.sfxVolume - in.sfxVolume) < 1e-3f,
          "sfx volume round-trip %.4f vs %.4f", out.sfxVolume, in.sfxVolume);
    CHECK(out.footstepSounds == in.footstepSounds &&
          out.weaponSounds == in.weaponSounds &&
          out.hitSounds == in.hitSounds &&
          out.enemySounds == in.enemySounds &&
          out.explosionSounds == in.explosionSounds &&
          out.pickupSounds == in.pickupSounds, "audio toggles round-trip");
    CHECK(out.invertY == in.invertY && out.adsMode == in.adsMode &&
          out.adsSens == in.adsSens && out.sprintMode == in.sprintMode &&
          out.botCount == in.botCount, "controls round-trip");
}

static void TestMissingAndEmpty(void) {
    Settings s;
    remove(kTestPath);
    Settings_Load(&s, kTestPath);
    CHECK(s.resIndex == 0 && s.fov == 70 && s.worldMode == WORLD_CLASSIC &&
          s.worldSeed == 1u, "missing cfg must load defaults");
    CHECK(s.aiEnabled && s.shadowQuality == 3, "missing cfg defaults");

    WriteText(kTestPath, "");
    Settings_Load(&s, kTestPath);
    remove(kTestPath);
    CHECK(s.resIndex == 0 && s.fov == 70 && s.worldSeed == 1u,
          "empty cfg must load defaults");
}

static void TestSanitize(void) {
    WriteText(kTestPath,
              "res -4\n"
              "fullscreen 2\n"
              "vsync 0\n"
              "shadows 99\n"
              "fov 1\n"
              "sens 99\n"
              "volume -2\n"
              "lights 0\n"
              "fog 1\n"
              "ai 0\n"
              "infighting 1\n"
              "world 7\n"
              "worldseed 0\n"
              "timeofday 99\n"
              "daylength 7\n"
              "fpslimit 59\n"
              "godrays 0\n"
              "fogdensity 9\n"
              "exposure 10\n"
              "contrast 999\n"
              "saturation -5\n"
              "crosshair 8\n"
              "sfxvolume 4\n"
              "adsmode 3\n"
              "adssens 3\n"
              "sprintmode -1\n"
              "botcount 99\n"
              "unknown 123\n"
              "this line is intentionally too long to parse as a key value pair\n");
    Settings s;
    Settings_Load(&s, kTestPath);
    remove(kTestPath);

    CHECK(s.resIndex == 0, "res must sanitise to 0, got %d", s.resIndex);
    CHECK(s.fullscreen, "nonzero fullscreen must stay true");
    CHECK(!s.vsync, "vsync");
    CHECK(s.shadowQuality == 3, "shadows must clamp to 3, got %d",
          s.shadowQuality);
    CHECK(s.fov == 50, "fov must clamp to 50, got %d", s.fov);
    CHECK(fabsf(s.sens - 0.02f) < 1e-7f, "sens must clamp to 0.02, got %.5f",
          s.sens);
    CHECK(fabsf(s.volume - 0.0f) < 1e-7f, "volume must clamp to 0, got %.3f",
          s.volume);
    CHECK(!s.pointLights && s.fog, "lights/fog flags");
    CHECK(!s.aiEnabled && s.infighting, "ai/infighting flags");
    CHECK(s.worldMode == WORLD_CLASSIC, "world must sanitise to 0, got %d",
          s.worldMode);
    CHECK(s.worldSeed == 1u, "seed 0 must sanitise to 1, got %u",
          s.worldSeed);
    CHECK(s.timeOfDay == 14 && s.dayLength == 300,
          "bad day/night values must reset, got %d/%d", s.timeOfDay, s.dayLength);
    CHECK(s.fpsLimit == 0, "bad fps limit must reset, got %d", s.fpsLimit);
    CHECK(!s.godRays, "god rays flag");
    CHECK(s.fogDensity == 1, "fog density must clamp, got %d", s.fogDensity);
    CHECK(s.exposure == 80 && s.contrast == 120 && s.saturation == 80,
          "grade must clamp, got %d/%d/%d", s.exposure, s.contrast,
          s.saturation);
    CHECK(s.crosshair == 0, "crosshair must reset, got %d", s.crosshair);
    CHECK(fabsf(s.sfxVolume - 1.0f) < 1e-7f,
          "sfx volume must clamp to 1, got %.3f", s.sfxVolume);
    CHECK(s.adsMode == 0 && s.adsSens == 50 && s.sprintMode == 0,
          "controls must sanitise");
    CHECK(s.botCount == MAX_ENEMIES, "bot count must clamp to %d, got %d",
          MAX_ENEMIES, s.botCount);
}

static void TestSparseConfig(void) {
    WriteText(kTestPath, "sens 0.00420\nvolume 0.125\nworld 1\nworldseed 77\n");
    Settings s;
    Settings_Load(&s, kTestPath);
    remove(kTestPath);
    CHECK(fabsf(s.sens - 0.00420f) < 1e-7f, "sens %.6f", s.sens);
    CHECK(fabsf(s.volume - 0.125f) < 1e-7f, "volume %.3f", s.volume);
    CHECK(s.worldMode == WORLD_RANDOM, "world mode %d", s.worldMode);
    CHECK(s.worldSeed == 77u, "seed %u", s.worldSeed);
    CHECK(s.fov == 70 && s.shadowQuality == 3 && s.aiEnabled,
          "missing keys must keep defaults");
}

int main(void) {
    TestDefaults();
    TestRoundTrip();
    TestMissingAndEmpty();
    TestSanitize();
    TestSparseConfig();
    if (failures) {
        fprintf(stderr, "test_settings: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_settings: defaults, round-trip and sanitising OK\n");
    return 0;
}
