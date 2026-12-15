# Bundled asset credits

Both bundled assets are **CC0 1.0 Universal (public domain dedication)**. They
may be used, modified and redistributed without attribution; the credits below
are kept for provenance and to make the licence auditable.

Accessed 2026-12-14.

## `assets/images/fx_explosion.png` — explosion flipbook atlas

- **Work:** “512x512 explosion”
- **Author:** johndekale
- **Source:** <https://opengameart.org/content/512x512-explosion>
- **Original download:** <https://opengameart.org/sites/default/files/explosion_512.zip>
- **Licence:** CC0 1.0 — <https://creativecommons.org/publicdomain/zero/1.0/>
- **Modifications:**
  - 60 frames (512×512, RGBA) resized to 192×192 and packed into one 8×8
    (1536×1536) atlas. Frames 0–59 play the blast: white flash → orange
    fireball → black smoke → wisps.
  - Edge colours were bled into fully transparent pixels before resizing so
    bilinear filtering cannot pull black halos into the smoke silhouettes.
  - Frames 60–63 are white RGB copies of four smoke frames (source frames
    34, 39, 45 and 50) used as alpha masks for tinted dust and hot smoke.
  - No frame content was otherwise repainted; the original RGBA frames remain
    in the atlas.

## `assets/audio/explosion.mp3` — barrel blast sound

- **Work:** “Chunky Explosion”
- **Author:** Joth
- **Source:** <https://opengameart.org/content/chunky-explosion>
- **Original download:** <https://opengameart.org/sites/default/files/Chunky%20Explosion.mp3>
- **Licence:** CC0 1.0 — <https://creativecommons.org/publicdomain/zero/1.0/>
- **Modifications:** none; renamed to `explosion.mp3` and played as a one-shot.

## Fallbacks

The game never requires these files to start:

- Missing `assets/images/fx_explosion.png` → a generated soft-puff atlas is
  used and a warning is logged.
- Missing `assets/audio/explosion.mp3` → the explosion falls back to pitched
  sniper/AKR shot samples.
