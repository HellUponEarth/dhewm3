# Hangar rock of Mars City

- `rocktex.py --out FOLDER` makes the rock's textures from noise. They are our own work, CC BY-NC-SA 4.0.
- `hangar.py --base "DOOM 3/base" --out FOLDER [--panel enwall13.lwo]` rebuilds `hangar1b.lwo` (and with `--panel` the pillar
  `pillar1.lwo`) from the player's own copy of the game. **The result comes from the game's models: never commit or ship it.**

The original triangles stay in the model as invisible collision, so movement, footsteps and bullet hits are unchanged.
The tool stops if the new rock has holes the old one did not have. Needs `numpy`, `scipy`, `Pillow`, and `lwo.py` and `dds.py` of
`tools/models` (pull request 109).
