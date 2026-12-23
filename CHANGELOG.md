# Changelog

Newest first. **Every meaningful change or event gets an entry here** — features,
fixes, bugs found, tests, design decisions, regressions and process changes.
Documentation rules live in [`AGENTS.md`](AGENTS.md).

## 2026-12-23

### GTA/Minecraft-shader-style soft, deep real-time shadows

- **PCSS sun shadows with contact hardening.** The GPU sun depth map now runs
  percentage-closer soft shadows at HIGH/ULTRA: a Vogel-disk blocker search
  estimates blocker distance, then a Vogel penumbra filter sets the filter
  radius from `blockerDist * 0.045 / worldPerTexel` (clamped 1.05..20/26
  texels, equivalent to a ~2.6° solar disk). Near contacts stay crisp while
  distant shadows melt softly; ULTRA uses 12 blocker / 25 filter taps and
  HIGH uses 8 / 16. LOW is now a cheap 4-tap rotated PCF instead of a single
  hard texel, so every tier gets soft edges.
- **Deeper, richer shading.** Shadowed ambient is cooled sky fill
  (`hemi * vec3(0.74, 0.82, 0.97)`) plus a small warm sun-color bounce from
  lit masonry; direct sun is left untouched. A deterministic 2-ray hemisphere
  contact-AO pass against the existing BVH darkens crevices and ground
  contacts (`amb *= mix(0.48, 1.0, aoVis)`, lamp fill `0.14*aoVis + 0.86*ndl`)
  without per-pixel noise/sparkle. HIGH reach is 1.30 m, ULTRA 1.85 m; LOW
  keeps AO off. Slope-corrected per-tap receiver depth replaces the old
  large slope bias, and the map edge fades over 2% UV.
- **Performance experiment (failed, then fixed).** A 4-tap contact-AO version
  dropped 1280×720 ULTRA from 83 to 55 FPS on the Intel UHD test GPU. Cutting
  it to 2 deterministic taps restored 83 FPS / 12.7 ms with negligible visual
  difference (A/B mean diff 1.29). Other 720p tiers measured HIGH 96 FPS /
  9.4 ms, LOW 192 FPS / 5.1 ms, shadows off 174 FPS / 6.1 ms.
- **Verification:** real-GPU 1280×720 captures (4× MSAA default framebuffer,
  `DISPLAY=:1`) at 14:00–17:00 show soft contact-hardening edges, deep cool
  shadows, grounded crates/barriers and long warm sunset shadows; q1/q2/q3/q0
  captures confirm each tier's look. A 1920×1080 Xephyr run logged
  `Sun shadow fit: far=55.0m half=86.1m texel=8.4cm depth=336m` and
  `God rays targets ready: 1920x1080 depth, 960x540 mask`.
- **UI/logs:** quality names are now `low (4-tap PCF)`,
  `high (PCSS + contact AO)`, `ultra (PCSS + wide contact AO)`; startup/shadow
  logs say `GPU sun map + BVH lamp/AO`; the settings help line reads
  `Soft real-time sun shadows + contact AO + ray-traced lamps. OFF keeps lighting.`

### Real-time volumetric god rays

- **New `src/render/godrays.[ch]`** adds a three-pass screen-space effect that
  leaves the world render path and 4× MSAA untouched: resolve the default
  depth buffer with `glBlitFramebuffer`, ray-march the live sun shadow map at
  half resolution (14/16/18 steps for LOW/HIGH/ULTRA), radially blur the
  light mask toward the sun, then additively composite at full resolution
  before the viewmodel/HUD. Shafts are depth-occluded by geometry and use the
  live sun direction/shadow map, so moving actors and crates shape them.
- **Fades naturally:** disabled at night/moon time, when the sun is below the
  horizon, when facing away, and near the screen edge; intensity also follows
  the palette's `sunGlow` (strongest at golden hour). Missing GL entry points,
  shader failure or FBO allocation failure logs a warning and falls back to
  the old direct draw with no state corruption.
- **Setting:** VIDEO page gained **GOD RAYS** (`godrays` in `nga.cfg`,
  default on). The 17th Video row uses a tighter 36 px pitch so the footer
  still fits.
- **Verification:** real-GPU 17:00 on/off diff mean `(6.25, 5.58, 3.61)` with
  22.8% of pixels differing by >8 and white-clipped pixels 1.14% on vs 0%
  off; ~58 FPS with god rays on at 720p ULTRA. 1080p targets verified in
  Xephyr and inspected.

### Day/night palette, sky and shadow calibration

- Added an 08:00 clear-morning sky key and held the classic noon palette
  through 15:00 so the default 14:00 look is preserved exactly; the golden
  hour ramps in from 15:00 to 17:00. The sun arc is calibrated so 14:00
  normalises to the historical `normalize(-90, 70, 90)` direction.
- `SkyColorAt` now recolours the historical gradient with a per-channel gain
  relative to the noon ramp (gain = 1 at noon, pixel-identical), instead of
  cross-fading 72% toward a separate palette; the clear colour follows
  `skyLight.skyHorizon`.

### Viewmodel animation, AI and prop networking

- **Viewmodel shot timer:** `shotTimer` is now the single source of truth for
  post-shot animation (shell ejection, slide/bolt travel, pump and sniper bolt
  cycle). It starts at 0 on fire, ages independently of `fireCd` and resets to
  999 on weapon switch/round reset/spawn, so cycles always finish.
- **AI:** target-distance feature uses a rational curve
  `255*d/(d+64)` (slope ~4/m near the bot, no 63.75 m saturation: 64 m→128,
  128 m→170, 256 m→204). Bots now receive live crate AABBs with the static
  world boxes for collision, cover and LOS (nav grid stays map-baked; local
  steering/stuck A* routes around them).
- **Host-authoritative crate sync:** new `P_PROP_HIT` (client→host, validated
  damage/finite hit/direction) and `P_PROP_BLAST` (host→client) packets, plus
  an optional prop section in snapshots (`NetPropSnap`: position, quantised
  rotation, health, alive flag). Clients predict hit feedback and send the
  hit; once a host prop snapshot arrives they mirror transforms/health, park
  bodies at the mirrored pose and play death FX/decal/blast locally. Host
  crate respawn now also avoids living remote players, blast/hazard kills
  credit the attacking peer, and chain blasts mark crates dead before
  recursing.
- **Verification:** two-instance LAN smoke test (`--host 7799 --no-upnp
  --no-ai` plus `--join 127.0.0.1:7799`) connected as id 2 with matching world
  hash `365ac7cc080d5da9`; both menus opened/closed with the world still
  running and no peer timeouts. With temporary debug logs (removed
  afterwards), a host shot on crate 1 logged `PROPDBG damage idx=1 dmg=34.0
  client=0 ... hp=80.0` → `hp=46.0` → `hp=12.0` and the client logged
  `PROPDBG mirror idx=1 alive=1 hp=46.0` then `hp=12.0`, proving `P_PROP_HIT`
  → host authoritative damage → snapshot mirror.

### Session verification and process notes

- `ninja`, `ninja check` and `ninja check-mj` all pass on the final tree:
  `test_world` (classic/shadow blockers/fixed hashes/120 seeds),
  `test_sites`, `test_settings` (defaults/round-trip/sanitising including
  `sens`, `volume`, `sfxvolume`, `godrays`), `test_daynight`,
  `test_ai_simd` (AVX-512 VNNI/AVX2/scalar), `test_enemy_nav`, `test_ragdoll`,
  `test_physworld` and `test_projectiles` (including MuJoCo variants).
- Real `nga.cfg` menu round-trip: started with `sens 0.00420`, `volume 0.375`,
  `sfxvolume 0.250`, `vsync 0`, `godrays 0`; opened the VIDEO menu on
  `DISPLAY=:1`, toggled VSYNC and then GOD RAYS via keyboard, and confirmed
  the rewritten `nga.cfg` kept exact floats (`sens 0.00420`, `volume 0.375`,
  `sfxvolume 0.250`) while saving `vsync 1` and `godrays 1`. (An initial
  XTest pass did not register before the menu opened; re-running with focus
  waits succeeded. Real `nga.cfg` was restored from HEAD afterwards.)
- Single-player Esc smoke test logged `menu opened (single-player: world
  paused)` and `menu closed (single-player: world resumes)`; paused captures
  `pause_1`/`pause_2` differ by mean 0.052 with zero time-HUD change, while
  resumed captures `pause_0`/`pause_3` differ by mean 0.842 (3.07% pixels >8).
- Temporary prop-sync debug logs and helper scripts under `/tmp/opencode` were
  removed/reverted; Xephyr/XTest focus waits were needed for reliable input on
  software GL, and `/tmp/opencode` helpers were recreated after the temporary
  directory was cleared between sessions.

## 2026-12-20

### AVX-512 VNNI bot scoring (runtime-dispatched)

- **Bot target selection now runs as a vectorised integer dot product.**
  `src/ai/ai_simd.c` scores eight unsigned features per candidate (distance
  bucket, visibility, view cone, wound level, target motion, air state, two
  reserved) against per-role signed weights. Three implementations produce
  bit-identical results:
  - **AVX-512 VNNI:** two `vpdpbusd` instructions score 16 targets at once
    (`src/core/cpu.c` detects AVX-512F + VNNI at runtime).
  - **AVX2:** `vpmaddubsw` + `vpmaddwd`, with each weight split into two halves
    so the 16-bit pair sums can never saturate.
  - **Scalar:** the reference path, also used when the CPU lacks AVX2 or
    `NGA_FORCE_SCALAR=1` is set.
- **Why:** the user asked for the best available instruction set to drive bot
  AI. The kernels are compiled with per-function `target` attributes, so the
  binary still runs on baseline x86-64 and only executes instructions the CPU
  advertises (checked via `__builtin_cpu_supports`, which includes OS XSAVE
  state).
- **AI behavior:** the assault/rusher/marksman roles use different weights.
  Visible, in-cone, close and wounded targets win over unseen ones; the old
  "nearest with a flat unseen penalty" rule is replaced by the same preference
  expressed as a dot product. Infighting target stubs participate unchanged.
- **Verification:** new `tests/test_ai_simd` compares every available path
  against scalar over counts 0..96 (including chunk tails), random weights,
  extreme int8 weights, empty/NULL inputs and prints a throughput benchmark
  (about 1.3-1.9x scalar on the i3-1115G4, where packing dominates tiny
  batches). `NGA_FORCE_SCALAR=1` re-runs the suite through the fallback.
  `ninja check` and `ninja check-mj` pass.

### MuJoCo-driven destructible props

- **Eight wooden crates are now dynamic rigid bodies in the MuJoCo build.**
  `PhysWorld` gained a free-joint prop pool (`PHYS_MAX_PROPS`) with box geoms,
  mass, friction and collision masks that interact with the world, the player
  capsule, enemies and each other. New API: `Phys_PropCount`, `Phys_GetProp`,
  `Phys_SetPropPose`, `Phys_ApplyPropImpulse` and `Phys_ParkProp`.
- **Gameplay crate layer:** `Prop` entries in `Game` track health, flash,
  respawn and the simulated transform. Bullets ray-test the crate's rotated
  AABB, damage it, spawn wood splinters and push the body along the shot.
  Explosions shove and splinter nearby crates. Crates respawn away from the
  player after 22 s. The dependency-free build keeps the crates static but
  still destructible.
- **Hazard crates:** every third crate is red and detonates when destroyed:
  a smaller blast that damages enemies/the player, chains barrels and can
  chain other hazard crates. This is the "more explosions" part of the request
  without adding a second explosion system.
