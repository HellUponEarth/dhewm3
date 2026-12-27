<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# High detail Mars City props

`python3 build.py WORKDIR [scale] [prop...] [--game DIR]` models, bakes and textures the props in `PROPS` and writes a mod tree in
`WORKDIR/mod`. Needs the Python packages bpy, numpy, scipy and pillow. `chair2`, `pda`, the weapons,
`swinglight_long` and `storagecabinet` move with the game's animations: `--game "D:/GOGGames/DOOM 3"` names the player's own copy of Doom 3, from
which `game.py` reads their joints and muzzle flashes. No other prop needs the game, and no game data is in the repository.

- `city_doors.py`, `lift.py`, `gates.py`: doors. `storage.py`, `seating.py`, `furniture.py`, `office.py`, `desk.py`,
  `machines.py`, `consoles.py`, `vending.py`, `washroom.py`, `wallgear.py`, `supplies.py`, `weapons.py`, `pickups.py`: everything else.
  All are built from code with `../kit.py`. `../ase.py` writes the props whose original path ends in `.ase`.
- `../skin.py`: wear, rust, grime and lettering from the baked maps. `rusty` in `PROPS` sets how old a prop looks.
- Every prop keeps the original's path, size, collision and gui screens, but has its own material `d3r_models/city/<name>`,
  because the new texture layout doesn't fit the original materials, which other models share.
- Textures are written block compressed to `imagecache/`, 3 to 13 MB of video memory for each prop.

Our own work: the scripts are GPL v3, the models and textures they make CC BY-NC-SA 4.0 like the rest of the mod content
(docs/Licensing.md).
