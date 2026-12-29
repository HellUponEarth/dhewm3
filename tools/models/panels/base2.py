# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The base walls of the second batch: a rolling shutter and two machinery walls. Same conventions as base.py."""
from base import *
from walls import scale

# ---- rolling shutter: fourteen slats over a sunken sheet, every second one with a slot at each end
def gotcgate2():
    scale(4, 128); P = [ground(128, 128, 1.0)]; q = 512/14
    for k in range(-1, 15):
        y = 9.5+k*q; o = plate('slat', R(4, y, 508, y+19), -1.4, 0, 'paint', .4)
        if k % 2 == 0 and 0 <= k < 14:
            for x in (17, 473): hole(o, R(x, y+7, x+22, y+11.5), .7)
        P.append(o)
    P += [slab(R(x-5, -20, x+5, 532), -1.4, -.45, 'frame', w=0) for x in (0, 512)]
    return done('gotcgate2', P, 128, 128)

# ---- two louvred hatches above a pair of barred compartments (skpanel20), a picture 128 units wide and 64 high
def skpanel20():
    scale(4, 64); P = [ground(128, 64, 1.5)]
    P.append(slab(R(-20, -20, 532, 128), -1.8, -.35, 'frame', w=0))
    for x in (0, 256):
        rim = [(x+a, b) for a, b in ((8, 76), (8, 28), (13, 17), (24, 12), (232, 12), (243, 17), (248, 28), (248, 76), (232, 98), (24, 98))]
        o = plate('hatch', poly(*rim), -.6, .45, 'frame', .3); hole(o, poly(*[(x+a, b) for a, b in ((18, 78), (18, 30), (24, 26), (232, 26), (238, 30), (238, 78), (226, 92), (30, 92))]), 1.3, 'dark', .45, .1); P.append(bevel(o, .16))
        for k in range(5): P.append(slab(R(x+22, 30+k*12.4, x+234, 40+k*12.4), -1.1, -.05-.09*k, 'paint', .32, .12))
        P.append(slab(R(x+76, 116, x+180, 129, 2), -.5, .45, 'frame', .1, .14))
        # compartment: sheet with a fold, three bars in front of it
        P.append(slab(R(x+11, 141, x+245, 262), -1.8, -1.05, 'paint', w=0)); P.append(slab(R(x+11, 130, x+245, 140), -1.8, -.6, 'frame', .15, 0))
        for k, y in enumerate((174, 202, 230)): P.append(slab(R(x+8, y, x+248, y+14), -1.3, -.2, 'frame', .22, .1))
        if x == 0: P += [slab(R(188, y-3, 238, y+17, 2), -.6, .2, 'paint', .1, .14) for y in (174, 202)]
        else: P += [slab(R(272, y-2, 284, y+16, 1), -.6, .1, 'paint', .08, .1) for y in (174, 202, 230)]
    for x in (0, 256, 512):
        P.append(slab(R(x-8, 122, x+8, 270), -1.8, .1, 'frame', .1, .12)); P += bolts((x,), (134, 160, 188, 216, 244), .1, .55, .22)
    return done('skpanel20', P, 128, 64)

