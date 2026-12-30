#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""High detail monsters and characters for Doom 3, made from the player's own copy of the game.

python rebuild.py --game "D:/GOGGames/DOOM 3" --d3r WORK --out zz_d3r_monsters.pk4 [--only imp] [--jobs 4]

WORK is the work folder of tools/d3r/d3r.py after a run with --only models/monsters/ --only models/characters/: it holds the
upscaled textures and the PBR materials. For every body the sculpt is rebuilt from its normal map (relief.py), put on the
original skeleton with the original texture layout, and gets a normal map with only what the geometry does not show.

The new surfaces use new materials (<original>_hd, _hd1 ...), because corpses and props share the original ones, and all skins
are extended to them. The output is derived from id Software's data: it is for the player's own use, never for the repository.
Needs numpy, scipy, pillow and meshoptimizer.
"""
import argparse, glob, hashlib, io, os, re, sys, time, zipfile
from concurrent.futures import ProcessPoolExecutor
import numpy as np
from PIL import Image
sys.path[:0] = [os.path.dirname(os.path.abspath(__file__)), os.path.dirname(os.path.dirname(os.path.abspath(__file__)))]
import ase, dds, detail, lwo, md5, relief, screens

SKIP = re.compile(r'(^|/)(w_[^/]*|[^/]*(bfg_world|skeleton01|tongue|teeth|mpipe|chain|monkeywrench|machinegun|dufflebag|pda|sharprock|frame|shadow)[^/]*)$')   # weapons share materials with the world models; teeth and tongues are fine
SKIP_VIEW = re.compile(r'(fx\d*|flash\w*|_mflash\w*|screen|gui|flare\d*|blast\d*|glow|soulring|soulknife\d)$')   # --weapons: what the player holds, all but the flashes and screens
STATIC = 'models/items/armor/armor.lwo',   # --weapons: things to pick up whose shape is a sculpt too
REST = r'md5/(monsters|chars|heads|characters|cinematics|gibs|weapons/[^/]*world)/|models/(gibs|weapons|monsters|characters)/[^:]*\.lwo$'   # --rest: whatever has no pack yet
SKIP_REST = re.compile(r'^textures/|(tongue|teeth\w*|shadow|flash\w*|flare\w*|screen|gui|glow|fx\d*|blast\d*|lightning|shell\d?|soulring\d?|soulknife\w*|/chain|chain_stop|chair2_d)$')   # wall textures on cutscene sets must fit the level around them
SKIP_LEVEL = re.compile(r'^textures/(common|decals|sfx)')   # --levels
FLESH = re.compile(r'/(monsters|characters|chars|gibs|heads|dufflebag)/')   # everything else is hard and keeps its plates flat
ORGANIC = re.compile(r'^textures/hell/(bacteria|intest|anustube|treeroots|wrinkle|veins|legs\d|leggoo|avawall|blackhorn|hornring|ribwall|burnedfly|stitches|swiss|spiderwall|wirestree|boney|lfwall27a|rootwall|flesh|tongue)')   # --sculpt: walls of flesh and horn. Their pictures repeat, so only the shape gets round
ON_TOP = re.compile(r'^textures/decals/')   # blood that lies on them and has to follow
SKIN_VIEW = re.compile(r'(/arm2|/hand|/fist|/armor)$')   # the rest of --weapons is hard metal
norm = lambda s: s.lower().replace('\\', '/').strip('"')

def strip(t): return re.sub(r'//[^\n]*', '', re.sub(r'/\*.*?\*/', '', t, flags=re.S))

def blocks(t):
    """top level name { body } entries of a decl file"""
    for m in re.finditer(r'(?m)^[ \t]*((?:[\w]+[ \t]+)?"?[\w/\\.\-]+"?)\s*\{', t):
        if t.count('{', 0, m.start()) != t.count('}', 0, m.start()): continue
        d, i = 1, m.end()
        while d and i < len(t): d += (t[i] == '{')-(t[i] == '}'); i += 1
        yield m[1], t[m.end():i-1]

class Game:
    def __init__(self, root, addon=False):
        self.f = {}; self.new = None   # with the add-on: the names that only Resurrection of Evil has
        for d in ('base', 'd3xp') if addon else ('base',):
            first = set(self.f)
            for p in sorted(glob.glob(os.path.join(root, d, 'pak*.pk4'))):
                z = zipfile.ZipFile(p)
                for n in z.namelist(): self.f[n.lower()] = z, n
        if addon: self.new = {n for n, (z, _) in self.f.items() if '/d3xp/' in z.filename.replace('\\', '/').lower()}-first
    def read(self, n): z, o = self.f[n]; return z.read(o)
    def text(self, n): return self.read(n).decode('latin-1')
    def list(self, ext): return sorted(n for n in self.f if n.endswith(ext))

class Still:
    """a model without a skeleton, with the parts of md5.Mesh that main() uses"""
    names = ['origin']
    def __init__(self, data, hull=False, air=(), text=False):
        if text: import stone; P, T, UV, _, M = stone.load(data, '.ase'); F = [(t[::-1], m, u[::-1]) for t, m, u in zip(T.tolist(), M, UV)]   # .ase
        else: P, F = lwo.read(data)
        self.text = text; self.surfs = []; P = np.asarray(P, 'f8')
        self.hull = [(P, np.array([(v[0], v[k], v[k+1]) for v, m, _ in F if norm(m).removesuffix('.tga') not in air for k in range(1, len(v)-1)]).reshape(-1, 3))] if hull and not any(norm(f[1]).removesuffix('.tga') == 'textures/common/collision' for f in F) else []   # a model with a collision surface keeps it; flames are in air: nothing touches them
        for mat in dict.fromkeys(f[1] for f in F):
            ix, T = {}, []
            for v, m, uv in F:
                if m != mat: continue
                c = [ix.setdefault((i, round(a, 5), round(b, 5)), len(ix)) for i, (a, b) in zip(v, uv)]; T += [(c[0], c[k], c[k+1]) for k in range(1, len(c)-1)]
            self.surfs.append(dict(shader=norm(mat).removesuffix('.tga'), tri=np.array(T), pos=np.array([P[i] for i, _, _ in ix], 'f8'), vert=np.array([(a, 1-b) for _, a, b in ix], 'f8')))
    def skin(self, s): return s['pos']
    def dense_weights(self, s): return np.ones((len(s['pos']), 1))
    def write(self, path, surfs, _):
        out = []
        for mat, X, U, F, given in surfs:
            if given.shape[1] == 3: out.append((mat, X, given, np.stack([U[:, 0], 1-U[:, 1]], 1), F[:, ::-1])); continue   # rounded() has worked out the normals over all its surfaces
            same = relief.weld(X)[1]; n = np.zeros((same.max()+1, 3)); f = np.cross(X[F[:, 2]]-X[F[:, 0]], X[F[:, 1]]-X[F[:, 0]])
            for k in range(3): np.add.at(n, same[F[:, k]], f)
            out.append((mat, X, relief.unit(n)[same], np.stack([U[:, 0], 1-U[:, 1]], 1), F[:, ::-1]))
        for P, T in self.hull if all(len(t) for _, t in self.hull) else []: out.append(('textures/common/collision', P, np.tile([0., 0, 1], (len(P), 1)), np.zeros((len(P), 2)), T[:, ::-1]))   # thousands of little triangles would make collision slow
        (ase if self.text else lwo).write(path, out)

def bump_image(body):
    """normal map of a material: the first picture of its bump expression"""
    m = re.search(r'\bbumpmap\b\s+([^\n]+)', body, re.I) or re.search(r'\{[^{}]*blend\s+bumpmap[^{}]*?\bmap\b\s+([^\n]+)', body, re.I)
    for w in re.findall(r'[\w/\\.\-]+', m[1]) if m else []:
        w = norm(w)
        if '/' in w: return os.path.splitext(w)[0]

def split(P, UV, T, W, fr, longest):
    """halves edges until none is longer, for the few big triangles of level parts. It only looks at an edge's length, so seams stay closed"""
    fr = fr.reshape(len(P), 9)
    while True:
        e = np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), axis=1); u, inv = np.unique(e, axis=0, return_inverse=True); long = np.round(np.linalg.norm(P[u[:, 0]]-P[u[:, 1]], axis=1), 3) > longest
        if not long.any(): return P, UV, T, W, fr.reshape(-1, 3, 3)
        mid = np.full(len(u), -1); mid[long] = len(P)+np.arange(long.sum()); a, b = u[long].T; mid = mid[inv.ravel()].reshape(3, -1).T   # middles of edges 01 12 20
        P, UV, W, fr = (np.concatenate([x, (x[a]+x[b])/2]) for x in (P, UV, W, fr)); out = []
        for t, m in zip(T.tolist(), mid.tolist()):
            k = [i for i in range(3) if m[i] >= 0]
            if len(k) == 3: out += [(t[0], m[0], m[2]), (m[0], t[1], m[1]), (m[2], m[1], t[2]), (m[0], m[1], m[2])]
            elif len(k) == 0: out.append(tuple(t))
            else:
                r = k[0] if len(k) == 1 else next(i for i in range(3) if m[(i+2) % 3] < 0); a_, b_, c_ = (t[(r+i) % 3] for i in range(3)); ab, bc = m[r], m[(r+1) % 3]
                out += [(a_, ab, c_), (ab, b_, c_)] if len(k) == 1 else [(ab, b_, bc), (a_, ab, bc), (a_, bc, c_)]
        T = np.array(out)

