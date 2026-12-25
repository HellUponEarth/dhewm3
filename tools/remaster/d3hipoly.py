#!/usr/bin/env python3
# d3hipoly.py - higher polygon Doom 3 / Resurrection of Evil .md5mesh files from their normal maps
#
# Copyright (C) 2026 the Dhewm3Enhanced contributors
# This program is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. See COPYING.txt.
#
# id's characters were modelled in high detail and baked into normal maps for low polygon meshes
# (the "renderbump" lines of their materials). This tool wins some of that shape back:
#   1. the surface's normal map is integrated into a height field (Frankot-Chellappa, the same
#      convention as d3remaster.py's height maps), high passed so that only the detail stays,
#   2. every triangle is split in four (--levels times) with Loop style smoothing blended in
#      (--smooth), which rounds the coarse silhouette,
#   3. the new vertexes are pushed along the smoothed normal by the height under their UV, scaled
#      from texels to world units by the triangle's own texel density, clamped to --max-depth.
# New vertexes take the blended weights of the edge they come from, so the skeleton and every
# .md5anim stay the same. Open edges and creases (claws, teeth, seams between surfaces) are kept
# fixed in place and undisplaced, so nothing tears between surfaces or at a separate head.
#
# The meshes are id Software's data from the player's own copy: the output is for their own use and
# never stored in the repository. Run it before d3stumps.py (feed this tool's output to it).
#
# usage: d3hipoly.py --game "D:/GOG Games/DOOM 3" --meshes <extracted dir with models/ and PNG maps>
#                    --out <dir> [--only <substring>] [--levels 1] [--smooth 0.75] [--depth 0.6]
#
# Note for the engine: the Vulkan renderer tessellates and displaces md5 models by itself
# (r_vkTessellation, model height maps 0.75 deep). A mesh made here already has that shape, so its
# material's displacement should be lowered or switched off to keep the bumps from doubling.

import argparse
import glob
import math
import os
import re
import sys
import zipfile

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import d3stumps as md5  # md5mesh reader/writer and vector helpers

TOOL_VERSION = "1.0"

# ------------------------------------------------------------------------------------------------
# materials: which normal map a surface uses
# ------------------------------------------------------------------------------------------------


def load_materials(game_dir):
    """material name -> normal map path (without extension), from base and d3xp .mtr files"""
    out = {}
    for sub in ("base", "d3xp"):
        for pk in sorted(glob.glob(os.path.join(game_dir, sub, "pak*.pk4"))):
            with zipfile.ZipFile(pk) as z:
                for nm in z.namelist():
                    if nm.lower().endswith(".mtr"):
                        parse_mtr(z.read(nm).decode("latin-1"), out)
    return out


def _strip_comments(t):
    t = re.sub(r"/\*.*?\*/", " ", t, flags=re.S)
    return re.sub(r"//[^\n]*", " ", t)


def _first_image(expr):
    """the first image path in a map expression, e.g. addnormals( a_local, heightmap( b, 4 ) ) -> a_local"""
    for tok in re.findall(r"[A-Za-z0-9_/\\.\-]+", expr):
        low = tok.lower()
        if low in ("map", "addnormals", "heightmap", "makeintensity", "makealpha", "downsize", "smoothnormals",
                   "scale", "invertalpha", "invertcolor", "clamp", "zeroclamp", "alphazeroclamp"):
            continue
        if re.match(r"^[\d.\-]+$", tok):
            continue
        return os.path.splitext(tok.replace("\\", "/"))[0].lower()
    return None


def parse_mtr(text, out):
    t = _strip_comments(text)
    depth = 0
    last_word = None
    name, body_start = None, 0
    for m in re.finditer(r'"[^"]*"|[{}]|[^\s{}"]+', t):
        tok = m.group(0)
        if tok == "{":
            if depth == 0:
                name, body_start = last_word, m.end()
            depth += 1
        elif tok == "}":
            depth -= 1
            if depth == 0 and name:
                material_body(name.strip('"').lower(), t[body_start:m.start()], out)
                name = None
        elif depth == 0:
            last_word = tok


def material_body(name, body, out):
    if name.startswith("table"):
        return
    normal = None
    mm = re.search(r"\bbumpmap\b\s+([^\n{}]+)", body, re.I)
    if mm and not re.match(r"\s*$", mm.group(1)):
        normal = _first_image(mm.group(1))
    if normal is None:
        for st in re.findall(r"\{([^{}]*)\}", body):
            if re.search(r"blend\s+bumpmap", st, re.I):
                mp = re.search(r"\bmap\b\s+([^\n]+)", st, re.I)
                if mp:
                    normal = _first_image(mp.group(1))
                    break
    if normal:
        out[name] = normal


