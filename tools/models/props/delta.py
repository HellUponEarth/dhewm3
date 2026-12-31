# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Delta Labs: the wide sliding door (two leaves and frame), the lift's outer doors, slanted girder foot, round-topped doorway and lift
door. The sliding door is drawn looking along x, everything else faces -y, like the game's."""
from kit import *
from office import rr, slab, X, Y, Z
from washroom import disc, screws, tube
from supplies import soft
from airlock import bolt
from lift import twin
from station import F, H, W, round_

def both(objs, c):
    """the same parts once more on the other side of y = c, as a real copy, so that lettering reads right on both sides"""
    flat = []
    for o in objs: flat += o if isinstance(o, (list, tuple)) else [o]
    M = Matrix.Translation((0, 2*c, 0)) @ Matrix.Scale(-1, 4, (0, 1, 0)); return flat+moved([link(bpy.data.objects.new('twin', o.data.copy())) for o in flat], M)

# ---- wide sliding door: the leaves meet along a notched line ----
EDGE = [(4, 0), (4, 16), (-4, 32), (-4, 96), (4, 104), (4, 128)]
def wide(s):
    """64 x 128 leaf, large quiet fields with the small parts in a few groups, 4 thick, on the side y*s > 0. Nothing may stand out further than 2, because it runs in the frame's slot"""
    P = []; E = [(y, z) for y, z in EDGE]; far = 64*s; b = lambda n, q, x0, x1, m, t=0, e=.12, g=2: bevel(plate(n, q, x0, x1, m, t), e, g, 30)
    R = lambda y0, z0, y1, z1, r=.6: rr(min(s*y0, s*y1), z0, max(s*y0, s*y1), z1, r, 4); q = E+[(far, 128), (far, 0)]
    P.append(b('core', inset(q, .15), 0, .8, 'paint', 0, .05, 1))
    # closing edge: a thick bent bar that follows the notch
    bar = [(y+s*.15, z) for y, z in E]+[(y+s*7.4, z) for y, z in E[::-1]]; bar[0] = (bar[0][0], .2); bar[-1] = (bar[-1][0], .2); bar[5] = (bar[5][0], 127.8); bar[6] = (bar[6][0], 127.8); P.append(b('edge', bar, 0, 1.9, 'frame', 0, .28, 3))
    P += [bolt((1.85, y+s*3.8, z), X, .45, .13, 'steel', 'socket') for y, z in ((4, 5), (4, 12), (0, 24.6), (-4, 37), (-4, 92), (2, 106), (4, 121))]+[b('wear', [(y+s*.35, z) for y, z in E[2:4]]+[(y+s*1.5, z) for y, z in E[2:4][::-1]], 1.8, 1.97, 'steel', 0, .05, 1)]
    # girders at top and bottom, rail at the outer end
    for z0, z1 in ((.2, 15.8), (112.2, 127.8)):
        o = plate('girder', R(11.6 if s > 0 else 3.8, z0, 63.6, z1, .5), 0, 1.85, 'frame'); m = (z0+z1)/2; cut(o, *[plate('c', R(y, m-3.6, y+12.6, m+3.6, 1.4), 1.0, 3, 'dark', -.15) for y in (14.6, 47)]); P.append(bevel(o, .22, 3, 30))
        for y in (14.6, 47): P += [b('rib', R(y+1.5+k*2.6, m-3.0, y+2.5+k*2.6, m+3.0, .2), .9, 1.6, 'steel', .1, .06, 1) for k in range(4)]
        P += [bolt((1.8, s*y, z), X, .42, .15, 'steel', 'socket') for y in (12.8, 62) for z in (z0+1.8, z1-1.8)]
    P += [b('rail', R(59.2, 16.6, 63.6, 111.4, .4), 0, 1.7, 'frame', 0, .2, 3)]+[b('clip', R(58.0, z-2.2, 63.7, z+2.2, .4), 1.5, 1.95, 'steel', .1) for z in (30, 98)]
    # upper field: pressed panels; band of coloured plates; lower field
    P.append(b('press', R(12.4, 95.4, 57.6, 110.6, 1.0), .6, 1.4, 'paint', .4, .14)); P += [b('swage', R(15, 99.0+k*6.2, 55, 100.8+k*6.2, .9), 1.3, 1.62, 'paint', .2, .1) for k in range(2)]
    fr = plate('band', R(6.0, 68.4, 57.8, 93.6, .5), .5, 1.75, 'frame'); cut(fr, plate('c', R(7.4, 69.8, 56.4, 92.2, .4), .9, 3, 'dark', -.15)); P.append(bevel(fr, .16, 2, 30))
    P.append(b('low', R(11.6, 17.6, 57.6, 65.6, 1.2), .6, 1.4, 'paint', .4, .14))
    if s > 0:
        P += [b('w', R(8.2, 70.6, 17.6, 91.4, .2), .8, 1.35, 'lamp', 0, .06, 1), b('w', R(18.8, 70.6, 45.6, 83.4, .2), .8, 1.35, 'lamp', 0, .06, 1), b('red', R(18.8, 84.4, 45.6, 91.4, .2), .8, 1.42, 'paint', 0, .06, 1), b('w', R(46.8, 70.6, 55.6, 91.4, .2), .8, 1.35, 'lamp', 0, .06, 1)]
        sg = [(16.4, 23), (16.4, 40), (41.6, 40), (41.6, 33.6), (32.4, 23)]; P += [b('sign', sg, 1.2, 1.62, 'dark', .1, .06, 1), b('sign', inset(sg, 1.7), 1.5, 1.74, 'accent', 0, .04, 1)]
        # hazard corners round the sign's edge
        P += [b('hz', [(19+k*5.2, 38.5), (21.6+k*5.2, 38.5), (22.9+k*5.2, 39.8), (20.3+k*5.2, 39.8)], 1.5, 1.7, 'accent', 0, .03, 1) for k in range(4)]+[b('hz', [(19+k*5.2, 23.2), (21.6+k*5.2, 23.2), (22.9+k*5.2, 24.5), (20.3+k*5.2, 24.5)], 1.5, 1.7, 'accent', 0, .03, 1) for k in range(3)]
        P += [disc((1.3, 48, 25.4), X, 3.6, .5, 'steel', .16, 40), disc((1.7, 48, 25.4), X, 2.3, .22, 'dark', .08, 32), b('slot', rr(46.4, 25.0, 49.6, 25.8, .3), 1.8, 1.97, 'steel', 0, .05, 1)]
        o = b('box', R(14.6, 46, 34.6, 63.4, .8), 1.2, 1.9, 'frame', .2, .14); P += [o]+[b('fin', R(16.2, 47.8+k*2.4, 33, 48.9+k*2.4, .3), 1.8, 1.99, 'dark', 0, .05, 1) for k in range(6)]
        P += [b('pull', R(38.6, 45, 55, 49.4, 1.0), 1.2, 1.55, 'dark', 0, .1), bevel(cyl('grip', (1.55, 39.6, 47.2), Y, .42, 14.4, 18, 'steel'), .08, 1)]
    else:
        P += [b('w', R(27.6, 70.6, 48.6, 91.4, .2), .8, 1.35, 'lamp', 0, .06, 1)]+[b('w', R(50+k*2.4, 70.6, 51.4+k*2.4, 91.4, .2), .8, 1.35, 'lamp', 0, .06, 1) for k in range(3)]
        P += [b('k', R(15.8, 70.6, 26.4, 91.4, .2), .8, 1.3, 'dark', 0, .06, 1), b('yel', R(16.8, 81.8, 25.4, 90.6, .2), 1.2, 1.48, 'accent', 0, .05, 1), b('red', R(16.8, 71.4, 25.4, 80.4, .2), 1.2, 1.48, 'paint', 0, .05, 1)]
        P += [b('st', [(-14.6, 71+k*5.2), (-8.2, 74.6+k*5.2), (-8.2, 77.4+k*5.2), (-14.6, 73.8+k*5.2)], .85, 1.35, 'lamp', 0, .05, 1) for k in range(3)]
        P += [disc((1.2, -44.6, 34), X, 10.4, .55, 'frame', .2, 64), disc((1.6, -44.6, 34), X, 8.6, .25, 'dark', .1, 56), disc((1.7, -44.6, 34), X, 3.4, .27, 'steel', .1, 40)]+[b('spoke', [(-44.6+math.cos(a)*r-math.sin(a)*w, 34+math.sin(a)*r+math.cos(a)*w) for r, w in ((3, -.6), (8.2, -.6), (8.2, .6), (3, .6))], 1.7, 1.93, 'frame', 0, .05, 1) for a in round_(6, .3)]+[bolt((1.7, -44.6+9.5*math.cos(a), 34+9.5*math.sin(a)), X, .34, .22, 'steel', 'socket') for a in round_(12)]
        P += [b('arrow', [(-20, 56.8), (-20, 59.4), (-26, 59.4), (-29.4, 56.8)], 1.3, 1.56, 'accent', 0, .04, 1), b('plate', R(12.6, 44.6, 27.6, 53.6, .6), 1.2, 1.7, 'frame', .15, .12), b('plate', R(14.0, 46.0, 26.2, 52.2, .4), 1.6, 1.85, 'dark', 0, .06, 1)]
        P += [b('key', R(15+k*2.8, 47.2, 17+k*2.8, 51, .2), 1.75, 1.97, 'steel', 0, .05, 1) for k in range(4)]
    P += [bolt((1.35, s*y, z), X, .34, .2, 'steel', 'socket') for y, z in ((13.6, 19.6), (55.6, 19.6), (55.6, 63.6), (13.6, 96.8), (56.4, 109.2))]
    P = twin(P)
    if s < 0:   # latch tongue that enters the other leaf
        t = plate('tongue', [(-4.4, 40), (-4, 40), (3.9, 48), (3.9, 64), (-4, 72), (-4.4, 72)], -1, 1, 'steel'); cut(t, *[cyl('c', (-3, .2, z), X, 1.5, 6, 24, 'dark') for z in (51, 61)]); P.append(bevel(t, .2, 2, 30))
    P += [plate('sole', R(8, -.0, 63.6, .5, .1), -1.7, 1.7, 'rubber')]
    return join('deldoor2', P)