def rounded(surfs, most=14000):
    """Phong tessellation of the flesh walls of a model: {surface: positions, uv, triangles, normals}. It runs over all of them
    together, so they stay closed where their materials meet, and leaves the edges that touch anything else where they are."""
    soft = [i for i, s in enumerate(surfs) if ORGANIC.search(s['shader'])]; made = {}
    if not soft: return made
    P = np.concatenate([surfs[i]['pos'][surfs[i]['tri']].reshape(-1, 3) for i in soft]); UV = np.concatenate([surfs[i]['vert'][surfs[i]['tri']].reshape(-1, 2) for i in soft]); own = np.repeat(soft, [len(surfs[i]['tri']) for i in soft])
    T = np.arange(len(P)).reshape(-1, 3); first, same = relief.weld(P); cr = np.cross(P[T[:, 2]]-P[T[:, 0]], P[T[:, 1]]-P[T[:, 0]]); area = np.linalg.norm(cr, axis=1)/2; N = np.zeros((len(first), 3))
    for k in range(3): np.add.at(N, same[T[:, k]], cr)
    N = relief.unit(N)[same]; e = np.sort(same[np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])], axis=1); u, count = np.unique(e, axis=0, return_counts=True); free = np.ones(len(first)); free[np.unique(u[count != 2])] = 0
    longest = max(2.5, 1.6*np.sqrt(area.sum()/min(most, 10*len(T)))); W = np.concatenate([np.tile(np.eye(3), (len(T), 1)), np.repeat(np.arange(len(T)), 3)[:, None]], 1)
    X0, U, F, W, _ = split(P, UV, T, W, np.zeros((len(P), 3, 3)), longest); B, t = W[:, :3], np.round(W[:, 3]).astype(int); C, M = P[T[t]], N[T[t]]
    flat = X0[:, None]-np.einsum('ijk,ijk->ij', X0[:, None]-C, M)[..., None]*M; d = (np.einsum('ij,ijk->ik', B, flat)-X0)*.75*(B*free[same][T[t]]).sum(1)[:, None]; X = X0+d
    at = relief.weld(X0)[1]; g = np.cross(X[F[:, 2]]-X[F[:, 0]], X[F[:, 1]]-X[F[:, 0]]); n = np.zeros((at.max()+1, 3))
    for k in range(3): np.add.at(n, at[F[:, k]], g)
    n = relief.unit(n)[at]; whose = own[t[F[:, 0]]]
    for i in soft: ids, inv = np.unique(F[whose == i], return_inverse=True); made[i] = X[ids], U[ids], inv.reshape(-1, 3), n[ids]
    tree = relief.cKDTree(X0)
    for i, s in enumerate(surfs):   # blood follows the surface it lies on
        if not ON_TOP.search(s['shader']): continue
        Q, V, G, _, _ = split(s['pos'], s['vert'], s['tri'], np.ones((len(s['pos']), 1)), np.zeros((len(s['pos']), 3, 3)), longest*2); far, near = tree.query(Q, k=4); w = 1/(far+.05); w /= w.sum(1, keepdims=True); Y = Q+np.einsum('ij,ijk->ik', w, d[near])*(far[:, :1] < 6)
        made[i] = Y, V, G, n[near[:, 0]]
    return made

