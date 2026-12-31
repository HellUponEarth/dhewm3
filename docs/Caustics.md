# Light ripples (caustics)

Water throws a moving net of light onto the floor below it and a paler one onto the walls and
ceiling above it. A window pane leaves faint bands in the light that passes through it and a soft
patch of light on what stands in front of it. This page says how the engine makes both, what it
costs, where it falls short, and what tracing the same light would cost.

## How it works

Tracing this light needs many rays (see below), so normal play works it out instead.

1. **Finding the surfaces** (`renderer/Caustics.cpp`). Four times a second, or when the viewer has
   moved 64 units, the entities around the viewer are searched for liquids (liquid models, water
   materials) and window panes (the same test the glass reflections use, `R_IsWindowPane`). Each
   becomes one flat rectangle. The nearest `r_vkCausticsSurfaces` within `r_vkCausticsReach` go to
   the view. Surfaces behind the viewer count, because their light falls in front of it.
2. **Handing them to the shaders** (`renderer/Vulkan/vk_caustics.cpp`). The rectangles, their wave
   settings and, for each, up to four lamps that reach it are written to the end of the lighting
   constants. There is no new pass, buffer or texture.
3. **Light that passes through** (`CausticThrough` in `shaders/caustics.glsl`). For a pixel and a
   lamp, the shader finds where the straight line from the lamp crossed the rectangle. The surface
   there is a sum of eight wave trains, so how strongly it gathers or spreads the light is a closed
   formula (the lens formula on the curvature of the waves). The result scales the light of that
   lamp. On average it is 1: light is moved, never added.
4. **Light that is mirrored** (`CausticMirrored`). The lamp is mirrored in the rectangle; where the
   line from that image to the pixel crosses the rectangle, the same formula applies. This light is
   new, so it is checked with one shadow ray (`r_vkCausticsShadows`).
5. Water with `r_liquidSim 1` adds the ripples that monsters, shots and the player leave: their
   curvature is read from the ripple texture and joins the waves.

Both the normal renderer (`lighting.comp`) and the path traced mode (`pt_path.glsl`) call the same
two functions, so the look matches.

## Cvars

| Cvar | Default | Meaning |
|---|---|---|
| `r_vkCaustics` | 1 | 0 = no light ripples, the picture as before |
| `r_vkCausticsWater` | 1 | strength of the ripples of water, 0 = none |
| `r_vkCausticsGlass` | 1 | strength of the bands of panes, 0 = none |
| `r_vkCausticsMirror` | 4 | strength of mirrored light. 1 = what physics gives (2 % off water, 8 % off glass), which is hard to see; 4 is a choice for looks |
| `r_vkCausticsShadows` | 1 | shadow rays for mirrored light: 0 none (leaks through walls), 1, 2 |
| `r_vkCausticsBrightest` | 4 | cap on how much a ripple may brighten a lamp |
| `r_vkCausticsSurfaces` | 8 | surfaces per view, up to 12 |
| `r_vkCausticsReach` | 384 | how far from the viewer surfaces are looked for |

## Cost

- CPU: one walk over the entity list four times a second, a fraction of a millisecond.
- GPU, no surface near: one loop over at most 12 boxes per pixel that fails at once.
- GPU, pixel near a surface: per lamp one line-rectangle test and 8 sines and cosines, plus 4
  texture reads for simulated water. Mirrored light adds up to four lamps per surface and one
  shadow ray each where it arrives.
- Memory: the lighting constants grow by about 1.6 KB.

None of this was measured on a real graphics card: the cloud test runs on a software renderer,
where frames with and without it took the same time within noise. Expect the cost only in rooms
with water or windows; measure it there with `r_vkCaustics 0` and `1`.

## Limits

- A surface is one flat rectangle. A curved tank or a pane in pieces gets a rough fit.
- The waves are a formula, not the animated texture of the material, so the net does not line up
  wave by wave with what the surface shows.
- A surface mirrors only lamps that are in the light list of the view. With bounce light off, a
  lamp that lights nothing in view is not in it.
- Light through glass is subtle on purpose: old panes bend light very little.
- Only the four strongest lamps of a surface are mirrored.
- No colour split (rainbow edges), no caustics from curved objects such as bottles or pipes.

## What traced caustics would cost

Looked into, not built. Three ways exist:

1. **Photons from the lamps** (what the RTX caustics of other games do). Shoot rays from each lamp
   at the water or glass, bend or mirror them, and add up where they land in a screen-sized or
   world grid; then blur and keep them over time. For a clean net it needs about one to four
   photons per screen pixel covered, per lamp: at 1080p roughly 1 to 4 million extra rays per frame
   for one lamp over a pool, two bounces each. Estimate: 2 to 5 ms on an RTX 3070 class card, 4 to
   8 ms on an RTX 2060, plus two full-screen buffers (about 32 MB at 1080p) and its own denoiser.
   That alone would break the 60 FPS target on the weakest card we aim at.
2. **Connecting through the surface in the path tracer** (manifold next event estimation). Each
   path vertex near water solves for the point on the surface that bends light from the lamp to it.
   Exact for any shape, no extra buffers, but several iterations with a ray each per vertex:
   estimate 20 to 40 % more time per path traced frame near water, and noisy on sharp ripples.
   Fits the path traced mode only.
3. **Letting the path tracer find them by chance.** No code, but paths almost never hit a small
   lamp through a bent surface: thousands of samples per pixel. Useless in real time.

Recommendation: the worked-out ripples for play, as built. If traced ones are wanted for stills
and videos, option 1 behind a cvar for the path traced mode is the one to build, because it also
handles curved glass and reuses the ray tracing structures we have; it is about a week of work and
needs a real card to tune. These times are estimates from published figures, not measurements.
