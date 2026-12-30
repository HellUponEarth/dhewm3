<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Voice controls

Menus and common console commands by voice. The speech is understood on the player's computer: no sound is sent
anywhere and none is saved. Off until the player turns it on.

## For the player

1. Copy the folder `voice` next to `dhewm3.exe`, see below.
2. Open the settings with F10, page Voice, and set Voice Control to "Talk key" or "Talk key, and by itself in menus".
3. Choose the microphone, tick "Try it out" and speak. The page shows what was heard, without doing it. Say
   "try it out" again to end it.

The talk key is the first free one of F11, F7, F6, F4, F3, F2. Hold it while you speak, or tap it and speak. With "by
itself in menus" no key is needed in menus and the console. During play the microphone is only on with the key.
Whenever the microphone is on, a red square and the word "Listening" are on the screen.

| Say | What happens |
| --- | --- |
| The text of a button, page, choice or slider | It is clicked |
| The name of a slider or choice, then "up" or "down" | One step more or less |
| "show numbers", then a number | Everything that can be clicked gets a number, for what has no name or is hard to pronounce |
| "what can I say" | A list of the commands |
| "quick save", "god mode", "show frame rate", "brightness up", "load level alpha labs one" and so on | Console commands, all listed on the page Voice |
| "undo" | Puts back the last setting changed by voice |
| "stop listening" | Quiet until the talk key is pressed |

What loses progress or settings asks first: say yes or no, or press Enter or Escape. No answer for 8 seconds means no.
So does a phrase that wasn't understood clearly. A button "Yes" in one of the menu's own questions is not asked about again.

Own phrases are added on the page Voice, or with `voicePhrase "<words>" "<command>"`. They are kept in `voicephrases.cfg`.
Only words that the speech model knows work, others are refused with a message.

| Cvar | Meaning |
| --- | --- |
| `voice_mode` | 0 = off (default), 1 = talk key, 2 = also by itself in menus and the console |
| `voice_device` | Name of the microphone, empty = the system's default |
| `voice_minConfidence` | Below this (0 to 1, default 0.7) it asks "Did you say ...?" |

`voicePhrases` lists what can be said right now. `voiceFile <file.wav>` listens to a file instead of the microphone, to
test without one. `developer 1` writes everything that was heard into the log.

## The folder `voice`

The engine loads [Vosk](https://github.com/alphacep/vosk-api) 0.3.45 from there when voice control is turned on. It is not needed
to compile or start the engine. Without it the page Voice says what is missing.

| File | From |
| --- | --- |
| `voice/libvosk.dll`, `libgcc_s_seh-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll` | The Python package `vosk` 0.3.45 for Windows (a .whl is a zip) |
| `voice/libvosk.so` on Linux | The same package for Linux |
| `voice/model/` | The small English model: folder `assets/model-en-us` in the Maven package `com.alphacephei:vosk-model-en:0.3.45` |

Licenses: [Licensing.md](Licensing.md).

## How it works

| File | Job |
| --- | --- |
| `framework/VoiceRecognizer.cpp` | Microphone (OpenAL) and Vosk, on a thread of its own. Knows nothing about the game |
| `framework/VoiceControl.cpp` | The phrases, what they do, the questions, what is drawn, the page in the F10 settings |
| `ui/GuiTargets.cpp` | What can be clicked in a `.gui` menu, what it is called and which commands it leads to |

The recogniser only listens for the phrases that make sense at the moment, which makes it far more reliable than free
dictation. `BuildPhrases` puts the list together five times a second while it listens: the menu's texts, the commands
in the tables at the top of `VoiceControl.cpp`, the levels and the player's own.

* A new command: one line in `voiceCommands`. A setting that goes up and down: one line in `voiceSteps`.
* Commands that lose something are recognised by the words in `loseProgress` and `loseMore`. A new command of that kind
  has to be found there.
* `.gui` files have no names for buttons. `idGuiTargets` clicks where a visible text is and looks which window
  takes the click. New menus work without changes, as long as their buttons show text.
* The F10 menu reports its widgets through Dear ImGui's hooks for test tools (`IMGUI_ENABLE_TEST_ENGINE` in `imconfig.h`).
  Combos and sliders don't give their label there: use `NamedCombo`, `NamedSliderFloat` and `NamedSliderInt`.

Costs: nothing while `voice_mode` is 0. Turned on, the model takes about 160 MB of memory. The microphone and the
recogniser only run while it listens, about 3 % of one processor core, never on the game's thread. During play the game's thread
spends a few microseconds per frame on it. While it listens in a menu, reading the menu takes about 2 ms, five times a second
(measured on a slow machine with the picture drawn by the processor).
