<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Remastered videos

Doom 3 and Resurrection of Evil contain 49 video files (41 minutes): the intro and the logos, the transmissions
and PDA discs, and the clips on screens inside the levels. They are RoQ files of 128 to 512 pixels.

`videos.py`, a tool that belongs to our mod and not to this repository, makes a remastered version of each one from the player's own copy of the game. The engine
plays `<name>.d3v` in place of `<name>.roq` when it finds one next to it, in any pk4 or folder it searches. Materials,
guis and scripts stay as they are.

| Original | Remastered | Used for |
|---|---|---|
| 512 x 512 | 1440 x 1080 | intro, logos, the ending: they fill a 4:3 screen |
| 256 x 256 | 1024 x 1024 | transmissions, PDA discs |
| 128 x 128 | 1024 x 1024 | small screens in the levels |

## Making them

```
py -3 -m pip install numpy "pillow>=11.2" onnx onnxruntime-directml av
py -3 videos.py --game "D:\GOGGames\DOOM 3" --work F:\d3r_work
```

`--list` only shows what there is to do, `--only <name> --frames 300:390 --no-pack` makes a sample, `--gentle` works
slowly in the background. The script needs `esrgan.py` from the same folder. The result goes into
`D3R/d3r_videoNN.pk4`. It is made from id Software's files: never commit or upload it (see [Licensing](Licensing.md)).

## In the engine

* `r_hdVideos 0` plays the original RoQ files. It counts for videos that load afterwards, so restart the level.
* `neo/renderer/CinematicHD.cpp` is the player. One thread decodes for all videos, one frame ahead, and every video
  keeps its own texture that is only filled when the picture changes.
* The speed comes from the RoQ file's header, and frames are counted the way the RoQ player does, so sound and scripts
  still fit. A `.d3v` without the RoQ file next to it is not played.
* The file format is described at the top of `videos.py`. The pictures are MPEG-1, decoded by
  [pl_mpeg](https://github.com/phoboslab/pl_mpeg) (`neo/libs/pl_mpeg`, MIT license).
