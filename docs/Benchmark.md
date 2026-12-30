<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Benchmark

Measures what each drawing step costs the graphics card in the heavy places of a level, the same way every time.

| Command | What it does |
|---|---|
| `benchmark <map> [monsters]` | loads the level, looks at each view, writes the results, goes back to the menu |
| `benchmarkAdd [name]` | while playing: adds the current view to the level's list |
| `benchmarkStop` | ends a run early and writes down what it has |

- **Views:** `benchmarks/<map>.txt`, one view per line (`x y z pitch yaw roll "name"`). Console commands in a second
  pair of quotes run on arrival, such as `"trigger func_beam_1"` for an effect that is not always on. Without a list, the run visits
  places where people stand in the level, spread as far apart as possible, and looks in four directions at each
  (`com_benchmarkSpots`, default 12).
- **Monsters:** a number after the map name fills a last view with that many `com_benchmarkMonster`.
- **Results:** `benchmarks/results/<map>_001.txt` and up, in the folder of the saved games. The slowest view comes first.
- **During a run** vsync and the frame rate limit are off and dynamic resolution stays at `r_vkDynResMax`, so the
  numbers show the full cost. The settings are not changed, nothing has to be put back.
- **Lines in brackets** are a part of another line, or work that runs beside the rest (async compute). They are not in
  the total. Taking them splits the last drawing step into pieces, which can add a little time to it.
- Every view is measured for `com_benchmarkFrames` frames (default 60) after `com_benchmarkSettle` frames (60) to settle. `com_benchmarkShots 1` saves a picture of each view. `com_benchmarkQuit 1` closes the game after the last view.

`r_vkPassTimes <frames>` prints the same list to the console while playing.

## Slow frame log

While a game runs slower than `com_slowLogFps` (50), it writes a block that starts with `slow:` to the log every 8 seconds or so:
game logic and tics per frame, building the view, recording, the waits for the graphics card and the display, and the most
expensive passes on the graphics card. No command is needed. The extra timers on the graphics card only run during the 40 frames
that are logged. `com_slowLog 0` turns it off.

- A single frame of 100 ms or more gets a line that starts with `stop:`, with the position and the first file that was opened
  during it.
- A line that starts with `level:` comes every minute and when a level ends: time played, average, and the share of slow seconds.
- A line that starts with `way:` has twenty seconds of the player's way: position, direction and frames per second of each. A line
  that starts with `level file:` says when the level's `.map` was last changed (seconds since 1970).
- **All sessions are kept.** `dhewm3log.txt` starts anew with every start of the game, so the finished one is copied to
  `logs/<date>_<time>.txt` beside it first. The newest 200 stay.
- `python3 tools/perf/playthrough.py "<folder of the saved games>"` reads them all and lists the worst spots of each level, with
  what limited the frame rate there.
- `python3 tools/perf/slowmap.py "<folder of the saved games>" --game "<Doom 3 folder>" -o slow-spots.html` draws the same as a
  page: every level seen from above, with the slow places and stops marked on it.