- **Placement:** `World_GatherPropSpots` derives deterministic, collision-free
  anchors from the map's barrel/pickup spots and seed; the physics model and
  the gameplay layer both call it, so they always agree.
- **Rendering/shadowing:** crates draw in the lit pass with a rotated
  transform, damage cracks, hazard stripes and a warning lamp; their
  world-space AABBs join the shadow blocker list (actor reservation raised
  96 -> 104). `FX_SpawnWoodSplinters` is the new break effect.
- **Known limitation:** crate destruction is cosmetic/local in netplay (no
  prop message yet), so clients and host can disagree about a crate's health;
  it never affects enemy/player authority. Recorded in TODO.md.
- **Verification:** `ninja check` and `ninja check-mj`; `test_physworld_mj`
  now proves an impulse moves a prop, parking hides it and restoring a pose
  brings it back; `test_projectiles` proves bullets damage a crate, a lethal
  hit shatters it, and a hazard crate spawns a blast that hurts the player.

### Day/night cycle and dynamic lighting

- **New pure module `src/world/daynight.[ch]`.** It owns the clock, a
  piecewise sky palette (night, dawn, noon, afternoon, sunset, dusk), the
  east-west sun arc and the below-horizon moonlight fallback. At night the
  light direction flips to the moon so the world keeps soft blue shadows
  instead of going pitch black.
- **The whole lighting chain follows the clock.** `Shadow_SetSun` now updates
  the key direction, tangent basis, sun colour and hemisphere ambient every
  frame (previously they were baked once in `Shadow_Init`). Fog colour follows
  the horizon, skyline/clouds/horizon band dim with the palette, stars fade in
  after dusk, the sun halo tracks the real sun while the moon gets a pale disc,
  and lamp/map-light intensity rises at night.
- **Settings:** DAY/NIGHT CYCLE (on/off), TIME OF DAY (0-23, also the fixed
  hour when the cycle is off) and DAY LENGTH (2/5/10/20 real minutes) on the
  MATCH page; persisted as `daynight`, `timeofday`, `daylength`. Defaults are
  cycle on, 14:00, 5 minutes.
- **Sky API:** `World_DrawSky` now takes horizon/zenith colours, star alpha and
  sun-glow strength; `World_DrawSun` takes a tint and intensity.
- **Verification:** new `tests/test_daynight` checks noon vs midnight, the
  moon flip, cycle wrap/freeze, east/west arc, clock formatting and finite
  output at 96 times of day; `test_settings` covers the new defaults,
  round-trip and sanitising. Offscreen FBO captures at 08:00, 14:00, 18:00 and
  00:00 were inspected: morning long shadows, bright noon, pink dusk and a
  dark blue moonlit night with dimmed clouds.

### GPU-rasterised sun shadow map

- **The sun now casts a real rasterised shadow.** Every frame the blocker AABBs
  (world boxes, barrels, crates, enemies, remote players, ragdolls and the local
  body) are drawn from an orthographic light camera into a 2048x2048 depth
  texture; the lit shader projects each fragment into light space and runs a
  3x3 PCF filter. Lamp shadows and the contact-AO ray keep using the
  ray-traced BVH, so point lights are unchanged.
- **Why:** the request was to make the laptop GPU draw the shadows. The pass is
  pure rasterisation (a few hundred cubes) and replaces the sun's per-pixel BVH
  walk with nine texture taps. It also decouples sun quality from the ray cap:
  LOW now gets complete sun shadows instead of only the nearest 16 blockers.
- **Two state bugs found while validating offscreen captures (both fixed):**
  - The depth pass left depth testing on and colour blending off. The 2D HUD
    then rendered as depth-tested solid blocks instead of alpha-blended text.
  - The depth program's uniform-location array was zero-initialised. rlgl
    uploads the projection, view and model matrices whenever their locations
    are not -1, so all three targeted uniform 0 and overwrote the depth MVP
    with the identity model matrix: nothing was rasterised. Unused locations
    are now -1, matching the existing `FillLocs` rule.
- **Build:** ninja compile rules now emit `-MMD` depfiles (`deps = gcc`), so
  header edits trigger rebuilds. Before this, a header-only change could leave
  a stale binary in place (which is how the location-array bug nearly slipped
  through).
- **Verification:** offscreen FBO captures at 08:00, 14:00 and 18:00 show long
  morning shadows, short noon shadows and dusk with the HUD intact; LOW quality
  keeps the full shadow map (AO off). `ninja check` and `ninja check-mj` pass.

### Path-sampled contact ambient occlusion
- The lit fragment shader casts one short cosine-weighted hemisphere ray
  (`traceBoxes`, 2 m) against the same BVH and uses it to darken ambient light
  in corners, under ledges and around crate feet. It is gated to HIGH/ULTRA so
  LOW keeps its single sun ray. This is the practical "path traced" upgrade:
  direct sun with jittered soft shadows + one-bounce ambient visibility, still
  using the existing stackless BVH walk.

### Shotgun, sliding and four-weapon HUD

- **Shotgun (slot 4):** eight independent pellets per shell, 6-shell magazine,
  slow pump cycle, heavy close-range damage and a purpose-built pump-action
  viewmodel with wood furniture, sliding pump, shell loading and ejection.
  Pellets use the existing projectile pipeline, so walls, enemies, barrels,
  crates and ragdolls all react per pellet.
- **Slide:** Ctrl while moving on the ground locks the travel direction,
  boosts speed to 14.8 m/s with momentum bleed, drops the camera 0.58 m,
  lowers the shadow silhouette and cancels on jump/ADS/timeout with a short
  cooldown. Works with both the kinematic controller and the MuJoCo capsule.
- **HUD:** weapon tabs are sized for four weapons; `1`-`4` select slots and the
  mouse wheel cycles all four.
- **Verification:** `test_projectiles` checks one shell spends exactly one
  ammo and spawns exactly eight spread pellets that all resolve. Viewmodel
  renders for slots 2 and 4 were inspected offscreen.

### Stronger, view-fitted, dynamic sun shadows

- **The sun shadow map now follows the view.** The orthographic light box is
  fitted to the eight corners of the camera frustum in light space and its
  centre snapped to whole shadow texels. That removes most of the wasted
  texture area of the fixed ±55 m (±85 m) box, roughly doubles effective texel
  density, adapts automatically to FOV/aspect/world size and stops shimmering
  while walking or turning. Casters up to 100 m toward the light stay inside
  the depth range.
- **Deep shadows:** where the sun is occluded the ambient term is darkened and
  cooled (`amb * vec3(0.58, 0.68, 0.90)`), then lamp light is added on top.
  Shadowed faces read dark and blue like the earlier renderer, but the effect
  is per-pixel and updates every frame instead of being baked/static.
- **Adaptive PCF:** one tap on LOW, 3x3 on HIGH, 5x5 on ULTRA with a weighted
  kernel, a penumbra radius that grows with camera distance (contact hardening)
  and a slope-scaled depth bias. The full shadow map is still rasterised at
  every quality, so LOW keeps complete sun shadows.
- **Still fully real-time:** the map is cleared and re-rasterised every frame
  from the current blocker list, so the moving sun (day/night), actors,
  ragdolls and shoved crates all update their shadows immediately.
- **Verification:** offscreen captures at 08:00 and 14:00 show deep, directional
  barrier/building shadows with soft edges; LOW quality keeps the map with AO
  off. `ninja check` and `ninja check-mj` pass.

### Weapon feel, slide pose and hands

- **Two-stage recoil spring:** a sharp exponential punch plus a slower settle
  now drives muzzle climb, a lateral kick and a small backward push, instead
  of one linear decay. Heavier weapons (shotgun, then pistol) kick harder.
- **Slide pose:** the viewmodel drops, cants and pitches with the smooth slide
  blend (derived from the camera eye offset), and the first-person legs drop
  their hips, extend the lead leg and tuck the trailing one.
- **Hands:** fingers now wrap their grip through a curl parameter, the index
  finger pulls with the trigger cycle, and each middle knuckle gets a dark
  joint crease. Support hands wrap the fore-end, magazine or shotgun pump;
  nails and wrist/cuff/sleeve shaping are unchanged.
- **Verification:** `ninja nga_strike`, `nga_strike_debug` and `nga_strike_mj`
  compile clean; viewmodel renders for the AKR and shotgun were inspected
  offscreen; `ninja check` and `ninja check-mj` pass.

### Animation fixes and polish

- **Post-shot animation was cut short.** `shotAge` was forced to "idle" as
  soon as `fireCd` reached zero, so the AKR shell ejection, bolt kick and the
  shotgun pump vanished after one fire interval. It now keeps running from the
  negative cooldown up to 1.2 s, letting every cycle finish before the next
  shot resets it.
- **Hands:** the palm gained a darker heel and a lit knuckle ridge, fingers now
  curl over two joints (proximal and distal) instead of one, and the index
  finger takes the trigger pull on top of the grip curl.
- **Enemy gait:** legs are split into thigh, shin and boot with a knee that
  folds on the back swing; the upper body counter-sways with the stride; the
  melee telegraph rocks back and then lunges forward as the strike lands; hit
  flinches add a torso twist. The distant simple model also swings its legs.
- **Weapon switch:** the incoming gun now swings in from the side (yaw) on top
  of the existing rise-from-below animation.
- **Verification:** `ninja nga_strike`, `nga_strike_debug`, `nga_strike_mj`
  compile clean; reload/shot/ADS viewmodel frames were rendered offscreen and
  inspected; `ninja check` and `ninja check-mj` pass.

### Session verification

- `ninja`, `ninja nga_strike_debug`, `ninja nga_strike_mj`, `ninja check` and
  `ninja check-mj` all pass on the final tree.
- Two-instance LAN smoke test (`--host 7799 --no-upnp --no-ai` plus
  `--join 127.0.0.1:7799`): the client connected as id 2 with a matching world
  hash (`365ac7cc080d5da9`) and neither side logged a peer timeout.
- Offscreen FBO captures (temporary harness, not committed) were used to check
  the day/night palettes and the shotgun viewmodel on the real Intel GPU.
- `nga.cfg` remains the user's local, uncommitted settings file.

## 2026-12-18

### Pose-fitted actor shadow silhouettes

- **Actor shadow blockers are no longer single full-body AABBs.** Moving
  actors now upload several world-space boxes fitted to their drawn pose:
  - Local player, enemies and remote players: 4 boxes (two legs, torso, head).
    Boxes are rotated conservatively into world AABBs around the actor's yaw
    and feet. Enemy parts follow facing, the cover/marksman crouch and the
    walk/melee leg swing; remote body proportions match the drawn model.
  - Ragdolls: 7 boxes (pelvis, chest, head, both thighs, both shins) built from
    MuJoCo body `xpos`/`xmat` and each part's box/capsule local bounds, so a
    fallen corpse keeps its pose in the shadow. Without MuJoCo the helper is a
    no-op returning 0.
  - Barrels keep their cylinder-approximating single AABB and lamp-owner flag
    behavior.
- **Blocker pool and BVH capacity raised to fit the split silhouettes:**
  `SHADOW_MAX_BLOCKERS` 128 -> 208, `SHADOW_MAX_BVH_NODES` 256 -> 512
  (2x512 RGBA32F blocker/BVH texture) and both shader traversal loop bounds
  follow the new node capacity. The gather reserves 96 slots for moving actor
  parts (4 local + 6x4 enemies + 3x4 remote players + 8x7 ragdoll parts),
  leaving 112 for nearby static world blockers. LOW/HIGH caps stay 16/64;
  ULTRA keeps up to 208. Nearest-first sorting and quality caps are unchanged.
