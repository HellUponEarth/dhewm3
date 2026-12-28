# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The lift door of the Mars City corridors: sliding leaf (plain and with windows) and its frame. Drawn looking along x, like the game's."""
from kit import *
from office import rr, slab, frame_at, X, Y, Z

FIELDS = [([(48, 16.2), (48, 47.8), (-48, 47.8), (-48, 32), (-40.1, 16.2)], [(36, 19), (36, 45), (-37, 45), (-37, 36), (-20, 19)]),
    ([(48, 64.2), (48, 111.8), (-40, 111.8), (-40, 104), (-48, 96), (-48, 64.2)], [(36, 67), (36, 109), (-20, 109), (-37, 92), (-37, 67)])]
def twin(objs):
    """the same parts once more on the other side of x = 0. A real copy, so that lettering reads correctly on both sides"""
    flat = []
    for o in objs: flat += o if isinstance(o, (list, tuple)) else [o]
    return flat+moved([link(bpy.data.objects.new('twin', o.data.copy())) for o in flat], Matrix.Scale(-1, 4, (1, 0, 0)))

def leaf(windows=False):
    """96 x 128 leaf, 4 thick: three girders with sunken plates between them, stepped closing edge at -y. Nothing may stand out further than 2, because the leaf runs in the frame's slot"""
    P = []; b = lambda n, q, x0, x1, m, t=0, e=.1, s=2: bevel(plate(n, q, x0, x1, m, t), e, s, 30)
    for q, w in FIELDS:
        o = plate('field', q, 0, .85, 'paint'); cut(o, plate('c', w, -1 if windows else .3, 3, 'dark', 0 if windows else -.3)); P.append(bevel(o, .12, 2, 30))
        o = plate('edge', q, .5, 1.45, 'frame'); cut(o, plate('c', inset(q, 1.5), -1, 3, 'dark', -.25)); P.append(bevel(o, .14, 2, 30))   # welded angle round the plate
        ys, zs = [p[0] for p in q], [p[1] for p in q]
        if windows:   # rubber seal and clamping frame round each opening
            for d0, d1, x, m in ((-2.5, .3, 1.82, 'frame'), (-.1, 1.1, 1.05, 'rubber'), (.7, 1.5, .55, 'steel')): r = plate('seal', inset(w, d0), 0 if m != 'frame' else .6, x, m, .45 if m == 'frame' else 0); cut(r, plate('c', inset(w, d1), -1, 3, 'dark')); P.append(bevel(r, .12, 2, 30))
            n = len(w)
            for i in range(n):
                a, c = Vector(inset(w, -.85)[i]), Vector(inset(w, -.85)[(i+1) % n]); k = max(1, round((c-a).length/9))
                P += [bolt((1.8, *(a+(c-a)*(j+.5)/k)), X, .3, .14, 'steel', 'socket') for j in range(k)]
        else:
            i = plate('press', inset(w, 1.8), .2, 1.36, 'paint', .4); P.append(bevel(i, .14, 2, 30))
        z = [zs[0]+2.2, max(zs)-2.2]; P += [bolt((1.42, y, v-math.copysign(1.5, v-(zs[0]+max(zs))/2)*-1), X, .36, .22) for v in z for y in range(-26 if v < 20 else -36, 46, 12)]
        a, c = zs[0], max(zs)   # vent with slanted blades, and two cables in clips from girder to girder
        o = plate('vent', rr(40.4, a+6, 45.8, c-6, .8, 3), .7, 1.7, 'frame'); cut(o, plate('c', rr(41.3, a+7.4, 44.9, c-7.4, .4, 3), .95, 3, 'dark')); P.append(bevel(o, .15, 2, 30)); P += [bevel(loft('blade', [[(x, y, z) for x, z in ((.9, v), (1.05, v-.25), (1.68, v+.75), (1.53, v+1.0))] for y in (41.2, 45)], 'steel'), .05, 1) for v in [a+8.2+k*1.7 for k in range(int((c-a-17)/1.7)+1)]]
        P += [bevel(cyl('cable', (1.3, y, a-.6), Z, r, c-a+1.2, 14, m), .03, 1) for y, r, m in ((39.6, .42, 'rubber'), (38.9, .26, 'accent'))] if not windows else [bevel(cyl('cable', (1.28, 39.5, a-.6), Z, .4, c-a+1.2, 14, 'rubber'), .03, 1)]
        P += [b('clip', rr(38.3 if not windows else 38.8, v-.7, 40.3, v+.7, .25, 3), .8, 1.86, 'steel', .1) for v in [a+3+(c-a-6)*k/3 for k in range(4)]]
        if a > 60: P += [b('gusset', [(-47.2, a+1.4), (-41.2, a+1.4), (-47.2, a+7.4)], .8, 1.6, 'frame', .1), bolt((1.6, -45.2, a+3.4), X, .4, .22)]
    for z0, z1, y0 in ((0, 16, -40), (48, 64, -48), (112, 128, -40)):   # girders
        o = plate('girder', rect(y0, z0, 48, z1), 0, 1.86, 'frame'); m = (z0+z1)/2; cut(o, plate('c', rr(29.6, m-1.5, 46.6, m+1.5, .9, 4), 1.1, 3, 'dark', -.15), *[plate('c', rect(y0+6 if z0 != 48 else -30, v-.25, 27, v+.25), 1.6, 3, 'dark') for v in (z0+2.2, z1-2.2)]); P.append(bevel(o, .2, 2, 30))
        P += [b('lip', rr(y0+.6, v-.55, 47.2, v+.55, .3, 3), 1.6, 1.98, 'steel', .1) for v in (z0+.75, z1-.75)]+[bevel(cyl('pull', (1.35, 31, m), Y, .42, 14.2, 20, 'steel'), .08, 1)]+[b('end', rr(y, m-1.2, y+1.4, m+1.2, .3, 3), .9, 1.9, 'dark', .1) for y in (30.4, 44.4)]
        P += [b('wear', rr(y0+7.4 if z0 != 48 else -26, m-3.0 if z0 != 48 else z0+2.9, y0+10.4 if z0 != 48 else 26, m+3.0 if z0 != 48 else z0+3.5, .25, 3), 1.8, 1.94, 'dark', .04, 1)]+[bolt((1.85, y, v), X, .42, .13, 'steel', 'socket') for y in (y0+3.2 if z0 != 48 else -28.5, -16, 0, 14, 27.9) for v in (z0+4.6, z1-4.6)]
    # lock in the closing edge
    q = [(-47.9, 45.5), (-41.2, 50.6), (-41.2, 61.4), (-47.9, 66.5)]; P.append(b('lock', q, 1.4, 1.97, 'dark', .2)); P += [b('block', rr(-46.6, z-1.6, -42.4, z+1.6, .4), 1.8, 2.0, 'steel', .08) for z in (52.8, 59.2)]+[b('bolt', rr(-47.6, 54.9, -40, 57.1, .4), 1.8, 2.0, 'steel', .08), b('catch', rr(-39.6, 52.6, -33.6, 59.4, .7), 1.8, 1.99, 'dark', .1), b('tongue', rr(-38.7, 53.7, -34.5, 58.3, .4), 1.85, 2.0, 'steel', .06)]
    if not windows:
        L = lambda y0, z0, y1, z1, m, x=1.46: P.append(b('mark', rect(y0, z0, y1, z1), 1.3, x, m, 0, .03, 1))
        L(26.4, 70.6, 34, 92, 'lamp'); L(1, 70.6, 25.4, 86.4, 'lamp'); L(1, 87.2, 25.4, 92, 'accent'); L(-9.6, 70.6, -1.4, 92, 'dark'); L(-8.8, 82, -2.2, 91.2, 'lamp', 1.52); L(-8.8, 71.4, -2.2, 80.8, 'accent', 1.52); L(-22, 70.6, -10.6, 92, 'lamp')
        P += [b('stripe', [(-25.8, 72+k*5.2), (-23, 74.6+k*5.2), (-23, 77.4+k*5.2), (-25.8, 74.8+k*5.2)], 1.3, 1.46, 'lamp', 0, .03, 1) for k in range(4)]
        P += [b('sign', [(1.6, 27), (1.6, 42), (-15, 42), (-15, 35.6), (-7.6, 27)], 1.3, 1.5, 'accent', .1, .04, 1), b('sign2', [(.4, 28.2), (.4, 40.8), (-13.8, 40.8), (-13.8, 36.2), (-7, 28.2)], 1.4, 1.56, 'lamp', .05, .03, 1)]
    P += [bevel(cyl('ring', (1.55, -34.6, 22.3), X, 1.6, .36, 32, 'steel'), .12, 2), cyl('barrel', (1.8, -34.6, 22.3), X, 1.0, .16, 24, 'dark')] if windows else []
    P = twin(P)+[plate('nose', rect(47.4, .2, 48, 127.8), -1.7, 1.7, 'rubber')]; return join('deldoor1', P)