# ---- rusty lattice with pipes behind it (gotendo1)
def gotendo1():
    import kit
    scale(4, 128); P = [ground(128, 128, 3.4)]
    # the lattice: bars with a long sunken field, posts with two ribs between them
    for y in (0, 256, 512):
        P.append(slab(R(-20, y-30, 532, y+30), -3.8, -.05, 'frame', .35, 0))
    for x in (0, 256, 512):
        P += [slab(R(x+s*26-9, -20, x+s*26+9, 532), -3.8, 0, 'frame', .3, .12) for s in (-1, 1)]
        P += [cyl('rib', (-2.0, *p2(x+s*8, y+226)), Z, 1.6, 49.4, 8, 'dark') for s in (-1, 1) for y in (0, 256)]
    for x in (0, 256):
        for y in (0, 256, 512): P.append(slab(R(x+46, y-14, x+212, y+14, 6), -.3, .4, 'frame', .25, .16)); P.append(slab(R(x+56, y-7, x+202, y+7, 3), 0, .55, 'dark', w=0))
    # the pipes stay behind the lattice: their ends run into its bars
    pipe = lambda pts, r, x=-1.8, mat='paint', n=10: P.append(kit.hose('pipe', [(min(x, -r-.5), *p2(*q)) for q in pts], r, mat, n, 3))
    back = lambda x0, y0, x1, y1, f=-2.4, c=0, mat='paint', t=.2: P.append(slab(R(x0, y0, x1, y1, c), -3.8, f, mat, t, .14))
    # upper left: tank with a gauge strip, a thick pipe with a collar
    back(42, 38, 122, 190, -2.1, 4); back(86, 60, 104, 166, -1.6, 2, 'frame'); [back(88, y, 102, y+3, -1.35, 0, 'dark', 0) for y in range(72, 160, 11)]
    pipe([(168, 20), (168, 236)], 3.7, -2.2); P += [cyl('collar', (-4.4, *p2(168, y)), Z, 4.3, 2.2, 10, 'frame') for y in (92, 214)]
    pipe([(136, 20), (136, 236)], 1.2, -2.0, 'steel', 8); pipe([(206, 20), (206, 236)], 1.3, -2.1, 'dark', 8); back(190, 138, 222, 156, -.9, 2, 'frame'); [back(x, 200, x+18, 236, -1.5, 2, 'paint') for x in (44, 76, 108)]
    # upper right: valve box, pipe, louvred cabinet
    back(296, 34, 334, 76, -1.2, 3); pipe([(312, 70), (312, 236)], 2.6, -2.3); pipe([(354, 20), (354, 236)], 3.7, -2.0); P += [cyl('collar', (-4.4, *p2(354, y)), Z, 4.3, 2.4, 10, 'frame') for y in (200,)]
    pipe([(388, 20), (388, 236)], 1.4, -2.2, 'dark', 8)
    back(410, 34, 470, 226, -2.6, 0, 'dark'); back(414, 36, 460, 64, -1.3, 3); back(410, 158, 464, 184, -1.1, 3, 'frame'); back(414, 190, 460, 222, -1.3, 3); P += [slab(R(418+k*9, 70, 422+k*9, 154), -2.8, -1.7, 'paint', w=0) for k in range(5)]
    # lower left: the pipe turns through the field, with two conduits beside it
    pipe([(172, 280), (172, 310), (164, 332), (92, 404), (76, 424), (76, 494)], 4.0, -1.9); P += [cyl('collar', (-4.9, *p2(76, 460)), Z, 4.8, 3, 10, 'frame'), cyl('collar', (-4.8, *p2(172, 300)), Z, 4.7, 2, 10, 'frame')]
    pipe([(148, 280), (148, 298), (52, 394), (42, 404)], 1.2, -2.2, 'steel', 6); pipe([(206, 280), (206, 326), (112, 420), (104, 440), (104, 494)], 1.2, -2.2, 'dark', 6)
    P.append(slab(poly((40, 286), (126, 286), (40, 372)), -3.8, -2.7, 'paint', .15, .14)); P += bolts((52, 100), (300,), -2.7, .9, .35)+bolts((52,), (340,), -2.7, .9, .35)
    back(122, 440, 186, 480, -2.4, 3); P += [slab(R(192+k*9, 352, 196+k*9, 478), -3.8, -2.4, 'steel', w=0) for k in range(4)]; P.append(beam((146, 408), (174, 380), 6, -3.8, -2.0, 'steel', w2=.1))
    # lower right: the same the other way round, three canisters, a cover
    pipe([(356, 280), (356, 420), (364, 440), (420, 496)], 3.8, -1.9); P.append(cyl('collar', (-4.6, *p2(356, 340)), Z, 4.5, 2.4, 10, 'frame')); pipe([(312, 280), (312, 494)], 2.6, -2.4); P += [cyl('collar', (-3.3, *p2(312, y)), Z, 3.2, 3.4, 10, 'steel') for y in (356, 452)]
    pipe([(386, 400), (386, 414), (464, 492)], 1.2, -2.2, 'dark', 6); pipe([(398, 400), (398, 408), (470, 480)], 1.2, -2.2, 'steel', 6)
    P += [cyl('can', (-2.2, *p2(x, 352)), Z, r, h, 10, m, r*.92) for x, r, h, m in ((396, 1.9, 10, 'steel'), (424, 2.4, 13, 'paint'), (452, 1.9, 10, 'steel'))]; back(376, 356, 472, 366, -1.2, 0, 'frame'); back(414, 372, 468, 412, -1.7, 4); back(422, 380, 460, 404, -1.45, 3, 'dark', 0)
    return done('gotendo1', P, 128, 128)
