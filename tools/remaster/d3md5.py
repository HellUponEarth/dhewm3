# d3md5.py - reads and writes Doom 3 .md5mesh files, with the vector helpers the mesh tools share
#
# Copyright (C) 2026 the Dhewm3Enhanced contributors
# This program is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. See COPYING.txt.

import math
import os
import re


def _floats(s):
    return [float(x) for x in s.split()]


class Mesh:
    def __init__(self):
        self.shader = ""
        self.comment = ""
        self.verts = []    # (u, v, weightStart, weightCount)
        self.tris = []     # (a, b, c)
        self.weights = []  # (joint, bias, (x, y, z))


class Model:
    def __init__(self):
        self.header = []
        self.joints = []   # (name, parent, pos, quat xyz, comment)
        self.meshes = []


def quat_w(q):
    t = 1.0 - (q[0] * q[0] + q[1] * q[1] + q[2] * q[2])
    return 0.0 if t < 0.0 else -math.sqrt(t)


def quat_rotate(q, v, conj=False):
    x, y, z = q
    w = quat_w(q)
    if conj:
        x, y, z = -x, -y, -z
    # v' = v + 2w (q x v) + 2 q x (q x v)
    cx = y * v[2] - z * v[1]
    cy = z * v[0] - x * v[2]
    cz = x * v[1] - y * v[0]
    ccx = y * cz - z * cy
    ccy = z * cx - x * cz
    ccz = x * cy - y * cx
    return (v[0] + 2.0 * (w * cx + ccx), v[1] + 2.0 * (w * cy + ccy), v[2] + 2.0 * (w * cz + ccz))


def read_md5mesh(path):
    m = Model()
    mode = None
    cur = None
    with open(path, encoding="latin-1") as f:
        for raw in f:
            ln = raw.strip()
            if not ln:
                continue
            if mode is None:
                if ln.startswith("joints"):
                    mode = "joints"
                elif ln.startswith("mesh"):
                    cur = Mesh()
                    mode = "mesh"
                elif ln.startswith("MD5Version") or ln.startswith("commandline"):
                    m.header.append(ln)
                continue
            if mode == "joints":
                if ln.startswith("}"):
                    mode = None
                    continue
                mm = re.match(r'"([^"]*)"\s+(-?\d+)\s*\(([^)]*)\)\s*\(([^)]*)\)\s*(//.*)?', ln)
                m.joints.append((mm.group(1), int(mm.group(2)), tuple(_floats(mm.group(3))),
                                 tuple(_floats(mm.group(4))), mm.group(5) or ""))
                continue
            if ln.startswith("}"):
                m.meshes.append(cur)
                mode = None
                continue
            if ln.startswith("//"):
                cur.comment = ln
                continue
            key = ln.split(None, 1)[0]
            if key == "shader":
                cur.shader = re.search(r'"([^"]*)"', ln).group(1)
            elif key == "vert":
                mm = re.match(r'vert\s+\d+\s*\(([^)]*)\)\s*(\d+)\s+(\d+)', ln)
                u, v = _floats(mm.group(1))
                cur.verts.append((u, v, int(mm.group(2)), int(mm.group(3))))
            elif key == "tri":
                p = ln.split()
                cur.tris.append((int(p[2]), int(p[3]), int(p[4])))
            elif key == "weight":
                mm = re.match(r'weight\s+\d+\s+(\d+)\s+(\S+)\s*\(([^)]*)\)', ln)
                cur.weights.append((int(mm.group(1)), float(mm.group(2)), tuple(_floats(mm.group(3)))))
    return m


def _fmt(f):
    s = "%.10f" % f
    s = s.rstrip("0").rstrip(".")
    return "0" if s in ("-0", "", "-") else s


def write_md5mesh(m, path, note):
    o = list(m.header)
    o.append("// " + note)
    o.append("")
    o.append("numJoints %d" % len(m.joints))
    o.append("numMeshes %d" % len(m.meshes))
    o.append("")
    o.append("joints {")
    for (n, p, pos, q, c) in m.joints:
        o.append('\t"%s"\t%d ( %s ) ( %s )\t\t%s' % (n, p, " ".join(_fmt(x) for x in pos),
                                                    " ".join(_fmt(x) for x in q), c))
    o.append("}")
    for me in m.meshes:
        o.append("")
        o.append("mesh {")
        if me.comment:
            o.append("\t" + me.comment)
        o.append('\tshader "%s"' % me.shader)
        o.append("")
        o.append("\tnumverts %d" % len(me.verts))
        for k, (u, v, ws, wc) in enumerate(me.verts):
            o.append("\tvert %d ( %s %s ) %d %d" % (k, _fmt(u), _fmt(v), ws, wc))
        o.append("")
        o.append("\tnumtris %d" % len(me.tris))
        for k, t in enumerate(me.tris):
            o.append("\ttri %d %d %d %d" % (k, t[0], t[1], t[2]))
        o.append("")
        o.append("\tnumweights %d" % len(me.weights))
        for k, (j, b, off) in enumerate(me.weights):
            o.append("\tweight %d %d %s ( %s )" % (k, j, _fmt(b), " ".join(_fmt(x) for x in off)))
        o.append("}")
    o.append("")
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="latin-1", newline="\n") as f:
        f.write("\n".join(o))
    os.replace(tmp, path)


def vert_position(m, mesh, vi):
    u, v, ws, wc = mesh.verts[vi]
    p = [0.0, 0.0, 0.0]
    for k in range(ws, ws + wc):
        j, b, off = mesh.weights[k]
        pos, q = m.joints[j][2], m.joints[j][3]
        r = quat_rotate(q, off)
        p[0] += b * (pos[0] + r[0])
        p[1] += b * (pos[1] + r[1])
        p[2] += b * (pos[2] + r[2])
    return tuple(p)


def vert_weights(mesh, vi):
    u, v, ws, wc = mesh.verts[vi]
    return [(mesh.weights[k][0], mesh.weights[k][1]) for k in range(ws, ws + wc)]


# ------------------------------------------------------------------------------------------------
# small vector helpers
# ------------------------------------------------------------------------------------------------


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def mul(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def length(a):
    return math.sqrt(dot(a, a))


def norm(a):
    l = length(a)
    return (0.0, 0.0, 1.0) if l < 1e-9 else mul(a, 1.0 / l)


def winding_sign(m, mesh, pos):
    """+1 if (b-a)x(c-a) points out of the surface for this mesh, -1 if it points in."""
    centre = mul(tuple(map(sum, zip(*pos))), 1.0 / len(pos))
    s = 0.0
    for a, b, c in mesh.tris:
        nrm = cross(sub(pos[b], pos[a]), sub(pos[c], pos[a]))
        mid = mul(add(add(pos[a], pos[b]), pos[c]), 1.0 / 3.0)
        s += dot(nrm, sub(mid, centre))
    return 1.0 if s >= 0.0 else -1.0
