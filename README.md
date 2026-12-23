# Nga-Strike

A fast-paced arena first-person shooter built from scratch in C with [raylib](https://www.raylib.com/).

Play solo against AI enemies, or jump into a LAN match with up to 4 players — co-op and PvP at the same time.

## Features

- **4 weapons** — semi-auto Pistol, automatic AKR, a hard-hitting scoped Sniper, and an 8-pellet pump Shotgun, each with its own damage, spread, recoil, ADS behavior, detailed first-person model and staged reload: the old magazine is pulled out and dropped, a fresh one is carried from the belt and seated with a slap, and only an empty reload racks the slide/bolt or charging handle.
- **Deterministic city maps** — a reworked classic arena with a central signal tower, mirrored hangars, container yards and lane cover, plus seeded **100×100** and **256×256** road-grid cities with blocks, sidewalks, zebra crossings, lane markings, ten site archetypes, safe spawns, reachable loot and a playable fallback layout.
- **Verified, shareable layouts** — every random city has a numeric seed and a 64-bit layout hash. Copy the seed from the menu or launch with `--world` / `--seed`; hosts send the hash so clients can verify they rebuilt the same city.
- **Enemy AI with personality** — patrol / chase / strafe / cover / flee behavior, three combat roles (assault, marksman, rusher), elite variants, melee charges with a visible wind-up, and helmets you can shoot off. Each role carries a distinct rifle, SMG or marksman sniper with its own range, cadence, sound and visible magazine reload. Bots steer and wall-follow around cover, and request a coarse A* path when local steering gets stuck.
- **Proper hit zones** — head, torso, leg, and helmet hitboxes with damage numbers, hitmarkers, and headshot streak bonuses.
- **Explosive barrels and hazard crates** — shoot barrels to clear a room. The blast is a layered GTA-style effect: a CC0 fire/smoke flipbook, additive rolling fire and glow, buoyant smoke, a ground dust collar and shockwave ring, tumbling metal debris, ember streaks, a strong flickering blast light, a brief screen flash and a flat soot scorch. They hurt you too. Red hazard crates detonate when destroyed and can chain barrels and each other. In LAN sessions crate transforms, health and respawns are host-authoritative and mirrored to clients; shots send validated hit requests to the host.
- **Pickups** — health and ammo crates that respawn on a timer. Random cities scatter them through sites and around the road network, and generation checks that every one is reachable.
- **Movement** — sprint, jump, a momentum slide (Ctrl while moving, with a canted viewmodel pose and dropped-legs animation), aim-down-sights with per-weapon world FOV and sensitivity, and a spawn shield after respawning. The first-person gun keeps its own fixed FOV, so the ADS world zoom does not balloon the model.
- **Rendering** — a forward lit lighting engine (off / low / high / ultra) with **real-time GPU sun shadows and per-pixel ray-traced lamp shadows**: every frame nearby blocker AABBs are rasterised into a 2048² sun depth map fitted to the camera frustum. LOW uses 4-tap rotated PCF; HIGH/ULTRA use percentage-closer soft shadows (Vogel-disk blocker search + contact-hardening penumbra) plus deterministic 2-ray contact AO, keeping contacts crisp while long shadows soften with blocker distance. Shadowed ambient is deepened and cooled with a small warm bounce, and AO darkens ambient/lamp fill while direct sun stays warm. Every barrel lamp, street lamp and accent flood traces one ray against the same blockers. Screen-space volumetric god rays ray-march the live sun shadow map at half resolution, radially blur toward the sun and additively composite before the viewmodel/HUD, fading at night. There are no cube atlases. Collision boxes, Classic tree canopies, barrels, enemies, remote players, ragdolls, crates and the local player body are uploaded each frame; people use split head/torso/legs boxes and ragdolls use pelvis/chest/head/thigh/shin boxes so actor shadows read as silhouettes rather than one solid rectangle. The barrel that owns a lamp is skipped so its own lid cannot swallow the pool. The engine also has GGX specular, hemisphere ambient, height/distance fog and filmic tone mapping. Also particles, tracers, bullet decals, layered barrel explosions and fully modelled first-person viewmodels with articulated hands, slide/bolt/reload/switch animation. The sky sun and its glow track the live sun, so the visible sun always matches the shadows. Bots outside the view frustum are culled and distant bots use a cheaper model.
- **Living sky** — a full day/night cycle with an east-west sun arc calibrated so 14:00 matches the original key light, a moonlit night (the light direction flips to the moon so shadows stay soft), palette-driven sky, horizon band, clouds, fog and ambient, a fading star field, and street/barrel lamps that brighten after dusk. The noon palette holds through 15:00 before golden hour ramps in. Toggle it, set the start hour and choose a 2/5/10/20-minute day in the MATCH settings page.
- **Runtime CPU dispatch** — bot target scoring uses AVX-512 VNNI when the CPU supports it, AVX2 otherwise, and a scalar reference always remains. Feature detection is runtime CPUID-based; the binary still runs on baseline x86-64.
- **HUD** — a top-left match strip (kills, score, timer and the live map name), a bottom-left vitals panel with a 16-segment health bar, wound state and spawn-shield countdown, and a bottom-right weapon block with ammo-state slot tabs, a large magazine/reserve readout, magazine bar and staged reload progress. Hitmarkers, headshot banners and directional damage indicators sit on top.
- **Deep settings** — a tabbed VIDEO/AUDIO/GAMEPLAY/MATCH menu with frame cap, MSAA, lamp shadows, god rays, fog density, brightness/contrast/saturation, crosshair styles, SFX gain and per-category mutes, hold-or-toggle ADS/sprint, ADS sensitivity, view bob/sway/shake/viewmodel gates, HUD/feedback switches, day/night cycle controls and a 2–6 bot count. Everything applies live except MSAA, which needs a restart; all defaults keep the original look and feel.

## Maps

Open **`WORLD (NEXT MAP)`** in the pause menu to choose the layout that the
next **`NEW MAP (REGENERATE)`** will build:

| Mode | Layout | Blocks / sites | Pickups | Perimeter |
| --- | --- | --- | --- | --- |
| **CLASSIC** (default) | Original open arena | — | 8 | — |
| **RANDOM 100** | 100×100 city grid | 3×3 / 9 designed sites | 8 target | Road ring at the edge |
| **RANDOM 256** | 256×256 city grid | 4×4 / 16 designed sites | 20 target | Road ring at the edge |

Each random city is built from a road grid with raised sidewalk pads, curbs,
zebra crossings, lane dashes, street lamps, side trees in planters and street
furniture, plus ten recurring site types: walled compounds, warehouses,
container yards, ruins, checkpoints, plazas, markets, construction sites,
solid office blocks and a stepped landmark monument. **RANDOM 100** places the
landmark in the centre block. **RANDOM 256** places a roundabout monument at the
central intersection, rotates its enemy spawns per seed, and fills every
superblock with mid-rise buildings around its perimeter site so the map reads as
a built-up city instead of empty walled yards. Spawn points, site gates, pickups,
barrels and decorative props are reserved and checked against the layout so they
do not spawn inside walls. A flood-fill connectivity check verifies that all
spawns, loot and barrels can be reached; if a layout cannot be made safe,
generation retries and ultimately falls back to a bounded open arena that
rebuilds its cover, barrels, pickups and lamps from scratch.

Generation is deterministic from the map mode and seed. The host sends the
seed, world epoch and a 64-bit layout hash with the welcome and snapshots, so
every connecting client builds the same city and can verify it. A matching hash
is logged on both sides; a mismatch logs `REMOTE MAP HASH MISMATCH` with the
host and local values and shows `MAP HASH MISMATCH` in the client feed. The
client keeps its locally generated layout after a mismatch, so run identical
builds on the host and every client.

Only the host or a single-player game can run **NEW MAP**; it asks for a second
press within three seconds, then resets scores, health, enemies, barrels and
pickups for everyone. Clients follow the host's new world, including players who
join late or reconnect. `world` and `worldseed` in `nga.cfg` record the active
mode and seed; relaunching with those values rebuilds the same deterministic
city.

**`WORLD (NEXT MAP)`** only stages a selection. It shows `(PENDING)` when it
differs from the live map and does not touch `nga.cfg` or the current city until
**NEW MAP** is confirmed. Quitting with a pending selection discards it; the next
launch restores the active map. **`COPY MAP SEED`** copies the live random map's
numeric seed to the clipboard (Classic has no seed), and the seed can be shared
with the startup overrides below.

### Classic arena

Classic is a fixed 100 m point-symmetric arena. Four edge spawns face a central
signal tower with a glass observation deck and a pulsing beacon. Wooden hangars
at north-west and south-east open toward the centre, while container yards,
crates and dumpsters fill the other two corners. Staggered concrete barriers
break the four centre lanes, and sandbag corners around the tower give close
cover. Spawn gates leave the centre line open while flanking cover protects each
spawn. The layout is fixed, so its hash ignores the random seed.

### Sharing a map seed

```sh
./nga_strike --world random100 --seed 42
./nga_strike --world random256 --seed 1600455712
```

`--world` accepts `classic` / `0`, `random100` / `random` / `100` / `1`, and
`random256` / `256` / `2`. `--seed` accepts `1`–`4294967295`; Classic ignores
the seed. Invalid values log a warning and keep `nga.cfg` unchanged. The
overrides work in single-player, host and client launches. The host's map is
always authoritative; a connecting client rebuilds the host's mode/seed/epoch
(and verifies the hash) regardless of its own `--world` / `--seed` values. The
overrides apply to the startup map and do not rewrite `nga.cfg` on their own;
the next settings save (for example, changing the volume) records the active
mode/seed.

The layout hash covers collision geometry, player/enemy spawns, barrels,
pickups and their types, lamps, site kinds and city-grid metadata. It is meant
to catch host/client generation differences, not to authenticate clients.

## Bot combat

All bots use the same movement and hitbox rules, but their guns are not
cosmetic:

| Role / gun | Range | Behaviour |
| --- | --- | --- |
| Assault / rifle | 25 m | 2–4 round bursts, medium cadence and damage |
| Rusher / SMG | 17 m | 4–7 round close-range bursts, faster and weaker hits |
| Marksman / sniper | 52 m | Single heavy shots, long aim time, prefers about 27 m and holds open lanes |

Bots lose accuracy with distance, lead strafing players, get
more accurate while they keep a target in view, and lose accuracy when moving,
airborne, flinching or suppressed. Every gun has a distinct sound. Reloading
is visible: the weapon lifts and rolls toward the chest, the magazine drops out,
the support hand returns with a fresh one and seats it, then the gun comes back
down; the same phases are sent to clients. Snipers do not use suppression fire.

Bots move with local steering and wall-following first. If a bot makes almost
no progress for 1.25 seconds it logs `AI STUCK`, requests a smoothed path from
the map's 128×128 coarse A* grid, and follows the waypoints until it has a
firing solution or reaches cover. The grid is rebuilt from static collision
geometry for each map; barrels, players and other dynamic objects are not part
of it. The fallback is a safety net for deep corners and offset gates, not a
full dynamic navigation mesh — see [`TODO.md`](TODO.md).

## Multiplayer (LAN & internet)

Up to **4 players** over a single UDP port (default **7777**), using a host-authoritative star topology — no dedicated server needed. It works on your LAN out of the box; for the internet the host opens its port automatically via UPnP (see below).

- The **host** runs the world simulation (enemies, barrels, pickups and destructible crates) and relays events; clients send their player state at 30 Hz and render everyone and everything else from host snapshots (20 Hz). Crate hits are sent to the host for authoritative damage and the host snapshot mirrors crate transforms, health and respawn state back to clients. The host also owns the current map mode, seed and world epoch; it sends a layout hash so clients rebuild the same deterministic city, verify it and follow live remaps.
- **Co-op and PvP in one mode** — everyone fights the same AI enemies, and players can damage each other. Watch your fire.
- **Optional bot infighting** — turn on **BOTS FIGHT EACH OTHER** and bots treat other bots as valid targets and damage them too. They still pick the nearest visible target, so a close player can remain the focus. Host-controlled in multiplayer.
- **Live settings menu** — `Esc` opens the tabbed VIDEO/AUDIO/GAMEPLAY/MATCH board during a match without pausing. The header shows FPS/frame time and the live map name, box count or seed. The host keeps simulating, clients keep sending state, and snapshots keep flowing; your character stands idle (and can still be shot) while it is open. Local video/audio/HUD changes apply immediately on both sides. On a client, **WORLD (NEXT MAP)**, **AI BOT COUNT**, **AI ENEMIES** and **BOTS FIGHT EACH OTHER** are host-controlled and shown as `HOST`; **NEW MAP** shows `HOST ONLY`.
- **Host-controlled world changes** — `NEW MAP` resets the round for everyone and generates a fresh seed. Clients apply the new seed/epoch and keep their connection. Late joiners and reconnecting players receive the host's current live world, not the map from their own `nga.cfg`.
- Kill feed, scoreboard, name tags, and per-player colors keep the match readable.
- Dead players respawn after 3 seconds with a brief spawn shield, at a spawn point that isn't occupied.
- Clients reconnect automatically if the host restarts; peers that go silent are dropped after ~10 s.

### Host a game

```sh
./nga_strike --host            # host on UDP port 7777 (also tries UPnP)
./nga_strike --host 9000       # host on a custom port
./nga_strike --host --no-upnp  # never touch the router (LAN-only)
./nga_strike --host --no-ai    # pure PvP: no AI bots spawn at all
```

### Join a game

```sh
./nga_strike --join 192.168.1.23           # join host at default port 7777
./nga_strike --join 192.168.1.23:9000      # custom port
./nga_strike --join 192.168.1.23 --name Ahmed
```

`--name NAME` sets the name shown in the kill feed, scoreboard and overhead tags.

AI bot enemies are simulated by the host. `--no-ai` starts that run with no bots
at all (useful for pure PvP). The saved **AI ENEMIES** setting sets the default
for future launches. The saved **BOTS FIGHT EACH OTHER** setting makes bots
target and damage each other as well as players; it is off by default and is
controlled by the host in multiplayer.

### Playing over the internet (UPnP)

When you host, the game automatically asks your router to forward its UDP port
(UPnP), so friends outside your LAN can join without manual configuration:

- On success it logs a ready-to-share command, e.g.
  `NET: internet friends can join with: nga_strike --join 203.0.113.5:7777`.
- The mapping is scoped tightly: only the game's one UDP port is touched, only
  while hosting, it carries a 2-hour lease that is refreshed hourly, and it is
  removed when you quit — a crash leaves at most the remaining lease.
- `--no-upnp` disables all of this. If your router has UPnP off, or you are
  behind CGNAT / double NAT, the game says so and stays LAN-only; in that case
  a manual port forward (UDP 7777) or a mesh VPN like Tailscale/ZeroTier works.
- Packets are only accepted from the address a player joined from, so an
  internet-exposed host cannot be tricked into acting on behalf of another
  player (no forged kicks, damage or kill events).

> **Firewall:** allow inbound UDP 7777 (or your chosen port) on the host machine
> and, if you forward manually, on the router.

Running with no flags starts single-player, exactly as before.

## Controls

| Input | Action |
| --- | --- |
| `W` `A` `S` `D` | Move |
| Mouse | Look |
| Left Click | Fire |
| Right Click | Aim down sights / scope |
| `Shift` | Sprint |
| `Space` | Jump |
| `R` | Reload |
| `1`-`4` / Mouse wheel | Switch weapon |
| `Esc` | Settings menu (single-player pauses the world; multiplayer keeps it running) |
| `Tab` / `1`-`4` | Switch settings pages (VIDEO / AUDIO / GAMEPLAY / MATCH) |
| `↑` `↓` / `W` `S` | Select a settings row |
| `←` `→` / `A` `D` | Change a value or toggle (toggles act once per press; hold only for sliders) |
| `Enter` | Activate a button or toggle the selected row |
| `C` | Cheats page in the pause menu (solo only) |
| `F6` | Toggle sun shadows (sun/ambient/point lighting stays on) |
| `F11` | Toggle fullscreen |
| `F12` | Save a screenshot as `nga_shot_NNN.png` |

## Building & Running

### Requirements

- A C99 compiler (`cc`, `gcc` or `clang`)
- [raylib](https://www.raylib.com/) installed system-wide (tested with 6.2.0)
- [miniupnpc](https://miniupnp.tuxfamily.org/) — for automatic UPnP port mapping
  when hosting over the internet (`miniupnpc` on Arch, `libminiupnpc-dev` on
  Debian/Ubuntu)
- [ninja](https://ninja-build.org/) (optional — see manual command below)
- Linux / POSIX (the netcode uses POSIX UDP sockets)

### Build

```sh
ninja                    # release build -> ./nga_strike (no external physics)
ninja nga_strike_debug   # -O0 -DDEBUG build with debug symbols
ninja check              # build + run the regression suite
./tests/run_tests.sh     # run already-built tests directly
ninja clean              # remove built binaries and test artifacts
```

Optional native physics build (live player collision + shootable ragdolls):

```sh
./tools/fetch_mujoco.sh  # downloads pinned MuJoCo 4.0.1 into third_party/
ninja nga_strike_mj      # -> ./nga_strike_mj
ninja check-mj           # MuJoCo ragdoll/physics/projectile tests
```

`ninja check` builds `tests/test_world`, `tests/test_sites`,
`tests/test_settings`, `tests/test_daynight`, `tests/test_ai_simd`,
`tests/test_enemy_nav`, `tests/test_ragdoll`, `tests/test_physworld` and
`tests/test_projectiles`, then runs them through `tests/run_tests.sh`. The
suite covers deterministic cities and fixed layout hashes, site coverage,
settings parsing/sanitising, day/night palettes and sun/moon arc, runtime
SIMD/scalar bot scoring, bot stuck/A* fallback, ragdoll lifetime, character
physics and the projectile damage pipeline. `check-mj` repeats the
physics-aware tests against the real MuJoCo library. Delete `tests/.check.ok` /
`tests/.check_mj.ok` (or run `ninja -t clean`) to force a rerun.

Or without ninja:

```sh
cc -Wall -Wextra -g -O2 -std=c99 -Isrc \
   src/main.c src/game/game.c src/player/player.c src/player/weapon.c \
   src/ai/enemy.c src/core/cpu.c src/ai/ai_simd.c src/world/pickup.c \
   src/core/audio.c src/world/world.c src/ui/ui.c src/world/daynight.c \
   src/render/fx.c src/render/damage_fx.c src/render/shadows.c \
   src/render/godrays.c src/core/settings.c src/net/net.c src/net/upnp.c \
   src/physics/ragdoll.c src/physics/physworld.c \
   -o nga_strike -lraylib -lm -lminiupnpc
```

### Run

```sh
./nga_strike       # dependency-free build: kinematic player, no ragdolls
./nga_strike_mj    # native MuJoCo player physics + shootable ragdolls
```

Run it **from the project directory**: `nga.cfg` is loaded relative to the working directory, sounds are searched in `assets/audio/` (with legacy fallbacks), and textures in `assets/images/`.

### Physics and ragdolls

- `nga_strike_mj` drives the local player through a MuJoCo capsule (slide
  joints, gravity, wall/curb collision, jumping). Low ledges up to 0.55 m are
  stepped onto automatically; taller walls still block. Spawn/respawn/network
  corrections are synced into the model automatically.
- Killed enemies and the local player spawn cosmetic ragdolls that persist for
  8 seconds and recycle a fixed slot pool. Ragdolls have no gameplay authority:
  they never deal damage, block bullets or affect score.
- Bullets are simulated projectiles, not hitscan. They travel at per-weapon
  speeds, arc slightly, and can hit walls, the ground, enemies, remote players,
  barrels and corpses. Corpse hits shove the body and leave blood; they do not
  create damage or score.
- The default `nga_strike` build keeps the original kinematic controller and
  compiles all physics calls as stubs, so it still builds and runs with only
  raylib + miniupnpc.

### Weapon viewmodels

- All three guns are layered procedural models: the pistol has a reciprocating
  slide and stepped checkered grip; the AKR has wooden furniture, a curved
  magazine, gas system, charging handle and protected iron sights; the sniper
  has a full stock, box magazine, folded bipod and a scope with bells, rings
  and turrets. Both hands are blocky articulated palms with four two-segment
  fingers, thumbs, bare wrists, cuffs and sleeves.
- Every model is authored with its sight line on local `(0, 0)`: the rear sight
  notch / scope optical axis sits exactly on the camera axis when aiming, so
  the crosshair is the real point of aim. The sniper swaps to its 2D scope
  overlay at full ADS.
- The viewmodel uses a fixed 62° FOV. The world ADS zoom (55° pistol, 48° AKR)
  changes the scene only; the gun keeps a stable size and does not balloon into
  the camera. The AKR stock is skipped at full ADS, where the eye is level with
  the receiver.
- Idle breathing, strafe roll, sprint low-ready, recoil, magazine-seat jolt and
  weapon-switch raise pivot around the grip. Firing cycles the pistol slide and
  AKR bolt; the sniper cycles its bolt after each shot. Reloads lift the gun
  into view and animate the magazine, support hand, slide/charging handle and
  the sniper's bolt hand.

### Explosion effects

Barrel blasts are built from several independent layers rather than one
particle type:

- a 60-frame CC0 flipbook (`assets/images/fx_explosion.png`) plays the hero blast:
  white flash, rolling orange fireball, black smoke and wisps;
- additive fire puffs and a short white-hot/warm glow flash bloom over the
  smoke, so the fireball keeps a hot core while the outer cloud darkens;
- alpha-blended smoke billboards are sorted back-to-front, rise buoyantly and
  fade over ~3-5 s; warm white-mask puffs underlight the early soot;
- a flat dust collar and a fast additive shockwave ring expand along the
  ground; a flat procedural soot decal marks the blast point;
- opaque 3D debris chunks tumble, arc and bounce with hot colours cooling to
  soot, while additive spark streaks and ember tips fly out under gravity;
- the blast point light is bright white-orange at ignition, then flickers and
  decays for 0.85 s; a brief screen-space white-amber flash and camera shake
  sell the impact when the blast is close.

The atlas and blast sound are CC0; see [`assets/CREDITS.md`](assets/CREDITS.md)
for authors, source URLs and the modifications made. If the atlas is missing
the game falls back to a generated soft-puff texture; if `explosion.mp3` is
missing it falls back to pitched shot samples. Both paths keep the default
build self-contained.

### Lighting and shadows

- The lighting engine is a forward lit shader driven by the day/night sun (or
  moon) with up to 24 point lights. The sun casts shadows through a **2048²
  GPU depth shadow map** fitted and texel-snapped to the camera frustum and
  re-rasterised every frame from nearby blockers; there are no cube atlases.
- **Sun filtering by quality:** **LOW** uses 4-tap rotated PCF; **HIGH/ULTRA**
  run percentage-closer soft shadows (PCSS): a Vogel-disk blocker search finds
  average blocker depth, then a Vogel penumbra filter widens with blocker
  distance (`blockerDist * 0.045 / worldPerTexel`, clamped 1.05..20/26 texels),
  so contacts stay crisp while long shadows melt softly. HIGH uses 8 blocker
  and 16 filter taps; ULTRA uses 12 and 25. Receiver depth is slope-corrected
  per tap and the map edge fades over 2% UV.
- **Contact AO** adds a deterministic 2-ray hemisphere test against the same
  BVH at HIGH (1.30 m reach) and ULTRA (1.85 m), darkening ambient and lamp
  fill (`amb *= mix(0.48, 1.0, aoVis)`, lamp fill `0.14*aoVis + 0.86*ndl`)
  without touching direct sun. Shadowed ambient is cooled sky fill plus a
  small warm bounce from sunlit surfaces, so shadows read deep and coloured
  rather than flat grey. The diffuse term uses `pow(ndl, 0.78)`.
- **Lamps** (barrel lamps warm orange, street lamps cool white, accent floods
  cyan/violet) still trace one ray per pixel against a per-frame SAH BVH packed
  into a 2×512 RGBA32F texture, only for receivers inside their radius. The
  barrel that owns a lamp is uploaded as sun-only, so it never shadows its own
  pool.
- **Volumetric god rays** (`src/render/godrays.[ch]`) resolve the MSAA default
  depth via `glBlitFramebuffer`, ray-march the live sun shadow map at half
  resolution (14/16/18 steps for LOW/HIGH/ULTRA), radially blur the light mask
  toward the sun and additively composite at full resolution before the
  viewmodel/HUD. They fade at night, below-horizon sun, facing away and near
  the screen edge; missing GL support or target allocation failure falls back
  cleanly to direct rendering.
- Blockers are refreshed every frame: nearby collision boxes, Classic tree
  trunks/canopies and the antenna beacon, plus barrels, enemies, remote
  players, ragdolls, crates and the local player body. People upload 4
  pose-fitted boxes (two legs, torso, head; facing/cover/walk aware), and
  ragdolls upload 7 boxes (pelvis, chest, head, thighs, shins) from their
  simulated poses. Moving actors therefore cast split silhouettes for both sun
  and lamp shadows instead of one solid rectangle.
- Lighting also includes GGX specular highlights, hemisphere sky/ground
  ambient, height/distance fog and filmic tone mapping with a warm key/cool
  fill balance. The blocky art style is unchanged: geometry is still
  flat-coloured boxes.
- `F6` (and the **Shadows: off** setting) removes sun shadow sampling, contact
  AO and god rays; sun, ambient and lamp lighting stay on, so turning shadows
  off does not flatten the world to unlit vertex colours.
- The sky dome, sun disc and glow are placed along the same light direction
  and palette used by the shadows, so the visible sun always matches them.

### Cheats

Press `C` in the pause menu (or click the **CHEATS** tab) to open the solo
sandbox page. Cheats are refused and shown as **LOCKED** while a LAN session is
active, and any active cheat is cleared automatically when a net session
starts.

| Cheat | Effect |
| --- | --- |
| Fly Mode | Collision-free 3D flight: `WASD` move, mouse look, `Space` up, `Ctrl` down, `Shift` boost. Leaving fly mode teleports the physics capsule back to the player. |
| One-Hit Kill | Every enemy hit is lethal; a helmet still pops and the shot counts as a headshot. |
| God Mode | Keeps spawn protection topped up so damage is ignored. |
| Infinite Ammo | Firing does not consume magazine rounds. |
| Super Speed | 1.85× movement speed. |
| No Recoil | Removes pitch/yaw kick and recoil-back. |
| Heal + Refill | Restores health and refills every magazine and reserve. |
| Kill All Enemies | Applies lethal damage to every living bot. |
| Reset Cheats | Turns every cheat off and restores normal speed. |

## Settings

Settings are stored in `nga.cfg` next to the game and saved whenever a persisted choice changes in the pause menu (`Esc`). The menu has five tabs:

- **VIDEO** — resolution, fullscreen, VSYNC, FPS limit, 4× MSAA, shadow quality, lamp shadows, god rays, point lights, distance fog, fog density, FOV, brightness/contrast/saturation, crosshair style and the FPS counter.
- **AUDIO** — master volume, separate SFX gain, and independent footstep, weapon, hit, enemy, explosion and pickup switches.
- **GAMEPLAY** — sensitivity, ADS sensitivity, invert Y, hold/toggle ADS, hold/toggle sprint, weapon bob, weapon sway, camera shake, viewmodel, hit markers, damage numbers, damage indicators, headshot banner, edge vignette, blast flash and kill feed.
- **MATCH** — staged world selection, `NEW MAP`, `COPY MAP SEED`, AI bot count, AI on/off, bot infighting, resume and quit.
- **CHEATS** — the solo-only sandbox page (see below).

`Tab` or `1`–`4` switches pages, `↑`/`↓` selects a row, `←`/`→` changes it and `Enter` activates buttons/toggles. Clicking the left or right half of a row also changes it. Continuous sliders accept held-key auto-repeat; toggles, enums and buttons change exactly once per press. Changes are applied live (fog density, grade and lamp shadows update the running world immediately); **ANTI-ALIASING** is the only restart-only option. The header shows FPS/frame time and the live map name plus box count (Classic) or seed (random). In multiplayer the host owns the **MATCH** authority rows; clients see `HOST` or `HOST ONLY`.

| Setting | Values / notes |
| --- | --- |
| Resolution | 1280×720, 1600×900, 1920×1080, 2560×1440 |
| Fullscreen | on / off |
| VSYNC | on / off (uncapped when off) |
| FPS limit | UNCAPPED / 30 / 60 / 120 / 144 / 240 |
| Anti-aliasing | 4× MSAA on/off; applied on the next launch |
| Shadows | off / low (4-tap PCF) / high (PCSS + contact AO) / ultra (PCSS + wide contact AO) |
| Lamp shadows | on / off — off keeps the lamps lit but drops their BVH visibility rays (sun shadows and AO are controlled by **Shadows**) |
| God rays | on / off — volumetric sun shafts from the live shadow map; fades at night, falls back cleanly if unsupported |
| Point Lights | on / off |
| Distance Fog | on / off |
| Fog density | LIGHT / NORMAL / DENSE; scales the map-size falloff around the historical normal value |
| Field of View | 50–110 (world FOV; the viewmodel keeps a fixed 62°) |
| Brightness / Contrast / Saturation | 80–120%; 100% is the reference grade (exposure 1.03, contrast 1.08, saturation 1.06) |
| Crosshair | CROSS / DOT / CIRCLE / OFF |
| FPS counter | on / off |
| Master volume | 0–100%; the pause menu ducks it to 25% |
| SFX volume | 0–100% gain for one-shots; master volume remains the final stage |
| Sound categories | Footsteps, Weapon, Hit, Enemy, Explosion and Pickup on/off |
| Sensitivity | 0.0005–0.02 |
| ADS sensitivity | 50–150% extra multiplier on top of each weapon's ADS sensitivity |
| Invert Look Y | on / off |
| ADS mode | HOLD (right mouse) / TOGGLE (click once) |
| Sprint mode | HOLD (Shift) / TOGGLE (tap once); aiming cancels sprint and sprinting cancels ADS |
| Weapon bob / Sway / Camera shake | on / off |
| Viewmodel | on / off — hides the first-person weapon and hands (legs remain) |
| Hit markers / Damage numbers / Damage indicators | on / off |
| Headshot banner / Edge vignette / Explosion flash / Kill feed | on / off |
| World (Next Map) | CLASSIC / RANDOM 100 / RANDOM 256 — staged until the next **NEW MAP**; shows `(PENDING)` when it differs from the live map; clients show `HOST` |
| New Map (Regenerate) | Generates a new seeded layout after a second confirmation press; solo/host only and resets the round |
| Copy Map Seed | Copies the live random map's seed to the clipboard; Classic shows `COPY MAP SEED - CLASSIC` |
| AI bot count | 2–6; extra slots are parked and do not respawn until the cap is raised again, while the current squad keeps fighting through cap changes; solo/host only |
| AI Enemies | on / off — off despawns every bot and stops spawning; on brings them back gradually |
| Bots Fight Each Other | on / off — when on, bots also target and damage each other (nearest visible target still wins); host-controlled in multiplayer |
| Day/Night cycle | on / off — off freezes the clock at TIME OF DAY |
| Time of Day | 0–23; start hour when the cycle is on, fixed hour when off |
| Day Length | 2 / 5 / 10 / 20 real minutes for a full day/night cycle |

All new options default to the pre-menu behavior: fixed 4× MSAA, ULTRA shadows with lamp rays and god rays on, normal fog, 100% grade, cross crosshair, FPS counter, bob/sway/shake/viewmodel on, every feedback/sound category on, hold ADS/sprint, 100% ADS sensitivity, day/night cycle on at 14:00 with a 5-minute day, and 6 bots.

`world` in `nga.cfg` uses `0` for CLASSIC, `1` for RANDOM 100 and `2` for RANDOM 256. `worldseed` is the seed used by the current random map; editing either file by hand is optional. Changing **WORLD (NEXT MAP)** alone does not write the file — only **NEW MAP** saves the new active mode/seed, so quitting with a pending selection restores the previous map. The other keys use the lower-case setting names (`sens`, `volume`, `godrays`, `daynight`, `timeofday`, `daylength`, `fpslimit`, `msaa`, `lampshadows`, `fogdensity`, `exposure`, `contrast`, `saturation`, `crosshair`, `showfps`, `viewbob`, `camerashake`, `weaponsway`, `viewmodel`, `hitmarkers`, `damagenumbers`, `damageindicators`, `headshotbanner`, `lowhpvignette`, `screenflash`, `vignette`, `killfeed`, `sfxvolume`, `footstepsounds`, `weaponsounds`, `hitsounds`, `enemysounds`, `explosionsounds`, `pickupsounds`, `inverty`, `adsmode`, `adssens`, `sprintmode`, `botcount`); missing keys load their defaults and out-of-range values are sanitised. Delete the file to reset every setting. Use the menu so validation and client sync run normally.

## Project Layout

Source code lives under `src/`, grouped by subsystem; build outputs stay at the
repository root.

| Path | Purpose |
| --- | --- |
| `src/main.c` | Entry point, CLI flags, window loop |
| `src/common.h` | Shared constants and structs |
| `src/game/` | Game state, update/draw orchestration, scoring, net event handling |
| `src/ai/` | Enemy AI, hitboxes, rendering |
| `src/world/` | Classic arena, deterministic city generation, collision, connectivity checks, pickups |
| `src/player/` | Player movement/collision/respawn and weapon handling |
| `src/net/` | LAN multiplayer (UDP, host-authoritative) and UPnP port mapping |
| `src/physics/` | MuJoCo character model and cosmetic ragdolls (stubs in the default build) |
| `src/render/` | GPU shadow-map/PCSS/BVH lit shaders, volumetric god rays, particles, explosion FX, damage numbers/indicators |
| `src/ui/` | HUD, pause/settings menu, multiplayer overlay |
| `src/core/` | Persistent settings (`nga.cfg`) and sound loading/playback |
| `assets/audio/` | Sound files, including the bundled CC0 explosion |
| `assets/images/` | Explosion flipbook atlas |
| `assets/CREDITS.md` | CC0 provenance for bundled assets |
| `docs/` | Reference material: raylib cheatsheet and lighting screenshot |
| `tools/fetch_mujoco.sh` | Pinned MuJoCo download for the optional physics build |
| `tests/` | In-repo regression tests (`ninja check` / `ninja check-mj`) |

## Notes

- Optional sounds `hit.mp3`, `enemy_hurt.mp3` and `pickup.mp3` are not bundled. The game logs `Missing sound: ... (using silent fallback)` and keeps going — drop the files in `assets/audio/` to enable those events.
- `assets/images/fx_explosion.png` and `assets/audio/explosion.mp3` are bundled CC0 assets; both are optional at runtime (generated-sprite and pitched-shot fallbacks). Provenance and modifications are listed in [`assets/CREDITS.md`](assets/CREDITS.md).
- The world-hash fields changed the UDP wire format. Rebuild the host and every client from the same source; old and new binaries are not compatible. A `MAP HASH MISMATCH` warning means the rebuilt layouts diverged — it is diagnostic, not an automatic repair.
- See [`CHANGELOG.md`](CHANGELOG.md) for documented changes and [`AGENTS.md`](AGENTS.md) for documentation, build and commit conventions.
- See [`TODO.md`](TODO.md) for the improvement plan and known future work.

## License

MIT — see [`LICENSE`](LICENSE). Copyright (c) 2026 LowLevel6.