def one_of_each(P, UV, T, cells=192):
    """triangles that together cover the picture. A cave with a hundred copies of one skull needs the picture baked once, not a
    hundred times. Whole pieces of the texture layout are left out, never single triangles."""
    e = np.concatenate([T[:, [0, 1]], T[:, [1, 2]]]); part = relief.sparse.csgraph.connected_components(relief.sparse.coo_matrix((np.ones(len(e)), (e[:, 0], e[:, 1])), (len(P), len(P))), directed=False)[1][T[:, 0]]
    q = UV[T]; area = np.abs((q[:, 1, 0]-q[:, 0, 0])*(q[:, 2, 1]-q[:, 0, 1])-(q[:, 1, 1]-q[:, 0, 1])*(q[:, 2, 0]-q[:, 0, 0])).sum()/2; keep = np.ones(len(T), bool)
    if area < 2.5: return keep
    seen = np.zeros(cells*cells, bool); keep[:] = False
    for c in np.argsort(-np.bincount(part)):
        t = part == c
        if not t.any(): continue
        try: _, rc, _ = relief.raster(UV, T[t], cells)
        except ValueError: continue   # smaller than one cell
        k = np.unique((rc[:, 0] % cells)*cells+rc[:, 1] % cells); new = (~seen[k]).sum()
        if new > .2*len(k): keep |= t; seen[k] = True
    return keep

