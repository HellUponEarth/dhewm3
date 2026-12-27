<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# High detail monsters

`python3 rebuild.py --game "DOOM 3 folder" --d3r WORK --out zz_d3r_monsters.pk4` makes dense versions of the player's own
monster and character models. WORK is the work folder of `tools/d3r` after a run with `--only models/monsters/
--only models/characters/`. Needs numpy, scipy, pillow and meshoptimizer.

id sculpted these monsters in high detail and kept that only as normal maps. The tool turns it back into shape: it reads
the normal maps in the engine's own tangent frames, divides the mesh, solves for the surface that has those normals, and
reduces it to a budget (`limit()`: 16,000 to 90,000 triangles in one surface). What the triangles can't hold is baked into a
new normal map. Texture layout, skeleton and weights stay, so animations, skins and gore work as before.

`--weapons` does the same for what the marine holds in first person: arms, hands and all the guns. Guns are hard metal, so
their relief is limited to 0.15 units and follows the game's shape from 0.7 units up.

**The result is made from id's data. Never commit or share it.** Each player runs the tool on their own copy.

## Limits on the relief

- `soften` caps how far the surface moves, by the size of the body and of the nearby triangles. Without it the steep lines of a
  painted mouth add up to a deep pit. What the shape does not hold stays in the normal map.
- `keep_layers` stops a surface from crossing the model's other surfaces (eyes, teeth, armour). The skeleton and the wounded copy
  of a body do not count, because the game's skins hide them until the body is torn open.