- **Why:** a lamp directly behind the player or enemy used to cast one solid
  rectangular column across the whole foreground pool. Separate legs, torso
  and head produce a readable human shadow, and corpse shadow shapes now follow
  the ragdoll pose instead of one pelvis box.
- **Where:** new `Player_GatherShadowBoxes`, `Enemy_GatherShadowBoxes`,
  `Net_GatherPlayerShadowBoxes` and `Ragdoll_GatherShadowBoxes` helpers drive
  `GatherShadowBlockers` in `src/game/game.c`; shader/shadow header constants
  updated in `src/render/shadows.[ch]`.
- **Verification:** `ninja`, `ninja nga_strike_debug`, `ninja nga_strike_mj`,
  `ninja check`, `ninja check-mj`, and direct `tests/test_ragdoll_mj` pass.
  Added regression coverage for enemy/remote/local silhouettes (orientation,
  crouch, max-count, dead actors), gathered blocker sizes/order and ragdoll
  box counts/finite bounds/cleared slots (`test_enemy_nav`, `test_projectiles`,
  `test_ragdoll`). Xephyr screenshots with a temporary Classic spawn patch
  showed the local body and enemy casting split head/torso/leg silhouettes
  instead of a solid rectangle; the spawn patch and test config were restored
  afterwards. A two-instance host/join smoke test (`--host 7799 --no-upnp` and
  `--join 127.0.0.1:7799`, no AI, Classic) connected as 2 players with both
  sides reporting 92 uploaded blockers and no peer timeouts. `nga.cfg` was
  restored to the user's local settings.

## 2026-12-16

### Rich tabbed settings menu (all options live) — `a254cf6`

- **Pause menu rebuilt into five pages.** The old two-column board is now
  `VIDEO`, `AUDIO`, `GAMEPLAY`, `MATCH` and the existing solo `CHEATS` page.
  Each page keeps its own selection, has a contextual help line and can be
  driven by keyboard (`Tab` / `1`-`4`, arrows/WASD, `Enter`) or mouse. The
  header still shows FPS/frame time and the live map/box count/seed. All 48
  rows are functional; nothing is a display-only placeholder.
- **VIDEO:** resolution, fullscreen, VSYNC, FPS limit (uncapped/30/60/120/144/
  240), 4x MSAA (persisted, applies on restart), shadow quality, independent
  lamp-shadow toggle, point lights, distance fog, fog density (light/normal/
  dense), FOV, brightness/contrast/saturation (80-120% around the historical
  grade), crosshair style (cross/dot/circle/off) and the FPS counter.
- **AUDIO:** master volume, separate SFX gain, and independent footsteps,
  weapon, hit, enemy, explosion and pickup switches. Every one-shot path was
  routed through the gates: player/remote/enemy gunfire, enemy and player
  reloads, hitmarker/headshot/helmet pings, enemy hurt/death, explosions and
  pickups. Master volume remains the final output stage.
- **GAMEPLAY:** sensitivity, ADS sensitivity multiplier (50-150%), invert Y,
  hold/toggle ADS, hold/toggle sprint (aiming cancels sprint and sprinting
  cancels ADS), weapon bob, weapon sway, camera shake, viewmodel, hit markers,
  damage numbers, damage indicators, headshot banner, edge vignette, blast
  screen flash and kill feed.
- **MATCH:** staged world selection, `NEW MAP` (two-press confirmation),
  `COPY MAP SEED`, AI bot count (2-6), AI on/off, bot infighting, resume and
  quit. Bot count is host/solo authority: `Enemy_SetActiveCount` parks slots
  above the cap with an infinite respawn timer, `Enemy_UpdateAll` only ticks
  active slots, and raising the cap revives only the newly included slots.
  Clients continue to see `HOST` / `HOST ONLY` for host-owned rows. Follow-up
  `048894d` fixed cap changes resetting the whole squad: raising the cap now
  keeps every live bot and its normal respawn timer, and only slots parked by a
  previous lower cap (or by AI-off) get a fresh stagger timer.
- **Defaults preserve the previous look and feel.** Fixed 4x MSAA, ULTRA
  shadows with lamp rays, normal fog, 100% grade, cross crosshair, FPS counter,
  bob/sway/shake/viewmodel, all feedback and sound categories on, hold
  ADS/sprint, 100% ADS sensitivity, 6 bots. Existing `nga.cfg` files without
  the new keys load the same defaults; unknown keys are ignored and every value
  is sanitised (including bad FPS limits, grades, crosshair, ADS/sprint modes
  and bot counts).
- **Renderer/audio plumbing:** `Shadow_SetGrade` uploads exposure/contrast/
  saturation live, a `lampShadowOn` shader uniform can drop lamp visibility rays
  while keeping the lamps lit, and `Shadow_SetLampShadows` changes it at
  runtime. `Game_ApplyRenderSettings` also applies the fog preset around the
  map-size baseline; `Game_ApplyAudioSettings` copies the mixer switches and
  recalculates per-sound volumes. `main.c` now builds the MSAA flag and FPS cap
  from the loaded config.
- **Bug found and fixed during verification:** holding Left/Right triggered
  the OS key-repeat, so a toggle could flip several times in one hold. On the
  software-GL test box (2-5 FPS) holding Right on `AI ENEMIES` logged
  on/off/on/off instead of one change. Toggles, enums and buttons now change
  only on the initial press; only continuous sliders (volume/SFX/FOV/
  sensitivity/ADS sensitivity/grade) accept auto-repeat. The cheats page had the
  same repeat path and was fixed too.
- **Verification:** `ninja`, `ninja nga_strike_debug`, `ninja nga_strike_mj`,
  `ninja check` and `ninja check-mj` pass; `tests/test_settings` covers the new
  defaults, a full save/load round-trip (including `sfxvolume` and all 33 new
  keys) and sanitising of out-of-range values. Live Xephyr checks changed
  crosshair, viewmodel, brightness, fog density, lamp shadows and bot count and
  confirmed dense fog visibly shortens the falloff. A real `nga.cfg` written by
  the menu contained every new key and reloaded correctly; the user's config was
  restored afterwards. Single-player `Esc` still pauses/resumes. A two-instance
  host/join session connected, the host toggled AI on (6 bots) and reduced the
  cap to 2 (logged), the client showed host-owned rows as `HOST`, both menus
  opened/closed without pausing the world, and no peer timeouts appeared.
  `test_enemy_nav` now also covers park/lower/raise/AI-off/AI-on cap
  transitions, and a live 6→2→3 change ran without errors.
  Temporary screenshots were removed. XTest keys must be held for >1 s at
  software-GL frame rates.

### Shadow/world performance pass (zero visual change)

- **Replaced the shader's linear blocker loop with a per-frame SAH BVH**
  (`src/render/shadows.c`, `src/render/shadows.h`). Up to 128 blocker AABBs are
  binned on the CPU, split by surface-area heuristic and packed into a
  2 x 256 RGBA32F texture (`min.xyz + leaf marker/subtree`, `max.xyz + right
  child/flags`). The fragment shader walks it stacklessly: a missed cluster
  jumps over its whole subtree, so each ray slab-tests only the leaves it can
  reach. Leaves keep the exact original AABBs and `t0 > 0.05 && t0 < maxT`
  test, so the visible/hidden result is unchanged.
- **Both jittered sun rays share one tree walk** (`traceBoxes2`): each node is
  fetched once and slab-tested against both directions, stopping as soon as
  both have a hit. At LOW the single-ray path is unchanged.
- **Quality caps moved to the gather:** `Game_Draw` now truncates the
  nearest-first blocker list to 16/64/128 before upload, so the BVH contains
  exactly the leaves the old shader loop would have tested at that tier.
- **Frustum culling for presentation geometry** (`Cull_Build`, `Cull_Box`,
  `Cull_Sphere`): buildings/windows, city block pads, lane paint and zebra
  crossings are skipped only when their support radius is fully outside the
  camera pyramid. The test is conservative (exact support radius, same 0.08 /
  400 m clip planes), so no visible box or window grid is removed at the
  edges. Props are deliberately **not** culled: raylib's `DrawCylinderEx`
  emits no normals and inherits the last one, so skipping a lamp or tree
  changed the shading of every cylinder after it (found via a yaw-90 A/B).
  Random-map props get an explicit normal-state restore matching the old
  ground-then-props order.
- **Draw order:** props keep their original order and boxes keep their
  original layout order (front-to-back box sorting produced real 1 px
  depth-tie seams and was reverted). The flat ground and city ground now draw
  after the buildings, so the ray-traced shader no longer shades fragments
  that the buildings overwrite. Props, pebbles and boxes are otherwise
  unchanged.
- **Sky split:** `World_DrawSky` now draws the dome/skyline/clouds and a new
  `World_DrawSun` draws the additive halo and disc. `Game_Draw` calls sky,
  then sun, then grid/world. Drawing the sun before the dome let the opaque
  dome overwrite the glow; drawing it after restores the original additive
  result while depth testing still lets world geometry occlude it.
- **Cylinder normal restore:** `World_DrawLit` ends with
  `rlNormal3f(-1,0,0)`, the last normal the original cube pass left before
  the barrels/FX. Without it the ground-last order left `+Y` and barrels
  gained a bright top-lit stripe. Barrel pixel `(711,365)` and sun/cloud
  pixel `(1047,17)` now match the reference exactly.
- **Rejected experiments:** an integer `hash21` changed the dither pattern
  (reverted to the original sin hash); sorting boxes front-to-back caused
  1 px seams; culling trees/lamps changed cylinder shading. All three are
  recorded here so they are not retried blindly.
- **A/B verification:** spawn captures at shadows off/on and lights off/on
  (`final4_*`) differ from the reference only on 1 px MSAA/depth-tie edges:
  `0/0` 701 px >2 / 236 >16 / max 45, `0/1` 699 / 236 / 45,
  `3/0` 708 / 281 / 45, `3/1` 705 / 281 / 45; **zero non-edge pixels >16**
  in every case. Culling on/off was compared at yaws 0/45/90/135/180/225/
  270/315 and pitch +/-30 at 0/90/180/270: 11 views pixel-identical, the
  other 5 differed only in the distant horizon band (1-42 px >2). A
  reference-vs-reference repeat differed by 17 px >2 / max 33 in the same
  band, so that residue is llvmpipe run-to-run nondeterminism, not culling.
  The earlier yaw-90 canopy delta is gone: tree region max 0 at yaw 90/270.
  A second cull on/off sweep on `--world random100 --seed 1234` (8 yaw/pitch
  views, exercising the city block pads and lane/zebra paint) was identical
  on 6 views; yaw 180/270 differed only in the same horizon band (15-33 px
  >2, max 35), while repeated cull-on runs differed by 16-27 px there.
- **Performance (1280x720, Xephyr/llvmpipe, ULTRA, lights on, frozen spawn):**
  single-thread `LP_NUM_THREADS=1` median **1355.3 ms -> 317.9 ms (4.26x,
  ~1 -> ~3 FPS)**; four threads measured **841.4 -> 167.6 ms (5.0x, ~1 -> ~6
  FPS)** in the low-load run and **688.1 -> 207.4 ms (3.3x, ~1 -> ~5 FPS)**
  in the later loaded run. The spread is host contention, not code.
