# Real hair

Characters can have hair made of layers of narrow strips with strands painted on them, over the hair painted on their heads. Light runs along the strands, shines through at the edges and leaves the two highlights real hair has.

| Setting | Default | |
|---|---|---|
| `r_hair` | 1 | 0 = the original heads, at no cost |
| `r_hairDistance` | 512 | farther away than this the painted hair is shown. Zooming in counts as coming closer |

## Why strips

A single hair is thinner than a pixel at any distance the game is played at. Strips need about a tenth of the triangles and go through the same steps as every other surface: shadows, reflections, path tracing, decals and wounds work on them without special cases.

## A head's hair

It is a model of its own beside the head: `swann.md5mesh` gets `swann_hair.md5mesh`. The head, its animations and skins stay as they are. Without that file nothing changes.

- Its joints must have the names of joints of the head. They may be fewer.
- Its materials need the keyword `hair`. The texture's V runs from the root to the tip.
- `hairOn <skin material of the head>`: when one of the game's skins hides the head, its hair goes too.
- `hairWith <skin material> <hair material>`: other hair for a head that a skin gives another face, such as the grey-haired scientist. `textures/common/nodraw` is no hair.
- `pbrMap`: red is the shade between the strands, green the roughness, blue a number of its own for every strand.

`tools/models/hair/hair.py` makes one from a head and its skin texture. Hair grows where it is painted, so a character stays the same person, and every strip moves with the skin at its root: a beard follows the mouth. The styles (length, width, how it is combed) are in `STYLES`.

Heads come from the game, so hair fitted to them does too: make it on a computer with the game, don't share it.

## Where to change what

| | |
|---|---|
| when it is shown, how it is loaded | `neo/renderer/Hair.cpp` |
| how it is lit | `neo/renderer/Vulkan/shaders/hair_surface.glsl` |
| how its edges are cut out | `HairPasses` in `alpha_test.glsl` |
| the strands | `tools/models/hair/strands.py` |

Shots go through the hair and hit the head.

# Strand hair

Up close a head can have hair made of single strands instead: 10,000 to 20,000 curves of its own, after Tafuri, "Strand-based Hair Rendering in Frostbite" (SIGGRAPH 2019). The strips above stay. They are the hair of a head that is far away, of a head without strands, and of everyone with `r_strandHair 0`.

| cvar | default | |
|---|---|---|
| `r_strandHair` | 1 | heads that have a file of strands show them when they are close. 0 = strips everywhere, at no cost |
| `r_strandHairDistance` | 200 | farther away than this the strips are shown. Zooming in counts as coming closer |
| `r_strandHairFull` | 48 | nearer than this every strand is drawn. Each doubling of the distance halves their number and makes them wider |
| `r_strandHairMax` | 20000 | the most strands drawn for one part of a head's hair |
| `r_strandHairMove` | 1 | strands swing, fall and settle. 0 = they keep the shape they were combed to |
| `r_strandHairPixels` | 1.2 | the narrowest a strand is drawn, in pixels. A thinner one covers only a share of them |
| `r_strandHairTwist` | 1 | every strand is turned a little about itself, so the hair also shows to lamps and mirrors at the side |
| `r_strandHairRays` | 1 | strands are in the ray tracing world: they cast shadows and show in reflections and path tracing. 0 saves the refit of their triangles |
| `r_strandHairPoolMB` | 256 | the most graphics memory the combed strands of all loaded heads may take |

## What it costs

A head of 20,000 strands of 8 points: 3 MB of graphics memory once, 11 MB of vertexes in every view that shows it, 280,000 triangles to draw and to refit for the rays, and a few hundredths of a millisecond of the processor for its guides. These are counted from the sizes of the data, not measured on a graphics card. Nothing runs for heads without a file of strands, or with `r_strandHair 0`.

## How it works

