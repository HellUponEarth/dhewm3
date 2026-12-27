#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Builds the high detail tech door as a mod pack: python3 build.py WORKDIR [scale]

WORKDIR takes about 6 GB of temporary maps and must lie outside the repository.
scale divides the texture sizes: 1 = 4096 frame and leaf, 2048 latch; 8 = quick test.
Needs Python packages bpy, numpy, scipy and pillow. No game data is read.
"""
import glob, os, subprocess, sys, zipfile
from concurrent.futures import ThreadPoolExecutor
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import dds
LEAF_COLOURS = ',_blu,_red,_grn,_mcu,_cop,so'

def main():
    if len(sys.argv) < 2: sys.exit(__doc__)
    work = os.path.abspath(sys.argv[1]); scale = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    if os.path.commonpath([work, os.path.dirname(HERE)]) == os.path.dirname(HERE): sys.exit('choose a work folder outside the repository')
    os.makedirs(work, exist_ok=True); os.chdir(work)
    run = lambda script, *a: subprocess.run([sys.executable, os.path.join(HERE if os.path.exists(os.path.join(HERE, script)) else os.path.dirname(HERE), script), *map(str, a)], check=True)
    size = {'techdr1rt': 4096//scale, 'techdr1frame': 4096//scale, 'techdr1lft': 2048//scale}
    for name, res in size.items(): run('bake.py', res, name)
    for name, res in size.items(): run('skin.py', name, res, *([LEAF_COLOURS] if name == 'techdr1rt' else []))
    run('export.py', 'mod', *('%s=%d' % x for x in size.items()))
    def pack(p):
        n = os.path.basename(p)[:-4]
        if n.endswith('_glow') and n != 'techdr1frame_glow': return 0   # only the frame has a lamp and a screen
        im = Image.open(p); kind = n.rsplit('_', 1)[1]
        if kind == 'glow': im = im.resize((im.width//2, im.height//2), Image.BOX)
        return dds.write('mod/'+dds.cache_name('d3r_models/techdoor1/%s.tga' % n), im, {'n': dds.TD_BUMP, 'd': dds.TD_DIFFUSE, 'orm': dds.TD_SPECULAR}.get(kind, dds.TD_DEFAULT))
    with ThreadPoolExecutor(4) as ex: print('textures: %.0f MB of video memory with all colours' % (sum(ex.map(pack, glob.glob('tex/*.png')))/2**20))
    with zipfile.ZipFile('zz_d3r_models.pk4', 'w', zipfile.ZIP_DEFLATED) as z:
        for d, _, names in os.walk('mod'):
            for n in sorted(names): p = os.path.join(d, n); z.write(p, os.path.relpath(p, 'mod').replace(os.sep, '/'), zipfile.ZIP_STORED if n.endswith('.dds') else None)   # as the engine reads them fastest
    print('wrote', os.path.join(work, 'zz_d3r_models.pk4'))

if __name__ == '__main__': main()