- **Verification:** `ninja`, `ninja nga_strike_debug`, `ninja nga_strike_mj`,
  `ninja check` and `ninja check-mj` pass. Single-player `Esc` opens/closes
  the menu and freezes the world (log + identical world strips across a 2 s
  pause); a two-instance host/join session connected with matching layout
  hash `365ac7cc080d5da9`, both menus opened/closed without pausing the
  session, and no peer timeouts appeared. XTest key taps must be held for
  ~0.8 s at software-GL frame rates or they fall between frames.
- Main code commit: `cdc36fc`.

### MC-style ray-traced shadows (lighting engine v5)

- **Replaced the v4 rasterized shadow maps with MC's per-pixel ray-traced
  visibility** (`src/render/shadows.c`, `src/render/shadows.h`). The sun is no
  longer a PCSS depth map and the 12 map lamps no longer have baked cube
  atlases: every lit fragment now slab-tests its sun/lamp ray against a small
  set of world AABBs, using MC's `t0 > 0.05 && t0 < maxT` test. This is the
  look the user asked for when they pointed at `/home/ahmed/projects/mc`.
- **Sun**: one ray at LOW, MC's two jittered rays within 46 m at HIGH/ULTRA
  and one jittered ray farther out. The jitter uses MC's 0.014 tangent offset,
  and the diffuse term uses `pow(ndl, 0.78)` to soften the terminator like
  MC. Rays early-out on the first hit; without that, the first 128-box,
  three-ray version ran slower than 1 frame/s on Xephyr's llvmpipe and looked
  hung. MC's two-ray scheme is both more faithful and faster.
- **Lamps**: each light traces one ray, only for receivers inside its radius.
  Barrel lamps are visible as warm pools again; the barrel that owns a lamp is
  uploaded sun-only so its lid/body cannot swallow its own pool. All other
  barrels, enemies, remote players, ragdolls and the local player body are
  dynamic blockers.
- **Blockers** live in a 2×128 RGBA32F texture (`min.xyz + flags`,
  `max.xyz + flags`) read with `texelFetch`; there is no uniform-array
  component limit and no caster draw pass. `World_GatherShadowBlockers(...)`
  adds nearby collision boxes plus the presentation-only Classic tree
  trunks/canopies and antenna beacon, sorted nearest-first. Quality caps keep
  the nearest 16 (LOW), 64 (HIGH) or 128 (ULTRA) blockers.
- **Removed dead v4 paths**: `Shadow_BakeLamps`, `Shadow_UpdateLampDyn`,
  `Shadow_UpdateLight`, the caster-pass begin/end API, `World_DrawCasters`,
  `World_DrawBoxes`, `Player_DrawShadowBody`, `Net_DrawCasterBoxes`, the lamp
  cube atlas constants and `PointLight.lampIndex/dynSlot`. The forward lit
  shader, 24-light budget, fog, tone mapping, GGX/ambient/AO terms and F6
  semantics (disable shadow rays, keep lighting) are unchanged.
- **Regression coverage**: `tests/test_world.c` now checks
  `World_GatherShadowBlockers` (non-empty Classic set, no degenerate boxes,
  tree canopy present, nearest-first ordering, maxCount and far-camera empty
  results).
- **Verification**: `ninja`, `ninja nga_strike_debug`, `ninja nga_strike_mj`,
  `ninja check` and `ninja check-mj` pass. Xephyr llvmpipe smoke runs at
  1280×720 showed the barrier/tower/lamp-pool shadows, F6 removing only the
  rays, single-player `Esc` pause/resume, and a two-instance host/join session
  (`:105`/`:106`, LOW) with both menus opening/closing and no peer timeouts.
  ULTRA (2 rays × 128 blockers) runs at ~2 FPS in software GL (502 ms frame).
  Real-GPU frame cost is still unmeasured; the defaults were chosen to match
  MC rather than the software renderer. XTest key taps shorter than one frame
  were ignored at 1–2 FPS; hold F6/Esc for ~2 s when scripting that display.
  Documentation updates: README rendering/lighting/settings and the TODO
  performance note. Main code commit: `8f1cfc8`.

## 2026-12-15

### Repository reorganized by subsystem

- Moved every C source/header under `src/`, grouped by domain:
  `src/core/` (settings, audio), `src/game/`, `src/ai/`, `src/world/`
  (world + pickups), `src/net/` (net + UPnP), `src/player/` (player +
  weapons), `src/physics/` (physworld + ragdoll), `src/render/` (shadows,
  FX, damage indicators) and `src/ui/`. `src/main.c` and `src/common.h`
  stay at the source root.
- Rewrote project includes to folder-qualified paths (`"world/world.h"`,
  `"core/audio.h"`, ...) and added `-Isrc` to the build. `build.ninja`
  now compiles the new paths for `nga_strike`, `nga_strike_debug`,
  `nga_strike_mj` and every regression test; the projectile test includes
  `../src/game/game.c` instead of `../game.c`.
- Moved all sound files to `assets/audio/` and the explosion atlas to
  `assets/images/`; updated the runtime search paths in `audio.c`/`fx.c`
  (with legacy fallbacks) and refreshed `assets/CREDITS.md` and the README
  asset notes.
- Moved reference material (`raylib_cheatsheet_v6.0.pdf`, `shadowmap.png`)
  to `docs/`.
- Verification: `ninja`, `ninja nga_strike_debug`, `ninja nga_strike_mj`,
  `ninja check` and `ninja check-mj` all pass. A Xephyr smoke run loaded
  `assets/images/fx_explosion.png` as a 1536×1536 / 64-frame atlas and
  attempted the relocated audio files; Xephyr has no audio device, so the
  usual sound-creation fallback warnings remain. Commit: `2ff75ed`.

### Lighting/shadow engine rewrite (v4) and solo cheat menu

- **Completely rewrote the lighting and shadow engine** (`shadows.h`/`shadows.c`,
  integrated in `game.c`). The old 8-light shader, 2-dynamic-lamp limit and
  10 m dynamic range were project constants, not a raylib limitation, so the
  engine was replaced rather than tuned:
  - A forward lit shader now supports **24 point lights** (`SHADOW_MAX_LIGHTS`)
    with a stable slot layout: 6 barrel lamps, 4 street lamps and 2 accent
    floods are always uploaded first, then transient muzzle/explosion/enemy
    lights fill the remaining slots. Sparse random maps reserve dummy slots at
    `y = -1000` so fixed positions never shift onto another lamp.
  - The sun pass keeps a camera-following packed-depth PCF/PCSS volume and
    adds GGX specular, hemisphere sky/ground ambient, a cheap contact-AO
    term, height fog and filmic tone mapping. Key/fill were rebalanced after
    live screenshots showed the ground clipping to white while shadowed
    facades crushed to black (`sunCol` 1.16/1.03/0.84, `ambSky` 0.36/0.43/0.55).
  - **Every one of the 12 map lights now casts cube shadows.** Barrel,
    street and accent lights are baked once per map into a 768×6144 atlas
    (3 columns × 24 rows of 256 px tiles, 6 faces per lamp). A second 768×3072
    atlas (3 × 24 tiles at 128 px) is re-rendered every frame for actors:
    local player torso/head boxes, living enemies, remote players and loose
    barrels. Each lamp skips the barrel that owns it, so lamps never
    self-shadow.
  - Point cube depth stores **normalized radial distance** (`(d-near)/(far-near)`
    packed in RGB) instead of clip depth, so all six faces share one
    range/bias model. The light shader resolves the upper/lower/±X/±Z face,
    samples four rotated taps per static/dynamic atlas and combines them with
    `min()`.
  - Atlas tiles are cleared once per pass, not per tile (`glClear` ignores
    `glViewport`), and `rlDrawRenderBatchActive()` is called before every
    face/light change and once after the last face while the FBO is bound.
- **Critical bug found during verification:** rlgl batches vertices and applies
  one modelview/projection per flush, and the cube depth fragment shader reads
  `lightPos` at flush time. Updating `lightPos` for lamp N+1 before flushing
  lamp N's last face baked that face with the next lamp's origin; combined with
  the face batching it meant almost every tile in the atlas was wrong. Both
  the static bake and dynamic actor pass now flush the previous lamp/face
  **before** updating `lightPos`/matrices. Confirmed by dumping the atlas
  (`NGA_DUMP_ATLAS`, debug-only, removed before commit): tiles changed from
  repeated geometry to distinct per-face views, and night screenshots then
  showed correct orange barrel pools with barrel/player shadows.
- Added `GetArrayLoc()` to query array uniforms under both `"name"` and the
  GLSL-guaranteed `"name[0]"` spelling, so a strict driver cannot leave every
  light slot at location -1 and silently disable the lamps.
- **New cheat menu** (`ui.c`, `game.c`, `game.h`, `common.h`, `player.c`):
  `C` in the pause menu opens a two-column **CHEATS** page with Fly Mode,
  One-Hit Kill, God Mode, Infinite Ammo, Super Speed and No Recoil toggles,
  plus Heal + Refill, Kill All Enemies, Reset Cheats and Back.
  - Fly is a collision-free 3D controller (`WASD` + mouse, `Space` up, `Ctrl`
    down, `Shift` 2.4× boost, clamped to map bounds and `y <= 120`); entering
    cancels momentum, leaving calls `Phys_TeleportPlayer` so the physics
    capsule syncs to where you landed.
  - One-hit kill forces the hit zone to `HIT_HEAD` and lethal damage; a
    helmet still pops and counts toward `helmetPops`, then the enemy dies and
    the hit counts as a headshot.
  - God mode tops up `spawnProtect` each frame; infinite ammo skips magazine
    decrement; no recoil skips pitch/yaw/recoil-back; super speed sets
    `Player.speedMul` to 1.85 (new field applied in `Player_Update`).
  - Cheats are **solo-only**: the page renders `MULTIPLAYER - LOCKED`, refuses
    all changes, and `Game_Update` clears any active flags as soon as a net
    session is live.
- Fixed the pause-menu close log saying `single-player: world paused` when the
  world resumed, and corrected the cheat page fly hint (W/S move, mouse looks).
- Added `TestCheatState` (heal/reset/fly/net refusal/kill-all) and
  `TestOneHitKill` (normal helmet absorption vs one-hit helmet pop + kill) to
  `tests/test_projectiles.c`.
- Verified: `ninja`, `ninja nga_strike_mj`, `ninja nga_strike_debug`,
  `ninja check`, `ninja check-mj` all build/pass without warnings. Live Xephyr
  runs: sun shadows-off/on pixel diff showed the left sidewalk ~20 levels
  darker with shadows on; night test at a barrel lamp showed the lit pool and
  actor shadow with shadows enabled; single-player `Esc` froze the HUD timer at
  00:02 across four seconds; the cheat page toggled all six modes ON (HUD
  showed `SPAWN SHIELD` from god mode), Reset cleared them, fly climbed into
  the air, and closing the menu logged `world resumes`; a host+client pair
  (`--host 7788 --no-upnp` / `--join 127.0.0.1:7788`) connected, showed
  `MULTIPLAYER - LOCKED`, kept the match timer/health advancing while the menu
  was open, and logged no peer timeouts. Xephyr's software GL ran at 2–5 FPS,
  so real-GPU frame rate is still unmeasured (noted in TODO).
  Commit: `10d89af`.

## 2026-12-14

### GTA IV-style barrel explosions, flipbook fire and CC0 blasts

