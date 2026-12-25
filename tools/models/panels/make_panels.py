#!/usr/bin/env python3
"""Builds the wall panels: python3 make_panels.py WORKDIR [scale]

Same steps and Python packages as ../props/build.py, the files end up in WORKDIR/mod. No game data is read. The engine
puts a panel where one whole copy of a picture named in PANELS covers a wall (neo/renderer/WallPanels.h).
"""
import os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(os.path.dirname(HERE), 'props'), os.path.dirname(HERE)]
import build as props

E13, GREY = 'textures/enpro/enwall13', (96, 94, 90)
# colour of the picture's copies: name -> (pictures, paint, structure)
PANELS = {'enwall13': dict(size=(40, 160), looks={
    '': ([E13+'b'], (104, 58, 32), (80, 74, 66)), 'a': ([E13+'a'], (62, 60, 58), (74, 70, 64)), '_o': ([E13], (82, 76, 46), (126, 122, 116)),
    'c': ([E13+'c'], (58, 68, 74), (72, 80, 84)), '_al': (['textures/alphalabs/a_enwall13c'], (34, 58, 72), (56, 68, 76))})}
T, W = (176, 172, 160), (24, 24, 24)
props.PROPS.clear()
props.PROPS['enwall13'] = dict(path='models/mapobjects/d3r/enwall13.lwo', make=('enwall13', 'panel'), size=2048, rusty=3, solid=[((-1, 1, 1), (0, 2, 2))], cuts=[(2, 45), (2, 83), (2, 121)], old=None,
    skins={v: 'skins/d3r/enwall13'+v if v else None for v in PANELS['enwall13']['looks']}, paint={v: l[1] for v, l in PANELS['enwall13']['looks'].items()}, frame={v: l[2] for v, l in PANELS['enwall13']['looks'].items()},
    decals=[('MIXOM', '+x', 15.4, 6.2, 3.0, T), ('E-13', '+x', 9.0, 25.95, 1.6, W), ('4 x 118 KV', '+x', 24.6, 25.95, 1.2, W)]+[('%02d' % (k+1), '+x', 20, 143.2-31.9*k-1.2, 3.4, T) for k in range(4)])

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
    for n in PANELS:
        for step in ('bake', 'texture'): subprocess.run([sys.executable, os.path.abspath(__file__), '--step', step, n, scale], check=True)
    decls()
    with open('mod/wallpanels/d3r.txt', 'w', newline='\n') as f:
        f.write('// D3R models: panels in place of flat wall pictures, written by tools/models/panels/make_panels.py\n')
        for n, p in PANELS.items():
            for v, (pictures, _, _) in p['looks'].items():
                for m in pictures: f.write('%s {\n\tmodel\t%s\n%s\tsize\t%g %g\n}\n' % (m, props.PROPS[n]['path'], '\tskin\t%s\n' % props.PROPS[n]['skins'][v] if v else '', *p['size']))

if __name__ == '__main__': main()
