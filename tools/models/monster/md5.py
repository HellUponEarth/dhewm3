# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Doom 3 .md5mesh / .md5anim reading, posing and writing with numpy."""
import re
import numpy as np

NUM = re.compile(r'-?\d+\.?\d*(?:[eE][-+]?\d+)?')

def nums(s): return [float(x) for x in NUM.findall(s)]

def full_quat(v):
    """x y z -> x y z w, with the sign the engine uses for w"""
    v = np.asarray(v, 'f8'); return np.concatenate([v, -np.sqrt(np.maximum(0, 1-(v*v).sum(-1, keepdims=True)))], -1)

def rotate(q, v):
    u, w = q[..., :3], q[..., 3:]; t = 2*np.cross(u, v); return v+w*t+np.cross(u, t)

def multiply(a, b):
    av, aw, bv, bw = a[..., :3], a[..., 3:], b[..., :3], b[..., 3:]
    return np.concatenate([aw*bv+bw*av+np.cross(av, bv), aw*bw-(av*bv).sum(-1, keepdims=True)], -1)

class Mesh:
    """joints (name, parent, pos, quat) and surfaces with verts, tris and weights"""
    def __init__(self, path=None, text=None):
        text = text or open(path).read(); text = text.replace('\r', ''); head, *blocks = re.split(r'\nmesh \{', text); self.command = re.search(r'commandline "([^"]*)"', head)[1]
        rows = re.findall(r'"([^"]*)"\s+(-?\d+)\s+(\(.*?\)\s*\(.*?\))', head[head.index('joints {'):])
        self.names = [r[0] for r in rows]; self.parents = [int(r[1]) for r in rows]
        v = np.array([nums(r[2]) for r in rows]); self.pos, self.quat = v[:, :3], full_quat(v[:, 3:]); self.surfs = []
        for b in blocks:
            # vert: u v first count, tri: a b c, weight: joint bias x y z
            get = lambda k: np.array([nums(x)[1:] for x in re.findall(r'\n\s*%s (\d+ .*)' % k, b)])
            self.surfs.append(dict(shader=re.search(r'shader "([^"]*)"', b)[1], vert=get('vert'), tri=get('tri').astype(int), weight=get('weight')))

    def skin(self, s, pos=None, quat=None):
        """vertex positions of a surface in the given pose (default: bind pose)"""
        pos = self.pos if pos is None else pos; quat = self.quat if quat is None else quat; w = s['weight']; j = w[:, 0].astype(int)
        p = (rotate(quat[j], w[:, 2:])+pos[j])*w[:, 1:2]; first, count = s['vert'][:, 2].astype(int), s['vert'][:, 3].astype(int)
        owner = np.repeat(np.arange(len(first)), count); take = np.concatenate([np.arange(a, a+n) for a, n in zip(first, count)])
        out = np.zeros((len(first), 3)); np.add.at(out, owner, p[take]); return out

    def dense_weights(self, s):
        """verts x joints matrix"""
        W = np.zeros((len(s['vert']), len(self.names)))
        for i, (a, n) in enumerate(s['vert'][:, 2:4].astype(int)): np.add.at(W[i], s['weight'][a:a+n, 0].astype(int), s['weight'][a:a+n, 1])
        return W/W.sum(1, keepdims=True)

    def write(self, path, surfs, note):
        """surfs: (shader, positions, uv with v pointing down, tris, dense weights)"""
        f = lambda *a: ' '.join('%.10g' % round(float(x), 8) for x in a)
        with open(path, 'w', newline='\n') as o:
            o.write('MD5Version 10\ncommandline "%s"\n\nnumJoints %d\nnumMeshes %d\n\njoints {\n' % (note, len(self.names), len(surfs)))
            for n, p, x, q in zip(self.names, self.parents, self.pos, self.quat): o.write('\t"%s"\t%d ( %s ) ( %s )\n' % (n, p, f(*x), f(*q[:3])))
            o.write('}\n')
            for shader, P, UV, T, W in surfs:
                vi, ji = np.nonzero(W); w = W[vi, ji]; count = np.bincount(vi, minlength=len(P)); first = np.cumsum(count)-count
                conj = self.quat[ji]*np.array([-1, -1, -1, 1]); local = rotate(conj, P[vi]-self.pos[ji])
                o.write('\nmesh {\n\tshader "%s"\n\n\tnumverts %d\n' % (shader, len(P)))
                o.writelines('\tvert %d ( %s ) %d %d\n' % (i, f(*UV[i]), first[i], count[i]) for i in range(len(P)))
                o.write('\n\tnumtris %d\n' % len(T)); o.writelines('\ttri %d %d %d %d\n' % (i, *t) for i, t in enumerate(T))
                o.write('\n\tnumweights %d\n' % len(w)); o.writelines('\tweight %d %d %s ( %s )\n' % (i, ji[i], f(w[i]), f(*local[i])) for i in range(len(w)))
                o.write('}\n')

def read_anim(path):
    """list of (pos, quat) in model space, one per frame"""
    t = open(path).read(); block = lambda k: re.search(k+r' \{(.*?)\n\}', t, re.S)[1]
    H = [[int(x) for x in m] for m in re.findall(r'"[^"]*"\s+(-?\d+) (\d+) (\d+)', block('hierarchy'))]
    base = np.array([nums(x) for x in block('baseframe').strip().split('\n')]); out = []
    for fr in re.findall(r'\nframe \d+ \{(.*?)\n\}', t, re.S):
        c = nums(fr); pos, quat = np.zeros((len(H), 3)), np.zeros((len(H), 4))
        for j, (parent, flags, start) in enumerate(H):
            v = base[j].copy(); k = start
            for bit in range(6):
                if flags >> bit & 1: v[bit] = c[k]; k += 1
            p, q = v[:3], full_quat(v[3:])
            if parent >= 0: p = rotate(quat[parent], p)+pos[parent]; q = multiply(quat[parent], q)
            pos[j], quat[j] = p, q
        out.append((pos, quat))
    return out
