# Shine test room

Checks brushed metal, lacquer and cloth (docs/SurfaceShine.md) without the game's data, a graphics card or a screen.
Needs Linux, xvfb, the software Vulkan driver (lavapipe), g++, python3.

```
W=/tmp/shine; mkdir -p $W; export SHINE_WORK=$W
python3 gen.py $W/t                                  # the room, materials, textures, shine/test.txt
g++ -shared -fPIC -O1 -std=gnu++17 -w -DGAME_DLL -I ../../neo -I ../../neo/game -I ../../neo/game_shared -I <build dir> stub.cpp <build dir>/libidlib.a -o $W/base.so
cp <build dir>/dhewm3 run.sh $W/
cd $W
SHINELIST=1 ./run.sh on                              # picture: out/on/base/shot.tga, log with listShine: out/on.log
./run.sh off r_vkShine 0
```

From left to right: steel, brushed steel, red paint, lacquered red paint, blue cloth without sheen, blue cloth.
Each texture has a stripe that the kind must leave alone: rust on the steel, bare metal in the paint, a metal band
in the cloth. `BRUSH="shine brushed 1 90" python3 gen.py $W/t` turns the brushing, `CLOTH="1 0"` changes the
numbers of the list. Camera: `CX CY CZ PITCH YAW`; lights: `LIGHTS` (bit mask of three), `LIGHT` (brightness).
