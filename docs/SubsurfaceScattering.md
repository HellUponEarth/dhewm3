<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Skin subsurface scattering

> **Vulkan renderer (stage 12):** the scattering runs as two compute passes after deferred lighting
> (`vk_sss.cpp`); the OpenGL post-processing version was removed with the OpenGL renderer. The `r_sss*`
> CVars and the material keywords below are unchanged.

Screen space subsurface scattering for skin, so faces, hands and flesh stop looking like
plastic: light bleeds a little under the surface, and red reaches furthest.

It is off by default. With `r_sss 0` nothing is allocated and no pass runs (original look).

## How it works

1. **Skin mask** (after the depth fill pass, main view only): every visible surface whose
   material is skin writes its scattering strength and width into an 8 bit mask that is
   depth tested against the scene depth. The mask pass does not depend on the lighting path,
   so it works the same with the multipass interactions, clustered forward shading, PBR
   materials (`r_pbr`), GPU skinning and dynamic resolution.
2. **Two blur passes** (start of the post-processing chain, before SSR, TAA, bloom and the
   tonemapper): a horizontal and a vertical pass with a 1D kernel derived from the skin
   diffusion profile (sum of six gaussians, d'Eon and Luebke, GPU Gems 3 chapter 14), in the
   style of Jimenez et al., "Separable Subsurface Scattering" (2015). The kernel is in world
   units and is scaled by the pixel's depth, so skin looks the same near and far. Samples that
   are not skin or are on another surface (depth jump) are replaced by the center color, so
   light does not bleed over silhouettes. Pixels that are not skin return right away.

## Light through thin skin

`r_sssTransmit` (on by default, needs `r_sss 1` and ray traced shadows): a lamp behind an ear, a hand, a nostril
or a wing shines through it, red first, the way a hand glows in front of a torch. The blur above only spreads light
that fell on the side of the skin we see; this is the light that came in on the other side.

It is done in the deferred lighting pass (`shaders/skin_transmit.glsl`), for the pixels of the skin mask only:

1. Of the lamps behind the surface (and up to a little around its edge), the one that could show the most is taken.
2. A ray from just under the surface towards that lamp finds where the light went in: the distance is the thickness
   of the flesh. Thicker than about `r_sssTransmitDepth`: nothing comes through, and that was the only ray.
3. A shadow ray from there to the lamp says whether the lamp reaches that side at all.
4. The skin profile of the blur (the same six gaussians, `vk_sss.cpp`), read at the thickness, says what is left of
   each colour, as in Jimenez et al., "Real-Time Realistic Skin Translucency" (2010). They read the thickness from
   a shadow map; the rays need none and work for every lamp.

A sheet drawn from both sides (a wing, a membrane) has nothing behind its surface, so the first ray reaches the lamp
and the sheet counts as thin skin. The two blur passes run afterwards and soften the glow like the rest of the skin.

Doom 3's ears and fingers are a third to a whole unit thick, several times what real ones are, so
`r_sssTransmitDepth` is a look to set and not a measure. A material's `subsurfaceParms <strength> <width>` scales
both: strength the amount, width the depth.

## Which materials are skin

- Material keywords:
  - `subsurface`: the material is skin (strength 1, width 1).
  - `subsurfaceParms <strength> <width>`: strength 0..1, width scales `r_sssWidth` (0..4).
  - `subsurfaceMap <image>`: scales the strength per texel, in the diffuse map's texture space
    (black for teeth, eyes, eyebrows, stubble).
  - `noSubsurface`: never scatter, even if `r_sssAutoMaterials` matches.
- Without keywords, `r_sssAutoMaterials` picks materials by name parts (default
  `models/characters/;skin;flesh;/heads/`). On these only texels whose diffuse color is a skin
  tone scatter (`r_sssSkinTone 1`, a YCbCr chroma test), so uniforms, hair and armor that share
  the texture with the face stay sharp.

## Cvars

| Cvar | Default | Meaning |
| --- | --- | --- |
| `r_sss` | 0 | Enable (needs `r_postProcess 1`) |
| `r_sssStrength` | 1.0 | Overall amount, 0..2 |
| `r_sssWidth` | 0.35 | Largest scatter distance in world units (1 unit is about 1 inch) |
| `r_sssQuality` | 2 | Kernel samples per pass: 1 = 7, 2 = 11, 3 = 17, 4 = 25 |
| `r_sssDepthTolerance` | 2.0 | Depth jump (in scatter widths) where neighbors stop counting |
| `r_sssSkinTone` | 1 | Skin tone test for automatically detected materials |
| `r_sssAutoMaterials` | see above | Name parts of automatic skin materials, `;` separated |
| `r_sssTransmit` | 1 | Light through thin skin: strength, 0 = off (0..4) |
| `r_sssTransmitDepth` | 1.5 | Thickness of flesh in world units behind which only a faint red is left |
| `r_sssTransmitDistance` | 640 | View distance up to which skin lets light through (fades over the last quarter) |
| `r_sssDebug` | 0 | 1 = show the mask (red = strength, green = width) |

The launcher's Graphics tab has a "Skin subsurface scattering" row (Strength slider maps to
`r_sssStrength` 0.4..1.4). It is in no preset until it has been checked in game.

## Cost and limits

- GPU: one extra geometry pass over the skin surfaces only, and two fullscreen passes whose
  cost is `samples x 3` texture reads per skin pixel (11 samples by default). Other pixels
  only read the mask. Video memory: one RGBA8 target at window size (two with dynamic
  resolution). No CPU cost beyond the draw calls of the skin surfaces.
- The interaction shaders add diffuse and specular light into one color, so the blur also
  softens specular highlights on skin a little. The kernel keeps most weight in the center,
  so highlights stay visible.
- Light through thin skin: skin pixels with a lamp behind them send one ray, and a second one where the flesh is
  thin enough; nothing for other pixels, and nothing at all with `r_sssTransmit 0`. Only the brightest lamp behind
  a pixel shines through. Lamps without shadows don't (they shine through walls), nor does the player's own lamp
  through his own hands. Not in the path traced mode.
- Mirrors and remote cameras (subviews) are not scattered.