- Replaced the old sphere-stack barrel explosion with a layered, time-staged
  blast system (`Explosion` in `common.h`/`game.h`, `fx.c`/`fx.h`). Up to
  `MAX_EXPLOSIONS` (6) blasts can be active at once; each owns 10 additive fire
  puffs, 18 smoke/hot-smoke puffs, 12 ground-dust puffs, 18 tumbling debris
  chunks and 36 additive spark streaks.
- Added a **CC0 explosion flipbook** (`assets/fx_explosion.png`, 8×8 atlas,
  64 cells, 192 px cells) and a **CC0 blast sound** (`assets/explosion.mp3`)
  sourced through the browser from OpenGameArt while designing the effect.
  Original files, authors, URLs, CC0 licence and modifications (resize, edge
  colour bleed to prevent black bilinear halos, four white-mask cells, frame
  range) are documented in [`assets/CREDITS.md`](assets/CREDITS.md). GTA Wiki
  and GTA fandom pages returned HTTP 403 to the browser, so the visual target
  was built from general GTA IV knowledge plus the CC0 reference frames; no
  Rockstar/GTA assets were downloaded or used.
- New explosion render pipeline in `FX_DrawExplosions`:
  - a 60-frame hero flipbook (white flash → rolling orange fireball → black
    smoke → wisps) expanding and rising over ~2.5 s;
  - additive fire puffs over the smoke for a rolling, bloomed fireball plus a
    short white-hot core and warm glow flash;
  - buoyant, sorted alpha-blended smoke billboards that thicken and drift up,
    with warm-tinted mask puffs underlighting the early smoke;
  - a flat ground dust collar (`DrawGroundRing`) and a fast additive shockwave
    ring, using a generated blotchy ring texture;
  - opaque, spinning, bouncing 3D debris chunks drawn before the transparent
    pass so smoke layers correctly, with hot metal/crust colours cooling over
    time;
  - additive ember streaks with bright tips and gravity/bounce;
  - stronger blast light (`BOOM_LIGHT_TIME` 0.85 s): white-hot at ignition then
    a decaying, flickering orange point light with a wider radius;
  - a brief distance-attenuated screen-space white-amber flash (drawn after
    the viewmodel, before the HUD) and a larger 2.1 m blast scorch decal.
- Replaced the spherical explosion decal with a flat procedural soot texture
  (`MakeScorchTex`) for large decals (`size >= 0.8 m`); small bullet/blood
  decals stay spherical so they still read on walls.
- `Audio_PlayExplosion` now plays the CC0 `explosion.mp3` one-shot at full
  pitch and volume and falls back to the previous pitched sniper + AKR layers
  if the file is missing. All audio loading still goes through
  `LoadSoundSafe` and silent fallback.
- Missing `fx_explosion.png` falls back to a generated soft-puff atlas; the
  atlas loader logs its dimensions/frame count, and `FX_LoadAssets` /
  `FX_UnloadAssets` tie texture lifetime to `Game_Init` / `Game_Unload`.
- Added `TestExplosionLifecycle` to `tests/test_projectiles.c`: verifies pool
  starts empty, spawn fills fire/smoke/debris/sparks, explosion expires after
  its lifetime, overfilling keeps exactly `MAX_EXPLOSIONS` active slots, and
  origins/velocities stay finite.
- Verified: `ninja`, `ninja nga_strike_mj`, `ninja check`, `ninja check-mj`
  all pass. Live Xephyr session on Classic (`--no-ai`, fov 80 for a
  representative view) captured `nga_shot_*.png` frames at 3–5 FPS showing
  the initial ground light/flash, orange rolling fireball, debris and spark
  arcs, black smoke column, late smoke dissipation and soot mark; a second
  test fired two barrels back-to-back and confirmed both render together and
  the following frames restore normal alpha/depth state. A debug-only
  F9 slow-motion/F10 teleport-detonate hook was used for these captures and
  removed before rebuilding the release binaries. Xephyr logs the missing
  audio device (all sounds fall back there), so the MP3 path was verified by
  `LoadSoundSafe` file loading in the log, not by listening in Xephyr.
  Commit: `32c3433`.

### Random-city generation: office blocks, landmarks and interior mass

- Added two designed site kinds. **Office block (kind 9)** is a solid mid-rise
  building with a window grid, ground-floor doors, a rear crate yard, a
  forecourt, entrance canopy, planters and a low forecourt wall. **Landmark
  (kind 10)** is a stepped stone tower with a glass observation band, a mast and
  a red beacon, standing in an open plaza.
- **RANDOM 100** now forces the centre block to kind 10, giving every small city
  a fixed orientation point. **RANDOM 256** builds a roundabout monument at the
  central road intersection instead (with a clear ring of road around it), and
  fills each 46 m superblock with two or three solid mid-rise buildings at the
  diagonals plus rooftop units. The perimeter site keeps its gates and cover, so
  the large map now reads as a built-up city rather than a grid of empty walled
  yards.
- `SiteKindFor` now picks from all ten gameplay kinds; the old compact kind 8 is
  only the last-resort fallback and is never selected directly. Site retries
  rotate through other kinds deterministically, and the fallback records kind 8
  only if it actually places geometry.
- `RANDOM 256` enemy spawns are rotated per seed instead of always using the
  same four corners. The safe-open fallback now clears stale site metadata and
  rebuilds its boxes, barrels, pickups and lamps instead of leaving a half-built
  city behind.
- City presentation: sidewalk/curb props and trees in planters, zebra crossings
  on internal intersections, ground-floor doors and denser window grids on
  solid buildings, floor bands every 2.8 m (up to 8 window rows/columns), and
  concrete caps on low compound walls so shadowed faces read as storeys instead
  of one flat slab.

### World-gen bugs found and fixed during verification

- **Kind 9 was never selected.** Its rear crate stack was offset by `0.90*hz`
  from the building centre, which buried the inner half of every crate inside
  the building and failed the self-overlap test on every attempt. The stack now
  sits fully outside the rear face.
- **Intentional contact failed the self-overlap test.** Roof lips, canopies and
  rooftop units share faces exactly; float rounding turned some shared faces
  into `1e-7 m` intersections. Intra-plan checks now allow a 2 cm negative
  tolerance while still rejecting real overlaps.
- **Office forecourt was too narrow for the nav grid.** The 1.3 m gaps beside
  the forecourt wall left a loot pickup physically reachable but isolated in the
  2 m nav cells. Planters were moved outward and the wall span shortened, giving
  a >2.5 m walkable entrance.
- **Office rear loot sat inside the footprint** at `0.92*hz`; it is now placed
  outside the rear face.
- **Nav line-of-sight skipped the target endpoint**, so smoothed paths could end
  inside an occupied clearance cell. `NavSegmentClear` now samples the endpoint.
- Updated the six fixed layout hashes and the kind limits in `tests/test_world.c`
  and `tests/test_sites.c`; `test_sites` now requires kinds 0–7 and 9, requires
  kind 10 on the small map, and asserts that fallback kind 8 is never used.

### Staged, Call-of-Duty-style reload animation

- Replaced the single reload blend with two normalised timelines: **tactical**
  (`0.05, 0.14, 0.20, 0.32, 0.44, 0.56, 0.74, 0.81, 0.87`) and **empty**
  (`0.03, 0.10, 0.16, 0.27, 0.38, 0.49, 0.64, 0.70, 0.75, 0.81, 0.90, 0.96`).
  Empty reloads are 1.25× longer and use the extra time for a real charge.
- Reload beats now read as: support hand reaches the magazine, pulls the old
  magazine clear and drops it with a tumble, goes to the belt, carries a fully
  modelled fresh magazine visibly back to the well, inserts it, slaps the
  baseplate home, then (empty only) racks the pistol slide, cycles the AKR
  charging handle or runs the sniper bolt. Tactical reloads return to the grip
  without charging.
- Added procedural magazine models (`DrawPistolMag`, `DrawAKRMag`,
  `DrawSniperMag`) and a tumbling dropped-mag draw, instead of reusing a
  detached baseplate prop.
- Seat and charge crossing events now fire the corresponding click sounds; the
  HUD stages the reload as `MAG OUT` / `MAG IN` / `SEATING` / `CHARGING` with an
  `EMPTY RELOAD` / `TACTICAL RELOAD` label and a seat marker on the progress
  bar. `UI_DrawHUD` takes the empty-reload flag so the labels match the
  timeline.

### Verification

- `ninja`, `ninja nga_strike_mj`, `ninja check` and `ninja check-mj` all pass.
  Fixed hashes: `random100` seeds 1/42/123456789 =
  `98ab7d20fd70a906` / `f689dce1eef45fca` / `ce5820a15ae31d0c`;
  `random256` = `c585d071a248d2c2` / `da4c56e3d2e456ec` / `0dfde34a4827eb3b`.
- 2,000-seed scan per random mode: zero missing sites, zero sites with fewer
  than two boxes, zero blocked player/enemy spawns and zero nav-unreachable
  spawns, barrels, pickups or lamps. `random100` boxes range 116–154;
  `random256` 263–346. Kinds 0–9 all appear; kind 8 never does. Minimum
  spawn-to-box distance 2.50 m (100) and 12.57 m (256).
- Xephyr captures verified the office facade, the centre landmark, the 256
  mid-rise skyline/zebra crossings and the reload stages (`MAG OUT`, `MAG IN`,
  `SEATING`, `CHARGING`). The capture build temporarily forced an empty reload,
  slowed the clock and raised the delta-time cap; all capture-only patches were
  removed before the final build and tests. Xephyr runs at 4–6 FPS, so stage
  timing was checked by holding keys and sampling screenshots rather than
  frame-perfect capture.
- Local `nga.cfg` remains uncommitted.
- Committed as `3a6602c` and pushed to `main`.

## 2026-12-12

### HUD and settings-board layout

- Replaced the old top-left health bar plus kills block and the stacked
  bottom-right ammo text with three anchored panels. The top-left match strip
  shows kills, score, timer and the live map name; the bottom-left vitals panel
  shows a large health number, STABLE/WOUNDED/CRITICAL state, a 16-segment bar
  and a spawn-shield countdown. The bottom-right weapon block adds three slot
  tabs with ammo-state underlines, a large magazine/reserve readout, a magazine
  fill bar and a staged reload bar (MAG OUT / MAG IN / CHARGING).
- Moved the frame-time readout to a backed-off plate at the top right so it
  stays legible over the sky, centered and shortened the controls strip, and
  gave the crosshair a dark outline plus reticle dot for readability on bright
  concrete.
- Rebuilt the pause/settings menu as a two-column board (920×500 at 720p):
  `SYSTEM` (resolution, fullscreen, VSYNC, shadows, FOV, sensitivity, volume,
  point lights) and `MATCH` (fog, world, new map, copy seed, AI, infighting,
  resume/quit). The header shows FPS/frame time and the live map with its box
  count (Classic) or seed (random); multiplayer adds a `LIVE` badge and
  `WORLD LIVE` footer. Keyboard selection order and mouse half-row adjustment
  still behave as before.
- Added a `worldName` argument to `UI_DrawHUD` so the map tag follows the live
  world instead of hard-coding a label.
- Verified with `ninja`, `ninja nga_strike_mj`, `ninja check` and
  `ninja check-mj`. Xephyr captures show pistol 11/96 and AKR 29/180, the AKR
  reload panel, volume changed to 95% by clicking the left half of the VOLUME
  row (then restored), and a host/join pair opening and closing both menus with
  no peer timeouts. The local `nga.cfg` sensitivity was restored to `0.0030`
  after the input test.

### F12 screenshot duplicate fix

