<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Shallow water

Off by default, so the original liquids look exactly as before.

## Shallow water height field (`.liquid` models)

| CVar | Default | Meaning |
|---|---|---|
| `r_liquidSim` | `0` | `0` = original id liquid solver, `1` = shallow water height field solver |
| `r_liquidSimImage` | `1` | with `r_liquidSim 1`, update the 2D height field image of liquid models that declare one |

With `r_liquidSim 1`, every grid vertex of a `.liquid` model is a water column. Waves
propagate with the shallow water (wave) equation, reflect at the borders, and the random
drops of the original model still work as rain. A game library can pass the two biggest moving
entities touching the surface to the model (`neo/renderer/LiquidInteraction.h`), which pushes the
water down under them, so players, monsters and moveables leave wakes. The original game code
in this repository doesn't do that.

New optional keys for `.liquid` files (old files work unchanged):

```
wave_speed         200      // world units per second (clamped for stability)
damping            0.6      // velocity damping per second
disturb_strength   30       // how strongly entities push the surface
flat_mesh          0        // 1 = keep the mesh flat and only put the waves into the image
heightfield_image  _myPool  // 2D image the solver writes every step (name must start with '_')
heightfield_size   64       // power of two, 8 - 1024
```

The height field image holds a tangent space normal map in the engine's normal map layout
(so a material can use it directly, e.g. `bumpmap _myPool`) and the height in the free red
channel (0.5 = rest level) for custom shaders. Use it with `flat_mesh 1`: a displaced mesh
already gets its normals from the geometry, and the image would add the slope twice.
The image is updated on the CPU and uploaded once per simulation step.