def geometry(job):
    """rebuilds one surface; returns the mesh, and writes its normal maps"""
    key, P, UV, T, W, local, unsmoothed, count, fine, out, others, metal, large = job; t = time.time(); T0 = len(T)
    n = relief.decode(np.asarray(Image.open(io.BytesIO(local)).convert('RGB'))); same = relief.weld(P)[1]
    fr = relief.dominant_frames(P, UV, T) if unsmoothed else relief.smooth_frames(P, UV, T, same)
    room = relief.room(P, T); W = np.concatenate([W, room[:, None]], 1)   # measured before the big triangles are halved
    if large: size = np.linalg.norm(np.cross(P[T[:, 1]]-P[T[:, 0]], P[T[:, 2]]-P[T[:, 0]]), axis=1).sum()/2; fine_ = max(.35, np.sqrt(size/140000)); P, UV, T, W, fr = split(P, UV, T, W, fr, fine_*8)   # small triangles of about this size
    W, room = W[:, :-1], relief.room(P, T) if large == 'plates' else W[:, -1]
    # a gun is held close to the eye and made of flat plates: its outline gets round and its details raised, but no plate may bend
    if large == 'sculpt': print('  ', key[:8], T0, '->', len(T), 'triangles before relief', int(size), 'square units', flush=True)
    X, tri, B, U, F, D = relief.rebuild(P, UV, T, n, fr, n=8 if large == 'plates' else max(2, int(np.sqrt(260000/len(T)))) if large and len(T) > 7200 else max(6, min(12, int(np.sqrt(3.5*count/len(T))))), reach=4 if large == 'plates' else .7 if metal else 6, blur=.8 if metal else .6, passes=1); X0 = np.einsum('ij,ijk->ik', B, P[T[tri]]); X = relief.soften(X, X0, np.minimum(1.6 if large == 'plates' else .15 if metal else max(.5, .012*np.ptp(P, 0).max()), np.einsum('ij,ij->i', B, room[T[tri]])))
    if others: X = relief.keep_layers(X, X0, others)
    ids, F2 = relief.reduce(X, U, F, count); X2, U2 = X[ids], U[ids]; W2 = np.einsum('ij,ijk->ik', B[ids], W[T[tri[ids]]]); W2[W2 < .01] = 0; W2 /= W2.sum(1, keepdims=True); done = []; use = one_of_each(P, UV, T) if large == 'sculpt' else np.ones(len(T), bool); F3 = F2[use[tri[ids]][F2].all(1)]
    for src, name in fine:
        im = Image.open(src).convert('RGB'); im = im.resize((min(im.width, 2048), min(im.height, 2048)), Image.LANCZOS) if max(im.size) > 2048 else im
        res = max(im.size); nm, mask, _ = relief.rebake((P, UV, T[use]), fr, relief.decode(np.asarray(im)), (X2, U2, F3), res, F2)
        dds.write(os.path.join(out, dds.cache_name(name+'.tga')), Image.fromarray((nm*127.5+128).clip(0, 255).astype('u1')), dds.TD_BUMP); done.append(name)
    mv = np.linalg.norm(X-X0, axis=1)
    return key, X2, U2, F2, W2, '%d -> %d triangles, %d%% of them baked, moved %.2f mean %.1f max, %d normal maps, %.0f s' % (T0, len(F2), 100*use.mean(), mv.mean(), mv.max(), len(done), time.time()-t)

