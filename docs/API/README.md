# Everything the code has

Look here before you write a class or a function: `python3 tools/api/api.py find <words>` searches names and descriptions.
Made from the source by `tools/api/api.py make`, so change the comment in the code, not these files. After a merge run it again.

- What is the same in `game` and `d3xp` is listed once, under `game`.
- Variables inside of functions are left out.
- Code for Windows and macOS only is read more simply: functions and methods, no members.
- "ours" after a file name: written for this project. The other files are id Software's or dhewm3's, some with changes of ours.

| List | classes | structs | enums | typedefs | functions | methods | variables | members | constants | macros | cvars | commands | shader functions |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| [cm](cm.md) | 2 | 22 | 1 | 24 | 22 | 161 | 23 | 184 | 4 | 32 | 19 |  |  |
| [d3xp](d3xp.md) | 23 | 6 | 2 | 6 | 1 | 299 | 21 | 215 | 91 | 11 |  |  |  |
| [d3xp-ai](d3xp-ai.md) |  | 1 |  | 1 |  | 12 |  | 6 | 7 |  |  |  |  |
| [d3xp-anim](d3xp-anim.md) |  |  |  |  |  |  |  |  | 4 |  |  |  |  |
| [d3xp-gamesys](d3xp-gamesys.md) |  |  |  |  | 1 | 1 | 30 |  |  |  |  | 1 |  |
| [d3xp-physics](d3xp-physics.md) | 1 |  |  |  |  | 12 | 2 | 5 |  |  |  |  |  |
| [d3xp-script](d3xp-script.md) |  |  |  |  |  | 5 |  |  | 5 |  |  |  |  |
| [framework](framework.md) | 100 | 120 | 59 | 164 | 519 | 1647 | 288 | 1440 | 907 | 128 | 60 | 111 |  |
| [framework-async](framework-async.md) | 9 | 12 | 12 | 20 | 9 | 282 | 40 | 223 | 132 | 8 | 9 | 14 |  |
| [framework-fluid](framework-fluid.md) | 3 | 24 |  |  |  | 74 |  | 238 | 36 | 1 |  |  |  |
| [framework-studio](framework-studio.md) | 11 | 30 | 18 | 1 | 383 | 94 | 30 | 379 | 127 | 2 | 15 | 4 |  |
| [game](game.md) | 140 | 37 | 21 | 51 | 23 | 2379 | 266 | 1265 | 575 | 44 | 31 |  |  |
| [game-ai](game-ai.md) | 13 | 12 | 5 | 17 | 18 | 395 | 9 | 243 | 193 | 11 | 4 |  |  |
| [game-anim](game-anim.md) | 9 | 7 | 3 | 10 | 3 | 242 | 9 | 112 | 57 | 6 |  |  |  |
| [game-gamesys](game-gamesys.md) | 12 | 7 |  | 9 | 93 | 220 | 234 | 70 | 4 | 24 | 29 | 109 |  |
| [game-physics](game-physics.md) | 39 | 19 | 6 | 19 | 13 | 1125 | 44 | 450 | 109 | 14 |  |  |  |
| [game-script](game-script.md) | 11 | 5 | 2 | 11 |  | 362 | 40 | 131 | 226 | 12 |  |  |  |
| [game_shared](game_shared.md) | 52 | 110 | 19 | 110 | 148 | 1081 | 117 | 1293 | 631 | 1 | 133 |  |  |
| [game_shared-ecs](game_shared-ecs.md) | 3 | 4 | 1 | 5 | 11 | 22 | 8 | 33 | 8 |  | 3 |  |  |
| [game_shared-physics](game_shared-physics.md) | 1 | 4 |  |  | 4 | 63 | 2 | 70 | 22 |  | 2 |  |  |
| [idlib](idlib.md) | 28 | 11 | 2 | 10 | 81 | 722 | 39 | 192 | 49 | 142 |  |  |  |
| [idlib-bv](idlib-bv.md) | 4 |  |  |  | 3 | 209 | 6 | 13 |  | 1 |  |  |  |
| [idlib-containers](idlib-containers.md) | 15 | 1 |  | 5 | 11 | 204 | 1 | 60 |  | 7 |  |  |  |
| [idlib-geometry](idlib-geometry.md) | 11 | 6 | 1 | 8 | 2 | 215 |  | 72 | 10 | 12 |  |  |  |
| [idlib-hashing](idlib-hashing.md) |  | 2 |  | 5 | 17 |  | 2 | 6 |  | 26 |  |  |  |
| [idlib-math](idlib-math.md) | 58 | 6 | 3 | 14 | 136 | 1373 | 36 | 193 | 53 | 346 | 1 |  |  |
| [renderer](renderer.md) | 68 | 308 | 46 | 331 | 996 | 1250 | 697 | 2911 | 791 | 246 | 113 | 53 |  |
| [renderer-Vulkan](renderer-Vulkan.md) | 9 | 242 | 6 | 204 | 1192 | 54 | 156 | 2743 | 637 | 16 | 435 | 4 |  |
| [shaders](shaders.md) |  |  |  |  |  |  |  |  |  |  |  |  | 576 |
| [sound](sound.md) | 34 | 44 | 3 | 49 | 59 | 395 | 64 | 540 | 110 | 33 | 16 | 7 |  |
| [sys](sys.md) | 5 | 15 | 13 | 25 | 113 | 67 | 46 | 167 | 180 | 168 | 7 | 1 |  |
| [sys-aros](sys-aros.md) |  |  |  |  | 73 | 11 |  |  |  | 14 |  |  |  |
| [sys-linux](sys-linux.md) |  |  |  |  | 9 | 1 | 3 |  |  | 1 |  |  |  |
| [sys-linux-setup](sys-linux-setup.md) |  |  |  |  | 4 |  |  |  |  | 5 |  |  |  |
| [sys-osx](sys-osx.md) |  |  |  |  | 10 | 1 |  |  |  | 1 |  |  |  |
| [sys-posix](sys-posix.md) |  |  |  |  | 52 | 14 | 21 |  |  | 3 | 5 |  |  |
| [sys-stub](sys-stub.md) |  |  |  |  | 381 |  |  |  |  |  |  |  |  |
| [sys-win32](sys-win32.md) |  |  |  |  | 140 | 11 |  |  |  | 31 |  |  |  |
| [tools-compilers-aas](tools-compilers-aas.md) | 24 | 13 |  | 15 | 13 | 331 | 6 | 200 |  | 86 |  |  |  |
| [tools-compilers-dmap](tools-compilers-dmap.md) |  | 30 | 1 | 31 | 184 |  | 52 | 157 | 10 | 33 |  |  |  |
| [tools-compilers-renderbump](tools-compilers-renderbump.md) |  | 4 |  | 4 | 17 |  | 3 | 26 |  | 8 |  |  |  |
| [tools-compilers-roqvq](tools-compilers-roqvq.md) | 4 | 6 |  | 6 | 5 | 74 | 1 | 133 | 2 | 58 |  |  |  |
| [tools-debugger](tools-debugger.md) | 2 |  | 1 |  | 5 | 30 | 4 | 26 | 19 | 6 |  |  |  |
| [ui](ui.md) | 53 | 20 | 6 | 20 | 26 | 933 | 38 | 546 | 166 | 33 | 9 |  |  |
| **All** | 744 | 1128 | 231 | 1175 | 4777 | 14371 | 2338 | 14342 | 5165 | 1570 | 891 | 304 | 576 |