def wide_left(): return wide(1)
def wide_right(): return wide(-1)
RED = (.30, .035, .018)
def red_plates(v, P, pc):
    """the red fields among the white plates of the band; everything else keeps the door's paint"""
    import numpy as np
    x, y, z = P.T; on = (np.abs(x) > .79) & (((y > 18.7) & (y < 45.7) & (z > 84.3) & (z < 91.5)) | ((y < -16.7) & (y > -25.5) & (z > 71.3) & (z < 80.5) & (np.abs(x) > 1.19))); return np.where(on[:, None], np.array(RED, 'f4'), np.asarray(pc, 'f4'))

JAW = [(56, 0), (56, 16), (64, 32), (64, 40), (56, 48), (56, 64), (64, 72), (64, 96), (56, 104), (56, 128)]; POST = [(64, 0), (64, 16), (72, 32), (72, 96), (64, 104), (64, 136)]
def wide_frame():
    """192 x 160 frame, 32 deep, x > 0 half: jaws that grip the leaves, posts with a cable shaft, vaulted lintel with lights"""
    P = []
    for s in (-1, 1):
        m = lambda q: [(s*y, z) for y, z in q]; pl = lambda n, q, x0, x1, mat, t=0, e=.18, g=2: bevel(plate(n, m(q), x0, x1, mat, t), e, g, 28); T = lambda p: (p[0], s*p[1], p[2])
        P += [plate('channel', m(rect(71, 0, 74, 128)), 0, 2.4, 'dark'), pl('rail', rect(70.0, 1, 71.2, 127), .5, 1.3, 'steel', 0, .1, 1)]
        for z0, z1 in ((0, 31.8), (32.2, 71.8), (72.2, 128)):   # the jaw in three castings
            q = [(64, 32.2), (64, 40), (56, 48), (56, 64), (63.8, 71.8)] if z0 == 32.2 else [(56, 0), (56, 16), (63.9, 31.8)] if z0 == 0 else [(64, 72.2), (64, 96), (56, 104), (56, 128)]
            P.append(bevel(plate('jaw', m([*q, (74, z1), (74, z0)]), 2.1, 7.9, 'accent'), .35, 3, 28))
        P += [pl('seal', [*[(y+.5, z) for y, z in JAW], *[(y+2.2, z) for y, z in JAW[::-1]]], 2.0, 2.5, 'rubber', 0, .06, 1)]+[bolt(T((7.85, y, z)), X, .55, .35) for y, z in ((59, 4), (59, 13), (61.6, 51.5), (61.6, 60.5), (59.5, 109), (59.5, 124), (68, 36), (68, 92))]
        P += [pl('clamp', rr(58.6, 53.0, 66, 59.0, .8, 3), 7.6, 8.9, 'frame', .15, .15), pl('wedge', rr(60, 54.4, 64.6, 57.6, .5, 3), 8.6, 9.3, 'steel', .1, .1)]
        # post: core, boot, two tall plates with a shaft between them, head
        P.append(plate('core', m([(64.6, 0), (64.6, 16), (72.6, 32), (72.6, 96), (64.6, 104), (64.6, 159.8), (95.6, 159.8), (95.6, 0)]), 6, 13.4, 'dark'))
        a = plate('armour', m([(64, 0), (64, 15.8), (71.8, 31.4), (96, 31.4), (96, 0)]), 8, 16, 'paint'); cut(a, plate('c', m(rr(70.5, 4, 92.5, 14.5, 1.5, 3)), 14.8, 17, 'dark', -.25), plate('c', m(rr(77, 19, 92.5, 28, 1.0, 3)), 14.8, 17, 'dark', -.25)); P.append(bevel(a, .32, 3, 28))
        P += [pl('cover', rr(71.6, 5, 91.4, 13.5, 1.1, 3), 14.4, 15.7, 'frame', .2, .15)]+[pl('slit', rr(74+k*4.2, 7, 76.2+k*4.2, 11.5, .4, 2), 15.5, 15.85, 'dark', 0, .05, 1) for k in range(4)]+[pl('louvre', rect(77.8, 19.9+k*2, 91.7, 21+k*2), 14.4, 15.6, 'steel', .1, .06, 1) for k in range(4)]
        a = plate('armour', m([(72, 31.9), (72, 96), (71.7, 96.3), (79.6, 96.3), (79.6, 31.9)]), 8, 16, 'paint'); cut(a, plate('c', m(rr(73.8, 38, 77.8, 60, .8, 3)), 14.9, 17, 'dark', -.2), plate('c', m(rr(73.8, 66, 77.8, 90, .8, 3)), 14.9, 17, 'dark', -.2)); P.append(bevel(a, .3, 3, 28))
        a = plate('armour', m(rect(87.4, 31.9, 96, 96.3)), 8, 16, 'paint'); cut(a, plate('c', m(rr(89, 58, 94.4, 84, .8, 3)), 14.9, 17, 'dark', -.2)); P.append(bevel(a, .3, 3, 28))
        P += [pl('strip', rr(74.6, 39, 77, 59, .5, 3), 14.7, 15.5, 'steel', .1, .1), pl('strip', rr(74.6, 67, 77, 89, .5, 3), 14.7, 15.5, 'steel', .1, .1)]+[pl('hatch', rr(89.8, 59, 93.6, 83, .6, 3), 14.7, 15.7, 'frame', .12, .12), pl('grip', rr(91, 68, 92.4, 74, .4, 3), 15.5, 16.0, 'steel', .1, .1)]
        # shaft: pipes and hoses in clips
        P += [bevel(cyl('pipe', T((14.4, y, 31.5)), Z, r, 65.2, 24, c), .08, 1) for y, r, c in ((81.2, 1.15, 'steel'), (84.0, 1.15, 'frame'), (86.1, .7, 'rubber'))]+[pl('clip', rect(79.8, z, 87.2, z+1.8, .3), 14.0, 16.0, 'frame', .15, .14) for z in (37, 52, 67, 82, 92)]+[bolt(T((15.95, y, z+.9)), X, .34, .24) for z in (37, 52, 67, 82, 92) for y in (82.6, 85.2)]
        a = plate('armour', m([(71.2, 96.8), (64, 104), (64, 160), (96, 160), (96, 96.8)]), 8, 16, 'paint'); cut(a, plate('c', m(rr(70, 108, 91, 124, 1.5, 3)), 14.7, 17, 'dark', -.25), plate('c', m(rr(70, 131, 92, 154, 1.5, 3)), 15.2, 17, 'dark', -.25)); P.append(bevel(a, .32, 3, 28))
        P += [pl('hatch', rr(71.2, 109, 89.8, 123, 1.1, 3), 14.4, 15.7, 'frame', .2, .15), pl('grip', rr(77, 115, 84, 117, .6, 3), 15.5, 16.2, 'steel', .12, .12), pl('tag', rect(73, 119, 81, 121.6), 15.6, 15.85, 'lamp', 0, .04, 1)]+[pl('blade', rect(71.6, 133+k*3.4, 90.4, 135+k*3.4, .1), 14.6, 15.9, 'frame', .25, .1, 1) for k in range(6)]
        P += [bolt(T((15.95, y, z)), X, .55, .36) for y, z in ((66.4, 2), (93.8, 2), (93.8, 29.2), (74, 29.4), (73.6, 34), (78, 34), (73.6, 63), (78, 63), (73.6, 94), (78, 94), (89, 34), (94.4, 34), (89, 94), (94.4, 94), (73, 99), (94, 99), (66, 106), (66, 128), (94, 128), (66, 158), (94, 158), (80, 158))]
        # loom from the boot to the lintel, with saddles
        P += [hose('loom', [T(p) for p in ((15.4, 68.6, 17), (17.0, 69, 20), (17.0, 71.2, 28), (17.0, 82.4, 31), (16.9, 82.6, 33.5), (15.2, 82.6, 36))], .6, 'rubber', 12, 8), hose('loom', [T(p) for p in ((15.2, 82.6, 94), (16.9, 82.6, 97), (17.0, 80, 100.6), (17.0, 69.4, 105), (17.0, 67.4, 112), (17.0, 67.4, 128), (15.4, 67.0, 131))], .6, 'rubber', 12, 8)]+[pl('saddle', rr(66, z-.8, 69, z+.8, .4, 3), 15.8, 18.0, 'steel', .15, .14) for z in (112, 124)]+[pl('gland', rr(66.8, 15, 70.4, 18, .5, 3), 15.8, 17.0, 'frame', .2, .18), pl('gland', rr(65.4, 129.8, 69, 132.8, .5, 3), 15.8, 17.0, 'frame', .2, .18)]
        P += [pl('strap', q if z < 60 else q[::-1], 7.7, 9.1, 'steel', .1, .14) for z, q in ((34, [(65.2, 34), (71, 39), (71, 42), (65.2, 37)]), (94, [(65.2, 94), (71, 89), (71, 86), (65.2, 91)]))]+[pl('foot', rr(56.6, 1, 63.4, 10, .8, 3), 7.8, 9.2, 'frame', .3, .2), pl('kick', rr(57.6, 2, 62.4, 9, .5, 3), 9.0, 9.6, 'steel', .15, .1), pl('box', rr(57.2, 111, 63.6, 123, .7, 3), 7.8, 9.9, 'frame', .35, .25), pl('boxlid', rr(58.2, 112, 62.6, 122, .5, 3), 9.7, 10.3, 'paint', .15, .1)]+[pl('gr', rr(58.9, 113.4+k*2.2, 61.9, 114.4+k*2.2, .3, 2), 10.2, 10.5, 'dark', 0, .04, 1) for k in range(4)]
    # lintel: vault with the wide light, end blocks with the small ones. The lights are the game's own panels (lift.lights)
    sec = lambda n, q, y0, y1, mat, e=.3: bevel(loft(n, [[(x, y, z) for x, z in q] for y in (y0, y1)], mat), e, 3, 28); n = Vector((1, 0, -1)).normalized()
    def pocket(x, z, y0, y1, w, d): u = Vector((1, 0, 1)).normalized(); c = Vector((x, 0, z)); return loft('c', [[tuple(c+u*a+n*h+Vector((0, y, 0))) for a, y in ((-w/2, y0), (w/2, y0), (w/2, y1), (-w/2, y1))] for h in (-d, 2)], 'dark')
    o = sec('lintel', [(0, 128), (8, 128), (8, 136), (16, 144), (16, 160), (0, 160)], -31.8, 31.8, 'paint'); cut(o, pocket(12, 140, -30.8, 30.8, 9.0, .9), *[plate('c', rr(a, 147.5, a+18, 156.5, 1, 3), 14.7, 17, 'dark', -.25) for a in (-29, -9, 11)]); P.append(o)
    for a in (-29, -9, 11): P += [bevel(plate('blade', rect(a+1.2, 148.8+k*1.8, a+16.8, 149.8+k*1.8), 14.5, 15.7, 'frame', .1), .06, 1) for k in range(4)]
    P += [bevel(plate('lip', rect(-31, 129.6, 31, 134.4, .8), 7.8, 8.6, 'frame', .2), .15, 2)]+[bolt((8.55, y, 132), X, .5, .3) for y in range(-28, 29, 14)]+[bolt((15.95, y, z), X, .5, .34) for y in (-30.4, -10, 10, 30.4) for z in (145.8, 158.2)]
    P += [bevel(loft('bar', [[(x+a, y+b, z+a) for a, b in ((-.35, -.35), (.35, -.35), (.35, .35), (-.35, .35))] for x, z in ((8.2, 135.6), (9.6, 134.6), (17.0, 142.0), (15.6, 144.0))], 'steel'), .08, 1) for y in (-30.2, -15.1, 0, 15.1, 30.2)]+[bevel(cyl('bar', (13.4, -30.6, 138.4), Y, .32, 61.2, 14, 'steel'), .05, 1)]
    for s in (-1, 1):
        a, b = sorted((s*32.1, s*63.9)); o = sec('end', [(0, 128), (8, 128), (16, 136), (16, 160), (0, 160)], a, b, 'frame'); c, d = sorted((s*39.6, s*55.4)); cut(o, pocket(12, 132, c, d, 6.2, .9), plate('c', rr(min(s*36, s*60), 141, max(s*36, s*60), 154, 1.4, 3), 14.7, 17, 'dark', -.2)); P.append(o)
        P += [bevel(plate('hood', rect(c, 136.4, d, 137.6), 15.8, 17.6, 'frame', .15), .12, 2), bevel(plate('badge', rr(min(s*37.2, s*58.8), 142.2, max(s*37.2, s*58.8), 152.8, 1.0, 3), 14.4, 15.7, 'paint', .2), .15, 2)]+[bolt((15.6, s*y, z), X, .4, .25, 'steel', 'socket') for y in (38.8, 57.2) for z in (143.8, 151.2)]+[bolt((15.95, s*y, z), X, .5, .34) for y in (34, 62) for z in (139.6, 157.6)]
        P += [bolt((12, s*y, 132), (1, 0, -1), .5, .34) for y in (35.6, 59.8)]
    P += [slab('sill', rect(.6, -63.8, 15.6, 63.8), -.6, .12, 'dark', .1, 1), slab('track', rect(.0, -71, .5, 71), -.6, -.1, 'steel', .02, 1)]+[slab('tread', rr(2.6+(k % 2)*6, -62+k*3, 7.4+(k % 2)*6, -61+k*3, .4, 2), .0, .3, 'steel', .08, 1) for k in range(42)]
    o = join('deldoor2frm', P); drop_faces(o, lambda c, m: c.x < .01 and m.x < -.9); return o

