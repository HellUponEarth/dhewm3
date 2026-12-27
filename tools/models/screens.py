# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Keeps the screens of remade models readable. The game draws an ammo counter or a computer screen on a flat piece of the
model, so whatever the new shape puts in front of that piece hides it.

    python3 screens.py --d3r D3R --out zzz_d3r_screens.pk4

reads the packs (zz_d3r_*.pk4) and writes the repaired models into one small pack. Its name sorts last, so it wins. Delete it
when the packs themselves have been rebuilt. Guns: the shell is pressed back behind the counter. Props: the screen comes forward.
The result holds parts of id's guns: only for the player's own copy. Needs numpy."""
import argparse, glob, os, re, struct, zipfile
import numpy as np

SCREEN = re.compile(r'(textures/common/entitygui\d*|models/weapons/\w+/\w*(gui|screen)\w*)$', re.I)
UNSEEN = re.compile(r'textures/common/|flash', re.I)
GUN_DEEP, PROP_DEEP, GAP = .4, .8, .03     # what stands further out than this is meant to: a rim, a sight, a handle

def hits(o, d, P, T):
    """distances from the point o along d to the triangles"""
    a = P[T[:, 0]]; e1 = P[T[:, 1]]-a; e2 = P[T[:, 2]]-a; h = np.cross(d, e2); det = (e1*h).sum(1); ok = abs(det) > 1e-12; inv = np.where(ok, 1/np.where(ok, det, 1), 0)
    s = o-a; u = (s*h).sum(1)*inv; q = np.cross(s, e1); v = q@d*inv; t = (e2*q).sum(1)*inv; return t[ok & (u >= 0) & (v >= 0) & (u+v <= 1)]

def cover(quad, n, shell, deep, nx=32, ny=16):
    """how far the shell stands in front of each place of the screen (0 = free)"""
    P, T = shell; o, x, y = quad; C = np.zeros((ny, nx))
    near = np.abs((P-o-(x+y)/2)@n) < deep*4; T = T[near[T].any(1)]
    for j in range(ny):
        for i in range(nx):
            h = hits(o+x*(i+.5)/nx+y*(j+.5)/ny, n, P, T); h = h[(h > -1e-3) & (h < deep)]
            if len(h): C[j, i] = max(h.max(), 1e-3)
    return C

def quad_of(P, T):
    """corner, two sides and the direction the screen faces (clockwise triangles are seen from the front)"""
    n = -np.cross(P[T[0, 1]]-P[T[0, 0]], P[T[0, 2]]-P[T[0, 0]]); n /= np.linalg.norm(n); P = np.unique(P[T[:2]].reshape(-1, 3).round(5), axis=0)
    o = P[0]; d = np.linalg.norm(P-o, axis=1); a = np.argsort(d); return (o, P[a[1]]-o, P[a[2]]-o), n

# guns: .md5mesh, where a vertex hangs on one or more bones
def gun(text):
    head = text.split('mesh {')[0]; R = []; at = []
    for t, q in re.findall(r'"[^"]*"\s+-?\d+\s+\(([^)]*)\)\s*\(([^)]*)\)', head):
        x, y, z = q = np.array(q.split(), float); w = -np.sqrt(max(0, 1-q@q)); at.append(np.array(t.split(), float))
        R.append(np.array([[1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w)], [2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w)], [2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y)]]))
    R, at = np.array(R), np.array(at); parts = text.split('mesh {'); M = []; WT = re.compile(r'(weight\s+\d+\s+)(\d+)(\s+)(\S+)(\s+\()\s*(\S+)\s+(\S+)\s+(\S+)\s*\)')
    for m in parts[1:]:
        V = np.array(re.findall(r'vert\s+\d+\s+\([^)]*\)\s+(\d+)\s+(\d+)', m), int); T = np.array(re.findall(r'tri\s+\d+\s+(\d+)\s+(\d+)\s+(\d+)', m), int)
        W = [(int(g[1]), float(g[3]), [float(c) for c in g[5:8]]) for g in WT.findall(m)]; J = np.array([w[0] for w in W]); B = np.array([w[1] for w in W]); L = np.array([w[2] for w in W])
        own = np.repeat(np.arange(len(V)), V[:, 1]); idx = np.concatenate([np.arange(a, a+c) for a, c in V]); P = np.zeros((len(V), 3)); np.add.at(P, own, (np.einsum('nij,nj->ni', R[J[idx]], L[idx])+at[J[idx]])*B[idx, None])
        M.append(dict(name=re.search(r'shader\s+"([^"]*)"', m).group(1), P=P, T=T, J=J, L=L, own=own, idx=idx, text=m, moved=False))
    note = []
    for g in M:
        if not SCREEN.match(g['name']): continue
        (o, x, y), n = quad_of(g['P'], g['T']); shells = [m for m in M if m is not g and not UNSEEN.search(m['name']) and not SCREEN.match(m['name']) and '/player/' not in m['name']]; before = 0
        for m in shells:
            now = (cover((o, x, y), n, (m['P'], m['T']), GUN_DEEP) > 0).mean(); before += now
            if now < .01: continue
            for _ in range(6):
                P, T = m['P'], m['T']; r = P-o; u, v, h = r@x/(x@x), r@y/(y@y), r@n; e = GAP
                over = (u > -e) & (u < 1+e) & (v > -e) & (v < 1+e) & (h > -GAP) & (h < GUN_DEEP)
                if not over.any(): break
                # every point goes straight back. The one that moves takes its bones' share along
                D = np.zeros_like(P); D[over] = -(h[over]+GAP)[:, None]*n; P += D; m['moved'] = True
                k = m['idx']; m['L'][k] += np.einsum('nji,nj->ni', R[m['J'][k]], D[m['own']])
        after = sum((cover((o, x, y), n, (m['P'], m['T']), GUN_DEEP) > 0).mean() for m in shells); note.append('%s covered %.0f%% -> %.0f%%' % (g['name'], before*100, after*100))
    out = [parts[0]]
    for m in M:
        it = iter(m['L']); out.append(WT.sub(lambda g: '%s%s%s%s%s %.8f %.8f %.8f )' % (*g.groups()[:5], *next(it)), m['text']) if m['moved'] else m['text'])
    return 'mesh {'.join(out), note, any(m['moved'] for m in M)

# props: .lwo, y and z swapped against the game
def prop(data):
    data = bytearray(data); p = 12; tags = []; polys = []; tag = {}; at = None
    def index(o): v = struct.unpack_from('>H', data, o)[0]; return (v, o+2) if v < 0xff00 else (struct.unpack_from('>I', data, o)[0] & 0xffffff, o+4)
    while p+8 <= len(data):
        kind, size = bytes(data[p:p+4]), struct.unpack_from('>I', data, p+4)[0]; b = p+8; end = b+size
        if kind == b'TAGS': tags = [t.decode('latin1') for t in bytes(data[b:end]).split(b'\0') if t]
        elif kind == b'PNTS':
            if at is not None: return None, ['more than one layer, left alone'], False
            at = b; P = np.frombuffer(bytes(data[b:end]), '>f4').reshape(-1, 3).astype(float)[:, [0, 2, 1]]
        elif kind == b'POLS' and data[b:b+4] == b'FACE':
            o = b+4
            while o < end:
                c = struct.unpack_from('>H', data, o)[0] & 0x3ff; o += 2; q = []
                for _ in range(c): v, o = index(o); q.append(v)
                polys.append(q)
        elif kind == b'PTAG' and data[b:b+4] == b'SURF':
            o = b+4
            while o < end: v, o = index(o); tag[v] = struct.unpack_from('>H', data, o)[0]; o += 2
        p = end+(size & 1)
    S = {}
    for k, q in enumerate(polys): S.setdefault(tags[tag.get(k, 0)], []).extend([q[0], q[i-1], q[i]] for i in range(2, len(q)))
    S = {s: np.array(t) for s, t in S.items()}; note = []; changed = False; shells = [t for s, t in S.items() if not UNSEEN.search(s)]
    for s, T in S.items():
        if not SCREEN.match(s): continue
        for t in range(0, len(T), 2):       # one screen is two triangles
            (o, x, y), n = quad_of(P, T[t:t+2]); C = np.max([cover((o, x, y), n, (P, f), PROP_DEEP) for f in shells], axis=0)
            inner = C[2:-2, 3:-3]
            if (inner > 0).mean() < .01: continue
            up = C.max()+GAP; ids = np.unique(T[t:t+2])
            if any(np.isin(f, ids).any() for q, f in S.items() if q != s): note.append(s+' shares its corners, left alone'); continue
            P[ids] += n*up; changed = True; left = np.max([cover((o+n*up, x, y), n, (P, f), PROP_DEEP) for f in shells], axis=0); note.append('%s covered %.0f%% -> %.0f%%, %.2f units forward' % (s, (C > 0).mean()*100, (left > 0).mean()*100, up))
            for i in ids: struct.pack_into('>3f', data, at+12*int(i), *P[i][[0, 2, 1]])
    return bytes(data), note, changed

def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); a.add_argument('--d3r', required=True, help='folder with the packs'); a.add_argument('--out', required=True); a = a.parse_args(); last = {}
    for f in sorted(glob.glob(os.path.join(a.d3r, 'zz_d3r_*.pk4'))):
        z = zipfile.ZipFile(f); last.update({n: z for n in z.namelist() if re.search(r'/weapons/[^/]*_view/.*\.md5mesh$|/mapobjects/.*\.lwo$', n, re.I)})
    with zipfile.ZipFile(a.out, 'w', zipfile.ZIP_DEFLATED) as o:
        for n, z in sorted(last.items()):
            d = z.read(n)
            if n.endswith('md5mesh'): new, note, changed = gun(d.decode('latin1')); new = new.encode('latin1')
            elif b'entitygui' in d: new, note, changed = prop(d)
            else: continue
            if note: print(n, '; '.join(note), '(repaired)' if changed else '', flush=True)
            if changed: o.writestr(n, new)

if __name__ == '__main__': main()
