#ifndef WEAPON_H
#define WEAPON_H

#include "common.h"

void Weapon_Init(Weapon* weapons, int count);
// reloadBlend: 0..1 staged reload animation clock
// emptyReload: true when the magazine was empty (adds slide/bolt cycling)
// adsBlend: 0..1 aim-down-sights blend
// time: animation clock for idle micro-motion
// sprintBlend: 0..1 low-ready carry pose (weapon pulled down while running)
// moveRoll: viewmodel roll in degrees from strafing (negated by ADS outside)
// shotAge: seconds since the last shot (large when idle) -> per-shot cycling
// switchT: 0..1 weapon raise animation (1 = just switched)
// slideBlend: 0..1 combat-slide pose (gun canted low while the camera dips)
void Weapon_DrawViewmodel(int index, Vector3 off, float muzzleTimer, float reloadT,
                          bool emptyReload, float adsBlend, float time,
                          float sprintBlend, float moveRoll, float shotAge,
                          float switchT, float slideBlend);
void Weapon_DrawScopeOverlay(void);
void Weapon_DrawHitMarker(float timer, int type);
// reload staging: true once when the animation clock crosses the mag seat /
// the start of the empty-reload charging cycle
bool Weapon_ReloadSeatCrossed(float prevT, float newT, bool empty);
bool Weapon_ReloadChargeCrossed(float prevT, float newT);
// seat and charge beats in 0..1 reload-clock space (for HUD staging)
float Weapon_ReloadSeatTime(bool empty);
float Weapon_ReloadChargeTime(bool empty);
// empty reload takes longer (extra charge)
float Weapon_ReloadTime(const Weapon* w, bool empty);

#endif // WEAPON_H