def wide_lights():
    """the game's own glowing panels: like those of the narrow door, the small ones further out"""
    import lift
    for m, *c, uv in lift.lights(): yield (m, *[(x, y+(math.copysign(7.6, y) if m == lift.LIGHT else 0), z) for x, y, z in c], uv)

# ---- slanted girder foot ----
def girder_foot():
    """box girder, 28 x 32: upright to 40, then leaning over to x = 26 at 104. Striped plates on the two broad sides"""
    k = 24/64; lean = lambda x, z: (x+max(0, z-40)*k, z); P = []
    out = [(-26, 0), (2, 0), (2, 40), (26, 104), (-2, 104), (-26, 40)]
    core = F(inset(out, 1.6), 13.6, -13.6, 'dark', 0); P.append(core)
    for s in (-1, 1):   # side webs with two pockets each, stiffeners and bolts
        o = F(inset(out, .3), s*13, s*15.4, 'frame', 0); lower = rr(-20.4, 6, -3.6, 33, 1.2, 4); upper = [lean(x, z) for x, z in ((-20.4, 50), (-3.6, 48), (-3.6, 95), (-20.4, 97))]; cut(o, F(lower, s*14.0, s*20, 'dark', 0), F(upper, s*14.0, s*20, 'dark', 0)); P.append(bevel(o, .25, 3, 25))
        ribs = [[lean(x, z) for x, z in ((-20.4, a), (-3.6, a+16.8*t), (-3.6, a+16.8*t+1.6), (-20.4, a+1.6))] for a, t in ((56, .8), (74, .8))]+[[(-20.4, 12), (-3.6, 25.4), (-3.6, 27), (-20.4, 13.6)]]; P += [F(q, s*13.8, s*15.0, 'frame', .2, 2) for q in ribs]
        P += [bevel(F([lean(x, z) for x, z in q], s*13.8, s*14.7, 'steel', 0), .1, 1) for q in ([(-19, 52), (-17.4, 52), (-17.4, 93), (-19, 93)], [(-16.2, 52), (-15.2, 52), (-15.2, 93), (-16.2, 93)], [(-19, 8), (-17.4, 8), (-17.4, 31), (-19, 31)])]
        fl = lambda x0, x1: F([lean(x0, .2), lean(x1, .2), lean(x1, 40), lean(x1, 103.8), lean(x0, 103.8), lean(x0, 40)], s*13.2, s*15.95, 'frame', .22, 3)
        P += [fl(-25.8, -22.8), fl(-1.2, 1.8)]; P += [bolt((*[lean(x, z)[0]], s*15.9, z), (0, s, 0), .55, .1, 'steel', 'socket') for x in (-24.3, .3) for z in (10, 22, 34, 46, 58, 70, 82, 94)]
        P += [F(rr(-24.8, 36.4, .8, 43.4, .8), s*14.6, s*15.9, 'frame', .25, 3)]+[bevel(cyl('pin', (x, s*15.4, 39.9), (0, s, 0), 1.5, .55, 24, 'steel'), .12, 2) for x in (-20, -4)]
    # broad sides: striped plates
    for side in (-1, 1):
        q = [(-12.8, 3.4), (12.8, 3.4), (12.8, 34.2), (11.2, 35.8), (-11.2, 35.8), (-12.8, 34.2)]; x = -26 if side < 0 else 2
        o = plate('stripe', q, x-side*1.0, x-side*.05, 'paint'); P.append(bevel(o, .14, 2, 30)); P.append(plate('back', rect(-15.8, .2, 15.8, 40), x-side*2.4, x-side*.7, 'frame'))
        L = math.hypot(64, 24); u = Vector((24, 0, 64))/L; n = Vector((64, 0, -24))/L*side; fr = Matrix((Vector((0, 1, 0)), u, n)).transposed().to_4x4(); fr.translation = Vector((x, 0, 40)); up = [H(rect(-15.8, .1, 15.8, L-.3), -2.4, -.7, 'frame', .15), H([(-12.8, 6.0), (-11.2, 4.4), (11.2, 4.4), (12.8, 6.0), (12.8, L-4), (-12.8, L-4)], -1.0, -.05, 'paint', .14)]
        up += [bolt((a, b, -.75), Z, .5, .5) for a in (-14.3, 14.3) for b in (5, 20, 35, 50, 63)]; P += moved(up, fr); P += [bolt((x-side*.75, a, b), (side, 0, 0), .5, .5) for a in (-14.3, 14.3) for b in (5, 20, 34)]
    P += [H(rect(-25.9, -15.9, 1.9, 15.9, .6), .0, 1.6, 'frame', .3, 3), H(rect(-2+.2, -15.7, 25.8, 15.7), 102.4, 103.95, 'frame', .2)]
    return join('warfoot', P)
