<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: LICENSE.txt in mods/d3remaster SPDX-License-Identifier: CC-BY-NC-SA-4.0 -->
Level reworks: one unified diff per map against the original .map source, named after the
map path, e.g. `maps/game/mars_city1.map` -> `game/mars_city1.patch`. Create one with

    git diff --no-index original/mars_city1.map reworked/mars_city1.map > game/mars_city1.patch

d3remaster.py applies them to the player's maps and writes the result into the mod folder;
compile it in game with `dmap game/mars_city1` (aas too with `runAAS`).
