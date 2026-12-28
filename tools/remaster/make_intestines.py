#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# Code Modification - Gore Intestines: makes our own intestines model for the d3remaster mod (no id
# data in it, CC BY-NC-SA 4.0 like the rest of the mod content):
#
#   models/d3remaster/gore/intestines.md5mesh          a coiled gut tube on a chain of joints
#   models/d3remaster/gore/intestines_wriggle.md5anim  waves running down the chain (looping)
#   models/d3remaster/gore/intestines_spill.md5anim    the coil unrolling out of a wound
#   af/zz_d3remaster_intestines.af                     a ragdoll chain, so the gut spills and
#                                                      piles up on the floor under physics
#   def/zz_d3remaster_intestines.def                   model decl + entityDef to spawn it
#
#   materials/zz_d3remaster_intestines.mtr             its material, from the gore set's wet blood
#
# The chain runs along +X in a loose S coil so it fits in a belly; joint "gut0" sits at the
# model's origin, which is where the game should place it (in the wound, pointing out).
#
# usage: python make_intestines.py [<mod folder>]   (default: mods/d3remaster of this repository)

import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
MOD = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "..", "mods", "d3remaster")

SEGMENTS = 18          # bones along the gut
SEG_LEN = 3.2          # world units per bone (a Doom unit is about an inch)
RADIUS = 1.15          # tube radius
SIDES = 8              # vertexes around the tube
RINGS_PER_SEG = 3      # rings of vertexes per bone
UV_REPEAT = 8.0        # world units along the gut per texture repeat
FPS = 24

# ------------------------------------------------------------------------------------------------
# small quaternion / vector helpers (x, y, z, w)
# ------------------------------------------------------------------------------------------------


