#!/usr/bin/env python3
# d3eyes.py - glowing red demon eyes for Doom 3 / Resurrection of Evil .md5mesh files
#
# Copyright (C) 2026 the Dhewm3Enhanced contributors
# This program is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. See COPYING.txt.
#
# The stock materials have no glow stage for the eyes and they are id's files, so instead of
# changing them every eye gets a small dome of new geometry over it with our own additive, unlit
# material (d3remaster/eyes/glow_red): the HDR bloom of the Vulkan renderer makes it shine. The
# dome takes the skin's own weights where it sits, so it follows the head in every animation, and
# no joint is added.
#
# Where the eyes are comes from a table (eyes.json, made by looking at each monster): per mesh a
# list of eyes as the md5 UV of the eye's centre on a given surface and a radius in world units.
# Mirrored UV layouts put both eyes on the same UV: every triangle that holds the UV gets an eye,
# and points closer than the radius are merged.
#
# Run it after d3hipoly.py. The meshes are id's data from the player's own
# copy: the output is for their own use and never stored in the repository.
#
# usage: d3eyes.py --table eyes.json --meshes <dir with models/> --out <dir> [--scale 1.0]
#        d3eyes.py --assets <mod folder>     writes the glow texture and material (our own content)

import argparse
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import d3md5 as md5

TOOL_VERSION = "1.0"
SIDES = 10

MATERIAL = """// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: LICENSE.txt in mods/d3remaster
// SPDX-License-Identifier: CC-BY-NC-SA-4.0
// d3remaster glowing demon eyes (written by tools/remaster/d3eyes.py --assets; CC BY-NC-SA 4.0)
// Additive and unlit, brighter than 1 so the HDR bloom picks it up; a slow throb. Off once the
// demon dies (idAI::Killed sets shaderParm 11 to 1 on the body and its head).

d3remaster/eyes/glow_red {
	qer_editorimage textures/d3remaster/eyes/glow.tga
	noShadows
	translucent
	nonsolid
	noimpact
	polygonOffset 1
	{
		if ( parm11 == 0 )
		blend add
		map textures/d3remaster/eyes/glow.tga
		clamp
		red 3.2 + 0.6 * sintable[ time * 0.35 ]
		green 0.35
		blue 0.12
	}
}
"""


def write_assets(mod):
    from PIL import Image
    import numpy as np
    tex = os.path.join(mod, "textures", "d3remaster", "eyes")
    os.makedirs(tex, exist_ok=True)
    n = 64
    y, x = np.mgrid[0:n, 0:n]
    r = np.hypot(x - (n - 1) / 2.0, y - (n - 1) / 2.0) / (n / 2.0)
    # a hot pupil, a glowing iris and a soft halo that fades to black at the dome's rim
    core = np.clip(1.0 - r / 0.25, 0.0, 1.0) ** 0.5
    iris = np.clip(1.0 - r / 0.65, 0.0, 1.0) ** 1.5 * 0.75
    halo = np.clip(1.0 - r, 0.0, 1.0) ** 3 * 0.35
    v = np.clip(core + iris + halo, 0.0, 1.0)
    img = (np.stack([v, v, v], axis=2) * 255).astype(np.uint8)
    Image.fromarray(img).save(os.path.join(tex, "glow.tga"))
    mat = os.path.join(mod, "materials")
    os.makedirs(mat, exist_ok=True)
    with open(os.path.join(mat, "zz_d3remaster_eyes.mtr"), "w", newline="\n") as f:
        f.write(MATERIAL)
    print("eye glow texture and material written to", mod)


def uv_hits(model, mesh, pos, u, v):
    """(position, normal, weights) of every triangle whose UV holds (u, v)"""
    hits = []
    for (a, b, c) in mesh.tris:
        ua, ub, uc = mesh.verts[a][:2], mesh.verts[b][:2], mesh.verts[c][:2]
        den = (ub[1] - uc[1]) * (ua[0] - uc[0]) + (uc[0] - ub[0]) * (ua[1] - uc[1])
        if abs(den) < 1e-12:
            continue
        l0 = ((ub[1] - uc[1]) * (u - uc[0]) + (uc[0] - ub[0]) * (v - uc[1])) / den
        l1 = ((uc[1] - ua[1]) * (u - uc[0]) + (ua[0] - uc[0]) * (v - uc[1])) / den
        l2 = 1.0 - l0 - l1
        if min(l0, l1, l2) < -1e-4:
            continue
        p = md5.add(md5.add(md5.mul(pos[a], l0), md5.mul(pos[b], l1)), md5.mul(pos[c], l2))
        # id's winding makes (b-a)x(c-a) point into the skin: turn it round to face out
        n = md5.norm(md5.cross(md5.sub(pos[c], pos[a]), md5.sub(pos[b], pos[a])))
        w = {}
        for vi, l in ((a, l0), (b, l1), (c, l2)):
            for j, bias in md5.vert_weights(mesh, vi):
                w[j] = w.get(j, 0.0) + bias * l
        hits.append((p, n, w))
    return hits


