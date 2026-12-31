# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resurrection of Evil brings many Doom 3 things a second time under other names, mostly to let its gravity gun throw them. This gives those names the finished models.
  python3 again.py OUT FINISHED...
OUT gets models/... FINISHED are folders with finished props; later ones win. Nothing is modelled or painted.
  python3 again.py --tank OUT FINISHED... puts the player's own rebuilt artifact into the Phobos tank (private, never share the result).
  python3 again.py --private OUT FINISHED... does the same with armour and backpack, which are rebuilt from the player's own game (private too).
Each copy gets a plain box to collide with: things that fly may have at most 32 edges, more would keep the level from loading."""
import os, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.dirname(HERE)]
import ase, lwo

I, C, B = 'items/', 'mapobjects/caves/', 'mapobjects/base/chairs/'
# new name: (finished model, how far the new one stands from it[, its size along x, y and z])
AGAIN = {I+'aircannister/d3xp_aircannister.lwo': (I+'aircannister/aircannister.lwo', (0, 0, 0)), 'mapobjects/phobos/envirotank.lwo': (I+'aircannister/aircannister.lwo', (0, 0, .18)),
    I+'armor/d3xp_armor_shard_lo.lwo': (I+'armor/armor_shard.lwo', (0, 0, .06)), I+'belt_ammo/d3xp_belt_lo.lwo': (I+'belt_ammo/belt.lwo', (-.27, 1.7, 0)), I+'bfg_ammo/d3xp_bfg_ammo.lwo': (I+'bfg_ammo/bfg_ammo.lwo', (.04, -.02, -.12)),
    I+'bullet_ammo/d3xp_bullet_large_lo.lwo': (I+'bullet_ammo/bullet_large.lwo', (0, 0, 0)), I+'bullet_ammo/d3xp_bullet_small.lwo': (I+'bullet_ammo/bullet_small.lwo', (0, 0, 0)), I+'cell_ammo/d3xp_cells_large.lwo': (I+'cell_ammo/cells_large.lwo', (0, 0, 0)),
    I+'cell_ammo/d3xp_cells_small.lwo': (I+'cell_ammo/cells_small.lwo', (0, 0, 0)), I+'grenade_ammo/d3xp_grenade_lo.lwo': (I+'grenade_ammo/grenade.lwo', (0, 0, 0)), I+'medkit/d3xp_medkit_large.lwo': (I+'medkit/medkit_large.lwo', (0, 0, 0)),
    I+'medkit/d3xp_medkit_small.lwo': (I+'medkit/medkit_small.lwo', (0, 0, 0)), I+'rocket_ammo/d3xp_rocket_large_lo.lwo': (I+'rocket_ammo/rocket_large.lwo', (.2, .04, .14)), I+'rocket_ammo/d3xp_rocket_small_lo.lwo': (I+'rocket_ammo/rocket_small.lwo', (-.02, .15, .14)),
    I+'shells_ammo/d3xp_shells_large_lo.lwo': (I+'shells_ammo/shells_large.lwo', (-.01, .02, -.1)), I+'shells_ammo/d3xp_shells_small_lo.lwo': (I+'shells_ammo/shells_small.lwo', (.02, -.43, .03)),
    I+'clip_ammo/d3xp_clip_large_lo.lwo': (I+'clip_ammo/clip_large.lwo', (0, 0, .1), (1.025, 1.04, 1.05)), I+'clip_ammo/d3xp_clip_small_lo.lwo': (I+'clip_ammo/clip_small.lwo', (0, .17, 0), (1.045, 1.03, 1.02)),
    'particles/shrapnel/small.lwo': ('particles/shrapnel/large.lwo', (-.1, -.3, .2), (.25, .25, .27)),
    C+'digtools/d3xp_pickaxe.lwo': (C+'digtools/pickaxe.lwo', (0, 0, 0)), C+'digtools/d3xp_shovel.lwo': (C+'digtools/shovel.lwo', (0, 0, 0)), C+'jackhammer/d3xp_jackhammer.lwo': (C+'jackhammer/jackhammer.lwo', (0, 0, 0)),
    'mapobjects/lab/fridge1/fridge1.lwo': ('mapobjects/lab/fridge1/fridge1_delta2b.lwo', (-.45, -4.7, .61), (.8714, .889, .8699)),   # the same refrigerator in another size
    'mapobjects/chairs/d3xp_chair2.lwo': (B+'chair2.ase', (-.15, -.37, 0)), 'mapobjects/chairs/d3xp_chair5.lwo': (B+'chair5.ase', (0, 0, 0))}

# the same model with other pictures: {material: its new name, None to leave the part out, or (new name, corner of the picture to use: u0, v0, u1, v1)}
AR, SO, OURS = 'mapobjects/arcade_machine/arcade_', 'models/mapobjects/filler/sodamachine', 'd3r_models/city/sodamachine'
game = lambda n: {'models/'+AR+'logo': 'models/mapobjects/arcade/arcade_add%d' % n, 'models/'+AR+'decal1': None}
broken = lambda m, ours: {SO: m, SO+'_add': (m, (.004, .925, .152, .995)), SO+'_add2': None, OURS: ours+'_broken'}
DRESS = {AR+'machine_biggamehunt.lwo': (AR+'machine.lwo', game(1)), AR+'machine_hellanoid.lwo': (AR+'machine.lwo', game(2)), AR+'machine_martianbuddy.lwo': (AR+'machine.lwo', game(3)),
    'mapobjects/dietsoda/sodamachine_straight_busted.lwo': ('mapobjects/filler/sodamachine.lwo', broken('models/mapobjects/broken_soda/broken_base', OURS)),
    'mapobjects/dietsoda/sodamachine_straight_busted2.lwo': ('mapobjects/filler/sodamachine.lwo', broken('models/mapobjects/broken_soda/broken_base2', OURS+'sq'))}
AGAIN.update({n: (f, (0, 0, 0)) for n, (f, _) in DRESS.items()})
# a broken machine's lamps flicker with the game's own rhythm
BROKEN = '\n'.join('%s_broken\n{\n\tnoDisplacement\n\tbumpmap\t%s_n.tga\n\tdiffusemap\t%s_d.tga\n\tpbrMap\t%s_orm.tga\n\t{\n\t\tblend\tadd\n\t\tmap\t%s_glow.tga\n\t\trgb\tflickertable[ time * 8 ]\n\t}\n}\n' % (m, OURS, m, OURS, OURS) for m in (OURS, OURS+'sq'))

def dressed(S, swap):
    for m, p, n, u, f in S:
        t = swap.get(m, m)
        if isinstance(t, tuple): t, r = t; u = np.array(r[:2])+u*(np.array(r[2:])-r[:2])
        if t: yield t, p, n, u, f

def again(new, out, roots):
    src, t, *k = AGAIN[new]; k = np.array(k[0] if k else (1, 1, 1)); root = next((r for r in reversed(roots) if os.path.exists(os.path.join(r, 'models', src))), None); assert root, 'not finished yet: '+src
    b = open(os.path.join(root, 'models', src), 'rb').read(); S = ase.parts(b.decode()) if src.endswith('.ase') else lwo.parts(b); S = [(m, p*k+np.array(t), n, u, f) for m, p, n, u, f in S if 'collision' not in m]
    if new in DRESS: S = list(dressed(S, DRESS[new][1]))
    lo, hi = np.min([s[1].min(0) for s in S], 0), np.max([s[1].max(0) for s in S], 0); f = os.path.join(out, 'models', new); os.makedirs(os.path.dirname(f), exist_ok=True)
    lwo.write(f, S+[lwo.collision([(tuple(lo), tuple(hi))])]); print('INFO', new, sum(len(s[4]) for s in S), 'triangles', [s[0] for s in S], np.round(lo, 1), np.round(hi, 1), flush=True)

# made from the player's own rebuilt models, so the copies stay private too
PRIVATE = {I+'armor/d3xp_armor_lo.lwo': (I+'armor/armor.lwo', (0, -2.0, .07), (1.013, 1.0, 1.013)), I+'powerups/d3xp_backpack.lwo': (I+'powerups/backpack.lwo', (0, -1.4, .45), (1.015, 1.0, 1.007))}

def fill_tank(out, roots):
    """the Phobos tank with the artifact in it: the case is ours, the artifact is the player's own rebuilt model. The result is therefore never shared"""
    f = 'models/mapobjects/phobos/fishtank_lo.lwo'; a = 'models/mapobjects/hellhole/d3xp_deco4.lwo'; r = lambda p: next(q for q in (os.path.join(r, p) for r in reversed(roots)) if os.path.exists(q))
    S, A = (lwo.parts(open(r(p), 'rb').read()) for p in (f, a)); R = np.array([[0, 0, 1], [0, -1, 0], [1, 0, 0.]]); A = [(m, p@R.T*.5728557+(-50.516, 0, 72.496), n@R.T, u, t) for m, p, n, u, t in A if 'collision' not in m]
    out = os.path.join(out, f); os.makedirs(os.path.dirname(out), exist_ok=True); lwo.write(out, [q for q in S if 'collision' not in q[0]]+A+[q for q in S if 'collision' in q[0]]); print('INFO tank', [(q[0], len(q[4])) for q in S+A])

if __name__ == '__main__':
    if sys.argv[1] == '--tank': fill_tank(sys.argv[2], sys.argv[3:]); sys.exit()
    if sys.argv[1] == '--private':
        AGAIN.update(PRIVATE)
        for n in PRIVATE: again(n, sys.argv[2], sys.argv[3:])
        sys.exit()
    for n in AGAIN: again(n, sys.argv[1], sys.argv[2:])
    os.makedirs(sys.argv[1]+'/materials', exist_ok=True); open(sys.argv[1]+'/materials/00_d3r_props_again.mtr', 'w').write(BROKEN)
