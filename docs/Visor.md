# The visor: water drops, blood, frost and fogging

Written by Claude (AI). For Doom 3 and Resurrection of Evil, Vulkan renderer.

The player looks through glass, and things land on it: water beads on it and runs down, blood of a close kill splashes
across it and dries, cold rooms ice it over from the rim and breath fogs it. All of it is one layer, drawn in one pass
over the finished picture. The HUD is drawn afterwards and stays clean.

## Who does what

| Part | File | |
|---|---|---|
| The drops | `neo/renderer/Visor.cpp` | keeps up to 256 drops, lets them run, merge and dry, paints them into a small picture |
| The pass | `neo/renderer/Vulkan/vk_visor.cpp`, `shaders/post_visor.comp` | draws the view through that picture |
| Frost and fogging | `shaders/visor_frost.glsl` | drawn from two numbers, no picture |
| When something hits the glass | `neo/game_shared/VisorDrops.cpp` | blood bursts, steam, drips, coming out of water |

The game talks to the renderer through the console command `visorSplash`, because a new function of the renderer would have
to be added to an interface that every game library is built against. The room's cold and warmth reach the shader through
two cvars that `renderer/RoomTemperature.cpp` writes every frame: `r_vkVisorFrost` and `r_vkVisorMist`, 0 to 1.

## How the drops behave

* A small drop sticks where it landed and dries up. A large one is too heavy: it runs down, wanders a little, swallows what
  it touches and leaves a row of beads behind.
* Blood is thick. Thrown outwards from where it hit, it smears a short way, slower every second, and leaves a film where it
  stood. The drops shrink into the film and the film fades. A red drop is dark red at its thin rim and nearly black where
  it stands thick: the light that passes through it is counted with the transmittance the blood on the floors uses.
* Turning the head fast pushes loose drops sideways.
* A circle around the crosshair never takes drops (`r_vkVisorAim`): splashes are moved to its rim, and what runs through
  it fades out.
* Only red blood. The green blood of spiders leaves the visor clean.
* Not in cutscenes, not in third person, not in a headset. Nothing is saved: a loaded game starts with clean glass.

## What throws something at the glass

* Blood: every burst of the 3D blood (`idBloodFluid::Burst`) within 72 units in front of the eyes, more the nearer it is.
* Steam: particle emitters of the level with `steam`, `spray`, `mist` or `sprinkler` in the name of their effect, and the
  broken pipes of `game_shared/SteamLeaks`, while the player stands in the jet.
* Drips: emitters with `drip`, `water` or `leak` in the name, when they are overhead.
* Water: when the player's head comes up out of it.

The words are a guess at how id's level designers named their effects. To add one, see `STEAM_WORDS` and `DRIP_WORDS` in
`VisorDrops.cpp`.

## Settings

| Setting | Default | |
|---|---|---|
| `r_vkVisor` | 1 | 0 = a clean view as before: no pass, no drops |
| `r_vkVisorAim` | 0.1 | radius of the clear circle around the crosshair, share of the view's height |
| `r_vkVisorDry` | 1 | how long things stay: 2 = twice as long |
| `r_vkVisorRefract` | 1 | how strongly a drop bends the picture behind it |
| `g_visorBlood` | 1 | amount of blood from close kills, 0 = none. Off in "Original Doom 3" |
| `g_visorWater` | 1 | amount of water from steam, drips and diving, 0 = none |

To try it: `visorSplash water 2`, `visorSplash blood 1.5 0.7 0.4` (amount, then where on the view: 0 0 is the top left),
`visorClear`. Frost and fogging by hand: `r_vkVisorFrost 0.7`, `r_vkVisorMist 0.7` (the room overwrites them once the
room temperatures are in the build).

## Cost

Nothing while the glass is clean: no pass runs, and the full size image is only made when the first drop lands. With
something on the glass: one upload of 590 KB and four texture reads per pixel, thirteen where it is fogged or iced. On the
processor up to 256 drops and five small fields per frame. Not measured on a real graphics card yet.
