MegaTexture (virtual texture) build lists. One `<name>.vtlist` per virtual texture:

    diffuse   textures/terrain/valley_d.tga
    normal    textures/terrain/valley_local.tga
    specular  textures/terrain/valley_s.tga
    orm       textures/terrain/valley_d_orm.tga

d3remaster.py writes a `vt_build` command for each into `remaster_vt.cfg`; run
`exec remaster_vt.cfg` once in game to build the .vt files (needs r_virtualTexture support).
