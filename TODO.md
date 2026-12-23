# Nga-Strike Improvement Plan

## Phase 1: Critical Fixes (Immediate) ✅ DONE
- [x] Fix hardcoded absolute sound paths → relative paths with error handling
- [x] Add `SetRandomSeed(time(NULL))` for proper randomness
- [x] Fix AKR sound loading (shot_akr.mp3 not shot.mp3)
- [x] Fix pickup sound (use proper pickup sfx, not jump)
- [x] Rename executable & window title (non-offensive)
- [x] Remove dead weapon switch code (lines 1229-1230)
- [x] Add delta-time safety clamp for physics stability

## Phase 2: Gameplay Logic Fixes ✅ DONE
- [x] Fix enemy accuracy formula (scale to 5% at max range)
- [x] Fix headshot detection (proper head hitbox)
- [x] Fix enemy corner-sticking movement (combined X/Z collision)
- [x] Fix ceiling collision (handle upward velocity)
- [x] Fix player death ammo reset (only current weapon)

## Phase 3: Resource Safety ✅ DONE
- [x] Add error checking for all LoadSound calls
- [x] Add SoundLoaded checks before PlaySound
- [x] Add LoadRenderTexture error check
- [x] Guard UnloadSound calls with validity checks

## Phase 4: Architecture - Split into Modules ✅ DONE
- [x] Create header files: player.h, enemy.h, weapon.h, pickup.h, audio.h, world.h, ui.h, common.h
- [x] Split main.c into: main.c, player.c, enemy.c, weapon.c, pickup.c, audio.c, world.c, ui.c
      (later grew: fx.c, damage_fx.c, shadows.c, settings.c, net.c)
- [x] Move structs to common.h
- [x] Create proper build.ninja with clean, debug/release configs

## Phase 5: Quality of Life ✅ DONE
- [x] Add config system (sensitivity, volume, FOV, resolution, shadows, lights, fog)
      — keybind remapping still not configurable (open item below)
- [x] Add settings menu
- [x] Add kill counter / score display
- [x] Add persistent config file (nga.cfg, INI-style, sanitized on load)
- [x] Improve sniper scope (actual zoom render + scope overlay)
- [x] Add footstep sound variation (random pitch, quieter while sprinting)

## Phase 6: Polish ✅ DONE
- [x] Add particle effects (sparks, blood, head blood, smoke, muzzle smoke,
      casings, pickup bursts, helmet pop, explosions, dust, dirt kicks)
- [x] Add weapon idle/inspect animations
- [x] Add enemy melee at close range (with wind-up telegraph)
- [x] Add bullet tracers / impact decals
- [x] Pause audio on pause menu (duck master volume while paused)

## Phase 7: LAN Multiplayer ✅ DONE
- [x] Host/join CLI: `--host [port]`, `--join IP[:port]`, `--name NAME`; no flags = unchanged SP
- [x] UDP star topology, host as world authority, up to 4 players, packed little-endian wire format
- [x] Host-authoritative enemy AI streamed to clients with interpolation and hit validation
- [x] PvP friendly fire with kill feed, scoreboard, name tags and per-player colors
- [x] Death/respawn flow (3 s timer, spawn shield, unoccupied spawn pick)
- [x] Pickups, barrels, damage and health synced across the star
- [x] Reconnect handling (host loss → stall detect → handshake reset → auto-rejoin;
      server-full retries instead of latching)

## Phase 8: Multiplayer & Gameplay Bug Audit ✅ DONE
- [x] Per-enemy target selection: host enemies fight the local player and every
      remote peer, not just one globally nearest player
