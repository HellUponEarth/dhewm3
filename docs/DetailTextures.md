# Detail textures: fine detail up close

A wall's texture has a few texels per unit of the world. With your face against the wall each of them covers
many pixels, and the surface turns into a smooth blur. A detail texture is a second, much finer picture that
repeats over the same surface and fades in as the eye comes near: scratches on metal, grains and pores in
concrete, creases and pores in skin, the weave of cloth. Seen from across a room nothing changes, and the mean
brightness of a surface stays what it was.

The engine makes the pictures itself when it starts (`renderer/DetailTextures.cpp`), so there is nothing to
ship and nothing of the game's data in them.

## Settings

| Cvar | Default | |
|---|---|---|
| `r_vkDetail` | `1` | strength; `0` = off, the picture as it was and no extra texture read |
| `r_vkDetailDistance` | `1` | from how far the detail shows: `2` = from twice as far, `0.5` = from half |

## Which surface gets which detail

Kinds: `metal`, `stone` (concrete), `rock`, `skin`, `cloth`, `plastic` (also paint), `wood`.

Without a keyword the renderer picks from the material's name and surface type (`VK_DetailKind` in
`renderer/Vulkan/vk_scene.cpp`). Glass, liquids, blood, decals, screens, eyes, hair and anything translucent
get none.

A material can say it itself:

```
textures/base_wall/mypanel
{
	detailKind	metal 1.5		// kind [strength]; "detailKind none" = no detail
	...
}
```

or bring its own picture:

```
	detailMap	textures/detail/brushed.tga 8	// image [units of the world one repeat covers]
```

## Painting your own detail picture

A square picture that repeats without a seam, 512 or 1024 pixels, saved without compression (TGA or PNG):

| Channel | Holds | Neutral |
|---|---|---|
| R, G | tilt of the surface, the red and green of a tangent space normal map (green down, as the engine reads all its normal maps) | 128 |
| B | shade: darker hollows, lighter crests. The base colour is multiplied by it | 128 |
| A | roughness: above 128 rougher, below smoother | 128 |

Keep the mean of every channel at 128, or the surface changes its look as you walk up to it.

## How it is drawn

`shaders/detail_surface.glsl`, called from the material pass (`material_eval.glsl`) after the base textures
are read and before the water of wet rooms. The detail fades by how many of its own texels one pixel covers,
not by distance, so it is right at every resolution and field of view and under the upscaler; a surface that is
too far away never reads the texture. The detail texture gets its size in the world from the surface: the
renderer measures how many units one repeat of the base texture covers (`VK_DetailRepeat`), once per material.

Limits: reflections, bounce light and path traced hits read the base textures only (too far to tell). Animated
models whose vertexes live on the graphics card are taken as 64 units per repeat.
