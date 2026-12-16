#ifndef UI_H
#define UI_H

#include "common.h"
#include "game/game.h"

void UI_DrawHUD(const Player* player, const Weapon* w, const Weapon* weapons,
                int curWeapon, bool reloading, float reloadT, bool reloadEmpty,
                int kills, int score, float gameTime, float adsBlend, bool mp,
                const char* worldName, bool showFps);
void UI_DrawNetHud(const NetState* net, Camera3D cam, float gameTime, int myKills,
                   bool killFeed);
void UI_DrawCrosshair(float gap, bool ads, bool scoped, int style);
void UI_DrawPauseMenu(bool* paused, bool* shouldQuit, Game* g);
void UI_DrawDamageVignette(float flash, float lowHp, bool lowHpEnabled);
void UI_DrawHeadshotBanner(float timer, int streak, int totalHeadshots);

#endif
