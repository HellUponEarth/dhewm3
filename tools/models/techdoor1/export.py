# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# Writes the LWO models (own normals, simple collision hull) and the materials of the mod
import sys, os, struct, numpy as np
import os, sys; sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from kit import *
DIR = 'models/mapobjects/doors/techdoor1/'; OUT = sys.argv[1]; R = dict(a.split('=') for a in sys.argv[2:])
def hull_frame():
    """convex pieces: jambs with the latch bay, header, corners; each (outline, x0, x1)"""
    H = []
    for x0, x1 in ((3, 16), (-16, -3)):
        H += [([(-44, 0), (-30, 0), (-30, 31), (-38, 39), (-44, 39)], x0, x1), ([(-44, 57), (-38, 57), (-30, 65), (-30, 107), (-44, 107)], x0, x1), ([(-44, 39), (-42.9, 39), (-42.9, 57), (-44, 57)], x0, x1),
              ([(38, 0), (44, 0), (44, 107), (38, 107)], x0, x1), ([(-44, 107), (-30, 107), (-21, 114), (29, 114), (38, 107), (44, 107), (44, 108), (32, 120), (-32, 120), (-44, 108)], x0, x1)]
    return H
# simple collision shapes with the same bounds as the original parts: (outline y/z, x0, x1)
HULL = {'techdr1frame': hull_frame(), 'techdr1lft': [([(-44, 32.5), (-28.6, 32.5), (-19.1, 40.5), (-19.1, 56), (-28.6, 64), (-44, 64)], -2, 2)]}
HULL['techdr1rt'] = [([(-28.6, 0), (44, 0), (44, 32.5), (-28.6, 32.5)], -2.2, 2.2), ([(-28.6, 64), (44, 64), (44, 112), (-28.6, 112)], -2.2, 2.2), ([(-28.6, 32.5), (44, 32.5), (44, 64), (-28.6, 64), (-19.1, 56), (-19.1, 40.5)], -2.2, 2.2)]
def tri2d(p):
    from mathutils.geometry import tessellate_polygon
    return tessellate_polygon([[Vector((a, b, 0)) for a, b in p]])
def hull_mesh(H):
    V, T = [], []
    for poly, x0, x1 in H:
        n = len(poly); b = len(V); V += [(x0, *p) for p in poly]+[(x1, *p) for p in poly]; c = np.mean(V[b:], 0); F = []
        for t in tri2d(poly): F += [tuple(t), tuple(i+n for i in t)]
        for i in range(n): j = (i+1) % n; F += [(i, j, j+n), (i, j+n, i+n)]
        for f in F:
            a = np.array([V[b+i] for i in f]); nn = np.cross(a[1]-a[0], a[2]-a[0]); s = nn[0] if abs(nn[0]) > 1e-6 else None
            if s is not None: out = s*(1 if a[0, 0] > (x0+x1)/2 else -1)
            else:   # side wall: outward from the outline's winding
                area = sum(poly[k][0]*poly[(k+1) % n][1]-poly[(k+1) % n][0]*poly[k][1] for k in range(n)); i = f[0]; j = (i+1) % n; e = (poly[j][0]-poly[i][0], poly[j][1]-poly[i][1]); o2 = (e[1], -e[0]) if area > 0 else (-e[1], e[0]); out = nn[1]*o2[0]+nn[2]*o2[1]
            T.append([b+i for i in (f if out > 0 else f[::-1])])
    return np.array(V, 'f4'), np.array(T)
def vx(i): return struct.pack('>H', i) if i < 0xff00 else struct.pack('>I', i | 0xff000000)
def s0(s): b = s.encode()+b'\0'; return b+b'\0'*(len(b) & 1)
def chunk(t, d): return t+struct.pack('>I', len(d))+d+b'\0'*(len(d) & 1)
def sub(t, d): return t+struct.pack('>H', len(d))+d+b'\0'*(len(d) & 1)
def write(path, P, N, U, T, HV, HT, mat):
    n = len(P); A = np.concatenate([P, HV]); idx = [vx(i) for i in range(len(A))]
    pts = A[:, [0, 2, 1]].astype('>f4').tobytes(); pol = b''.join(struct.pack('>H', 3)+idx[a]+idx[c]+idx[b] for a, b, c in np.concatenate([T, HT+n]).tolist())   # clockwise
    tag = b''.join(vx(i)+struct.pack('>H', 0 if i < len(T) else 1) for i in range(len(T)+len(HT)))
    UU = U.astype('>f4').tobytes(); NN = N[:, [0, 2, 1]].astype('>f4').tobytes()
    uvm = b'TXUV'+struct.pack('>H', 2)+s0('UVMap')+b''.join(idx[i]+UU[8*i:8*i+8] for i in range(n))
    nrm = b'NORM'+struct.pack('>H', 3)+s0('Normals')+b''.join(idx[i]+NN[12*i:12*i+12] for i in range(n))
    surf = lambda s, a: chunk(b'SURF', s0(s)+s0('')+sub(b'COLR', struct.pack('>3fH', 1, 1, 1, 0))+sub(b'SMAN', struct.pack('>f', a)))
    body = b'LWO2'+chunk(b'TAGS', s0(mat)+s0('textures/common/collision'))+chunk(b'LAYR', struct.pack('>HH3f', 0, 0, 0, 0, 0)+s0(''))+chunk(b'PNTS', pts)+chunk(b'BBOX', np.concatenate([A.min(0)[[0, 2, 1]], A.max(0)[[0, 2, 1]]]).astype('>f4').tobytes())+chunk(b'VMAP', uvm)+chunk(b'VMAP', nrm)+chunk(b'POLS', b'FACE'+pol)+chunk(b'PTAG', b'SURF'+tag)+surf(mat, .7)+surf('textures/common/collision', 0)
    open(path, 'wb').write(chunk(b'FORM', body))
