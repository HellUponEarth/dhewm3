<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Wall panels

Modelled panels that the engine puts in place of flat wall pictures (`r_wallPanels`, `neo/renderer/WallPanels.h`).
`python3 make_panels.py WORKFOLDER [SCALE] [PANEL ...]` builds the pack content in `WORKFOLDER/mod`; scale 4 is a quick look, and
`JOBS=3` in the environment builds three at a time. `enwall13.py` has the pillar, `walls.py` the other walls, pipe sets and the lattice
column. Levels often mirror their walls, so signs on those panels read the same both ways.
Needs `bpy`, `numpy`, `scipy`, `Pillow` and the modelling kit of `tools/models` (`kit.py`, `skin.py`, `props/build.py`, pull request 109).
Everything in it is our own work: the scripts are GPL v3, the models and textures they make CC BY-NC-SA 4.0.

`store.py` keeps the finished panels as Blender files with full size textures, to be worked on by hand. It needs `library.py`, which does the same for the other models, beside `kit.py`.

Second pass: every design but the masonry is painted by the calm look of `../skin.py`: mostly unbroken paint, wear at the edges, rust and dirt in a few places, and a roughness that comes from scanned detail maps. The scans are not in the repository, `D3R_SCANS` names the folder with them.

`slim.py OLDDIR OUT NEWPACK...` copies older packs without the models and pictures that a newer pack replaces. In the game the pack whose name sorts last wins, so a replacement needs a name behind the old one.
