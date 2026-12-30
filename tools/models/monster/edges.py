#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Softer edges and rounder curves for the props of Doom 3 that nobody has modelled anew yet, from the player's own copy.

python edges.py --game "D:/GOGGames/DOOM 3" --out zz_d3r_edges.pk4 --beside D3R [--blender blender.exe] [--addon] [--only bunkbed] [--list]

Every edge that catches light in the real world has a small round on it, and every pipe is round. The props of 2004 have
neither. This keeps their shape, their materials and their texture layout, puts a bevel on each sharp outer edge, and divides
curved parts until they look round. Flat plates stay flat and cost nothing. The engine gives the pictures their depth.
Edges that touch the level don't move, and the game collides with the original triangles.

Blender does the bevels: give its program with --blender, or run this with a Python that has the bpy module.
The output is derived from id Software's data: it is for the player's own use, never for the repository.
"""
import os, re, struct, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
SMOOTH = np.cos(np.radians(38))   # faces that meet at less than this are one curve

def seams(P, T):
    """points along the open edges of a mesh (P, T with shared points): there one part rests on another"""
    e = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]); u, c = np.unique(np.sort(e, 1), axis=0, return_counts=True); u = u[c == 1]
    if not len(u): return np.full((1, 3), 1e9)
    a, b = P[u[:, 0]], P[u[:, 1]]; n = np.clip(np.linalg.norm(b-a, axis=1)/.25, 1, 400).astype(int)+1; i = np.repeat(np.arange(len(u)), n); t = np.concatenate([np.linspace(0, 1, k) for k in n])[:, None]
    return a[i]*(1-t)+b[i]*t

unit = lambda v: v/np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)

def bevel(folder):
    """Blender's part: reads the .npz files of folder and writes the bevelled meshes as .out.npz"""
    import bpy, bmesh, glob
    for f in sorted(glob.glob(os.path.join(folder, '*.npz'))):
        if f.endswith('.out.npz'): continue
        d = np.load(f); P, T, UV, C, mat, width = d['P'], d['T'], d['UV'], np.concatenate([d['C'], d['S']], 2), d['mat'], float(d['width']); held = set(map(tuple, d['held'].tolist()))
        bpy.ops.wm.read_factory_settings(use_empty=True); bm = bmesh.new(); uv = bm.loops.layers.uv.new('uv'); col = bm.loops.layers.float_color.new('col'); own = bm.faces.layers.int.new('own'); sha = bm.loops.layers.float_vector.new('sha'); V = [bm.verts.new(p) for p in P.tolist()]
        for i, t in enumerate(T.tolist()):
            try: q = bm.faces.new([V[j] for j in t])
            except ValueError: continue   # the same triangle twice
            q[own] = int(mat[i])
            for k, l in enumerate(q.loops): l[uv].uv = UV[i, k]; l[col] = C[i, k, :4]; l[sha] = C[i, k, 4:]
        bm.normal_update(); bm.verts.index_update()
        # triangles of one flat plate become one face again, if their picture runs on without a bend
        gone = []
        for e in bm.edges:
            if len(e.link_faces) != 2 or not e.is_contiguous: continue
            a, b = e.link_faces
            if a[own] != b[own] or a.normal.dot(b.normal) < .99995: continue
            at = {l.vert: l[uv].uv for l in a.loops}; bt = {l.vert: l[uv].uv for l in b.loops}
            if any((at[v]-bt[v]).length > 1e-4 for v in e.verts): continue
            an = {l.vert: l[sha] for l in a.loops}; bn = {l.vert: l[sha] for l in b.loops}
            if any((an[v]-bn[v]).length > .02 for v in e.verts): continue
            p, q = e.verts; r = next(l.vert for l in a.loops if l.vert not in e.verts); s = next(l.vert for l in b.loops if l.vert not in e.verts); x, y, z = q.co-p.co, r.co-p.co, s.co-p.co; n = a.normal; k = x.cross(y).dot(n)
            if abs(k) < 1e-9: continue
            g, h = z.cross(y).dot(n)/k, x.cross(z).dot(n)/k
            if (at[p]+(at[q]-at[p])*g+(at[r]-at[p])*h-bt[s]).length < 5e-4 and (an[p]+(an[q]-an[p])*g+(an[r]-an[p])*h-bn[s]).length < .12: gone.append(e)
        if gone: bmesh.ops.dissolve_edges(bm, edges=gone, use_verts=False, use_face_split=False)
        bm.normal_update(); flat = lambda x: x.calc_area(); w = bm.edges.layers.float.new('bevel_weight_edge'); rnd = bm.edges.layers.int.new('round'); w = bm.edges.layers.float['bevel_weight_edge']; n = 0
        high = {q: min(2*flat(q)/max(e.calc_length(), 1e-6) for e in q.edges) for q in bm.faces}   # how narrow a face is
        # a pipe with eight sides turns 45 degrees at each edge: that is a curve too, if the face beside it turns again as much
        turn = lambda e: e.link_faces[0].normal.dot(e.link_faces[1].normal) if len(e.link_faces) == 2 and e.is_contiguous and e.is_convex else 9
        steep = {e: (e.verts[1].co-e.verts[0].co).normalized() for e in bm.edges if .62 < turn(e) < .94}
        for e, x in steep.items(): e[rnd] = int(any(o is not e and o in steep and abs(turn(o)-turn(e)) < .12 and abs(steep[o].dot(x)) > .9 for q in e.link_faces for o in q.edges))
        for e in bm.edges:
            if len(e.link_faces) != 2 or not e.is_contiguous or not e.is_convex or e[rnd]: continue
            a, b = e.link_faces
            if a[own] != b[own] or a.normal.dot(b.normal) > .788 or tuple(sorted(v.index for v in e.verts)) in held: continue
            room = min([width, .3*high[a], .3*high[b]]+[.3*o.calc_length() for v in e.verts for o in v.link_edges if o is not e])
            if room > .02: e[w] = room/width; n += 1
        me = bpy.data.meshes.new('m'); bm.to_mesh(me); bm.free(); ob = bpy.data.objects.new('m', me); bpy.context.scene.collection.objects.link(ob)
        for x in 'ab': me.materials.append(bpy.data.materials.new(x))
        if n:
            m = ob.modifiers.new('b', 'BEVEL'); m.limit_method = 'WEIGHT'; m.width = width; m.segments = 2; m.material = 1; m.use_clamp_overlap = True; m.loop_slide = True; m.miter_outer = 'MITER_SHARP'
        r = ob.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh(); r.calc_loop_triangles(); k = len(r.loop_triangles); get = lambda src, name, shape, t='f4': (lambda a: (src.foreach_get(name, a), a.reshape(shape))[1])(np.empty(int(np.prod(shape)), t))
        X = get(r.vertices, 'co', (len(r.vertices), 3)); loops = get(r.loop_triangles, 'loops', (k, 3), 'i4'); poly = get(r.loop_triangles, 'polygon_index', (k,), 'i4'); vid = get(r.loops, 'vertex_index', (len(r.loops),), 'i4')
        np.savez(f[:-4]+'.out.npz', X=X, T=vid[loops], UV=get(r.attributes['uv'].data, 'vector', (len(r.loops), 2))[loops], C=get(r.attributes['col'].data, 'color', (len(r.loops), 4))[loops], S=get(r.attributes['sha'].data, 'vector', (len(r.loops), 3))[loops], mat=get(r.attributes['own'].data, 'value', (len(r.polygons),), 'i4')[poly], new=get(r.polygons, 'material_index', (len(r.polygons),), 'i4')[poly], N=get(r.polygons, 'normal', (len(r.polygons), 3))[poly], poly=poly, count=n, size=get(r.polygons, 'area', (len(r.polygons),))[poly], pair=pairs(r))

