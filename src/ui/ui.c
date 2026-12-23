#include "ui/ui.h"
#include "player/weapon.h"
#include <stdio.h>

void UI_DrawDamageVignette(float flash, float lowHp, bool lowHpEnabled) {
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    if (flash > 0) {
        float a = ClampF(flash / 0.5f, 0, 1);
        // kept moderate: full-screen red at high alpha reads as a glitch
        DrawRectangle(0, 0, sw, sh, (Color){ 200, 0, 0, (unsigned char)(105 * a) });
        // directional edge pulse
        DrawRectangle(0, 0, sw, 8, (Color){ 200, 0, 0, (unsigned char)(120 * a) });
        DrawRectangle(0, sh - 8, sw, 8, (Color){ 200, 0, 0, (unsigned char)(120 * a) });
    }
    if (lowHpEnabled && lowHp < 35.0f) {
        float pulse = 0.5f + 0.5f * sinf((float)GetTime() * 5.0f);
        unsigned char a = (unsigned char)((35.0f - lowHp) * 2.2f * pulse);
        if (a > 120) a = 120;
        DrawRectangleLinesEx((Rectangle){ 0, 0, (float)sw, (float)sh }, 26.0f, (Color){ 180, 0, 0, a });
    }
}

void UI_DrawCrosshair(float gap, bool ads, bool scoped, int style) {
    if (scoped || style == 3) return;
    int cx = GetScreenWidth() / 2, cy = GetScreenHeight() / 2;
    float len = ads ? 6.0f : 9.0f;
    Color c = ads ? (Color){ 140, 255, 140, 235 } : (Color){ 246, 248, 252, 235 };
    Color outline = (Color){ 0, 0, 0, 150 };
    float g = gap;
    if (style == 0) {
        // dark backing strokes keep the thin reticle readable on bright concrete
        Vector2 seg[4][2] = {
            { { (float)cx - (g + len), (float)cy }, { (float)cx - g, (float)cy } },
            { { (float)cx + g, (float)cy }, { (float)cx + (g + len), (float)cy } },
            { { (float)cx, (float)cy - (g + len) }, { (float)cx, (float)cy - g } },
            { { (float)cx, (float)cy + g }, { (float)cx, (float)cy + (g + len) } },
        };
        for (int i = 0; i < 4; i++) DrawLineEx(seg[i][0], seg[i][1], 3.0f, outline);
        for (int i = 0; i < 4; i++) DrawLineEx(seg[i][0], seg[i][1], 1.2f, c);
    } else if (style == 2) {
        DrawCircleLines(cx, cy, g + 4.0f, outline);
        DrawCircleLines(cx, cy, g + 3.0f, c);
    }
    DrawCircleV((Vector2){ (float)cx, (float)cy }, 2.4f, outline);
    DrawCircleV((Vector2){ (float)cx, (float)cy }, 1.2f, c);
}

void UI_DrawHUD(const Player* player, const Weapon* w, const Weapon* weapons,
                int curWeapon, bool reloading, float reloadT, bool reloadEmpty,
                int kills, int score, float gameTime, float adsBlend, bool mp,
                const char* worldName, bool showFps) {
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    (void)adsBlend;
    const Color ink    = (Color){ 230, 233, 240, 255 };
    const Color muted  = (Color){ 150, 158, 172, 230 };
    const Color amber  = (Color){ 255, 196,  92, 255 };
    const Color slit   = (Color){  58,  63,  74, 200 };
    const Color panel  = (Color){  15,  18,  23, 215 };

    // ---- match strip (top left): kills, score, clock and the live map ----
    int mx = 20, my = 18, mw = 444, mh = 54;
    DrawRectangle(mx, my, mw, mh, panel);
    DrawRectangle(mx, my, 3, mh, amber);
    DrawRectangleLines(mx, my, mw, mh, (Color){ 82, 88, 102, 180 });
    const int sepX[3] = { mx + 112, mx + 224, mx + 322 };
    for (int i = 0; i < 3; i++)
        DrawRectangle(sepX[i], my + 10, 1, mh - 20, slit);

    DrawText("KILLS", mx + 16, my + 8, 11, muted);
    DrawText(TextFormat("%d", kills), mx + 16, my + 22, 22, ink);
    DrawText("SCORE", mx + 124, my + 8, 11, muted);
    DrawText(TextFormat("%d", score), mx + 124, my + 22, 22, ink);
    int mm = (int)gameTime / 60, ss = (int)gameTime % 60;
    DrawText("TIME", mx + 236, my + 8, 11, muted);
    DrawText(TextFormat("%02d:%02d", mm, ss), mx + 236, my + 22, 22, ink);
    DrawText("MAP", mx + 326, my + 8, 11, muted);
    DrawText(worldName && worldName[0] ? worldName : "CLASSIC",
             mx + 326, my + 27, 13, (Color){ 210, 216, 228, 240 });

    // ---- frame stats (top right, above the net scoreboard) ----
    if (showFps) {
        const char* frameTxt = TextFormat("%d FPS  //  %.1f MS", GetFPS(), GetFrameTime() * 1000.0f);
        int ftw = MeasureText(frameTxt, 13);
        DrawRectangle(sw - 30 - ftw, 15, ftw + 20, 23, (Color){ 15, 18, 23, 165 });
        DrawRectangle(sw - 30 - ftw, 15, 2, 23, (Color){ 255, 196, 92, 200 });
        DrawText(frameTxt, sw - 20 - ftw, 22, 13, (Color){ 186, 196, 210, 235 });
    }

    // ---- vitals (bottom left) ----
    int vw = 292, vh = 130, vx = 20, vy = sh - 42 - vh;
    float hpFrac = ClampF(player->health / PLAYER_MAX_HEALTH, 0, 1);
    Color hpCol = { (unsigned char)(220 * (1 - hpFrac) + 60 * hpFrac),
                    (unsigned char)(60 * (1 - hpFrac) + 200 * hpFrac), 70, 255 };
    DrawRectangle(vx, vy, vw, vh, panel);
    DrawRectangle(vx, vy, 3, vh, hpCol);
    DrawRectangleLines(vx, vy, vw, vh, (Color){ 82, 88, 102, 180 });
    DrawText("VITALS", vx + 16, vy + 10, 12, muted);
    const char* hpState = player->health < 35 ? "CRITICAL"
                        : player->health < 70 ? "WOUNDED" : "STABLE";
    Color stateCol = player->health < 35 ? (Color){ 255, 96, 80, 235 }
                   : player->health < 70 ? (Color){ 255, 196, 92, 235 }
                                        : (Color){ 150, 220, 160, 235 };
    DrawText(hpState, vx + vw - 16 - MeasureText(hpState, 12), vy + 10, 12, stateCol);

    const char* hpTxt = TextFormat("%d", (int)player->health);
    DrawText(hpTxt, vx + 16, vy + 22, 48, ink);
    DrawText("/ 100", vx + 16 + MeasureText(hpTxt, 48) + 9, vy + 44, 16, muted);

    const int segs = 16;
    const float barW = (float)(vw - 32), barH = 10.0f, segGap = 2.0f;
    float segW = (barW - segGap * (segs - 1)) / segs;
    for (int i = 0; i < segs; i++) {
        Rectangle r = { vx + 16 + (float)i * (segW + segGap), vy + 86, segW, barH };
        bool filled = ((float)i + 0.001f) / segs < hpFrac;
        DrawRectangleRec(r, filled ? hpCol : (Color){ 38, 42, 50, 220 });
    }
    if (player->spawnProtect > 0.0f) {
        DrawText(TextFormat("SPAWN SHIELD %.1fS", player->spawnProtect),
                 vx + 16, vy + 103, 12, (Color){ 140, 220, 255, 235 });
    } else {
        DrawText("OPERATIVE READY", vx + 16, vy + 103, 11, (Color){ 150, 158, 172, 170 });
    }

    // ---- weapon slot tabs (above the weapon panel) ----
    int pw = 328, ph = 138, px = sw - 20 - pw, py = sh - 42 - ph;
    static const char* slotNames[WEAPON_COUNT] = { "1 PISTOL", "2 AKR", "3 SNIPER", "4 SHOTGUN" };
    static const char* slotClass[WEAPON_COUNT] = { "SIDEARM", "ASSAULT RIFLE", "MARKSMAN", "SHOTGUN" };
    int tabW = 76, tabH = 26, tabGap = 6;
    int tabX0 = px + pw - (WEAPON_COUNT * tabW + (WEAPON_COUNT - 1) * tabGap);
    for (int i = 0; i < WEAPON_COUNT; i++) {
        int tx = tabX0 + i * (tabW + tabGap), ty = py - tabH - 6;
        bool sel = (i == curWeapon);
        bool dry = weapons[i].ammoInMag == 0 && weapons[i].ammoReserve == 0;
        DrawRectangle(tx, ty, tabW, tabH,
                      sel ? (Color){ 54, 46, 30, 245 } : (Color){ 20, 23, 29, 210 });
        DrawRectangleLines(tx, ty, tabW, tabH,
                           sel ? (Color){ 255, 196, 92, 230 } : (Color){ 58, 64, 76, 200 });
        Color tc = sel ? amber : dry ? (Color){ 105, 109, 120, 220 } : (Color){ 205, 210, 220, 235 };
        DrawText(slotNames[i], tx + 8, ty + 8, 10, tc);
        Color ammoDot = weapons[i].ammoInMag > 0 ? (Color){ 130, 205, 145, 235 }
                      : weapons[i].ammoReserve > 0 ? (Color){ 255, 196, 92, 235 }
                                                   : (Color){ 190, 80, 70, 235 };
        DrawRectangle(tx + 8, ty + tabH - 3, tabW - 16, 2, ammoDot);
    }

    // ---- weapon panel (bottom right) ----
    DrawRectangle(px, py, pw, ph, panel);
    DrawRectangle(px, py, pw, 2, amber);
    DrawRectangleLines(px, py, pw, ph, (Color){ 82, 88, 102, 180 });
    DrawText(w->name, px + 18, py + 10, 22, ink);
    const char* cls = (curWeapon >= 0 && curWeapon < WEAPON_COUNT) ? slotClass[curWeapon] : "";
    DrawText(cls, px + pw - 18 - MeasureText(cls, 11), py + 17, 11, muted);

    Color magCol = ink;
    if (w->ammoInMag == 0) magCol = (Color){ 255, 90, 80, 255 };
    else if (w->ammoInMag <= w->magSize / 4) magCol = amber;

    if (reloading) {
        DrawText("RELOADING", px + 18, py + 44, 26, amber);
        float seatT = Weapon_ReloadSeatTime(reloadEmpty);
        float chargeT = Weapon_ReloadChargeTime(reloadEmpty);
        const char* phase;
        if (reloadT < 0.30f) phase = "MAG OUT";
        else if (reloadT < seatT) phase = "MAG IN";
        else if (reloadEmpty && reloadT >= chargeT) phase = "CHARGING";
        else phase = "SEATING";
        DrawText(phase, px + pw - 18 - MeasureText(phase, 11), py + 54, 11,
                 (Color){ 255, 220, 130, 230 });
        int bw = pw - 36, bx = px + 18, by = py + 100;
        DrawRectangle(bx, by, bw, 6, (Color){ 36, 40, 48, 240 });
        DrawRectangle(bx, by, (int)(bw * ClampF(reloadT, 0, 1)), 6, amber);
        int ix = bx + (int)(bw * ClampF(seatT, 0, 1));
        DrawRectangle(ix - 1, by - 3, 2, 12, RAYWHITE);
        DrawText(reloadEmpty ? "EMPTY RELOAD" : "TACTICAL RELOAD", px + 18, py + 114, 11, muted);
    } else {
        const char* magTxt = TextFormat("%d", w->ammoInMag);
        DrawText(magTxt, px + 18, py + 38, 52, magCol);
        DrawText(TextFormat("/ %d", w->ammoReserve),
                 px + 18 + MeasureText(magTxt, 52) + 12, py + 66, 18, muted);
        float magFrac = w->magSize > 0 ? ClampF((float)w->ammoInMag / (float)w->magSize, 0, 1) : 0;
        int bw = pw - 36, bx = px + 18, by = py + 102;
        DrawRectangle(bx, by, bw, 6, (Color){ 36, 40, 48, 240 });
        DrawRectangle(bx, by, (int)(bw * magFrac), 6, magCol);
        DrawText(w->autoFire ? "AUTO" : "SEMI", px + 18, py + 114, 11, muted);
        const char* magLine = TextFormat("%d ROUND MAG", w->magSize);
        DrawText(magLine, px + pw - 18 - MeasureText(magLine, 11), py + 114, 11, muted);
    }

    // ---- controls strip ----
    const char* hint = mp
        ? "WASD MOVE  SHIFT SPRINT  CTRL SLIDE  SPACE JUMP  1-4 WEAPON  R RELOAD  RMB ADS  ESC MENU (LIVE)"
        : "WASD MOVE  SHIFT SPRINT  CTRL SLIDE  SPACE JUMP  1-4 WEAPON  R RELOAD  RMB ADS  ESC MENU";
    DrawText(hint, sw / 2 - MeasureText(hint, 12) / 2, sh - 24, 12,
             (Color){ 190, 195, 205, 120 });
}

