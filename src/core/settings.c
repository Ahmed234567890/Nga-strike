#include "core/settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const ResOption kResOptions[] = {
    { 1280, 720 }, { 1600, 900 }, { 1920, 1080 }, { 2560, 1440 },
};
const int kResCount = (int)(sizeof(kResOptions)/sizeof(kResOptions[0]));

void Settings_Default(Settings* s) {
    s->resIndex = 0;
    s->fullscreen = false;
    s->vsync = false;       // uncapped by default (same as before)
    s->shadowQuality = 3;   // ULTRA (2-ray sun + all nearby blockers)
    s->fov = 70;
    s->sens = MOUSE_SENS;
    s->volume = 1.0f;
    s->pointLights = true;
    s->fog = true;
    s->aiEnabled = true;
    s->infighting = false;  // preserve the original bots-vs-players behavior
    s->worldMode = 0;       // CLASSIC
    s->worldSeed = 1u;
    s->dayNight = true;     // living sky by default
    s->timeOfDay = 14;      // mid-afternoon: mirrors the classic key light
    s->dayLength = 300;     // five real minutes per 24 h

    // Video defaults preserve the pre-menu look exactly.
    s->fpsLimit = 0;        // uncapped
    s->msaa = true;         // match the historical FLAG_MSAA_4X_HINT build
    s->lampShadows = true;
    s->godRays = true;
    s->fogDensity = 1;
    s->exposure = 100;
    s->contrast = 100;
    s->saturation = 100;
    s->crosshair = 0;
    s->showFps = true;
    s->viewBob = true;
    s->cameraShake = true;
    s->weaponSway = true;
    s->viewmodel = true;

    s->hitMarkers = true;
    s->damageNumbers = true;
    s->damageIndicators = true;
    s->headshotBanner = true;
    s->lowHpVignette = true;
    s->screenFlash = true;
    s->vignette = true;
    s->killFeed = true;

    s->sfxVolume = 1.0f;
    s->footstepSounds = true;
    s->weaponSounds = true;
    s->hitSounds = true;
    s->enemySounds = true;
    s->explosionSounds = true;
    s->pickupSounds = true;

    s->invertY = false;
    s->adsMode = 0;         // hold
    s->adsSens = 100;
    s->sprintMode = 0;      // hold
    s->botCount = MAX_ENEMIES;
}

