# One copy of the game code

`neo/game` (Doom 3) and `neo/d3xp` (Resurrection of Evil) are two copies of the same code: 131 files are in both, and only
`Grabber.*` and `physics/Force_Grab.*` belong to the expansion alone. The one copy is `neo/game`, compiled twice:

| library | game | compiled with |
|---|---|---|
| `base` | Doom 3 | `GAME_DLL` |
| `d3xp` | Resurrection of Evil | `GAME_DLL`, `_D3XP`, `CTF` |

id already guarded most of the expansion with `#ifdef _D3XP`, so the expansion's files are the ones that stay.
`tools/onecopy/onecopy.py` makes the one copy, and can do it again on newer code.

## Making it

	python3 tools/onecopy/onecopy.py list                      what nobody decided on yet; such a place gets a guard
	python3 tools/onecopy/onecopy.py merge                     writes neo/game and neo/GameSources.cmake, removes neo/d3xp
	python3 tools/onecopy/onecopy.py check --root neo --old X  every line that changed for either game, X = neo before it

The merge can't lose code: a place it knows nothing about keeps both texts, in a guard. `check` shows what each game compiles
before and after. Read it, it should only show the places below.

A branch that was started before the merge and still has both folders:

	tools/onecopy/late_branch.sh BRANCH claude/project-thread-et9kpy NEWBRANCH

## Writing code in it

- What both games do is written once, without a guard. What only the expansion has goes between `#ifdef _D3XP` and `#endif`.
- The expansion runs two clocks, for hell time. Use `gameLocal.SlowTime()` for what slows down, `gameLocal.FastTime()` for what
  doesn't, and `TimeGroup()` for the clock of an entity. In Doom 3 all of them are the one clock.
- `IsGametypeTeamBased()` instead of `gameType == GAME_TDM`: the expansion has capture the flag too.
- `neo/game_shared` stays as it is: files that are entirely ours.

## The main branch

The published engine keeps the original game code, in its two folders. All that knows about folders of game code is
`neo/GameSources.cmake`. After taking over the engine from this branch:

	python3 onecopy.py original --root neo

brings back the original `neo/game` and `neo/d3xp`, removes `neo/game_shared`, and writes the `GameSources.cmake` for them.
`tools/`, `mods/` and the documents of the mod are removed from there as before.

## What differs

As of 905ebad7, once `_D3XP` is resolved: 63 files the same, 26 differing only in what id guarded, 42 differing in 272 places.

| places | | in the one copy |
|---|---|---|
| 109 | the same code, written for two clocks, time groups or team games, or differing in comments and white space | one text |
| 60 | leftovers, one text does for both (`tools/onecopy/decisions.txt`) | one text |
| 103 | the two games do something different, or the expansion has it in a guard already | guarded, or one text where both sides turn out the same |

Leftovers where a game gets a line it didn't have. None changes the game as it is played:

- Doom 3 gets checks the expansion has: no player yet when the main menu is updated, no sound world when a sound is played.
- The expansion gets checks Doom 3 has: `SwitchTeam` for a player who isn't there, savegames of the first release, a clearer
  warning when an entity is put back outside the world.

Kept apart although it looks like a fix or a limit one game never got. Each is a decision of its own, not for this merge:

| | Doom 3 | the expansion |
|---|---|---|
| `Entity.cpp`, an entity in too many areas | is looked up around the middle of its model | around its origin |
| `Script_Program.h`, `MAX_GLOBALS` | 296608, for larger mods | 196608 |
| `PlayerIcon.cpp`, lag and chat icons | also over spectators | not over spectators |
| `SmokeParticles.cpp`, particles of a frame | counted with 16 ms | with the real length of the frame |
| `Clip.cpp`, a move that is far too long | is said to have hit the world | is said to have hit entity 0, the first player |

## Checked

On 905ebad7, GCC, release: of the 210 object files of the two libraries 190 have the same code as before. In the other 20 the
functions that differ are those above, those that pass the extra argument of `EmitSmoke`, `HasAmmo` and `AddPickupName`, those
that ask `IsGametypeTeamBased()`, and a few the compiler inlined or ordered in another way.

Doom 3 in the cloud, old against new: shots, dents, holes and glass in Administration and Alpha Labs 1 give the same lines from
the game code, and savegames load both ways. MinGW compiles every merged file for both games. Not run: Resurrection of Evil
(its data isn't there), MSVC.

What a change of these folders also touches: `docs/CodeGuide.md`, `docs/Licensing.md`, `tools/api/api.py`.
