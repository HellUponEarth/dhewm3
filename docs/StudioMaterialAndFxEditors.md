<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Studio: Material Editor and FX Editor

Studio has two editors for assets: one for materials and one for particle effects. Both open as floating windows over the level
editor, from the **Tools** menu. Each has a live preview that the engine's own renderer draws, so
what you see is what the game shows.

## Material Editor

Open it with **Tools > Material Editor**. There are also two shortcuts in the **Materials** tab:

- the **Edit** button opens the picked material;
- right-clicking a thumbnail gives **Edit in Material Editor**.

- **New** starts from a template: Lit surface, Lit + glow, Cut out, Glass, Unlit glow, Decal,
  Empty, or a copy of the picked material. Templates use the built-in `_white`, `_flat` and
  `_black` images, so they render before you choose any images.
- The **Form** view shows the material as fields:
  - surface type and sort;
  - description and editor image;
  - the PBR map (one packed ORM texture), PBR parameters, displacement map and displacement parameters;
  - the common flags (two sided, translucent, no shadows, non solid and so on);
  - the stages.
- Each stage has:
  - a type: diffuse, bump, specular, add, blend, filter, modulate, none, opaque, or a custom GL blend;
  - an image, with **Browse** to pick one from `textures/`, `models/`, `lights/`, `particles/` and `gfx/`;
  - free option lines, with an **Add...** menu for common ones (alpha test, vertex colour, scroll, rotate and so on).
- Keywords that the form has no field for stay in **Other keywords**, as they were written.
- The **Text** view shows the definition exactly as it will be written. Edits in the Form view
  rewrite the text without comments.
- The preview shows the material on a sphere, a cube or a plane, with adjustable tiling and light
  colour. Drag the preview to turn it, and use the mouse wheel to zoom. If the text doesn't parse,
  the preview says so and the console explains why.
- Changes don't affect the map until you click **Save**. Save writes the material into its own `.mtr` file.
  A new material goes into `studio_materialFile` (default `materials/studio_materials.mtr`).
  Files are written under `fs_devpath`, so a material from the game's paks is saved as a copy of its
  `.mtr` in your mod folder, and that copy overrides the original.
- **Undo** and **Redo** (Ctrl+Z, Ctrl+Y) work while the window is focused, and Ctrl+S saves. Once
  saved, **Apply to selection** puts the material on the selected brushes and faces.

## FX Editor

Open it with **Tools > FX Editor**. You can also use **Edit in FX Editor** in the **Assets** tab
when a particle effect is selected.

- The list on the left shows every particle effect. **New...** creates one in `studio_particleFile`
  (default `particles/studio.prt`). **Save as...** copies the current effect under a new name.
- Every stage setting of the particle format is a field:
  - emission: material, count, life, cycles, bunching, start delay and dead time;
  - spawn area: box, cylinder or sphere, with its size, random spread and offset;
  - motion: direction (cone or outward), speed, gravity, and custom paths (helix, flies, orbit, drip);
  - look: orientation (including aimed streaks with trails), size, aspect, spin, start angle and animation frames;
  - colour and fading: colour, fade colour, fade in, fade out, fade by index and entity colour;
  - advanced: bounds expansion and depth hack.
- The tick box next to each stage hides it while you work. This isn't saved.
- Edits change the effect in memory straight away. The preview and every emitter in the map using that effect
  update while you drag a value. **Save** writes the effect to its `.prt` file. **Revert** reloads
  it from the last saved text. Opening another effect asks whether to save or discard unsaved edits.
- **Place in map** adds a `func_emitter` with the effect where the camera is looking.

Neither editor costs anything while it is closed. Its preview renders only while its window is
showing.

## GPU Embers & Sparks

The FX editor has a second page, **GPU Embers & Sparks**, for the Vulkan renderer's own effects. These effects aren't particle decls. They are set with cvars, which the renderer reads every frame, so every change shows at once.

- **Embers** rise from burning bodies (`r_vkEmber*`). The settings are the number of embers, burn time, life, rise and scatter speed, swirl (how much each ember's path bends and curls), smouldering embers on kept corpses, core size, trail, brightness, and the red light each burning body gives off.
- **Sparks** replace the level's continuous spark emitters (`r_vkSpark*`). The settings are the time between bursts, sparks per burst, cone, speed, life, size, streak, brightness, ray segments and the flash, plus the brightness of the game's own additive spark particles. The bounce and friction settings at the end apply to all GPU particles.

A control is hidden when its cvar doesn't exist in the running build. Hover over a control to see its cvar name and description.

- **Burn in view** stands the chosen monster in front of the camera and sets it burning. With **Loop** ticked, it is lit again once its embers die out.
- **Sparks in view** places the chosen spark effect there. Only effects that the renderer turns into GPU sparks are listed: a continuous stage with a spark material.

These test effects exist only in the 3D view and are never saved with the map. **Remove test effects** takes them away. They need the Vulkan renderer with ray tracing.

- **Revert** goes back to the values from when the page was opened, or from when you last kept them.
- **Keep in game settings...** asks for confirmation, then keeps the changed values in the game's config.
- **Defaults** sets the renderer's defaults.
- **Export .cfg** writes the values as `seta` lines to `studio_gpuFxFile` (default `studio_gpufx.cfg`), for example for a mod's `default.cfg`.

Changes on this page are a trial. When you leave Studio, or quit the program, any change you didn't keep is undone, and the game's config (`dhewm.cfg`) gets its old values back. Opening the page or placing a test effect never changes a value.
