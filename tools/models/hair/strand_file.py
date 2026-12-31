# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes a head's file of strands, see neo/renderer/StrandHair.h and the layout at the top of StrandHair.cpp.

Used by strand_hair.py (grows strands on the heads of the game) and blender_strands.py (hair combed in Blender).
Needs only numpy, so that it also runs inside Blender.
"""
import struct
import numpy as np

VERSION = 1
MOST_POINTS = 32

def rotate(q, v):
    """v turned by the quaternions q (x y z w)"""
    u, w = q[..., :3], q[..., 3:]; t = 2*np.cross(u, v); return v+w*t+np.cross(u, t)

def to_joint(pos, quat, joint, P):
    """points of the model in the space of their joints; pos, quat: the joints of the .md5mesh"""
    return rotate(quat[joint]*np.array([-1, -1, -1, 1.0]), P-pos[joint])

def resample(lines, points):
    """lines (strand, any, xyz) as the same number of points each, evenly spaced along them"""
    out = np.empty((len(lines), points, 3))
    for i, line in enumerate(lines):
        line = np.asarray(line, float); d = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))])
        at = np.linspace(0, d[-1], points)
        for k in range(3): out[i, :, k] = np.interp(at, d, line[:, k])
    return out

DEEPEST = 4.0		# layers of hair over a point that count as depth 1: STRAND_DENSITY in hair_strands.glsl

def depths(P, center, width, tip_width, cells=24):
    """How deep every point lies in the hair, 0 = open air .. 1 = DEEPEST layers of strands or more between it and the
    air, in its direction from the middle of the head. Measured on these strands and not on a real head's: the light gets
    through the same gaps between them as the eye does."""
    v = P-center; r = np.linalg.norm(v, axis=-1); d = v/np.maximum(r[..., None], 1e-6)
    # the directions as squares of a cube
    face = np.abs(d).argmax(-1); major = np.take_along_axis(d, face[..., None], -1)[..., 0]
    a = np.take_along_axis(d, ((face+1)%3)[..., None], -1)[..., 0]/np.abs(major); b = np.take_along_axis(d, ((face+2)%3)[..., None], -1)[..., 0]/np.abs(major)
    cell = lambda x: np.clip(((x*0.5+0.5)*cells).astype(int), 0, cells-1)
    key = (((face*2+(major > 0))*cells+cell(a))*cells+cell(b)).ravel(); flat = r.ravel()
    # what a point's piece of ribbon hides of its square, seen from the middle of the head
    points = P.shape[1]; piece = np.linalg.norm(np.gradient(P, axis=1), axis=-1)*(width*(1+(tip_width-1)*np.linspace(0, 1, points)))[None]
    square = (2.0/cells)**2/(1+a*a+b*b)**1.5*np.maximum(r, 1e-3)**2; hides = (piece/square).ravel()
    # the points of a square, the outermost first, each under the sum of those before it
    order = np.lexsort((-flat, key)); sorted_key = key[order]; total = np.cumsum(hides[order])-hides[order]
    first = np.concatenate([[True], sorted_key[1:] != sorted_key[:-1]]); before = np.maximum.accumulate(np.where(first, total, 0))
    depth = np.empty(len(flat)); depth[order] = (total-before)/DEEPEST
    return np.clip(depth, 0, 1).reshape(r.shape)

def choose_guides(P, joint, count, rng):
    """which strands lead the others: spread over the head, at least one for every joint that has hair"""
    roots = P[:, 0]; count = max(min(count, len(P)), len(np.unique(joint))); chosen = [int(np.nonzero(joint == j)[0][0]) for j in np.unique(joint)]
    near = np.min([((roots-roots[c])**2).sum(1) for c in chosen], 0)
    while len(chosen) < count:
        c = int(near.argmax()); chosen.append(c); near = np.minimum(near, ((roots-roots[c])**2).sum(1))
    chosen = np.array(chosen); guide = np.empty(len(P), int)
    for j in np.unique(joint):
        mine = np.nonzero(joint == j)[0]; lead = chosen[joint[chosen] == j]
        # the nearest guide whose whole length runs beside the strand, not only its root
        for i in range(0, len(mine), 512):
            part = mine[i:i+512]; d = ((P[part][:, None, ::2]-P[lead][None, :, ::2])**2).sum((-1, -2)); guide[part] = d.argmin(1)
        where = {int(c): k for k, c in enumerate(chosen)}; guide[mine] = [where[int(lead[g])] for g in guide[mine]]
    return chosen, guide

def group(material, P, joint, pos, quat, center_joint, center, replaces=(), uv=None, guides=None, width=0.014, tip_width=0.4,
          stiffness=(0.5, 0.06), damping=0.12, gravity=1.0, spheres=(), seed=1):
    """One part of a head's hair.

    P: strands as (strand, point, xyz) in the space of the model, root first. joint: the joint each strand hangs on
    (index in pos/quat). center: the middle of the head in the model. spheres: (joint, centre in the model, radius),
    what the hair may not fall into. guides: how many strands are moved, a tenth of them if not said.
    The strands are shuffled, so that the first ones of the file cover the whole head (the engine draws fewer far away)."""
    P = np.asarray(P, float); joint = np.asarray(joint, int); n, points = P.shape[:2]; assert 2 <= points <= MOST_POINTS
    rng = np.random.default_rng(seed); order = rng.permutation(n); P, joint = P[order], joint[order]
    uv = np.zeros((n, 2)) if uv is None else np.asarray(uv, float)[order]
    lead, guide = choose_guides(P, joint, guides or max(n//10, 1), rng); depth = depths(P, np.asarray(center, float), width, tip_width)
    return dict(material=material, replaces=list(replaces), P=P, joint=joint, uv=uv, lead=lead, guide=guide, depth=depth, width=width,
                tip_width=tip_width, stiffness=stiffness, damping=damping, gravity=gravity, pos=pos, quat=quat,
                center=(center_joint, np.asarray(center, float)), spheres=list(spheres))

def write(path, names, groups):
    """names: the joints of the .md5mesh. groups: what group() returned"""
    used = sorted({int(j) for g in groups for j in list(g['joint'])+[g['center'][0]]+[s[0] for s in g['spheres']]}); slot = {j: i for i, j in enumerate(used)}
    text = lambda s: struct.pack('<i', len(s.encode()))+s.encode(); floats = lambda a: np.asarray(a, '<f4').tobytes()
    out = [b'D3STRAND', struct.pack('<ii', VERSION, len(used))]+[text(names[j]) for j in used]+[struct.pack('<i', len(groups))]
    for g in groups:
        P, joint, lead, pos, quat = g['P'], g['joint'], g['lead'], g['pos'], g['quat']; n, points = P.shape[:2]
        out += [text(g['material']), struct.pack('<i', len(g['replaces']))]+[text(r) for r in g['replaces']]
        out += [struct.pack('<iii', points, len(lead), n), floats([g['width'], g['tip_width'], *g['stiffness'], g['damping'], g['gravity']])]
        j, c = g['center']; out += [struct.pack('<i', slot[j]), floats(to_joint(pos, quat, j, c)), struct.pack('<i', len(g['spheres']))]
        for j, c, radius in g['spheres']: out += [struct.pack('<i', slot[j]), floats(to_joint(pos, quat, j, np.asarray(c, float))), floats([radius])]
        local = to_joint(pos, quat, joint[:, None], P)		# every strand in the space of its own joint, which is its guide's
        for i in lead: out += [struct.pack('<i', slot[int(joint[i])]), floats(local[i])]
        offsets = np.concatenate([local-local[lead[g['guide']]], g['depth'][..., None]], -1)
        for i in range(n): out += [struct.pack('<i', int(g['guide'][i])), floats(g['uv'][i]), floats(offsets[i])]
    with open(path, 'wb') as f: f.write(b''.join(out))
    return sum(len(g['P']) for g in groups)

MATERIAL = '''%s
{
	strandHair
	hairMelanin		%.3f %.3f
	hairTint		%.3f %.3f %.3f
	hairRoughness	%.2f %.2f
	hairVariation	%.2f
	hairGrey		%.2f
	hairRootTip		%.2f %.2f
	noselfShadow
	nonsolid
%s}
'''

def material(name, melanin=0.8, redness=0.25, tint=(1, 1, 1), roughness=0.3, radial=0.3, variation=0.15, grey=0.0, root=1.0, tip=1.0, dye_map=None):
    """the text of a strand material (Material.cpp); dye_map: a picture of the scalp that tints the hair growing there"""
    return MATERIAL % (name, melanin, redness, *tint, roughness, radial, variation, grey, root, tip, '\tdiffusemap\t%s\n' % dye_map if dye_map else '')

def spread(around):
    a = around; return 5.969-0.215*a+2.532*a**2-10.73*a**3+5.574*a**4+0.245*a**5

def look(melanin, redness, around=0.3):
    """the colour a head of such hair shows, as the engine works it out (hair_color.glsl), in display values"""
    amount = -np.log(max(1-melanin, 1e-4)); absorb = amount*((1-redness)*np.array([0.506, 0.841, 1.653])+redness*np.array([0.343, 0.733, 1.924]))
    return np.sqrt(np.exp(-np.sqrt(absorb)*spread(around)))

def pigment(color, around=0.3):
    """melanin, redness and tint that come closest to a colour in display values: the pigments first, dye for the rest"""
    color = np.asarray(color, float); best = None
    for m in np.linspace(0, 0.995, 200):
        for r in np.linspace(0, 1, 21):
            c = look(m, r, around); d = ((np.log(c+0.02)-np.log(color+0.02))**2).sum()
            if best is None or d < best[0]: best = (d, m, r, c)
    _, m, r, c = best; tint = np.clip(color/np.maximum(c, 1e-3), 0, 1); return float(m), float(r), tuple(tint/max(tint.max(), 1e-3))
