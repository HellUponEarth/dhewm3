# Graphics presets for each card

There is a preset for each class of card, made for 60 frames a second at 1920x1080. It is named after one card in it:

| Preset | For | Bounce light | Fog | Reflections | Smoke and fire | Shadow rays | Drawn at |
| --- | --- | --- | --- | --- | --- | --- | --- |
| RTX 2060 | 2060 to 2070, 3050 | low | low | low, not ray traced | low | 2 | 67% (FSR Quality) |
| RTX 3060 | 2070 Super to 2080 Super, 3060, 3060 Ti, 4060, 5050 | medium | medium | medium | medium | 3 | 67% (FSR Quality) |
| RTX 3070 | 2080 Ti, 3070 to 3080, 4060 Ti, 5060, 5060 Ti | high | medium | medium | high | 3 | 100% |
| RTX 4070 | 3080 Ti to 3090 Ti, 4070 to 4070 Ti Super, 5070 | high | high | high | high | 3 | 100% |
| RTX 4080 | 4080, 4080 Super, 5070 Ti, 5080 | ultra | ultra | ultra | ultra | 4 | 100% |
| RTX 4090 | 4090, 5090 | ultra | ultra | ultra | ultra | 5, and every pixel shaded in full | 100% |

"Drawn at" is per axis, and the most: dynamic resolution is on in all of them and goes lower where a scene is too heavy.
On monitors with more pixels than 1920x1080 it does so more often.

## Where to pick one

- Somebody without any settings gets the one for their card at the first start.
- Settings that exist are never changed by themselves. Pick a preset in the F10 menu under Video Options, or in the
  launcher under Graphics. Both mark the one for the card.
- In the console: `graphicsPreset auto`, `graphicsPreset 4090`, or `graphicsPreset` for the list.

A preset leaves everything alone that is a matter of taste: brightness, fog density, bloom, motion blur, sharpening.
It turns path tracing off, because no card holds 60 with it everywhere.

## How a card is recognized

By the name its driver gives. Notebook cards count as three quarters of the desktop card with the same name. A GeForce
RTX newer than the 50 series counts as the 50 series card with the same ending. Any other card goes by its video
memory, carefully: below 11 GB the RTX 2060's preset, below 20 GB the RTX 3060's, above that the RTX 3070's.

## How good the numbers are

Only an RTX 4060 Ti (16 GB) was measured, and that with everything at Ultra. **All six presets are worked out from
that and have not been measured**, by how fast each card is next to it:
[Tom's Hardware's GPU hierarchy](https://www.tomshardware.com/reviews/gpu-hierarchy,4388.html) of June 2026, the
average of ray traced and other games at 1080p. The 20 series isn't in it; its speeds are our own estimates.

To correct one, play with `r_vkPassTimes 1` on that card and change its line in `framework/GraphicsPresets.cpp`.
The launcher, the F10 menu and the console all read it from there.
