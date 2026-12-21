#!/usr/bin/env python3
# d3stumps.py - limb stump geometry for Doom 3 / Resurrection of Evil .md5mesh files
#
# Copyright (C) 2026 the Dhewm3Enhanced contributors
# This program is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. See COPYING.txt.
#
# Dismemberment (g_dismember, neo/game/Dismember.cpp) shrinks a severed limb into the joint it was
# cut at (idAnimator::CollapseJoint). The stock meshes are hollow there: the skin around the cut is
# pinched into a point and the inside of the body shows. This tool adds caps of flesh at every joint
# the game can cut at, as NEW geometry weighted to EXISTING joints only, so every .md5anim still
# drives the mesh (the engine refuses an animation whose joint list differs from the mesh's).
#
# Per cut joint J (parent P) two caps are made in an extra "mesh" block of its own:
#   body cap  faces the limb, its rim copies the weights of the body's skin at the cut, so it stays
#             glued to the body and is exposed when the limb is collapsed away.
#   limb cap  faces the body, weighted to J's branch only, for a severed limb drawn on its own (a
#             gib entity using the same model with the body collapsed instead); on the body it
#             shrinks away with the limb.
# The caps sit inside the skin while the limb is attached, but the stock meshes are not closed
# well enough to hide them, so each cut's material draws only while the game has set that cut's bit
# in shaderParm10 (see MAX_CUT_BITS). Next to every mesh a <mesh>.stumps text file lists the cuts:
# "<joint> <bit> <zone> <kill>", which the game reads to know which bit belongs to which joint.
#
# The cut joints are found the same way the game finds them (idDismember::LimbRoot) from the
# damage_zone keys of every entityDef that uses the mesh, read from the game's own pk4 files.
#
# The input meshes are id Software's data from the player's own copy: nothing of them is stored in
# the repository, the output is written next to them for the player's own use.
#
# usage: d3stumps.py --game "D:/GOG Games/DOOM 3" --meshes <extracted meshes dir> --out <dir>
#        [--only <substring>] [--sectors 16]

import argparse
import glob
import json
import math
import os
import re
import sys
import zipfile

TOOL_VERSION = "1.0"

# ------------------------------------------------------------------------------------------------
# md5mesh reading and writing
# ------------------------------------------------------------------------------------------------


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


def smallest_axis(points, centre):
    """Normal of the plane that fits the points best (smallest covariance eigenvector)."""
    c = [[0.0] * 3 for _ in range(3)]
    for p in points:
        d = sub(p, centre)
        for i in range(3):
            for k in range(3):
                c[i][k] += d[i] * d[k]
    # inverse power iteration on (C + eps I) via repeated solves would need a linear solver;
    # power iteration on (trace*I - C) finds the same eigenvector and is enough for a 3x3
    t = c[0][0] + c[1][1] + c[2][2] + 1e-6
    a = [[(t if i == k else 0.0) - c[i][k] for k in range(3)] for i in range(3)]
    v = (0.577, 0.577, 0.577)
    for _ in range(64):
        v = norm((dot(a[0], v), dot(a[1], v), dot(a[2], v)))
    return v


# ------------------------------------------------------------------------------------------------
# game definitions: which mesh is cut at which joints
# ------------------------------------------------------------------------------------------------

TOKEN = re.compile(r'"([^"]*)"|(//[^\n]*)|(/\*.*?\*/)|([{}()])|([^\s{}()"]+)', re.S)


def tokenize(text):
    for m in TOKEN.finditer(text):
        if m.group(2) is not None or m.group(3) is not None:
            continue
        yield m.group(1) if m.group(1) is not None else (m.group(4) or m.group(5))