- Xephyr verification exposed that raylib's `EndDrawing()` has its own
  `SUPPORT_SCREEN_CAPTURE` F12 handler, so every press also wrote
  `screenshotNNN.png` next to the game's `nga_shot_NNN.png`. `main.c` now
  removes that duplicate after exporting the custom file; a fresh run produces
  exactly one `nga_shot_000.png` per press.

### Classic arena rework

- Replaced the old ad-hoc Classic layout with a fixed, point-symmetric 100 m
  arena. Four edge spawns face a central signal tower: a 3.2 m concrete column,
  a 4.6 m glass observation deck with a railing, a mast and a pulsing red
  beacon. Two wooden hangars (north-west and south-east) open toward the centre
  through 4 m doors and have shaded interiors with crate stacks. The other two
  corners are container yards with an L of blue/red shipping containers,
  stacked crates, dumpsters and low barriers.
- Broke up the four centre lanes with staggered concrete cover, added sandbag
  corners around the tower, and replaced the single block in front of each
  spawn with two flanking barriers so the spawn view runs straight to the
  tower instead of into a blank wall.
- Kept four player spawns, six enemy spawns, six barrels, eight pickups, four
  street lamps and two wall floods, all re-placed for symmetry and reachability.
  The new layout hash is `365ac7cc080d5da9` with 69 boxes (was
  `b15336a866fa6517` / 92 boxes); `tests/test_world.c` was updated and still
  verifies seed independence, the fixed hash, nav construction and the
  spawn→`(20, -20)` path.
- Dropped the old south outpost, raised platform, stairs and railings; the
  platform's elevated pickup was the only loot that required a jump. The tower
  deck is presentation only and has no loot.
- Extended the box window decorator to walls that run along Z as well as X, so
  the hangars' side facades (and long city walls) get lit panes on the face
  they present to the street instead of a blank wall.
- Verified with `ninja`, `ninja tests/test_world` and live Xephyr captures from
  the north spawn and roughly 18 m forward (`--no-ai --world classic`, F12).
  The tower, hangars, lamps and lane barriers all render in place with no
  missing or floating geometry.

### Detailed weapon viewmodels, articulated hands and first-person animation

- Rebuilt all three first-person weapons in `weapon.c` from single blocks into
  layered procedural models:
  - **Pistol** — frame, stepped grip with checkering, reciprocating slide with
    serrations/ejection port, sights, hammer, trigger and guard, trigger pull,
    magazine/baseplate, brass ejection and a layered muzzle flash.
  - **AKR** — receiver and top cover, wooden stock/comb, pistol grip, curved
    magazine with ribs, trigger group, gas tube, wooden handguards, front sight
    ears and protected post, charging handle/bolt carrier, slant brake, and a
    cycling bolt plus brass after each shot.
  - **Sniper** — full stock with cheek riser and recoil pad, receiver/rail,
    detachable box magazine, long barrel with brake, folded bipod, scope with
    bells/rings/turrets/lens and a cycling bolt handle after each shot.
- Added blocky articulated hands (`HandSpec`): palm, four two-segment wrapped
  fingers with nails, two-segment thumb, bare wrist, rolled cuff and sleeve.
  Both hands are posed per weapon instead of being single cubes.
- Established a single sight-line convention: every gun is modelled with its
  rear sight notch / scope optical axis on local `(x=0, y=0)`. Hip and ADS
  anchors live in `Weapon_DrawViewmodel`; ADS places that local origin on the
  camera axis, so the crosshair is the true point of aim. The sniper scope is
  modelled on the same axis.
- Added per-weapon hip/ADS anchors and animation pivots around the grip:
  breathing, strafing roll, sprint low-ready, reload lift/roll, magazine-seat
  jolt, recoil kick and a switch raise driven by a new `switchT` argument.
- Reloads now represent the magazine: the old mag drops out, the support hand
  travels to the belt, returns with a fresh mag and seats it; the rifle/sniper
  also cycle the bolt/charging handle and the pistol racks the slide. The
  sniper's right hand leaves the grip to work the bolt. Firing drives the
  pistol slide and the AKR bolt.
- Fixed the ADS sight picture. The AKR's cheek comb sat above the sight line
  and its buttpad was 18 cm tall, so ADS filled the screen with a black block;
  the AKR/Sniper stock sections were lowered, slimmed and given dark-wood
  recoil pads. The AKR stock is skipped at full ADS (the eye is level with the
  receiver, so the stock would otherwise clip into the view).
- Fixed the reload hand disappearing. The old reload pose dipped the gun and
  sent the support hand 0.5–1.0 m below the sight line, entirely off-screen at
  the hip anchor. The reload pose now lifts the gun 0.22 m toward the chest,
  rolls the mag well into view and shortens the hand's downstroke.
- Gave the viewmodel a fixed 62° FOV instead of matching the world ADS FOV.
  Matching 70° → 48° for the AKR magnified the stock into the camera; keeping
  the weapon projection fixed makes ADS a world zoom without ballooning the
  gun, and lets the sights stay on the crosshair.
- Pulled the pistol back to correct its apparent size. At the fixed 62° FOV the
  pistol still filled more screen than the AKR, so its hip anchor moved from
  `(0.28, -0.30, -1.14)` to `(0.355, -0.381, -1.45)` and its ADS anchor from
  `(0, 0, -0.86)` to `(0, 0, -1.10)`. X/Y were scaled with Z to keep the same
  screen placement while shrinking the model; the sights still project onto
  the crosshair.
- Sprint now swings the muzzle outboard by 26°, so the low-ready shows the
  rifle in profile instead of pointing its buttpad at the camera.
- Verification: `ninja`, `ninja nga_strike_mj`, `ninja check` and
  `ninja check-mj` all pass. Live Xephyr screenshots (`--no-ai --world classic`,
  F12) covered pistol/AKR/sniper hip, pistol/AKR ADS, scoped sniper, AKR
  sprint, and all three mid-reload poses. Follow-up fixes from those shots:
  AKR ADS stock occlusion, oversized buttpads, off-screen reload hand, the
  sprint buttpad wall, and pistol scale. Note: simulated top-row keys need raw X keycodes (10,
  11, 12) under Xephyr — `XKeysymToKeycode` returns keypad codes for the
  keysyms; XTest relative mouse motion still cannot turn the camera. Testing a
  reload requires firing first, because pressing `R` with a full magazine is
  ignored.

## 2026-12-06

### Lighting v4: map-scale sun shadows, sky sun and atmosphere

- Fixed sun shadows disappearing on large maps. `Shadow_SetWorldLimit` now
  tells the shadow system the playable half-extent; the light volume follows
  the player up to that limit instead of clamping at ±38 m, and widens its
  ortho box from 46 m to 58 m on maps whose half-extent exceeds 80 m (the
  256 m city). Classic keeps the tighter, higher-detail box.
- Reworked the lit shader: slope-scaled sun bias (crisper contact shadows,
  less self-shadowing on grazing surfaces), a soft fade at the shadow-volume
  edge, contact AO on walls near the ground, Blinn specular on lamp pools,
  ground-hugging height fog, warm forward scattering toward the sun, and
  per-pixel dithering to break 8-bit banding. Sun/ambient colours were retuned
  for the new contrast.
- `F6` now only turns shadow sampling off. Sun, ambient and point lighting stay
  on, so the world no longer collapses to flat unlit vertex colours when
  shadows are disabled. Lamp shadow lookups are also suppressed while off.
- The sky dome now receives `sunDir` and shades a warm halo toward the sun.
  The sun disc and its radial bloom are placed at `camPos + sunDir*300`, so
  the visible sun agrees with the shadow direction on every map size. The old
  fixed `limit * 1.75` position drifted off the light direction on 256 m maps,
  and the stacked additive spheres that produced hard bullseye rings were
  replaced with one soft generated glow sprite.
- Moved the key light from north-east `(90,70,-90)` to south-west
  `(-90,70,90)`. The Classic spawn faces north, so the old sun backlit every
  wall in view and cast shadows away from the camera. The new three-quarter
  angle lights the road-facing walls and throws readable shadows across the
  street; the large-map spawns keep their existing palette.
- Added a one-line startup log with shadow availability/quality/map size and a
  log line when `F6` toggles shadows.
- Verification: `ninja`, `ninja nga_strike_mj`, `ninja check` and
  `ninja check-mj` all pass. Live screenshots on Classic with shadows on/off
  confirm cast shadows on the sidewalk, trees, barrel and the right-hand
  building while the lit shading stays intact with shadows off. A temporary
  `F7` shadow-map dump (removed before commit) confirmed buildings and trees
  are present in the packed depth map and that probe UVs/depths line up.
  Camera mouse injection remains unusable in Xephyr, so sun-facing views were
  judged from the spawn view rather than an interactive turn.

### Physics polish and test-harness fixes found during live smoke testing

- Added a MuJoCo step assist. Slide-jointed capsules cannot climb the low
  curbs and crates the kinematic controller walks over, so `phys_try_step`
  probes for a flat ledge under the step-height limit, verifies headroom and
  lifts the capsule. Tall walls fail the clear-ray check and still block.
  `tests/test_physworld.c` now builds a curb and checks the capsule climbs it,
  crosses it and drops back to the ground (`ninja check-mj` passes).
- Fixed the camera snapping down on launch or when the window regained focus.
  The first mouse delta after the cursor is grabbed, and any warp-sized delta,
  is ignored (`Game.mousePrimed`); the flag resets when the menu releases the
  cursor. This was found while taking live screenshots.
- F12 now writes exactly one PNG. raylib's `TakeScreenshot` was also emitting a
  default `screenshotNNN.png`, so the handler uses `LoadImageFromScreen` +
  `ExportImage` directly. `.gitignore` covers both screenshot patterns.
- Live-input note: injecting XTest events into the desktop session proved
  unreliable because it competes with real keyboard focus (menu/fullscreen
  toggles and phantom WASD/weapon keys). The test instance was stopped and
  focus returned to the desktop; verification now relies on the headless
  regression tests plus a real manual session. No gameplay input is injected
  by the test suite.

## 2026-12-05

### Native MuJoCo character physics, shootable ragdolls and projectile ballistics

#### Optional MuJoCo dependency

- Added `tools/fetch_mujoco.sh`, pinned to MuJoCo 4.0.1 with per-architecture
  SHA-256 checks. It populates `third_party/mujoco/` (ignored by git).
- The default `nga_strike` build still compiles `ragdoll.c` and `physworld.c`
  as no-op stubs and needs no MuJoCo. `ninja nga_strike_mj` links the real
  library and enables ragdolls plus native character physics.
- Documented the fetch/build path in `README.md`; no MuJoCo binaries or
  `third_party/` content are committed.

#### Live player physics (`physworld.c/h`)

- Added a separate MuJoCo model for live characters: an upright capsule with
  three slide joints (X/Y/Z), static map collision boxes and a ground plane.
  The model uses `implicitfast`, a 2 ms timestep and gravity `-25` so the game
  and MuJoCo share the same fall feel.
- `Player_Update` now takes a `PhysWorld*`. With physics available, MuJoCo owns
  acceleration, sliding, gravity, jump impulses and collision; the legacy
  kinematic controller remains the dependency-free fallback.
- Game-side teleports (spawn, respawn, net correction) are detected by a
  position mismatch greater than 1.5 m and pushed into the physics model.
  Map regeneration rebuilds the model while preserving slot counts.
- Added `Player_Jump`, `jumpRequested`, grounded ray checks, map-limit clamping
  and a fall-out-of-world reset. Only local player slot 0 is wired today; the
  model already allocates enemy capsules for a later pass.