def stripes(v, P, pc):
    """black diagonals on the yellow plates, on both sides leaning the same way"""
    import numpy as np
    x, y, z = P.T; t = np.where(z > 40, np.hypot(z-40, (z-40)*24/64)+40, z); on = np.modf((t+y*.62)/11.4+20)[0] < .42; return np.where(on[:, None], np.array((.022, .02, .014), 'f4'), np.asarray(pc, 'f4'))

# ---- outer doors of the Delta lift ----
def lift_leaf(s):
    """64 x 4 x 128 leaf of brushed plate with a dark belt; s = -1 left of x = 0, 1 right of it. Both sides alike"""
    P = []; R = lambda x0, z0, x1, z1, r=.5: rr(min(s*x0, s*x1), z0, max(s*x0, s*x1), z1, r, 4); f = lambda q, d0, d1, m, e=.12, g=2, tp=0: F(q, -2-d0, -2-d1, m, e, g, tp)
    P.append(f(R(.2, .2, 63.8, 127.8, .2), 0, .9, 'dark', 0))
    # meeting edge, outer rail with grip bars
    P += [f(R(.15, .15, 6.0, 127.85, .3), 0, 1.98, 'frame', .25, 3)]+[f(R(1.2, z, 4.9, z+12, .4), 1.8, 1.99, 'dark', .04, 1) for z in (24, 90)]+[f(R(60.4, .2, 63.8, 127.8, .3), 0, 1.9, 'frame', .22, 3)]+[bolt((s*x, -3.9, z), (0, -1, 0), .4, .1, 'steel', 'socket') for x in (3.1,) for z in (6, 18, 44, 54, 80, 110, 122)]
    # upper and lower plates
    up = f(R(6.8, 65.4, 59.8, 127.2, .6), .4, 1.6, 'paint', 0); lo = f(R(6.8, .8, 59.8, 42.6, .6), .4, 1.6, 'paint', 0)
    if s < 0: cut(lo, f(R(13.6, 14, 24.4, 24.8, 5.2), .7, 9, 'dark', 0)); P += [bevel(cyl('knob', (-19, -2.6, 19.4), (0, -1, 0), 4.2, .9, 40, 'steel'), .2, 3), f(R(16.2, 18.7, 21.8, 20.1, .4), 1.4, 1.85, 'dark', .08)]
    else: cut(up, f(R(14.6, 72.2, 50.8, 98.6, 1.2), .8, 9, 'dark', 0)); P += [f(R(15.6, 73.2, 49.8, 97.6, .9), .5, 1.75, 'steel', .22, 3), f(R(27, 98.8, 37, 100.4, .3), 1.4, 1.95, 'frame', .1)]+[f(R(17.6, 75.4+k*2.4, 47.8, 76.4+k*2.4, .4), 1.65, 1.9, 'frame', .08) for k in range(8)]
    P += [bevel(up, .16, 2, 30), bevel(lo, .16, 2, 30)]
    P += [f(R(8.6, 104+k*3.2 if s > 0 else 98+k*3.2, 57.8, 104.8+k*3.2 if s > 0 else 98.8+k*3.2, .3), 1.5, 1.75, 'paint', .08) for k in range(5 if s > 0 else 7)]+[f(R(27 if s < 0 else 8.6, 28+k*3.2, 57.8, 28.8+k*3.2, .3), 1.5, 1.75, 'paint', .08) for k in range(4)]
    # belt: ribbed rubber plate between two strips, bolted
    P += [f(R(6.8, 43.4, 59.8, 64.6, .4), .3, 1.1, 'dark', .1)]+[f(R(6.8, z, 59.8, z+1.7, .3), .9, 1.85, 'steel', .14) for z in (43.5, 62.8)]
    P += [bolt((s*x, -3.05, z), (0, -1, 0), .55, .5) for x in range(12, 58, 9) for z in (47.8, 60)]+[f(R(9+k*7.1, 49.6, 14.4+k*7.1, 58.4, .8), 1.0, 1.5, 'rubber', .2, 3) for k in range(7)]
    if s > 0: P += [f(R(7.4, 45.6, 25.6, 62.4, .8), 1.0, 1.8, 'frame', .2, 3), f(R(10.2, 49.6, 14.8, 58.4, .6), 1.7, 1.95, 'dark', .06, 1), f(R(11.4, 50.8, 13.6, 57.2, .4), 1.8, 1.99, 'steel', .06, 1)]
    # signs: striped plate beside the edge, tags at top and foot
    if s < 0:
        for z, w in ((104, 1), (22, -1)): P += [f(R(8.4, z-7, 13.2, z+7, .2), 1.5, 1.72, 'lamp', .04, 1), f(R(8.9, z-5 if w < 0 else z-1.4, 12.7, z+1.4 if w < 0 else z+6.5, .1), 1.68, 1.8, 'accent', .02, 1)]+[f([(-12.7, (z-4.6 if w < 0 else z-1)+k*2.3), (-8.9, (z-2.6 if w < 0 else z+1)+k*2.3), (-8.9, (z-1.7 if w < 0 else z+1.9)+k*2.3), (-12.7, (z-3.7 if w < 0 else z-.1)+k*2.3)], 1.75, 1.85, 'lamp', .01, 1) for k in range(3)]
    for z in (121.5, 5.2): P += [f(R(29, z, 36, z+2, .2), 1.5, 1.75, 'lamp', .04, 1), f(R(29.5, z+.4, 32.3, z+1.6, .1), 1.7, 1.84, 'accent', .02, 1), f(R(32.8, z+.4, 35.5, z+1.6, .1), 1.7, 1.84, 'dark', .02, 1)]
    P += [bolt((s*x, -3.6, z), (0, -1, 0), .42, .24, 'steel', 'socket') for x in (8.4, 58.2) for z in ((67.4, 125.4, 2.6, 41) if x > 9 else (67.4, 125.4, 41, 2.6))]+[f([(s*x, z) for x, z in q][::s], 1.4, 1.95, 'frame', .12) for q in ([(52, 126.6), (59.4, 126.6), (59.4, 119.2)], [(52, 1.4), (59.4, 8.8), (59.4, 1.4)])]
    return join('delelev', both(P, -2))
