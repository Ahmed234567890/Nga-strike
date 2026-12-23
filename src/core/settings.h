#ifndef SETTINGS_H
#define SETTINGS_H

#include "common.h"
#include <stdint.h>

// Persistent player settings (nga.cfg in the game directory).
// Loaded in main() BEFORE InitWindow so the game starts at the chosen size.

typedef struct {
    int w, h;
} ResOption;

extern const ResOption kResOptions[];
extern const int kResCount;

typedef struct {
    int   resIndex;       // index into kResOptions
    bool  fullscreen;
    bool  vsync;          // on / uncapped off (default off = same as before)
    int   shadowQuality;  // ShadowQuality (0..3)
    int   fov;            // base field of view (degrees)
    float sens;           // mouse sensitivity
    float volume;         // master volume 0..1
    bool  pointLights;    // colored point lights on/off
    bool  fog;            // distance fog on/off
    bool  aiEnabled;      // AI enemies: spawn/respawn when on, no bots when off
    bool  infighting;     // bots also target/damage each other (chaos mode)
    int   worldMode;      // 0 classic, 1 random 100, 2 random 256
    uint32_t worldSeed;   // deterministic seed for the random layouts
    bool  dayNight;       // advance the day/night cycle
    int   timeOfDay;      // start hour 0..23 (fixed when the cycle is off)
    int   dayLength;      // real seconds per 24 h cycle

    // ---- video ----
    int   fpsLimit;       // 0 = uncapped, else 30/60/120/144/240
    bool  msaa;           // 4x MSAA; applied at startup (restart required)
    bool  lampShadows;    // ray-traced occlusion for map/actor lights
    bool  godRays;        // screen-space volumetric sun shafts
    int   fogDensity;     // 0 light, 1 normal, 2 dense
    int   exposure;       // world exposure percent (80..120)
    int   contrast;       // world contrast percent (80..120)
    int   saturation;     // world saturation percent (80..120)
    int   crosshair;      // 0 cross, 1 dot, 2 circle, 3 off
    bool  showFps;        // in-game frame counter
    bool  viewBob;        // weapon bob while walking
    bool  cameraShake;    // explosion/hit camera shake
    bool  weaponSway;     // viewmodel mouse sway
    bool  viewmodel;      // draw the first-person weapon

    // ---- HUD / feedback ----
    bool  hitMarkers;
    bool  damageNumbers;
    bool  damageIndicators;
    bool  headshotBanner;
    bool  lowHpVignette;
    bool  screenFlash;    // explosion screen flash
    bool  vignette;       // static edge vignette
    bool  killFeed;

    // ---- audio ----
    float sfxVolume;      // per-sound gain 0..1 (master stays separate)
    bool  footstepSounds;
    bool  weaponSounds;
    bool  hitSounds;
    bool  enemySounds;
    bool  explosionSounds;
    bool  pickupSounds;

    // ---- controls / gameplay ----
    bool  invertY;
    int   adsMode;        // 0 hold, 1 toggle
    int   adsSens;        // ADS sensitivity percent (50..150)
    int   sprintMode;     // 0 hold, 1 toggle
    int   botCount;       // active AI bots (2..MAX_ENEMIES)
} Settings;

void Settings_Default(Settings* s);
void Settings_Load(Settings* s, const char* path);
void Settings_Save(const Settings* s, const char* path);

#endif
