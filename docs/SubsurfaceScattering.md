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
- No light transmission through thin parts (ears, fingers) yet; that needs the shadow maps.
- Mirrors and remote cameras (subviews) are not scattered.
