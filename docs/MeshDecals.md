<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Mesh decals (`r_meshDecals`)

> **Vulkan renderer (stage 12):** the OpenGL implementation described below was removed with the OpenGL
> renderer, and `r_meshDecals` no longer exists. The Vulkan renderer always blends lit decal materials
> into the G-buffer of the surface below (its "G-buffer update" pass, see
> [VulkanRenderer.md](VulkanRenderer.md)); the `meshDecal` / `noMeshDecal` material keywords still choose
> which materials take part. Blood and bullet holes are boxes since `r_decalVolumes`, see "Decal volumes" there.

Doom Eternal style geometry decals for the OpenGL 2 renderer. Off by default: with `r_meshDecals 0`
nothing is allocated and decals render exactly like in the original engine.

## What changes with `r_meshDecals 1`

Doom 3 places detail decals (cracks, grime, panel markings, stains) as extra coplanar geometry with a
`polygonOffset` material, authored into models or placed as patches in maps. Lit decals (materials with
`diffusemap` / `bumpmap` / `specularmap` stages) normally go through every light pass, and can only
hide the surface below completely (opaque / alpha tested) or add their own light on top (translucent).

idTech 7 ("Rendering the Hellscape of Doom Eternal", SIGGRAPH 2020 Advances) keeps decals as part of the
mesh, rasterizes them after the depth pass with a coplanar depth test, and lets the shader of the surface
below blend the decal into its material before lighting. This engine does the same:

1. Before the depth fill, the renderer checks whether the view contains mesh decals. Those surfaces are
   left out of the depth fill and every light pass.
2. After the depth fill, all mesh decals are drawn once, with their own textures, texture matrices and
   vertex colors, into three screen sized RGBA8 targets (albedo, world normal, specular, each with
   coverage). A pixel is kept only if it lies on the visible surface (coplanar depth test against the
   depth fill), so hidden decals don't leak through other geometry. Overlapping decals blend in order.
3. Surfaces under a decal ("receivers", found through a 32x32 screen tile mask) are lit with a GLSL
   version of the stock interaction shader that first blends the decal layers over their own diffuse,
   normal and specular. The clustered forward pass (`r_clusteredForward`) does the same in its shader.

The ambient stages of a decal material (e.g. a glow stage) are still drawn by the normal shader passes.

idTech 7 writes an 8 bit decal index and evaluates the decal projection in the surface shader through
bindless textures. OpenGL 2 has no bindless textures, so here the decal pass resolves the decal layers
into the buffer instead; the surface shader then reads the layers directly.

## Which materials are mesh decals

Lit materials with `polygonOffset` and `sort decal` (everything using `DECAL_MACRO`), except deformed,
GUI, subview, post process and virtual textured materials and surfaces drawn with a depth hack (view
weapons). Unlit decals (`blend filter`, modulate, most impact and blood decals) are not affected; they
never had light passes.

Material keywords:

```
textures/decals/panel_stripes
{
	DECAL_MACRO
	meshDecal		// force into the mesh decal pass (optional for DECAL_MACRO materials)
	// noMeshDecal	// keep this decal on the original path
	diffusemap	textures/decals/panel_stripes.tga
	bumpmap		textures/decals/panel_stripes_local.tga
	specularmap	textures/decals/panel_stripes_s.tga
}
```

How the decal covers the surface below:

| material coverage | original | `r_meshDecals 1` |
|---|---|---|
| opaque | replaces the surface | replaces diffuse, normal and specular |
| perforated (alpha test) | replaces it where the alpha test passes | same shape, same alpha test |
| translucent | adds its own light on top | blends by the diffuse alpha (soft edges) |

A decal without a `bumpmap` keeps the normal map of the surface below; a decal without a
`specularmap` makes its area matte.

## CVars

| CVar | default | |
|---|---|---|
| `r_meshDecals` | 0 | master switch, 0 = original decal rendering |
| `r_meshDecalDepthTolerance` | 0.5 | world units a decal pixel may be off the visible surface |
| `r_meshDecalDepthScale` | 0.002 | extra tolerance as a fraction of the view distance |
| `r_showMeshDecals` | 0 | 1 = per view statistics, 2 = tint decal coverage green |

## Costs

Only with `r_meshDecals 1` and mesh decals in view:

* GPU memory: three RGBA8 targets of the view size (about 24 MB at 1920x1080), allocated on first use.
* GPU: one depth copy per view (shared with soft particles if they already copied it), one pass over
  the decal geometry, three extra texture fetches per pixel in the light passes of receivers.
  Decal geometry no longer costs a depth fill draw or any light pass draws, so scenes with many lit
  decals and many lights get cheaper.
* CPU: one scan of the view's surface list and a tile mask test per interaction surface.

## Limitations

* Decals over virtual textured surfaces (`r_virtualTexture 1`) are not shown; give those decals
  `noMeshDecal`.
* Receivers use the shader in `tr_meshdecals.cpp`, not a mod's `interaction.vfp`. Keep
  `r_meshDecals 0` for mods that ship their own interaction shader.
* Without `r_postProcess 1`, a multisampled window framebuffer can't be read for the depth test; the
  original decal rendering is used then.
* Ambient stages of the surface below (glow) now also show under opaque decals, which used to cover
  them in the depth buffer.
* A material whose lit stages add up several layers without vertex color blending gets the decal in
  each layer.
