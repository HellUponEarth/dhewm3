# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resurrection of Evil: the wide sliding door that something broke through. The same leaves and frame as delta.py's door, folded along
creases, so that the wreck and the working door are plainly the same product. The door spans x here, its front faces -y."""
from kit import *
from office import rr
from delta import wide_left, wide_right, wide_frame, wide_lights, both, RED
import numpy as np
import mathutils.geometry as geo

# creases: (x, z, how far the leaf is pushed out of its plane, sideways shift, lift). Straight folds run between these points
LEFT = [(-71, 0, 0, 0, 0), (-71, 128, 0, 0, 0), (-71, 64, 0, 0, 0), (-55, 0, .4, 0, 0), (-38, 0, -.6, 0, 0), (-4, 0, -2.4, -5.0, 0), (4, 16, -7.2, -9, .6), (-4, 32, -7.6, -3.2, .4), (-4, 50, -8.4, -8.2, 0), (-4, 68, -8.8, -7.6, 0),
        (-4, 82, -7.6, -9.4, 0), (-4, 96, -5.4, -4.6, 0), (4, 104, -5.8, -9, -.4), (4, 128, .2, -8.2, 0), (-22, 128, .8, 0, 0), (-50, 128, 0, 0, 0), (-29, 46, -5.2, 0, 0), (-44, 44, .5, 0, 0), (-38, 68, 1.6, 0, 0), (-32, 84, .8, 0, 0), (-34, 10, 1.0, 0, 0),
        (-25, 110, -.8, 0, 0), (-50, 88, -.4, 0, 0), (-21, 69, -6.4, 0, 0)]
RIGHT = [(71, 0, 0, 0, 0), (71, 128, 0, 0, 0), (71, 43, .2, 0, 0), (71, 86, -.3, 0, 0), (4, 0, .3, 5.4, 0), (4, 16, -7.0, 1.2, 0), (-4, 32, -6.4, 12.4, 0), (-4, 48, -7.6, 9.8, .6), (-4, 64, -7.4, 9.2, -.4), (-4, 96, -7.2, 13.2, -.4), (4, 104, -6.6, 1.0, 0), (4, 128, .3, 2.2, 0),
         (32, 0, 1.4, 0, 0), (53, 0, .6, 0, 0), (27, 128, 1.2, 0, 0), (52, 128, .5, 0, 0), (36, 58, -5.0, 0, 0), (32, 20, -.8, 0, 0), (37, 98, 1.0, 0, 0), (53, 46, .4, 0, 0), (53, 86, -.6, 0, 0), (24, 90, -5.8, 0, 0)]

def folds(pts, soft=.9):
    """displacement at (x, z): straight folds between the points, rounded over a couple of units like bent sheet"""
    q = [Vector((p[0], p[1])) for p in pts]; tri = geo.delaunay_2d_cdt(q, [], [], 0, .01)[2]
    def flat(x, z):
        best = None
        for t in tri:
            (ax, az), (bx, bz), (cx, cz) = (q[k] for k in t); d = (bz-cz)*(ax-cx)+(cx-bx)*(az-cz)
            if abs(d) < 1e-6: continue
            u = ((bz-cz)*(x-cx)+(cx-bx)*(z-cz))/d; v = ((cz-az)*(x-cx)+(ax-cx)*(z-cz))/d; w = 1-u-v; m = min(u, v, w)
            if best is None or m > best[0]: best = (m, t, u, v, w)
            if m >= 0: break
        m, t, u, v, w = best
        if m < 0: u, v, w = (max(0, k) for k in (u, v, w)); s = u+v+w; u, v, w = u/s, v/s, w/s
        return [u*pts[t[0]][k]+v*pts[t[1]][k]+w*pts[t[2]][k] for k in (2, 3, 4)]
    X_, Z_ = np.arange(-76, 77), np.arange(-3, 132); g = np.array([[flat(float(x), float(z)) for z in Z_] for x in X_], 'f4')
    from scipy.ndimage import gaussian_filter, map_coordinates
    g = np.stack([gaussian_filter(g[..., k], soft/2, mode='nearest') for k in range(3)])
    return lambda x, z: np.stack([map_coordinates(k, [np.asarray(x, 'f8')+76, np.asarray(z, 'f8')+3], order=1, mode='nearest') for k in g], -1)

def crumple(o, pts, step=3.2):
    """cut the leaf into small squares, then bend it. The sheet keeps its thickness: every point also turns with the fold"""
    f = folds(pts); bm = bmesh.new(); bm.from_mesh(o.data); xs = [v.co.x for v in bm.verts]; zs = [v.co.z for v in bm.verts]
    for a, lo, hi in ((0, min(xs), max(xs)), (2, min(zs), max(zs))):
        n = int((hi-lo)/step)
        for k in range(1, n):
            c = [0, 0, 0]; d = [0, 0, 0]; c[a] = lo+(hi-lo)*k/n; d[a] = 1; bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=c, plane_no=d, dist=.004)
    c = np.array([v.co for v in bm.verts]); x, y, z = c.T; d = f(x, z); e = 1.2; sx = (f(x+e, z)-f(x-e, z))[:, 0]/(2*e); sz = (f(x, z+e)-f(x, z-e))[:, 0]/(2*e); L = np.sqrt(1+sx*sx+sz*sz)
    for v, p in zip(bm.verts, np.stack([x+d[:, 1]-y*sx/L, y/L+d[:, 0], z+d[:, 2]-y*sz/L], 1)): v.co = p
    bm.to_mesh(o.data); bm.free(); return o

TURN = Matrix.Rotation(math.pi/2, 4, 'Z')
def door():
    out = []
    for make, pts in ((wide_left, LEFT), (wide_right, RIGHT)): o, = moved([make()], TURN); out.append(crumple(o, pts))
    fr = wide_frame()
    for p in fr.data.polygons:
        if fr.data.materials[p.material_index].name == 'accent': p.material_index = MATS.index('paint')
    fr, = moved([fr], TURN); return join('phobos2_door_rammed', out+both([fr], 0))

def ink(v, P, pc):
    """cream jaws, grey posts, and the red plates of the band, looked up where they were before the leaves were bent"""
    x, y, z = np.asarray(P).T; ax, ay = np.abs(x), np.abs(y); pc = np.array(np.broadcast_to(np.asarray(pc, 'f4'), (len(x), 3))); lin = lambda *c: (np.array(c)/255)**2.2
    pc[(ay > 7.95) & (ax > 62) | (z > 127.9)] = lin(92, 91, 92); pc[(ax > 55.8) & (ay > 2.05) & (ay < 8.0) & (z < 128.1)] = lin(160, 154, 130)
    for pts, x0, x1, z0, z1, t in ((LEFT, -45.7, -18.7, 84.3, 91.6, 1.36), (RIGHT, 16.7, 25.5, 71.3, 80.5, 1.19)):
        near = (x > x0-12) & (x < x1+12) & (z > z0-2) & (z < z1+2) & (ay < 12); i = np.nonzero(near)[0]; f = folds(pts); d = f(x[i], z[i]); d = f(x[i]-d[:, 1], z[i]-d[:, 2])
        a, c, h = x[i]-d[:, 1], z[i]-d[:, 2], np.abs(y[i]-d[:, 0]); on = (a > x0) & (a < x1) & (c > z0) & (c < z1) & (h > t-.12); pc[i[on]] = RED
    return pc

def lights():
    for m, *c, uv in wide_lights(): yield (m, *[tuple(TURN @ Vector(p)) for p in c], uv)
S = [((64, -16, 0), (96, 16, 160)), ((-96, -16, 0), (-64, 16, 160)), ((-64, -16, 136), (64, 16, 160)), ((-64, -8, 128), (64, 8, 136)), ((-72, -9, 0), (-10, 2, 128)), ((7, -9, 0), (72, 2, 128))]
