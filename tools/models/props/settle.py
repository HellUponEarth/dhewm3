# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Nothing may float: finds the parts of a model that nothing holds and moves those with a hair's gap onto their support."""
import bmesh, bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

def loose(V, F, part, gap, raw=False):
    """groups of parts that nothing holds: everything that touches, directly or through others, is one group"""
    P = np.array([v[:] for v in V]); n = part.max()+1; by = [[] for _ in range(n)]
    for f in F: by[part[f[0]]].append(f)
    lo, hi = np.full((n, 3), 1e9), np.full((n, 3), -1e9); np.minimum.at(lo, part, P); np.maximum.at(hi, part, P); trees = {}
    def tree(k):
        if k not in trees: ids = sorted({i for f in by[k] for i in f}); at = {i: j for j, i in enumerate(ids)}; trees[k] = (BVHTree.FromPolygons([V[i] for i in ids], [[at[i] for i in f] for f in by[k]]), [V[i] for i in ids[::max(1, len(ids)//60)]], V[ids[0]])
        return trees[k]
    def inside(q, t):   # a part buried whole in another one is held as well
        hit = 0; o = q.copy(); d = Vector((.371, .557, .743)).normalized()
        while (h := t.ray_cast(o, d))[0] is not None: hit += 1; o = h[0]+d*1e-4
        return hit % 2
    seen, groups = np.zeros(n, bool), []
    for s in range(n):
        if seen[s] or not by[s]: continue
        seen[s] = True; todo, g = [s], []
        while todo:
            a = todo.pop(); g.append(a)
            for b in np.flatnonzero(~seen & (lo <= hi[a]+gap).all(1) & (hi >= lo[a]-gap).all(1)):
                if not by[b]: continue
                (ta, qa, fa), (tb, qb, fb) = tree(a), tree(b)
                if ta.overlap(tb) or any(tb.find_nearest(q, gap)[0] is not None for q in qa) or any(ta.find_nearest(q, gap)[0] is not None for q in qb) or inside(fa, tb) or inside(fb, ta): seen[b] = True; todo.append(b)
        groups.append(g)
    if raw: return groups
    big = max(groups, key=lambda g: np.prod(np.ptp(np.array([lo[g].min(0), hi[g].max(0)]), axis=0)+.1))
    return [((lo[g].min(0)+hi[g].max(0))/2, hi[g].max(0)-lo[g].min(0)) for g in groups if g is not big]

def parts_of(o):
    me = o.data; up = np.arange(len(me.vertices))
    def root(i):
        while up[i] != i: up[i] = up[up[i]]; i = up[i]
        return i
    for e in me.edges: up[root(e.vertices[0])] = root(e.vertices[1])
    return np.unique([root(i) for i in range(len(up))], return_inverse=True)[1]

def settle(o, reach=.012):
    """moves every loose group whose support is nearer than reach (share of the model's size). Wider gaps are left alone: such a part is held by something the level or another model brings"""
    me = o.data
    if not me.polygons: return o
    part = parts_of(o); V = [v.co.copy() for v in me.vertices]; F = [list(f.vertices) for f in me.polygons]; P = np.array([v[:] for v in V]); size = np.linalg.norm(np.ptp(P, 0)); G = loose(V, F, part, max(.06, size*.0006)*.6, True)
    if len(G) < 2: return o
    count = np.bincount(part); G.sort(key=lambda g: -count[g].sum()); held = [G[0]]; moved = 0; todo = G[1:]
    side = lambda g: np.flatnonzero(np.isin(part, g))
    while todo:   # nearest first, so that a stack settles from the bottom up
        on = set(np.concatenate(held).tolist()); t = BVHTree.FromPolygons(V, [f for f in F if part[f[0]] in on]); best = None
        for g in todo:
            I = side(g); own = [f for f in F if part[f[0]] in set(g)]; u = BVHTree.FromPolygons(V, own)
            for q, back in [(V[i], 0) for i in I[::max(1, len(I)//200)]]:
                h = t.find_nearest(q, reach*size)
                if h[0] is not None and (best is None or h[3] < best[0]): best = (h[3], g, h[0]-q)
            lo, hi = P[I].min(0)-reach*size, P[I].max(0)+reach*size
            for i in [i for i in np.flatnonzero(((P > lo) & (P < hi)).all(1)) if part[i] in on][:400]:
                h = u.find_nearest(V[i], reach*size)
                if h[0] is not None and (best is None or h[3] < best[0]): best = (h[3], g, V[i]-h[0])
        if best is None: break
        d, g, v = best; v = v*(1+.04/max(d, 1e-6)) if d > 1e-6 else v
        for i in side(g): V[i] += v; me.vertices[int(i)].co = V[i]
        held.append(g); todo = [x for x in todo if x is not g]; moved += 1
    if moved: me.update(); print('INFO settled', moved, 'of', len(G)-1, 'loose groups')
    return o
