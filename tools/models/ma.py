# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Reads and writes Maya scenes (.ma) the way the engine does (neo/renderer/Model_ma.cpp): triangles only, one material per mesh.
Resurrection of Evil's caves and hell are made of them, and the engine picks its reader by the file's ending, so a remade one has to be a Maya scene too."""
import re
import numpy as np

TOKEN = re.compile(r'"(?:[^"\\]|\\.)*"|;|[^\s;"]+')
WORD = re.compile(r'\.(vt|ed|pt|n|fc|clr|uvst)\b')

def numbers(t): return np.array([w for w in t.split() if re.match(r'^-?[\d.]', w)], 'f8')

def statements(t):
    """commands of the scene; a semicolon inside quotes ends nothing"""
    a = 0; q = False
    for m in re.finditer(r'"(?:[^"\\]|\\.)*"|;|//[^\n]*', t):
        if m[0] == ';': yield t[a:m.start()].strip(); a = m.end()
        elif m[0].startswith('//') and not t[a:m.start()].strip(): a = m.end()

def spin(a, k):
    s, c = np.sin(a), np.cos(a)
    return np.array([[[1, 0, 0], [0, c, s], [0, -s, c]], [[c, 0, -s], [0, 1, 0], [s, 0, c]], [[c, s, 0], [-s, c, 0], [0, 0, 1]]][k])

def read(data):
    """meshes as (material's picture, points, triangles, uv per corner with v up, colour per corner, normal per corner or None); triangles are clockwise from outside, as the engine wants them"""
    t = data.decode('latin-1'); nodes, order, wires, now = {}, [], [], None
    for s in statements(t):
        if s.startswith('createNode'):
            w = TOKEN.findall(s); f = lambda k: w[w.index(k)+1].strip('"') if k in w else None; now = dict(kind=w[1], name=f('-n'), parent=f('-p'), set=[]); nodes[now['name']] = now; order.append(now)
        elif s.startswith('connectAttr'):
            w = TOKEN.findall(s); a, b = w[1].strip('"'), w[2].strip('"'); wires.append((a.split('.', 1)+[''], b.split('.', 1)+[''])); now = None
        elif s.startswith('setAttr') and now: now['set'].append(s[7:].strip())
        elif s.startswith('select'): now = None
    link, picture, coat = {}, {}, {}
    for n in order:
        for s in n['set'] if n['kind'] == 'file' else []:
            if '.ftn' in s: picture[n['name']] = re.findall(r'"([^"]*)"', s)[-1]
    for (a, x, *_), (b, _, *_) in wires:
        if 'oc' in x and b in nodes and nodes[b]['kind'] in ('shadingEngine', 'lambert', 'phong', 'blinn'):
            if a in picture: link[b] = picture[a]
            elif a in nodes and nodes[a]['kind'] in ('shadingEngine', 'lambert', 'phong', 'blinn'): link.setdefault(b, ('node', a))
        if 'iog' in x: coat[a] = b
    def paint(n):
        for _ in range(9):
            k = link.get(n)
            if not isinstance(k, tuple): return k
            n = k[1]
    out = []
    for n in order:
        if n['kind'] != 'mesh': continue
        V = E = C = U = H = None; faces, uvs, cols, moves = [], [], [], []
        for s in n['set']:
            m = re.match(r'(?:-s (\d+) )?"([^"]*)"\s*(.*)', s, re.S)
            if not m or not WORD.search(m[2]) or 'uvsn' in m[2]: continue
            size, name, rest = int(m[1] or 0), m[2], m[3]; k = WORD.search(name)[1]; r = re.findall(r'\[(\d+)(?::(\d+))?\]', name); lo, hi = (int(r[-1][0]), int(r[-1][1] or r[-1][0])) if r else (0, -1)
            if k != 'fc': rest = re.sub(r'-type\s+"\w+"', '', rest)
            if k == 'fc':
                for f in re.split(r'\bf\s+(?=3)', rest)[1:]:
                    q = re.match(r'3\s+(-?\d+)\s+(-?\d+)\s+(-?\d+)', f); faces.append([int(x) for x in q.groups()]); u = re.search(r'\b(?:mu\s+\d+|mf)\s+3\s+(-?\d+)\s+(-?\d+)\s+(-?\d+)', f); c = re.search(r'\bfc\s+3\s+(-?\d+)\s+(-?\d+)\s+(-?\d+)', f)
                    uvs.append([int(x) for x in u.groups()] if u else [0]*3); cols.append([int(x) for x in c.groups()] if c else [-1]*3)
                continue
            if not r: continue
            w = dict(vt=3, ed=3, pt=3, n=3, clr=4, uvst=2)[k]; v = numbers(rest)[:(hi-lo+1)*w].reshape(-1, w)
            if k == 'pt': moves += [(lo+i, x) for i, x in enumerate(v)]; continue
            if k == 'uvst' and 'uvsp' not in name: continue
            a = dict(vt=V, ed=E, n=H, clr=C, uvst=U)[k]
            if a is None: a = np.zeros((max(size, hi+1), w))
            if len(a) <= hi: a = np.concatenate([a, np.zeros((hi+1-len(a), w))])
            a[lo:lo+len(v)] = v
            if k == 'vt': V = a
            elif k == 'ed': E = a
            elif k == 'n': H = a
            elif k == 'clr': C = a
            else: U = a
        if V is None or not faces: continue
        for i, x in moves:
            if i < len(V): V[i] += x
        turn = lambda p: np.stack([p[:, 0], -p[:, 2], p[:, 1]], 1); P = turn(V); e = E[:, :2].astype(int); f = np.array(faces); T = np.where(f < 0, e[np.where(f < 0, -f-1, f), 1], e[np.where(f < 0, 0, f), 0]); k = nodes.get(n['parent'])
        while k:
            g = {}
            for s in k['set']:
                m = re.match(r'"\.(t|r|s)"(?:\s+-type\s+"double3")?\s+(.*)', s, re.S)
                if m: g[m[1]] = numbers(m[2])[:3]
            x, y, z = g.get('s', np.ones(3)); P = P*[x, z, y]; a = np.radians(g.get('r', np.zeros(3)))   # Maya's height is its second number
            P = P @ spin(-a[0], 0).T @ spin(-a[1], 2).T @ spin(a[2], 1).T; x, y, z = g.get('t', np.zeros(3)); P = P+[x, -z, y]; k = nodes.get(k['parent'])
        c = np.array(cols); K = np.where((c < 0)[..., None], 1., C[np.maximum(c, 0)]) if C is not None else np.ones((len(T), 3, 4)); o = [0, 2, 1]
        out.append((paint(coat.get(n['name'])), P, T[:, o], (U if U is not None else np.zeros((1, 2)))[np.array(uvs)][:, o], K[:, o], None))
    return out

def write(path, surfaces, colours=None):
    """surfaces as lwo.write takes them: (material, points, normals, uv with v up, triangles counter-clockwise from outside)"""
    with open(path, 'w', newline='\n') as f:
        W = f.write; W('//Maya ASCII 6.0 scene\nrequires maya "6.0";\n'); row = lambda a, p='%.5g': ' '.join(p % x for x in a); names = []
        def block(name, a, w, kind='', p='%.6g'):
            for i in range(0, len(a), 250): q = a[i:i+250]; W('\tsetAttr %s"%s[%d:%d]"%s\n%s;\n' % ('-s %d ' % len(a) if not i else '', name, i, i+len(q)-1, kind, '\n'.join(row(x, p) for x in q)))
        for k, (m, P, N, U, T) in enumerate(surfaces):
            P, N, U, T = np.asarray(P, 'f8'), np.asarray(N, 'f8'), np.asarray(U, 'f8'), np.asarray(T); n = len(T); s = 'piece%d' % k; names.append((s, m)); back = lambda p: np.stack([p[:, 0], p[:, 2], -p[:, 1]], 1)
            W('createNode transform -n "%s";\ncreateNode mesh -n "%sShape" -p "%s";\n' % (s, s, s)); block('.uvst[0].uvsp', U, 2, ' -type "float2"'); 
            if colours is not None: block('.clr', np.asarray(colours[k]), 4, '', '%.4g')
            block('.vt', back(P), 3); e = np.stack([T, np.roll(T, -1, 1), np.zeros_like(T)], 2).reshape(-1, 3); block('.ed', e, 3, '', '%d'); block('.n', back(N)[T].reshape(-1, 3), 3, ' -type "float3"', '%.4g')   # hard edges: every corner brings its own normal
            c = np.arange(3*n).reshape(-1, 3)
            for i in range(0, n, 250): W('\tsetAttr %s".fc[%d:%d]" -type "polyFaces"\n' % ('-s %d ' % n if not i else '', i, min(n, i+250)-1)+'\n'.join('f 3 %d %d %d mu 0 3 %d %d %d' % (*c[j], *T[j])+(' fc 3 %d %d %d' % tuple(T[j]) if colours is not None else '') for j in range(i, min(n, i+250)))+';\n')
        for k, (s, m) in enumerate(names): W('createNode shadingEngine -n "coat%d";\ncreateNode lambert -n "paint%d";\ncreateNode file -n "picture%d";\n\tsetAttr ".ftn" -type "string" "//purgatory/doom/base/%s.tga";\n' % (k, k, k, m.removesuffix('.tga')))
        for k, (s, m) in enumerate(names): W('connectAttr "picture%d.oc" "paint%d.c";\nconnectAttr "paint%d.oc" "coat%d.ss";\nconnectAttr "%sShape.iog" "coat%d.dsm" -na;\n' % (k, k, k, k, s, k))
