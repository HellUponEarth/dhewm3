# Bindless textures and draw call merging

Two renderer features modeled on idTech 7 ("Rendering the Hellscape of Doom Eternal", SIGGRAPH 2020:
GPU geometry merging on top of a fully bindless pipeline). Both are off by default; with the
default cvars nothing of them is allocated and the renderer is unchanged.

## Draw call merging (`r_drawMerge`)

The depth prepass of the original renderer draws every surface (and every alpha tested stage) with
its own `glDrawElements`, vertex buffer, matrix and texture. With `r_drawMerge 1` the surfaces that
share render state are drawn with **one call per group**:

- Static geometry is copied once into a shared geometry pool (positions + texture coordinates, 20
  bytes per vertex). Geometry that changes every frame (animated and deformed models) is streamed
  into a per view buffer instead.
- Surfaces are grouped by model view matrix (entity, incl. weapon / model depth hacks), scissor
  rectangle, polygon offset and solid / alpha tested. The indexes of a group are rebased into one
  index buffer.
- Solid groups are drawn through the same fixed function transform as the original pass, so the
  later `GL_EQUAL` depth tested light passes still match exactly.
- Alpha tested groups (needs `r_bindlessTextures 1`) are drawn with one `glMultiDrawElements` and a
  GLSL program that uses `ftransform()` (invariant with fixed function) and `gl_DrawIDARB` to find
  the texture matrix, alpha reference, stage alpha and bindless texture of each draw. With
  `GL_ARB_shader_ballot` the texture fetch is scalarized, like idTech 7's NonUniformResourceIndex
  loop, so it is correct on GPUs that mix pixels of several draws in one wave.

What stays on the original path: views with mirror clip planes, subview (mirror / camera)
surfaces, alpha tested stages with texgen, cinematics or generated images, surfaces without CPU
side vertexes or indexes, and groups smaller than `r_drawMergeMinSurfs`.

| cvar | default | meaning |
|---|---|---|
| `r_drawMerge` | 0 | 1 = merge depth prepass draws |
| `r_drawMergeMinSurfs` | 2 | smallest group that is merged |
| `r_drawMergeDynamic` | 1 | also merge animated / deformed geometry (streamed every view) |
| `r_drawMergePerforated` | 1 | also merge alpha tested surfaces (needs `r_bindlessTextures 1`) |
| `r_drawMergePoolMegs` | 32 | size of the static geometry pool |
| `r_drawMergePoolResetFrames` | 60 | a full pool is emptied and refilled at most this often |
| `r_showDrawMerge` | 0 | print the statistics of every depth prepass |

Requirements: vertex buffer objects (solid surfaces). Alpha tested surfaces also need OpenGL 4.0,
`GL_ARB_shader_draw_parameters`, shader storage buffers (4.3 or the extension + 420pack),
`GL_ARB_bindless_texture`, and `GL_ARB_shader_ballot` or `GL_NV_gpu_shader5`. Missing pieces only
send those surfaces back to the original path.

Cost with `r_drawMerge 1`: `r_drawMergePoolMegs` of GPU memory; CPU copies of the indexes of merged
surfaces every view (the original path with `r_useIndexBuffers 0` sends them every draw too), a
second copy of animated vertexes, and one upload per static surface when it enters the pool. When
the pool is full it is reset and refilled (a short upload spike).

## Bindless textures (`r_bindlessTextures`)

A global table of `GL_ARB_bindless_texture` handles: a loaded 2D file image gets a handle and a slot
the first time a bindless path asks for it; the table is a shader storage buffer that shaders index
with the slot. It is used by the merged alpha tested draws, and other GPU driven paths can use it
(see `tr_local.h`).

| cvar | default | meaning |
|---|---|---|
| `r_bindlessTextures` | 0 | 1 = keep the table, 0 = original texture binding only |
| `r_bindlessMaxTextures` | 8192 | slots in the table (8 bytes each) |

A texture becomes immutable once it has a handle. Only file images get one (generated images are
re-uploaded into the same texture object), and changing `image_filter` / `image_anisotropy` /
`image_lodbias` reloads the images that had a handle instead of changing them.

## Testing

```
r_drawMerge 1
r_bindlessTextures 1
r_showDrawMerge 1     // prints surfaces, merged draws and pool use per view
```

Compare `r_drawMerge 0` / `1` screenshots (they should match exactly) and the frame time in busy
areas; `r_showDrawMerge 1` should show most solid world surfaces in few merged draws.