// Cheat page of the pause menu. Returns true when the player asks to go back
// to the settings page. Every toggle is solo-only: Game_Update clears the
// flags as soon as a net session is live, and this page refuses changes while
// multiplayer is running so the UI never lies about an active cheat.
static bool UI_DrawCheatPage(Game* g) {
    if (IsKeyPressed(KEY_TAB)) return true;
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    bool solo = !g->net.active;
    enum { CH_FLY, CH_ONEHIT, CH_GOD, CH_INF, CH_SPEED, CH_NORECOIL,
           CH_HEAL, CH_KILLALL, CH_RESET, CH_BACK, CH_COUNT };
    static int csel = 0;

    float panelW = 780.0f, panelH = 424.0f;
    if (panelW > sw - 48.0f) panelW = sw - 48.0f;
    if (panelH > sh - 40.0f) panelH = sh - 40.0f;
    Rectangle panel = { (sw - panelW) / 2.0f, (sh - panelH) / 2.0f, panelW, panelH };
    const int rowH = 40;
    float colW = (panelW - 56.0f - 24.0f) / 2.0f;
    float leftX = panel.x + 28.0f;
    float rightX = leftX + colW + 24.0f;
    float rowsY = panel.y + 132.0f;
    Color accent = (Color){ 255, 196, 92, 255 };

    Rectangle rows[CH_COUNT];
    for (int i = 0; i < CH_COUNT; i++) {
        int col = i / 5, row = i % 5;
        rows[i] = (Rectangle){
            col ? rightX : leftX,
            rowsY + (float)row * (float)rowH,
            colW,
            (float)rowH - 6.0f
        };
    }

    Vector2 mouse = GetMousePosition();
    int hoverRow = -1;
    for (int i = 0; i < CH_COUNT; i++)
        if (CheckCollisionPointRec(mouse, rows[i])) hoverRow = i;
    bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    bool activate = IsKeyPressed(KEY_ENTER);
    int act = 0;
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) csel = (csel + CH_COUNT - 1) % CH_COUNT;
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) csel = (csel + 1) % CH_COUNT;
    if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) act = -1;
    if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) act = +1;
    if (hoverRow >= 0 && clicked) {
        csel = hoverRow;
        if (hoverRow >= CH_HEAL) activate = true;
        else act = +1;
    }
    if (activate && csel < CH_HEAL) act = +1; // ENTER cycles toggles
    bool back = false;
    if (solo) {
        switch (csel) {
        case CH_FLY:
            if (act) Game_SetCheatFly(g, !g->cheatFly);
            break;
        case CH_ONEHIT:
            if (act) g->cheatOneHit = !g->cheatOneHit;
            break;
        case CH_GOD:
            if (act) g->cheatGod = !g->cheatGod;
            break;
        case CH_INF:
            if (act) g->cheatInfAmmo = !g->cheatInfAmmo;
            break;
        case CH_SPEED:
            if (act) g->cheatSuperSpeed = !g->cheatSuperSpeed;
            break;
        case CH_NORECOIL:
            if (act) g->cheatNoRecoil = !g->cheatNoRecoil;
            break;
        default:
            break;
        }
        if (activate && csel == CH_HEAL) Game_CheatHeal(g);
        if (activate && csel == CH_KILLALL) Game_CheatKillAll(g);
        if (activate && csel == CH_RESET) Game_CheatReset(g);
    }
    if ((activate && csel == CH_BACK) ||
        (clicked && csel == CH_BACK))
        back = true;

    // ---- frame and header ----
    DrawRectangleRounded(panel, 0.035f, 12, (Color){ 21, 24, 30, 250 });
    DrawRectangleRoundedLinesEx(panel, 0.035f, 12, 2.0f, (Color){ 84, 90, 104, 255 });
    DrawRectangle((int)panel.x + 28, (int)panel.y, (int)panelW - 56, 3, accent);

    DrawText(g->net.active ? "NGA-STRIKE  //  SANDBOX  //  LIVE"
                           : "NGA-STRIKE  //  SANDBOX",
             (int)panel.x + 28, (int)panel.y + 20, 12,
             (Color){ 158, 166, 180, 235 });
    DrawText("CHEATS", (int)panel.x + 28, (int)panel.y + 34, 40, RAYWHITE);
    const char* badge = solo ? "SOLO ONLY" : "MULTIPLAYER - LOCKED";
    Color badgeCol = solo ? accent : (Color){ 190, 80, 70, 255 };
    int bx = (int)panel.x + 28 + MeasureText("CHEATS", 40) + 16;
    DrawRectangleRounded((Rectangle){ (float)bx, panel.y + 46,
                                     (float)(MeasureText(badge, 12) + 18), 20 },
                         0.3f, 8, badgeCol);
    DrawText(badge, bx + 9, (int)panel.y + 50, 12, (Color){ 28, 24, 14, 255 });

    DrawRectangle((int)panel.x + 28, (int)panel.y + 90, (int)panelW - 56, 1,
                  (Color){ 68, 74, 86, 255 });
    DrawRectangle((int)panel.x + 28, (int)panel.y + 90, 64, 2, accent);
    DrawText("01  //  MOVEMENT", (int)leftX, (int)panel.y + 104, 13, accent);
    DrawText("02  //  COMBAT + ACTIONS", (int)rightX, (int)panel.y + 104, 13, accent);

    const char* labels[CH_COUNT] = {
        "FLY MODE", "ONE-HIT KILL", "GOD MODE", "INFINITE AMMO", "SUPER SPEED",
        "NO RECOIL", "HEAL + REFILL", "KILL ALL ENEMIES", "RESET CHEATS",
        "BACK TO SETTINGS"
    };
    for (int i = 0; i < CH_COUNT; i++) {
        Rectangle r = rows[i];
        bool selRow = (i == csel);
        bool hover = (i == hoverRow);
        bool isButton = (i >= CH_HEAL);
        bool enabled = solo || i == CH_BACK;
        Color bg = hover ? (Color){ 38, 42, 52, 245 } : (Color){ 30, 33, 40, 238 };
        if (selRow) bg = (Color){ 52, 58, 70, 255 };
        if (isButton) {
            if (i == CH_RESET)
                bg = selRow ? (Color){ 120, 62, 42, 255 } : (Color){ 70, 38, 28, 255 };
            else if (i == CH_BACK)
                bg = selRow ? (Color){ 44, 76, 104, 255 } : (Color){ 32, 52, 70, 255 };
            else
                bg = selRow ? (Color){ 44, 92, 62, 255 } : (Color){ 32, 66, 46, 255 };
        }
        if (!enabled) bg = (Color){ 30, 32, 37, 220 };
        DrawRectangleRounded(r, 0.22f, 8, bg);
        DrawRectangleRoundedLinesEx(r, 0.22f, 8, selRow ? 1.8f : 1.2f,
                                    selRow ? accent
                                           : (hover ? (Color){ 104, 110, 124, 230 }
                                                    : (Color){ 58, 63, 74, 220 }));
        if (selRow)
            DrawRectangle((int)r.x + 6, (int)r.y + 9, 3, (int)r.height - 18, accent);

        Color fg = enabled ? (Color){ 215, 218, 226, 255 } : (Color){ 120, 124, 134, 220 };
        DrawText(labels[i], (int)r.x + 16, (int)(r.y + (r.height - 18) / 2), 18, fg);
        if (isButton) continue;

        bool on = (i == CH_FLY) ? g->cheatFly
                : (i == CH_ONEHIT) ? g->cheatOneHit
                : (i == CH_GOD) ? g->cheatGod
                : (i == CH_INF) ? g->cheatInfAmmo
                : (i == CH_SPEED) ? g->cheatSuperSpeed
                                  : g->cheatNoRecoil;
        const char* val = !enabled ? "LOCKED" : on ? "ON" : "OFF";
        Color vc = !enabled ? (Color){ 190, 120, 110, 235 }
                 : on ? (Color){ 150, 235, 160, 255 }
                      : (Color){ 170, 176, 188, 235 };
        int vw = MeasureText(val, 18);
        DrawText(val, (int)(r.x + r.width - 96) - vw,
                 (int)(r.y + (r.height - 18) / 2), 18, vc);
        Color arrow = selRow ? accent : (Color){ 125, 131, 145, 220 };
        DrawText("<", (int)(r.x + r.width - 84), (int)(r.y + (r.height - 18) / 2), 18, arrow);
        DrawText(">", (int)(r.x + r.width - 26), (int)(r.y + (r.height - 18) / 2), 18, arrow);
    }

    const char* note = solo
        ? "Fly: WASD move, mouse look, SPACE up, CTRL down, SHIFT boost."
        : "Cheats are disabled while a LAN session is active.";
    DrawText(note, (int)panel.x + 28, (int)(panel.y + panelH - 58), 13,
             solo ? (Color){ 168, 175, 188, 225 } : (Color){ 220, 150, 140, 235 });
    DrawText("UP/DOWN SELECT   LEFT/RIGHT TOGGLE   ENTER ACTIVATE   C BACK   ESC RESUME",
             (int)panel.x + 28, (int)(panel.y + panelH - 30), 13,
             (Color){ 168, 175, 188, 225 });
    return back;
}

