<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Virtual texturing ("MegaTexture")

> **Vulkan renderer (stage 12):** the Vulkan material pass samples the page cache and writes the page
> feedback; the OpenGL programs and feedback pass were removed with the OpenGL renderer. Building `.vt`
> files, streaming and the `vt_*` CVars and commands work as described below.

dhewm3 can draw lit surfaces with a sparse virtual texture: one huge texture (up to 131072 x 131072
texels) of which only the parts that are visible, at the resolution they are seen with, are kept in
video memory. Pages stream in from disk while you play.

It is off by default. With `r_virtualTexture 0` nothing of it is allocated and materials that use a
virtual texture are drawn with their own (fallback) stages, exactly like before.

## Using a virtual texture in a material

```
textures/terrain/valley
{
	virtualTexture	vt/valley		// streams vt/valley.vt with r_virtualTexture 1

	// fallback stages, used with r_virtualTexture 0 (and their colors / scales are used with 1)
	bumpmap		textures/terrain/valley_local
	diffusemap	textures/terrain/valley_d
	specularmap	textures/terrain/valley_s
}
```

- The virtual texture coordinates are the surface texture coordinates transformed by the first
  `diffusemap` stage's texture matrix, so `scale`, `translate` etc. in that stage scale the virtual
  texture too. A terrain model whose texture coordinates go from 0 to 1 shows the whole texture once;
  outside 0 - 1 the texture repeats.
- The stage colors (`rgb`, `color`, vertex color) and the light's colors work as usual.
- Layers the virtual texture doesn't have come from the material's own stage. If the material has no
  diffuse or specular stage, a `_white` diffuse and a `_black` specular stage are added (so give real
  fallback stages to keep the map looking right without virtual texturing).
- Unlit (ambient / blend) stages, fog and the depth pass keep using the material stages.

### PBR (ORM layer)

A virtual texture can have a fourth layer: one packed ORM texture (glTF layout: R = ambient
occlusion, G = roughness, B = metalness). It is used like the material keywords `pbrMap` /
`pbrParms` (see [Remaster.md](Remaster.md)), for reflections and, with `r_pbr 1`, for the GGX direct
lighting of the virtual texture interaction shader:

- With `r_pbr 1`, a virtual texture with an ORM layer is PBR: the screen space reflection mask (which
  also drives the reflection probe fallback) and the ray traced reflections (`r_rtReflections`) read
  the albedo from the diffuse layer and AO / roughness / metalness from the ORM layer.
- Without an ORM layer, a material's own `pbrMap` / `pbrParms` still work (the `pbrMap` is sampled
  with the virtual texture coordinates' stage, i.e. the first diffuse stage). `pbrParms` values other
  than -1 override the ORM layer's roughness / metalness.
- With `r_pbr 0` (default), the specular layer drives the reflections as before.
- Virtual textured surfaces in the reflection mask and in ray traced reflections also use the normal
  and specular layers. Alpha tested (perforated) virtual textured materials keep the original mask
  pass.
- Ray traced reflection rays that hit a virtual textured surface shade it with the material's
  fallback stages (hit shading uses the average albedo of a material, not streamed pages).

## Building a virtual texture

`vt_build <name> <diffuse> [normal] [specular] [orm]`

builds `<name>.vt` in `fs_savepath` (e.g. `vt_build vt/valley textures/terrain/big_d.tga
textures/terrain/big_local.tga - textures/terrain/big_orm.tga`). The ORM image is one packed
texture (R = AO, G = roughness, B = metalness), never separate maps. `tools/remaster/d3remaster.py`
writes these commands from `mods/d3remaster/vt/*.vtlist`. Use `-` to leave a layer out. The images must be square, a power
of two and at least 128 texels; image programs such as `heightmap(...)` or `addnormals(...)` work.
The builder keeps a whole layer in memory, so it is limited to 16384 x 16384 source images. Files are
limited to 2 GB.

`vt_buildTest <name> [pages per side]` writes a procedural test texture (default 32 pages = 4096 x
4096 texels, up to 1024 pages). Every mip level has its own color and page edges are dark, so
streaming and level selection are easy to see. It has an ORM layer as well: the darker checker
squares are glossy metal, the others rough dielectric.

Files with an ORM layer are version 2; files without one stay version 1, so older builds still
read them.

Keep `.vt` files as loose files or stored (uncompressed) in a pk4: seeking inside a compressed zip
entry is very slow.

## How it works

- `.vt` file: square mip pyramid cut into 128 x 128 pages with a 4 texel border, each page and layer
  zlib compressed, with a directory of page offsets. The levels with at most 16 pages stay resident.
- Physical page cache: one RGBA8 texture per layer (diffuse, normal, specular, ORM), shared by all
  virtual textures.
- Page table: one RGBA16 texel per page, with the same mip chain as the virtual texture. Every texel
  points to the resident page that currently covers it (itself or its nearest resident ancestor), so
  a surface never shows a hole while pages are loading, only a blurrier level.
- Feedback: after the depth pass, the view is drawn once more into a small target
  (`vt_feedbackScale`) that stores the page each pixel needs. It is read back asynchronously and two
  frames later the missing pages are read from disk (main thread), decompressed (job system, see
  `com_jobs`) and uploaded, coarse levels first. The least recently used pages are evicted.
- The interaction shader is a GLSL port of the stock `interaction.vfp` with the virtual texture
  lookups added, with trilinear filtering between two page table lookups (`vt_trilinear`).

## Cost

With `r_virtualTexture 1` and a virtual texture in view:

- GPU: one extra geometry pass at 1/64 of the pixels (`vt_feedbackScale 8`, opaque surfaces in view);
  virtual textured surfaces do 2 page table lookups and up to 6 cache samples per light.
- Memory: `vt_cachePages` squared pages per layer (24 -> about 42 MB per layer that is in use) plus
  the page tables (8 bytes per page). The ORM cache is only allocated once a virtual texture with an
  ORM layer is loaded.
- CPU: at most `vt_maxPagesPerFrame` page reads and decompressions per frame.

## CVars

| CVar | Default | |
| --- | --- | --- |
| `r_virtualTexture` | 0 | master switch, 0 = original path |
| `vt_cachePages` | 24 | physical cache size in pages per side (reallocates when changed) |
| `vt_maxPagesPerFrame` | 8 | pages streamed in per frame |
| `vt_feedbackScale` | 8 | feedback target = view size / this |
| `vt_lodBias` | 0 | mip bias of sampling and page requests |
| `vt_trilinear` | 1 | blend between two mip levels |
| `vt_freeze` | 0 | (cheat) stop loading / evicting pages |
| `vt_showCache` | 0 | (cheat) draw a cache layer on screen: 1 diffuse, 2 normal, 3 specular, 4 ORM |
| `vt_showLevels` | 0 | (cheat) tint surfaces by the mip level they sample |

Commands: `vt_build`, `vt_buildTest`, `vt_info` (cache statistics), `vt_purge` (unload all virtual
textures and free the cache).

## Limits / not done yet

- Needs OpenGL 2.0 (GLSL) with 8 texture units; pixel buffer objects are used when available.
- Only light interactions are virtual textured. Subviews (mirrors, cameras) use the pages the main
  view streamed in.
- Mip selection is isotropic (no anisotropic filtering of virtual textures).
- Reading pages happens on the main thread (only decompression is threaded).
- Pages are stored as RGBA8 (no block compression in the cache yet).
