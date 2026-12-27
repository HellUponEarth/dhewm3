<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# The horror director

`neo/game/Horror.cpp` decides when a scare may happen, `neo/game/Scares.cpp` holds the scares. The copies in `neo/d3xp`
are the same files. Single player only.

## When something happens

The director waits for a moment that is quiet: no fight, no cutscene, no terminal or conversation, nobody friendly close
by, no boss level, no level without monsters or with `"noscares" "1"` in its worldspawn, and not in the first minute and a half of a level. With `g_scares 1` something happens about every ten minutes
of play. Nothing happens before the invasion:
not in Mars City, not in Mars City Underground until the invasion has begun, and in the first level of Resurrection of Evil not
before the first enemy (`IsPeace()`). Lamps don't fail there either, and that time doesn't count, so nothing piles up. After a scare the same one rests for much longer than the others, so nothing becomes a pattern, and most of the
time nothing happens at all. The minutes played are kept in the config (`g_scareClock`), not in savegames, so loading an
old game doesn't bring the same scares again.

A fight ends every scare at once except the silence, which can only end with a fight.

## Scares

| Name | Switch | What happens |
|---|---|---|
| `body` | `g_scareBody` | A dead body the player has looked at is gone when they return, with a smear of blood to the nearest vent, or it lies in a corner. One body the director picks; all others stay where they fell. Never a boss or a body that a level's scripts use |
| `steps` | `g_scareSteps` | Footsteps half a second behind the player's own. Turning around ends them: with nothing, a voice (`g_stepsVoice`, 0.25), an enemy (`g_stepsEnemy`, 0.13), or nothing until the player turns back and a monster stands in their face (`g_stepsFace`, 0.07). The monsters are real and hold still for a moment before they attack |
| `mirror` | `g_scareMirror` | Somebody stands behind the player, in the mirror or window only |
| `flashlight` | `g_scareFlashlight` | The flashlight flickers and dies for two seconds. Something may stand closer when it comes back |
| `silence` | `g_scareSilence` | The player's steps fall silent, then the music, the guns and the monsters. Then one monster that can be reached is heard, louder the closer it is. Killing it brings the sound back. So does its disappearing, the end of the level, or `g_silenceMinutes` (5). Voices, radio and videos stay |
| `corpse` | `g_corpseScare` | A dead body jerks up at the player and screams, about once an hour (`DeathThroes.cpp`) |

`g_scares 0` turns the director off, and the launcher's "Original Doom 3" does that too. The dead body that jerks up then
keeps its own clock.

## Sounds and packs

The voices, the dragging and the sound of the dying light are the sound shaders `horror_voice_hello`, `horror_voice_here`,
`horror_voice_behind`, `horror_drag` and `horror_light_dies`. They are bought recordings in packs of their own and not in
this repository. Without them the game's own sounds stand in, or the voice is left out. The smear needs
`zz_d3remaster_tracks.pk4`.

## Trying one

`scare <name>` starts a scare as soon as it can happen where you are, `scare steps nothing|voice|enemy|face` picks the
ending, `scare silence fast` shortens the fading. `scare` alone prints the state, `g_showScares 1` prints what the
director plans and does. All need cheats (`devmap`).

## Adding one

Derive from `idScare` (`Scares.h`), add it to the end of `scares[]` and raise `NUM_SCARES`: `g_scareClock` stores them in
that order. `Start()` says no when it can't happen here, `Run()` runs every tic until it returns false, `Stop()` must
put everything back at once. `idFigure` is somebody who shouldn't be there, of a kind the level already has loaded.

## For level makers and other code

- `idSoundWorld::Hush()` and `idSoundEmitter::Hush()` fade sounds without touching the volume settings. Speech is exempt
  by its folder (`HushDb()`).
- `renderEntity_t::allowSurfaceInViewID` and `renderLight_t::allowLightInViewID` take `ONLY_IN_MIRRORS`.
