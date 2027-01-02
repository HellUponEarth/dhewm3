# Brushed metal, lacquer and cloth

A PBR material (`pbrMap` / `pbrParms`, `r_pbr 1`) has one kind of highlight: a round spot whose size is the
roughness. Three kinds of surface catch the light in a way that spot can't show, and a material can now say that it
is one of them:

| kind | what a lamp does on it |
| --- | --- |
| `brushed` | a streak across the direction of the brushing, which turns as the surface or the eye moves |
| `lacquer` | a small sharp highlight of the clear coat on top of the wide soft one of the paint below; stronger at grazing angles; the room is mirrored by the smooth coat |
| `cloth` | no spot at all: a soft sheen where the surface turns away from the eye |

`r_vkShine 0` (F10: "Brushed Metal, Lacquer and Cloth Shine Their Own Way") gives every material the round highlight
back. It changes nothing for materials without PBR maps.

## Saying what a material is

In this order; the first answer counts.

1. In the material: `shine <kind> [first] [second]`
2. In a list, any `shine/*.txt` of the game or mod folder, one line per rule, the first match counts:
   `<kind> "<material name with * and ?>" [first] [second]`
3. A few words in the material's name: `brushed`, `stainless`, `alumin`; `lacquer`, `enamel`, `varnish`; `cloth`,
   `fabric`, `labcoat`, `jumpsuit`, `uniform`, `carpet`, `curtain`.

The kind `none` in 1 or 2 keeps a material out of what follows.

| kind | first (0 to 1) | second |
| --- | --- | --- |
| `brushed` | how stretched the highlight is (0.7) | angle of the brushing in the texture in degrees: 0 = along s, 90 = along t (0) |
| `lacquer` | strength of the coat (1) | roughness of the coat, 0 to 1 (0.12) |
| `cloth` | strength of the sheen: 1 = velvet (0.6) | its tint: 0 = white, 1 = the color of the cloth (0.5) |

```
textures/mymod/locker
{
	diffusemap	textures/mymod/locker_d
	bumpmap		textures/mymod/locker_n
	pbrMap		textures/mymod/locker_orm
	shine		lacquer 1 0.1
}
```

```
// shine/mymod.txt
brushed	"textures/mymod/*_steel*"	0.8 90
cloth	"models/characters/*/coat*"
none	"models/weapons/*"
```

`listShine` prints every material in use that got a kind and where the answer came from; `reloadShine` reads the
lists again (they are also read with every level).

## No masks to paint

What a material asks for is weighed against the roughness and metalness of every texel, so one texture can hold
several things:

* brushing shows on metal only, and fades where rust or dirt has made it rough (above 0.75)
* the lacquer lies on what is not metal and fades where the surface is rough: paint chipped to the bare metal has no
  coat there, nor has a dirty corner
* cloth is the rough part (above about 0.5) that is not metal and not skin: buckles, buttons and leather straps keep
  their own highlight

## How it works

* `renderer/SurfaceShine.cpp` answers "which kind, how much" per material and packs it into the surface record
  (`vkGpuSurface_t::shine`).
* `shaders/shine_gbuffer.glsl`, `SHINE_Write`: called by the material pass for PBR surfaces with a kind. Texels that
  keep some of it get the shading model `SHADING_BRUSHED`, `SHADING_LACQUER` or `SHADING_CLOTH` and their numbers in
  the specular color of the G-buffer, which PBR surfaces don't use. The file's header lists the channels.
* `shaders/shine_surface.glsl`, `SHINE_DirectLight`: the light of one lamp, for the deferred lighting and the path
  tracer's direct light. Brushed metal is GGX with two roughnesses whose product is kept, so the streak is as bright
  in its middle as the round spot was; lacquer adds a second GGX lobe that takes its share from the layer below;
  cloth replaces the lobe by a sheen that is zero head on. The sources of the formulas are named in the file.
* Everything else treats the three as PBR (`ShadingIsPBR` in `shaders/scene.glsl`). Passes that blend into the
  G-buffer leave the numbers alone (`ShadingKeepsSpecular`), as they do for hair.

## Cost

Only pixels of such materials pay: a few more multiplications for brushed metal, a second highlight for lacquer and
cloth per lamp. Lacquer can add reflection rays, because the coat is smoother than the paint under it and smooth
surfaces are the ones that get rays. Nothing else changes; with `r_vkShine 0` no pixel takes the new paths.

## Limits

* Reflections of the room on brushed metal are still round, only the lamps' highlights are streaks. The same goes for
  bounced light in the path traced mode.
* See-through surfaces (the forward pass) use the plain highlight.
* The direction of the brushing is one angle per material, in the texture's space: brushing in circles needs a mesh
  whose texture coordinates run in circles.
* Lamps with a shape (tubes, panels) still give the three kinds the highlight of a point.

## Testing without the game's data

`tools/shine` builds a room with six balls and plates, pairs of the same material without and with its kind, and
renders it with the software Vulkan driver. See its README.

## The list for D3R

`mods/d3remaster/shine/d3r.txt` names the D3R materials that were sorted by their own pictures: 47 cloth, 17 brushed
metal, 16 lacquer. It goes into the mod folder as `shine/d3r.txt` with the build. `tools/shine/classify.py` made the
candidates (554 of 4826 picture sets) and every kept one was looked at; anything doubtful was left out, so the list is
short on purpose. Not in it: the marines and the player, whose pictures mix armour plates and cloth.