def pairs(me):
    """the pairs of faces beside the edges that belong to a curve"""
    mark = me.attributes.get('round'); on = {e.key for e, v in zip(me.edges, mark.data) if v.value} if mark else set(); at = {}
    for q in me.polygons:
        for k in q.edge_keys:
            if k in on: at.setdefault(k, []).append(q.index)
    return np.array([v for v in at.values() if len(v) == 2], 'i4').reshape(-1, 2)

def shading(data, name, P, T, UV, M, baked, flat):
    """the normal of each corner that the normal maps of the game were made for. baked = materials whose map was baked from a
    finer sculpt (renderbump): the engine averaged all faces around a point there. flat = those with unsmoothedTangents: the biggest
    face around a point decides. The others: the angle in the LightWave file, or the normals of the ASE file"""
    import relief
    n = np.cross(P[T[:, 1]]-P[T[:, 0]], P[T[:, 2]]-P[T[:, 0]]); area = np.linalg.norm(n, axis=1); n = unit(n); at = relief.weld(P)[1][T]; k = len(T); names, m = np.unique(np.array(M), return_inverse=True); out = np.repeat(n[:, None], 3, 1); f = np.repeat(np.arange(k), 3); given = None
    b, u = baked[m], flat[m]; angle = np.full(len(names), .66)
    if name.endswith('.lwo'):
        for c in re.finditer(rb'SURF(....)', data, re.S):
            body = data[c.end():c.end()+struct.unpack('>I', c[1])[0]]; i = body.find(b'SMAN\0\4'); w = body.split(b'\0')[0].decode('latin-1'); j = np.where(names == w)[0]
            if len(j): angle[j[0]] = struct.unpack('>f', body[i+6:i+10])[0] if i >= 0 else 0
    else:
        given = np.array(re.findall(r'\*MESH_VERTEXNORMAL\s+\d+\s+(\S+)\s+(\S+)\s+(\S+)', data.decode('latin-1')), 'f8'); given = unit(given.reshape(-1, 3, 3)) if len(given) == 3*k else None
        if given is not None and np.median(np.einsum('ijk,ik->ij', given, n)) < .7: given = None   # turned by the node of the file
    if given is not None: out = given
    else:
        order = np.argsort(at.ravel(), kind='stable'); v = at.ravel(); cnt = np.bincount(v); start = np.concatenate([[0], np.cumsum(cnt)[:-1]]); acc = np.zeros((3*k, 3)); lim = np.cos(np.clip(angle, 0, 1.56))[m][f]
        for j in range(cnt.max()):
            g = f[order[np.minimum(start[v]+j, 3*k-1)]]; ok = (j < cnt[v]) & ((np.einsum('ij,ij->i', n[f], n[g]) >= lim-1e-6) & (angle[m][f] > 0) | (g == f)); acc += np.where(ok[:, None], n[g], 0)
        out = unit(np.where((np.linalg.norm(acc, axis=1) > 1e-6)[:, None], acc, n[f])).reshape(k, 3, 3)
    if b.any(): i = at[b].astype('i8')*len(names)+m[b][:, None]; _, i = np.unique(i, return_inverse=True); i = i.reshape(-1, 3); a = np.zeros((i.max()+1, 3)); [np.add.at(a, i[:, c], n[b]) for c in range(3)]; a = unit(a)[i]; out[b] = np.where((np.linalg.norm(a, axis=2) > .5)[..., None], a, out[b])
    if u.any():
        key = np.concatenate([at[u].reshape(-1, 1), np.repeat(m[u], 3)[:, None], np.round(UV[u].reshape(-1, 2)*4096)], 1); _, i = np.unique(key, axis=0, return_inverse=True); i = i.ravel(); w = np.repeat(np.where(u)[0], 3); o = np.lexsort((area[w], i)); last = np.r_[i[o][1:] != i[o][:-1], True]; out[u] = n[w[o][last]][i].reshape(-1, 3, 3)
    return out

