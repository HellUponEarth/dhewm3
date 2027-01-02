<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# The playtest bot

A bot that plays the single player levels from start to exit, to find crashes, freezes and dead ends before a
player does. It moves, looks and presses buttons through the same commands a player's keys make, so it opens
doors, rides lifts, picks up key cards, types codes and talks to people the way a player does.

It is off unless `g_playBot` is 1, and then changes nothing in the levels themselves.

## Playing levels through

```
python3 tools/playtest/playtest.py --game <folder with base> --mod <folder with maps/game> mars_city1 admin
```

Without level names it plays every level that has a route. It needs Linux, Xvfb and a Vulkan driver; a software
driver will do, because a small Vulkan layer (`nogpu.cpp`, built on the first run) leaves out the drawing. A level
takes one to ten minutes, three can run at once on four cores (`--jobs`), with 3 to 6 GB of memory each. Fights run
differently every time, so a level the bot didn't get through is played a second time (`--tries`). `--help` lists the
other options.

The result is `index.html` in the `--out` folder, and `report.json` for other programs. The exit code is 0 only if
every level was finished and nothing new was found.

The bot can't do every puzzle yet. `tools/playtest/known.json` lists where it gets stuck in levels that are all
right, so that a report shows what is new. After checking that new dead ends are the bot's own, add them with
`--learn`. A crash, an error or a freeze is never treated as known.

| Verdict | Meaning |
|---|---|
| Can be finished | start to exit without help |
| Finished only with help | the bot was stuck somewhere, was helped past it and went on to the exit |
| The bot needs help here | the same as above, but only at places in `known.json` |
| Can not be finished | it crashed, froze or stopped with an error message |
| Ran out of time | no verdict, give it more `--minutes` |

Every finding comes with the place, a savegame made on the spot (`playbot_finding1` and so on) and a picture. To
get there: copy the savegame into `base/savegames` and load it, or load the level and enter the `setviewpos` line.

**A finding is a place to look at, not proof of a fault.** The bot knows less than a player. It has been wrong
about narrow hatches, jammed doors and codes that are only told in an e-mail. Compare with the original level
before changing anything.

## In the game

| Setting | Default | |
|---|---|---|
| `g_playBot` | 0 | 1 = the bot plays |
| `g_playBotPatience` | 150 | seconds without anything new before it is a dead end |
| `g_playBotFight` | 1 | it shoots at monsters. It can't die, doesn't run out of ammunition, and a monster takes more damage after 5 seconds |
| `g_playBotSave` | 60 | seconds between savegames, which tests saving as well. 0 = never |
| `g_playBotDebug` | 0 | also log every goal and detour, and write a map of the places it knows at a dead end |

## How it works

- `neo/game_shared/PlayBotGrid.*` finds out where the player can go. It starts where the player stands and tries
  the eight directions around, 16 units at a time, with the same traces that move the player: walking, stepping
  up, dropping, jumping up or over a gap, crouching, climbing ladders. When a lift, bridge or gate has moved, it
  tries the places around it again.
- `neo/game_shared/PlayBot.*` picks what to do next: the next place of the route if there is a way to it,
  otherwise the nearest thing it hasn't tried, that is a trigger, an item that opens something, a screen, or
  somebody to talk to. It also hunts monsters, because many doors open when the last one is dead, and stays in a
  lift until it arrives. If nothing new happens for `g_playBotPatience` seconds, it reports a dead end, says which
  door is locked if one is, and helps itself: it opens that door, or goes on at the next place.
- `neo/ui/ScreenButtons.*` tells it where the buttons of a screen are.
- `tools/playtest/routes/*.route` hold the player's way through each level, one place per line. They only save
  time and make reports clearer, a level without one is explored. Lines with `press` tell it the buttons of a
  puzzle, for example the crane in Alpha Labs 3. `idPlayBotLocal::LoadRoute` explains the format.

The bot writes one line per event to the log, `PLAYBOT` and a JSON object. `playtest.py` reads those.

## What it does not find

- Anything one has to see or hear: wrong textures, missing sounds, darkness. The drawing is left out.
- Crashes in drawing, in the graphics driver, or only on Windows.
- Whether a fight is fair, or a hint clear enough.
- Faults that need an unusual order of things: it plays each level once, one way.
