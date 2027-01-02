# Lamps with a shape and a light profile

A light of a Doom 3 level is a point that shines the same in every direction. The lamp it stands for is a tube, a
panel or a bulb in a housing, and no real lamp shines the same all around. The renderer now works out both for every
light that stays where it is. Nothing in a level file changes: the lights keep their place, colour, size and pictures.

Code: `neo/renderer/LampShapes.h` (overview and where to start a change), `LampShapes.cpp`,
`Vulkan/shaders/lamp_shape.glsl`, `Vulkan/shaders/lamp_profile.glsl`.

## What you see

| | Before | Now |
|---|---|---|
| Shadows | every lamp is a ball: the same soft edge all around | a tube softens shadows along its length and keeps them sharp across it; a panel softens both ways by its sides |
| Highlights on smooth surfaces (PBR materials, `r_pbr 1`) | a dot | a streak under a tube, a patch under a panel, a round spot under a bulb, larger and weaker the closer and bigger the lamp |
| Where the light goes | the same in all directions | by the lamp's profile: more straight out from a ceiling or wall lamp, less back into what it hangs on |

## The shape of a lamp

Found once per light, at the first look at it (`R_Lamps_Resolve`):

1. **The lamp model the light sits in.** The nearest model within 32 units whose material has a glowing (added)
   picture, whose name has `light` or `lamp` in it (or a block of its own) and whose glass is no larger than 96 units. The box around its glowing surfaces is the lamp: long and thin is a tube, flat is a panel, the rest a bulb.
   Most of id's lamp models use one material for housing and glass, so the box is the whole fixture; a block in
   `lamps/*.txt` gives the real size where that matters.
2. **A block in `lamps/*.txt`** for that model or for the light's material (see below).
3. **The name of the light's material**, when there is no model: `fluor`, `tube`, `strip` make a tube along the
   longest side of the light, `panel` a panel. Lamps that are part of the level's walls are found this way.
4. Otherwise the ball it was, of the size `r_vkLampScale` gives it.

A tube or panel never reaches into a wall: its length ends at 80 % of the way to the level's geometry.
Lights that move (swinging lamps, muzzle flashes, the flashlight), the sun and ambient lights stay as they were.

## The profile of a lamp

The direction a lamp shines in is away from the nearest wall, floor or ceiling within 32 units; a spot light shines
where it points. A lamp further from everything shines all around, as before.

**Only a lamp we are sure of gets a profile**: one with a block in `lamps/*.txt`, or a lamp model (1 above) with its
light at or in front of the glass, no further from it than the glass is large, no second lamp about as near, and the
same wall behind lamp and light. Most lights of a level are no lamp: mappers put them a hand's width in front of a
door or a floor to light it, and a profile aimed away from that wall would turn it black. Those shine all around.

A profile is a photometric file as lamp makers publish them for their products: **IES LM-63, type C** (`.ies`), the
versions of 1986 to 2002. Put files into `lamps/` of the game folder or a mod and name them in a block. Without a
block, a mounted lamp gets one of the built-in profiles, which are formulas for common lamps and **not** measurements
of a product:

| Name | Lamp | Given to |
|---|---|---|
| `bulkhead` | bulb under a dome on a wall or ceiling: 8 % more straight out, a quarter into its wall | bulbs |
| `tube` | bare tube on a batten: 3 % more straight out, the batten shades what is behind | tubes |
| `panel` | flat glowing panel: 9 % more straight out, a tenth behind it | panels |
| `downlight` | bulb deep in a can, a cone | by name only |

The three that lights get by themselves are careful: **to the sides they leave the light exactly as it was**, add a
little straight out of the lamp and take light from the wall or ceiling the lamp hangs on. More than that little made
the test room brighter than its lights were tuned for. A real lamp is weaker to its sides, but
the lamp of a lift or a closet lights its doors and walls from the side, and with the game's weak bounce light they went
dark. A measured file or `downlight`, named in a block, is used as it is.

**Brightness.** A measured profile is scaled so that a room keeps the brightness its lights were tuned for: its mean
over the directions the lamp faces counts in full and the light it no longer throws back at its own ceiling or wall is
handed out again for six tenths (`LAMP_PROFILE_BACK` in `LampShapes.cpp`, fitted in a test room).

No photometric file of a manufacturer is part of this repository: they belong to their makers. Files you add are yours
to check.

## lamps/*.txt

```
// the model of a lamp, or a light material
models/mapobjects/lights/cagelight/cagelight.lwo {
	shape	tube 48 3				// tube <length> <thickness>, panel <length> <width> or bulb <diameter>, in units
	along	x						// optional: the model's axis the length runs along (a material: the light's axis)
	across	y						// optional: a panel's width
	profile	lamps/vapor_tight.ies	// a file, or bulkhead, tube, panel, downlight, none
}
```

Read when a level loads. `listLamps` in the console prints what became of every light seen so far.

## Settings

| Cvar | Default | |
|---|---|---|
| `r_vkLampShapes` | 1 | 0 = every lamp is a ball again (shadows and highlights as before) |
| `r_vkLampProfiles` | 1 | how much the light follows the profile, 0 = the same in all directions |

Both are in the F10 menu. Shapes need `r_vkLampSizes 1` (the default); `r_vkShadowSoftness` scales them like the balls.
With both at 0 the picture is the one from before.

## Cost

The same number of shadow rays. A shaped highlight is a few sums per light and pixel, a profile one more small texture
read per light and pixel. At a level load, each light looks for its lamp model and asks the level for the walls around
it once.

## Not done

- Translucent surfaces (forward pass) and the path traced mode's highlights still treat lamps as balls. Path traced
  shadows use the shapes. Bounce light, fog and smoke follow the profiles and keep their own, simpler shadows.
- Materials without PBR data keep their old highlight.
- Lamps built from the level's own brushes have no model to measure, see 3 above.
- Highlights of shaped lamps come out a little brighter than the dots they replace (about 4 % more light in the test
  room's pictures, all of it in the highlights). A check of the sums is in `tools/lamps/energy.py`.
- Tested in a small test room on a software renderer only (`tools/lamps/`), not on a level of the game.