- `Phys_RaycastPlayers` exposes the live capsule to projectile code.

#### Shootable cosmetic ragdolls

- Added an 8-slot MuJoCo ragdoll world with a 15-part body, hinge limits,
  damping and cosmetic-only authority (no damage, score, hitbox or AI power).
- Added `Ragdoll_Raycast` and `Ragdoll_ApplyImpulse`. Bullets can hit corpses,
  spawn blood/decals and shove the nearest body part without changing gameplay
  state.
- Fixed two rendering/geometry mismatches found while wiring the raycast:
  capsule limbs were drawn with zero thickness on one axis, and the raycast
  frame did not use the same `RAG_Q_M` transform as `Ragdoll_Draw`. Ray hits
  now line up with what is on screen.
- Verified ragdolls still expire after 8 s, recycle slots, survive extreme
  impulses and do not tunnel through the test map.

#### Projectile ballistics

- Replaced the instant hitscan resolve with a 64-projectile pool. Each bullet
  keeps its own position, velocity, damage, range and weapon id; movement is
  swept per frame so 560–900 m/s rounds cannot tunnel through thin geometry.
- Bullets collide with map boxes, the ground plane, enemies, remote peers,
  barrels and corpses. The old damage/zone/net code now runs at the moment of
  impact, so host/client damage ownership is unchanged.
- Added per-weapon muzzle velocity (pistol 320, AKR 560, sniper 900 m/s) and a
  reduced bullet gravity of `-4` m/s². Full gravity made pistol shots at 90 m
  drop almost 40 cm and fight the crosshair.
- Bullets draw a short moving streak plus a tracer from the weapon muzzle on
  impact/expiry. World and corpse hits leave decals; enemy hits keep the
  existing blood, damage-number and hit-marker feedback.

#### Diagnostics and tests

- Added `F12` screenshot capture (`nga_shot_NNN.png`, ignored by git) because
  desktop capture cannot see the game's fullscreen GL surface on this machine.
- Added `tests/test_physworld.c` (stub + MuJoCo): model creation, settling,
  wall collision, jump/landing, capsule raycast and rebuild.
- Added `tests/test_projectiles.c` (stub + MuJoCo): body/head damage, wall
  shielding, ground impact, range expiry and corpse impulse. It includes
  `game.c` directly and runs without a window.
- Extended `tests/test_ragdoll.c` with raycast/impulse coverage and a
  shoot-the-corpse movement check.
- `ninja check` and `ninja check-mj` pass. `nga_strike` and `nga_strike_mj`
  both launch, initialize the selected physics path and run without errors
  (`nga_strike_mj` logs `PHYS: live model loaded (1 players, 0 enemies, 92
  boxes)` on Classic).

## 2026-10-25

### Layout verification, bot unstuck navigation, seed sharing and in-repo tests

#### Layout identity and host/client verification

- Added `World_LayoutHash`, a 64-bit FNV-1a checksum over the gameplay-relevant
  layout: mode, seed, playable limit, every collision box center/half-extent,
  all player and enemy spawns, barrels, pickups with their types, street and
  accent lamps, site kinds/count and the city grid metadata. Cosmetic colours
  are deliberately excluded. The hash is logged for every generated map, live
  remap and remote map.
- Added `worldHash` to `PktWelcome` and `PktSnapshot`; `Net_SetWorld` now carries
  it. Clients record the host hash when connecting and compare it after
  generating the host's mode/seed/epoch. A match logs the same hash on both
  sides; a mismatch logs `REMOTE MAP HASH MISMATCH` with both values and feeds
  `MAP HASH MISMATCH` to the client overlay. A hash-only difference also counts
  as a world change, so a client rebuilds even when mode/seed/epoch match.
- This changes the UDP wire format. Old and new binaries are **not compatible**;
  rebuild the host and every client together.

#### Pending world selection and restart fix

- Added `Game.nextWorldMode`. The **`WORLD (NEXT MAP)`** row now only stages a
  selection: it displays `(PENDING)` and leaves the live map and `nga.cfg`
  untouched until **`NEW MAP`** is confirmed. Previously changing the row wrote
  `world` to the config immediately, so a restart without regenerating could
  load a different map from the one that had been on screen.
- **`NEW MAP`** now consumes the pending mode, generates the new seed, saves the
  active mode/seed, advances the epoch and resets the round. A pending selection
  that was never applied is intentionally discarded on restart.
- Added **`COPY MAP SEED`** to the menu (after `NEW MAP`). It copies the current
  random map's numeric seed to the system clipboard and logs
  `MAP SEED <n> copied to clipboard`. Classic has no seed and reports
  `MAP SEED: classic layout has no seed` instead of copying a misleading value.
  In multiplayer the action also feeds `MAP SEED COPIED` / `CLASSIC MAP - NO SEED`.
- Verified the restart rule with a clean temp config: started `random100` seed
  `42` (hash `f647d74a35fa8bf6`), selected `RANDOM 256` which showed
  `(PENDING)`, confirmed `nga.cfg` stayed `world 1` / `worldseed 42` and no
  `NEW MAP` was logged, quit through the menu, then relaunched. The second run
  generated `random100` seed `42` again with the same hash, logged no
  `NEW MAP`, and the menu showed `RANDOM 100` with no pending marker and
  `COPY MAP SEED - 42`.
- Verified seed sharing on a live `random256` seed `1600455712`
  (hash `6023b67dacd06ba7`): `COPY MAP SEED` put `1600455712` on the clipboard,
  and restarting with `--world random256 --seed 1600455712` reproduced the same
  hash.

#### Bot stuck instrumentation and coarse A* fallback

- Added a 128×128 walkability raster to every `WorldMap` (`navCell` is 0.75 m
  on the 100 map and 2 m on the 256 map). It is rasterized directly from
  collision boxes with a 0.38 m body radius, ignores overhead roofs/canopies,
  and is rebuilt with the map; it is never serialized.
- Added `World_NavPath`: 8-way A* with no diagonal corner cutting, nearest-open
  cell snapping, line-of-sight path smoothing and a 96-waypoint cap. The path
  excludes the start and ends at the goal when that point is clear.
- Bots still use local steering and wall-following first. If a bot moves less
  than 22% of its expected step for 1.25 s, it logs `AI STUCK` (throttled to once
  per 4 s), requests an A* path to its last-seen/known goal and follows the
  smoothed waypoints. It repaths after 1.2 s, drops the path when it gains a
  firing solution or enters cover/death, and only overrides the normal chase
  wish while it has no firing solution, preserving combat strafing. A debug
  `AI NAV` line reports the path target and waypoint count.
- Verified with `tests/test_enemy_nav`: a bot facing a dead-end corridor logs
  `AI STUCK: bot 0 ... 1.27s nav=none`, activates the fallback, follows 3
  waypoints and reaches `z=-6.9` behind the wall; an open-field bot moves 1.68 m
  without ever requesting navigation.

#### In-repo regression suite

- Added four test binaries under `tests/` (no `/tmp` dependencies):
  `test_world`, `test_sites`, `test_settings` and `test_enemy_nav`, plus
  `tests/run_tests.sh`. `ninja check` builds and runs all four; `ninja clean`
  removes their binaries and the sentinel. Added `-I.` to the build flags so the
  tests compile from the repo layout. Added `.gitignore` entries for the debug
  binary, test binaries, sentinel and temporary test config.
- `test_world`: Classic hash is fixed at `b15336a866fa6517` and ignores the
  random seed; six fixed random hashes are checked (`random100` seeds 1, 42,
  123456789 and `random256` seeds 1, 42, 123456789); a 120-city sweep (60 per
  mode) checks deterministic regeneration, content bounds, pickup types,
  nav-grid density, BFS reachability of every spawn/loot/barrel/lamp, A* path
  waypoints and endpoints; seed 0 normalizes to seed 1; editing a collision box,
  pickup or player spawn changes the hash.
- `test_sites`: 80 seeds per mode (2000 sites total), every block receives a
  site, all kinds 0..7 appear, each site owns at least 7 low collision boxes,
  and site kinds are deterministic on regeneration.
- `test_settings`: defaults, float `sens`/`volume` and high-seed round-trip,
  missing/empty config, invalid-value sanitising, unknown keys and sparse files.
- `test_enemy_nav`: the dead-end and open-field cases above; it captures and
  asserts the `AI STUCK` log.
- `ninja check` passes all four tests. `test_world` and `test_enemy_nav` also
  pass under ASan+UBSan (`-fsanitize=address,undefined`) with no sanitizer
  errors; leak detection was left off because raylib keeps process-global state.
  Exact results: 120 deterministic city seeds OK; 720 small + 1280 large sites,
  observed minimum 7 boxes/site (the test asserts at least 2); settings
  round-trip OK; 223 nav frames / 3 waypoints in the dead end and 1.68 m of
  open-field movement without nav.

#### Network and playtest verification

- Host `--host 7788 --no-upnp --world random100 --seed 42` logged
  `layout hash=f647d74a35fa8bf6`; a client started on Classic, connected as id 2
  with `hash=f647d74a35fa8bf6`, generated the host map and logged
  `REMOTE MAP ... hash=f647d74a35fa8bf6`.
- Live host remap to `random256` seed `1194348036`, epoch 2 generated
  `layout hash=9d27a1377438f022`; the connected client applied the same epoch,
  seed and hash without reconnecting.
- A late-join client started on local `random100` seed `1`
  (hash `251345f5a3e7cbb1`), connected as id 3 and immediately applied the live
  `9d27a1377438f022` map. After the client was killed and timed out, it
  relaunched, reconnected as id 3 and again applied the same live map/hash.
- Earlier playtest: `--world random100 --seed 42` produced
  `f647d74a35fa8bf6`; `NEW MAP` from a pending `RANDOM 256` produced seed
  `1600455712`, epoch 2, hash `6023b67dacd06ba7`. All 16 menu rows fit at
  1280×720. `nga.cfg` was kept local and was not committed.

#### Test-process notes

- Synthetic XTEST key events were unreliable under Xwayland on this desktop:
  the first pending-restart attempt did not open the menu even with input focus
  on the game window. The test harness switched to direct X `SendEvent`
  key events, which reproduced normal menu navigation reliably.
- Multiple playtest windows were stacked at the same screen coordinates, so
  synthetic clicks/keys could hit the wrong instance. The host/client instances
  were stopped before the final restart test. The first host remap attempt
  clicked the wrong menu rows and did nothing; the corrected local coordinates
  (window-relative, not root-relative) produced the verified remap.
- `pgrep` briefly matched the shell wrapper instead of the game process; window
  lookup by `_NET_WM_PID` is the reliable way to target a specific instance.

## 2026-10-21

### Deterministic city maps, distinct AI guns, world sync and render culling

#### City generation (`CLASSIC` remains the default)

- Replaced the random scatter layout with a seeded, intentional road grid.
  `WORLD_RANDOM` (`world 1`, 100×100) now uses a 3×3 block grid and
  `WORLD_RANDOM_256` (`world 2`, 256×256) a 4×4 grid. Block centers, road
  widths, sidewalks, curbs, lane paint, perimeter roads and world bounds are
  defined per mode instead of being sprinkled at random.
- Every block gets a designed site chosen from eight builders: compound,
  warehouse, container yard, ruin, checkpoint, plaza, market and construction.
  Sites have walls and gate openings, interior cover and loot. A compact site
  exists only as a last-resort fallback.