// ---------------------------------------------------------------------------
// Settings pages
// ---------------------------------------------------------------------------
// The pause menu is split into four pages with two columns each. Every row is
// a real engine option: display/mixer/HUD/renderer and input behavior. Values
// persist in nga.cfg and are applied live unless the row says RESTART.
enum {
    SET_RES, SET_FULL, SET_VSYNC, SET_FPSLIMIT, SET_MSAA, SET_SHADOW,
    SET_LAMPSHADOW, SET_GODRAYS, SET_LIGHTS, SET_FOG, SET_FOGDENSITY, SET_FOV,
    SET_EXPOSURE, SET_CONTRAST, SET_SATURATION, SET_CROSSHAIR, SET_FPSCOUNTER,
    SET_VOLUME, SET_SFXVOL, SET_FOOTSTEP, SET_WEAPONSOUND, SET_HITSOUND,
    SET_ENEMYSOUND, SET_EXPLOSIONSOUND, SET_PICKUPSOUND,
    SET_SENS, SET_ADSSENS, SET_INVERTY, SET_ADSMODE, SET_SPRINTMODE,
    SET_VIEWBOB, SET_SWAY, SET_SHAKE, SET_VIEWMODEL, SET_HITMARKER,
    SET_DMGNUM, SET_DMGIND, SET_BANNER, SET_VIGNETTE, SET_FLASH, SET_KILLFEED,
    SET_WORLD, SET_NEWMAP, SET_COPYSEED, SET_BOTCOUNT, SET_AI, SET_INFIGHT,
    SET_DAYNIGHT, SET_TIMEOFDAY, SET_DAYLENGTH,
    SET_RESUME, SET_QUIT, SET_COUNT
};

enum {
    SETTINGS_PAGE_VIDEO, SETTINGS_PAGE_AUDIO, SETTINGS_PAGE_GAMEPLAY,
    SETTINGS_PAGE_MATCH, SETTINGS_PAGE_COUNT
};

static const int kSettingsPageItems[SETTINGS_PAGE_COUNT][20] = {
    { SET_RES, SET_FULL, SET_VSYNC, SET_FPSLIMIT, SET_MSAA, SET_SHADOW,
      SET_LAMPSHADOW, SET_GODRAYS, SET_LIGHTS, SET_FOG, SET_FOGDENSITY, SET_FOV,
      SET_EXPOSURE, SET_CONTRAST, SET_SATURATION, SET_CROSSHAIR, SET_FPSCOUNTER },
    { SET_VOLUME, SET_SFXVOL, SET_FOOTSTEP, SET_WEAPONSOUND, SET_HITSOUND,
      SET_ENEMYSOUND, SET_EXPLOSIONSOUND, SET_PICKUPSOUND },
    { SET_SENS, SET_ADSSENS, SET_INVERTY, SET_ADSMODE, SET_SPRINTMODE,
      SET_VIEWBOB, SET_SWAY, SET_SHAKE, SET_VIEWMODEL, SET_HITMARKER,
      SET_DMGNUM, SET_DMGIND, SET_BANNER, SET_VIGNETTE, SET_FLASH, SET_KILLFEED },
    { SET_WORLD, SET_NEWMAP, SET_COPYSEED, SET_BOTCOUNT, SET_AI, SET_INFIGHT,
      SET_DAYNIGHT, SET_TIMEOFDAY, SET_DAYLENGTH, SET_RESUME, SET_QUIT },
};
static const int kSettingsPageCounts[SETTINGS_PAGE_COUNT] = { 17, 8, 16, 11 };
static const char* kSettingsPageNames[SETTINGS_PAGE_COUNT] = {
    "VIDEO", "AUDIO", "GAMEPLAY", "MATCH"
};

static const int kFpsLimits[6] = { 0, 30, 60, 120, 144, 240 };
static const char* kFpsLimitNames[6] = { "UNCAPPED", "30", "60", "120", "144", "240" };
static const char* kShadowNames[4] = { "OFF", "LOW", "HIGH", "ULTRA" };
static const char* kFogDensityNames[3] = { "LIGHT", "NORMAL", "DENSE" };
static const char* kCrosshairNames[4] = { "CROSS", "DOT", "CIRCLE", "OFF" };
static const char* kModeNames[2] = { "HOLD", "TOGGLE" };
static const char* kWorldNames[WORLD_MODE_COUNT] = { "CLASSIC", "RANDOM 100", "RANDOM 256" };
static const int kDayLengths[4] = { 120, 300, 600, 1200 };
static const char* kDayLengthNames[4] = { "2 MIN", "5 MIN", "10 MIN", "20 MIN" };

static int SettingsFpsIndex(int value) {
    for (int i = 0; i < 6; i++) if (kFpsLimits[i] == value) return i;
    return 0;
}

static bool SettingsIsButton(int id) {
    return id == SET_NEWMAP || id == SET_COPYSEED ||
           id == SET_RESUME || id == SET_QUIT;
}