os.makedirs(OUT+'/'+DIR, exist_ok=True); os.makedirs(OUT+'/materials', exist_ok=True)
for name in HULL:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    with bpy.data.libraries.load('maps%s/baked_%s.blend' % (R[name], name)) as (a, b): b.objects = [name]
    me = bpy.data.objects[name].data; me.calc_loop_triangles(); L = len(me.loops)
    vi = np.empty(L, 'i4'); me.loops.foreach_get('vertex_index', vi); co = np.empty(len(me.vertices)*3, 'f4'); me.vertices.foreach_get('co', co); co = co.reshape(-1, 3)
    uv = np.empty(L*2, 'f4'); me.uv_layers[0].data.foreach_get('uv', uv); no = np.empty(L*3, 'f4'); me.corner_normals.foreach_get('vector', no)
    t = np.empty(len(me.loop_triangles)*3, 'i4'); me.loop_triangles.foreach_get('loops', t); t = t.reshape(-1, 3)
    key = np.concatenate([co[vi], uv.reshape(-1, 2), no.reshape(-1, 3)], 1); q = np.round(key*np.array([2000]*3+[16384]*2+[200]*3)).astype('i8')
    _, first, inv = np.unique(q, axis=0, return_index=True, return_inverse=True); inv = inv.ravel(); K = key[first]; T = inv[t]
    T = T[(T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 0] != T[:, 2])]; n = len(K); M = K.copy(); M[:, [0, 5]] *= -1
    A = np.concatenate([K, M]); T = np.concatenate([T, T[:, ::-1]+n]); HV, HT = hull_mesh(HULL[name])
    write('%s/%s%s.lwo' % (OUT, DIR, name), A[:, :3], A[:, 5:], A[:, 3:5], T, HV, HT, DIR+name); print('INFO', name, len(A), 'vertexes', len(T), 'triangles', len(HT), 'collision')
T0 = 'd3r_models/techdoor1/'
def material(n, tex, d=None, tint=None):
    return DIR+n+'\n{\n\tnoDisplacement\t// the shape is in the mesh\n\tbumpmap\t\t%s%s_n.tga\n\t{\n\t\tblend\tdiffusemap\n\t\tmap\t\t%s%s_d.tga\n%s\t}\n\tpbrMap\t\t%s%s_orm.tga\n%s}\n\n' % (T0, tex, T0, d or tex, ''.join('\t\t%s\t%g\n' % x for x in zip(('red', 'green', 'blue'), tint)) if tint else '', T0, tex, '\t{\n\t\tblend\tadd\n\t\tmap\t\t%s%s_glow.tga\n\t}\n' % (T0, tex) if tex == 'techdr1frame' else '')
# The engine keeps the first definition of a material, so the file name must sort before the game's own .mtr files.
m = '// D3R models: techdoor1. Named to be read before the game\'s mapobjects.mtr, so these definitions win and the skins keep working.\n\n'
for n, t in (('techdr1frame', None), ('techdr1frame_red', None), ('techdr1frame_mcu', (.86, .9, .78)), ('techdr1frame_cop', (.72, .72, .74)), ('sotechdr1frame', (1, .95, .86))): m += material(n, 'techdr1frame', None, t)
for n, t in (('techdr1lft', None), ('techdr1lft_cop', (.8, .8, .82)), ('sotechdr1lft', (1, .95, .86))): m += material(n, 'techdr1lft', None, t)
for v in ('', '_blu', '_red', '_grn', '_mcu', '_cop'): m += material('techdr1rt'+v, 'techdr1rt', 'techdr1rt'+v)
m += material('sotechdr1rt', 'techdr1rt', 'techdr1rtso')
open(OUT+'/materials/00_d3r_techdoor1.mtr', 'w').write(m)
