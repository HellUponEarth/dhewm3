# Realistic eyes

Doom 3 paints the white of an eye on the head and multiplies a flat picture of the iris over it (`deform eyeBall`).
With `r_eyes 1` (the default) the small patch that carried that picture is drawn as the eyeball itself:

- a **clear, wet front**: a dome over the iris that is rounder than the ball, as on a real eye. It mirrors lamps as a
  small sharp highlight and takes part in the ray traced reflections;
- the **iris behind it**: the view ray is bent where it enters the dome and meets the iris further in, so the iris
  lies at a depth and shifts against the white when the eye is seen from the side;
- light is bent onto the iris the same way, which lights the half of it that lies away from a lamp at the side;
- fine fibres in a colored iris when the camera is close (the pictures are 128 texels across); a clouded, dead iris
  stays clouded;
- the white is off white, redder towards the corners and shaded under the lids.

`r_eyes 0` is the original path: the picture multiplied over the head, nothing else runs.

## What gets it

Every material with `deform eyeBall` whose picture is a `blend filter` stage: the humans and the zombies. Nothing has
to be changed in the materials or models. Eyes that glow (`blend add`) and eyes that are only painted on a monster's
skin stay as they are.

One optional material keyword:

    eyeIris <radius>    radius of the iris in its picture, in widths of the picture (default 0.145)

## How it works

| Where | What |
| --- | --- |
| `renderer/Material.cpp` | finds the picture stage of an eye (`idMaterial::EyeStage`), parses `eyeIris` |
| `renderer/tr_deform.cpp`, `renderer/Eyes.cpp` | `R_EyeballDeform` knows where the eye looks; `R_Eye_SetVertexes` writes that into the patch's vertexes (gaze as normal, the picture's axes as tangents, sizes in the color) and gives the patch bounds |
| `renderer/Vulkan/vk_scene.cpp` | a lit eye is a solid surface of the visibility buffer with the picture as its color; the forward pass leaves the picture stage out |
| `shaders/eye_surface.glsl` | `EYE_Evaluate` (dome, bent ray, iris mask, tint) for the material pass, `EYE_DirectLight` for the light passes |
| `shaders/material_eval.glsl` | writes the G-buffer: shading model `SHADING_EYE`, normal = the wet front, specular color = the normal below it and the iris mask |
| `lighting.comp`, `pt_common.glsl`, `reflect_*.comp`, decals | light it, reflect in it (2.5 % head on), keep the packed normal under decals |

The surface record of the scene is not changed.

## Limits

- The white is no longer the one painted on the head, so its veins and stains are gone under the patch. Its
  brightness was set by eye on a few heads to stay as dark as before; `EYE_WHITE` in `eye_surface.glsl` is the value.
- The patch has a hard outline where the picture used to fade into the skin.
- The lids are told apart by the height in the model.
- The cost is a few hundred pixels per face up close; not measured on a real graphics card.