// Only continuous values accept held-key auto-repeat. Toggles, enums and
// buttons must change exactly once per press, otherwise holding the key would
// flip them several times (especially on slow/software-GL frames).
static bool SettingsIsSlider(int id) {
    switch (id) {
    case SET_VOLUME:
    case SET_SFXVOL:
    case SET_FOV:
    case SET_SENS:
    case SET_ADSSENS:
    case SET_EXPOSURE:
    case SET_CONTRAST:
    case SET_SATURATION:
        return true;
    default:
        return false;
    }
}

static const char* SettingsLabel(int id) {
    switch (id) {
    case SET_RES: return "RESOLUTION";
    case SET_FULL: return "FULLSCREEN";
    case SET_VSYNC: return "VSYNC";
    case SET_FPSLIMIT: return "FPS LIMIT";
    case SET_MSAA: return "ANTI-ALIASING";
    case SET_SHADOW: return "SHADOWS";
    case SET_LAMPSHADOW: return "LAMP SHADOWS";
    case SET_GODRAYS: return "GOD RAYS";
    case SET_LIGHTS: return "POINT LIGHTS";
    case SET_FOG: return "DISTANCE FOG";
    case SET_FOGDENSITY: return "FOG DENSITY";
    case SET_FOV: return "FIELD OF VIEW";
    case SET_EXPOSURE: return "BRIGHTNESS";
    case SET_CONTRAST: return "CONTRAST";
    case SET_SATURATION: return "SATURATION";
    case SET_CROSSHAIR: return "CROSSHAIR";
    case SET_FPSCOUNTER: return "FPS COUNTER";
    case SET_VOLUME: return "MASTER VOLUME";
    case SET_SFXVOL: return "SFX VOLUME";
    case SET_FOOTSTEP: return "FOOTSTEPS";
    case SET_WEAPONSOUND: return "WEAPON SOUNDS";
    case SET_HITSOUND: return "HIT SOUNDS";
    case SET_ENEMYSOUND: return "ENEMY SOUNDS";
    case SET_EXPLOSIONSOUND: return "EXPLOSION SOUNDS";
    case SET_PICKUPSOUND: return "PICKUP SOUNDS";
    case SET_SENS: return "SENSITIVITY";
    case SET_ADSSENS: return "ADS SENSITIVITY";
    case SET_INVERTY: return "INVERT LOOK Y";
    case SET_ADSMODE: return "ADS MODE";
    case SET_SPRINTMODE: return "SPRINT MODE";
    case SET_VIEWBOB: return "WEAPON BOB";
    case SET_SWAY: return "WEAPON SWAY";
    case SET_SHAKE: return "CAMERA SHAKE";
    case SET_VIEWMODEL: return "VIEWMODEL";
    case SET_HITMARKER: return "HIT MARKERS";
    case SET_DMGNUM: return "DAMAGE NUMBERS";
    case SET_DMGIND: return "DAMAGE INDICATORS";
    case SET_BANNER: return "HEADSHOT BANNER";
    case SET_VIGNETTE: return "EDGE VIGNETTE";
    case SET_FLASH: return "EXPLOSION FLASH";
    case SET_KILLFEED: return "KILL FEED";
    case SET_WORLD: return "WORLD (NEXT MAP)";
    case SET_NEWMAP: return "NEW MAP";
    case SET_COPYSEED: return "COPY MAP SEED";
    case SET_BOTCOUNT: return "AI BOT COUNT";
    case SET_AI: return "AI ENEMIES";
    case SET_INFIGHT: return "BOTS FIGHT EACH OTHER";
    case SET_DAYNIGHT: return "DAY/NIGHT CYCLE";
    case SET_TIMEOFDAY: return "TIME OF DAY";
    case SET_DAYLENGTH: return "DAY LENGTH";
    case SET_RESUME: return "RESUME";
    case SET_QUIT: return "QUIT";
    default: return "";
    }
}

static const char* SettingsHelp(int id) {
    switch (id) {
    case SET_RES: return "Window resolution. The game resizes immediately.";
    case SET_FULL: return "Borderless fullscreen on the current monitor.";
    case SET_VSYNC: return "Sync to the display refresh. OFF allows uncapped FPS.";
    case SET_FPSLIMIT: return "Frame-rate cap. UNCAPPED uses all available CPU/GPU.";
    case SET_MSAA: return "4x multisample anti-aliasing. Applied on the next launch.";
    case SET_SHADOW: return "Soft real-time sun shadows + contact AO + ray-traced lamps. OFF keeps lighting.";
    case SET_LAMPSHADOW: return "Trace lamp visibility rays. OFF keeps the light, drops its shadows.";
    case SET_GODRAYS: return "Volumetric sun shafts through the shadow map. Fades at night.";
    case SET_LIGHTS: return "Every street lamp, barrel fire and muzzle flash.";
    case SET_FOG: return "Distance/haze blend in the lit world shader.";
    case SET_FOGDENSITY: return "Falloff distance around the map-size default.";
    case SET_FOV: return "World field of view. The viewmodel keeps its fixed FOV.";
    case SET_EXPOSURE: return "World-shader exposure. 100% is the reference image.";
    case SET_CONTRAST: return "World-shader contrast around mid-grey.";
    case SET_SATURATION: return "World-shader color saturation.";
    case SET_CROSSHAIR: return "Reticle style. OFF hides the hip/ADS crosshair.";
    case SET_FPSCOUNTER: return "Frame time readout in the top-right corner.";
    case SET_VOLUME: return "Final output volume. The pause menu ducks it to 25%.";
    case SET_SFXVOL: return "Gain for every one-shot effect; master stays separate.";
    case SET_FOOTSTEP: return "Walking/sprint footstep one-shots.";
    case SET_WEAPONSOUND: return "Player, enemy and remote gunfire/reload sounds.";
    case SET_HITSOUND: return "Hitmarker, headshot and helmet-ping sounds.";
    case SET_ENEMYSOUND: return "Enemy hurt/death vocalizations.";
    case SET_EXPLOSIONSOUND: return "Barrel and explosion blast sounds.";
    case SET_PICKUPSOUND: return "Ammo/health pickup sounds.";
    case SET_SENS: return "Mouse look sensitivity. LEFT/RIGHT adjusts finely.";
    case SET_ADSSENS: return "Extra ADS sensitivity multiplier on top of the weapon value.";
    case SET_INVERTY: return "Invert vertical mouse look.";
    case SET_ADSMODE: return "Hold right mouse to aim, or click once to toggle.";
    case SET_SPRINTMODE: return "Hold Shift to sprint, or tap once to toggle.";
    case SET_VIEWBOB: return "Weapon bob while walking. Camera height is unchanged.";
    case SET_SWAY: return "Viewmodel lag when moving the mouse.";
    case SET_SHAKE: return "Camera shake from blasts and heavy hits.";
    case SET_VIEWMODEL: return "Draw the first-person weapon and hands.";
    case SET_HITMARKER: return "White hitmarker X when a shot connects.";
    case SET_DMGNUM: return "Floating damage numbers over targets.";
    case SET_DMGIND: return "Red arcs showing where damage came from.";
    case SET_BANNER: return "HEADSHOT banner and streak counter.";
    case SET_VIGNETTE: return "Static dark corners around the frame.";
    case SET_FLASH: return "White-amber full-screen blast flash.";
    case SET_KILLFEED: return "LAN kill feed in the top-right corner.";
    case SET_WORLD: return "Map built by NEW MAP. The current world stays until then.";
    case SET_NEWMAP: return "Confirm with a second press. Random maps get a fresh seed.";
    case SET_COPYSEED: return "Copy the active random-map seed to the clipboard.";
    case SET_BOTCOUNT: return "Number of AI bots in the match. Host/solo authority.";
    case SET_AI: return "Bots spawn and respawn. OFF leaves an empty arena.";
    case SET_INFIGHT: return "Bots also target and damage each other.";
    case SET_DAYNIGHT: return "Advance the sun across a full day. OFF freezes the clock.";
    case SET_TIMEOFDAY: return "Start hour 0-23. Also the fixed time when the cycle is off.";
    case SET_DAYLENGTH: return "Real minutes for one full 24 h day.";
    case SET_RESUME: return "Return to the game. ESC also closes the menu.";
    case SET_QUIT: return "Exit Nga-Strike. Settings are already persisted.";
    default: return "";
    }
}