def leaf_windows(): return leaf(True)

LIGHT, WIDE = 'textures/base_door/doorlight', 'textures/base_door/doorlightdel'
def lights():
    """glowing panels over the opening, the game's own materials"""
    for s, f in ((1, 'textures/sfx/flare_cv'), (-1, 'textures/sfx/flare_cv2')):
        d = .45
        for y0, y1, u in ((-47.0, -33.0, 1), (33.0, 47.0, 0)):
            c = [(s*(10.0-d), y0, 130.0+d), (s*(10.0-d), y1, 130.0+d), (s*(14.0-d), y1, 134.0+d), (s*(14.0-d), y0, 134.0+d)]; w = [(u, 0), (1-u, 0), (1-u, 1), (u, 1)]
            yield (LIGHT, *(c if s > 0 else [c[i] for i in (1, 0, 3, 2)]), w if s > 0 else [w[i] for i in (1, 0, 3, 2)])
        c = [(s*(8.9-d), -30.6, 136.9+d), (s*(8.9-d), 30.6, 136.9+d), (s*(15.1-d), 30.6, 143.1+d), (s*(15.1-d), -30.6, 143.1+d)]; w = [(1, 0), (0, 0), (0, 1), (1, 1)]; yield (WIDE, *(c if s > 0 else [c[i] for i in (1, 0, 3, 2)]), w if s > 0 else [w[i] for i in (1, 0, 3, 2)])
        c = [(s*12.9, -22.2, 139.4), (s*12.9, 22.1, 139.4), (s*13.5, 22.1, 140.0), (s*13.5, -22.2, 140.0)]; w = [(0, 0), (0, 0), (1, 1), (1, 1)]; yield (f, *(c if s > 0 else [c[i] for i in (1, 0, 3, 2)]), w if s > 0 else [w[i] for i in (1, 0, 3, 2)])

