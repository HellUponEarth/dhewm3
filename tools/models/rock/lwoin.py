# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Reads a LightWave model of the game into loose triangles, the way the engine sees it."""
import struct
import numpy as np

def _vx(b, i): return (struct.unpack('>H', b[i:i+2])[0], i+2) if b[i] != 255 else (struct.unpack('>I', b[i:i+4])[0] & 0xffffff, i+4)

def read(d, reds=None):
    """bytes of the file -> {material: (V (n,3,3), UV (n,3,2) with v pointing up, N (n,3,3), colour)}, triangles counter-clockwise from outside.
    reds: a dictionary that gets the red of the vertex colours for each material, (n,3)"""
    assert d[:4] == b'FORM' and d[8:12] == b'LWO2'; i, pts, tags, pol, ptag, vm, vmad, surf, nm, pb, lb = 12, [], [], [], {}, {}, {}, {}, {}, 0, 0; red = {}
    while i < len(d)-8:
        t, n = d[i:i+4], struct.unpack('>I', d[i+4:i+8])[0]; b = d[i+8:i+8+n]; i += 8+n+(n & 1)
        if t == b'TAGS': tags = [x.decode() for x in b.split(b'\0') if x]
        elif t == b'PNTS': pb = len(pts); pts += np.frombuffer(b, '>f4').reshape(-1, 3).tolist()
        elif t in (b'VMAP', b'VMAD') and b[:4] in (b'TXUV', b'NORM', b'RGBA'):
            dim = struct.unpack('>H', b[4:6])[0]; j = b.index(b'\0', 6)+1; j += j & 1
            while j < len(b):
                a, j = _vx(b, j); q = None
                if t == b'VMAD': q, j = _vx(b, j)
                v3 = struct.unpack('>%df' % dim, b[j:j+4*dim]); v = v3[:2]; j += 4*dim
                if b[:4] == b'RGBA': red[pb+a] = v3[0]
                elif b[:4] == b'NORM': nm[pb+a] = v3
                elif q is None: vm[pb+a] = v
                else: vmad[lb+q, pb+a] = v
        elif t == b'POLS' and b[:4] == b'FACE':
            j, lb = 4, len(pol)
            while j < len(b):
                k = struct.unpack('>H', b[j:j+2])[0] & 1023; j += 2; f = []
                for _ in range(k): a, j = _vx(b, j); f.append(pb+a)
                pol.append(f)
        elif t == b'PTAG' and b[:4] == b'SURF':
            j = 4
            while j < len(b): a, j = _vx(b, j); ptag[lb+a] = struct.unpack('>H', b[j:j+2])[0]; j += 2
        elif t == b'SURF':
            j = b.index(b'\0')+1; name = b[:j-1].decode(); j += j & 1; j = b.index(b'\0', j)+1; j += j & 1; s = surf[name] = {}
            while j < len(b): k, m = b[j:j+4], struct.unpack('>H', b[j+4:j+6])[0]; s[k] = b[j+6:j+6+m]; j += 6+m+(m & 1)
    p = np.array(pts)[:, [0, 2, 1]]; o = {}
    for m in dict.fromkeys(ptag.values()):
        P, T = [], []
        for k, f in enumerate(pol):
            if ptag[k] != m: continue
            for j in range(1, len(f)-1):
                t = (f[0], f[j+1], f[j]); P.append(t); T.append([vmad.get((k, a), vm.get(a, (0, 0))) for a in t])
        P = np.array(P); V = p[P]; fn = np.cross(V[:, 1]-V[:, 0], V[:, 2]-V[:, 0]); ln = np.linalg.norm(fn, axis=1); ok = ln > 1e-9; P, V, T, fn = P[ok], V[ok], np.array(T)[ok], fn[ok]/ln[ok, None]
        s = surf.get(tags[m], {}); ang = struct.unpack('>f', s[b'SMAN'][:4])[0] if b'SMAN' in s else 0; N = np.repeat(fn[:, None], 3, 1); at = {}
        for x, y in np.ndindex(P.shape): at.setdefault(P[x, y], []).append(x)
        if ang > 0:
            for x, y in np.ndindex(P.shape): g = fn[at[P[x, y]]]; v = g[g @ fn[x] >= np.cos(ang)-1e-4].sum(0); N[x, y] = v/(np.linalg.norm(v)+1e-12)
        if nm: N = np.array([nm[a] for a in P.reshape(-1)])[:, [0, 2, 1]].reshape(-1, 3, 3)
        if reds is not None: reds[tags[m]] = np.array([red.get(a, 1.) for a in P.reshape(-1)]).reshape(-1, 3)
        o[tags[m]] = V, T, N, struct.unpack('>3f', s[b'COLR'][:12]) if b'COLR' in s else (1, 1, 1)
    return o