def spread(T, N, S, new):
    """the shading of a bevel leads from the shading of the face on one side to that on the other"""
    v = T.ravel(); f = np.repeat(np.arange(len(T)), 3); order = np.argsort(v, kind='stable'); cnt = np.bincount(v); start = np.concatenate([[0], np.cumsum(cnt)[:-1]]); acc = np.zeros((len(v), 3)); S = unit(S).reshape(-1, 3)
    for j in range(cnt.max()):
        c = order[np.minimum(start[v]+j, len(v)-1)]; ok = (j < cnt[v]) & ~new[f[c]] & (np.einsum('ij,ij->i', N[f], N[f[c]]) > .3); acc += np.where(ok[:, None], S[c], 0)
    long = np.linalg.norm(acc, axis=1); return np.where((new[f] & (long > .1))[:, None], unit(acc), S).reshape(-1, 3, 3)

def normals(T, N, size, new, poly, pair):
    """shading of each corner. Plates keep their own direction, curves blend, and a bevel leads from one to the other"""
    n = len(T); v = T.ravel(); f = np.repeat(np.arange(n), 3); order = np.argsort(v, kind='stable'); cnt = np.bincount(v); start = np.concatenate([[0], np.cumsum(cnt)[:-1]]); old = np.zeros((3*n, 3)); mid = np.zeros((3*n, 3)); w = (np.sqrt(size)*np.where(size > .06*size[np.unique(poly, return_index=True)[1]].sum(), 25, 1))[:, None]*N   # a big plate must not bend towards the chamfer beside it
    many = int(poly.max())+1; pair = np.unique(np.concatenate([pair[:, 0].astype('i8')*many+pair[:, 1], pair[:, 1].astype('i8')*many+pair[:, 0], [-1]]))
    for j in range(cnt.max()):
        i = start[v]+j; ok = j < cnt[v]; g = f[order[np.minimum(i, len(order)-1)]]; near = np.einsum('ij,ij->i', N[f], N[g]); plain = ~new[g]; curved = np.isin(poly[f].astype('i8')*many+poly[g], pair)
        old += np.where((ok & plain & ((near > SMOOTH) | curved | new[f] & (near > .3)))[:, None], w[g], 0); mid += np.where((ok & new[g] & (near > .3))[:, None], w[g], 0)
    out = np.where((np.linalg.norm(old, axis=1) > 1e-9)[:, None], old, mid); return unit(np.where((np.linalg.norm(out, axis=1) > 1e-9)[:, None], out, N[f])).reshape(n, 3, 3)