# ------------------------------------------------------------------------------------------------
# height from the normal map
# ------------------------------------------------------------------------------------------------


def gaussian_blur(a, sigma):
    """separable gaussian blur with wrap around (the maps tile)"""
    if sigma <= 0:
        return a
    r = int(sigma * 3) + 1
    x = np.arange(-r, r + 1)
    k = np.exp(-(x * x) / (2.0 * sigma * sigma))
    k /= k.sum()
    out = a.astype(np.float64)
    for axis in (0, 1):
        acc = np.zeros_like(out)
        for off, w in zip(x, k):
            acc += w * np.roll(out, off, axis=axis)
        out = acc
    return out


def height_field(normal_png, blur):
    """height in texels (slope 1 = one texel up per texel across), high passed, 0 = the surface"""
    img = np.asarray(Image.open(normal_png).convert("RGB"), dtype=np.float64) / 255.0
    n = img * 2.0 - 1.0
    length = np.sqrt((n * n).sum(axis=2))
    # atlas gaps (black or invalid normals) would integrate into large lumps: make them flat
    empty = (length < 0.5) | (n[:, :, 2] < 0.05)
    n[empty] = (0.0, 0.0, 1.0)
    nz = np.maximum(n[:, :, 2], 0.1)
    p = -n[:, :, 0] / nz
    q = n[:, :, 1] / nz
    h, w = p.shape
    wx = np.fft.fftfreq(w) * 2 * np.pi
    wy = np.fft.fftfreq(h) * 2 * np.pi
    WX, WY = np.meshgrid(wx, wy)
    denom = WX ** 2 + WY ** 2
    denom[0, 0] = 1.0
    Z = (-1j * WX * np.fft.fft2(p) - 1j * WY * np.fft.fft2(q)) / denom
    Z[0, 0] = 0
    z = np.real(np.fft.ifft2(Z))
    # the integration drifts at low frequencies across UV islands: keep shapes up to ~1/16 texture
    z = z - gaussian_blur(z, max(2.0, w / 16.0))
    # a vertex samples one point: without a blur single texel noise turns into crumpled skin
    z = gaussian_blur(z, blur)
    z[empty] = 0.0
    return z.astype(np.float32)


def sample(hf, u, v):
    """bilinear, wrapping; v down the image like Doom 3's texture coordinates"""
    h, w = hf.shape
    x = (u - math.floor(u)) * w - 0.5
    y = (v - math.floor(v)) * h - 0.5
    x0, y0 = int(math.floor(x)), int(math.floor(y))
    fx, fy = x - x0, y - y0
    x0 %= w
    y0 %= h
    x1, y1 = (x0 + 1) % w, (y0 + 1) % h
    return ((hf[y0, x0] * (1 - fx) + hf[y0, x1] * fx) * (1 - fy) +
            (hf[y1, x0] * (1 - fx) + hf[y1, x1] * fx) * fy)


# ------------------------------------------------------------------------------------------------
# subdivision of one surface
# ------------------------------------------------------------------------------------------------


class Surf:
    """a surface as plain lists: positions, uvs, weights {joint: bias}, triangles"""

    def __init__(self, model, mesh):
        self.pos = [np.array(md5.vert_position(model, mesh, v)) for v in range(len(mesh.verts))]
        self.uv = [(u, v) for (u, v, _, _) in mesh.verts]
        self.w = []
        for vi in range(len(mesh.verts)):
            d = {}
            for j, b in md5.vert_weights(mesh, vi):
                d[j] = d.get(j, 0.0) + b
            self.w.append(d)
        self.tris = list(mesh.tris)
        self.max_weights = max(len(d) for d in self.w)

    def weld(self, scale):
        """vertex -> welded id (same position), for topology across UV seams"""
        key = {}
        ids = []
        q = max(scale * 1e-5, 1e-4)
        for p in self.pos:
            k = (round(p[0] / q), round(p[1] / q), round(p[2] / q))
            ids.append(key.setdefault(k, len(key)))
        return ids, len(key)


def tri_normal(a, b, c):
    return np.cross(b - a, c - a)