- [x] Dropped peers no longer linger as ghosts (host relays synthetic BYE that
      passes clients' stale-seq check)
- [x] Client kill scoring matches the host exactly (elite +100, headshot 150 + 25×streak)
- [x] Client-side aim/windup telegraphs restored from snapshot edge flags
- [x] Pickup consume requests proximity-validated on the host
- [x] Melee shove mirrored client-side from the damage event
- [x] Remote walk-anim speed divisor fixed; respawn avoids occupied spawn points
- [x] LAN hardening: damage clamps + NaN/isfinite rejection, host address validation,
      bad `--join` warns and falls back to single-player
- [x] Cleanups: BARREL_RESPAWN_TIME constant, MP-aware HUD hint, dead code removal

## Phase 9: Internet Hosting (UPnP) ✅ DONE
- [x] `upnp.c/h` (miniupnpc): maps only the game's UDP port while hosting;
      2 h lease refreshed hourly; removed on clean exit; `--no-upnp` opt-out;
      CGNAT / double-NAT detection with a clear warning; logs a share-ready
      `--join` line with the router's public address
- [x] Packet source hardening: every peer-originated datagram must come from
      the address the peer joined from (checked before seq/liveness
      bookkeeping) — spoofed P_BYE can no longer kick a player, forged damage/
      kill/noise events are rejected, seq windows can't be poisoned and ghost
      peers can't be kept alive from elsewhere
- [x] P_NOISE finiteness check, enemy-hit zone range check, relay byte clamps
      (the host never forwards trailing bytes appended by a sender)
- [x] Verified: MP regression unchanged; spoof/fuzz suite (garbage, truncated,
      oversized, NaN, spoofed-from floods ~1000 datagrams) clean under
      ASan+UBSan with the host still joinable afterwards; mapping add/verify/
      remove exercised on a real router

## Phase 10: AI Toggle ✅ DONE
- [x] Pause-menu **AI ENEMIES** setting (persisted as `ai` in `nga.cfg`):
      off despawns every bot, clears corpses and stops all spawning; on brings
      them back on staggered respawn timers
- [x] `--no-ai` launch flag for hosts/clients (pure PvP / empty arena); host is
      the AI authority, clients mirror the snapshot stream

## Phase 11: Live Multiplayer Menu ✅ DONE
- [x] `Esc` opens the settings overlay in host/client sessions without pausing:
      the net pump, host AI simulation and snapshots keep running; local
      movement/look/fire/reload/weapon-switch input is suppressed while it is
      open, so the player stands idle (and vulnerable)
- [x] `AI ENEMIES` is host-only on clients (row shows `HOST`, changes ignored)
- [x] Fixed `sens`/`volume` never loading from `nga.cfg` (the integer-first
      `sscanf` swallowed decimal values); full settings round-trip tested

## Phase 12: Bot Infighting ✅ DONE
- [x] Added the persisted **BOTS FIGHT EACH OTHER** setting (`infighting` in
      `nga.cfg`), default off so existing matches behave exactly as before
- [x] Host/single-player authority: the host AI adds one target stub per living
      bot, skips the shooter's own stub, and converts stub health loss into real
      `Enemy_ApplyDamage` after the AI update; clients see health/death/respawn
      through existing enemy snapshots (no protocol change)
- [x] Added blood, death sound, blood decal and a log line on bot-on-bot kills;
      bot kills award no player score or kill-feed credit
- [x] Clients show `HOST` for this row and cannot change it, matching the existing
      AI row; the host can toggle it live
- [x] Verified: 75 s single-player run with 246 bot-vs-bot damage events and
      7 bot kills; a host/client smoke test logged 5 host infighting kills
      with no timeouts; OFF run produced zero infighting logs; settings
      round-trip and client `HOST` guard both passed

## Phase 13: Deterministic City Maps, AI Weapons & Rendering ✅ DONE
- [x] Preserved `CLASSIC` as the default and added `RANDOM 100` / `RANDOM 256`
      modes (`world` 1/2 in `nga.cfg`); changing `WORLD (NEXT MAP)` only affects
      the next regeneration
- [x] Replaced scatter layout with a seeded road grid: 3×3 or 4×4 site grids,
      sidewalk pads, curbs, lane dashes, perimeter ring, street furniture, lamps,
      barrels and reachable pickups
- [x] Added eight site builders: compound, warehouse, container yard, ruin,
      checkpoint, plaza, market and construction; compact fallback only if a
      site cannot be placed
- [x] Reserved spawn/gate/loot/prop areas, checked site self-overlap, and kept a
      flood-fill connectivity check with bounded retries and a safe open fallback
- [x] Fixed the unreachable central container-yard loot and the site builders
      that were silently never placed: compound roof/body and market
      canopy/stall boxes were touching by floating-point epsilon, and several
      fixed-size props collided on the 100-map (guardhouse/crates, warehouse
      lean-to, checkpoint sandbag, plaza benches). All eight kinds now appear in
      both 120-seed sweeps (100 and 256)
- [x] Added host-owned world mode/seed/epoch sync in welcome and snapshots;
      `NEW MAP` requires a second press, is host/single-player only, resets the
      round and moves late joiners/reconnects onto the live world
- [x] Gave bots three distinct guns (rifle 25 m, SMG 17 m, marksman sniper 52 m)
      with separate damage, accuracy, cadence, burst and sound profiles; added
      visible magazine reloads, marksman lane-holding, obstacle steering and
      no sniper suppression fire
- [x] Added enemy frustum/distance culling and a simple distant model; health
      bars only draw within 42 m; random-map sun shadow casters use raw collision
      boxes while Classic keeps full shadow casting
- [x] Verified: 120 seeds per random mode with zero reachability failures and no
      fallback; all eight site kinds used; runtime single-player remap, live
      host/client remap (`seed 1502055072`, epoch 2), late join and reconnect
      all matched; visual reload/LOD checks passed
- [x] Performance spot check on the development machine (1280×720, HIGH
      shadows, Intel UHD): 256 map ~170 AI / ~170 no-AI FPS, 100 map ~144 AI
      FPS, Classic ~82 FPS; close-range combat ~136–154 FPS

## Phase 14: Layout Verification, Bot Unstuck Navigation & Seed Sharing ✅ DONE
- [x] Added a 64-bit FNV-1a `World_LayoutHash` over collision geometry, spawns,
      barrels, pickups/types, lamps, site kinds and city metadata; log it on
      every generation, `NEW MAP` and remote-map apply
- [x] Host sends `worldHash` in welcome and snapshots; clients compare after
      rebuilding and log/feed `MAP HASH MISMATCH` on divergence, including
      hash-only changes with an unchanged epoch
- [x] Added a 128×128 static walkability grid, 8-way A* with no corner cutting,
      nearest-open snapping and line-of-sight waypoint smoothing
- [x] Bots log `AI STUCK` after 1.25 s of blocked local steering, request a
      path, follow it while they have no firing solution, repath after 1.2 s and
      drop it on combat/cover/death
- [x] Fixed pending world selection: `WORLD (NEXT MAP)` stages
      `Game.nextWorldMode`; only `NEW MAP` changes the active map and saves
      `nga.cfg`. Quitting with a pending selection restores the previous map
- [x] Added **`COPY MAP SEED`** (clipboard) and `--world` / `--seed` startup
      overrides with aliases, range validation and Classic/seed handling
- [x] Moved the 120-seed city/content harness, site sweep, settings checks and
      bot stuck/nav regression into `tests/`; `ninja check` builds and runs all
      four binaries
- [x] Verified: all tests pass, `test_world`/`test_enemy_nav` clean under
      ASan+UBSan; pending selection discard/restart; copied seed
      `1600455712` reproduced hash `6023b67dacd06ba7`; host/client and late
      join/reconnect all matched live remap hash `9d27a1377438f022`; no
      `NEW MAP` or config write occurred before confirmation

## Phase 15: Native MuJoCo Physics, Shootable Ragdolls & Projectiles ✅ DONE
- [x] Optional MuJoCo 4.0.1 runtime via `tools/fetch_mujoco.sh`; default
      `nga_strike` still builds with no external physics dependency
- [x] Live local-player capsule physics (`physworld.c`): slide joints, gravity,
      map-box collision, map-limit clamp, jump, grounded ray, teleport sync,
      and a 0.55 m step assist for curbs/crates
- [x] Ignore the first/warp-sized mouse delta so the camera no longer snaps on
      launch or focus regain
- [x] Cosmetic 8-slot ragdoll world (`ragdoll.c`) with hinge limits/damping;
      `Ragdoll_Raycast` + `Ragdoll_ApplyImpulse` let bullets shove corpses
- [x] Fixed ragdoll capsule draw thickness and matched the raycast transform to
      `Ragdoll_Draw`
- [x] 64-projectile pool replaces hitscan: per-weapon muzzle velocity, reduced
      gravity, swept collisions vs walls/ground/enemies/peers/barrels/corpses,
      muzzle-to-impact tracers and impact decals
- [x] Damage/net ownership unchanged: impacts still resolve through the existing
      `Net_SendDamageTo` / `Net_SendEnemyHit` / barrel-hit paths
- [x] Added `test_physworld`, `test_projectiles` (stub + MuJoCo) and extended
      `test_ragdoll`; `ninja check` and `ninja check-mj` pass
- [x] Added `F12` screenshot capture (one `nga_shot_NNN.png` per press)
- [x] Verified both builds launch; `nga_strike_mj` logs the live model with 92
      Classic boxes and runs without physics errors

## Rich Tabbed Settings ✅ DONE (2026-12-16, `a254cf6` + `048894d`)
- [x] Split the pause menu into VIDEO / AUDIO / GAMEPLAY / MATCH pages plus the
      existing solo CHEATS page, with per-page selection, contextual help,
      keyboard/mouse navigation and live application
- [x] Persisted 33 new options in `nga.cfg`: FPS cap, configurable MSAA,
      lamp shadows, fog density, exposure/contrast/saturation, crosshair style,
      FPS counter, view/screen gates, HUD/feedback switches, SFX gain and
      per-category mutes, invert Y, ADS/sprint hold-or-toggle, ADS sensitivity
      and bot count
- [x] Routed every one-shot sound path through category gates and multiplied
      per-sound volumes by the SFX gain; added `Audio_PlayEnemyDie`
- [x] Added `Shadow_SetGrade` / `Shadow_SetLampShadows` and the `lampShadowOn`
      shader uniform; fog presets scale the map-size baseline; grade defaults
      still use the historical 1.03/1.08/1.06 constants
- [x] Added host/solo-authoritative `Game_SetBotCount` and
      `Enemy_SetActiveCount`; `Enemy_UpdateAll` now ticks only active slots and
      parked slots never respawn. A follow-up (`048894d`) keeps the live squad
      and its respawn timers intact when the cap is raised; only parked slots
      are trickled back in. `test_enemy_nav` covers the transitions
- [x] Fixed held-key auto-repeat flipping toggles multiple times (found when
      one AI-toggle hold logged on/off/on/off on the 2–5 FPS software-GL box):
      only continuous sliders repeat; the cheats page repeat path was fixed too
- [x] Extended `tests/test_settings` with the new defaults, full round-trip and
      out-of-range sanitising; `ninja check` / `ninja check-mj` pass
- [x] Verified live: crosshair/viewmodel/brightness/fog density/lamp shadows/
      bot count changes, dense-fog visual delta, real `nga.cfg` round-trip,
      single-player Esc pause/resume, and a two-instance host/join session with
      AI on, bot cap 6→2, client `HOST` locks and no peer timeouts

## Ray-traced Shadows v5 ✅ DONE (2026-12-16)
- [x] Replaced the v4 PCSS sun map and 12 baked lamp cube atlases with MC's
      per-pixel AABB visibility test: 2×128 RGBA32F blocker texture, sun rays
      with MC's 0.014 tangent jitter, one lamp ray per light, early-out on the
      first hit
- [x] `World_GatherShadowBlockers` emits nearby collision boxes plus Classic
      tree trunks/canopies and the antenna beacon, sorted nearest-first;
      dynamic blockers cover barrels, enemies, remote players, ragdolls and
      the local body
- [x] Quality caps: LOW 1 ray/16 blockers, HIGH 2 rays/64, ULTRA 2 rays/128;
      lamp owners are sun-only so a barrel cannot shadow its own lamp pool
- [x] Removed the caster-pass/bake APIs and dead helpers (`World_DrawCasters`,
      `World_DrawBoxes`, `Player_DrawShadowBody`, `Net_DrawCasterBoxes`) and
      added `TestShadowBlockers` coverage in `tests/test_world.c`
- [x] Verified `ninja`, `ninja nga_strike_debug`, `ninja nga_strike_mj`,
      `ninja check`, `ninja check-mj`; Xephyr screenshots show sun shadows,
      lamp pools and F6 shadows-off while lighting stays on
- [ ] Measure the real-GPU cost of ULTRA. Xephyr llvmpipe (no GPU) now runs
      1280×720 ULTRA at ~3–6 FPS / 207–318 ms after the BVH/draw-order pass
      (down from ~2 FPS / 502 ms), so the software number is still not a
      target. The BVH spatial index is in place; real-GPU timing and a
      low-end-GPU quality decision remain
- [ ] Lamp rays still share the camera's global blocker list. A per-lamp
      nearby set would cut shader work on large maps but needs a second
      blocker layout
- [x] Dynamic shadows split into pose-fitted silhouettes (2026-12-18): people
      upload 4 boxes (two legs, torso, head) and ragdolls upload 7 boxes
      (pelvis, chest, head, thighs, shins) from simulated poses; blocker pool
      raised to 208 leaves / 512 BVH nodes with a 96-slot actor reserve, and
      coverage added in `test_enemy_nav`, `test_projectiles` and `test_ragdoll`

## Shadow & World Performance Pass ✅ DONE (2026-12-16)
- [x] Replaced the shader's linear blocker loop with a per-frame SAH BVH in a
      2×256 RGBA32F texture; stackless traversal skips missed subtrees and
      leaves keep the exact original slab test
- [x] Combined both jittered sun rays into one `traceBoxes2` tree walk; LOW
      keeps the single-ray path and all quality caps still use the nearest
      16/64/128 blockers
- [x] Added conservative frustum culling for buildings/windows and city
      ground paint; props stay unculled because `DrawCylinderEx` inherits the
      previous normal and skipping one changes later cylinder shading
- [x] Ground-last draw order (no ray-traced shading under buildings), sky and
      sun split so the additive halo survives the opaque dome, preserved box
      layout order, and restored the `-X` normal before barrels/FX
- [x] A/B at four shadow/light settings differs only on 1 px reference edges
      with zero non-edge pixels >16; cull on/off matches at 11 of 16 Classic
      yaw/pitch views and 6 of 8 random100 views, and the rest differ only in
      the known llvmpipe horizon nondeterminism (repeat runs show the same
      band)
- [x] Software baseline improved from ~1 FPS to ~3–6 FPS at 1280×720 ULTRA
      (4.26× stable single-thread, 3.3–5.0× with four threads depending on
      host load)
- [ ] Real-GPU frame cost remains unmeasured; the software speedup is a
      regression guard, not a hardware target
- [ ] Per-lamp blocker sets are still a possible large-map win; the shared
      camera BVH is the current design

## Lighting & Shadow Pass ✅ DONE
- [x] Shadow volume follows the player across the whole playable map
      (`Shadow_SetWorldLimit`): 46 m half-extent on Classic/100, 58 m on 256;
      fixed missing sun shadows after walking past ±38 m
- [x] Slope-scaled sun bias, shadow-volume edge fade, contact AO, lamp Blinn
      specular, ground-hugging height fog, warm forward scattering, dithering
- [x] Sky dome shades a warm halo toward `sunDir`; sun disc and radial bloom
      anchored at `camPos + sunDir*300` so the visible sun matches the shadows
      on every map size (replaces hard concentric additive-sphere rings)
- [x] Moved the key light to south-west `(-90,70,90)` so the Classic spawn
      view is front-lit and cast shadows cross the street instead of falling
      behind the buildings
- [x] `F6` now disables only shadow sampling; sun/ambient/point lighting stays
      on. Startup log reports shadow availability, quality and map size
- [x] Verified `ninja`, `ninja nga_strike_mj`, `ninja check`, `ninja check-mj`;
      live Classic shadows-on/off screenshots show sidewalk, tree, barrel and
      building shadows while the lit shading survives shadows-off

## Weapon Viewmodel & Animation Pass ✅ DONE
- [x] Rebuilt pistol/AKR/sniper viewmodels from blocks into layered procedural
      models with slides, magazines, wooden furniture, gas systems, bolts,
      scopes, bipods and muzzle effects
- [x] Replaced single-cube hands with articulated palms, two-segment fingers,
      thumbs, bare wrists, cuffs and sleeves
- [x] Sight-line convention: rear notch/scope axis on local `(0,0)`; ADS anchors
      put that origin on the camera axis so the crosshair is the point of aim
- [x] Per-weapon hip/ADS anchors and grip-pivot animation: breathing, strafe
      roll, recoil, magazine-seat jolt, sprint carry and switch raise
- [x] Reload animation lifts the gun into view and shows magazine removal,
      insertion, slide/charging-handle rack and the sniper bolt hand
- [x] Fixed 62° viewmodel FOV; world ADS zoom no longer balloons the gun. AKR
      stock culled at full ADS; AKR/sniper buttpads slimmed; sprint swings the
      muzzle outboard so the gun reads in profile
- [x] Verified `ninja`, `ninja nga_strike_mj`, `ninja check`, `ninja check-mj`
      and live Xephyr F12 screenshots of hip, ADS, scoped, reload and sprint
      poses
- [ ] Minor polish: in AKR ADS the support forearm crosses the lower-left of
      the view because the handguard/hand sits directly behind the receiver;
      consider an ADS-only outward hand/forearm offset
- [ ] Pistol slide and AKR bolt kick are 75–100 ms, too short to catch reliably
      in the 4–5 FPS Xephyr screenshot session; reviewed in code, not captured

## Phase 16: Presentation Overhaul (planned)
- [x] Rework the Classic map layout: central signal tower, mirrored NW/SE
      hangars, mirrored NE/SW container yards, staggered lane cover, open spawn
      gates and updated nav/loot/spawn metadata
- [x] Random-city landmark/office pass: office blocks (kind 9) and stepped
      landmark monuments (kind 10, centre site on 100 and central roundabout on
      256), mid-rise fill buildings in 256 superblocks, seeded spawn rotation,
      sidewalk trees/planters, zebra crossings, richer window grids and ground
      floor doors
- [x] World-gen geometry fixes: office-block crates no longer buried in the
      building, self-contact tolerance for stacked site pieces, widened office
      forecourt so the nav grid can enter, rear office loot moved outside the
      footprint, and nav line-of-sight now samples the target endpoint
- [x] Staged player reload: separate tactical and empty timelines, old magazine
      pulled clear and dropped, fresh magazine carried from the belt, seated and
      slapped, then a slide/bolt/charging-handle cycle only on empty reloads;
      HUD stages show MAG OUT / MAG IN / SEATING / CHARGING
- [x] Rework the HUD and pause/settings menu layout: top-left match strip,
      segmented vitals with spawn-shield countdown, weapon-tab/ammo panel with
      staged reload, and a two-column SYSTEM/MATCH settings board with a live
      map/FPS header
- [x] Weapon viewmodel and first-person animation pass (see above)
- [x] GTA IV-style barrel explosion pass: CC0 60-frame flipbook fire/smoke
      hero, additive fire lobes and glow flash, buoyant sorted smoke, flat dust
      collar + ground shockwave, 3D tumbling debris, ember streaks, flickering
      white-to-orange blast light, screen-space flash, flat soot decal and a
      CC0 `explosion.mp3` with sample fallback; `assets/CREDITS.md` records
      provenance; `TestExplosionLifecycle` covers pool fill/expiry/bounds
- [ ] Remaining procedural animation, graphics and weapon polish
- [ ] Wire enemy capsules into live physics (model supports them; only local
      player slot 0 is active today)
- [ ] Replicate projectile visuals to remote peers (damage is already
      authoritative; remote clients only see the shot event/muzzle flash)
- [ ] Optional bullet penetration/ricochet and impact-normal effects

## Lighting Engine v4 & Cheat Menu ✅ DONE (superseded by v5)
- Historical note: the PCSS sun map and lamp cube atlases below were replaced
  by the ray-traced v5 pass in December 2026. The cheat menu remains current.
- [x] Rewrote `shadows.c`/`shadows.h` into a forward lit engine with a PCSS
      sun pass and up to 24 point lights; all 12 map lights (barrel lamps,
      street lamps, accent floods) get baked cube shadows in a 3×24 atlas plus
      a per-frame 3×24 actor atlas (player, enemies, remote players, loose
      barrels)
- [x] Fixed the cube-pass batch flush ordering: rlgl applies one modelview per
      flush, so faces/lights must flush before changing `matrix` **and**
      `lightPos`; previously every tile was baked with the next lamp's origin
- [x] Added `GetArrayLoc` so array uniforms also resolve via the GLSL-guaranteed
      `name[0]` spelling
- [x] Added GGX specular, hemisphere ambient, contact AO, height fog and filmic
      tonemapping; rebalanced sun/fill after live screenshots showed clipped
      ground and crushed shadowed facades
- [x] Cheat page (`C` in the pause menu): fly, one-hit kill, god mode, infinite
      ammo, super speed, no recoil, heal+refill, kill all, reset. Locked and
      auto-cleared in LAN sessions
- [x] Added `TestCheatState` and `TestOneHitKill` (helmet pop + lethal
      response, no-cheat absorption) to `tests/test_projectiles.c`
- [x] Verified live: single-player Esc pauses the timer, cheat page toggles all
      six modes and Reset clears them, fly ascends; host/client smoke test
      connects, cheat page shows `MULTIPLAYER - LOCKED`, world keeps running
      while paused and no peer timeouts appear in logs

## Repository Layout ✅ DONE
- [x] Moved all sources under `src/` by subsystem: `core/`, `game/`, `ai/`,
      `world/`, `net/`, `player/`, `physics/`, `render/`, `ui/`
- [x] Moved sounds to `assets/audio/`, the explosion atlas to
      `assets/images/`, and reference material to `docs/`
- [x] Updated includes and `build.ninja` for the new paths; all builds and
      both regression suites pass

## Phase 12: Hardware, Physics and Atmosphere ✅ DONE (2026-12-20)
- [x] Runtime CPU feature detection (`src/core/cpu.c`) with no dependency on a
      native build: baseline binary, per-function AVX-512/AVX2 targets
- [x] AVX-512 VNNI bot target scoring, AVX2 and scalar fallbacks, bit-exact
      cross-path tests and `NGA_FORCE_SCALAR`
- [x] MuJoCo free-body prop pool: destructible crates that bullets and blasts
      can shove, topple, park and respawn
- [x] Hazard crates that detonate and chain barrels/other crates
- [x] Day/night cycle with sun arc, moon light, palette-driven sky/fog/ambient,
      stars and night-boosted lamps; settings for cycle, hour and day length
- [x] Path-sampled contact AO ray in the lit shader (HIGH/ULTRA) — superseded
      by deterministic 2-ray contact AO in Phase 16
- [x] GPU-rasterised 2048² sun shadow map with 3x3 PCF; lamp shadows and AO
      stay ray-traced — superseded by PCSS + contact AO in Phase 16
- [x] View-fitted, texel-snapped sun cascade, deep shadow ambient, adaptive
      1/3x3/5x5 PCF with contact-hardening radius — superseded by PCSS in
      Phase 16
- [x] Two-stage recoil spring, slide viewmodel/legs pose, curled fingers with
      trigger pull
- [x] Full-length post-shot animation, two-joint finger curl, enemy knee gait,
      melee lunge and flinch twist
- [x] 8-pellet pump shotgun with its own viewmodel and HUD slot
- [x] Momentum slide with camera dip and shadow silhouette crouch

## Phase 16: Soft Real-Time Shadows, God Rays & Prop Sync ✅ DONE (2026-12-23)
- [x] PCSS sun shadows at HIGH/ULTRA (Vogel blocker search 8/12 taps, 20/26
      texel range; 16/25-tap penumbra with blocker-distance radius and 1.05
      texel floor) and 4-tap rotated PCF at LOW
- [x] Deterministic 2-ray contact AO at HIGH (1.30 m) / ULTRA (1.85 m), deep
      cooled shadow ambient with warm bounce, AO on ambient/lamp fill
- [x] Tried 4-tap contact AO: dropped 720p ULTRA from 83 to 55 FPS on Intel
      UHD, reverted to 2 taps (mean visual diff 1.29)
- [x] Volumetric god rays v3: MSAA depth resolve via `glBlitFramebuffer`,
      half-res 14/16/18-step ray march of live sun shadow map, radial blur,
      full-res additive composite before viewmodel/HUD; fades at night/away,
      graceful fallback, `godrays` setting + VIDEO row
- [x] Calibrated day/night palette: 08:00 clear morning, noon held through
      15:00, 14:00 sun equals old `normalize(-90,70,90)`, sky-gain recolour
- [x] `shotTimer` drives all post-shot viewmodel animation independently of
      fire cooldown
- [x] AI rational distance curve (`255*d/(d+64)`) + live crate AABBs for bot
      collision/cover/LOS
- [x] Host-authoritative crate networking: `P_PROP_HIT`, `P_PROP_BLAST`,
      snapshot prop section, client mirror/death FX/park, host respawn guard
      for remote players, credit for blaster, recursion guard
- [x] Verified: `ninja`, `ninja check`, `ninja check-mj`; real-GPU 720p shadow
      tiers (ULTRA 83 FPS/12.7 ms, HIGH 96, LOW 192, OFF 174), 17:00 god-ray
      on/off diff and 1080p targets; Esc pause/resume smoke; two-instance LAN
      connect + live menus + no timeouts; host crate hits mirrored to client
      via `P_PROP_HIT`/snapshot; real `nga.cfg` float round-trip via menu

## Open Items
- [ ] **Sun shadow map is a single cascade** — one 2048² ortho map fitted to
      the view covers up to ~190 m (~9 cm per texel), so far geometry is coarse
      or leaves the map and stays lit. Two cascades (near/far) would keep
      distant shadows sharp without raising the texture size
- [x] **Props are network-synchronised** — fixed 2026-12-23 (Phase 16):
      host-authoritative hit requests, prop snapshots, blast events and client
      pose/health mirror
- [ ] **No dedicated shotgun audio** — slot 4 reuses the AKR report pitched
      down; add a real shotgun blast sample
- [x] **Bots do not treat crates as cover** — fixed 2026-12-23: live crate
      AABBs join the AI collision/LOS box list (the nav grid stays map-baked;
      local steering and stuck A* route around crates). Pathfinding still does
      not pre-plan around dynamic crates
- [ ] **Lighting is still direct + AO, not full GI** — PCSS sun shadows plus a
      two-ray deterministic contact-AO term. A denoised multi-bounce or
      temporal GI pass is the next big step
- [ ] **Day/night is cosmetic in multiplayer** — each peer advances its own
      clock from the same start hour but at different frame times; a host-synced
      hour in snapshots would make shadows identical on every screen
- [ ] **Remaining real-display tuning** — shadow tiers and god rays were
      validated/measured on the Intel UHD at 720p and 1080p, but
      brightness/contrast/saturation, fog density presets, lamp-shadow off and
      FPS cap still want tuning against more displays
- [ ] **Settings reset/presets** — there is no in-menu reset-all or named
      preset yet; deleting `nga.cfg` resets everything. Consider per-page
      restore-to-defaults or a small preset list
- [x] **Actor lamp shadows are solid box silhouettes** — fixed 2026-12-18:
      people now cast split torso/head/legs boxes and ragdolls cast 7 pose
      boxes, so a lamp behind the actor produces a human silhouette instead of
      one 1.9 m column. Verified on Xephyr software GL; visual tuning on a real
      GPU is still recommended
- [x] **Performance on real hardware is measured** — 2026-12-23 on Intel UHD,
      1280×720 4× MSAA: ULTRA 83 FPS, HIGH 96 FPS, LOW 192 FPS, shadows off
      174 FPS; 17:00 ULTRA + god rays ~58 FPS. Xephyr software GL remains too
      slow for benchmarks
- [ ] **Random-city spawns can still be backlit** — the key light is fixed in
      world space, so a spawn that faces the sun gets a flat, low-contrast
      view. Consider per-spawn yaw or a slightly stronger sky fill. Visual
      verification is manual: XTest relative mouse motion does not reach the
      game camera in Xephyr.
- [ ] **G1: Enemies are pinned to the ground** — `src/ai/enemy.c` forces y ≈ 0.9
      every frame, so enemies can't stand on platforms/raised geometry (they
      clip it). Needs a design pass plus on-platform visual testing.