void Settings_Load(Settings* s, const char* path) {
    Settings_Default(s);
    FILE* f = fopen(path, "r");
    if (!f) return;
    char key[64];
    char val[64];
    char line[160];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%63s %63s", key, val) != 2) continue;
        int iv = atoi(val);
        float fv = (float)atof(val);
        if (!strcmp(key, "res")) s->resIndex = iv;
        else if (!strcmp(key, "fullscreen")) s->fullscreen = (iv != 0);
        else if (!strcmp(key, "vsync")) s->vsync = (iv != 0);
        else if (!strcmp(key, "shadows")) s->shadowQuality = iv;
        else if (!strcmp(key, "fov")) s->fov = iv;
        else if (!strcmp(key, "sens")) s->sens = fv;
        else if (!strcmp(key, "volume")) s->volume = fv;
        else if (!strcmp(key, "lights")) s->pointLights = (iv != 0);
        else if (!strcmp(key, "fog")) s->fog = (iv != 0);
        else if (!strcmp(key, "ai")) s->aiEnabled = (iv != 0);
        else if (!strcmp(key, "infighting")) s->infighting = (iv != 0);
        else if (!strcmp(key, "world")) s->worldMode = iv;
        else if (!strcmp(key, "worldseed")) s->worldSeed = (uint32_t)strtoul(val, NULL, 10);
        else if (!strcmp(key, "daynight")) s->dayNight = (iv != 0);
        else if (!strcmp(key, "timeofday")) s->timeOfDay = iv;
        else if (!strcmp(key, "daylength")) s->dayLength = iv;
        else if (!strcmp(key, "fpslimit")) s->fpsLimit = iv;
        else if (!strcmp(key, "msaa")) s->msaa = (iv != 0);
        else if (!strcmp(key, "lampshadows")) s->lampShadows = (iv != 0);
        else if (!strcmp(key, "godrays")) s->godRays = (iv != 0);
        else if (!strcmp(key, "fogdensity")) s->fogDensity = iv;
        else if (!strcmp(key, "exposure")) s->exposure = iv;
        else if (!strcmp(key, "contrast")) s->contrast = iv;
        else if (!strcmp(key, "saturation")) s->saturation = iv;
        else if (!strcmp(key, "crosshair")) s->crosshair = iv;
        else if (!strcmp(key, "showfps")) s->showFps = (iv != 0);
        else if (!strcmp(key, "viewbob")) s->viewBob = (iv != 0);
        else if (!strcmp(key, "camerashake")) s->cameraShake = (iv != 0);
        else if (!strcmp(key, "weaponsway")) s->weaponSway = (iv != 0);
        else if (!strcmp(key, "viewmodel")) s->viewmodel = (iv != 0);
        else if (!strcmp(key, "hitmarkers")) s->hitMarkers = (iv != 0);
        else if (!strcmp(key, "damagenumbers")) s->damageNumbers = (iv != 0);
        else if (!strcmp(key, "damageindicators")) s->damageIndicators = (iv != 0);
        else if (!strcmp(key, "headshotbanner")) s->headshotBanner = (iv != 0);
        else if (!strcmp(key, "lowhpvignette")) s->lowHpVignette = (iv != 0);
        else if (!strcmp(key, "screenflash")) s->screenFlash = (iv != 0);
        else if (!strcmp(key, "vignette")) s->vignette = (iv != 0);
        else if (!strcmp(key, "killfeed")) s->killFeed = (iv != 0);
        else if (!strcmp(key, "sfxvolume")) s->sfxVolume = fv;
        else if (!strcmp(key, "footstepsounds")) s->footstepSounds = (iv != 0);
        else if (!strcmp(key, "weaponsounds")) s->weaponSounds = (iv != 0);
        else if (!strcmp(key, "hitsounds")) s->hitSounds = (iv != 0);
        else if (!strcmp(key, "enemysounds")) s->enemySounds = (iv != 0);
        else if (!strcmp(key, "explosionsounds")) s->explosionSounds = (iv != 0);
        else if (!strcmp(key, "pickupsounds")) s->pickupSounds = (iv != 0);
        else if (!strcmp(key, "inverty")) s->invertY = (iv != 0);
        else if (!strcmp(key, "adsmode")) s->adsMode = iv;
        else if (!strcmp(key, "adssens")) s->adsSens = iv;
        else if (!strcmp(key, "sprintmode")) s->sprintMode = iv;
        else if (!strcmp(key, "botcount")) s->botCount = iv;
    }
    fclose(f);

    // sanitize everything so a hand-edited cfg can never break startup
    if (s->resIndex < 0 || s->resIndex >= kResCount) s->resIndex = 0;
    if (s->shadowQuality < 0 || s->shadowQuality > 3) s->shadowQuality = 3;
    if (s->worldMode < 0 || s->worldMode > 2) s->worldMode = 0;
    if (s->worldSeed == 0) s->worldSeed = 1u;
    if (s->timeOfDay < 0 || s->timeOfDay > 23) s->timeOfDay = 14;
    if (s->dayLength != 120 && s->dayLength != 300 &&
        s->dayLength != 600 && s->dayLength != 1200) s->dayLength = 300;
    if (s->fov < 50) s->fov = 50;
    if (s->fov > 110) s->fov = 110;
    s->sens = ClampF(s->sens, 0.0005f, 0.02f);
    s->volume = ClampF(s->volume, 0.0f, 1.0f);

    if (s->fpsLimit != 0 && s->fpsLimit != 30 && s->fpsLimit != 60 &&
        s->fpsLimit != 120 && s->fpsLimit != 144 && s->fpsLimit != 240)
        s->fpsLimit = 0;
    if (s->fogDensity < 0 || s->fogDensity > 2) s->fogDensity = 1;
    if (s->exposure < 80) s->exposure = 80;
    if (s->exposure > 120) s->exposure = 120;
    if (s->contrast < 80) s->contrast = 80;
    if (s->contrast > 120) s->contrast = 120;
    if (s->saturation < 80) s->saturation = 80;
    if (s->saturation > 120) s->saturation = 120;
    if (s->crosshair < 0 || s->crosshair > 3) s->crosshair = 0;
    s->sfxVolume = ClampF(s->sfxVolume, 0.0f, 1.0f);
    if (s->adsMode < 0 || s->adsMode > 1) s->adsMode = 0;
    if (s->adsSens < 50) s->adsSens = 50;
    if (s->adsSens > 150) s->adsSens = 150;
    if (s->sprintMode < 0 || s->sprintMode > 1) s->sprintMode = 0;
    if (s->botCount < 2) s->botCount = 2;
    if (s->botCount > MAX_ENEMIES) s->botCount = MAX_ENEMIES;
}