def parse_decls(text, entities, models):
    toks = list(tokenize(text))
    i = 0
    n = len(toks)
    while i < n:
        kind = toks[i].lower()
        if i + 2 < n and toks[i + 2] == "{" and kind in ("entitydef", "model"):
            name = toks[i + 1]
            i += 3
            depth = 1
            body = []
            while i < n and depth > 0:
                t = toks[i]
                if t == "{":
                    depth += 1
                elif t == "}":
                    depth -= 1
                if depth == 1 and t not in ("{", "}"):
                    body.append(t)
                elif depth > 1:
                    pass
                i += 1
            if kind == "entitydef":
                kv = []
                for k in range(0, len(body) - 1, 2):
                    kv.append((body[k], body[k + 1]))
                entities[name.lower()] = kv
            else:
                d = {"mesh": None, "inherit": None}
                for k in range(len(body) - 1):
                    if body[k].lower() in ("mesh", "inherit") and d[body[k].lower()] is None:
                        d[body[k].lower()] = body[k + 1]
                models[name.lower()] = d
        elif i + 1 < n and toks[i + 1] == "{":
            # other decl kinds: skip their body
            i += 2
            depth = 1
            while i < n and depth > 0:
                if toks[i] == "{":
                    depth += 1
                elif toks[i] == "}":
                    depth -= 1
                i += 1
        else:
            i += 1


def load_game_decls(game_dir):
    """entityDefs and model decls of base and d3xp; later pk4s and d3xp override base."""
    entities, models = {}, {}
    for sub_dir in ("base", "d3xp"):
        files = {}
        for pk in sorted(glob.glob(os.path.join(game_dir, sub_dir, "pak*.pk4"))):
            with zipfile.ZipFile(pk) as z:
                for nm in z.namelist():
                    if nm.lower().startswith("def/") and nm.lower().endswith(".def"):
                        files[nm.lower()] = z.read(nm).decode("latin-1")
        for nm in sorted(files):
            parse_decls(files[nm], entities, models)
    return entities, models


def entity_keys(entities, name, seen=None):
    """Key/value pairs of an entityDef with its inherited keys first (later keys override)."""
    seen = seen or set()
    if name in seen or name not in entities:
        return []
    seen.add(name)
    kv = entities[name]
    out = []
    for k, v in kv:
        if k.lower() == "inherit":
            out.extend(entity_keys(entities, v.lower(), seen))
    out.extend(kv)
    return out


def model_mesh(models, name, depth=0):
    d = models.get(name.lower())
    if not d or depth > 8:
        return None
    if d["mesh"]:
        return d["mesh"].replace("\\", "/").lower()
    if d["inherit"]:
        return model_mesh(models, d["inherit"], depth + 1)
    return None


def joint_list(names, parents, spec):
    """idAnimator::GetJointList: '*x' is x and its children, '-' removes."""
    lower = [n.lower() for n in names]
    result = []
    for tok in spec.split():
        sub_ = tok.startswith("-")
        if sub_:
            tok = tok[1:]
        kids = tok.startswith("*")
        if kids:
            tok = tok[1:]
        if tok.lower() not in lower:
            continue
        j = lower.index(tok.lower())
        sel = [j]
        if kids:
            for c in range(j + 1, len(names)):
                p = parents[c]
                while p >= 0 and p != j:
                    p = parents[p]
                if p == j:
                    sel.append(c)
        for s in sel:
            if sub_:
                if s in result:
                    result.remove(s)
            elif s not in result:
                result.append(s)
    return result


def limb_root(names, parents, groups, location, group):
    """Port of idDismember::LimbRoot (neo/game/Dismember.cpp): the joint a limb is cut at."""
    n = len(names)
    if location <= 0 or location >= n:
        return -1
    branch_stop = group == "legs"
    root = location
    while parents[root] > 0 and groups[parents[root]] == group:
        if branch_stop:
            children = sum(1 for j in range(parents[root] + 1, n)
                           if parents[j] == parents[root] and groups[j] == group)
            if children > 1:
                break
        root = parents[root]
    below = [j == root for j in range(n)]
    descendants = 0
    for j in range(root + 1, n):
        if parents[j] >= 0 and below[parents[j]]:
            below[j] = True
            descendants += 1
            if groups[j] and groups[j] != group:
                return -1
    return root if descendants >= 2 else -1