def lift_left(): return lift_leaf(-1)
def lift_right(): return lift_leaf(1)

# ---- lift door with the half round lock ----
def lock_leaf():
    """44 x 4 x 128 sliding door, x = -44..0, lock on the edge x = 0. Both sides alike"""
    P = []; f = lambda q, d0, d1, m, e=.12, g=2, tp=0: F(q, 2-d0, 2-d1, m, e, g, tp); L = (0, 53); arc = lambda r, a0=90, a1=270, n=28: [(L[0]+r*math.cos(math.radians(a0+(a1-a0)*i/n)), L[1]+r*math.sin(math.radians(a0+(a1-a0)*i/n))) for i in range(n+1)]
    b = f(rect(-43.9, .1, -.1, 127.9), 0, 1.7, 'paint', 0); panel = rr(-37.4, 7, -10.6, 121, 3.0, 6); cut(b, f(panel, .8, 9, 'dark', 0), f([(x+.6 if x > -.01 else x, z) for x, z in arc(17.6)], .8, 9, 'dark', 0)); P.append(bevel(b, .2, 3, 30))
    # inner panel, cut round the lock
    i = f(inset(panel, .9), .4, 1.35, 'frame', 0); cut(i, f([(x+1, z) if abs(x) < .01 else (x, z) for x, z in arc(20.4)], -1, 9, 'dark', 0), f(rr(-34, 73.4, -16.6, 77.4, 1.4), .9, 9, 'dark', 0)); P.append(bevel(i, .18, 2, 30)); t = f(inset(panel, 2.6), 1.2, 1.62, 'frame', 0); cut(t, f(inset(panel, 3.5), 0, 9, 'dark', 0), f([(x+1, z) if abs(x) < .01 else (x, z) for x, z in arc(21.6)], -1, 9, 'dark', 0)); P.append(bevel(t, .08, 1, 30))
    P += [f(rr(-22.4, 73.9, -17.2, 76.9, .6), .8, 1.7, 'steel', .16, 3), f(rr(-21, 74.9, -18.8, 75.9, .3), 1.6, 1.85, 'lamp', .04, 1)]+[f(rr(-31.6, 84+k*4.6, -16.4, 86+k*4.6, .7), 1.25, 1.6, 'dark', .1) for k in range(7)]
    # lock: ring, core, latch bar
    half = lambda r, e=0: [(min(x, -.12), z) for x, z in arc(r)]
    o = f(half(16.6), .4, 1.9, 'steel', 0); cut(o, f([(x+1 if x > -.2 else x, z) for x, z in arc(11.4)], 1.0, 9, 'dark', 0)); P.append(bevel(o, .24, 3, 30)); P += [f(half(10.4), .8, 1.6, 'dark', .16), f(half(6.4), 1.5, 1.9, 'frame', .14), f(rr(-3.6, 49.6, -.9, 56.4, .3), 1.8, 1.97, 'dark', .04, 1), f([(-8.8, 51.8), (-7.0, 53), (-8.8, 54.2)], 1.5, 1.72, 'accent', .02, 1)]
    P += [bolt((14*math.cos(a), .15, 53+14*math.sin(a)), (0, -1, 0), .5, .12, 'steel', 'socket') for a in (math.radians(d) for d in (105, 135, 225, 255))]+[f([(14.9*math.cos(math.radians(a)), 53+14.9*math.sin(math.radians(a))) for a in range(166, 195, 4)]+[(13.1*math.cos(math.radians(a)), 53+13.1*math.sin(math.radians(a))) for a in range(194, 165, -4)], 1.8, 1.96, 'dark', .02, 1)]
    P += [f(rr(-26.6, 50.2, -17.0, 55.8, .8), .9, 1.75, 'dark', .16, 3), f(rr(-25.4, 51.2, -18.4, 54.8, .5), 1.6, 1.88, 'frame', .1), f(rr(-40.6, 49.6, -25.8, 56.4, .8), 1.2, 1.95, 'lamp', .18, 3), f(rr(-34, 50.6, -33.4, 55.4, .1), 1.9, 1.99, 'dark', .01, 1)]+[bolt((x, .1, z), (0, -1, 0), .34, .1, 'steel', 'socket') for x in (-39, -28) for z in (51, 55)]
    # drive in the lower corner: wheel, belt channel
    P += [bevel(cyl('w', (-19.4, 1.2, 17.6), (0, -1, 0), 5.0, .8, 44, 'steel'), .2, 3), bevel(cyl('w', (-19.4, .6, 17.6), (0, -1, 0), 3.0, .4, 36, 'dark'), .1, 1), bevel(cyl('w', (-19.4, .4, 17.6), (0, -1, 0), 1.2, .35, 6, 'steel'), .08, 1)]
    P += [f([(-35, 10.6), (-29, 10.6), (-26.6, 13.4), (-26.6, 19.6), (-22.6, 24.6), (-16.4, 24.6), (-14.4, 27), (-14.4, 32), (-17, 32), (-17, 27.6), (-24, 27.4), (-29.4, 21), (-29.4, 14.6), (-31, 13.2), (-35, 13.2)], 1.1, 1.62, 'rubber', .14, 3)]+[disc((x, .75, z), (0, -1, 0), 1.3, .45, 'steel', .1, 24) for x, z in ((-32.6, 24.6), (-13.6, 13))]
    P += [f(rr(-41.6, z, -39.4, z+3, .3), 1.6, 1.85, 'lamp' if k else 'dark', .05, 1) for z, k in ((70, 1), (67, 0), (33, 1), (30, 0))]+[bolt((x, .35, z), (0, -1, 0), .6, .3, 'steel', 'socket') for x in (-41, -5) for z in (3.6, 124.4)]+[bolt((-7.6, .35, z), (0, -1, 0), .7, .3, 'steel', 'socket') for z in (32, 74.4)]
    return join('elevator_door', both(P, 2))