def curve(X, T, N, A, rest, turn=11., shortest=.35, most=60000):
    """halves edges along which the shading turns, and puts their middle on the curve. A = other numbers of each corner, rest(points) = where
    another part rests on this one, so that the surface must stay"""
    lim = np.cos(np.radians(turn)); tag = np.arange(len(T))
    for step in range(5):
        if len(T) > most: break
        k = len(T); a, b = T.ravel(), np.roll(T, -1, 1).ravel(); na, nb = N.reshape(-1, 3), np.roll(N, -1, 1).reshape(-1, 3); swap = a > b; lo, hi = np.where(swap, b, a), np.where(swap, a, b); nl, nh = np.where(swap[:, None], nb, na), np.where(swap[:, None], na, nb)
        u, inv = np.unique(lo.astype('i8')*len(X)+hi, return_inverse=True); count = np.bincount(inv); lo, hi = u//len(X), u % len(X); sl, sh = np.zeros((len(u), 3)), np.zeros((len(u), 3)); np.add.at(sl, inv, nl); np.add.at(sh, inv, nh)
        agree = (count == 2) & (np.linalg.norm(sl, axis=1) > 1.998) & (np.linalg.norm(sh, axis=1) > 1.998); sl, sh = unit(sl), unit(sh); d = X[hi]-X[lo]; L = np.linalg.norm(d, axis=1); bend = np.ones(len(u)); np.minimum.at(bend, inv, np.einsum('ij,ij->i', nl, nh)); cut = (bend < lim) & (L > shortest)
        if not cut.any(): break
        p, q = np.einsum('ij,ij->i', d, sl), np.einsum('ij,ij->i', d, sh); even = np.where(p*q < 0, np.minimum(abs(p), abs(q))/np.maximum(np.maximum(abs(p), abs(q)), 1e-9), 0); even = np.clip((even-.15)/.3, 0, 1)   # a plate with a bend at one end only is no curve
        off = -(p[:, None]*sl-q[:, None]*sh)/8; long = np.linalg.norm(off, axis=1); off *= (   # never more than .8 units: a door has to fit its frame
            np.minimum(1, np.minimum(.15*L, .8)/np.maximum(long, 1e-9))*agree*even*~rest((X[lo]+X[hi])/2))[:, None]
        at = np.full(len(u), -1); at[cut] = len(X)+np.arange(cut.sum()); X = np.concatenate([X, ((X[lo]+X[hi])/2+off)[cut]]); m = at[inv].reshape(k, 3); c = m >= 0; n = c.sum(1)
        MN = unit(N+np.roll(N, -1, 1)); MA = (A+np.roll(A, -1, 1))/2; out = [(T[n == 0], N[n == 0], A[n == 0], tag[n == 0])]
        def put(s, r, *corners):   # corners: 0 1 2 = old ones, 3 4 5 = middles after them, counted from corner r
            pick = [((c_ % 3+r) % 3, c_ >= 3) for c_ in corners]; out.append(tuple(np.stack([(q if h else p)[s][:, i] for i, h in pick], 1) for p, q in ((T, m), (N, MN), (A, MA)))+(tag[s],))
        s = n == 3
        for t in ((0, 3, 5), (3, 1, 4), (5, 4, 2), (3, 4, 5)): put(s, 0, *t)
        for r in range(3):
            s = (n == 1) & c[:, r]; put(s, r, 0, 3, 2); put(s, r, 3, 1, 2); s = (n == 2) & ~c[:, (r+2) % 3]; put(s, r, 3, 1, 4); put(s, r, 0, 3, 4); put(s, r, 0, 4, 2)
        T, N, A, tag = (np.concatenate(x) for x in zip(*out))
    return X, T, N, A, tag