LIMB_GROUPS = ("head", "left_arm", "right_arm", "legs")


def cut_joints(model, zone_sets):
    """All joints the game can cut the model at: {joint: (group, [entity names])}."""
    names = [j[0] for j in model.joints]
    parents = [j[1] for j in model.joints]
    cuts = {}
    for ent, zones in zone_sets:
        groups = [""] * len(names)
        for zone, spec in zones:
            for j in joint_list(names, parents, spec):
                groups[j] = zone
        for loc in range(1, len(names)):
            if groups[loc] not in LIMB_GROUPS:
                continue
            r = limb_root(names, parents, groups, loc, groups[loc])
            if r > 0:
                c = cuts.setdefault(r, (groups[loc], []))
                if ent not in c[1]:
                    c[1].append(ent)
    return cuts


# ------------------------------------------------------------------------------------------------
# stump building
# ------------------------------------------------------------------------------------------------


def subtree(parents, root):
    inside = [False] * len(parents)
    inside[root] = True
    for j in range(root + 1, len(parents)):
        if parents[j] >= 0 and inside[parents[j]]:
            inside[j] = True
    return inside


def winding_sign(m, mesh, pos):
    """+1 if (b-a)x(c-a) points out of the surface for this mesh, -1 if it points in."""
    centre = mul(tuple(map(sum, zip(*pos))), 1.0 / len(pos))
    s = 0.0
    for a, b, c in mesh.tris:
        nrm = cross(sub(pos[b], pos[a]), sub(pos[c], pos[a]))
        mid = mul(add(add(pos[a], pos[b]), pos[c]), 1.0 / 3.0)
        s += dot(nrm, sub(mid, centre))
    return 1.0 if s >= 0.0 else -1.0