# ---- doorway with a round top: a hood over the lintel carries the game's sign ----
def doorway(low=False):
    """97 x 28 x 156 doorway, x > 0 half; low = the version whose sign hangs forward"""
    P = []
    inner = [(31.9, -61.2), (31.9, 46.5), (31.2, 50.4), (28.6, 54), (24.6, 56.2), (0, 57.0)]; outer = [(0, 94.3), (15.9, 94.3), (23.6, 90.6), (31.3, 81.9), (42.3, 74.9), (48.5, 64), (48.5, -61.2)] if not low else [(0, 82), (15.9, 82), (23.6, 80), (31.3, 75.8), (42.3, 72.4), (48.5, 64), (48.5, -61.2)]
    P.append(F(inner+outer, 4.2, -3.2, 'frame', .4, 3)); P.append(F([(x+1.0 if z < 50 else x, z+(1 if x < 31 else 0)) for x, z in inner]+[(0, 62), (27, 62), (38, 54), (40.5, 46), (40.5, -61.2)], -2.8, -12.8, 'dark', .3, 3))
    # rubber seal and rail in the opening
    P.append(F([(x+.1, z) for x, z in inner]+[(0, 58.6), (25, 57.8), (30, 55), (33, 51), (33.6, 46.5), (33.6, -61.2)], .8, -1.6, 'rubber', .15))
    # post: shin plate, thigh plate, shoulder
    f = F; P += [f(rr(33.2, -60.8, 46.6, -50.2, 1.2), -8, -21.8, 'frame', .5, 4), f(rr(34.6, -59.6, 45.2, -51.6, .8), -21.5, -22.3, 'dark', .15)]+[bolt((x, -22.2, z), (0, -1, 0), .6, .4) for x in (36, 43.8) for z in (-58, -53.2)]
    P += [W([(-16.8, -49.4), (-18.2, -42.3), (-18.4, -13.9), (-20.4, -7.6), (-8, -7.6), (-8, -49.4)], 33.4, 44.0, 'paint', .45, 4)]
    q = [(35.2, -45.6), (42.2, -45.6), (42.2, -17), (35.2, -17)]; P += [f(q, -17.6, -18.9, 'frame', .25, 3), f(rr(36.4, -30.4, 37.6, -21, .4), -18.7, -19.2, 'lamp', .08, 1), f(rr(38.8, -44, 41, -20, .6), -18.6, -19.5, 'dark', .14)]+[bolt((39.9, -19.4, z), (0, -1, 0), .4, .3, 'steel', 'socket') for z in (-42, -32, -22)]
    # shoulder unit: thick grip housing on the front at hand height
    P += [W([(-8, -6.6), (-22.4, -6.6), (-23.8, -4.6), (-23.8, 22.4), (-22.4, 24.6), (-8, 24.6)], 34.0, 43.2, 'frame', .6, 4), f(rr(35.6, -4.0, 41.6, 21.6, 1.2), -23.4, -24.3, 'accent', .25, 3), f(rr(36.8, 1.0, 40.4, 20.0, .8), -24.1, -24.8, 'frame', .18, 3), f(rr(37.2, -2.6, 40.0, -.8, .4), -24.1, -24.6, 'accent', .08, 1)]
    P += [bolt((x, -23.8, z), (0, -1, 0), .4, .3) for x in (34.9, 42.3) for z in (-4.6, 22.4)]
    P += [bevel(cyl('strut', (45.4, -14.2, -48)  , Z, 1.1, 101, 20, 'steel'), .1, 1)]+[f(rr(44.0, z, 47.0, z+2.4, .4), -11, -16, 'frame', .2) for z in (-46, -10, 26, 48)]
    # upper post and the bent corner, up to the lintel
    P += [W([(-8, 25.4), (-17.6, 25.4), (-17.9, 46.0), (-17.2, 50.4), (-8, 50.4)], 33.6, 43.8, 'paint', .45, 4), f(rr(35.6, 29, 41.8, 46, 1.0), -17.4, -18.7, 'frame', .25, 3), f(rr(37.2, 36, 40.2, 43.4, .4), -18.5, -19.0, 'accent', .08, 1), f(rr(37.6, 41.4, 39.8, 42.8, .2), -18.9, -19.1, 'lamp', .03, 1)]
    P += [f([(31.4, 51.4), (33.4, 51.2), (43.4, 51.2), (43.0, 55.6), (37.6, 66), (30.6, 72.6), (24.2, 73.4), (24.2, 58.4), (29.6, 56.4)], -6, -18.4, 'frame', .55, 4), f([(35.2, 54.8), (39.6, 54.8), (39.2, 57.4), (35.0, 64.6), (29.6, 68.8), (27.4, 68.8), (27.4, 62), (32.2, 60)], -18.0, -19.6, 'paint', .4, 3)]+[bolt((x, -18.3, z), (0, -1, 0), .5, .35) for x, z in ((41.4, 53), (26, 60), (26, 71.4), (39.6, 60.2))]
    # lintel and hood round the sign
    P += [f([(0, 58.6), (23.6, 58.6), (23.6, 68.6), (0, 68.6)] if not low else [(0, 58.6), (23.6, 58.6), (23.6, 65), (0, 65)], -6, -17.8, 'paint', .4, 3)]+[f(rr(2+k*5.0, 60.8, 5.4+k*5.0, 63.4, .5), -17.5, -18.4, 'dark', .12) for k in range(4)]
    a, b = (Vector((0, -21.2, 73.0)), Vector((0, -23.2, 89.0))) if not low else (Vector((0, -22.3, 65.8)), Vector((0, -33.7, 73.1))); u = (b-a).normalized(); n = Vector((1, 0, 0)).cross(u); n = n if n.y < 0 else -n; w = (b-a).length
    fr = Matrix((Vector((1, 0, 0)), u, n)).transposed().to_4x4(); fr.translation = (a+b)/2; h = w/2
    o = H(rr(-19.6, -h-2.2, 19.6, h+2.0, 2.2, 5), -4.6, 1.6, 'frame', 0); cut(o, H(rr(-16.9, -h-.35, 16.9, h+.35, .5), -.35, 5, 'dark', 0)); c = [bevel(o, .35, 4, 30)]
    c += [H(rr(-16.8, -h-.2, 16.8, h+.2, .3), -1.2, -.3, 'dark', 0)]+[H([(17.6, y), (18.8, y), (18.8, y+1), (17.6, y+1)], 1.4, 2.0, 'steel', .1) for y in (-h*.6, h*.45)]+[H(rr(-19.0, h+.6, 19.0, h+1.8, .4), 1.2, 3.4, 'frame', .25, 3)]
    P += moved(c, fr)
    back = [(-2, 70), (-2, 92.6), (-12, 90.8), (-20.4, 88.2), (-18.4, 72)] if not low else [(-2, 64), (-2, 81), (-16, 80.6), (-29.6, 75.4), (-19.6, 65.6)]; P += [W(back, -20.6, 20.6, 'paint', .5, 4)]+[W([(y*.9-1, z+(.9 if z > 78 else .2)) for y, z in back], x-.7, x+.7, 'frame', .2) for x in (8, 15)]
    P += [tube('lead', [(22, -8, 74), (26, -9, 78), (30.5, -8.6, 76), (35, -8, 70), (38.6, -9.6, 62), (41, -10, 52)] if not low else [(21, -8, 70), (25, -9, 74), (30, -8.6, 73), (35, -8, 69), (38.6, -9.6, 61), (41, -10, 52)], .7, 'rubber', .5, 14)]
    # lamp housing under the lintel
    o = H(rect(-20.6, -9.6, 20.6, .2, .8), 54.9, 58.6, 'frame', 0); cut(o, H(rect(-18.5, -8.35, 18.5, -1.05), 50, 55.5, 'dark', 0)); P.append(bevel(o, .25, 3, 30)); P += [bevel(cyl('bar', (x, -8.6, 54.75), Y, .22, 7.8, 10, 'steel'), .04, 1) for x in (6.2, 12.4)]
    return halfx(join('smalldoor', P))
