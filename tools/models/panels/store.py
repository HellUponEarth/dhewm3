#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Stores the finished wall panels as files to work on by hand: python3 store.py WORKDIR OUT [panel ...]

WORKDIR is the folder make_panels.py worked in. OUT gets a .blend file for each panel, named like the game's picture it
replaces, its full size .png textures, a list of which picture is which file, the text files of the pack and the scripts.
library.py, which does the same for the other models, writes the .blend files. No game data is read."""
import csv, glob, hashlib, os, re, shutil, sys
from types import SimpleNamespace
HERE = os.path.dirname(os.path.abspath(__file__)); UP = os.path.dirname(HERE); sys.path[:0] = [HERE, UP]
work, out, only = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), sys.argv[3:]; sys.argv[1:] = []
import make_panels as mp
import library

for n in list(mp.PANELS):
    if only and n not in only: del mp.PANELS[n]
os.makedirs(out+'/Textures', exist_ok=True); os.makedirs(work+'/store', exist_ok=True); plan, rows, taken = [], [], {}
for n, p in mp.PANELS.items():
    model = mp.props.PROPS[n]['path']; first = next(iter(p['looks'].values()))[0][0]; part = first.split('/'); file = '/'.join(part[1:] if len(part) > 2 else part)+'.blend'
    if taken.setdefault(file, n) != n: file = '%s (%g x %g).blend' % ((file[:-6],)+tuple(p['size'])); assert file not in taken, file; taken[file] = n   # the same picture in another size
    def picture(kind):
        f = n+kind+'.png'; new = out+'/Textures/'+f
        if not os.path.exists(new) or os.path.getmtime(new) != os.path.getmtime(work+'/tex/'+f): shutil.copy2(work+'/tex/'+f, new)
        return 'Textures/'+f
    looks = {}
    for v, l in p['looks'].items():
        looks[v] = dict(colour=picture(v+'_d'), normal=picture('_n'), orm=picture('_orm'), **({'glow': picture('_glow')} if p.get('glow') else {}))
        rows += [[m, file, 'd3r_models/city/'+n+v, '%g x %g' % tuple(p['size']), n] for m in l[0]]
    names = ['d3r_models/city/'+n+v for v in looks]; skins = '\n'.join('%s  shows instead of  %s' % ('d3r_models/city/'+n+v, ', '.join(l[0])) for v, l in p['looks'].items())
    raw = work+'/store/raw/'+model; os.makedirs(os.path.dirname(raw), exist_ok=True); shutil.copy2(work+'/mod/'+model, raw)
    base = library.used(model, open(raw, 'rb').read()); mats = {m: looks[''] if '' in looks and m.startswith('d3r_models') else next(iter(looks.values())) if m.startswith('d3r_models') else {} for m in base}
    plan.append(dict(model=model, file=file, pack='zz_d3r_walls', key=hashlib.sha1(open(raw, 'rb').read()+repr((looks, skins)).encode()).hexdigest(), materials=mats, variants={m: d for m, d in zip(names, looks.values()) if m not in mats}, skins=skins))
library.save(work+'/store/plan.json', plan)
library.blend(SimpleNamespace(work=work+'/store', out=out, part=0, of=1))
library.finish(SimpleNamespace(work=work+'/store', out=out)); done = library.load(out+'/_state.json')['models']; assert all(p['model'] in done for p in plan), 'some models failed'
with open(out+'/Which wall is which.csv', 'w', newline='', encoding='utf-8-sig') as f: w = csv.writer(f); w.writerow(['Original picture in the game', 'File here', 'Material in the file', 'Size in game units', 'Name in the scripts']); w.writerows(sorted(rows))
os.chdir(work+'/store'); os.makedirs('mod/wallpanels', exist_ok=True); mp.decls(); mp.placements('mod/wallpanels')
for f in ('materials/00_d3r_panels.mtr', 'skins/00_d3r_panels.skin', 'wallpanels/d3r.txt', 'wallpanels/d3r_steps.txt'): os.makedirs(os.path.dirname(out+'/Definitions/'+f), exist_ok=True); shutil.copy('mod/'+f, out+'/Definitions/'+f)
for f in [x for d in ('', 'panels/', 'props/', 'rock/', 'monster/') for x in glob.glob(UP+'/'+d+'*') if re.search(r'\.(py|md)$', x)]: new = out+'/Scripts/'+os.path.relpath(f, UP); os.makedirs(os.path.dirname(new), exist_ok=True); shutil.copy(f, new)
print(len(plan), 'panels,', len(rows), 'pictures of the game')