static void SettingsValue(const Game* g, int id, bool hostOnly, char* out, size_t n) {
    out[0] = 0;
    switch (id) {
    case SET_RES:
        snprintf(out, n, "%d X %d", kResOptions[g->set.resIndex].w,
                 kResOptions[g->set.resIndex].h);
        break;
    case SET_FULL: snprintf(out, n, "%s", IsWindowFullscreen() ? "ON" : "OFF"); break;
    case SET_VSYNC: snprintf(out, n, "%s", g->set.vsync ? "ON" : "OFF"); break;
    case SET_FPSLIMIT:
        snprintf(out, n, "%s", kFpsLimitNames[SettingsFpsIndex(g->set.fpsLimit)]);
        break;
    case SET_MSAA:
        snprintf(out, n, "%s", g->set.msaa ? "4X (RESTART)" : "OFF (RESTART)");
        break;
    case SET_SHADOW:
        snprintf(out, n, "%s", g->shadow.available
                                  ? kShadowNames[g->set.shadowQuality] : "N/A");
        break;
    case SET_LAMPSHADOW: snprintf(out, n, "%s", g->set.lampShadows ? "ON" : "OFF"); break;
    case SET_GODRAYS:
        snprintf(out, n, "%s", !g->set.godRays ? "OFF"
                                  : (g->godRays.available ? "ON" : "N/A"));
        break;
    case SET_LIGHTS: snprintf(out, n, "%s", g->set.pointLights ? "ON" : "OFF"); break;
    case SET_FOG: snprintf(out, n, "%s", g->set.fog ? "ON" : "OFF"); break;
    case SET_FOGDENSITY:
        snprintf(out, n, "%s", kFogDensityNames[g->set.fogDensity]);
        break;
    case SET_FOV: snprintf(out, n, "%d", g->set.fov); break;
    case SET_EXPOSURE: snprintf(out, n, "%d%%", g->set.exposure); break;
    case SET_CONTRAST: snprintf(out, n, "%d%%", g->set.contrast); break;
    case SET_SATURATION: snprintf(out, n, "%d%%", g->set.saturation); break;
    case SET_CROSSHAIR:
        snprintf(out, n, "%s", kCrosshairNames[g->set.crosshair]);
        break;
    case SET_FPSCOUNTER: snprintf(out, n, "%s", g->set.showFps ? "ON" : "OFF"); break;
    case SET_VOLUME: snprintf(out, n, "%d%%", (int)(g->set.volume * 100)); break;
    case SET_SFXVOL: snprintf(out, n, "%d%%", (int)(g->set.sfxVolume * 100)); break;
    case SET_FOOTSTEP: snprintf(out, n, "%s", g->set.footstepSounds ? "ON" : "OFF"); break;
    case SET_WEAPONSOUND: snprintf(out, n, "%s", g->set.weaponSounds ? "ON" : "OFF"); break;
    case SET_HITSOUND: snprintf(out, n, "%s", g->set.hitSounds ? "ON" : "OFF"); break;
    case SET_ENEMYSOUND: snprintf(out, n, "%s", g->set.enemySounds ? "ON" : "OFF"); break;
    case SET_EXPLOSIONSOUND: snprintf(out, n, "%s", g->set.explosionSounds ? "ON" : "OFF"); break;
    case SET_PICKUPSOUND: snprintf(out, n, "%s", g->set.pickupSounds ? "ON" : "OFF"); break;
    case SET_SENS: snprintf(out, n, "%.4f", g->set.sens); break;
    case SET_ADSSENS: snprintf(out, n, "%d%%", g->set.adsSens); break;
    case SET_INVERTY: snprintf(out, n, "%s", g->set.invertY ? "ON" : "OFF"); break;
    case SET_ADSMODE: snprintf(out, n, "%s", kModeNames[g->set.adsMode]); break;
    case SET_SPRINTMODE: snprintf(out, n, "%s", kModeNames[g->set.sprintMode]); break;
    case SET_VIEWBOB: snprintf(out, n, "%s", g->set.viewBob ? "ON" : "OFF"); break;
    case SET_SWAY: snprintf(out, n, "%s", g->set.weaponSway ? "ON" : "OFF"); break;
    case SET_SHAKE: snprintf(out, n, "%s", g->set.cameraShake ? "ON" : "OFF"); break;
    case SET_VIEWMODEL: snprintf(out, n, "%s", g->set.viewmodel ? "ON" : "OFF"); break;
    case SET_HITMARKER: snprintf(out, n, "%s", g->set.hitMarkers ? "ON" : "OFF"); break;
    case SET_DMGNUM: snprintf(out, n, "%s", g->set.damageNumbers ? "ON" : "OFF"); break;
    case SET_DMGIND: snprintf(out, n, "%s", g->set.damageIndicators ? "ON" : "OFF"); break;
    case SET_BANNER: snprintf(out, n, "%s", g->set.headshotBanner ? "ON" : "OFF"); break;
    case SET_VIGNETTE: snprintf(out, n, "%s", g->set.vignette ? "ON" : "OFF"); break;
    case SET_FLASH: snprintf(out, n, "%s", g->set.screenFlash ? "ON" : "OFF"); break;
    case SET_KILLFEED: snprintf(out, n, "%s", g->set.killFeed ? "ON" : "OFF"); break;
    case SET_WORLD: {
        if (hostOnly) { snprintf(out, n, "HOST"); break; }
        int wm = (int)g->nextWorldMode;
        if (wm < 0 || wm >= WORLD_MODE_COUNT) wm = 0;
        bool pending = (WorldMode)wm != g->world.mode;
        snprintf(out, n, "%s%s", kWorldNames[wm], pending ? " (PENDING)" : "");
        break;
    }
    case SET_BOTCOUNT:
        snprintf(out, n, "%s", hostOnly ? "HOST" : TextFormat("%d", g->set.botCount));
        break;
    case SET_AI:
        snprintf(out, n, "%s", hostOnly ? "HOST" : (g->set.aiEnabled ? "ON" : "OFF"));
        break;
    case SET_INFIGHT:
        snprintf(out, n, "%s", hostOnly ? "HOST" : (g->set.infighting ? "ON" : "OFF"));
        break;
    case SET_DAYNIGHT:
        snprintf(out, n, "%s", g->set.dayNight ? "ON" : "OFF");
        break;
    case SET_TIMEOFDAY: {
        char clk[16];
        DayNight_ClockString(&g->dayNight, clk, sizeof(clk));
        snprintf(out, n, "%s", clk);
        break;
    }
    case SET_DAYLENGTH: {
        int idx = 1;
        for (int i = 0; i < 4; i++) if (kDayLengths[i] == g->set.dayLength) idx = i;
        snprintf(out, n, "%s", kDayLengthNames[idx]);
        break;
    }
    default: break;
    }
}

