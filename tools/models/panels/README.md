# Wall panels

Modelled panels that the engine puts in place of flat wall pictures (`r_wallPanels`, `neo/renderer/WallPanels.h`).
`python3 make_panels.py WORKFOLDER [SCALE] [PANEL ...]` builds the pack content in `WORKFOLDER/mod`; scale 4 is a quick look, and
`JOBS=3` in the environment builds three at a time. `enwall13.py` has the pillar, `walls.py` the other walls, pipe sets and the lattice
column. Levels often mirror their walls, so signs on those panels read the same both ways.
Needs `bpy`, `numpy`, `scipy`, `Pillow` and the modelling kit of `tools/models` (`kit.py`, `skin.py`, `props/build.py`, pull request 109).
Everything in it is our own work, CC BY-NC-SA 4.0.
