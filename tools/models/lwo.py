# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes LightWave models the way Doom 3 reads them, with their own shading normals."""
import struct
import numpy as np

COLOURS = {}   # material -> colour of its surface, for effects that read vertex colours

def write(path, surfaces, colours=None):
    """surfaces: (material, positions, normals, uv with v pointing up, triangles counter-clockwise from outside).
    A surface called textures/common/collision, if there is one, is all the engine collides with.
    colours: for each surface red, green, blue and alpha of every point, 0 to 1"""
    vx = lambda i: struct.pack('>H', i) if i < 0xff00 else struct.pack('>I', i | 0xff000000)
    s0 = lambda s: (lambda b: b+b'\0'*(len(b) & 1))(s.encode()+b'\0')
    chunk = lambda t, d: t+struct.pack('>I', len(d))+d+b'\0'*(len(d) & 1); sub = lambda t, d: t+struct.pack('>H', len(d))+d+b'\0'*(len(d) & 1)
    tags = list(dict.fromkeys(s[0] for s in surfaces)); P, N, U, T, G = [], [], [], [], []; k = 0
    for m, p, n, u, t in surfaces: P.append(p); N.append(n); U.append(u); T.append(np.asarray(t)+k); G += [tags.index(m)]*len(t); k += len(p)
    P, N, U, T = (np.concatenate(x) for x in (P, N, U, T)); idx = [vx(i) for i in range(len(P))]
    pts = P[:, [0, 2, 1]].astype('>f4').tobytes(); UU = U.astype('>f4').tobytes(); NN = N[:, [0, 2, 1]].astype('>f4').tobytes()   # the file swaps y and z
    pol = b''.join(struct.pack('>H', 3)+idx[a]+idx[c]+idx[b] for a, b, c in T.tolist()); tag = b''.join(vx(i)+struct.pack('>H', g) for i, g in enumerate(G))
    uvm = b'TXUV'+struct.pack('>H', 2)+s0('UVMap')+b''.join(idx[i]+UU[8*i:8*i+8] for i in range(k)); nrm = b'NORM'+struct.pack('>H', 3)+s0('Normals')+b''.join(idx[i]+NN[12*i:12*i+12] for i in range(k))
    CC = np.concatenate(colours).astype('>f4').tobytes() if colours else b''; rgba = chunk(b'VMAP', b'RGBA'+struct.pack('>H', 4)+s0('Colours')+b''.join(idx[i]+CC[16*i:16*i+16] for i in range(k))) if colours else b''
    lo, hi = P.min(0)[[0, 2, 1]], P.max(0)[[0, 2, 1]]
    body = b'LWO2'+chunk(b'TAGS', b''.join(map(s0, tags)))+chunk(b'LAYR', struct.pack('>HH3f', 0, 0, 0, 0, 0)+s0(''))+chunk(b'PNTS', pts)+chunk(b'BBOX', np.concatenate([lo, hi]).astype('>f4').tobytes())+chunk(b'VMAP', uvm)+chunk(b'VMAP', nrm)+rgba+chunk(b'POLS', b'FACE'+pol)+chunk(b'PTAG', b'SURF'+tag)
    for m in tags: body += chunk(b'SURF', s0(m)+s0('')+sub(b'COLR', struct.pack('>3fH', *COLOURS.get(m, (1, 1, 1)), 0))+sub(b'SMAN', struct.pack('>f', 0 if 'collision' in m else .7)))
    open(path, 'wb').write(chunk(b'FORM', body))

def read(b):
    """points and faces (point indexes, material, uv with v pointing up) of a LightWave file, in the game's axes"""
    def vx(j): return (struct.unpack_from('>I', b, j)[0] & 0xffffff, j+4) if b[j] == 255 else (struct.unpack_from('>H', b, j)[0], j+2)
    def s0(j): e = b.index(0, j); n = e+1-j; return b[j:e].decode('latin-1'), j+n+(n & 1)
    i = 12; tags, pts, pols, ptag, uv, cut = [], [], [], {}, {}, {}; layers = 0   # the game draws the first layer only
    while i+8 <= len(b):
        t = b[i:i+4]; j = i+8; e = j+struct.unpack_from('>I', b, i+4)[0]; i = e+(e-j & 1)
        if t == b'LAYR': layers += 1
        if layers > 1: continue
        if t == b'TAGS':
            while j < e: s, j = s0(j); tags.append(s)
        elif t == b'PNTS': pts = [struct.unpack_from('>3f', b, k) for k in range(j, e, 12)]
        elif t == b'POLS':
            j += 4
            while j < e:
                c = struct.unpack_from('>H', b, j)[0] & 1023; j += 2; v = []
                for _ in range(c): x, j = vx(j); v.append(x)
                pols.append(v)
        elif t == b'PTAG' and b[j:j+4] == b'SURF':
            j += 4
            while j < e: p, j = vx(j); ptag[p] = struct.unpack_from('>H', b, j)[0]; j += 2
        elif t in (b'VMAP', b'VMAD'):
            kind, dim = b[j:j+4], struct.unpack_from('>H', b, j+4)[0]; _, j = s0(j+6)
            while j < e:
                v, j = vx(j); p = None
                if t == b'VMAD': p, j = vx(j)
                x = struct.unpack_from('>%df' % dim, b, j); j += 4*dim
                if kind == b'TXUV': (uv if p is None else cut)[v if p is None else (p, v)] = x
    return [(p[0], p[2], p[1]) for p in pts], [(f, tags[ptag.get(n, 0)], [cut.get((n, v), uv.get(v, (0., 0.))) for v in f]) for n, f in enumerate(pols)]