class StumpBuilder:
    def __init__(self, model, sectors, inset, dome):
        self.m = model
        self.sectors = sectors
        self.inset = inset
        self.dome = dome
        self.parents = [j[1] for j in model.joints]
        self.out = Mesh()
        self.pos_cache = {}
        self.sign = None

    def positions(self, mi):
        if mi not in self.pos_cache:
            me = self.m.meshes[mi]
            self.pos_cache[mi] = [vert_position(self.m, me, v) for v in range(len(me.verts))]
        return self.pos_cache[mi]

    def add_vert(self, p, weights, uv):
        """A vertex at object space position p with the given (joint, bias) list."""
        total = sum(b for _, b in weights)
        ws = len(self.out.weights)
        for j, b in weights:
            jp, jq = self.m.joints[j][2], self.m.joints[j][3]
            off = quat_rotate(jq, sub(p, jp), conj=True)
            self.out.weights.append((j, b / total, off))
        self.out.verts.append((uv[0], uv[1], ws, len(weights)))
        return len(self.out.verts) - 1

    def add_tri(self, a, b, c, facing):
        pa = self.vpos(a)
        nrm = cross(sub(self.vpos(b), pa), sub(self.vpos(c), pa))
        if dot(nrm, facing) * self.sign < 0.0:
            b, c = c, b
        self.out.tris.append((a, b, c))

    def vpos(self, vi):
        return vert_position(self.m, self.out, vi)

    def limb_direction(self, joint, inside):
        """From the cut towards the limb: the joint to the middle of its branch."""
        jp = self.m.joints[joint][2]
        pts = [self.m.joints[j][2] for j in range(len(inside)) if inside[j] and j != joint]
        if not pts:
            return norm(sub(jp, self.m.joints[self.parents[joint]][2]))
        mid = mul(tuple(map(sum, zip(*pts))), 1.0 / len(pts))
        d = sub(mid, jp)
        return norm(d) if length(d) > 1e-3 else norm(sub(jp, self.m.joints[self.parents[joint]][2]))

    def open_rim(self, joint, inside):
        """Fallback when the limb is not part of the same skin: a separate surface (arms of some
        zombies) or a separate entity (heads with def_head). The body then has an open edge loop
        at the cut; the loop nearest the joint is the rim."""
        jp = self.m.joints[joint][2]
        best = None
        for mi, me in enumerate(self.m.meshes):
            if me.comment.startswith("// d3"):
                continue
            pos = self.positions(mi)
            limb = [sum(b for j, b in vert_weights(me, v) if inside[j]) for v in range(len(me.verts))]
            count = {}
            for a, b, c in me.tris:
                for e in ((a, b), (b, c), (c, a)):
                    k = (min(e), max(e))
                    count[k] = count.get(k, 0) + 1
            adj = {}
            for (a, b), cnt in count.items():
                if cnt == 1 and limb[a] < 0.5 and limb[b] < 0.5:
                    adj.setdefault(a, []).append(b)
                    adj.setdefault(b, []).append(a)
            seen = set()
            for start in adj:
                if start in seen:
                    continue
                comp, stack = [], [start]
                seen.add(start)
                while stack:
                    v = stack.pop()
                    comp.append(v)
                    for w in adj[v]:
                        if w not in seen:
                            seen.add(w)
                            stack.append(w)
                if len(comp) < 4:
                    continue
                c = mul(tuple(map(sum, zip(*[pos[v] for v in comp]))), 1.0 / len(comp))
                d = length(sub(c, jp))
                if best is None or d < best[0]:
                    best = (d, mi, comp, limb)
        if best is None:
            return None
        d, mi, comp, limb = best
        radius = max(length(sub(self.positions(mi)[v], jp)) for v in comp)
        # a loop far from the joint compared to its own size is some other opening
        if d > max(radius, 2.0) * 1.5:
            return None
        return mi, sorted(comp), limb

    def build(self, joint):
        """Body cap and limb cap for a cut at joint into a new surface (self.out); returns a
        report dict or None."""
        self.out = Mesh()
        inside = subtree(self.parents, joint)
        best = None
        for mi, me in enumerate(self.m.meshes):
            if me.comment.startswith("// d3"):
                continue  # our own added surfaces (glowing eyes) are no skin to cut
            limb = [sum(b for j, b in vert_weights(me, v) if inside[j]) for v in range(len(me.verts))]
            nlimb = sum(1 for x in limb if x >= 0.5)
            if nlimb >= 3 and nlimb < len(me.verts) and (best is None or nlimb > best[1]):
                best = (mi, nlimb, limb)

        ring = set()
        mi = None
        kind = "skin"
        if best is not None:
            mi, _, limb = best
            me = self.m.meshes[mi]
            # the skin at the cut: body vertices that share a triangle with a limb vertex
            for t in me.tris:
                side = [limb[v] >= 0.5 for v in t]
                if any(side) and not all(side):
                    ring.update(v for v, s in zip(t, side) if not s)
        if len(ring) < 4:
            found = self.open_rim(joint, inside)
            if found is None:
                return None
            mi, ring, limb = found
            kind = "open edge"
        me = self.m.meshes[mi]
        pos = self.positions(mi)
        if self.sign is None:
            self.sign = winding_sign(self.m, me, pos)

        ring = sorted(ring)
        rp = [pos[v] for v in ring]
        centre = mul(tuple(map(sum, zip(*rp))), 1.0 / len(rp))
        n = smallest_axis(rp, centre)
        if dot(self.limb_direction(joint, inside), n) < 0.0:
            n = mul(n, -1.0)
        ax = norm(cross(n, (0.0, 0.0, 1.0) if abs(n[2]) < 0.9 else (1.0, 0.0, 0.0)))
        ay = cross(n, ax)

        # outermost skin vertex per angular sector makes the rim; empty sectors borrow a neighbour
        k = self.sectors
        slots = [None] * k
        for v, p in zip(ring, rp):
            d = sub(p, centre)
            r = math.hypot(dot(d, ax), dot(d, ay))
            s = int((math.atan2(dot(d, ay), dot(d, ax)) + math.pi) / (2.0 * math.pi) * k) % k
            if slots[s] is None or r > slots[s][0]:
                slots[s] = (r, v)
        filled = [s for s in range(k) if slots[s]]
        if len(filled) < 3:
            return None
        radius = sum(slots[s][0] for s in filled) / len(filled)
        for s in range(k):
            if slots[s] is None:
                near = min(filled, key=lambda f: min((f - s) % k, (s - f) % k))
                slots[s] = slots[near]

        parent = self.parents[joint]
        # a limb that is another entity (def_head) has nothing in this model to put a cap on
        limb_cap = any(sum(b for j, b in vert_weights(m2, v) if inside[j]) >= 0.5
                       for m2 in self.m.meshes for v in range(len(m2.verts)))
        rim_body, rim_limb = [], []
        for s in range(k):
            r, v = slots[s]
            ang = (s + 0.5) / k * 2.0 * math.pi - math.pi
            # the rim sits on the sector's direction at the skin's distance, pulled in a little so
            # it stays under the skin while the limb is on
            p = add(centre, mul(add(mul(ax, math.cos(ang)), mul(ay, math.sin(ang))), r * self.inset))
            p = add(p, mul(n, dot(sub(pos[v], centre), n)))
            uv = (0.5 + 0.5 * math.cos(ang), 0.5 + 0.5 * math.sin(ang))
            w = vert_weights(me, v)
            rim_body.append(self.add_vert(p, w, uv))
            if limb_cap:
                wl = [(j, b) for j, b in w if inside[j]] or [(joint, 1.0)]
                rim_limb.append(self.add_vert(p, wl, uv))
        # a low dome of meat: towards the lost limb on the body, towards the body on the limb
        h = radius * self.dome
        c_body = self.add_vert(add(centre, mul(n, h)), [(parent, 1.0)], (0.5, 0.5))
        for s in range(k):
            self.add_tri(c_body, rim_body[s], rim_body[(s + 1) % k], n)
        if limb_cap:
            c_limb = self.add_vert(add(centre, mul(n, -h)), [(joint, 1.0)], (0.5, 0.5))
            for s in range(k):
                self.add_tri(c_limb, rim_limb[(s + 1) % k], rim_limb[s], mul(n, -1.0))
        return {"joint": self.m.joints[joint][0], "parent": self.m.joints[parent][0],
                "surface": me.shader, "rim": kind, "limb_cap": limb_cap, "radius": round(radius, 2), "rim_vertices": len(ring)}


