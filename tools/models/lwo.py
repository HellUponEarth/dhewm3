"""Writes LightWave models the way Doom 3 reads them, with their own shading normals."""
import struct
import numpy as np

COLOURS = {}   # material -> colour of its surface, for effects that read vertex colours

def write(path, surfaces):
    """surfaces: (material, positions, normals, uv with v pointing up, triangles counter-clockwise from outside).
    A surface called textures/common/collision, if there is one, is all the engine collides with."""
    vx = lambda i: struct.pack('>H', i) if i < 0xff00 else struct.pack('>I', i | 0xff000000)
    s0 = lambda s: (lambda b: b+b'\0'*(len(b) & 1))(s.encode()+b'\0')
    chunk = lambda t, d: t+struct.pack('>I', len(d))+d+b'\0'*(len(d) & 1); sub = lambda t, d: t+struct.pack('>H', len(d))+d+b'\0'*(len(d) & 1)
    tags = list(dict.fromkeys(s[0] for s in surfaces)); P, N, U, T, G = [], [], [], [], []; k = 0
    for m, p, n, u, t in surfaces: P.append(p); N.append(n); U.append(u); T.append(np.asarray(t)+k); G += [tags.index(m)]*len(t); k += len(p)
    P, N, U, T = (np.concatenate(x) for x in (P, N, U, T)); idx = [vx(i) for i in range(len(P))]
    pts = P[:, [0, 2, 1]].astype('>f4').tobytes(); UU = U.astype('>f4').tobytes(); NN = N[:, [0, 2, 1]].astype('>f4').tobytes()   # the file swaps y and z
    pol = b''.join(struct.pack('>H', 3)+idx[a]+idx[c]+idx[b] for a, b, c in T.tolist()); tag = b''.join(vx(i)+struct.pack('>H', g) for i, g in enumerate(G))
    uvm = b'TXUV'+struct.pack('>H', 2)+s0('UVMap')+b''.join(idx[i]+UU[8*i:8*i+8] for i in range(k)); nrm = b'NORM'+struct.pack('>H', 3)+s0('Normals')+b''.join(idx[i]+NN[12*i:12*i+12] for i in range(k))
    lo, hi = P.min(0)[[0, 2, 1]], P.max(0)[[0, 2, 1]]
    body = b'LWO2'+chunk(b'TAGS', b''.join(map(s0, tags)))+chunk(b'LAYR', struct.pack('>HH3f', 0, 0, 0, 0, 0)+s0(''))+chunk(b'PNTS', pts)+chunk(b'BBOX', np.concatenate([lo, hi]).astype('>f4').tobytes())+chunk(b'VMAP', uvm)+chunk(b'VMAP', nrm)+chunk(b'POLS', b'FACE'+pol)+chunk(b'PTAG', b'SURF'+tag)
    for m in tags: body += chunk(b'SURF', s0(m)+s0('')+sub(b'COLR', struct.pack('>3fH', *COLOURS.get(m, (1, 1, 1)), 0))+sub(b'SMAN', struct.pack('>f', 0 if 'collision' in m else .7)))
    open(path, 'wb').write(chunk(b'FORM', body))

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

def collision(solids):
    """solids: boxes (lower, upper corner), prisms (w, c, z0, z1) or wedges (side view, x0, x1)"""
    P, T, k = [], [], 0
    for s in solids: p, t = {2: box, 3: wedge, 4: prism}[len(s)](*s); P.append(p); T.append(t+k); k += len(p)
    P, T = np.concatenate(P), np.concatenate(T); return 'textures/common/collision', P, np.tile([0., 0, 1], (len(P), 1)), np.zeros((len(P), 2)), T

def quad(material, a, b, c, d, uv=((0, 0), (1, 0), (1, 1), (0, 1))):
    """flat panel for a gui screen or a light, corners counter-clockwise from outside"""
    P = np.array([a, b, c, d], 'f8'); n = np.cross(P[1]-P[0], P[2]-P[0]); return material, P, np.tile(n/np.linalg.norm(n), (4, 1)), np.array(uv, 'f8'), np.array([[0, 1, 2], [0, 2, 3]])