def subdivide(s, smooth, crease_dot, sign):
    """one level: every triangle into four, Loop smoothing blended in by `smooth`"""
    ids, nw = s.weld(1.0)
    wpos = [None] * nw
    for v, i in enumerate(ids):
        wpos[i] = s.pos[v]
    # welded topology: edge -> opposite welded vertexes, face normals for creases
    edge_opp = {}
    edge_faces = {}
    fn = []
    for f, (a, b, c) in enumerate(s.tris):
        A, B, C = ids[a], ids[b], ids[c]
        n = tri_normal(wpos[A], wpos[B], wpos[C])
        ln = np.linalg.norm(n)
        fn.append(n / ln if ln > 1e-12 else n)
        for (x, y, z) in ((A, B, C), (B, C, A), (C, A, B)):
            e = (min(x, y), max(x, y))
            edge_opp.setdefault(e, []).append(z)
            edge_faces.setdefault(e, []).append(f)
    sharp = set()
    for e, fs in edge_faces.items():
        if len(fs) != 2 or float(np.dot(fn[fs[0]], fn[fs[1]])) < crease_dot:
            sharp.add(e)
    nbr = [set() for _ in range(nw)]
    sharp_nbr = [[] for _ in range(nw)]
    for (x, y) in edge_opp:
        nbr[x].add(y)
        nbr[y].add(x)
        if (x, y) in sharp:
            sharp_nbr[x].append(y)
            sharp_nbr[y].append(x)
    fixed = [len(sharp_nbr[i]) > 0 for i in range(nw)]

    # Loop's vertex rule; vertexes on open edges or creases follow the crease curve only
    new_wpos = []
    for i in range(nw):
        p = wpos[i]
        if fixed[i]:
            if len(sharp_nbr[i]) == 2:
                lp = 0.75 * p + 0.125 * (wpos[sharp_nbr[i][0]] + wpos[sharp_nbr[i][1]])
            else:
                lp = p  # a corner
        else:
            k = len(nbr[i])
            beta = (0.625 - (0.375 + 0.25 * math.cos(2 * math.pi / k)) ** 2) / k if k > 0 else 0.0
            lp = (1 - k * beta) * p + beta * sum((wpos[j] for j in nbr[i]), np.zeros(3))
        new_wpos.append(p + smooth * (lp - p))

    # new vertexes: one per (unwelded) edge, so UV seams stay split
    out = Surf.__new__(Surf)
    out.pos = []
    out.uv = []
    out.w = []
    out.tris = []
    out.max_weights = s.max_weights
    out.edge_fixed = []
    for v in range(len(s.pos)):
        out.pos.append(new_wpos[ids[v]])
        out.uv.append(s.uv[v])
        out.w.append(dict(s.w[v]))
        out.edge_fixed.append(fixed[ids[v]])
    mid_of = {}

    def mid(a, b):
        k = (min(a, b), max(a, b))
        if k in mid_of:
            return mid_of[k]
        A, B = ids[a], ids[b]
        e = (min(A, B), max(A, B))
        m = 0.5 * (wpos[A] + wpos[B])
        opp = edge_opp.get(e, [])
        if e not in sharp and len(opp) == 2:
            lp = 0.375 * (wpos[A] + wpos[B]) + 0.125 * (wpos[opp[0]] + wpos[opp[1]])
            m = m + smooth * (lp - m)
        out.pos.append(m)
        out.uv.append(((s.uv[a][0] + s.uv[b][0]) * 0.5, (s.uv[a][1] + s.uv[b][1]) * 0.5))
        w = {}
        for src in (s.w[a], s.w[b]):
            for j, bias in src.items():
                w[j] = w.get(j, 0.0) + 0.5 * bias
        out.w.append(w)
        out.edge_fixed.append(e in sharp)
        mid_of[k] = len(out.pos) - 1
        return mid_of[k]

    for (a, b, c) in s.tris:
        ab, bc, ca = mid(a, b), mid(b, c), mid(c, a)
        out.tris += [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]
    return out


def displace(s, hf, depth, max_depth, sign):
    """push vertexes along the smoothed normal by the height under their UV"""
    ids, nw = s.weld(1.0)
    vn = np.zeros((nw, 3))
    texel = np.zeros(nw)
    tcount = np.zeros(nw)
    hh, ww = hf.shape
    for (a, b, c) in s.tris:
        n = tri_normal(s.pos[a], s.pos[b], s.pos[c]) * sign
        area = 0.5 * np.linalg.norm(n)
        ua = np.array(s.uv[a]) * (ww, hh)
        ub = np.array(s.uv[b]) * (ww, hh)
        uc = np.array(s.uv[c]) * (ww, hh)
        uv_area = 0.5 * abs((ub[0] - ua[0]) * (uc[1] - ua[1]) - (uc[0] - ua[0]) * (ub[1] - ua[1]))
        for v in (a, b, c):
            vn[ids[v]] += n
            if uv_area > 1e-9 and area > 1e-9:
                texel[ids[v]] += math.sqrt(area / uv_area)  # world units per texel
                tcount[ids[v]] += 1
    lens = np.linalg.norm(vn, axis=1)
    vn = vn / np.maximum(lens, 1e-12)[:, None]
    texel = texel / np.maximum(tcount, 1)
    # a welded vertex on a UV seam gets the mean of its copies' heights, so the seam can't split
    hsum = np.zeros(nw)
    hcnt = np.zeros(nw)
    for v in range(len(s.pos)):
        hsum[ids[v]] += sample(hf, s.uv[v][0], s.uv[v][1])
        hcnt[ids[v]] += 1
    fixed = np.zeros(nw, bool)
    for v in range(len(s.pos)):
        if s.edge_fixed[v]:
            fixed[ids[v]] = True
    for v in range(len(s.pos)):
        i = ids[v]
        if fixed[i]:
            continue
        d = float(np.clip(hsum[i] / hcnt[i] * texel[i] * depth, -max_depth, max_depth))
        s.pos[v] = s.pos[v] + vn[i] * d