- **The file.** `swann.strands` lies beside `swann.md5mesh`. It holds parts (scalp, beard, brows), each with a material and the strip materials it stands in for. A strand is a fixed number of points. The layout is at the top of `StrandHair.cpp`.
- **Movement.** A tenth of the strands are guides. Only they are moved, on the processor: points held at their distances, pulled back to the combed shape (stiff at the root, loose at the tip), kept out of the head, and slowed by the hair around them. Hair shorter than 6 units holds its combed shape whatever its stiffness, the more the shorter it is, as a short hair does not bend under its own weight. Every other strand follows its guide.
- **Drawing.** The graphics card turns the points into ribbons that face the viewer (`strand_ribbons.comp`). A ribbon is never narrower than `r_strandHairPixels`. Where the hair in it is thinner, only that share of the strands is drawn, each whole: which ones is fixed to the strand, and a hair that thins out ends where it falls under its own number. From there the ribbons are ordinary triangles of the scene: visibility buffer, shadows, reflections and path tracing.
- **Fewer strands far away.** The strands of a file are shuffled, so its first half covers the whole head. A head farther away draws fewer of them, each wider.

## The colour

Hair has no paint on it. It is a clear tube with two pigments inside, and its colour is what is left of the light after many such tubes. So a strand material says how much pigment there is, not which colour (`hair_color.glsl`):

```
models/hair/swann_strands
{
	strandHair
	hairMelanin		0.70 0.25		// how much pigment (0 white .. 1 black), how much of it is the red one
	hairTint		1 1 1			// dye, on top of the pigment
	hairRoughness	0.30 0.30		// along the strand (wide or narrow highlight), around it
	hairVariation	0.15			// how much one strand differs from the next
	hairGrey		0.0				// share of strands that have lost their pigment
	hairRootTip		1.0 1.0			// pigment at the root and at the tip, as a share of the middle: 1.5 0.4 is bleached hair growing out
	diffusemap		models/hair/swann_dye.tga	// optional: a picture of the scalp that tints the hair growing there
}
```

The amounts of pigment are those of Blender's Principled Hair shader, so a colour set up there comes out close to it here. Blond is about `0.1 0.5`, red `0.3 1.0`, brown `0.5 0.25`, dark brown `0.7 0.25`, black `0.9 0.1`.

## The light

Three paths through a strand, as in the presentation: light thrown back by its surface (the white highlight), light that goes through it (the glow of hair with a lamp behind it), and light that goes in, is thrown back by the far wall and comes out coloured (the second highlight). The light that other strands pass on is worked out after Zinke et al., "Dual Scattering Approximation for Fast Multiple Scattering in Hair" (2008). How much hair lies between a strand and the lamp comes from how deep the strand lies in the hair, which the tools store for every point: the fallback the presentation names for when there are no deep opacity maps. `hair_strands.glsl` has the formulas and their sources.

## Making strands

- **By hand in Blender:** comb the hair as Hair Curves, a Hair particle system or plain curves, then `blender HEAD.blend --background --python tools/models/hair/blender_strands.py -- HEAD.md5mesh OUT_FOLDER`. It reads the .blend and never saves it. Colour comes from a Principled Hair BSDF if the hair has one. The options are at the top of the script.
- **Grown from the strips' styles:** `tools/models/hair/strand_hair.py HEAD.md5mesh SKIN_TEXTURE NAME OUT_FOLDER [STRANDS]` grows a lock of strands around every strip that `hair.py` would make, with the same lengths, combing and colours.

Both write `OUT_FOLDER/<path of the head>.strands` and a `.mtr`. Copy them into the game folder or a pack. Strands fitted to the game's heads come from the game: don't share them.

## Not done, not tested

- Tested on the software Vulkan driver with a made-up head: loading, movement, drawing, colours, both tools. Not tested: a real graphics card, the frame time, the game's own heads, the Windows build.
- No deep opacity maps and no order-independent transparency: of strands thinner than a pixel a share is drawn whole and the rest left out instead of blended, so thin hair far away is sparser strand by strand than it is in life.
- Guides are moved on the processor. The presentation moves every strand on the graphics card.
- Shots go through the strands and hit the head.

## Where to change what

| | |
|---|---|
| the file, when strands are shown, how they move | `neo/renderer/StrandHair.cpp` |
| ribbons, graphics memory | `neo/renderer/Vulkan/vk_strands.cpp`, `shaders/strand_ribbons.comp` |
| the colour | `shaders/hair_color.glsl` |
| the light | `shaders/hair_strands.glsl` (its table: `tools/models/hair/tt_lut.py`) |
| how thin strands are cut out | `StrandPasses` in `alpha_test.glsl` |
| the tools | `tools/models/hair/strand_file.py`, `strand_hair.py`, `blender_strands.py` |