void UI_DrawPauseMenu(bool* paused, bool* shouldQuit, Game* g) {
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    static int page = SETTINGS_PAGE_VIDEO;
    static int sel[SETTINGS_PAGE_COUNT] = { 0, 0, 0, 0 };
    static bool cheatsOpen = false;
    static int newMapArm = 0;
    static float newMapArmTime = 0.0f;
    static uint32_t newMapSeed = 0;

    if (IsKeyPressed(KEY_C)) cheatsOpen = !cheatsOpen;
    if (cheatsOpen) {
        if (UI_DrawCheatPage(g)) cheatsOpen = false;
        return;
    }

    // clients cannot change AI authority: the host owns enemy spawning and
    // simulation, including the optional bots-fight-each-other mode
    bool hostOnly = g->net.active && g->net.mode == NET_CLIENT;

    // ---- panel and tabs ----
    float panelW = 920.0f, panelH = 546.0f;
    if (panelW > sw - 48.0f) panelW = sw - 48.0f;
    if (panelH > sh - 40.0f) panelH = sh - 40.0f;
    Rectangle panel = { (sw - panelW) / 2.0f, (sh - panelH) / 2.0f, panelW, panelH };
    Color accent = (Color){ 255, 196, 92, 255 };
    const float tabY = panel.y + 88.0f;
    const float tabGap = 6.0f;
    // Shrink the tabs on very narrow windows so all five always fit.
    const float tabW = fminf(96.0f,
        (panelW - 56.0f - (float)SETTINGS_PAGE_COUNT * tabGap) /
        (float)(SETTINGS_PAGE_COUNT + 1));
    const float tabH = 24.0f;
    const float leftX = panel.x + 28.0f;
    Rectangle tabs[SETTINGS_PAGE_COUNT + 1];
    for (int i = 0; i <= SETTINGS_PAGE_COUNT; i++) {
        tabs[i] = (Rectangle){ leftX + (float)i * (tabW + tabGap), tabY, tabW, tabH };
    }

    Vector2 mouse = GetMousePosition();
    bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    int tabHover = -1;
    for (int i = 0; i <= SETTINGS_PAGE_COUNT; i++)
        if (CheckCollisionPointRec(mouse, tabs[i])) tabHover = i;
    if (clicked && tabHover >= 0) {
        if (tabHover == SETTINGS_PAGE_COUNT) {
            cheatsOpen = true;
            UI_DrawCheatPage(g);
            return;
        }
        page = tabHover;
    }
    if (IsKeyPressed(KEY_TAB)) page = (page + 1) % SETTINGS_PAGE_COUNT;
    for (int i = 0; i < SETTINGS_PAGE_COUNT; i++)
        if (IsKeyPressed(KEY_ONE + i)) page = i;

    int n = kSettingsPageCounts[page];
    int perCol = (n + 1) / 2;
    int* msel = &sel[page];
    if (*msel >= n) *msel = 0;

    // The Video tab gained a 17th row (god rays), so its 9-row columns need a
    // slightly tighter pitch to leave the help/legend footer clear.
    const int rowH = (perCol > 8) ? 36 : 40;
    float colW = (panelW - 56.0f - 24.0f) / 2.0f;
    float rightX = leftX + colW + 24.0f;
    float rowsY = panel.y + 152.0f;

    Rectangle rows[20];
    for (int i = 0; i < n; i++) {
        int col = i / perCol, row = i % perCol;
        rows[i] = (Rectangle){
            col ? rightX : leftX,
            rowsY + (float)row * (float)rowH,
            colW,
            (float)rowH - 6.0f
        };
    }

    // ---- input ----
    int hoverRow = -1;
    for (int i = 0; i < n; i++)
        if (CheckCollisionPointRec(mouse, rows[i])) hoverRow = i;
    bool activate = IsKeyPressed(KEY_ENTER);
    int act = 0;
    bool actRepeat = false;
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) *msel = (*msel + n - 1) % n;
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) *msel = (*msel + 1) % n;
    if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) act = -1;
    else if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) act = +1;
    else if (IsKeyPressedRepeat(KEY_LEFT)) { act = -1; actRepeat = true; }
    else if (IsKeyPressedRepeat(KEY_RIGHT)) { act = +1; actRepeat = true; }
    if (hoverRow >= 0 && clicked) {
        *msel = hoverRow;
        if (SettingsIsButton(kSettingsPageItems[page][hoverRow])) activate = true;
        else {
            Rectangle r = rows[hoverRow];
            act = (mouse.x < r.x + r.width * 0.5f) ? -1 : +1;
        }
    }
    if (newMapArm && GetTime() - newMapArmTime > 3.0) newMapArm = 0;
    if (activate && kSettingsPageItems[page][*msel] != SET_NEWMAP) newMapArm = 0;

    // ---- apply ----
    int id = kSettingsPageItems[page][*msel];
    if (actRepeat && !SettingsIsSlider(id)) act = 0;
    bool changed = false;
    if (activate && id == SET_RESUME) {
        *paused = false;
        DisableCursor();
        SetMasterVolume(g->masterVol);
    } else if (activate && id == SET_QUIT) {
        *shouldQuit = true;
    } else if (activate && id == SET_NEWMAP) {
        if (!hostOnly) {
            if (!newMapArm) {
                newMapArm = 1;
                newMapArmTime = GetTime();
                newMapSeed = (uint32_t)GetRandomValue(1, 2147483647);
            } else {
                WorldMode mode = g->nextWorldMode;
                uint32_t seed = (mode == WORLD_CLASSIC) ? 0u : newMapSeed;
                Game_NewMap(g, mode, seed);
                newMapArm = 0;
                changed = true;
            }
        }
    } else if (activate && id == SET_COPYSEED) {
        if (g->world.mode == WORLD_CLASSIC || g->world.seed == 0) {
            TraceLog(LOG_INFO, "MAP SEED: classic layout has no seed");
            if (g->net.active) Net_Feed(&g->net, "CLASSIC MAP - NO SEED");
        } else {
            SetClipboardText(TextFormat("%u", g->world.seed));
            TraceLog(LOG_INFO, "MAP SEED %u copied to clipboard", g->world.seed);
            if (g->net.active) Net_Feed(&g->net, "MAP SEED COPIED");
        }
    } else if (act != 0 || (activate && !SettingsIsButton(id))) {
        if (activate) act = +1;
        switch (id) {
        case SET_RES:
            g->set.resIndex = (g->set.resIndex + act + kResCount) % kResCount;
            if (!IsWindowFullscreen())
                SetWindowSize(kResOptions[g->set.resIndex].w,
                              kResOptions[g->set.resIndex].h);
            changed = true;
            break;
        case SET_FULL:
            g->set.fullscreen = !g->set.fullscreen;
            if (g->set.fullscreen != IsWindowFullscreen()) ToggleFullscreen();
            if (!IsWindowFullscreen())
                SetWindowSize(kResOptions[g->set.resIndex].w,
                              kResOptions[g->set.resIndex].h);
            changed = true;
            break;
        case SET_VSYNC:
            g->set.vsync = !g->set.vsync;
            if (g->set.vsync) SetWindowState(FLAG_VSYNC_HINT);
            else ClearWindowState(FLAG_VSYNC_HINT);
            changed = true;
            break;
        case SET_FPSLIMIT: {
            int idx = (SettingsFpsIndex(g->set.fpsLimit) + act + 6) % 6;
            g->set.fpsLimit = kFpsLimits[idx];
            SetTargetFPS(g->set.fpsLimit);
            changed = true;
            break;
        }
        case SET_MSAA:
            g->set.msaa = !g->set.msaa;
            TraceLog(LOG_INFO, "MSAA: %s (applies on restart)",
                     g->set.msaa ? "4x" : "off");
            changed = true;
            break;
        case SET_SHADOW:
            g->set.shadowQuality = (g->set.shadowQuality + act + 4) % 4;
            Shadow_SetQuality(&g->shadow, g->set.shadowQuality);
            changed = true;
            break;
        case SET_LAMPSHADOW:
            g->set.lampShadows = !g->set.lampShadows;
            Game_ApplyRenderSettings(g);
            changed = true;
            break;
        case SET_GODRAYS:
            g->set.godRays = !g->set.godRays;
            TraceLog(LOG_INFO, "God rays: %s", g->set.godRays ? "on" : "off");
            changed = true;
            break;
        case SET_LIGHTS:
            g->set.pointLights = !g->set.pointLights;
            changed = true;
            break;
        case SET_FOG:
            g->set.fog = !g->set.fog;
            changed = true;
            break;
        case SET_FOGDENSITY:
            g->set.fogDensity = (g->set.fogDensity + act + 3) % 3;
            Game_ApplyRenderSettings(g);
            changed = true;
            break;
        case SET_FOV:
            g->set.fov = (int)ClampF((float)(g->set.fov + act * 2), 50.0f, 110.0f);
            changed = true;
            break;
        case SET_EXPOSURE:
            g->set.exposure = (int)ClampF((float)(g->set.exposure + act * 2), 80.0f, 120.0f);
            Game_ApplyRenderSettings(g);
            changed = true;
            break;
        case SET_CONTRAST:
            g->set.contrast = (int)ClampF((float)(g->set.contrast + act * 2), 80.0f, 120.0f);
            Game_ApplyRenderSettings(g);
            changed = true;
            break;
        case SET_SATURATION:
            g->set.saturation = (int)ClampF((float)(g->set.saturation + act * 2), 80.0f, 120.0f);
            Game_ApplyRenderSettings(g);
            changed = true;
            break;
        case SET_CROSSHAIR:
            g->set.crosshair = (g->set.crosshair + act + 4) % 4;
            changed = true;
            break;
        case SET_FPSCOUNTER:
            g->set.showFps = !g->set.showFps;
            changed = true;
            break;
        case SET_VOLUME:
            g->set.volume = ClampF(g->set.volume + act * 0.05f, 0.0f, 1.0f);
            g->masterVol = g->set.volume;
            SetMasterVolume(g->masterVol * (*paused ? 0.25f : 1.0f));
            changed = true;
            break;
        case SET_SFXVOL:
            g->set.sfxVolume = ClampF(g->set.sfxVolume + act * 0.05f, 0.0f, 1.0f);
            Game_ApplyAudioSettings(g);
            changed = true;
            break;
        case SET_FOOTSTEP:
            g->set.footstepSounds = !g->set.footstepSounds;
            Game_ApplyAudioSettings(g);
            changed = true;
            break;
        case SET_WEAPONSOUND:
            g->set.weaponSounds = !g->set.weaponSounds;
            Game_ApplyAudioSettings(g);
            changed = true;
            break;
        case SET_HITSOUND:
            g->set.hitSounds = !g->set.hitSounds;
            Game_ApplyAudioSettings(g);
            changed = true;
            break;
        case SET_ENEMYSOUND:
            g->set.enemySounds = !g->set.enemySounds;
            Game_ApplyAudioSettings(g);
            changed = true;
            break;
        case SET_EXPLOSIONSOUND:
            g->set.explosionSounds = !g->set.explosionSounds;
            Game_ApplyAudioSettings(g);
            changed = true;
            break;
        case SET_PICKUPSOUND:
            g->set.pickupSounds = !g->set.pickupSounds;
            Game_ApplyAudioSettings(g);
            changed = true;
            break;
        case SET_SENS:
            g->set.sens = ClampF(g->set.sens + act * 0.0002f, 0.0005f, 0.02f);
            g->sens = g->set.sens;
            changed = true;
            break;
        case SET_ADSSENS:
            g->set.adsSens = (int)ClampF((float)(g->set.adsSens + act * 5), 50.0f, 150.0f);
            changed = true;
            break;
        case SET_INVERTY:
            g->set.invertY = !g->set.invertY;
            changed = true;
            break;
        case SET_ADSMODE:
            g->set.adsMode = (g->set.adsMode + act + 2) % 2;
            if (g->set.adsMode == 0) g->adsToggleOn = false;
            changed = true;
            break;
        case SET_SPRINTMODE:
            g->set.sprintMode = (g->set.sprintMode + act + 2) % 2;
            g->sprintToggleOn = false;
            changed = true;
            break;
        case SET_VIEWBOB:
            g->set.viewBob = !g->set.viewBob;
            changed = true;
            break;
        case SET_SWAY:
            g->set.weaponSway = !g->set.weaponSway;
            if (!g->set.weaponSway) g->sway = (Vector2){ 0, 0 };
            changed = true;
            break;
        case SET_SHAKE:
            g->set.cameraShake = !g->set.cameraShake;
            if (!g->set.cameraShake) g->trauma = 0;
            changed = true;
            break;
        case SET_VIEWMODEL:
            g->set.viewmodel = !g->set.viewmodel;
            changed = true;
            break;
        case SET_HITMARKER:
            g->set.hitMarkers = !g->set.hitMarkers;
            changed = true;
            break;
        case SET_DMGNUM:
            g->set.damageNumbers = !g->set.damageNumbers;
            changed = true;
            break;
        case SET_DMGIND:
            g->set.damageIndicators = !g->set.damageIndicators;
            changed = true;
            break;
        case SET_BANNER:
            g->set.headshotBanner = !g->set.headshotBanner;
            changed = true;
            break;
        case SET_VIGNETTE:
            g->set.vignette = !g->set.vignette;
            changed = true;
            break;
        case SET_FLASH:
            g->set.screenFlash = !g->set.screenFlash;
            changed = true;
            break;
        case SET_KILLFEED:
            g->set.killFeed = !g->set.killFeed;
            changed = true;
            break;
        case SET_DAYNIGHT:
            g->set.dayNight = !g->set.dayNight;
            g->dayNight.cycle = g->set.dayNight;
            changed = true;
            break;
        case SET_TIMEOFDAY:
            g->set.timeOfDay = (g->set.timeOfDay + act + 24) % 24;
            g->dayNight.hours = (float)g->set.timeOfDay;
            changed = true;
            break;
        case SET_DAYLENGTH: {
            int idx = 1;
            for (int i = 0; i < 4; i++) if (kDayLengths[i] == g->set.dayLength) idx = i;
            idx = (idx + act + 4) % 4;
            g->set.dayLength = kDayLengths[idx];
            g->dayNight.daySeconds = (float)g->set.dayLength;
            changed = true;
            break;
        }
        case SET_WORLD:
            if (!hostOnly) {
                g->nextWorldMode = (WorldMode)(((int)g->nextWorldMode + act +
                                                WORLD_MODE_COUNT) % WORLD_MODE_COUNT);
                newMapArm = 0;
                // The active mode/seed stay in nga.cfg until NEW MAP actually
                // builds the selection, so a restart without regenerating
                // restores the city that is currently on screen.
            }
            break;
        case SET_BOTCOUNT:
            if (!hostOnly) {
                int count = g->set.botCount + act;
                if (count < 2) count = MAX_ENEMIES;
                if (count > MAX_ENEMIES) count = 2;
                Game_SetBotCount(g, count);
                changed = true;
            }
            break;
        case SET_AI:
            if (!hostOnly) {
                Game_SetAIActive(g, !g->set.aiEnabled);
                changed = true;
            }
            break;
        case SET_INFIGHT:
            if (!hostOnly) {
                g->set.infighting = !g->set.infighting;
                TraceLog(LOG_INFO, "AI infighting: %s",
                         g->set.infighting ? "on" : "off");
                changed = true;
            }
            break;
        default:
            break;
        }
    }
    if (changed) Settings_Save(&g->set, "nga.cfg");

    // ---- frame and header ----
    DrawRectangleRounded(panel, 0.035f, 12, (Color){ 21, 24, 30, 250 });
    DrawRectangleRoundedLinesEx(panel, 0.035f, 12, 2.0f, (Color){ 84, 90, 104, 255 });
    DrawRectangle((int)panel.x + 28, (int)panel.y, (int)panelW - 56, 3, accent);

    const char* overline = g->net.active
        ? "NGA-STRIKE  //  FIELD MANUAL  //  LIVE"
        : "NGA-STRIKE  //  FIELD MANUAL";
    DrawText(overline, (int)panel.x + 28, (int)panel.y + 18, 12,
             (Color){ 158, 166, 180, 235 });
    DrawText("SETTINGS", (int)panel.x + 28, (int)panel.y + 32, 40, RAYWHITE);
    if (g->net.active) {
        int bx = (int)panel.x + 28 + MeasureText("SETTINGS", 40) + 14;
        DrawRectangleRounded((Rectangle){ (float)bx, panel.y + 44, 48, 20 }, 0.3f, 8, accent);
        DrawText("LIVE", bx + 9, (int)panel.y + 48, 12, (Color){ 28, 24, 14, 255 });
    }

    const char* perf = TextFormat("FPS %d   %.1f MS", GetFPS(), GetFrameTime() * 1000.0f);
    DrawText(perf, (int)(panel.x + panelW - 28 - MeasureText(perf, 13)),
             (int)panel.y + 20, 13, (Color){ 158, 170, 186, 220 });
    char mapLine[96];
    if (g->world.mode == WORLD_CLASSIC) {
        snprintf(mapLine, sizeof(mapLine), "MAP  CLASSIC  //  %d BOXES", g->world.boxCount);
    } else {
        const char* mn = g->world.mode == WORLD_RANDOM ? "RANDOM 100" : "RANDOM 256";
        snprintf(mapLine, sizeof(mapLine), "MAP  %s  //  SEED %u", mn, g->world.seed);
    }
    DrawText(mapLine, (int)(panel.x + panelW - 28 - MeasureText(mapLine, 12)),
             (int)panel.y + 42, 12, (Color){ 160, 170, 186, 210 });

    // ---- page tabs ----
    for (int i = 0; i <= SETTINGS_PAGE_COUNT; i++) {
        bool active = (i == page);
        bool hover = (i == tabHover);
        const char* name = (i < SETTINGS_PAGE_COUNT) ? kSettingsPageNames[i] : "CHEATS >";
        Color bg = active ? (Color){ 74, 62, 36, 255 }
                 : hover ? (Color){ 46, 50, 60, 255 }
                         : (Color){ 31, 34, 41, 240 };
        Color fg = active ? (Color){ 255, 220, 150, 255 }
                 : hover ? (Color){ 226, 230, 238, 255 }
                         : (Color){ 170, 178, 192, 235 };
        DrawRectangleRounded(tabs[i], 0.30f, 8, bg);
        DrawRectangleRoundedLinesEx(tabs[i], 0.30f, 8, active ? 1.6f : 1.1f,
                                    active ? accent : (Color){ 78, 84, 96, 220 });
        DrawText(name, (int)(tabs[i].x + (tabs[i].width - MeasureText(name, 12)) / 2),
                 (int)tabs[i].y + 6, 12, fg);
    }

    DrawRectangle((int)panel.x + 28, (int)panel.y + 120, (int)panelW - 56, 1,
                  (Color){ 68, 74, 86, 255 });
    DrawRectangle((int)panel.x + 28, (int)panel.y + 120, 64, 2, accent);
    DrawText("01  //  PRIMARY", (int)leftX, (int)panel.y + 132, 13, accent);
    DrawText("02  //  SECONDARY", (int)rightX, (int)panel.y + 132, 13, accent);

    // ---- draw rows ----
    for (int i = 0; i < n; i++) {
        Rectangle r = rows[i];
        int rowId = kSettingsPageItems[page][i];
        bool selRow = (i == *msel);
        bool hover = (i == hoverRow);
        bool isButton = SettingsIsButton(rowId);
        Color bg = hover ? (Color){ 38, 42, 52, 245 } : (Color){ 30, 33, 40, 238 };
        if (selRow) bg = (Color){ 52, 58, 70, 255 };
        if (isButton) {
            if (rowId == SET_QUIT)
                bg = selRow ? (Color){ 156, 52, 46, 255 } : (Color){ 82, 32, 30, 255 };
            else if (rowId == SET_NEWMAP)
                bg = hostOnly ? (Color){ 45, 46, 52, 200 }
                   : newMapArm ? (Color){ 168, 120, 35, 255 }
                                : (selRow ? (Color){ 112, 86, 38, 255 }
                                          : (Color){ 64, 52, 32, 255 });
            else if (rowId == SET_COPYSEED)
                bg = selRow ? (Color){ 44, 76, 104, 255 } : (Color){ 32, 52, 70, 255 };
            else
                bg = selRow ? (Color){ 44, 92, 62, 255 } : (Color){ 32, 66, 46, 255 };
        }
        DrawRectangleRounded(r, 0.22f, 8, bg);
        DrawRectangleRoundedLinesEx(r, 0.22f, 8, selRow ? 1.8f : 1.2f,
                                    selRow ? accent
                                           : (hover ? (Color){ 104, 110, 124, 230 }
                                                    : (Color){ 58, 63, 74, 220 }));
        if (selRow)
            DrawRectangle((int)r.x + 6, (int)r.y + 9, 3, (int)r.height - 18, accent);

        if (isButton) {
            const char* bl = SettingsLabel(rowId);
            char dyn[64];
            Color bc = RAYWHITE;
            if (rowId == SET_NEWMAP) {
                if (hostOnly) { bl = "NEW MAP - HOST ONLY"; bc = (Color){ 150, 152, 160, 230 }; }
                else if (newMapArm) { bl = "CONFIRM NEW MAP - PRESS AGAIN"; bc = (Color){ 255, 232, 150, 255 }; }
            } else if (rowId == SET_COPYSEED) {
                if (g->world.mode == WORLD_CLASSIC || g->world.seed == 0)
                    snprintf(dyn, sizeof(dyn), "COPY MAP SEED - CLASSIC");
                else
                    snprintf(dyn, sizeof(dyn), "COPY MAP SEED - %u", g->world.seed);
                bl = dyn;
            } else if (rowId == SET_QUIT) {
                bc = (Color){ 255, 208, 202, 255 };
            } else if (rowId == SET_RESUME) {
                bc = (Color){ 208, 255, 216, 255 };
            }
            DrawText(bl, (int)(r.x + (r.width - MeasureText(bl, 20)) / 2),
                     (int)(r.y + (r.height - 20) / 2), 20, bc);
            continue;
        }

        char val[64];
        SettingsValue(g, rowId, hostOnly, val, sizeof(val));
        int labelY = (int)(r.y + (r.height - 18) / 2);
        DrawText(SettingsLabel(rowId), (int)r.x + 16, labelY, 18,
                 (Color){ 215, 218, 226, 255 });
        int vw = MeasureText(val, 18);
        int valueRight = (int)(r.x + r.width - 96);
        DrawText(val, valueRight - vw, labelY, 18,
                 selRow ? (Color){ 255, 209, 132, 255 } : (Color){ 235, 238, 245, 255 });
        Color arrow = selRow ? (Color){ 255, 209, 132, 255 } : (Color){ 125, 131, 145, 220 };
        DrawText("<", (int)(r.x + r.width - 84), labelY, 18, arrow);
        DrawText(">", (int)(r.x + r.width - 26), labelY, 18, arrow);
    }

    // ---- footer: contextual help + key legend ----
    const char* help = SettingsHelp(kSettingsPageItems[page][*msel]);
    DrawText(help, (int)leftX, (int)(panel.y + panelH - 54), 13,
             (Color){ 196, 204, 218, 235 });
    DrawText("TAB / 1-4 PAGE   UP/DOWN SELECT   LEFT/RIGHT CHANGE   ENTER ACTIVATE   C CHEATS   ESC RESUME",
             (int)leftX, (int)(panel.y + panelH - 27), 13,
             (Color){ 168, 175, 188, 225 });
    const char* state = g->net.active ? "WORLD LIVE" : "PAUSED";
    DrawText(state, (int)(panel.x + panelW - 28 - MeasureText(state, 12)),
             (int)(panel.y + panelH - 26), 12,
             g->net.active ? accent : (Color){ 150, 220, 160, 235 });
}