def to_mesh(model, s, shader, comment):
    """back to md5 weights; weights trimmed to the surface's own maximum count"""
    me = md5.Mesh()
    me.shader = shader
    me.comment = comment
    for v in range(len(s.pos)):
        w = sorted(s.w[v].items(), key=lambda kv: -kv[1])[:max(s.max_weights, 1)]
        total = sum(b for _, b in w)
        ws = len(me.weights)
        p = tuple(float(x) for x in s.pos[v])
        for j, b in w:
            jp, jq = model.joints[j][2], model.joints[j][3]
            me.weights.append((j, b / total, md5.quat_rotate(jq, md5.sub(p, jp), conj=True)))
        me.verts.append((s.uv[v][0], s.uv[v][1], ws, len(w)))
    me.tris = list(s.tris)
    return me


# ------------------------------------------------------------------------------------------------


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--game", required=True, help="Doom 3 folder (with base/ and d3xp/)")
    ap.add_argument("--meshes", required=True, help="extracted folder: models/... .md5mesh and PNG maps")
    ap.add_argument("--out", required=True, help="where the higher polygon meshes are written")
    ap.add_argument("--only", default="", help="only meshes whose path contains this")
    ap.add_argument("--levels", type=int, default=1, help="subdivision levels (each = 4x triangles)")
    ap.add_argument("--smooth", type=float, default=0.75, help="0 = flat split, 1 = full Loop smoothing")
    ap.add_argument("--depth", type=float, default=0.6, help="scale of the normal map's height")
    ap.add_argument("--max-depth", type=float, default=0.75, help="most a vertex moves, world units")
    ap.add_argument("--blur", type=float, default=1.5, help="height map blur, texels")
    ap.add_argument("--crease", type=float, default=60.0, help="angle (degrees) kept as a hard edge")
    a = ap.parse_args()

    materials = load_materials(a.game)
    crease_dot = math.cos(math.radians(a.crease))
    hf_cache = {}
    for path in sorted(glob.glob(os.path.join(a.meshes, "**", "*.md5mesh"), recursive=True)):
        rel = os.path.relpath(path, a.meshes).replace("\\", "/")
        if a.only and a.only.lower() not in rel.lower():
            continue
        model = md5.read_md5mesh(path)
        before = sum(len(m.tris) for m in model.meshes)
        new_meshes = []
        done = 0
        for me in model.meshes:
            nm = materials.get(me.shader.lower())
            png = None
            if nm:
                for cand in (nm + ".png", nm.replace("_local", "") + "_local.png"):
                    pth = os.path.join(a.meshes, cand)
                    if os.path.exists(pth):
                        png = pth
                        break
            if png is None or len(me.tris) < 8:
                new_meshes.append(me)  # no normal map (eyes, flashes, glass): left as it is
                continue
            if png not in hf_cache:
                hf_cache[png] = height_field(png, a.blur)
            s = Surf(model, me)
            sign = md5.winding_sign(model, me, [tuple(p) for p in s.pos])
            for _ in range(a.levels):
                s = subdivide(s, a.smooth, crease_dot, sign)
            displace(s, hf_cache[png], a.depth, a.max_depth, sign)
            new_meshes.append(to_mesh(model, s, me.shader, me.comment))
            done += 1
        if not done:
            continue
        model.meshes = new_meshes
        dst = os.path.join(a.out, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        md5.write_md5mesh(model, dst, "higher polygon version by d3hipoly.py %s (levels %d, smooth %.2f, "
                          "depth %.2f); joints unchanged" % (TOOL_VERSION, a.levels, a.smooth, a.depth))
        check = md5.read_md5mesh(dst)
        assert [j[:2] for j in check.joints] == [j[:2] for j in model.joints]
        after = sum(len(m.tris) for m in model.meshes)
        print("%-70s %6d -> %6d triangles" % (rel, before, after))


if __name__ == "__main__":
    main()
