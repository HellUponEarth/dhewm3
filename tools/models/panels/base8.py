# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the eighth batch: a slotted trim beside a cable channel, corrugated sheet, Mars City's hangar post, slotted and
ribbed plates, a perforated strip, a riveted post and two outside walls. Drawn like base7.py, x to the right and y down."""
import math, random
from base import *
from base5 import fold, round_beam, capsule, lean
from base6 import frame, rivets
from walls import scale

# ---- plate with slanted slots beside a narrow channel of boxes (steslashtrim)
def steslashtrim():
    scale(1, 128); B = -2.8; P = [ground(32, 128, 2.6)]
    o = plate('plate', R(.3, -3, 15.7, 131), B, 0, 'paint', .35)
    for k in range(8): hole(o, capsule(8, 8+16*k, 4.4, 1.0, -math.pi/4), 1.6, 'dark', 0, .25)
    P.append(bevel(o, .25))
    P += [slab(R(x0, -3, x1, 131), B, -.5, 'frame', w=.25) for x0, x1 in ((16.1, 18.3), (29.7, 31.9))]
    P += [slab(R(x0, y0, x1, y1, .5), B, -.1, 'frame', .3, .25) for y0, y1 in ((1.4, 14.6), (64.6, 79.6), (104, 117)) for x0, x1 in ((16.1, 19.6), (28.4, 31.9))]
    for y0, y1, f in ((-3, 1.4, -1.6), (3, 21.4, -.9), (22.4, 27, -1.7), (28, 50.4, -1.2), (51.4, 57.6, -1.8), (58.6, 77.6, -.8), (78.6, 84, -1.8), (85, 105, -1.2), (106, 122.4, -.7), (123.4, 131, -1.6)): P.append(slab(R(20.6, y0, 27.4, y1, .6), B, f, 'frame', .4, .25))
    P += [slab(R(21.8, y, 26.2, y+4, .4), f-.1, f+.45, 'paint', .25, .2) for y, f in ((10, -.9), (30, -1.2), (44, -1.2), (66, -.8), (87, -1.2), (99, -1.2), (112, -.7))]
    P += [slab(R(18.6, y, 29.4, y+1.4), -2.4, -1.4, 'steel', .2, .16) for y in (24, 54, 81)]
    return done('steslashtrim', P, 32, 128)

# ---- corrugated sheet that a bolted strap holds (corrugated05)
def corrugated05():
    import kit
    scale(1, 128); P = []; n = 12
    ys = [-3+k*8/n for k in range(int(70*n/8)+1)]; f = lambda y: -1.35+1.25*math.cos(2*math.pi*(y-4)/8)
    # the wave runs through the origin with a period of 8, so copies side by side join
    r = [[(f(y), y, z) for y in ys]+[(-3.6, ys[-1], z), (-3.6, ys[0], z)] for z in (-3, 131)]; P.append(kit.loft('sheet', r, 'paint'))
    P += [slab(R(-3, 58.6, 67, 68.4), -3, .35, 'paint', w=.45)]+rivets([(x, 63.4) for x in (16, 48)], .35, 2.3, .3, 14, 'frame')+rivets([(x, 63.4) for x in (16, 48)], .65, 1.3, .7, 6)
    return done('corrugated05', P, 64, 128)

# ---- Mars City's hangar wall: two hatches, a leaning belt, vents near the floor (mchangar7)
def mchangar7():
    scale(1, 128); B = -4.4; P = [ground(128, 128, 4.2)]
    rail = lambda y0, y1, f: P.append(slab(R(-4, y0, 132, y1), B, f, 'paint', w=.35))
    rail(-4, 5.6, .1); rail(47.4, 51, .1); rail(92.6, 98.8, .1); rail(122.4, 132, .1)
    P += [slab(R(-4, 5.8, 132, 8.2), B, -1.9, 'frame', w=0), slab(R(-4, 45.6, 132, 47.2), B, -1.9, 'frame', w=0)]
    P += [slab(R(x, y, x+5.2, y+1.4, .2), -1.9, -.4, 'frame', .2, .16) for y in (6.4,) for x in (20, 32, 91, 103)]+[slab(R(x, y, x+6, y+1.4, .3), 0, .5, 'frame', .2, .16) for x in (6, 69.4) for y in (2.6, 48.6)]
    P += rivets([(x, y) for x in (16, 48, 80, 112) for y in (3, 49.2)], .1, .75, .3, 8); P += rivets([(x, y) for x in (16, 48, 64, 80, 112) for y in (94.4, 97)], .1, .6, .25, 6)
    for x0, x1, h in ((2, 50.6, 48.4), (77, 125.6, 79.6)):
        o = plate('hatch', R(x0, 8.8, x1, 45, .5), B, 0, 'paint', .5); hole(o, R(x0+2.2, 11, x1-2.2, 43, .5), .6, 'paint', 0, .5); P.append(bevel(o, .3))
        P += [slab(R(h-1.4, y, h+1.4, y+4.4, .4), -.7, .7, 'frame', .3, .25) for y in (10.4, 39.6)]
    P += rivets([(x, y) for x in (5.4, 9.2, 118.6, 122.4) for y in (12.4, 41.8)]+[(x, y) for x in (5.4, 122.4) for y in (16.4, 38)], -.6, 1, .45, 8)
    P += [slab(R(x0, 8.4, x1, 45.4), B, -1.3, 'frame', .3, .25) for x0, x1 in ((51.4, 54), (73.4, 76.2), (126.4, 129.6), (-1.6, 1.4))]
    P.append(slab(R(54.8, 8.8, 72.6, 45, .4), B, .1, 'paint', .7, .3)); P += rivets([(x, y) for x in (57.6, 69.8) for y in (11.6, 42.4)], .1, 1, .35, 8)
    # the belt leans back above a flat field, ribs stand on it
    P.append(fold(-4, 132, [(51.6, -.5), (53.4, -.6), (66, -2.6), (86, -2.6), (91, -.6), (92.2, -.5)], 'paint', B))
    for x in (0, 63.6, 128): P.append(slab(poly((x-1.6, 54.4), (x+1.6, 54.4), (x+3.4, 68), (x+3.4, 87), (x+1.8, 91), (x-1.8, 91), (x-3.4, 87), (x-3.4, 68)), -3.4, -.2, 'paint', .9, .3))
    for x0, x1 in ((4.6, 59), (68.4, 123.4)): P.append(slab(R(x0, 67.6, x1, 85, .5), -3, -2.0, 'paint', .4, .25)); P += rivets([(x0+a, y) for a in (3, 27, 51.6) for y in (70.2, 82.4)], -2.0, .8, .3, 6)
    P += [slab(R(x, 93.6, x+6.4, 97.8, .3), 0, .5, 'frame', .3, .2) for x in (5.6, 69.6)]
    # dark machinery under the belt
    P.append(fold(-4, 132, [(99.2, -1.2), (103, -2.8), (115, -3), (121.8, -1.2)], 'frame', B))
    P += [slab(poly((26, 103.6), (101, 103.6), (106, 107), (101, 114.6), (26, 114.6), (22, 107)), B, -1.0, 'frame', .4, .3), slab(poly((-26, 103.6), (6, 103.6), (10, 107), (6, 114.6), (-26, 114.6)), B, -1.0, 'frame', .4, .3), slab(poly((122, 103.6), (154, 103.6), (154, 114.6), (122, 114.6), (118, 107)), B, -1.0, 'frame', .4, .3)]
    for x0 in (36, 65): frame(P, x0, 104.2, x0+27, 114, 1, -1.4, -.4, 'frame', .2); P += [lean(x0+1.4, 105.6+2.5*k, x0+25.6, 107.4+2.5*k, -.9, -.4, 'frame', -1.4) for k in range(3)]
    P += [slab(R(x, y, x+3.6, y+1.2, .2), -1.1, -.5, 'frame', .2, .16) for x in (30, 94) for y in (104.4, 110.8)]+[slab(R(56, 118, 72, 121.6), -2.8, -.6, 'frame', .4, .25)]
    P += rivets([(x, 125) for x in (16, 48, 80, 112)], .1, .75, .3, 8)+[slab(R(x, 124.4, x+6, 125.8, .3), 0, .5, 'frame', .2, .16) for x in (6, 69.4)]
    return done('mchangar7', P, 128, 128)

# ---- perforated strip of three fields (sopanel2c)
def sopanel2c():
    scale(1, 16); B = -1.8; P = [ground(128, 16, 1.6)]; o = plate('strip', R(1.4, 1.8, 126.8, 14.4, .3), B, 0, 'paint', .3)
    c = [plate('h', R(x0+2*k-.78, 3.5+j-.29, x0+2*k+.78, 3.5+j+.29), -2.6, 1, 'dark') for x0 in (6.7, 50.2, 93.2) for j in range(9) for k in ([2*i for i in range(8)] if j % 2 == 0 else [2*i+1 for i in range(7)])]; P.append(cut(o, *c))
    P += [slab(R(2.2, 5.8, 3.8, 10.2, .2), -.1, .45, 'steel', .2, .16), slab(R(124.6, 5.8, 126, 10.2, .2), -.1, .45, 'steel', .2, .16)]; P += rivets([(x, y) for x in (42, 86) for y in (4, 12.4)], 0, .6, .25, 8)
    return done('sopanel2c', P, 128, 16)

# ---- old riveted post (asupport07d)
def asupport07d():
    scale(1, 128); B = -2.4; P = [slab(R(.5, -3, 31.5, 131), B, -.35, 'paint', w=.45)]
    P += [slab(R(x0, -3, x1, 131), -1, .1, 'paint', .25, .2) for x0, x1 in ((1.2, 5), (27, 30.8))]; P += rivets([(x, 2+4*k) for x in (3.1, 28.9) for k in range(32)], .1, .72, .38, 6)
    P.append(ground(32, 128, 2.2)); return done('asupport07d', P, 32, 128)

# ---- plates with level ribs (minwall3c, steribwall1) and with small slots (stewall6)
def grooved(name, ys, bots, seam=None, slots=()):
    scale(1, 128); B = -2.4; P = [ground(64, 128, 2.2)]
    for y0, y1 in (((.3, 127.7),) if seam is None else ((.3, seam-.35), (seam+.35, 127.7))):
        o = plate('plate', R(.3, y0, 63.7, y1, .3), B, 0, 'paint', .4)
        for r in slots: hole(o, R(*r, .3), 1.4, 'dark', 0, .15)
        P.append(bevel(o, .25))
    P += [slab(capsule(32, y, 54, 1.7, 0), -.3, .95, 'paint', .75, .3) for y in ys]   # pressed ribs, they stand out
    P += rivets(bots, 0, 1.05 if seam else .72, .35, 8); return done(name, P, 64, 128)
def minwall3c(): return grooved('minwall3c', [13.6+16*k for k in range(5)], [(x, y) for x in (6, 57.6) for y in (5.6, 90, 100.6, 123.6)], 95.6)
def steribwall1(): return grooved('steribwall1', [16+16*k for k in range(7)], [(x, 12+8*k) for x in (12, 51.8) for k in range(14)])
def stewall6(): return grooved('stewall6', [], [], None, [(x, y-.9, x+5.8, y+.9) for x in (4.2, 53.8) for y in (15.6, 47.6, 79.6, 111.6)])

# ---- three upright plates with deep joints (gotvertpanel1)
def gotvertpanel1():
    scale(1, 128); B = -3; P = [ground(64, 128, 2.8)]
    for x0, x1 in ((.6, 19), (45, 63.4)):
        o = plate('side', R(x0, -3, x1, 131), B, 0, 'paint', .7); [hole(o, R(x, y, x+2.4, y+1.1, .2), .8, 'dark') for x in (x0+1.8, x1-4) for y in (7.6, 63.6, 119.6)]; P.append(bevel(o, .25))
    o = plate('mid', R(23, -3, 41, 131), B, -.4, 'paint', .7); hole(o, R(28, 125.4, 36, 127, .3), .8, 'dark', -.4); P.append(bevel(o, .25))
    P.append(slab(poly((25.4, 80), (38.6, 80), (39.8, 82), (39.8, 107), (38.6, 109.6), (25.4, 109.6), (24.2, 107), (24.2, 82)), -.6, .1, 'paint', .4, .25)); return done('gotvertpanel1', P, 64, 128)

# ---- outside wall: old plates of many sizes over a ribbed foot (a_redskybuilding2)
def redsky2():
    scale(.5, 256); P = [ground(128, 256, 2.6), slab(R(-3, -3, 67, 1.4), -4, .9, 'frame', w=.4)]; rnd = random.Random(8)
    # a row of plates starts and ends at the picture's edge, so copies join
    y = 2.0
    while y < 91:
        h = min(rnd.choice((4.5, 6, 7.5, 9, 12)), 91.4-y); h = 91.4-y if 91.4-y-h < 3 else h; x = 0.0
        while x < 64:
            w = rnd.choice((5, 8, 11, 14, 18)); w = 64-x if 64-x-w < 4 else w; f = rnd.choice((-1.5, -1.0, -.7, -.3, 0, .3))
            P.append(slab(R(x+.1, y+.1, x+w-.1, y+h-.1), -4, f, 'paint', .15, .3))
            if w > 10 and h > 7: P += rivets([(x+a, y+b) for a in (1.2, w-1.2) for b in (1.2, h-1.2)], f, .8, .4, 6)
            if rnd.random() < .16 and w > 7 and h > 5: P.append(slab(R(x+w*.25, y+h*.25, x+w*.75, y+h*.7), f-.1, f+.8, 'frame', .3, .3))
            x += w
        y += h
    P.append(fold(-3, 67, [(91.6, .2), (93, 1.4), (98, 1.2), (99.4, .2), (121, 0), (122.4, -1), (131, -1)], 'frame', -4))
    for k in range(10): x = 3.2+6.4*k; P.append(slab(R(x-1.6, 92.4, x+1.6, 121.6), -1, 1.9, 'frame', .5, .35)); P += rivets([(x, y) for y in (94.6, 119)], 1.9, 1.0, .4, 6)
    P += rivets([(6.4*k, 109) for k in range(1, 10)], 0, 1, .5, 6); return done('redsky2', P, 128, 256)

# ---- outside wall of four sunken plates under clamps (outfactory_new8)
def outfactory_new8():
    scale(1, 64); B = -4.4; P = [ground(256, 64, 4.2), slab(R(-4, -4, 260, 3), B, -.3, 'frame', w=.3), slab(R(-4, 59.4, 260, 68), B, -.3, 'frame', w=.3)]
    P += [slab(R(-4, 3.4, 260, 9), B, 0, 'paint', w=.4), slab(R(-4, 54.8, 260, 59), B, 0, 'paint', w=.4)]+[slab(R(x-2, 9.2, x+2, 54.6), B, -.2, 'paint', .3, .3) for x in (0, 64, 128, 192, 256)]
    for k in range(4):
        x = 64*k; o = plate('field', R(x+2.6, 9.6, x+61.4, 54.2, 1), B, -2.3, 'paint', .5); hole(o, R(x+8, 29.6, x+56, 34.4), .9, 'dark', -2.3, .5); P.append(bevel(o, .3))
        P += [slab(R(x+3.4, y0, x+60.6, y1, 1.6), -2.6, -1.6, 'paint', .8, .3) for y0, y1 in ((10.6, 28.6), (35.4, 53.2))]; P += rivets([(x+a, y) for a in (9.6, 54.4) for y in (14, 27-.6, 37, 49.4)], -1.6, 1, .45, 8)
        P += [slab(R(x+28, y0, x+36, y1, .6), -2.4, 1.0, 'steel', .4, .35) for y0, y1 in ((5, 14.6), (49, 58.6))]; P += rivets([(x+32, y) for y in (7.4, 56.2)], 1.0, 1.1, .4, 8, 'frame')
    o = plate('box', R(160.6, 22, 179, 48.6, .4), -2.4, -.5, 'frame', .4); hole(o, R(161.6, 23.4, 166, 43, .4), 1.6, 'dark', -.5, .2); P.append(bevel(o, .3)); P.append(slab(R(167.4, 23.4, 177.8, 47.2, .4), -.6, -.1, 'frame', .25, .2)); P += rivets([(x, y) for x in (169, 176.2) for y in (25.2, 45.4)], -.1, .6, .25, 6)
    return done('outfactory_new8', P, 256, 64)
