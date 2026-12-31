# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Grows hair of single strands on a head of the game, see neo/renderer/StrandHair.h.

	strand_hair.py HEAD.md5mesh SKIN_TEXTURE NAME OUTPUT_FOLDER [STRANDS]

The same heads, places, lengths, colours and combing as the layered strips of hair.py (STYLES): every strip there is a lock
here, and the strands of a lock grow around it. So both kinds of hair of a head look like the same haircut, and the engine can
show the strips far away and the strands up close (the strands name the strip materials they stand in for).
STRANDS: about how many for the hair of the scalp, 14000 if not said. Brows and beards get fewer.

It writes OUTPUT_FOLDER/<path of the head>.strands and OUTPUT_FOLDER/materials/strands_NAME.mtr. Like the strips they are
fitted to the player's own head model and texture: run it on a machine with the game, and never commit or publish the files.
Hair combed by hand in Blender goes through blender_strands.py instead.
"""
import os, sys
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'monster'))
from md5 import Mesh
import hair, strand_file

unit = hair.unit
POINTS_LONG, POINTS_SHORT = 8, 4

def kind(part):
    """what a part of the hair is like as strands: share of the strands, points, width, stiffness at root and tip, how far a lock fans out"""
    name = part['name']
    if name.endswith('_brows'): return dict(share=0.09, points=POINTS_SHORT, width=0.006, stiffness=(0.95, 0.8), fan=0.2)
    if name.endswith('_beard'): return dict(share=0.35, points=POINTS_SHORT, width=0.009, stiffness=(0.9, 0.5), fan=0.5)
    if part['length'][1] < 0.7: return dict(share=0.7, points=POINTS_SHORT, width=0.010, stiffness=(0.9, 0.5), fan=0.8)
    return dict(share=0.45 if part['tiles'] == 'wispy' else 1.0, points=POINTS_LONG, width=0.012, stiffness=(0.6, 0.12), fan=0.5)

def grow(skin, part, moved, count, rng):
    """the strands of a part (strand, point, xyz), the joint of each and where its root is in the skin texture"""
    k = kind(part); points = k['points']; laid = dict(part, steps=points-1)
    root, normal, weights, edge = skin.roots(part, rng); n = len(root)
    length = rng.uniform(*part['length'], n)*(1-0.35*edge); high = rng.uniform(*part['lift'], n)*(1-0.6*edge); turn = rng.normal(0, part['messy'], n)
    leans = np.cumsum(np.concatenate([np.zeros((1, n)), rng.normal(0, part['messy']*0.4, (points-1, n))]), 0); tilt = rng.normal(0, 0.06, n)[:, None]
    # a lock that would grow onto the ear is made shorter, as its strip is
    for _ in range(4):
        lines, sides, touches = hair.lay_strips(skin, laid, moved, root, normal, length, high, turn+leans, tilt)
        if not touches.any(): break
        length = np.where(touches, length*0.7, length)
    # the strands of a lock: beside its middle and a little above it, closer together at the root than at the tip
    lock = rng.integers(0, n, count); along = unit(np.gradient(lines, axis=1)); up = unit(np.cross(along, sides))
    up = np.where((up[:, :1]*normal[:, None]).sum(-1, keepdims=True) < 0, -up, up)
    radius = part['apart']*0.75*np.sqrt(rng.random(count)); angle = rng.uniform(0, 2*np.pi, count); s = np.linspace(0, 1, points)[None, :, None]
    wide = (radius*np.cos(angle))[:, None, None]*(1+k['fan']*s); above = (radius*np.abs(np.sin(angle))*0.35)[:, None, None]*(0.3+s)
    P = lines[lock]+sides[lock]*wide+up[lock]*above+rng.normal(0, 0.006, (count, points, 3))*s
    # no two hairs are the same length
    short = rng.uniform(0.7, 1.0, count)[:, None, None]; P = strand_file.resample([np.concatenate([p[:1], p[:1]+np.cumsum(np.diff(p, axis=0)*f, 0)]) for p, f in zip(P, short[:, 0])], points)
    near = np.array([((skin.P-r)**2).sum(1).argmin() for r in root])
    return P, weights.argmax(1)[lock], skin.UV[near][lock], root, normal, k

def main(head, texture, name, folder, strands=14000):
    style = hair.STYLES[name]; mesh = Mesh(head); surf = next(s for s in mesh.surfs if s['shader'].lower().endswith(style['skin']))
    skin = hair.Skin(mesh, surf, Image.open(texture), style['ear'], style['mouth'])
    ear = style.get('ear_at', hair.EAR); moved = np.array([hair.EAR[0]-ear[0], 0, hair.EAR[1]-ear[1]]); rng = np.random.default_rng(len(name)+1)
    groups, text, center, joint = [], [], None, 0
    for part in style['parts']:
        P, joints, uv, root, normal, k = grow(skin, part, moved, max(int(int(strands)*k_share(part)), 64), rng)
        if center is None:
            # the middle of the head: under the scalp by about the radius of a head. Brows and beards hang on the same head
            center = (root-normal*3.6).mean(0); joint = int(np.bincount(joints).argmax()); radius = float(np.median(np.linalg.norm(root-center, axis=1)))*0.96
        strip = 'models/hair/'+part['name']; shader = strip+'_strands'; looks = style.get('looks', {})
        groups.append(strand_file.group(shader, P, joints, mesh.pos, mesh.quat, joint, center, replaces=[strip]+[strip+'_'+look for look in looks],
                                        uv=uv, width=k['width'], stiffness=k['stiffness'], spheres=[(joint, center, radius)], seed=len(groups)+1))
        melanin, redness, tint = strand_file.pigment(np.clip(np.array(part['color'])*0.9, 0, 1))
        text.append(strand_file.material(shader, melanin, redness, tint))
        print('%-14s %6d strands of %d points, %5d guides, melanin %.2f redness %.2f' % (part['name'], len(P), P.shape[1], len(groups[-1]['lead']), melanin, redness))
    where = head.replace('\\', '/'); where = where[where.rindex('models/'):] if 'models/' in where else os.path.basename(where)
    out = os.path.join(folder, os.path.splitext(where)[0]+'.strands'); os.makedirs(os.path.dirname(out), exist_ok=True); os.makedirs(folder+'/materials', exist_ok=True)
    strand_file.write(out, mesh.names, groups)
    with open(folder+'/materials/strands_%s.mtr' % name, 'w') as f: f.write('\n'.join(text))
    print('wrote', out)

def k_share(part): return kind(part)['share']

if __name__ == '__main__': main(*sys.argv[1:])
