<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Painted material layers (blend layers)

> **Vulkan renderer (stage 12):** the layers are mixed in the Vulkan material pass; the OpenGL drawing
> path was removed with the OpenGL renderer. Painting, the `.blendpaint` files, the material keywords and
> `r_blendLayers` work as described below.

This is Doom Eternal-style layered materials for Doom 3 maps. You paint rust, dirt, moss or
puddles over a surface in the Studio level editor. The renderer then blends the layers, using each
layer's brightness as a height map, so the edges look natural.

## Turning it on

`r_blendLayers 1` turns it on. The default is `0`, which keeps the original rendering: blend
materials then draw only their base layer, and the renderer allocates nothing.

## Blend materials

A blend material is an ordinary material with extra keywords:

```
textures/mymap/floor_rusty
{
	blendLayer textures/base_floor/rust1 1.0     // layer 1, with an optional texture scale
	blendLayer textures/base_floor/dirt2 0.5     // layer 2
	blendLayer textures/base_floor/puddle 2      // layer 3 (at most 3)
	blendContrast 2                              // how much brightness leads the blend (0 = plain fade)
	bumpmap    ...                               // the base layer, as usual
	diffusemap ...
	specularmap ...
}
```

Each layer uses the first bump, diffuse and specular maps of its material. A layer can't itself
be a blend material.

The Studio **Paint** tab can create these materials for you. Pick a base material and up to three
layers in the Materials tab, then click **Create**. Studio writes the result to
`materials/studio_blend.mtr` as `textures/studio/<name>`.

## Painting

Turn on the **Paint (P)** tool, choose a channel and paint on surfaces in the 3D view. The
channels are:

- **Layer 1-3**: each layer is drawn over the layers before it. Painting a layer also removes the
  layers above it where you paint.
- **Wetness**: darkens what it soaks and adds a smooth, shiny film. It works on every blend
  material.
- **Base**: removes the painted layers.

Hold Ctrl to erase. Ctrl+Z and Ctrl+Y undo and redo strokes while the paint tool is active.

Saving the map writes the painting next to it as `maps/<map>.blendpaint`. The game loads that file
with the map.

## Why a volume and not vertex colours

idTech 7 stores these weights in vertex colours. Doom 3 can't, for three reasons: a brush face has
only four corners, the `.map` and `.proc` formats store no vertex colours for brushes, and dmap
re-tessellates everything. So the weights live in a world space grid instead. Each RGBA8 cell
holds R, G and B for layers 1 to 3, and A for wetness. The cells are 16 units by default
(`studio_paintCell`). The grid only covers the map's bounds, at most 128 cells per axis (8 MB),
and it grows its cells for big maps.

One side effect: both faces of a wall thinner than a cell share the same paint.

## Cost

With `r_blendLayers 1`, each map with painting uses one 3D texture. Each surface that uses a blend
material inside the painted area costs up to 9 extra texture reads per pixel, for every light.
Other surfaces are not affected.

## Limits

Some passes still see only the base layer: clustered forward shading, the SSR reflectivity mask
and the ray traced passes. A surface under a mesh decal (`r_meshDecals`) keeps the mesh decal
shader, so its layers don't show there.
