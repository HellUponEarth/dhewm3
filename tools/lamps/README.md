# Lamp test room

Checks lamp shapes and light profiles (docs/LampShapes.md) without the game's data, a graphics card or a screen.
Needs Linux, xvfb, the software Vulkan driver (lavapipe), g++, python3 with numpy and Pillow.

```
W=/tmp/lamps; mkdir -p $W; export LAMPS_WORK=$W
python3 gen.py $W/t                                  # the room, three lamp models, materials, lamps/cone.ies
g++ -shared -fPIC -O1 -I ../../neo -I ../../neo/game -I ../../neo/game_shared -I <build dir> stub.cpp -o $W/base.so
cp <build dir>/dhewm3 run.sh views.sh $W/
cd $W
LAMPS=63 LAMPLIST=1 ./run.sh all                     # one picture: out/all/base/shot.tga, log: out/all.log
./views.sh off r_vkLampShapes 0 r_vkLampProfiles 0   # seven views
./views.sh both
python3 <here>/means.py off both                     # brightness of each view against "off"
```

`energy.py` sums a shaped highlight over a floor and compares it with the point's: the factors in
`neo/renderer/Vulkan/shaders/lamp_shape.glsl` come from it.

Two runs of the same view differ by noise (about 1.6 of 255 per pixel), so pictures are compared by their means.
