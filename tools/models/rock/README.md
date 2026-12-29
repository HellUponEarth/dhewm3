<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Rock of Mars City and Mars City Underground

- `rocktex.py --out FOLDER` makes the rock's textures from noise. They are our own work, CC BY-NC-SA 4.0.
- `hangar.py --base "DOOM 3/base" --out FOLDER [--panel enwall13.lwo]` rebuilds the hangar's `hangar1b.lwo` (and with `--panel` the pillar
  `pillar1.lwo`) from the player's own copy of the game. **The result comes from the game's models: never commit or ship it.**
- `mars.py --base "DOOM 3/base" --out FOLDER` does the same for the canyon outside Mars City Underground (`mc_ug_out*.lwo`), with rock and
  sand as separate meshes. **Never commit or ship its result either.**

The original triangles stay in the model as invisible collision, so movement, footsteps and bullet hits are unchanged.
The tool stops if the new rock has holes the old one did not have. Needs `numpy`, `scipy`, `Pillow`, and `lwo.py` and `dds.py` of
`tools/models` (pull request 109).