def add_eye(model, out, p, n, weights, radius, max_weights, skin):
    """a low dome over the eye, facing out along n, lifted clear of the skin around it"""
    ax = md5.norm(md5.cross(n, (0.0, 0.0, 1.0) if abs(n[2]) < 0.9 else (1.0, 0.0, 0.0)))
    ay = md5.cross(n, ax)
    w = sorted(weights.items(), key=lambda kv: -kv[1])[:max_weights]
    total = sum(b for _, b in w)

    def vert(q, uv):
        ws = len(out.weights)
        for j, b in w:
            jp, jq = model.joints[j][2], model.joints[j][3]
            out.weights.append((j, b / total, md5.quat_rotate(jq, md5.sub(q, jp), conj=True)))
        out.verts.append((uv[0], uv[1], ws, len(w)))
        return len(out.verts) - 1

    # Eyes sit in sockets: the brow and cheeks around them rise above the eye's tangent plane (more
    # so on d3hipoly meshes) and would bury a dome laid on that plane. Lift the whole dome above
    # the highest skin point within its reach, plus a small gap.
    lift = 0.0
    for q in skin:
        d = md5.sub(q, p)
        h = md5.dot(d, n)
        # only the skin around the socket: deeper than a few radii is the other side of the head
        if lift < h < radius * 3.0 and md5.length(md5.sub(d, md5.mul(n, h))) < radius * 1.1:
            lift = h
    p = md5.add(p, md5.mul(n, lift + radius * 0.05))
    # highest in the middle
    centre = vert(md5.add(p, md5.mul(n, radius * 0.35)), (0.5, 0.5))
    rim = []
    for s in range(SIDES):
        ang = s / float(SIDES) * 2.0 * math.pi
        d = md5.add(md5.mul(ax, math.cos(ang)), md5.mul(ay, math.sin(ang)))
        rim.append(vert(md5.add(p, md5.add(md5.mul(d, radius), md5.mul(n, radius * 0.1))),
                        (0.5 + 0.5 * math.cos(ang), 0.5 + 0.5 * math.sin(ang))))
    for s in range(SIDES):
        a, b = rim[s], rim[(s + 1) % SIDES]
        # id's winding: (b-a)x(c-a) points into the surface
        out.tris.append((centre, b, a))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--table", help="eyes.json")
    ap.add_argument("--meshes", help="folder with models/ (d3hipoly.py output or the extracted meshes)")
    ap.add_argument("--out", help="where the meshes with eyes are written")
    ap.add_argument("--scale", type=float, default=1.0, help="size of the glow against the table's radius")
    ap.add_argument("--assets", help="write the glow texture and material into this mod folder")
    a = ap.parse_args()
    if a.assets:
        write_assets(a.assets)
        if not a.table:
            return
    table = json.load(open(a.table))
    for rel, eyes in sorted(table.items()):
        src = os.path.join(a.meshes, rel)
        if not os.path.exists(src):
            print("  %s: not found in %s" % (rel, a.meshes))
            continue
        model = md5.read_md5mesh(src)
        out = md5.Mesh()
        out.shader = "d3remaster/eyes/glow_red"
        out.comment = "// d3eyes: glowing eyes"
        placed = []
        skin = []
        for me in model.meshes:
            if not me.comment.startswith("// d3"):
                skin += [md5.vert_position(model, me, vi) for vi in range(len(me.verts))]
        for eye in eyes:
            r = float(eye["radius"]) * a.scale
            for me in model.meshes:
                if me.shader.lower() != eye["shader"].lower():
                    continue
                pos = [md5.vert_position(model, me, vi) for vi in range(len(me.verts))]
                for p, n, w in uv_hits(model, me, pos, float(eye["u"]), float(eye["v"])):
                    if any(md5.length(md5.sub(p, q)) < r for q in placed):
                        continue
                    placed.append(p)
                    add_eye(model, out, p, n, w, r, max(len(md5.vert_weights(me, 0)), 4), skin)
        if not placed:
            print("  %s: no triangle holds the eye UVs" % rel)
            continue
        model.meshes.append(out)
        dst = os.path.join(a.out, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        md5.write_md5mesh(model, dst, "glowing eyes added by d3eyes.py %s; joints unchanged" % TOOL_VERSION)
        print("%-70s %d eyes" % (rel, len(placed)))


if __name__ == "__main__":
    main()
