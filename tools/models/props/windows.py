# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Doors of Resurrection of Evil that are finished Doom 3 doors with openings cut into them."""
from digs import *
import delta, odds

def parts_of(mod, fn, last, *a):
    """the single parts of a finished prop, caught before they are joined under the name last"""
    got = []; keep = mod.join; mod.join = lambda n, P: got.extend(P) if n == last else keep(n, P)
    try: getattr(mod, fn)(*a)
    finally: mod.join = keep
    return got
def grown_(q, d):
    """outline (counter-clockwise) moved outwards by d"""
    out = []; n = len(q)
    for i in range(n):
        a, b, c = (Vector((*q[k % n], 0)) for k in (i-1, i, i+1)); u, v = (b-a).normalized(), (c-b).normalized(); m = Vector((u.y+v.y, -u.x-v.x, 0)); m /= max(.2, 1+u.dot(v)); out.append((b.x+m.x*d, b.y+m.y*d))
    return out
def opened(parts, holes, wide, th=1.97, mat='frame'):
    """cuts every part back to the window frames; each frame is one ring through the leaf with a rubber lip inside"""
    P = []; O = [(h, grown_(h, wide)) for h in (ccw(h) for h in holes)]
    for o in parts:
        v = [x.co for x in o.data.vertices]; y0, y1, z0, z1 = min(c.y for c in v), max(c.y for c in v), min(c.z for c in v), max(c.z for c in v); gone = False
        for h, g in O:
            gy, gz = [p[0] for p in g], [p[1] for p in g]
            if y1 < min(gy) or y0 > max(gy) or z1 < min(gz) or z0 > max(gz): continue
            cut(o, Wx(grown_(h, wide-.15), -9, 9, 'dark', 0)); gone = not len(o.data.polygons)
            if gone: break
        if not gone: P.append(o)
    for h, g in O:
        r = Wx(g, -th, th, mat, 0); cut(r, Wx(grown_(h, .75), -9, 9, mat, 0)); P.append(bevel(r, .3, 3, 25)); l = Wx(grown_(h, 1), -1.25, 1.25, 'rubber', 0); cut(l, Wx(h, -9, 9, 'rubber', 0)); P.append(bevel(l, .22, 2, 25))
        c = grown_(h, wide*.56); P += [bolt((s*(th-.1), a[0]+(b[0]-a[0])*t, a[1]+(b[1]-a[1])*t), (s, 0, 0), .5, .1, 'steel', 'socket') for s in (-1, 1) for a, b in zip(c, c[1:]+c[:1]) for t in ((.12, .88) if math.dist(a, b) > 24 else (.5,) if math.dist(a, b) > 9 else ())]
    return P
LF = [[(7, 67), (52, 67), (52, 109), (24, 109), (7, 92)], [(24, 19), (52, 19), (52, 45), (7, 45), (7, 36)]]; RT = [rr(-28, 67, -16, 109, .8, 3), rr(-28, 19, -16, 45, .8, 3)]; CAVE = [[(-9.7, 40.3), (9.7, 40.3), (16.2, 79.7), (12.5, 84.6), (-12.5, 84.6), (-16.2, 79.7)]]
def wide_left(): return join('deldoor2winlf', flat(opened(parts_of(delta, 'wide', 'deldoor2', 1), LF, 2.6)))
def wide_right(): return join('deldoor2winrt', flat(opened(parts_of(delta, 'wide', 'deldoor2', -1), RT, 2.6)))
def cave(): return join('cavedoor2win', flat(opened(flat(parts_of(odds, 'cave_leaf', 'cave_leaf')), CAVE, 4.2)))
_x = lambda *q: (list(q), -2, 2)
LF_S = [((-2, 4, 0), (2, 64, 16)), _x((4, 16), (64, 16), (64, 19), (24, 19)), _x((4, 16), (24, 19), (7, 36), (-4, 32)), _x((-4, 32), (7, 36), (7, 92), (-4, 96)), ((-2, 7, 45), (2, 52, 67)), ((-2, 52, 19), (2, 64, 109)), _x((-4, 96), (7, 92), (24, 109), (4, 104)), _x((4, 104), (24, 109), (64, 109), (64, 128), (4, 128))]
RT_S = [((-2, -64, 0), (2, -28, 128)), ((-2, -28, 0), (2, -16, 19)), ((-2, -28, 45), (2, -16, 67)), ((-2, -28, 109), (2, -16, 128)), ((-2, -16, 0), (2, -4, 128)), ((-2, -4, 0), (2, 4, 16)), ((-2, -4, 104), (2, 4, 128))]
CAVE_S = [_x((-40, 0), (40, 0), (9.7, 40.3), (-9.7, 40.3)), _x((-40, 0), (-9.7, 40.3), (-16.2, 79.7), (-40, 120)), _x((40, 0), (40, 120), (16.2, 79.7), (9.7, 40.3)), _x((-40, 120), (-16.2, 79.7), (-12.5, 84.6)), _x((40, 120), (12.5, 84.6), (16.2, 79.7)), _x((-40, 120), (-12.5, 84.6), (12.5, 84.6), (40, 120))]