- Added safe reserved zones around player spawns, site gates, loot, barrels and
  lamps; street furniture and decorative props are placed with collision and
  clearance checks. The old hardcoded arena pickups/barrels/lights now come from
  world metadata for both Classic and random maps.
- Generation is deterministic from `(mode, seed)`, validates site self-overlap,
  checks that all spawns/loot/barrels are reachable with a flood fill, retries
  other seeds/layouts on failure, and falls back to a bounded open arena with
  cover if a valid city cannot be produced. The fallback keeps the existing
  pickups/barrels reachable instead of leaving content inside deleted geometry.
- Fixed the container-yard centre loot dead zone by leaving the loading square
  open, so the centre pickup no longer sits inside a closed container ring.
- Added compact guardhouses, sidewalk/curb hierarchy, lamps, parked/abandoned
  cars, barriers, crates, grass/pebbles/rocks, and a boundary wall. All random
  prop geometry is integrated into the normal collision and shadow passes.

#### Site-coverage bug found during the 120-seed sweep

- Kinds `0` (compound) and `6` (market) were **never placed**. Their boxes were
  rejected by the self-overlap check because geometry touched by a floating
  point epsilon: the compound guardhouse roof sat exactly on the body top, and
  market canopies sat exactly on the stall back panels.
- The 100×100 layout exposed further fixed-size collisions: guardhouse versus
  crates/low wall, warehouse lean-to versus crates/wall, checkpoint sandbag
  versus its low wall, and plaza benches versus the fountain base.
- Fixed all of them with small, visually invisible clearances/repositioning.
  Site plans now pass 200 RNG seeds for both map sizes, and both site sweeps use
  all eight kinds with no compact fallback (kind 8).

#### AI weapons, reloads and city movement

- Enemy guns now have real profiles: assault rifle (25 m, 4.0 base damage),
  SMG (17 m, 2.7, fast 4–7 round bursts, pitched pistol crack), and marksman
  sniper (52 m, 16.0, slow single shots, sniper sound, no suppression fire).
  Aim time, cooldown, burst count and accuracy falloff differ by gun.
- Marksmen keep a preferred ~27 m lane instead of closing to SMG range. Bots
  lead strafing targets, become more accurate with sustained visibility and
  lose accuracy when moving, airborne, flinching or suppressed.
- Added magazine ammo, reload timers and a visible reload animation (gun tilt,
  magazine removal/insertion). The host simulates reloads and clients receive
  the same phase/mag values in enemy snapshots.
- Added obstacle steering/wall-follow probes and a stuck-timer side commitment
  so bots slide around city corners instead of pushing straight into walls.
  This is steering, not full pathfinding; see `TODO.md`.
- Fixed enemy gun/hand alignment by removing an extra weapon-space translation
  and applying recoil (`gunKick`) to the aim pose.
- Added enemy frustum/distance culling and a simpler distant model beyond 26 m;
  health bars are only drawn within 42 m. The full model remains for close
  fights and reload inspection.

#### World identity, live remaps and networking

- Added `worldMode`, `worldSeed` and `worldEpoch` to the host welcome and
  snapshots. Clients rebuild the host's current city (including on first
  connect) and apply a live remap when the epoch changes, without reconnecting.
- Added `Game_NewMap` host/single-player lifecycle: generate, increment epoch,
  save settings, rebake lamps and reset the round. **`NEW MAP (REGENERATE)`**
  requires a second confirmation within three seconds and is disabled on
  clients (`HOST ONLY`).
- Late joiners and reconnecting clients receive the live map and current epoch;
  their local `world`/`worldseed` settings are ignored while connected.
- Clients keep their locally generated enemy proxies hidden until host
  snapshots arrive, including after a remote map rebuild, so host-owned enemies
  never ghost at the wrong spawn points.
- The HUD hint is now `1/2/3 WEAPON`, and the menu row is
  `WORLD (NEXT MAP)` so changing it does not imply an immediate rebuild.
- Fixed stale map limits on player movement and client barrels/pickups being
  initialized from Classic coordinates.

#### Rendering and performance

- Random maps now use a lightweight sun-caster pass that draws the raw collision
  boxes, instead of re-running the full lit/decorated world into the shadow map.
  Classic retains its original full casters, so its look is unchanged.
- Added map-aware fog uniforms, city ground rendering that is independent of
  shadow quality, and a cheaper enemy LOD for long sightlines.
- Development-machine observations (1280×720, HIGH shadows, uncapped, Intel
  UHD): 256 map ~171 FPS with AI and ~170 without AI at spawn, 100 map ~144 FPS,
  Classic ~82 FPS; close-range combat ~136–154 FPS. These are observations, not
  guaranteed results on other hardware. Multiple simultaneous clients reduce
  FPS because they share the GPU.

#### Verification

- Release build: `ninja` (no warnings).
- Settings unit test: `world`/`worldseed` round-trip with float `sens`/`volume`
  passed; invalid `world 9`/`worldseed 0` sanitized to Classic/seed 1.
- Deterministic harness (120 seeds per mode): `FAILS 0`, no fallback warnings;
  100 map 9 sites / 8 pickups / 6 barrels / 4 lamps, boxes 109–135; 256 map
  16 sites / 20 pickups / 6 barrels / 4 lamps, boxes 209–246. Every seed's
  site count, site kind and enemy spawns were checked. Site-kind totals across
  both sweeps: `0:555 1:342 2:415 3:359 4:281 5:445 6:308 7:295`; no kind 8.
- Site builder self-overlap sweep: all kinds 0–8, 200 RNG seeds at both 23 m
  and 9.2 m site half-extents, zero failures.
- Single-player: menu opened, navigated to `NEW MAP`, first Enter armed,
  second Enter generated `mode=1 seed=85346002 epoch=2 (110 boxes)`, and
  Escape closed the menu and resumed the new layout; the window stayed
  1280×720 throughout.
- Live network test with host `--host 7777 --no-upnp` and client
  `--join 127.0.0.1:7777`: client started on a different local map and logged
  `REMOTE MAP mode=2 seed=777 epoch=1 (231 boxes)`; host then generated
  `NEW MAP mode=2 seed=1502055072 epoch=2 (223 boxes)` and the client logged
  the same seed/epoch/box count. Late join id 3 and reconnect id 4 both
  received `REMOTE MAP mode=2 seed=1502055072 epoch=2`. No peer timeouts.
- Visual/reload test at close range rendered ready, reload 30%, 55% and 85%
  poses for rifle, SMG and sniper; magazine and hand alignment remained
  attached. Gameplay captures confirmed enemy health bars and close-range AI.
- `nga.cfg` was backed up and restored after every automated run; it and the
  untracked `nga_strike_debug` binary are not part of this change.

#### Test-process notes

- `XGetImage` captures of overlapped game windows produced ghosted HUD text;
  unmapping/raising the target window produced clean captures. This is a
  screenshot-harness artifact, not a game HUD regression.
- One early automated remap run resized the host window to 1600×900 while the
  client was unmapped. It did not reproduce in two focused keyboard-only
  diagnostics or the final full network run (all stayed 1280×720); likely
  synthetic focus/pointer input. Left as an unconfirmed test-harness artifact.

#### Files

`world.c`, `world.h`, `enemy.c`, `enemy.h`, `game.c`, `game.h`, `net.c`,
`net.h`, `player.c`, `player.h`, `pickup.c`, `pickup.h`, `shadows.c`,
`shadows.h`, `settings.c`, `settings.h`, `ui.c`, `common.h`, `README.md`,
`TODO.md`, `CHANGELOG.md`.

### Optional bot infighting — `BOTS FIGHT EACH OTHER` — `40117b6`

- Added **BOTS FIGHT EACH OTHER** to the settings menu, persisted as
  `infighting` in `nga.cfg` and default OFF so existing matches behave exactly
  as before.
- When ON, host/single-player AI adds every living bot as a valid target (one
  fake `Player` stub per bot). A bot skips its own stub; target selection still
  picks the nearest visible opponent and uses the real enemy eye position for
  line-of-sight checks.
- Stub health loss is converted back into `Enemy_ApplyDamage` after
  `Enemy_UpdateAll`, so health, death, corpse/respawn timers and enemy snapshots
  stay authoritative. No network protocol change was needed.
- Bot-on-bot damage spawns blood; kills play the death sound, add a blood decal
  and log `AI infighting: bot N was killed by another bot`. Bot kills award no
  player score or kill-feed credit.
- Host/single-player control only: clients see `HOST` and changes are ignored,
  matching `AI ENEMIES`. The host can toggle infighting live.
- Design note: bots still pick the nearest visible target, so a nearby player can
  remain the focus; the setting makes other bots valid opponents rather than
  forcing bots to ignore players.
- Verification:
  - Settings round-trip including `infighting` passed.
  - Single-player idle 75 s: 246 bot-vs-bot damage events and 7 bot kills.
  - Host/client 40 s smoke test: two players connected, the host logged 5
    infighting kills, and neither side reported a timeout or silent-host error.
  - Single-player OFF 35 s: zero infighting logs.
  - Menu: single-player toggled off/on and persisted; the client-only run left
    the `HOST` row unchanged.
- Files: `settings.c`, `settings.h`, `ui.c`, `enemy.c`, `enemy.h`, `game.c`,
  `README.md`, `TODO.md`.

### Multiplayer live settings menu + settings persistence — `9a55b20`

- `Esc` now opens the settings overlay while hosting or joining. The match keeps
  running: the net pump, host simulation, AI and snapshots are never paused.
- While the overlay is open, local movement, look, fire, reload, jump and
  weapon-switch input is suppressed. The player stands idle and can still be
  shot — this is an online menu, not a pause.
- The overlay title is `SETTINGS (LIVE)` and the multiplayer HUD hint says
  `ESC MENU (LIVE)`.
- `AI ENEMIES` is host-only in multiplayer: clients see `HOST`, and attempts to
  change it are ignored. The host can toggle AI off/on live.
- Fixed `sens` and `volume` never reloading from `nga.cfg`: the old integer-first
  `sscanf` parsed the leading `0` of decimal values and skipped the float branch.
  Loading now parses a key/value pair and converts with `atoi`/`atof`.
- Verification:
  - Single-player: `Esc` logs `menu opened/closed (single-player: world paused)`.
  - Multiplayer: host and client menus both opened and stayed live for 12 s with
    no host peer timeout and no client “host silent” warning.
  - Host AI toggled off/on live (`AI enemies: off/on`) and persisted `ai`.
  - Client AI row logged no change and `ai` stayed `1`.
  - Host menu volume changed `0.500 → 0.550` and survived `nga.cfg` save/load.
  - Full int+float settings round-trip unit test passed.
  - Two-instance host/client connection smoke test passed.
- Files: `game.c`, `player.c`, `player.h`, `ui.c`, `settings.c`, `README.md`,
  `TODO.md`.

### AKR single-shot sound — `9ebe3c1`

- Replaced the 2.14 s / 14-shot AKR burst recording with a 94 ms single shot,
  matching the AKR's 105 ms fire interval. One shot per trigger pull.

### AI enemies toggle — `f665919`

- Added the persisted `AI ENEMIES` setting (`ai` in `nga.cfg`): off despawns all
  bots, clears corpses and stops spawning; on restores them on staggered
  respawn timers.
- Added `--no-ai` for bot-free host/client sessions. The host remains the AI
  authority; clients mirror host snapshots.

### Documentation policy

- Per the user's request, added this changelog and [`AGENTS.md`](AGENTS.md):
  going forward every change and event is documented, including tests, bugs and
  process decisions.