def v_add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def v_sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def v_mul(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def v_dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def v_cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def v_norm(a):
    l = math.sqrt(v_dot(a, a))
    return v_mul(a, 1.0 / l) if l > 1e-9 else (1.0, 0.0, 0.0)


def q_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


def q_conj(q):
    return (-q[0], -q[1], -q[2], q[3])


def q_axis_angle(axis, ang):
    s = math.sin(ang * 0.5)
    a = v_norm(axis)
    return (a[0] * s, a[1] * s, a[2] * s, math.cos(ang * 0.5))


def q_rotate(q, v):
    p = q_mul(q_mul(q, (v[0], v[1], v[2], 0.0)), q_conj(q))
    return (p[0], p[1], p[2])


def q_from_to(a, b):
    """shortest rotation taking direction a to direction b"""
    a, b = v_norm(a), v_norm(b)
    d = v_dot(a, b)
    if d < -0.9999:
        return q_axis_angle((0.0, 0.0, 1.0), math.pi)
    c = v_cross(a, b)
    q = (c[0], c[1], c[2], 1.0 + d)
    l = math.sqrt(sum(x * x for x in q))
    return tuple(x / l for x in q)


def q_slerp(a, b, t):
    d = sum(x * y for x, y in zip(a, b))
    if d < 0.0:
        b, d = tuple(-x for x in b), -d
    if d > 0.9995:
        q = tuple(x + (y - x) * t for x, y in zip(a, b))
    else:
        th = math.acos(d)
        sa, sb = math.sin((1.0 - t) * th), math.sin(t * th)
        q = tuple((x * sa + y * sb) / math.sin(th) for x, y in zip(a, b))
    l = math.sqrt(sum(x * x for x in q))
    return tuple(x / l for x in q)


def catmull(p0, p1, p2, p3, t):
    t2, t3 = t * t, t * t * t
    return tuple(0.5 * (2.0 * p1[k] + (-p0[k] + p2[k]) * t + (2.0 * p0[k] - 5.0 * p1[k] + 4.0 * p2[k] - p3[k]) * t2 +
                        (-p0[k] + 3.0 * p1[k] - 3.0 * p2[k] + p3[k]) * t3) for k in range(3))


def md5_quat(q):
    """md5 files store x y z of a unit quaternion whose w is negative"""
    if q[3] > 0.0:
        q = tuple(-x for x in q)
    return q[:3]


def f(x):
    s = "%.6f" % x
    s = s.rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


# ------------------------------------------------------------------------------------------------
# skeleton: a loose S coil in the XY plane with a little rise, so it reads as a pile of loops
# ------------------------------------------------------------------------------------------------


def coil_points(n, seg):
    pts = [(0.0, 0.0, 0.0)]
    ang = 0.0
    for i in range(n):
        # turn one way for the first half and back the other way: an S of two loops
        turn = 0.62 if (i // (n // 2)) == 0 else -0.62
        ang += turn
        p = pts[-1]
        rise = 0.35 * math.sin(i * 0.9)
        pts.append((p[0] + seg * math.cos(ang), p[1] + seg * math.sin(ang), p[2] + rise))
    return pts


def bind_skeleton():
    pts = coil_points(SEGMENTS, SEG_LEN)
    joints = [("origin", -1, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))]
    for i in range(SEGMENTS + 1):
        a = pts[i]
        b = pts[i + 1] if i < SEGMENTS else v_add(pts[i], v_sub(pts[i], pts[i - 1]))
        q = q_from_to((1.0, 0.0, 0.0), v_sub(b, a))
        joints.append(("gut%d" % i, len(joints) - 1, a, q))
    return joints


# ------------------------------------------------------------------------------------------------
# mesh: a tube with sausage bulges, rings blended between neighbouring joints
# ------------------------------------------------------------------------------------------------


def write_mesh(path, joints):
    verts, tris, weights = [], [], []
    total_len = SEGMENTS * SEG_LEN
    rings = SEGMENTS * RINGS_PER_SEG + 1
    prev_up = None
    for r in range(rings):
        t = r / float(RINGS_PER_SEG)          # position along the chain, in bones
        seg = min(int(t), SEGMENTS - 1)
        frac = t - seg
        ja, jb = 1 + seg, 2 + seg
        pa, qa = joints[ja][2], joints[ja][3]
        pb, qb = joints[jb][2], joints[jb][3]
        # a Catmull-Rom curve through the joints and a frame turned smoothly from one bone to the
        # next: straight bones with a hard turn at every joint made kinks along the tube
        p0 = joints[max(ja - 1, 1)][2]
        p3 = joints[min(jb + 1, len(joints) - 1)][2]
        centre = catmull(p0, pa, pb, p3, frac)
        # the ring frame is carried along the curve without twisting (parallel transport): the
        # bones' own roll changes from joint to joint and twisted the tube where loops cross
        e = 1e-3
        ahead = catmull(p0, pa, pb, p3, min(frac + e, 1.0))
        behind = catmull(p0, pa, pb, p3, max(frac - e, 0.0))
        tangent = v_norm(v_sub(ahead, behind))
        if prev_up is None:
            prev_up = (0.0, 0.0, 1.0)
        up = v_norm(v_sub(prev_up, v_mul(tangent, v_dot(prev_up, tangent))))
        prev_up = up
        side = v_cross(up, tangent)
        # bulges every bone, thinner towards the cut end, narrow "pinches" between them
        bulge = 1.0 + 0.18 * math.cos(frac * 2.0 * math.pi)
        taper = 1.0 - 0.25 * (t / SEGMENTS)
        rad = RADIUS * bulge * taper
        wb = frac * frac * (3.0 - 2.0 * frac)  # smooth weight blend from joint a to joint b
        if t >= SEGMENTS:
            wb = 1.0
        for s in range(SIDES + 1):
            ang = s / float(SIDES) * 2.0 * math.pi
            p = v_add(centre, v_add(v_mul(side, math.cos(ang) * rad), v_mul(up, math.sin(ang) * rad)))
            u = s / float(SIDES)
            v = (t * SEG_LEN) / UV_REPEAT
            ws = len(weights)
            ws_list = [(ja, 1.0 - wb), (jb, wb)] if 0.0 < wb < 1.0 else [(jb if wb >= 1.0 else ja, 1.0)]
            for j, b in ws_list:
                jp, jq = joints[j][2], joints[j][3]
                off = q_rotate(q_conj(jq), v_sub(p, jp))
                weights.append((j, b, off))
            verts.append((u, v, ws, len(ws_list)))
    stride = SIDES + 1
    for r in range(rings - 1):
        for s in range(SIDES):
            a = r * stride + s
            b = a + 1
            c = a + stride
            d = c + 1
            # clockwise seen from outside, like id's meshes
            tris.append((a, c, b))
            tris.append((b, c, d))
    # round caps at both ends: a fan to a centre vertex
    for end in (0, rings - 1):
        jn = 1 if end == 0 else 1 + SEGMENTS
        jp, jq = joints[jn][2], joints[jn][3]
        axis = q_rotate(jq, (1.0, 0.0, 0.0))
        ring0 = end * stride
        cen = (0.0, 0.0, 0.0)
        for s in range(SIDES):
            vs = verts[ring0 + s]
            w = weights[vs[2]]
            cen = v_add(cen, v_add(joints[w[0]][2], q_rotate(joints[w[0]][3], w[2])))
        cen = v_mul(cen, 1.0 / SIDES)
        cen = v_add(cen, v_mul(axis, -RADIUS * 0.6 if end == 0 else RADIUS * 0.6))
        ws = len(weights)
        weights.append((jn, 1.0, q_rotate(q_conj(jq), v_sub(cen, jp))))
        verts.append((0.5, 0.0 if end == 0 else total_len / UV_REPEAT, ws, 1))
        ci = len(verts) - 1
        for s in range(SIDES):
            a, b = ring0 + s, ring0 + s + 1
            tris.append((ci, a, b) if end == 0 else (ci, b, a))

    o = ["MD5Version 10", 'commandline "d3remaster make_intestines.py (our own model, CC BY-NC-SA 4.0)"', "",
         "numJoints %d" % len(joints), "numMeshes 1", "", "joints {"]
    for name, parent, p, q in joints:
        mq = md5_quat(q)
        o.append('\t"%s"\t%d ( %s %s %s ) ( %s %s %s )' % (name, parent, f(p[0]), f(p[1]), f(p[2]),
                                                          f(mq[0]), f(mq[1]), f(mq[2])))
    o += ["}", "", "mesh {", '\tshader "d3remaster/gore/intestines"', "", "\tnumverts %d" % len(verts)]
    for i, (u, v, ws, wc) in enumerate(verts):
        o.append("\tvert %d ( %s %s ) %d %d" % (i, f(u), f(v), ws, wc))
    o += ["", "\tnumtris %d" % len(tris)]
    for i, t in enumerate(tris):
        o.append("\ttri %d %d %d %d" % (i, t[0], t[1], t[2]))
    o += ["", "\tnumweights %d" % len(weights)]
    for i, (j, b, off) in enumerate(weights):
        o.append("\tweight %d %d %s ( %s %s %s )" % (i, j, f(b), f(off[0]), f(off[1]), f(off[2])))
    o += ["}", ""]
    with open(path, "w", newline="\n") as fh:
        fh.write("\n".join(o))
    return len(verts), len(tris)


# ------------------------------------------------------------------------------------------------
# animations: local joint rotations on top of the bind pose, written as full frames
# ------------------------------------------------------------------------------------------------


def local_bind(joints):
    out = []
    for name, parent, p, q in joints:
        if parent < 0:
            out.append((p, q))
        else:
            pp, pq = joints[parent][2], joints[parent][3]
            lq = q_mul(q_conj(pq), q)
            lp = q_rotate(q_conj(pq), v_sub(p, pp))
            out.append((lp, lq))
    return out


def write_anim(path, joints, frames_local, frame_rate):
    """frames_local: per frame a list of (local pos, local quat) per joint"""
    n = len(joints)
    nf = len(frames_local)
    # bounds from the world positions of every frame, padded by the tube radius
    bounds = []
    for fr in frames_local:
        world = []
        for i, (lp, lq) in enumerate(fr):
            parent = joints[i][1]
            if parent < 0:
                world.append((lp, lq))
            else:
                pp, pq = world[parent]
                world.append((v_add(pp, q_rotate(pq, lp)), q_mul(pq, lq)))
        xs = [w[0] for w in world]
        lo = tuple(min(p[k] for p in xs) - RADIUS * 1.5 for k in range(3))
        hi = tuple(max(p[k] for p in xs) + RADIUS * 1.5 for k in range(3))
        bounds.append((lo, hi))
    base = local_bind(joints)
    o = ["MD5Version 10", 'commandline "d3remaster make_intestines.py"', "",
         "numFrames %d" % nf, "numJoints %d" % n, "frameRate %d" % frame_rate,
         "numAnimatedComponents %d" % (6 * n), "", "hierarchy {"]
    for i, (name, parent, _, _) in enumerate(joints):
        o.append('\t"%s"\t%d 63 %d' % (name, parent, 6 * i))
    o += ["}", "", "bounds {"]
    for lo, hi in bounds:
        o.append("\t( %s %s %s ) ( %s %s %s )" % tuple(f(x) for x in lo + hi))
    o += ["}", "", "baseframe {"]
    for lp, lq in base:
        mq = md5_quat(lq)
        o.append("\t( %s %s %s ) ( %s %s %s )" % (f(lp[0]), f(lp[1]), f(lp[2]), f(mq[0]), f(mq[1]), f(mq[2])))
    o.append("}")
    for k, fr in enumerate(frames_local):
        o += ["", "frame %d {" % k]
        for lp, lq in fr:
            mq = md5_quat(lq)
            o.append("\t%s %s %s %s %s %s" % (f(lp[0]), f(lp[1]), f(lp[2]), f(mq[0]), f(mq[1]), f(mq[2])))
        o.append("}")
    o.append("")
    with open(path, "w", newline="\n") as fh:
        fh.write("\n".join(o))


def wriggle_frames(joints, seconds=2.0):
    """two waves (side to side and up and down) running from the wound to the free end; loops"""
    base = local_bind(joints)
    nf = int(seconds * FPS)
    frames = []
    for k in range(nf + 1):
        ph = 2.0 * math.pi * k / nf
        fr = []
        for i, (lp, lq) in enumerate(base):
            if i < 2:
                fr.append((lp, lq))
                continue
            along = (i - 1) / float(SEGMENTS)
            amp = 0.10 + 0.22 * along        # the free end moves the most
            yaw = amp * math.sin(ph - along * 2.0 * math.pi * 1.5)
            pitch = 0.6 * amp * math.sin(2.0 * ph - along * 2.0 * math.pi + 1.3)
            q = q_mul(lq, q_mul(q_axis_angle((0, 0, 1), yaw), q_axis_angle((0, 1, 0), pitch)))
            fr.append((lp, q))
        frames.append(fr)
    return frames


def spill_frames(joints, seconds=1.5):
    """starts curled up tight in the wound and unrolls into the bind coil, wriggling a little"""
    base = local_bind(joints)
    nf = int(seconds * FPS)
    frames = []
    for k in range(nf + 1):
        t = k / float(nf)
        fr = []
        for i, (lp, lq) in enumerate(base):
            if i < 2:
                fr.append((lp, lq))
                continue
            along = (i - 1) / float(SEGMENTS)
            # the part near the wound comes out first: each joint unrolls in its own time window
            local_t = min(max((t * 1.6 - along * 0.6), 0.0), 1.0)
            ease = local_t * local_t * (3.0 - 2.0 * local_t)
            curl = (1.0 - ease) * 1.1
            twitch = 0.12 * (1.0 - ease) * math.sin(t * 30.0 + i)
            q = q_mul(lq, q_mul(q_axis_angle((0, 0, 1), curl + twitch), q_axis_angle((0, 1, 0), 0.4 * (1.0 - ease))))
            fr.append((v_mul(lp, 0.35 + 0.65 * ease), q))
        frames.append(fr)
    return frames


# ------------------------------------------------------------------------------------------------
# ragdoll and definitions
# ------------------------------------------------------------------------------------------------


def write_af(path):
    o = ["// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: LICENSE.txt in mods/d3remaster",
         "// SPDX-License-Identifier: CC-BY-NC-SA-4.0",
         "// d3remaster intestines ragdoll (made by tools/remaster/make_intestines.py; CC BY-NC-SA 4.0)",
         "// One bone body per gut segment, ball and socket joints with cone limits between them.",
         "", "articulatedFigure d3remaster_intestines {", "", "settings {",
         '\tmodel "d3remaster_intestines"', '\tskin ""', "\tfriction 0.02, 0.02, 0.9, 0.6",
         "\tsuspendSpeed 20, 30, 40, 60", "\tnoMoveTime 1.5", "\tnoMoveTranslation 6", "\tnoMoveRotation 8",
         "\tminMoveTime -1", "\tmaxMoveTime 12", "\ttotalMass 8", "\tcontents corpse",
         "\tclipMask solid, corpse", "\tselfCollision 0", "}", ""]
    for i in range(SEGMENTS):
        # every joint has to be in a body: the first holds the origin, the last the free end
        if i == 0:
            contained = '"*origin -*gut1"'
        elif i == SEGMENTS - 1:
            contained = '"*gut%d"' % i
        else:
            contained = '"*gut%d -*gut%d"' % (i, i + 1)
        # Code Modification - Gore Intestines: idAF::Load refuses a ragdoll whose first body does not
        # move the origin joint, so seg0 drives "origin" (position and orientation).
        if i == 0:
            o.append("// the engine refuses a ragdoll whose first body does not move the origin joint")
            drive = ['\tjoint "origin"', "\tmod both"]
        else:
            drive = ['\tjoint "gut%d"' % i, "\tmod orientation"]
        # End of Code Modification - Gore Intestines
        o += ['body "seg%d" {' % i] + drive + [
              '\tmodel bone( joint( "gut%d" ), joint( "gut%d" ), %s )' % (i, i + 1, f(RADIUS * 1.6)),
              '\torigin bonecenter( "gut%d", "gut%d" )' % (i, i + 1), "\tdensity 0.25",
              "\tfriction 0.02, 0.02, 0.9", "\tcontents corpse", "\tclipMask solid, corpse",
              "\tselfCollision 0", "\tcontainedJoints %s" % contained, "}", ""]
    for i in range(1, SEGMENTS):
        o += ['ballAndSocketJoint "link%d" {' % i, '\tbody1 "seg%d"' % i, '\tbody2 "seg%d"' % (i - 1),
              '\tanchor joint( "gut%d" )' % i,
              '\tconeLimit bonedir( "gut%d", "gut%d" ), 55, bonedir( "gut%d", "gut%d" )' % (i - 1, i, i, i + 1),
              "\tfriction 0.6", "}", ""]
    o += ["}", ""]
    with open(path, "w", newline="\n") as fh:
        fh.write("\n".join(o))


DEF = """// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: LICENSE.txt in mods/d3remaster
// SPDX-License-Identifier: CC-BY-NC-SA-4.0
// d3remaster intestines (made by tools/remaster/make_intestines.py; CC BY-NC-SA 4.0)
//
// d3remaster_intestines           the model; anims "wriggle" (loops, for guts hanging out of a body)
//                                 and "spill" (unrolls out of a wound, then hand over to wriggle)
// d3remaster_gibs_intestines      a ragdoll of it to spawn in a belly wound and throw: spills out and
//                                 piles up on the floor. "gut0" (the model origin) is the wound end.

model d3remaster_intestines {
	mesh						models/d3remaster/gore/intestines.md5mesh
	anim af_pose				models/d3remaster/gore/intestines_wriggle.md5anim
	anim wriggle				models/d3remaster/gore/intestines_wriggle.md5anim
	anim spill					models/d3remaster/gore/intestines_spill.md5anim
}

entityDef d3remaster_gibs_intestines {
	"spawnclass"				"idAFEntity_Generic"
	"model"						"d3remaster_intestines"
	"articulatedFigure"			"d3remaster_intestines"
	"bleed"						"1"
	"mtr_splat_flesh"			"d3remaster/gore/splat_floor1"
	"smoke_wound_flesh"			"bloodwound.smoke"
	"sleep"						"0"
	"removeDelay"				"30"
}
"""


MTR = """// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: LICENSE.txt in mods/d3remaster
// SPDX-License-Identifier: CC-BY-NC-SA-4.0
// d3remaster intestines material (made by tools/remaster/make_intestines.py; CC BY-NC-SA 4.0)
// The gore set's wet blood, tinted towards pale pink gut, glossy and slimy.

d3remaster/gore/intestines {
	qer_editorimage textures/d3remaster/gore/wet_d.jpg
	flesh
	{
		blend diffusemap
		map textures/d3remaster/gore/wet_d.jpg
		red 1.35
		green 0.85
		blue 0.8
	}
	bumpmap textures/d3remaster/gore/wet_local.jpg
	// the Vulkan renderer takes the specular map as the reflectance itself: the bright red one looked like jam
	pbrParms 0.25 0
	specularmap textures/d3remaster/gore/wet_s.tga
}
"""


def main():
    mdl_dir = os.path.join(MOD, "models", "d3remaster", "gore")
    for d in (mdl_dir, os.path.join(MOD, "af"), os.path.join(MOD, "def")):
        os.makedirs(d, exist_ok=True)
    joints = bind_skeleton()
    nv, nt = write_mesh(os.path.join(mdl_dir, "intestines.md5mesh"), joints)
    write_anim(os.path.join(mdl_dir, "intestines_wriggle.md5anim"), joints, wriggle_frames(joints), FPS)
    write_anim(os.path.join(mdl_dir, "intestines_spill.md5anim"), joints, spill_frames(joints), FPS)
    write_af(os.path.join(MOD, "af", "zz_d3remaster_intestines.af"))
    with open(os.path.join(MOD, "def", "zz_d3remaster_intestines.def"), "w", newline="\n") as fh:
        fh.write(DEF)
    os.makedirs(os.path.join(MOD, "materials"), exist_ok=True)
    with open(os.path.join(MOD, "materials", "zz_d3remaster_intestines.mtr"), "w", newline="\n") as fh:
        fh.write(MTR)
    print("intestines: %d joints, %d vertexes, %d triangles" % (len(joints), nv, nt))


if __name__ == "__main__":
    main()
# End of Code Modification - Gore Intestines
