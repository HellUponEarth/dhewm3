# High detail monsters

`python3 rebuild.py --game "DOOM 3 folder" --d3r WORK --out zz_d3r_monsters.pk4` makes dense versions of the player's own
monster and character models. WORK is the work folder of `tools/d3r` after a run with `--only models/monsters/
--only models/characters/`. Needs numpy, scipy, pillow and meshoptimizer.

id sculpted these monsters in high detail and kept that only as normal maps. The tool turns it back into shape: it reads
the normal maps in the engine's own tangent frames, divides the mesh, solves for the surface that has those normals, and
reduces it to a budget (`limit()`: 16,000 to 90,000 triangles in one surface). What the triangles can't hold is baked into a
new normal map. Texture layout, skeleton and weights stay, so animations, skins and gore work as before.

**The result is made from id's data. Never commit or share it.** Each player runs the tool on their own copy.