void UI_DrawHeadshotBanner(float timer, int streak, int totalHeadshots) {
    if (timer <= 0) return;
    int sw = GetScreenWidth();
    float a = ClampF(timer / 1.4f, 0, 1);
    unsigned char alpha = (unsigned char)(255 * a);
    const char* txt = "HEADSHOT!";
    int size = 46;
    int tw = MeasureText(txt, size);
    int cx = sw / 2 - tw / 2;
    int cy = 120;
    // glow backdrop
    DrawRectangle(cx - 24, cy - 10, tw + 48, 64, (Color){ 0, 0, 0, (unsigned char)(120 * a) });
    DrawRectangleLines(cx - 24, cy - 10, tw + 48, 64, (Color){ 255, 215, 70, alpha });
    DrawText(txt, cx + 2, cy + 2, size, (Color){ 0, 0, 0, alpha });
    DrawText(txt, cx, cy, size, (Color){ 255, 215, 70, alpha });
    if (streak >= 2) {
        const char* st = TextFormat("x%d STREAK", streak);
        int s2 = 22;
        int sw2 = MeasureText(st, s2);
        DrawText(st, sw / 2 - sw2 / 2 + 1, cy + 51 + 1, s2, (Color){ 0, 0, 0, alpha });
        DrawText(st, sw / 2 - sw2 / 2, cy + 51, s2, (Color){ 255, 140, 60, alpha });
    }
    const char* tot = TextFormat("HEADSHOTS: %d", totalHeadshots);
    int s3 = 16;
    DrawText(tot, sw / 2 - MeasureText(tot, s3) / 2, cy + 78, s3, (Color){ 220, 220, 220, alpha });
}