def frame():
    """128 x 160 frame, 32 deep, x > 0 half: jaws that grip the leaf, armoured posts, lintel with lights"""
    P = []; jaw = [(40, 0), (40, 16), (48, 32), (48, 40), (40, 48), (40, 64), (48, 72), (48, 96), (40, 104), (40, 128)]; post = [(48, 0), (48, 16), (56, 32), (56, 96), (48, 104), (48, 136)]
    for s in (-1, 1):
        m = lambda q: [(s*y, z) for y, z in q]; pl = lambda n, q, x0, x1, mat, t=0, e=.18, g=2: bevel(plate(n, m(q), x0, x1, mat, t), e, g, 28)
        P += [plate('channel', m(rect(51.6, 0, 58, 128)), 0, 2.4, 'dark'), pl('rail', rect(51.0, 1, 51.8, 127), .5, 1.3, 'steel', 0, .1, 1)]
        for z0, z1 in ((0, 31.8), (32.2, 71.8), (72.2, 128)):   # the jaw in three castings
            q = [p for p in jaw if z0-.5 <= p[1] <= z1+.5]; q = [(p[0], min(max(p[1], z0), z1)) for p in q]
            if z0 == 32.2: q = [(48, 32.2), (48, 40), (40, 48), (40, 64), (47.8, 71.8)]
            if z0 == 0: q = [(40, 0), (40, 16), (47.9, 31.8)]
            o = plate('jaw', m([*q, (57, z1), (57, z0)]), 2.1, 7.9, 'frame'); P.append(bevel(o, .35, 3, 28))
        P += [pl('seal', [*[(y+.5, z) for y, z in jaw], *[(y+2.2, z) for y, z in jaw[::-1]]], 2.0, 2.5, 'rubber', 0, .06, 1)]
        P += [bolt((7.85, s*y, z), X, .55, .35) for y, z in ((43, 4), (43, 13), (45.6, 51.5), (45.6, 60.5), (43.5, 109), (43.5, 124))]
        P += [pl('clamp', rr(42.6, 53.4, 49.4, 58.6, .8, 3), 7.6, 8.7, 'dark', .15, .15), pl('wedge', rr(44, 54.6, 48, 57.4, .5, 3), 8.4, 9.1, 'steel', .1, .1)]
        # post: boot, tall panel, head; dark seams between
        P.append(plate('core', m([*post, (48, 159.8), (63.8, 159.8), (63.8, 0)]), 6, 15.2, 'dark'))
        for q, holes in (([(48, 0), (48, 15.8), (55.8, 31.4), (64, 31.4), (64, 0)], [rr(53, 3, 61, 13, 1, 3)]), ([(56, 31.9), (56, 96), (55.7, 96.3), (64, 96.3), (64, 31.9)], [rr(57.6, 36, 62.4, 60, .8, 3), rr(57.6, 64, 62.4, 92, .8, 3)]), ([(55.2, 96.8), (48, 104), (48, 136), (48, 160), (64, 160), (64, 96.8)], [rr(51, 107, 61, 125, 1.2, 3)])):
            o = plate('armour', m(q), 8, 16, 'paint'); cut(o, *[plate('c', m(h), 14.9, 17, 'dark', -.25) for h in holes]); P.append(bevel(o, .3, 3, 28))
        P += [pl('louvre', rect(58.2, 65.4+k*2.2, 61.8, 66.5+k*2.2), 14.6, 15.6, 'steel', .1, .06, 1) for k in range(12)]+[bevel(cyl('pipe', (15.1, s*y, 36.6), Z, .7, 22.8, 20, x), .06, 1) for y, x in ((58.9, 'steel'), (61.1, 'rubber'))]+[pl('clip', rect(57.9, z, 62.1, z+1.2, .2), 14.9, 16.0, 'frame', .1, .1, 1) for z in (40, 48, 56)]
        P += [pl('cover', rr(53.7, 3.7, 60.3, 12.3, .7, 3), 14.7, 15.6, 'frame', .15, .12), pl('slit', rr(55.6, 7.5, 58.4, 8.5, .3, 2), 15.4, 15.75, 'dark', 0, .05, 1), pl('hatch', rr(52, 108, 60, 124, .9, 3), 14.7, 15.7, 'frame', .15, .14), pl('grip', rr(55.2, 113, 56.8, 119, .5, 3), 15.5, 16.0, 'steel', .1, .1), pl('tag', rect(52.8, 121, 59.2, 123), 15.6, 15.8, 'accent', 0, .03, 1)]
        P += [bolt((15.95, s*y, z), X, .5, .34) for y, z in ((50.2, 1.8), (62.2, 1.8), (62.2, 29.4), (57.4, 33.6), (62.6, 33.6), (57.4, 94.6), (62.6, 94.6), (62.2, 99), (50, 105.6), (50, 126.8), (62.2, 126.8), (50, 157.8), (62.2, 157.8), (62.2, 140))]
        # cable loom from the foot box to the head, grab bar, hinge straps: they stand out of the wall by up to 2.5
        P += [hose('loom', [(15.4, s*52.2, 20.0), (17.0, s*52.6, 22.6), (17.0, s*54.6, 29), (17.0, s*62.0, 35.4), (17.0, s*62.6, 50), (17.0, s*62.6, 78), (17.0, s*62.2, 92), (17.0, s*58.6, 99), (17.0, s*53, 103.4), (15.4, s*52.4, 106)], .62, 'rubber', 12, 8), hose('loom', [(15.4, s*53.8, 19.4), (16.7, s*54.2, 21.6), (16.7, s*56.2, 27.6), (16.7, s*61.2, 33.4), (16.7, s*61.3, 50), (16.7, s*61.3, 78), (16.7, s*60.9, 91.4), (16.7, s*57.4, 97.6), (16.7, s*54.6, 102.6), (15.4, s*54.0, 106)], .42, 'accent', 10, 8)]
        P += [pl('saddle', rr(60.2, z-.9, 63.7, z+.9, .4, 3), 15.8, 18.0, 'steel', .15, .15) for z in (44, 62, 82)]+[pl('gland', rr(51.0, z-1.3, 55.2, z+1.3, .6, 3), 15.8, 17.0, 'frame', .2, .2) for z in (18.6, 106.6)]
        P += [pl('strap', [(49.2, z), (54.6, z+(5.0 if z < 60 else -5.0)), (54.6, z+(8.0 if z < 60 else -8.0)), (49.2, z+(3.0 if z < 60 else -3.0))][::1 if z < 60 else -1], 7.7, 9.0, 'steel', .1, .12) for z in (34.0, 94.0)]
        P += [pl('foot', rr(40.6, 1, 47.4, 9.6, .8, 3), 7.8, 9.2, 'frame', .3, .2), pl('kick', rr(41.6, 2, 46.4, 8.6, .5, 3), 9.0, 9.6, 'steel', .15, .1), pl('box', rr(41.4, 112, 47.2, 122, .7, 3), 7.8, 9.8, 'frame', .35, .25), pl('boxlid', rr(42.2, 113, 46.4, 121, .5, 3), 9.6, 10.2, 'paint', .15, .1), pl('grille', rr(43, 114, 45.6, 115, .3, 2), 10.1, 10.4, 'dark', 0, .04, 1), pl('grille', rr(43, 116.2, 45.6, 117.2, .3, 2), 10.1, 10.4, 'dark', 0, .04, 1)]
    # lamp cages: bars over the wide light, a hood over each small one
    P += [bevel(loft('bar', [[(x+a, y+b, z+a) for a, b in ((-.35, -.35), (.35, -.35), (.35, .35), (-.35, .35))] for x, z in ((8.2, 135.6), (9.6, 134.6), (17.0, 142.0), (15.6, 144.0))], 'steel'), .08, 1) for y in (-30.2, -15.1, 0, 15.1, 30.2)]+[bevel(cyl('bar', (13.4, -30.6, 138.4), Y, .32, 61.2, 14, 'steel'), .05, 1)]
    P += [bevel(plate('hood', rect(s*32.6 if s > 0 else -47.4, 136.4, s*47.4 if s > 0 else -32.6, 137.6), 15.8, 17.6, 'frame', .15), .12, 2) for s in (-1, 1)]
    # lintel
    sec = lambda n, q, y0, y1, mat, e=.3: bevel(loft(n, [[(x, y, z) for x, z in q] for y in (y0, y1)], mat), e, 3, 28); n = Vector((1, 0, -1)).normalized()
    def pocket(x, z, y0, y1, w, d): u = Vector((1, 0, 1)).normalized(); c = Vector((x, 0, z)); return loft('c', [[tuple(c+u*a+n*h+Vector((0, y, 0))) for a, y in ((-w/2, y0), (w/2, y0), (w/2, y1), (-w/2, y1))] for h in (-d, 2)], 'dark')
    o = sec('lintel', [(0, 128), (8, 128), (8, 136), (16, 144), (16, 160), (0, 160)], -31.8, 31.8, 'paint'); cut(o, pocket(12, 140, -30.8, 30.8, 9.0, .9), *[plate('c', rr(a, 147.5, a+18, 156.5, 1, 3), 14.9, 17, 'dark', -.25) for a in (-29, -9, 11)]); P.append(o)
    for a in (-29, -9, 11): P += [bevel(plate('blade', rect(a+1.2, 148.8+k*1.8, a+16.8, 149.8+k*1.8), 14.5, 15.7, 'frame', .1), .06, 1) for k in range(4)]
    P += [bevel(plate('lip', rect(-31, 129.6, 31, 134.4, .8), 7.8, 8.6, 'frame', .2), .15, 2)]+[bolt((8.55, y, 132), X, .5, .3) for y in range(-28, 29, 14)]+[bolt((15.95, y, z), X, .5, .34) for y in (-30.4, -10, 10, 30.4) for z in (145.8, 158.2)]
    for s in (-1, 1):
        a, b = sorted((s*32.1, s*47.9)); o = sec('end', [(0, 128), (8, 128), (16, 136), (16, 160), (0, 160)], a, b, 'frame'); cut(o, pocket(12, 132, a+.7, b-.7, 6.2, .9)); P.append(o); P += [bevel(plate('badge', rect(a+4, 141, b-4, 149, 1), 15.8, 16.35, 'dark', .2), .12, 2)]+[bolt((16.3, y, z), X, .35, .2, 'steel', 'socket') for y in (a+5.2, b-5.2) for z in (142.2, 147.8)]+[bolt((15.95, y, 157), X, .5, .34) for y in (a+2, b-2)]
    # threshold, flush with the floor
    P += [slab('sill', rect(.6, -47.8, 15.6, 47.8), -.6, .12, 'dark', .1, 1), slab('track', rect(.0, -52, .5, 52), -.6, -.1, 'steel', .02, 1)]+[slab('tread', rr(2.6+(k % 2)*6, -46+k*3, 7.4+(k % 2)*6, -45+k*3, .4, 2), .0, .3, 'steel', .08, 1) for k in range(31)]
    o = join('deldoor1frm', P); drop_faces(o, lambda c, m: c.x < .01 and m.x < -.9); return o