def parts(b):
    """what write() was given, read back from a file it wrote; the collision surface stays among the parts"""
    vx = lambda j: (struct.unpack_from('>I', b, j)[0] & 0xffffff, j+4) if b[j] == 255 else (struct.unpack_from('>H', b, j)[0], j+2)
    i, tags, V, tris, mat = 12, [], {}, [], []
    while i+8 <= len(b):
        t, n = b[i:i+4], struct.unpack_from('>I', b, i+4)[0]; j = i+8; e = j+n; i = e+(n & 1)
        if t == b'TAGS': tags = [x.decode() for x in b[j:e].replace(b'\0\0', b'\0').split(b'\0') if x]
        elif t == b'PNTS': V['P'] = np.frombuffer(b, '>f4', n//4, j).reshape(-1, 3)[:, [0, 2, 1]].astype('f8')
        elif t == b'VMAP' and b[j:j+4] in (b'TXUV', b'NORM'):
            kind, d = b[j:j+4], struct.unpack_from('>H', b, j+4)[0]; j = b.index(b'\0', j+6)+1; j += j & 1; o = np.zeros((len(V['P']), d))
            while j < e: v, j = vx(j); o[v] = struct.unpack_from('>%df' % d, b, j); j += 4*d
            V[kind] = o
        elif t == b'POLS':
            j += 4
            while j < e: x, j = vx(j+2); y, j = vx(j); z, j = vx(j); tris.append((x, z, y))
        elif t == b'PTAG':
            j += 4
            while j < e: _, j = vx(j); mat.append(struct.unpack_from('>H', b, j)[0]); j += 2
    out = []; N = V[b'NORM'][:, [0, 2, 1]]; tris, mat = np.array(tris), np.array(mat)
    for k, m in enumerate(tags):
        u, inv = np.unique(tris[mat == k], return_inverse=True); out.append((m, V['P'][u], N[u], V[b'TXUV'][u], inv.reshape(-1, 3)))
    return out

def colours(b):
    """the vertex colours of a LightWave file as the game sees them: a function of polygon, point and material"""
    def vx(j): return (struct.unpack_from('>I', b, j)[0] & 0xffffff, j+4) if b[j] == 255 else (struct.unpack_from('>H', b, j)[0], j+2)
    i = 12; layers = 0; of, cut, surf = {}, {}, {}
    while i+8 <= len(b):
        t = b[i:i+4]; j = i+8; e = j+struct.unpack_from('>I', b, i+4)[0]; i = e+(e-j & 1)
        if t == b'LAYR': layers += 1
        if t == b'SURF':
            n = b.index(0, j); s = b[j:n].decode('latin-1'); j = n+1+(n+1-j & 1); n = b.index(0, j); j = n+1+(n+1-j & 1)
            while j+6 <= e:
                z = struct.unpack_from('>H', b, j+4)[0]
                if b[j:j+4] == b'COLR': surf[s] = struct.unpack_from('>3f', b, j+6)+(1.,)
                j += 6+z+(z & 1)
        if t in (b'VMAP', b'VMAD') and b[j:j+4] == b'RGBA' and layers < 2:
            n = b.index(0, j+6); j = n+1+(n+1-j & 1)
            while j < e:
                v, j = vx(j); p = None
                if t == b'VMAD': p, j = vx(j)
                (of if p is None else cut)[v if p is None else (p, v)] = struct.unpack_from('>4f', b, j); j += 16
    return lambda p, v, material: cut.get((p, v), of.get(v, surf.get(material, (1., 1., 1., 1.))))

def box(lo, hi):
    """collision box"""
    c = np.array([[x, y, z] for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])], 'f8')
    q = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]; return c, np.array([t for a, b, d, e in q for t in ((a, b, d), (a, d, e))])

