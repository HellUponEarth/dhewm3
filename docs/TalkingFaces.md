# Talking faces

Mouths and expressions follow the recorded voices. Nothing is prepared or shipped for it: the engine listens to the
voice the player's own game plays, so it works in every language and for mods.

| Setting | Default | |
| --- | --- | --- |
| `g_talkingFaces` | `1` | how strong the movement is, up to 1.5; `0` = original faces, nothing is analysed |
| `g_talkingFacesBlend` | `0.6` | where id animated the mouth by hand: how much of that movement follows the voice instead |

## How it works

1. `sound/snd_speech.cpp` decodes a voice the first time a character speaks it, on a thread of its own, and writes down
   100 times a second how far the jaw is open, whether the lips are wide or round, whether they are closed, whether the
   teeth show, and how much the speaker stresses the word. It measures 16 bands of the sound against the average of
   the same voice, so a deep and a high voice give the same mouth. The result is a few bytes per frame.
2. `idSoundEmitter::SpeechShape` returns that shape for the moment that is being heard, also in slow motion and after
   loading a savegame.
3. `game_shared/FaceAnim.cpp`, one `idFaceAnim` per `idActor`, turns it into offsets of the joints id's heads already have
   (`Jaw`, `mouth1` to `mouth12`, smile, cheeks, nostrils, brows, upper lids) and puts them on top of the
   animation with `idAnimator::SetJointPos` and `SetJointAxis`. The joints are measured in the pose of the model, so
   a head of another size works without numbers of its own.

More than a third of the spoken lines have no head animation or one that never moves the mouth; there the voice moves all of it.
In the others only a part is replaced, and only while id's animator moves the mouth: in some scenes a voice plays from
a character who isn't the one speaking.

## What a head needs

The joint names above. Lips have to be separate from each other with a mouth behind them, and the lower lip has to hang
on `Jaw`, which turns up to 18 degrees. Joints that are missing are left out; a helmet has none and stays as it is.

## Where the numbers come from

The code is our own. The weights in `snd_speech.cpp` are 200 numbers, fitted once on a computer without a network: on one
side the 16 bands of 110 voices of the game, on the other the sounds a free speech recogniser (PocketSphinx, BSD) heard
in them. They describe how speech sounds in general; no recording can be got back out of them, and none is in this
repository.

## Limits

- It hears vowels, hisses and closed lips well, but it doesn't know words: an "f" looks like an "s".
- Monsters without the joints of a human head are not touched.
- The first tenth of a second of a line can pass before the analysis is ready.
