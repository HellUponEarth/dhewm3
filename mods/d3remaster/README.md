# d3remaster mod folder

The Doom 3 remaster lives in its own mod folder, `d3remaster`, next to `base` in the game
directory. It runs on top of `base` (start with `+set fs_game d3remaster`, or tick it in the
launcher), so the original game stays untouched and the remaster can be switched off by not
loading the mod.

This repository folder holds only what we make ourselves. Anything derived from id Software's
game data is generated on the player's machine by `tools/remaster/d3remaster.py`, which merges
this folder with the generated files into `<game dir>/d3remaster`:

| path | in the repo | generated locally from the player's copy |
|---|---|---|
| `description.txt`, `autoexec.cfg` | yes | |
| `materials/zz_d3remaster_*.mtr` | our own new materials | |
| `materials/*.mtr` (same names as base) | | copies of the original materials with `pbrMap` added |
| `textures/`, `models/`, `particles/` images | our own new art only | upscaled originals + `_orm` PBR maps |
| `models/` meshes | our own new meshes | |
| `patches/maps/<map>.patch` | our level reworks, as patches | reworked `.map` files (then `dmap`) |
| `vt/` | build lists for MegaTextures | `.vt` virtual textures |

Rules:
* Never commit files from the game or files generated from them (textures, maps, materials,
  .vt). The `.gitignore` here blocks the usual generated types outside the folders meant for
  our own art.
* Our own materials go in files starting with `zz_d3remaster_` so they never replace a base
  material file by accident.
* Level reworks are stored as unified diffs against the original `.map` source, so the repo
  holds only our edits; the tool applies them to the player's maps.