def prism(w, c, z0, z1):
    """collision of a square block with cut corners: half width w, corner cut c"""
    o = [(w, -w+c), (w, w-c), (w-c, w), (-w+c, w), (-w, w-c), (-w, -w+c), (-w+c, -w), (w-c, -w)]; P = np.array([(x, y, z) for z in (z0, z1) for x, y in o], 'f8')
    T = [(0, i+1, i) for i in range(1, 7)]+[(8, 8+i, 9+i) for i in range(1, 7)]
    for i in range(8): j = (i+1) % 8; T += [(i, j, j+8), (i, j+8, i+8)]
    return P, np.array(T)

def wedge(poly, x0, x1):
    """collision of a convex side view: (y,z) points, counter-clockwise seen from +x"""
    n = len(poly); P = np.array([(x, y, z) for x in (x0, x1) for y, z in poly], 'f8'); T = [(0, i+1, i) for i in range(1, n-1)]+[(n, n+i, n+i+1) for i in range(1, n-1)]
    for i in range(n): j = (i+1) % n; T += [(i, j, j+n), (i, j+n, i+n)]
    return P, np.array(T)

def slab(poly, y0, y1):
    """collision of a convex front view: (x,z) points, counter-clockwise seen from -y"""
    P, T = wedge(poly, -y1, -y0); return np.stack([P[:, 1], -P[:, 0], P[:, 2]], 1), T

def column(poly, z0, z1):
    """collision of a convex floor plan: (x,y) points, counter-clockwise seen from above"""
    n = len(poly); P = np.array([(x, y, z) for z in (z0, z1) for x, y in poly], 'f8'); T = [(0, i+1, i) for i in range(1, n-1)]+[(n, n+i, n+i+1) for i in range(1, n-1)]
    for i in range(n): j = (i+1) % n; T += [(i, j, j+n), (i, j+n, i+n)]
    return P, np.array(T)

def tapered(rings):
    """one convex collision block out of rectangles on top of each other: (half width along x, half width along y, z) from the bottom up"""
    P = np.array([(x*u, y*v, z) for x, y, z in rings for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1))], 'f8'); n = len(P); T = [(0, 2, 1), (0, 3, 2), (n-4, n-3, n-2), (n-4, n-2, n-1)]
    for k in range(0, n-4, 4):
        for i in range(4): j = (i+1) % 4; T += [(k+i, k+j, k+j+4), (k+i, k+j+4, k+i+4)]
    return P, np.array(T)

def hull_size(solids):
    """points, edges and faces of a collision shape, triangles in one plane counted as one face like the engine does.
    Things that fall and roll may have 32, 32 and 16 at most: idMoveable refuses more and the level does not load."""
    _, P, _, _, T = collision(solids); key = {}; at = np.array([key.setdefault(tuple(p), len(key)) for p in np.round(P, 3).tolist()]); side = {}
    n = np.cross(P[T[:, 1]]-P[T[:, 0]], P[T[:, 2]]-P[T[:, 0]]); n /= np.linalg.norm(n, axis=1, keepdims=True); group = list(range(len(T)))
    def top(a):
        while group[a] != a: a = group[a]
        return a
    for k, t in enumerate(at[T]):
        for a, b in zip(t, np.roll(t, -1)): side.setdefault((min(a, b), max(a, b)), []).append(k)
    flat = {e for e, f in side.items() if len(f) == 2 and n[f[0]] @ n[f[1]] > .9999}
    for e in flat: group[top(side[e][0])] = top(side[e][1])
    return len(key), len(side)-len(flat), len({top(k) for k in range(len(T))})

def solid(s):
    """points and triangles of one solid, see collision"""
    p, t = {'column': column, 'slab': slab, 'tapered': tapered}[s[0]](*s[1:]) if isinstance(s[0], str) else {2: box, 3: wedge, 4: prism}[len(s)](*s)
    # the game only collides with the front of a face: an outline drawn clockwise would give a solid that is open from outside
    return p, t if np.einsum('ij,ij->', p[t[:, 0]], np.cross(p[t[:, 1]], p[t[:, 2]])) > 0 else t[:, ::-1]

def collision(solids):
    """solids: boxes (lower, upper corner), prisms (w, c, z0, z1), wedges (side view, x0, x1), ('column', floor plan, z0, z1), ('slab', front view, y0, y1) or ('tapered', rings)"""
    P, T, k = [], [], 0
    for s in solids: p, t = solid(s); P.append(p); T.append(t+k); k += len(p)
    P, T = np.concatenate(P), np.concatenate(T); return 'textures/common/collision', P, np.tile([0., 0, 1], (len(P), 1)), np.zeros((len(P), 2)), T

def quad(material, a, b, c, d, uv=((0, 0), (1, 0), (1, 1), (0, 1))):
    """flat panel for a gui screen or a light, corners counter-clockwise from outside"""
    P = np.array([a, b, c, d], 'f8'); n = np.cross(P[1]-P[0], P[2]-P[0]); return material, P, np.tile(n/np.linalg.norm(n), (4, 1)), np.array(uv, 'f8'), np.array([[0, 1, 2], [0, 2, 3]])