- [ ] **Bot navigation still uses static geometry only** — the 128×128 A* grid
      is rasterized from map collision boxes. Barrels, players and other dynamic
      obstacles are not included, and the fallback is only requested after
      local steering fails for 1.25 s. A dynamic/flow-field layer would be the
      next step if bots need to path around movable cover.
- [ ] **In-game text entry for map seeds** — seeds can be copied from the menu
      and supplied with `--seed` at startup, but there is no field to type or
      paste a seed into a running game.
- [ ] **Protocol version negotiation** — the world-hash fields changed the UDP
      layout, so old/new binaries do not interoperate. A version field in the
      handshake could reject mismatched builds instead of dropping packets.
- [ ] **Hash-mismatch recovery** — a client logs and feeds the mismatch but
      keeps its locally generated map; it does not retry generation or block
      play. Decide whether a future protocol should hard-fail the connection.
- [ ] **Custom keybinds** (leftover from Phase 5) — controls are fixed in code.
- [ ] **Optional join password for internet hosting** (deferred from Phase 9) —
      a shared secret in the HELLO, rejected on mismatch; empty = open like today.
- [ ] _(Accepted risk)_ Relaying P_DAMAGE / P_KILL reuses the sender's seq number;
      a rare event can be dropped or duplicated. Impact is low, left as-is.

## Missing Assets (optional — silent fallback until added)
- hit.mp3 (bullet impact on walls)
- enemy_hurt.mp3 (enemy taking damage)
- pickup.mp3 (pickup sound)

The game logs `Missing sound: ... (using silent fallback)` and keeps going.
