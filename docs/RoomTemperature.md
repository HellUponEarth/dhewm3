# Room temperature: frost, breath and shimmering air

Written by Claude (AI). Engine and game code, for Doom 3 and Resurrection of Evil.

Every room of a level (portal area) has a temperature in degrees Celsius.

| Temperature | What shows | Where it is made |
|---|---|---|
| below 0 | frost on walls, floors and props: patches just below freezing, everything covered at 20 below | `shaders/frost_surface.glsl` |
| below 7 | the breath of the player and of the living near them | `neo/game_shared/Breath.cpp` |
| above 35 | the air shimmers, more the more hot air the eye looks through | `shaders/room_shimmer.frag` |

Between 7 and 35 degrees nothing is drawn and nothing costs anything, and that is where a room is that nobody said anything
about (18 degrees). `r_vkRoomTemperature 0` makes every room mild: the former picture.

## Where a room's temperature comes from

The first that says something wins (`idRoomTemperature::Resolve` in `neo/renderer/RoomTemperature.cpp`):

1. `leveltemps.txt` in the game folder: a place or the room's name in the block of the level.
2. The map: the key `temperature` on the `info_location` of the room.
3. A word in the room's name: "Freezer", "Coolant", "Airlock", "Reactor", "Furnace"... The list is the `"*"` block of the
   built in table, `TEMP_BUILT_IN` in `RoomTemperature.cpp`.
4. The room's own surfaces: open sky (6 below), lava (60), a third or more of it the flesh of hell (44).
5. The `default` of the level's block: the caverns are cold, the plasma plant warm, hell hot.

The words and numbers of 3 to 5 are guesses made without walking the levels. To correct a room, stand in it and type

    roomTemp -18

The room is then 18 below, at once, and the line is kept in `leveltemps.txt`. `roomTemp` alone prints the room, its
temperature and which of the five rules gave it; `roomTemp clear` takes the room's line out again. The maps themselves are
never written.

`leveltemps.txt`:

    "mars_city1" {
        "default" "19"              // every room nothing else is said about
        "Kitchen" "-18"             // the room with these words in its name (the name the HUD shows)
        "at 120 -340 64" "-18"      // the room around this place: what roomTemp writes
    }
    "*" { "freezer" "-18" }         // words looked for in the room names of every level

A block is for every level whose name starts with its name, the longest name wins. `writeLevelTemps` writes the engine's
own table there to change it, `reloadLevelTemps` reads the file again. `r_vkRoomTemperatureTry -20` gives every room of
the level that temperature without a file, to look at the effects.

With the original game library the rooms have no names (rule 2 and 3 are the game's part), and nobody breathes.

## How it is drawn

The temperatures are one small 3D texture over the whole level, at most 128 x 128 x 64 cells, made when the level starts
(`idRoomTemperature::Build`). A cell has the temperature of the room its middle is in; the result is blurred once, so a
door has no hard line across it and the cold creeps a little through a wall. A level without a room below 0 or above 35 has
no texture.

* Frost is a part of the material passes (`material_eval.glsl` calls `FrostCoat`). No texture: the ice grows out of noise
  in the space of the level, so it runs across tiles and needs nothing painted. It is grey blue and stays dark in a dark
  room, covers what faces up first, makes surfaces rougher and less metallic, and glitters under a lamp that moves. What
  lives, what the player carries, liquids and hair get none.
* The shimmer (`VK_Temperature_Shimmer` in `vk_temperature.cpp`) runs after the smoke and before the upscaler. Each pixel
  takes six samples of the temperature along its ray and is read from a copy of the scene, up to 0.4 % of the view's
  height off, in a pattern that rises. A hot room seen through a door shimmers, the cool corridor in front of it does not,
  and neither does the weapon.
* Breath is smoke of `idSmokeParticles` from a particle made in `MakeCloud()` with id's smoke picture. The live gas
  (`r_vkVolumetricParticles`) takes it over, so it drifts and is lit by the lamps around it. The player breathes every four
  seconds, faster after running. Machines, lost souls and the small spiders don't; the key `breath` in an entity's def
  overrules that.
* The visor: `R_RoomTemperature_Visor` sets `r_vkVisorFrost` and `r_vkVisorMist` (0 to 1) for the visor layer to draw.
  Ice grows while the visor is below freezing; it fogs up for a few seconds when it comes out of the cold into warm air.

| Setting | Default | |
|---|---|---|
| `r_vkRoomTemperature` | 1 | 0 = every room is mild, none of this runs |
| `r_vkFrost` | 1 | 0 = no frost, 2 = everything covered already at 10 below |
| `r_vkFrostBrightness` | 1 | how light the frost is |
| `r_vkHeatShimmer` | 1 | 0 = none, 2 = strongest |
| `g_breath` | 8 | how many near the player breathe visibly; 1 = only the player, 0 = nobody |
| `g_breathDistance` | 700 | how far away breath still shows |

## Cost

Frost: one sample of the temperature texture per pixel in levels that have a freezing room, six noise lookups more where it
freezes. Shimmer: a copy of the scene and one full screen triangle, only within 1024 units of a hot room (`r_vkPassTimes`
row "heat shimmer"). Breath: a temperature lookup per breath and five small puffs of gas each. Not measured on a real card yet.

From other code: `gameRenderWorld->Temperature( point )`.
