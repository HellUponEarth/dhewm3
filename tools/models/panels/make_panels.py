#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Builds the wall panels: python3 make_panels.py WORKDIR [scale] [panel ...]

Same steps and Python packages as ../props/build.py, the files end up in WORKDIR/mod. No game data is read. The engine
puts a panel where one whole copy of a picture named in PANELS covers a wall (neo/renderer/WallPanels.h).
"""
import os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(os.path.dirname(HERE), 'props'), os.path.dirname(HERE)]
import build as props

import numpy as np
from skin import lin, ss, fbm
EN, BW, MC = 'textures/enpro/', 'textures/base_wall/', 'textures/mcity/'
T, W, BLACK, RED = (176, 172, 160), (24, 24, 24), (20, 20, 20), (120, 26, 18)

# ---- paint zones: (picture variant, points of the painted parts, paint) -> colour of each point
def full(c, P): return np.broadcast_to(np.asarray(c, 'f4'), P.shape).copy()
def within(P, y0, y1, z0, z1): return (P[:, 1] > y0) & (P[:, 1] < y1) & (P[:, 2] > z0) & (P[:, 2] < z1)
def px(P, x0, y0, x1, y1, s=7.28, h=128): return within(P, x0/s, x1/s, h-y1/s, h-y0/s)   # the drawing points of walls.py
def stripes(P, wide, slope): return ss(-.05, .05, np.sin((P[:, 1]+P[:, 2]*slope)*2*np.pi/wide))[:, None]
def white(v, P, c): return full(lin(150, 148, 138), P)
def z_mcityc5(v, P, c):
    o = full(lin(108, 114, 112), P); z = P[:, 2]; o[z > 79.6] = lin(168, 166, 152); b = (z > 49.6) & (z <= 79.6); o[b] = lin(96, 92, 70)
    s = (z > 53.6) & (z < 60.4); o = np.where(s[:, None], lin(74, 72, 60)+(lin(136, 132, 112)-lin(74, 72, 60))*stripes(P, 9.2, 1.0), o)
    r = np.hypot(P[:, 1]-31.7, z-63.85); o[(r < 9.3) & (P[:, 0] > .02)] = lin(166, 164, 148)
    for r in ((88, 180, 130, 222), (328, 178, 390, 218), (52, 324, 218, 370)): o[px(P, *r) & (P[:, 0] > .02)] = lin(160, 156, 142)
    o[px(P, 58, 328, 212, 338) & (P[:, 0] > .02)] = lin(*RED); o[px(P, 104, 756, 152, 818) & (P[:, 0] > .02)] = lin(150, 112, 40); o[z < 7.8] = lin(56, 50, 44); return o
def z_mcityc12(v, P, c):
    o = full(c, P)
    for r in ((184, 632, 282, 676), (184, 712, 282, 742), (64, 644, 100, 676), (368, 644, 404, 676)): o[px(P, *r) & (P[:, 0] > .04)] = lin(150, 142, 116)
    o[px(P, 54, 756, 411, 858)] = lin(70, 78, 62); o[P[:, 2] < 7.8] = lin(56, 50, 44); return o
def z_shutter(v, P, c):   # worn stripes on the band below the sill
    b = px(P, 4, 704, 462, 772); return np.where(b[:, None], c*.32+(c*.95-c*.32)*stripes(P, 30.2, -1.0), full(c, P))
def z_enwall21(v, P, c):
    o = full(c, P); f = P[:, 0] > .02; b = px(P, 96, 470, 376, 686) & f; o = np.where(b[:, None], lin(40, 32, 28)+(lin(168, 104, 30)-lin(40, 32, 28))*stripes(P, 16, 1.0), o)
    o[px(P, 208, 438, 260, 468) & f] = lin(150, 146, 134); r = np.hypot(P[:, 1]-32.1, P[:, 2]-90.2); o[(r < 20) & (P[:, 0] > .05) & (P[:, 2] > 72) & px(P, 100, 130, 370, 420)] = lin(98, 94, 86); return o
def z_lfwall16(v, P, c):
    o = full(c, P); o[px(P, 217, 418, 307, 478) & (P[:, 0] > -.45)] = lin(142, 132, 88)
    pipe = (px(P, 86, 400, 158, 565) | px(P, 198, 670, 270, 880) | (np.abs((P[:, 1]-16.76)*.674+(P[:, 2]-49.7)*.739-5.2) < 5.4) & px(P, 80, 540, 274, 700)) & (P[:, 0] > -1.45)
    o[pipe] = lin(158, 146, 108); return o
def z_sopanel18(v, P, c):
    o = full(c, P); o[px(P, 238, 552, 274, 584) & (P[:, 0] > 4.4)] = lin(158, 154, 142); o[px(P, 228, 638, 278, 676) & (P[:, 0] > 4.4)] = lin(158, 142, 100); return o
def z_sopanel20(v, P, c):
    o = full(c, P); o[px(P, 180, 428, 222, 554)] = lin(48, 78, 104); o[px(P, 140, 246, 202, 284) & (P[:, 0] > 6.7)] = lin(158, 154, 142); o[px(P, 38, 782, 70, 826) & (P[:, 0] > 5.1)] = lin(160, 130, 60); return o
def z_sopanel21(v, P, c):
    o = full(c, P); f = P[:, 0] > 4.95
    for r in ((44, 648, 76, 692), (156, 648, 188, 692), (7, 726, 25, 754), (208, 726, 226, 754)): o[px(P, *r) & f] = lin(160, 158, 148)
    o[px(P, 44, 648, 76, 656) & f] = lin(*RED); o[px(P, 156, 648, 188, 658) & f] = lin(40, 80, 130); return o

# colour of the picture's copies: name -> (pictures, paint, structure)
# the pipe sets are often mirrored in the levels, so their labels read the same both ways
GREY, STEEL, E13 = (96, 95, 91), (92, 95, 100), EN+'enwall13'
PANELS = {
    'enwall13': dict(make=('enwall13', 'panel'), size=(40, 160), rusty=3, cuts=[(2, 45), (2, 83), (2, 121)], looks={
        '': ([E13+'b'], (104, 58, 32), (80, 74, 66)), 'a': ([E13+'a'], (62, 60, 58), (74, 70, 64)), '_o': ([E13], (82, 76, 46), (126, 122, 116)),
        'c': ([E13+'c'], (58, 68, 74), (72, 80, 84)), '_al': (['textures/alphalabs/a_enwall13c'], (34, 58, 72), (56, 68, 76))},
        decals=[('MIXOM', '+x', 15.4, 6.2, 3.0, T), ('E-13', '+x', 9.0, 25.95, 1.6, W), ('4 x 118 KV', '+x', 24.6, 25.95, 1.2, W)]+[('%02d' % (k+1), '+x', 20, 143.2-31.9*k-1.2, 3.4, T) for k in range(4)]),
    'mcityc5': dict(looks={'': ([MC+'mcityc5'], (120, 124, 120), (118, 118, 114))}, zones=z_mcityc5, rusty=1.6,
        decals=[('CAUTION', '+x', 18.6, 80.4, 1.1, BLACK), ('AIR 05', '+x', 15, 100.6, .9, BLACK), ('HIGH VOLTAGE', '+x', 49.3, 100.8, .75, RED), ('PRESS TO OPEN', '+x', 31.7, 99, .9, W), ('MIXOM', '+x', 50, 18, 2.2, (70, 74, 74))]),
    'mcityc12': dict(looks={'': ([MC+'mcityc12'], (100, 108, 102), (94, 92, 90))}, zones=z_mcityc12, rusty=2.0,
        decals=[('MIXOM', '+x', 44, 124.7, 2.1, T), ('CAUTION', '+x', 32, 38.9, 1.8, BLACK), ('NO STEP', '+x', 32, 36.6, 1.0, BLACK), ('DUCT 12', '+x', 32, 28.1, 1.6, BLACK), ('8-10', '+x', 13, 68, 3.0, (150, 156, 150))]),
    'enwall8a3': dict(looks={'': ([EN+'enwall8a3', EN+'enwall8a6'], GREY, (84, 80, 58)), 'a': ([EN+'enwall8a'], (92, 92, 72), (84, 80, 58)), '_br': ([EN+'enwall8a4'], (112, 94, 64), (92, 78, 54))}, zones=z_shutter, rusty=1.8),
    'enwall8a2': dict(looks={'': ([EN+'enwall8a2', EN+'enwall8a5'], GREY, (84, 80, 58)), 'a': ([EN+'enwall8'], (92, 92, 72), (84, 80, 58))}, zones=z_shutter, rusty=1.8),
    'enwall21': dict(looks={'': ([EN+'enwall21c', EN+'enwall21b'], (70, 72, 80), (96, 94, 88)), '_br': ([EN+'enwall21'], (112, 66, 46), (96, 94, 88)), 'a': ([EN+'enwall21a'], (84, 86, 84), (96, 94, 88)), '_al': (['textures/alphalabs/a_enwall21a'], (52, 64, 74), (80, 86, 90))}, zones=z_enwall21, rusty=3,
        decals=[('4D09', '+x', 11.2, 122.6, 3.6, T), ('LOCK', '+x', 32.1, 65.8, 1.6, BLACK)]),
    'enwall7': dict(size=(128, 128), looks={'': ([EN+'enwall7'], (94, 91, 66), (70, 62, 48))}, rusty=2.6),
    'lfwall16': dict(looks={'': ([BW+'lfwall16a'], (74, 72, 64), (78, 86, 92))}, zones=z_lfwall16, rusty=1.8, decals=[('MIXOM', '+x', 32, 92, 3.2, (190, 188, 178)), ('DANGER', '+x', 36, 67.6, 1.8, BLACK), ('HOT PIPE', '+x', 36, 65, 1.2, BLACK), ('CL', '+x', 35.4, 46.6, 2.0, T)]),
    'sopanel18': dict(solid=False, looks={'': ([BW+'sopanel18'], (112, 114, 114), STEEL)}, zones=z_sopanel18, rusty=1.2, decals=[('▲ ! ▲', '+x', 34.8, 38.4, 1.3, RED), ('||| | |||', '+x', 34.8, 36.6, 1.0, BLACK)]),
    'sopanel20': dict(size=(32, 128), solid=False, looks={'': ([BW+'sopanel20', 'textures/ice/sopanel20_ice'], (108, 110, 110), (72, 75, 82))}, zones=z_sopanel20, rusty=1.2, decals=[('▲ ! ▲', '+x', 23.5, 92.4, 1.7, RED), ('||| | || | |||', '+x', 23.5, 90.3, 1.1, BLACK), ('▲', '+x', 7.4, 17.4, 1.7, BLACK)]),
    'sopanel21': dict(size=(32, 128), solid=False, looks={'': ([BW+'sopanel21'], (120, 122, 120), STEEL), '_y': ([BW+'sopanel21_y'], (84, 82, 52), (74, 76, 78))}, zones=z_sopanel21, rusty=1.2, decals=[('▲ ! ▲', '+x', 8.2, 35.6, 1.2, RED), ('||| |||', '+x', 23.6, 35.4, 1.1, BLACK)]),
    'girder': dict(size=(32, 32), res=1024, looks={'': (['textures/base_trim/sgirder1a'], (98, 92, 62), (104, 62, 42))}, rusty=3)}
props.PROPS.clear()
for n, p in PANELS.items():
    p.setdefault('size', (64, 128)); w, h = p['size']; L = p['looks']
    props.PROPS[n] = dict(path='models/mapobjects/d3r/%s.lwo' % n, make=p.get('make', ('walls', n)), size=p.get('res', 2048), rusty=p['rusty'], solid=[((-1, 1, 1), (0, 2, 2))], cuts=p.get('cuts', [(2, h*.25), (2, h*.5), (2, h*.75)]), old=None, zones=p.get('zones'),
        skins={v: 'skins/d3r/'+n+v if v else None for v in L}, paint={v: l[1] for v, l in L.items()}, frame={v: l[2] for v, l in L.items()}, decals=p.get('decals', []))

def decls():
    mtr = skin = ''
    for n, p in PANELS.items():
        for v in p['looks']:
            mtr += 'd3r_models/city/%s%s\n{\n\tnoDisplacement\n\tbumpmap\td3r_models/city/%s_n.tga\n\tdiffusemap\td3r_models/city/%s%s_d.tga\n\tpbrMap\td3r_models/city/%s_orm.tga\n}\n\n' % (n, v, n, n, v, n)
            if v: skin += 'skin skins/d3r/%s%s\n{\n\td3r_models/city/%s\td3r_models/city/%s%s\n}\n\n' % (n, v, n, n, v)
    for d, t in (('materials', mtr), ('skins', skin)):
        os.makedirs('mod/'+d, exist_ok=True); open('mod/%s/00_d3r_panels.%s' % (d, 'mtr' if d == 'materials' else 'skin'), 'w', newline='\n').write('// D3R models: wall panels, written by tools/models/panels/make_panels.py\n\n'+t)

def main():
    if len(sys.argv) < 2: sys.exit(__doc__)
    if sys.argv[1] == '--step': return getattr(props, sys.argv[2])(sys.argv[3], int(sys.argv[4]))
    work = os.path.abspath(sys.argv[1]); scale = sys.argv[2] if len(sys.argv) > 2 else '1'
    if work.startswith(os.path.dirname(HERE)): sys.exit('choose a work folder outside the repository')
    os.makedirs(work+'/mod/wallpanels', exist_ok=True); os.chdir(work)
    from concurrent.futures import ThreadPoolExecutor
    def one(n):
        for step in ('bake', 'texture'): subprocess.run([sys.executable, os.path.abspath(__file__), '--step', step, n, scale], check=True)
    with ThreadPoolExecutor(int(os.environ.get('JOBS', 2))) as pool: list(pool.map(one, sys.argv[3:] or PANELS))
    decls()
    with open('mod/wallpanels/d3r.txt', 'w', newline='\n') as f:
        f.write('// D3R models: panels in place of flat wall pictures, written by tools/models/panels/make_panels.py\n')
        for n, p in PANELS.items():
            for v, (pictures, _, _) in p['looks'].items():
                for m in pictures: f.write('%s {\n\tmodel\t%s\n%s\tsize\t%g %g\n}\n' % (m, props.PROPS[n]['path'], '\tskin\t%s\n' % props.PROPS[n]['skins'][v] if v else '', *p['size']))

if __name__ == '__main__': main()
