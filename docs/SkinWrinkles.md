# Skin that wrinkles when it moves

Skin can't get shorter. Where an animation bends a neck, an elbow or a knee, opens a jaw or frowns a brow, the skin that is left over stands up in folds; on the other side of the joint it is pulled tight and smooth. The engine works this out for every animated model while it plays. Nothing has to be modelled or painted, so every character and monster has it, the original ones and remade ones alike.

| Setting | Default | |
|---|---|---|
| `r_vkSkinWrinkles` | 1 | 0 = the former picture. Needs `r_vkGpuSkinning 1` |
| `r_vkSkinWrinkleStrength` | 1 | how deep the folds get; 0.5 = half, 2 = twice |
| `r_vkSkinWrinkleSize` | 0.3 | distance between two folds in units (an inch each). The folds of a place are between this and twice this apart |
| `r_vkShowSkinWrinkles` | 0 | tints models by what their skin does: red = pressed together in one direction, yellow = from all sides, blue = stretched |

The first two are in the F10 menu.

## What it costs

Three more numbers per vertex of an animated mesh (about a tenth more of its memory on the graphics card), one more loop over the triangles around each vertex when a model is posed, and a few folds worked out for each pixel of skin that is pressed together. Skin at rest and everything that isn't an animated model take the short way out. With `r_vkSkinWrinkles 0` the numbers aren't stored and neither shader does any of it.

Measured on a real graphics card: not yet.

## How it works

1. **The mesh at rest.** When a model is loaded, `R_BuildRestMetric` (`renderer/tr_trisurf.cpp`) notes for every vertex how long the surface around it is, along the texture's two directions.
2. **The pose.** `skin.comp` poses the vertexes on the graphics card. Afterwards it measures the same lengths again and compares (`MeasureWrinkle`): how much shorter the skin got, from which direction it is pushed, whether it is pushed from all sides, how far it is stretched. The answer goes into the vertex colour, which animated meshes never used.
3. **The folds.** The material pass (`material_eval.glsl`) reads it for each pixel and calls `WrinkleRelief` (`skin_wrinkles.glsl`), which tilts the normal map and shades the bottom of the folds. Stretched skin gets flatter and shinier.

The folds are fixed on the skin, as real ones are: a pose doesn't move them, it makes them deeper. There are three sets, 60 degrees apart, and each shows as far as it lies across the push. Their size follows the size of the body part and not the texture, so a face and a back that share a texture fold alike. Folds too small for the screen fade out before they flicker.

Hard things on the same texture stay as they are: metal by its metalness, and for materials without one by a bright specular map.

## Materials

| Keyword | |
|---|---|
| `wrinkles <depth> [<distance>]` | scales both for this material: `wrinkles 2 1.5` = twice as deep, half again as far apart. For thick hide, or to give a stiff-named material folds |
| `noWrinkles` | this material never folds |

Without a keyword every lit material of an animated model folds, except those whose name says they can't: `metal`, `weapon`, `gun`, `mech`, `sentry`, `turret`, `chain`, `hammer`, `visor`, `helmet`, `glass`, `eye`, `teeth`, `bone`, `skull`, `skeleton`, `horn`, `claw`, `hair`.

## Limits

- Only models the graphics card poses: with `r_vkGpuSkinning 0`, on meshes with unsmoothed tangents and for the first frames of a new model there are no folds.
- The folds are shading. The outline of an arm stays smooth.
- The measure is taken against the pose the mesh was made in. A monster built with its arms out has creased armpits when its arms hang, which is right; a model whose skin was already folded in that pose only folds further.
- Ray traced reflections and bounce light see the skin without folds.
- A material that uses the vertex colour on an animated model keeps it and gets no folds.

## Where to change what

| | |
|---|---|
| Shape of a fold, how they wander and break up | `WrinkleFolds` in `skin_wrinkles.glsl` |
| How deep for how much pressure, when they start | `WRINKLE_*` at the top of that file, `WrinkleRelief` |
| What else pressed or stretched skin does (colour, shine) | the block after the wet film in `EvaluateMaterial`, `material_eval.glsl` |
| Which materials | `stiff` in `VK_MaterialLook`, `vk_scene.cpp` |
| The measure itself | `MeasureWrinkle`; both sides must agree: `R_BuildRestMetric` and `PosedMetric` in `skin.comp` |

After changing a shader run `renderer/Vulkan/shaders/compile_shaders.py`.