def halfx(o):
    """keeps x > 0; build.py adds the mirror image"""
    bm = bmesh.new(); bm.from_mesh(o.data); bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=(0, 0, 0), plane_no=(1, 0, 0), dist=.001, clear_inner=True); bm.to_mesh(o.data); bm.free(); drop_faces(o, lambda c, m: c.x < .004 and m.x < -.9); return o
def doorway_low(): return doorway(True)

SIGN, LAMP = 'models/mapobjects/doors/smalldoor_sign', 'models/mapobjects/doors/smalldoor_light'; UV = ((0, 0), (1, 0), (1, 1), (0, 1))
def doorway_lights(z0=(-21.2, 73.0), z1=(-23.2, 89.0)):
    yield (SIGN, (-16.5, *z0), (16.5, *z0), (16.5, *z1), (-16.5, *z1), UV); yield (LAMP, (-18.3, -1.2, 54.5), (18.3, -1.2, 54.5), (18.3, -8.2, 54.5), (-18.3, -8.2, 54.5), ((0, 1), (1, 1), (1, 0), (0, 0)))
def doorway_low_lights(): yield from doorway_lights((-22.3, 65.8), (-33.7, 73.1))
DOORWAY = [((31.9, -23, -61), (48.5, 4.2, 58)), ((-48.5, -23, -61), (-31.9, 4.2, 58)), ((-48.5, -18, 58), (48.5, 4.2, 82))]
