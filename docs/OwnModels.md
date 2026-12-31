# Your own models and textures in the game

From Blender and GIMP straight into the game, without converting anything by hand.

## Install the export button (once)

Blender 5.0 or later: Edit > Preferences > Add-ons, the small arrow at the top right, Install from Disk, choose `tools/blender/io_export_iqm.py`.

## A prop

1. Open or model it. One Blender unit is one Doom 3 unit.
2. Give each material the name of a Doom 3 material, for example `models/mapobjects/lab/chair`.
3. File > Export > Doom 3 model (.iqm). Save it with the name of the model it replaces: `models/mapobjects/lab/chair.iqm` in the mod's folder replaces `chair.lwo` or `chair.ase`.

Delete the `.iqm` and the original is back. `reloadModels` in the console loads it again while the game runs.

A model also decides where the player bumps into it. Doom 3 uses the surfaces with the material `textures/common/collision` for that if there are any, or else a separate `.cm` file, or else the visible surfaces. Things that can be pushed may have 16 faces of collision at most, or the level doesn't load.

## A character or monster

The same, but the name is that of the `.md5mesh`: `imp.iqm` replaces `imp.md5mesh`.

- Keep the names of the bones. Their order and roll don't matter: the game takes the skeleton from the original `.md5mesh` and all animations keep working.
- The body has to stand in the original pose. The add-on exports the rest pose, whatever pose is on the screen.
- A new bone moves with the one above it.
- Up to 8 bones per vertex.

## Textures

Save them from GIMP as `.tga` with the original name in the mod's folder. The engine compresses each one when it is first used and keeps the result as a `.ktx2` in `imagecache/`. If another mod has the same texture ready made in `imagecache/`, the one with the newer date is used, so a picture you just saved wins.

Normal maps: green points down in Doom 3. Blender and most programs make them with green up; invert the green channel before saving.

## What the formats do

| | Gain | No change |
|---|---|---|
| IQM | Loads faster than `.lwo` and `.ase` text, has your own normals and up to 8 weights, one click from Blender | Frame rate, video memory: once loaded, a model is the same data |
| meshoptimizer | Orders the triangles of an IQM for the card. The engine also builds its meshlets and distant versions of all models with it | |
| KTX2 | About a third less space on disk, faster loading | Frame rate, video memory, the picture |
