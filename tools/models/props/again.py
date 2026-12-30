# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resurrection of Evil brings many Doom 3 things a second time under other names, mostly to let its gravity gun throw them. This gives those names the finished models.
  python3 again.py OUT FINISHED...
OUT gets models/... FINISHED are folders with finished props; later ones win. Nothing is modelled or painted.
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
    C+'digtools/d3xp_pickaxe.lwo': (C+'digtools/pickaxe.lwo', (0, 0, 0)), C+'digtools/d3xp_shovel.lwo': (C+'digtools/shovel.lwo', (0, 0, 0)), C+'jackhammer/d3xp_jackhammer.lwo': (C+'jackhammer/jackhammer.lwo', (0, 0, 0)),
    'mapobjects/lab/fridge1/fridge1.lwo': ('mapobjects/lab/fridge1/fridge1_delta2b.lwo', (-.45, -4.7, .61), (.8714, .889, .8699)),   # the same refrigerator in another size
    'mapobjects/chairs/d3xp_chair2.lwo': (B+'chair2.ase', (-.15, -.37, 0)), 'mapobjects/chairs/d3xp_chair5.lwo': (B+'chair5.ase', (0, 0, 0))}

def again(new, out, roots):
    src, t, *k = AGAIN[new]; k = np.array(k[0] if k else (1, 1, 1)); root = next((r for r in reversed(roots) if os.path.exists(os.path.join(r, 'models', src))), None); assert root, 'not finished yet: '+src
    b = open(os.path.join(root, 'models', src), 'rb').read(); S = ase.parts(b.decode()) if src.endswith('.ase') else lwo.parts(b); S = [(m, p*k+np.array(t), n, u, f) for m, p, n, u, f in S if 'collision' not in m]
    lo, hi = np.min([s[1].min(0) for s in S], 0), np.max([s[1].max(0) for s in S], 0); f = os.path.join(out, 'models', new); os.makedirs(os.path.dirname(f), exist_ok=True)
    lwo.write(f, S+[lwo.collision([(tuple(lo), tuple(hi))])]); print('INFO', new, sum(len(s[4]) for s in S), 'triangles', [s[0] for s in S], np.round(lo, 1), np.round(hi, 1), flush=True)

if __name__ == '__main__':
    for n in AGAIN: again(n, sys.argv[1], sys.argv[2:])
