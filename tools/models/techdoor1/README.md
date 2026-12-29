<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# High detail tech door

A new model of the most used Doom 3 door (`models/mapobjects/doors/techdoor1`), made from scratch by
script. It contains no id Software data. Model and textures are mod content: CC BY-NC-SA 4.0, see
`docs/Licensing.md`.

| Part | Original triangles | New triangles | Texture |
|---|---|---|---|
| Frame `techdr1frame` | 152 | 51,350 | 4096 |
| Leaf `techdr1rt` (7 colours) | 58 | 28,496 | 4096 |
| Latch `techdr1lft` | 18 | 9,404 | 2048 |

    pip install bpy numpy scipy pillow
    python3 build.py /path/outside/the/repo      # writes zz_d3r_models.pk4

Put the pack in the `D3R` mod folder, which sets `r_pbr 1`. The textures ship block compressed in the
engine's image cache format (`../dds.py`): about 100 MB of video memory for one door colour, 11 MB for
each further one.

- `kit.py` hard-surface helpers, `door.py` the model, `bake.py` geometry maps, `skin.py` colour,
  normal and ORM maps, `export.py` LWO files and materials, `build.py` runs them all.
- The parts keep the original size, names, material names and pivot, so maps and colour skins need
  no change.
- Each LWO has a `textures/common/collision` surface: the engine then collides with that simple
  shape and not with the detailed mesh.
- Shading normals are stored in a `NORM` vertex map, which this engine reads. Older versions ignore
  it and smooth by angle.
- The material file is called `00_d3r_techdoor1.mtr` because the engine keeps the first definition it
  reads. `noDisplacement` stops the texture relief from adding a second layer of shape.