# ------------------------------------------------------------------------------------------------
# which stump texture a model gets, and which cuts kill
# ------------------------------------------------------------------------------------------------

HUMAN_HINTS = ("zombie", "zsec", "zfat", "zct", "zcc", "chars/", "characters/", "bernie", "morgue",
               "sawyer", "zmaint", "boney", "hazmat", "marine", "player", "poppy", "campbell")


def stump_flesh(mesh_path):
    p = mesh_path.lower()
    return "human" if any(h in p for h in HUMAN_HINTS) else "demon"


# Each cut gets its own surface and material. The material draws only while bit <bit> of the
# entity's shaderParm10 is set (zz_d3remaster_stumps.mtr: "if ( ( parm10 / 2^bit ) % 2 )", the
# material % is an integer modulo), so the caps cannot show through the skin of an intact limb and
# the game shows a stump by setting one bit. 24 bits stay exact in a float.
MAX_CUT_BITS = 24


def kill_proposal(group):
    # a head off kills anything, bosses included; arms and legs leave the target alive
    return group == "head"


# ------------------------------------------------------------------------------------------------


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--game", required=True, help="Doom 3 folder (with base/ and d3xp/)")
    ap.add_argument("--meshes", required=True, help="folder with the extracted models/ trees")
    ap.add_argument("--out", required=True, help="where the meshes with stumps are written")
    ap.add_argument("--only", default="", help="only meshes whose path contains this")
    ap.add_argument("--sectors", type=int, default=16, help="rim vertices per cap")
    ap.add_argument("--inset", type=float, default=0.92, help="rim radius / skin radius")
    ap.add_argument("--dome", type=float, default=0.25, help="dome height / cap radius")
    a = ap.parse_args()

    entities, models = load_game_decls(a.game)
    users = {}  # mesh path -> [(entity, zones)]
    for ent in entities:
        kv = entity_keys(entities, ent)
        mdl = None
        zones = {}
        for k, v in kv:
            if k.lower() == "model":
                mdl = v
            elif k.lower().startswith("damage_zone "):
                zones[k[12:].strip().lower()] = v
        if not mdl or not zones:
            continue
        # stumps for everything with limb zones, except what says it can't be cut or gibbed
        # (most stock monster defs don't set mtr_splat_flesh or gib, so they can't be required)
        keys = {k.lower(): v for k, v in kv}
        if keys.get("dismember", "1") in ("0", "") or keys.get("gib", "1") in ("0", ""):
            continue
        mesh = model_mesh(models, mdl)
        if mesh:
            users.setdefault(mesh, []).append((ent, list(zones.items())))

    meshes = sorted(glob.glob(os.path.join(a.meshes, "**", "*.md5mesh"), recursive=True))
    table = {"tool": "d3stumps.py " + TOOL_VERSION, "models": {}}
    for path in meshes:
        rel = os.path.relpath(path, a.meshes).replace("\\", "/")
        key = rel.lower()
        key = key[key.index("models/"):] if "models/" in key else key
        if a.only and a.only.lower() not in key:
            continue
        zone_sets = users.get(key, [])
        if not zone_sets:
            continue
        model = read_md5mesh(path)
        cuts = cut_joints(model, zone_sets)
        if not cuts:
            continue
        builder = StumpBuilder(model, a.sectors, a.inset, a.dome)
        limbs = []
        surfaces = []
        flesh = stump_flesh(key)
        for j in sorted(cuts):
            rep = builder.build(j)
            if rep is None:
                print("  %s: no skin to cap at %s" % (key, model.joints[j][0]))
                continue
            if len(limbs) == MAX_CUT_BITS:
                print("  %s: more than %d cuts, %s left without a stump" % (key, MAX_CUT_BITS, model.joints[j][0]))
                continue
            bit = len(limbs)
            surf = builder.out
            surf.shader = "d3remaster/gore/stump_%s_%d" % (flesh, bit)
            surf.comment = "// d3stumps: stump caps of the cut at %s (bit %d of shaderParm10)" % (model.joints[j][0], bit)
            surfaces.append(surf)
            rep["bit"] = bit
            rep["material"] = surf.shader
            rep["group"] = cuts[j][0]
            rep["kill"] = kill_proposal(cuts[j][0])
            rep["entities"] = sorted(cuts[j][1])
            limbs.append(rep)
        if not limbs:
            continue
        model.meshes.extend(surfaces)
        dst = os.path.join(a.out, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        write_md5mesh(model, dst, "limb stumps added by d3stumps.py %s; joints unchanged" % TOOL_VERSION)
        # the written file has to read back with the same joints and the original surfaces
        check = read_md5mesh(dst)
        assert [j[:2] for j in check.joints] == [j[:2] for j in model.joints]
        assert len(check.meshes) == len(model.meshes)
        table["models"][key] = {"flesh": flesh, "limbs": limbs}
        # the table the game reads: one line per cut, "<joint> <bit> <group> <kill 0/1>"
        with open(os.path.splitext(dst)[0] + ".stumps", "w", newline="\n") as f:
            f.write("// d3stumps.py %s: cuts of %s; set bit <bit> of shaderParm10 to show a stump\n"
                    % (TOOL_VERSION, key))
            for l in limbs:
                f.write("%s %d %s %d\n" % (l["joint"], l["bit"], l["group"], 1 if l["kill"] else 0))
        print("%-70s %d cuts: %s" % (key, len(limbs), " ".join(l["joint"] for l in limbs)))

    with open(os.path.join(a.out, "d3stumps_limbs.json"), "w") as f:
        json.dump(table, f, indent=1)
    print("%d models with stumps -> %s" % (len(table["models"]), a.out))


if __name__ == "__main__":
    main()