def main():
    import argparse, glob, shutil, subprocess, time, zipfile
    sys.path[:0] = [HERE, os.path.dirname(HERE)]
    import ase, lwo, relief, stone
    from scipy.spatial import cKDTree
    from rebuild import Game, blocks, norm, strip
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument('--game', required=True); ap.add_argument('--out', required=True); ap.add_argument('--beside', metavar='FOLDER', help='installed packs: what they have stays as it is'); ap.add_argument('--blender'); ap.add_argument('--addon', action='store_true', help='the models of Resurrection of Evil'); ap.add_argument('--only', action='append', default=[]); ap.add_argument('--jobs', type=int, default=4); ap.add_argument('--list', action='store_true'); a = ap.parse_args()
    G = Game(a.game); mine = None
    if a.addon:
        mine = set(); first = set(G.f)
        for p in sorted(glob.glob(os.path.join(a.game, 'd3xp', 'pak*.pk4'))):
            z = zipfile.ZipFile(p)
            for n in z.namelist(): G.f[n.lower()] = z, n; mine.add(n.lower())
        mine -= first   # both games share one mod folder, so a name that both use stays
    stock = {}; have = set(); todo = []; t0 = time.time(); work = a.out+'_files'; tmp = a.out+'_work'
    for n in G.list('.mtr'):
        for k, b in blocks(strip(G.text(n))): stock[norm(k)] = b if mine is not None and n.startswith('materials/') and G.f[n][0].filename.replace('\\', '/').lower().find('/d3xp/') >= 0 else stock.get(norm(k), b)
    for p in glob.glob(os.path.join(a.beside, '*.pk4')) if a.beside else []: have |= {n.lower() for n in zipfile.ZipFile(p).namelist()}
    hard = lambda m: (lambda b: bool(re.search(r'(?i)\bbumpmap\b', b)) and not re.search(r'(?i)\b(translucent|twosided|deform|gui\w*)\b', b) and 'common/' not in m)(stock.get(m, ''))
    for n in G.list('.lwo')+G.list('.ase'):
        if n in have or mine is not None and n not in mine or a.only and not any(o in n for o in a.only) or not n.startswith('models/') or re.search(r'/(gibs|particles|weapons|monsters|md5)/|flare', n): continue
        try: P, T, UV, C, M = stone.load(G.read(n), n)
        except Exception as e: print('unreadable', n, repr(e)); continue
        if not len(T): continue
        key = [norm(m).removesuffix('.tga') for m in M]; at = relief.weld(P)[1]; W = at[T]; ok = np.linalg.norm(np.cross(P[T[:, 1]]-P[T[:, 0]], P[T[:, 2]]-P[T[:, 0]]), axis=1) > 1e-5; s = np.sort(W, axis=1); _, inv, cnt = np.unique(s, axis=0, return_inverse=True, return_counts=True); use = np.array([hard(k) for k in key]) & ok & (cnt[inv.ravel()] == 1) & (s[:, 0] != s[:, 1]) & (s[:, 1] != s[:, 2])   # sheets with a back of their own stay as they are
        if use.sum() >= 4: todo.append((n, P, T, UV, C, M, key, at, use, ok, shading(G.read(n), n, P, T, UV, M, *(np.array([bool(re.search(r'(?im)^\s*'+w+r'\b', stock.get(norm(x).removesuffix('.tga'), ''))) for x in np.unique(np.array(M))]) for w in ('renderbump', 'unsmoothedtangents')))))
    print(len(todo), 'models', flush=True)
    if a.list: print('\n'.join(t[0] for t in todo)); return
    for d in (work, tmp): shutil.rmtree(d, ignore_errors=True)
    trees = []
    for i, (n, P, T, UV, C, M, key, at, use, ok, sh) in enumerate(todo):
        names = sorted(set(M)); d = os.path.join(tmp, str(i % a.jobs)); os.makedirs(d, exist_ok=True); Q = np.zeros((at.max()+1, 3)); Q[at] = P; size = np.linalg.norm(np.ptp(P[T[use]].reshape(-1, 3), 0))
        # an edge that another part rests on stays sharp, or a gap would open beside it
        F = at[T[use]]; tree = cKDTree(seams(Q, F)); e = np.unique(np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1), axis=0); L = np.linalg.norm(Q[e[:, 1]]-Q[e[:, 0]], axis=1); near = np.zeros(len(e), bool)
        for t in np.linspace(0, 1, 17)[1:-1]: near |= (tree.query(Q[e[:, 0]]*(1-t)+Q[e[:, 1]]*t)[0] < .2) & (L*min(t, 1-t) > .5)
        held = e[near]; trees.append(tree)
        np.savez(os.path.join(d, '%05d.npz' % i), P=Q, T=at[T[use]], UV=UV[use], C=C[use], S=sh[use], mat=np.array([names.index(m) for m in M])[use], held=held, width=np.clip(.011*size, .12, .7))
    run = [a.blender, '-b', '--factory-startup', '-P', os.path.abspath(__file__), '--'] if a.blender else [sys.executable, os.path.abspath(__file__)]
    for p in [subprocess.Popen(run+['--bevel', os.path.join(tmp, d)], stdout=subprocess.DEVNULL) for d in sorted(os.listdir(tmp))]: p.wait()
    print('bevels done, %.0f s' % (time.time()-t0), flush=True); kinds = set(); done = 0
    for i, (n, P, T, UV, C, M, key, at, use, ok, sh) in enumerate(todo):
        f = os.path.join(tmp, str(i % a.jobs), '%05d.out.npz' % i); names = sorted(set(M)); out = []
        if not os.path.exists(f): print('no bevel', n); continue
        d = np.load(f); X, F = d['X'].astype('f8'), d['T']; g = np.cross(X[F[:, 1]]-X[F[:, 0]], X[F[:, 2]]-X[F[:, 0]]); area = np.linalg.norm(g, axis=1); keep = area > 1e-9; F, area = F[keep], area[keep]; new, own = d['new'][keep] > 0, d['mat'][keep]; N = normals(F, d['N'][keep].astype('f8'), d['size'][keep], new, d['poly'][keep], d['pair']); was = len(F)
        X, F, N, A, tag = curve(X, F, N, np.concatenate([d['UV'][keep], d['C'][keep], spread(F, d['N'][keep].astype('f8'), d['S'][keep].astype('f8'), new)], 2).astype('f8'), lambda p, tree=trees[i]: tree.query(p)[0] < .4); own = own[tag]
        for m in np.unique(own):
            s = own == m; q = np.round(np.concatenate([X[F[s]], unit(A[s][..., 6:]), A[s][..., :6]], 2).reshape(-1, 12), 4); _, first, inv = np.unique(q, axis=0, return_index=True, return_inverse=True); q = q[first]; out.append((names[m], q[:, :3], unit(q[:, 3:6]), q[:, 6:8], inv.reshape(-1, 3), q[:, 8:]))
        rest = ok & ~use   # screens, glass and lamps go a hair forward: the plate under them has other triangles now
        for m in dict.fromkeys(np.array(M, object)[rest]):
            s = rest & (np.array(M, object) == m); Y = P[T[s]].reshape(-1, 3); g = np.cross(Y[1::3]-Y[0::3], Y[2::3]-Y[0::3]); w = relief.weld(Y)[1]; k = np.zeros((w.max()+1, 3)); np.add.at(k, w, np.repeat(g, 3, 0)); k = unit(k)[w]; me = np.repeat(unit(g), 3, 0); Y = Y+me*.03; k = np.where((np.einsum('ij,ij->i', k, me) > .7)[:, None], k, me); out.append((m, Y, k, UV[s].reshape(-1, 2), np.arange(len(Y)).reshape(-1, 3), C[s].reshape(-1, 4)))
        if 'textures/common/collision' not in key:
            s = np.array([not re.search(r'(?i)\bnonsolid\b', stock.get(k, '')) for k in key]) & ok; ty = [t for k in key for t in re.findall(r'(?im)^\s*(metal|stone|flesh|wood|cardboard|liquid|glass|plastic|ricochet)\b', stock.get(k, ''))]; kind = max(set(ty), key=ty.count) if ty else ''; kinds.add(kind)
            if s.any(): ids, inv = np.unique(T[s], return_inverse=True); out.append(('d3r_models/collision_'+kind if kind else 'textures/common/collision', P[ids], np.tile([0., 0, 1], (len(ids), 1)), np.zeros((len(ids), 2)), inv.reshape(-1, 3), np.ones((len(ids), 4))))
        path = os.path.join(work, *n.split('/')); os.makedirs(os.path.dirname(path), exist_ok=True); (lwo if n.endswith('.lwo') else ase).write(path, [o[:5] for o in out], colours=None if all((o[5] == 1).all() for o in out) else [o[5] for o in out]); done += 1
        print('%s: %d -> %d -> %d triangles, %d edges bevelled' % (n, len(T), was, len(F), d['count']), flush=True)
    os.makedirs(work+'/materials', exist_ok=True); open(work+'/materials/00_d3r_edges%s.mtr' % ('_xp' if a.addon else ''), 'w', newline='\n').write('// What the game collides with in the models of tools/models/monster/edges.py\n\n'+''.join('d3r_models/collision_%s\n{\n\t%s\n\tnoshadows\n\tcollision\n}\n\n' % (k, k) for k in sorted(kinds) if k))
    with zipfile.ZipFile(a.out, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for d, _, names in os.walk(work):
            for x in sorted(names): p = os.path.join(d, x); z.write(p, os.path.relpath(p, work).replace(os.sep, '/'))
    shutil.rmtree(tmp, ignore_errors=True); print('wrote %s, %d models, %.0f MB, %.0f s' % (a.out, done, os.path.getsize(a.out)/2**20, time.time()-t0))

if __name__ == '__main__':
    if '--bevel' in sys.argv: bevel(sys.argv[sys.argv.index('--bevel')+1])
    else: main()