void Settings_Save(const Settings* s, const char* path) {
    FILE* f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "res %d\n", s->resIndex);
    fprintf(f, "fullscreen %d\n", s->fullscreen ? 1 : 0);
    fprintf(f, "vsync %d\n", s->vsync ? 1 : 0);
    fprintf(f, "shadows %d\n", s->shadowQuality);
    fprintf(f, "fov %d\n", s->fov);
    fprintf(f, "sens %.5f\n", s->sens);
    fprintf(f, "volume %.3f\n", s->volume);
    fprintf(f, "lights %d\n", s->pointLights ? 1 : 0);
    fprintf(f, "fog %d\n", s->fog ? 1 : 0);
    fprintf(f, "ai %d\n", s->aiEnabled ? 1 : 0);
    fprintf(f, "infighting %d\n", s->infighting ? 1 : 0);
    fprintf(f, "world %d\n", s->worldMode);
    fprintf(f, "worldseed %u\n", s->worldSeed);
    fprintf(f, "daynight %d\n", s->dayNight ? 1 : 0);
    fprintf(f, "timeofday %d\n", s->timeOfDay);
    fprintf(f, "daylength %d\n", s->dayLength);
    fprintf(f, "fpslimit %d\n", s->fpsLimit);
    fprintf(f, "msaa %d\n", s->msaa ? 1 : 0);
    fprintf(f, "lampshadows %d\n", s->lampShadows ? 1 : 0);
    fprintf(f, "godrays %d\n", s->godRays ? 1 : 0);
    fprintf(f, "fogdensity %d\n", s->fogDensity);
    fprintf(f, "exposure %d\n", s->exposure);
    fprintf(f, "contrast %d\n", s->contrast);
    fprintf(f, "saturation %d\n", s->saturation);
    fprintf(f, "crosshair %d\n", s->crosshair);
    fprintf(f, "showfps %d\n", s->showFps ? 1 : 0);
    fprintf(f, "viewbob %d\n", s->viewBob ? 1 : 0);
    fprintf(f, "camerashake %d\n", s->cameraShake ? 1 : 0);
    fprintf(f, "weaponsway %d\n", s->weaponSway ? 1 : 0);
    fprintf(f, "viewmodel %d\n", s->viewmodel ? 1 : 0);
    fprintf(f, "hitmarkers %d\n", s->hitMarkers ? 1 : 0);
    fprintf(f, "damagenumbers %d\n", s->damageNumbers ? 1 : 0);
    fprintf(f, "damageindicators %d\n", s->damageIndicators ? 1 : 0);
    fprintf(f, "headshotbanner %d\n", s->headshotBanner ? 1 : 0);
    fprintf(f, "lowhpvignette %d\n", s->lowHpVignette ? 1 : 0);
    fprintf(f, "screenflash %d\n", s->screenFlash ? 1 : 0);
    fprintf(f, "vignette %d\n", s->vignette ? 1 : 0);
    fprintf(f, "killfeed %d\n", s->killFeed ? 1 : 0);
    fprintf(f, "sfxvolume %.3f\n", s->sfxVolume);
    fprintf(f, "footstepsounds %d\n", s->footstepSounds ? 1 : 0);
    fprintf(f, "weaponsounds %d\n", s->weaponSounds ? 1 : 0);
    fprintf(f, "hitsounds %d\n", s->hitSounds ? 1 : 0);
    fprintf(f, "enemysounds %d\n", s->enemySounds ? 1 : 0);
    fprintf(f, "explosionsounds %d\n", s->explosionSounds ? 1 : 0);
    fprintf(f, "pickupsounds %d\n", s->pickupSounds ? 1 : 0);
    fprintf(f, "inverty %d\n", s->invertY ? 1 : 0);
    fprintf(f, "adsmode %d\n", s->adsMode);
    fprintf(f, "adssens %d\n", s->adsSens);
    fprintf(f, "sprintmode %d\n", s->sprintMode);
    fprintf(f, "botcount %d\n", s->botCount);
    fclose(f);
}
