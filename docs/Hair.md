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