// LAN multiplayer overlay: status line, scoreboard, kill feed, name tags and
// the respawn overlay. No-op in single-player (net->active == false).
void UI_DrawNetHud(const NetState* net, Camera3D cam, float gameTime, int myKills,
                   bool killFeed) {
    if (!net->active) return;
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    (void)gameTime;

    // ---- status line (top center) ----
    const char* status = NULL;
    Color statusCol = (Color){ 220, 220, 220, 230 };
    if (net->mode == NET_HOST) {
        if (!Net_HasPeers(net)) {
            static char buf[64];
            snprintf(buf, sizeof(buf), "HOSTING - WAITING FOR PLAYERS (UDP %d)", net->port);
            status = buf;
            statusCol = (Color){ 150, 220, 150, 230 };
        }
    } else {
        if (net->serverFull) { status = "SERVER FULL"; statusCol = (Color){ 255, 140, 120, 230 }; }
        else if (!net->connected) status = "CONNECTING TO HOST...";
        else if (net->hostLost) { status = "HOST CONNECTION LOST"; statusCol = (Color){ 255, 140, 120, 230 }; }
    }
    if (status) {
        int tw = MeasureText(status, 18);
        DrawRectangle(sw / 2 - tw / 2 - 10, 10, tw + 20, 26, (Color){ 0, 0, 0, 120 });
        DrawText(status, sw / 2 - tw / 2, 14, 18, statusCol);
    }

    // ---- scoreboard (top right, under the frame time) ----
    int y = 54;
    DrawRectangle(sw - 230, y - 6, 210, 26 + 26 * (NET_MAX_PLAYERS - 1), (Color){ 0, 0, 0, 110 });
    Color selfCol = Net_PlayerColor(net->myId > 0 ? net->myId : 1);
    DrawRectangle(sw - 224, y, 12, 12, selfCol);
    DrawText(TextFormat("%s  K:%d", net->myName, myKills), sw - 206, y - 2, 18,
             net->localDead ? (Color){ 160, 160, 160, 230 } : RAYWHITE);
    int row = 1;
    for (int i = 0; i < NET_MAX_PLAYERS; i++) {
        const NetPeer* p = &net->peers[i];
        if (!p->used || p->id == net->myId) continue;
        int yy = y + 24 * row;
        DrawRectangle(sw - 224, yy, 12, 12, Net_PlayerColor(p->id));
        bool alive = (p->flags & NETF_ALIVE) != 0;
        Color c = alive ? (Color){ 215, 218, 226, 230 } : (Color){ 150, 120, 120, 200 };
        DrawText(TextFormat("%s  K:%d%s", p->name[0] ? p->name : "PLAYER", p->kills,
                            alive ? "" : "  [DEAD]"), sw - 206, yy - 2, 18, c);
        row++;
    }

    // ---- kill feed (right, below the scoreboard) ----
    int fy = y + 26 * NET_MAX_PLAYERS + 14;
    for (int i = 0; killFeed && i < NET_FEED_LINES; i++) {
        const NetFeedLine* f = &net->feed[i];
        if (f->timer <= 0 || !f->text[0]) continue;
        float a = ClampF(f->timer / 1.2f, 0.0f, 1.0f);
        unsigned char al = (unsigned char)(a * 235);
        int tw = MeasureText(f->text, 18);
        DrawRectangle(sw - 30 - tw - 8, fy, tw + 16, 24, (Color){ 0, 0, 0, (unsigned char)(110 * a) });
        DrawText(f->text, sw - 30 - tw, fy + 3, 18, (Color){ 255, 235, 200, al });
        fy += 26;
    }

    // ---- name tags over remote players ----
    if (!net->localDead) {
        for (int i = 0; i < NET_MAX_PLAYERS; i++) {
            const NetPeer* p = &net->peers[i];
            if (!p->used || p->id == net->myId) continue;
            if (!(p->flags & NETF_ALIVE)) continue;
            Vector3 head = { p->pos.x, p->pos.y + 2.1f, p->pos.z };
            float dist = Vector3Distance(head, cam.position);
            if (dist > 55.0f) continue;
            bool vis = false;
            Vector2 s = WorldToScreen(head, cam, &vis);
            if (!vis || s.x < -40 || s.x > sw + 40 || s.y < -20 || s.y > sh + 20) continue;
            unsigned char al = (unsigned char)(ClampF(1.4f - dist / 55.0f, 0.25f, 1.0f) * 220);
            const char* nm = p->name[0] ? p->name : "PLAYER";
            int tw = MeasureText(nm, 16);
            DrawRectangle((int)s.x - tw / 2 - 6, (int)s.y - 20, tw + 12, 22, (Color){ 0, 0, 0, (unsigned char)(al * 0.55f) });
            Color col = Net_PlayerColor(p->id);
            col.a = al;
            DrawText(nm, (int)s.x - tw / 2, (int)s.y - 17, 16, col);
        }
    }

    // ---- respawn overlay ----
    if (net->localDead) {
        DrawRectangle(0, 0, sw, sh, (Color){ 40, 0, 0, 130 });
        const char* t1 = "YOU DIED";
        const char* t2 = TextFormat("RESPAWNING IN %.1f", ClampF(net->respawnTimer, 0, 99));
        DrawText(t1, sw / 2 - MeasureText(t1, 54) / 2, sh / 2 - 70, 54, (Color){ 255, 80, 60, 240 });
        DrawText(t2, sw / 2 - MeasureText(t2, 28) / 2, sh / 2 + 4, 28, (Color){ 235, 225, 220, 230 });
    }
}
