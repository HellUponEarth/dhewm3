# D3R texture remaster

Builds the **D3R** mod from your own copy of Doom 3 (and Resurrection of Evil, when it is installed):

1. extracts the textures from the game's pk4 archives;
2. upscales all of them x4 (Real-ESRGAN on the GPU, corrected so the result still matches the original);
   originals of 128 pixels or less go through the network a second time, up to 1024 pixels;
3. removes the light and occlusion painted into the colour maps;
4. makes normal, occlusion, roughness and metallic maps (normal maps the game has are upscaled and get finer
   detail, missing ones are made from the colour map);
   Fine detail no 2004 texture could hold is added here (scratches, pits, grain), and the colour is set so
   each surface is on average as bright as it was in Doom 3;
5. packs occlusion, roughness and metal into one ORM texture (R, G, B);
6. writes the game's material files again, under the same names so they override the old ones, with `pbrMap`;
7. compresses everything and packs it into `D3R/d3r_NN.pk4`.

```
py -3 -m pip install numpy "pillow>=11.2" onnx onnxruntime-directml
py -3 d3r.py --game "D:\GOGGames\DOOM 3" --work F:\d3r_work
```

`--map mars_city1` makes only what one level uses (repeat it for more levels), everything else keeps the game's look. `--list` only counts, `--only <name> --no-pack` makes a sample, `--no-roe` leaves Resurrection of Evil out. A stopped
run continues where it was. `--gentle` works slowly in the background while a game runs. Start the mod from the launcher, or with `+set fs_addons "D:\GOGGames\DOOM 3\D3R"` (the full path); it works for
both games. On Linux the folder name has to be lower case (`--mod .../d3r`).

The result is made from id Software's textures and materials: never commit it or upload it (docs/Licensing.md).
Decals, glass, screens, particles and lights are upscaled but keep their materials: they are no solid surfaces.

## Pictures drawn again

A few decals are too small for any upscaler (a tyre's tread block was 8 pixels wide). `redraw.py` draws them again
from shapes and noise, where the original has its dirt, into `D3R/zz_d3r_redraw.pk4`:

```
py -3 -m pip install numpy scipy contourpy "pillow>=11.2"
py -3 redraw.py --game "D:\GOGGames\DOOM 3"
```

The office papers (notice board, whiteboard, wall calendar, desk papers, a letter) are drawn from nothing in `papers.py`,
with our own text and free fonts, which it downloads and checks. To change a text, edit it there and run `redraw.py`.

`letters.py` makes the alphabets of the painted signs (door, pipe and warning letters) sharp: same shapes, new worn paint.