def wide(j):
    """area of a surface: walls of a level have few triangles, so theirs say nothing about the bricks on them"""
    p = j['P'][j['T']]; return np.linalg.norm(np.cross(p[:, 1]-p[:, 0], p[:, 2]-p[:, 0]), axis=1).sum()/2

def limit(model):
    """most triangles in one surface: monsters that come in crowds stay cheaper, because the game bends every vertex on the
    processor each frame (0.34 ms for a body of 50,000 triangles) and the ray traced shadows follow it"""
    m = model.lower()
    if '/weapons/' in m: return 36000
    if '/items/' in m: return 24000
    if '/mapobjects/' in m: return 40000
    if re.search('/trite|/tick', m): return 16000
    if re.search('/monsters/z|/cherub|/lostsoul|/zheads/|/npcs/heads/', m): return 32000
    if re.search('/cyberdemon|/guardian|/sabaoth|/vagary|/maledict', m): return 90000
    return 50000

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', required=True); ap.add_argument('--d3r', required=True); ap.add_argument('--out', required=True); ap.add_argument('--only', action='append', default=[]); ap.add_argument('--jobs', type=int, default=4); ap.add_argument('--weapons', action='store_true', help='the first person arms and weapons instead of the monsters')
    ap.add_argument('--rest', action='store_true', help='cutscene bodies, guns that lie in the levels and body parts: all that no pack in --beside has'); ap.add_argument('--beside', action='append', default=[], metavar='FOLDER', help='the installed packs. Their skins are extended further, because the game reads only the first definition of a skin'); ap.add_argument('--list', action='store_true', help='only say what would be rebuilt')
    ap.add_argument('--props', action='append', default=[], metavar='FOLDER', help='models without a skeleton in this folder instead of the monsters, such as models/mapobjects/airlock/; their original triangles stay as invisible collision'); ap.add_argument('--sculpt', action='store_true', help='with --props: these are sculpted flesh, bone and stone, not machines with flat plates'); ap.add_argument('--levels', action='store_true', help='with --sculpt: columns, stairs and gates painted with pictures of the level, the teeth of spikes and animated sets too. Only for parts that stand free'); ap.add_argument('--set', default='', metavar='LETTERS', help='with --levels: goes into the names of the files, one for every pack'); ap.add_argument('--detail', type=float, default=1., help='scales the triangle counts'); ap.add_argument('--over', action='append', default=[], metavar='NAME', help='installed packs with this in their name may be replaced'); ap.add_argument('--addon', action='store_true', help='the models that only Resurrection of Evil has'); ap.add_argument('--max', type=int, default=90000, help='most triangles in one surface'); a = ap.parse_args(); kind, end, skip, models = ('rest', '_rhd', SKIP_REST, REST) if a.rest else ('weapons', '_vhd', SKIP_VIEW, r'md5/weapons/[^/]*_view/') if a.weapons else ('sets', '_shd', SKIP_REST if a.sculpt else SKIP_VIEW, None) if a.props else ('monsters', '_hd', SKIP, r'md5/(monsters|chars|heads|characters)/')
    mine = 'a_rest' if a.rest else 'a_0sets' if a.sculpt else kind   # name of the skin file: the game reads them in this order and the first definition of a skin wins
    G = Game(a.game, a.addon); stock = {}; pbr = {}; tables = {}
    if a.addon: kind += '_xp'; mine = 'a_00xp_'+('0weapons' if a.weapons else mine); end = '_x'+end[1:]   # names of their own: the packs of the main game may have rebuilt the same material on another shape
    if a.levels: skip = SKIP_LEVEL; kind += '_lv'+a.set; mine += 'lv'+a.set; end = end[:-2]+'l'+a.set+'hd'   # beside a pack of --sculpt, whose files must not be replaced
    for n in G.list('.mtr'):
        for k, b in blocks(strip(G.text(n))): stock[norm(k)] = b if a.addon and n in G.new else stock.get(norm(k), b)
    for p in sorted(glob.glob(os.path.join(a.d3r, 'files', 'materials', '*.mtr'))):
        for k, b in blocks(strip(open(p, encoding='latin-1').read())): pbr.setdefault(norm(k), b)
    file = lambda img: os.path.join(a.d3r, 'files', *img.split('/'))+'.tga'
    skins = {}; have = set(); order = {}
    for p in [p for d in a.beside for p in sorted(glob.glob(os.path.join(d, '*.pk4')))]:   # a later pack replaces files of the same name
        z = zipfile.ZipFile(p); have |= set() if any(o in os.path.basename(p) for o in a.over) else {n.lower() for n in z.namelist() if n.lower().endswith(('.md5mesh', '.lwo', '.ase'))}; order.update({n.lower(): (z, n) for n in z.namelist() if n.lower().startswith('skins/') and n.lower().endswith('.skin') and '_d3r_'+mine+'.' not in n})
    for f in sorted(order):
        for k, b in blocks(strip(order[f][0].read(order[f][1]).decode('latin-1'))): skins.setdefault(re.sub(r'^skin\s+', '', k, flags=re.I).strip('"'), b)
    for n in G.list('.skin'):
        for k, b in blocks(strip(G.text(n))): skins.setdefault(re.sub(r'^skin\s+', '', k, flags=re.I).strip('"'), b)
    pairs = {s: [(norm(x), norm(y)) for x, y in re.findall(r'(?m)^[ \t]*"?([^\s"]+)"?[ \t]+"?([^\s"]+)"?', b) if x.lower() != 'model'] for s, b in skins.items()}
    air = {k for k, b in stock.items() if re.search(r'(?i)\bnonsolid\b', b)}
    # what to rebuild
    still = {n for n in G.list('.lwo')+(G.list('.ase') if a.levels else []) if any(n.startswith(f) for f in a.props)} if a.props else set(STATIC) & set(G.f) if a.weapons else {n for n in G.list('.lwo') if re.search(REST, n)} if a.rest else set(); hard = a.weapons or a.props and not a.sculpt
    meshes, keys, jobs, twin, smooth = {}, {}, {}, {}, {}
    for n in ([m for m in G.list('.md5mesh') if a.levels and any(m.startswith(f) for f in a.props)] if a.props else G.list('.md5mesh'))+sorted(still):
        if (a.rest or a.sculpt or a.addon) and n in have or a.addon and n not in G.new: continue
        if n not in still and not a.props and not re.search(models, n) or a.only and not any(o in n for o in a.only): continue
        m = Still(G.read(n), bool(a.props or a.rest), air, n.endswith('.ase')) if n in still else md5.Mesh(text=G.text(n)); plan = []
        for i, s in enumerate(m.surfs):
            sh = norm(s['shader']); body = stock.get(sh, ''); local = bump_image(body); new = pbr.get(sh, ''); fine = bump_image(new); ok = len(s['tri']) >= (16 if hard or a.rest or a.sculpt else 100) and local and fine and not skip.search(sh) and not re.search(r'\b(twosided|translucent)\b', body, re.I) and local+'.tga' in G.f and os.path.exists(file(fine))
            if a.list: print('%-6s %5d %-60s %s' % ('new' if ok else 'keep', len(s['tri']), sh, n if ok else n+(' no maps' if not fine or not os.path.exists(file(fine)) else ' no normal map' if not local else '')))
            if not ok: plan.append(None); continue
            P, UV = m.skin(s), s['vert'][:, :2]; h = hashlib.sha1(local.encode()+np.round(P, 2).tobytes()+np.round(UV, 4).tobytes()+s['tri'].tobytes()).hexdigest()
            known = keys.setdefault(sh, []); known.append(h) if h not in known else None; k = known.index(h); twin[sh, k] = h; plan.append((h, sh+end+(str(k) if k else '')))
            j = jobs.setdefault(h, dict(P=P, UV=UV, T=s['tri'], W=m.dense_weights(s), local=G.read(local+'.tga'), un=bool(re.search('unsmoothedtangents', body, re.I)), use=set(), cap=limit(n))); j['use'].add(sh); j['cap'] = min(j['cap'], limit(n))
            j.setdefault('joints', m.names); rest = [o for o in m.surfs if o is not s and len(o['tri']) > 4 and 'skeleton' not in norm(o['shader']) and bump_image(stock.get(norm(o['shader']), '')) != local]   # not glow sprites, nor the bones and wounded copies of the body that skins hide until it is torn open
            if rest and 'others' not in j: Q = [m.skin(o) for o in rest]; at = np.cumsum([0]+[len(q) for q in Q]); j['others'] = np.concatenate(Q), np.concatenate([o['tri']+i for o, i in zip(rest, at)])
            assert j['joints'] == m.names or True
        soft = rounded(m.surfs) if a.sculpt and not a.list and n in still else {}; smooth[n] = soft
        if any(plan) or soft: meshes[n] = m, plan
    if a.list: return
    # materials that skins put on these surfaces need twins too
    grow = True
    while grow:
        grow = False
        for lst in pairs.values():
            for x, y in lst:
                for k, h in enumerate(keys.get(x, [])):
                    if (y, h) in {(q, twin[q, i]) for q, i in twin}: continue
                    f = bump_image(pbr.get(y, ''))
                    if y == x or not f or not os.path.exists(file(f)): continue
                    keys.setdefault(y, []).append(h); twin[y, len(keys[y])-1] = h; jobs[h]['use'].add(y); grow = True
    name = lambda sh, h: sh+end+(str(keys[sh].index(h)) if keys[sh].index(h) else '')
    tag = {h: 'g%02d' % i for i, h in enumerate(jobs)}; work = a.out+'_files'; todo = []
    for h, j in jobs.items():
        fine = sorted({bump_image(pbr[s]) for s in j['use']}); j['fine'] = {f: 'd3r_models/%s/%s_%s' % (kind, f.split('/')[-1], tag[h]) for f in fine}
        todo.append((h, j['P'], j['UV'], j['T'], j['W'], j['local'], j['un'], int(min(a.max, j['cap'], max(1500 if hard or a.rest or a.sculpt else 4000, 37*a.detail*len(j['T']), wide(j)/12 if a.levels else 0))), [(file(f), d) for f, d in j['fine'].items()], work, j.get('others'), (hard or a.rest and not any(FLESH.search('/'+x) for x in j['use'])) and not any(SKIN_VIEW.search(x) for x in j['use'] if 'invis' not in x), 'sculpt' if a.sculpt else 'plates' if a.props else ''))
    print(len(meshes), 'models,', len(jobs), 'surfaces,', len(twin), 'materials', flush=True); made = {}; t0 = time.time()
    with ProcessPoolExecutor(a.jobs) as ex:
        for i, r in enumerate(ex.map(geometry, sorted(todo, key=lambda x: -x[7]))): made[r[0]] = r; print('%d/%d' % (i+1, len(todo)), ' '.join(sorted(jobs[r[0]]['use']))[:90], r[5], flush=True)
    os.makedirs(work, exist_ok=True); total = {}
    for n, (m, plan) in meshes.items():
        out = []
        for i, (s, p) in enumerate(zip(m.surfs, plan)):
            if p is None and i in smooth.get(n, {}): out.append((s['shader'], *smooth[n][i])); continue
            if p is None: out.append((s['shader'], m.skin(s), s['vert'][:, :2], s['tri'], m.dense_weights(s))); continue
            _, X, U, F, W, _ = made[p[0]]; src = jobs[p[0]]['joints']
            if src != m.names: W2 = np.zeros((len(X), len(m.names))); W2[:, [m.names.index(x) for x in src if x in m.names]] = W[:, [i for i, x in enumerate(src) if x in m.names]]; W = W2/W2.sum(1, keepdims=True)
            out.append((p[1], X, U, F, W))
        d = os.path.join(work, *n.split('/')); os.makedirs(os.path.dirname(d), exist_ok=True); m.write(d, out, 'rebuilt from its normal map')
        if a.weapons and d.endswith('.md5mesh'):   # the ammo counters must not sink into the new shape
            new, note, changed = screens.gun(open(d, encoding='latin-1').read()); print(n, *note) if note else None
            if changed: open(d, 'w', encoding='latin-1', newline='\n').write(new)
        total[n] = sum(len(o[3]) for o in out)
    text = '// High detail '+('weapons' if a.weapons else 'parts of the levels' if a.props else 'cutscene bodies, guns and body parts' if a.rest else 'monsters and characters')+', written by tools/models/monster/rebuild.py\n\n'; images = set()
    for (sh, k), h in twin.items():
        b = pbr[sh]; f = bump_image(b); b = re.sub(r'(?im)^\s*(unsmoothedtangents|renderbump\b[^\n]*)\s*$', '', b); b = re.sub(re.escape(f)+r'(\.tga)?', lambda _: jobs[h]['fine'][f]+'.tga', b, flags=re.I)
        text += name(sh, h)+'\n{\n\tnoDisplacement\n'+re.sub(r'\n\s*\n+', '\n', b).strip('\n')+'\n}\n\n'; images |= {norm(x)[:-4] for x in re.findall(r'd3r/[\w/\\.\-]+\.tga', b)}
    os.makedirs(work+'/materials', exist_ok=True); os.makedirs(work+'/skins', exist_ok=True); open(work+'/materials/00_d3r_%s.mtr' % kind, 'w', newline='\n').write(text); text = '// The game\'s skins, extended to the high detail materials\n\n'
    for s, lst in pairs.items():
        add = []
        for x, y in lst:
            for h in keys.get(x, []): add.append('\t%s\t%s' % (name(x, h), name(y, h) if h in keys.get(y, []) else y))
        if add: text += 'skin %s\n{\n%s\n%s\n}\n\n' % (s, skins[s].strip('\n').rstrip(), '\n'.join(add))
    open(work+'/skins/00_d3r_%s.skin' % mine, 'w', newline='\n').write(text)
    holes = detail.cut_out(open(work+'/materials/00_d3r_%s.mtr' % kind).read())
    for i in sorted(images):
        if os.path.exists(file(i)): im = Image.open(file(i)); im = im if i in holes and im.mode == 'RGBA' else im.convert('RGB'); im = im.resize((min(im.width, 2048), min(im.height, 2048)), Image.LANCZOS) if max(im.size) > 2048 else im; dds.write(os.path.join(work, dds.cache_name(i+'.tga')), im, dds.TD_SPECULAR if i.endswith('_orm') else dds.TD_BUMP if i.endswith('_n') else dds.TD_DIFFUSE)
        else: print('missing picture', i)
    with zipfile.ZipFile(a.out, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for d, _, names in os.walk(work):
            for x in sorted(names): p = os.path.join(d, x); z.write(p, os.path.relpath(p, work).replace(os.sep, '/'), zipfile.ZIP_STORED if x.endswith('.dds') else None)
    for n, c in sorted(total.items(), key=lambda x: -x[1]): print('%7d %s' % (c, n))
    print('wrote %s, %.0f MB, %.0f s' % (a.out, os.path.getsize(a.out)/2**20, time.time()-t0))

if __name__ == '__main__': main()
