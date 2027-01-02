# Light ripples (caustics)

Water throws a moving net of light onto the floor below it and a paler one onto the walls and
ceiling above it. A window pane leaves uneven bands with faint colour edges in the light that passes through it, a
soft patch of light on what stands in front of it, and it lets the lamps of its room light the
floor and walls on its dark side (window light). This page says how the engine makes both, what it
costs, where it falls short, and what tracing the same light would cost.

## How it works

Tracing this light needs many rays (see below), so normal play works it out instead.

1. **Finding the surfaces** (`renderer/Caustics.cpp`). Four times a second, or when the viewer has
   moved 64 units, the entities around the viewer are searched for liquids (liquid models, water
   materials) and window panes (the same test the glass reflections use, `R_IsWindowPane`). A water
   surface becomes one flat rectangle. A glass surface is split into its flat panes, up to six (a
   booth with several windows, both faces of a thick pane; two faces at one place count once); what
   has no flat pane but is round becomes a tube (pipes, tanks). A pane that is broken in part fades
   by the share of it that is left. `listCaustics` prints what was found in the level and why the
   rest was left out. The nearest `r_vkCausticsSurfaces` within `r_vkCausticsReach` go to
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
5. **Window light** (in `CausticMirrored`). id's lamps end at the walls of their room, so a lit
   office never lit the corridor in front of its window. For a pixel on the side of a pane away
   from the lamp, the lamp's light is taken where the line to it crosses the pane, with the pane's
   bands, and checked with a shadow ray that starts on the lamp's side of the glass. What the lamp
   already gives that pixel directly is taken off, so nothing is lit twice and no edge shows where
   the lamp's own volume ends. `r_vkCausticsWindowLight` scales it, 0 removes it.
6. **Tubes** (`CausticTube`). A round tube or tank works as a cylinder lens: light that crosses it
   gathers in a line behind it and thins beside it.
7. Water with `r_liquidSim 1` adds the ripples that monsters, shots and the player leave: their
   curvature is read from the ripple texture and joins the waves.

Both the normal renderer (`lighting.comp`) and the path traced mode (`pt_path.glsl`) call the same
two functions, so the look matches.

## Cvars

The five strengths a player tunes by eye are also in the F10 menu.

| Cvar | Default | Meaning |
|---|---|---|
| `r_vkCaustics` | 1 | 0 = no light ripples, the picture as before |
| `r_vkCausticsWater` | 1 | strength of the ripples of water, 0 = none |
| `r_vkCausticsGlass` | 1 | how uneven window glass is: 1 = clearly seen, 0.3 = faint as before, 0 = flat |
| `r_vkCausticsGlassSharp` | 4 | how sharp the lines behind glass are. Lamps are larger than their fixtures for soft shadows, which smears the lines: 1 = soft blotches, higher = finer, brighter lines |
| `r_vkCausticsGlassColor` | 1 | colour edges on the bands of glass, 0 = none |
| `r_vkCausticsWindowLight` | 1 | light that lamps throw through a window onto its dark side, 0 = none, up to 4 |
| `r_vkCausticsShow` | 0 | test: paints where light of panes and tubes lands |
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

- A pane is a flat rectangle, a tube a straight cylinder. Bottles, bent pipes, small door
  windows with several faces, telepad and fridge glass are not found (`listCaustics` names them).
- Breakable panes have no model until the player has seen them once, so they join then.
- Window light is new light in the picture. It is the one part of this that brightens dark
  corridors; `r_vkCausticsWindowLight` is the slider for it.
- Large ceiling panels give softer bands than small lamps, as in reality;
  `r_vkCausticsGlassSharp` sets how much of a lamp's size counts.
- The light of a tube was too faint to make out in the cloud test pictures.
- The flashlight through a window: its spot behind the glass gets broad, weak patches only. The
  player always sees that spot through the same dirty, frosted pane, which hides fine lines, and
  it is far behind the glass. A small lamp whose light lands in plain view shows clear bands.
- No lamp light crosses the tubes checked in Administration (their glow is not a lamp), so a
  stronger setting changes nothing there.
- The waves are a formula, not the animated texture of the material, so the net does not line up
  wave by wave with what the surface shows.
- A surface mirrors only lamps that are in the light list of the view. With bounce light off, a
  lamp that lights nothing in view is not in it.
- Light through glass is subtle on purpose: old panes bend light very little.
- Only the four strongest lamps of a surface are mirrored.
- The colour split is three samples of the same formula, not a spectrum.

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

For glass (looked at again for the window light): the answer is the same. Window glass in the
levels is flat and lit by large panels, so traced light through it would give the same soft patch
the formula gives, at the cost above. Traced caustics would only pay off for curved glass under
small lamps, which the levels hardly have. Both modes therefore use the worked-out light.
