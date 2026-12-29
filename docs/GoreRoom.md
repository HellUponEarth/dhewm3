# Gore test room

`d3r_gore_room` is a bright level for showing the gore and the ray tracing on video. `tools/d3r/gore_room.py` writes all
of it: map, script, signs and materials. It needs no change in the engine.

| Place | What it shows |
|---|---|
| Six bays, north wall | bullets, shotgun, chainsaw and scalpel, explosions, guts and organs, burns and green blood. The monsters stand still. |
| Stairs, south | blood that runs down steps and drips from a low roof |
| Pen, south | monsters that are awake |
| East room | ray traced mirror, balls from chrome to matte, soft shadows of a fan and of posts at five distances, a red and green corner for bounced light |

The signs are buttons. You can't die, and ammunition refills itself. CLEAN THE ROOM loads the level again. The ray tracing
buttons change a setting for six seconds and then put the player's own value back; quitting the game within those six
seconds keeps the changed value.

Bounced light can't be seen at the default `r_vkGIIntensity 0.1` (the value is squared), so its button shows the full
strength instead of switching it off.

## Building

    python3 tools/d3r/gore_room.py base/zz_d3r_gore_room.pk4
    dhewm3 +dmap d3r_gore_room +quit
    python3 tools/d3r/gore_room.py zz_d3r_gore_room.pk4 --compiled <save folder>/base/maps

With `--d3r` it uses the tile of the D3R texture mod; put that pack into the D3R folder. Start it with
`+devmap d3r_gore_room`.
