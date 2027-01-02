# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The base walls and ceilings that cover most of the game, first batch. Same conventions as walls.py.

They repeat by the hundred, so they are built from plates on a sunken ground instead of many small parts: 200 to 5,000
triangles each. A plate that goes over the picture's edge is cut there and continues in the next copy."""
from kit import *
from walls import *
from walls import scale

# ---- cheaper versions of the parts, because there are thousands of these walls in a level
import kit
def bevel(o, w=.2, seg=1, angle=28): return kit.bevel(o, w, 1, angle, 'MITER_SHARP')
def bounds(r): return min(p[0] for p in r), min(p[1] for p in r), max(p[0] for p in r), max(p[1] for p in r)
def slab(r, x0, x1, mat='paint', taper=0.0, w=.16):
    """small ones get one sloped side for each edge, only large ones have rounded edges"""
    a = bounds(r); small = max(a[2]-a[0], a[3]-a[1]) < 18
    if small and len(r) == 8: r = rect(*a)
    return plate('slab', r, x0, x1, mat, taper+w) if small else bevel(plate('slab', r, x0, x1, mat, taper), w) if w else plate('slab', r, x0, x1, mat, taper)
def rounded(x0, y0, x1, y1, c, n=4):
    """rectangle with round corners"""
    return [p2(cx+c*math.cos(a+k*math.pi/2/n), cy+c*math.sin(a+k*math.pi/2/n)) for cx, cy, a in ((x1-c, y1-c, 0), (x0+c, y1-c, math.pi/2), (x0+c, y0+c, math.pi), (x1-c, y0+c, math.pi*1.5)) for k in range(n+1)]
def small(r): a = bounds(r); return rect(*a) if len(r) == 8 and min(a[2]-a[0], a[3]-a[1]) < 8 else r
def bolts(xs, ys, x=0.0, r=.42, h=.18): return [cyl('bolt', (x-.02, *p2(a, b)), X, r, h, 6, 'steel', r*.8) for a in xs for b in ys]
def beam(a, b, w, x0, x1, mat='paint', w2=.16):
    a, b = Vector(p2(*a)), Vector(p2(*b)); d = (b-a).normalized()*w/2/walls_S(); n = Vector((-d.y, d.x)); return plate('beam', [tuple(a-n), tuple(b-n), tuple(b+n), tuple(a+n)], x0, x1, mat, w2)

def ground(w, h, d, mat='dark'): return plate('ground', rect(-3, -3, w+3, h+3), BACK, -d, mat)
def pl(pts, x=0.0, d=1.2, mat='paint', w=.2, taper=.0):
    """plate standing on a ground d deep, its face at x"""
    o = plate('pl', poly(*pts), -d-.3, x, mat, taper); return bevel(o, w, 1) if w else o
def box(x0, y0, x1, y1, c=0): return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)] if not c else [(x0+c, y0), (x1-c, y0), (x1, y0+c), (x1, y1-c), (x1-c, y1), (x0+c, y1), (x0, y1-c), (x0, y0+c)]
def pocket(pts, d, *holes, mat='dark', x=0.0, back=1.2, w=.2, taper=.0, body='paint'):
    """plate with openings cut into it before its edges are rounded"""
    o = plate('pl', poly(*pts), -back-.3, x, body, 0 if x > -.9 or holes else .3)
    for h in holes: hole(o, poly(*h) if isinstance(h, list) else small(R(*h)), d, mat, x, taper)
    return bevel(o, w, 1) if x > -.9 or holes else o   # deep plain parts lie in the shade
def profile(pts, w, h, mat='paint', back=-4.0):
    """outline (drawing x, depth) pulled along the picture's height"""
    ring = [(d, p/walls_S(), 0) for p, d in pts]; a = [(back, ring[0][1], 0)]+ring+[(back, ring[-1][1], 0)]
    return loft('profile', [[(x, y, z) for x, y, _ in a] for z in (-3, h+3)], mat)
def walls_S():
    import walls; return walls.S

# ---- the large machinery wall (lfwall5), a picture 256 units wide
def lfwall5():
    scale(4, 256); P = [ground(256, 256, 1.5)]; b = 1.5; W = .3; D = -.15
    q = lambda pts, *holes, x=0.0, d=1.0, **k: P.append(pocket(pts, d, *holes, x=x, back=b, w=W, **k))
    # upper left: hull plate with a slanted rail
    q([(232, 98), (642, 98), (642, 218), (422, 218), (366, 268), (366, 316), (350, 316), (350, 350), (48, 350), (48, 280)], (288, 324, 336, 340, 2), (590, 108, 632, 120, 2), [(66, 282), (232, 118), (256, 118), (256, 128), (80, 302), (66, 302)], d=.7)
    P.append(beam((84, 280), (238, 128), 10, -1, .35, 'steel', w2=.2)); P += [slab(R(228, 326, 280, 340, 2), -.3, .3, 'frame', w=.1)]
    q([(654, 98), (948, 98), (948, 148), (782, 148), (714, 212), (654, 212)], (662, 104, 684, 116, 2), (746, 124, 774, 142, 2)); q([(960, 98), (1064, 98), (1064, 162), (960, 162)])
    q([(-40, -60), (430, -60), (430, 74), (234, 74), (100, 198), (-40, 62)], [(54, 100), (106, 46), (190, 36), (170, 72), (104, 134), (82, 134)], d=1.1)
    q([(442, -60), (576, -60), (576, 66), (564, 76), (442, 76)], x=-.35); q([(588, -60), (760, -60), (760, 82), (612, 82), (588, 62)], (706, 56, 752, 68, 2))
    q([(772, -60), (1064, -60), (1064, 56), (1036, 84), (772, 84)], [(900, 40), (920, 16), (1000, 16), (1000, 26), (978, 50), (906, 50)], d=.6)
    q([(-40, 82), (90, 208), (40, 258), (40, 336), (-40, 336)], (8, 322, 30, 334, 1))
    # hexagon in the middle
    q([(424, 230), (700, 230), (700, 264), (650, 322), (378, 322), (378, 272)], [(470, 246), (690, 246), (690, 262), (640, 314), (422, 314)], x=D, d=.5, mat='frame')
    P.append(slab(poly((484, 252), (682, 252), (682, 260), (636, 308), (436, 308)), -1, .1, 'paint', w=.25)); P += [slab(R(x, 257, x+46, 263, 1), 0, .35, 'dark', w=0) for x in (512, 626)]; P.append(beam((430, 278), (464, 250), 9, -1, .2, 'steel', w2=.15))
    # upper right: funnel with a box
    q([(728, 212), (788, 160), (1064, 172), (1064, 322), (662, 322), (710, 266), (710, 232)], [(784, 248), (902, 248), (928, 276), (928, 314), (758, 314), (758, 276)], [(900, 196), (924, 196), (924, 238), (900, 238)], [(744, 222), (790, 172), (802, 172), (802, 186), (752, 234), (744, 234)], d=1.3, taper=.5)
    P += [slab(R(806, 282, 888, 312, 7), -1.8, -.1, 'paint', .2, .2), slab(R(834, 292, 862, 304, 2), -.3, .15, 'dark', w=0), slab(R(956, 306, 984, 322, 4), -.5, .4, 'steel', .1, .12)]
    # the light diagonal bar, the dark one beside it, the field to its right
    P.append(beam((394, 336), (668, 600), 40, -1.6, .45, 'steel', w2=.3)); q([(446, 334), (738, 334), (738, 424), (712, 424), (672, 466), (672, 552)], [(604, 444), (626, 420), (654, 420), (674, 442), (646, 474)], [(516, 342), (532, 342), (564, 372), (550, 376)], d=.8, mat='dark')
    q([(300, 372), (376, 372), (584, 574), (584, 664), (574, 664)], [(364, 380), (372, 376), (426, 430), (418, 436)], [(502, 528), (510, 524), (578, 590), (574, 600)], x=-.4, d=.6)
    q([(752, 334), (1064, 334), (1064, 424), (752, 424)], (774, 360, 786, 408, 2), (888, 406, 906, 416, 1), d=.6); P.append(slab(R(794, 346, 838, 414, 5), -.4, .3, 'paint', .1, .18))
    q([(718, 436), (1064, 436), (1064, 606), (702, 606), (684, 588), (684, 472)], [(700, 566), (700, 544), (764, 480), (838, 480), (838, 556), (826, 568)], (862, 496, 932, 540, 4), d=.9, mat='frame')
    P += [slab(poly((716, 556), (716, 548), (770, 494), (826, 494), (826, 548), (818, 556)), -1.4, -.45, 'dark', w=.15), slab(R(870, 504, 924, 532, 3), -1.4, -.3, 'paint', .1, .15), slab(R(846, 492, 856, 566, 2), -.3, .35, 'steel', w=.1)]
    # left middle: box with the danger cover, plate with louvres
    q([(-40, 376), (204, 376), (204, 588), (100, 588), (76, 612), (-40, 612)], (108, 430, 192, 576, 6), (76, 444, 90, 466, 2), (76, 540, 90, 562, 2), d=.8, mat='frame')
    P += [slab(R(116, 438, 184, 568, 5), -1.2, .1, 'paint', .15, .2), slab(R(122, 448, 174, 462, 2), 0, .26, 'dark', w=0), slab(poly((130, 478), (168, 478), (149, 504)), 0, .26, 'dark', w=0), slab(R(54, 386, 180, 412, 6), -.3, .35, 'frame', .15, .18)]
    q([(216, 376), (282, 376), (434, 528), (434, 722), (346, 722), (346, 696), (216, 572)], (228, 424, 262, 512, 7), (326, 574, 390, 636, 5), d=.9); P += [slab(R(234, 432, 256, 504, 5), -1.4, -.2, 'frame', .1, .15)]
    P += [slab(R(330, y, 386, y+9, 1), -1.2, -.1, 'steel', w=.1) for y in (580, 595, 610, 625)]; P.append(slab(R(314, 644, 404, 684, 9), -.3, .5, 'frame', .25, .2))
    q([(448, 548), (560, 662), (448, 662)], (458, 586, 466, 602, 1), (458, 636, 466, 652, 1), d=.6, x=.15); q([(442, 676), (576, 676), (576, 1100), (442, 1100)], (464, 672+8, 552, 694, 2), d=.7)
    # lower left: tank cover with its bolts, pipes and small plates
    q([(98, 636), (234, 636), (330, 730), (330, 898), (98, 898)], (312, 716, 326, 890, 2), d=.45, mat='frame'); P += [cyl('b', (-.5, *p2(319, y)), X, .9, .45, 6, 'steel', .75) for y in range(732, 890, 31)]
    P += [slab(R(114, 700, 296, 884, 8), -.3, .26, 'paint', .1, .15), slab(R(272, 868, 298, 890, 2), .2, .5, 'dark', w=0), slab(R(96, 594, 170, 628, 4), -1.6, .2, 'frame', .15, .2)]+[slab(R(x, 594, x+10, 630, 2), -1.6, .1, 'steel', w=.12) for x in (178, 194)]
    P += [vp(x, 5, 612, 820, -.6, 'steel', 8) for x in (68, 81)]; q([(-40, 624), (58, 624), (58, 818), (-40, 818)], (-20, 724, 40, 746, 3), d=.7); P.append(slab(R(20, 728, 38, 742, 2), -.8, .15, 'steel', w=.1))
    q([(346, 736), (430, 736), (430, 898), (346, 898)], (364, 860, 420, 882, 2), (358, 748, 368, 758, 1), (412, 748, 422, 758, 1), d=.7); q([(-40, 830), (76, 830), (76, 912), (430, 912), (430, 1100), (-40, 1100)], (78, 930, 158, 942, 2), (340, 930, 420, 942, 2), d=.7)
    # lower right: two covers, stepped moulding
    q([(602, 622), (812, 622), (812, 768), (602, 768)], (612, 642, 672, 752, 4), (690, 642, 720, 656, 2), (690, 738, 720, 752, 2), d=.7, mat='frame'); P.append(slab(R(620, 650, 664, 744, 3), -1, .05, 'paint', .1, .18))
    q([(824, 622), (1064, 622), (1064, 758), (896, 758), (824, 830)], (944, 720, 1006, 740, 3), d=.6); P += [cyl('b', (-.05, *p2(*c)), X, 1.6, .5, 10, 'steel', 1.3) for c in ((874, 644), (832, 692))]
    q([(602, 780), (812, 780), (812, 846), (756, 902), (602, 902)], [(764, 800), (806, 800), (806, 822), (796, 830)], (620, 794, 656, 804, 2), x=.1, d=.9)
    band = lambda o, i: [(602, 914+o), (764+o*.4, 914+o), (908+o*.4, 770+o), (1064, 770+o), (1064, 770+i), (908+i*.4, 770+i), (764+i*.4, 914+i), (602, 914+i)]
    for o, i, x in ((0, 14, -.3), (17, 30, -.55), (33, 48, -.8)): P.append(pl(band(o, i), x, b, 'frame', .2))
    q([(602, 974), (760, 974), (760, 1100), (588, 1100), (588, 988)]); q([(772, 974), (796, 974), (936, 832), (1064, 832), (1064, 1100), (772, 1100)], [(858, 1040), (930, 962), (1010, 962), (1010, 974), (936, 1050), (858, 1050)], d=.5)
    P += bolts((250, 624), (112, 206), 0, .7, .3); P += bolts((464, 566), (720, 960), 0, .7, .3); P += bolts((980,), (190, 590, 640), 0, .7, .3); P += bolts((110, 316), (650+240,), 0, .6, .3)
    return done('lfwall5', P, 256, 256, rays=120)

# ---- trim with a dark cable channel and two rolled mouldings (gotsilvercol1)
def gotsilvercol1():
    scale(4, 128); P = [ground(64, 128, 2.6)]
    for x in (0, 94):
        P.append(pocket(box(x-(20 if not x else 0), -40, x+30, 552), .8, (x+4, 12, x+26, 30, 2), (x+7, 404, x+23, 490, 2), back=2.6, w=.16)); P += [slab(R(x+2, 33, x+28, 45, 2), -.3, .35, 'steel', .1, .1), slab(R(x+10, 446, x+20, 486, 1), -1.2, -.2, 'steel', w=.1)]
    P.append(slab(R(48, -40, 78, 552), -3, -1.5, 'frame', w=.16)); P += [slab(R(52, y0, 74, y1, 4), -1.7, -.75, 'frame', .25, .16) for y0, y1 in ((52, 92), (112, 214), (322, 424), (446, 500))]
    P += [slab(R(56, y0, 70, y1, 1), -.9, -.5, 'steel', w=.08) for y0, y1 in ((122, 134), (190, 204), (330, 346), (398, 412), (480, 494))]
    P += [slab(poly((s, 78), (t, 88), (t, 248), (s, 258)), -3, -.5, 'dark', w=.14) for s, t in ((32, 41), (92, 84))]+[slab(poly((s, 326), (t, 336), (t, 402), (s, 412)), -3, -.5, 'dark', w=.14) for s, t in ((32, 41), (92, 84))]
    P += [slab(R(30, y, 94, y+7), -3, -1.0, 'steel', w=.12) for y in (26, 274, 432)]
    f = profile([(126, -2.6), (126, -.15), (127.5, 0), (156, 0), (172, -.3), (184, -.85), (187, -1.1), (190, -1.1), (191, -.1), (192.5, 0), (222, 0), (238, -.3), (249, -.85), (252, -1.1), (254, -.1), (256, 0), (268, 0)], 64, 128)
    for y in (64, 192, 320, 448): hole(f, R(207, y-8, 218, y+7, 1), .8)
    P.append(f); return done('gotsilvercol1', P, 64, 128)

# ---- rusty hull plates with a hatch (enwall19)
def enwall19():
    scale(4, 128); P = [ground(128, 128, .7)]; b = .7
    P.append(pocket([(-20, 4), (462, 4), (462, 126), (324, 126), (257, 194), (257, 196), (-20, 196)], .6, back=b)); P.append(pocket(box(-20, 201, 255, 252), .7, [(100, 190), (158, 190), (158, 207), (153, 210), (105, 210), (100, 207)], back=b, x=-.12))
    P.append(pocket(box(-20, 257, 255, 507), .6, back=b)); P.append(pocket([(326, 131), (462, 131), (462, 320), (452, 328), (452, 436), (462, 444), (462, 507), (260, 507), (260, 197)], 1.6, (273, 338, 291, 422, 2), (307, 452, 398, 478, 3), back=b, mat='frame'))
    P += [slab(R(6, 214, 12, 242, 1), -.4, .3, 'steel', w=.1), slab(R(243, 214, 249, 242, 1), -.4, .3, 'steel', w=.1)]
    P += [slab(R(277, 344, 287, 372, 1), -1.8, -.5, 'steel', w=.1), slab(R(277, 382, 287, 416, 1), -1.8, -.9, 'dark', w=.1), slab(R(312, 457, 354, 473, 2), -1.8, -.3, 'paint', w=.12), slab(R(362, 458, 393, 472, 2), -1.8, -.55, 'steel', w=.12), slab(R(366, 461, 376, 469, 1), -.7, .1, 'dark', w=.08)]
    for y0, y1 in ((4, 124), (180, 460)): P.append(pocket(box(467, y0, 532, y1), .5, back=b, x=-.1, body='frame'))
    for y, s in ((130, 1), (464, -1)):
        P.append(slab(R(468, y, 507, y+44, 4), -1, .3, 'frame', .12, .18)); P.append(cyl('cam', (.2, *p2(487, y+22)), X, 3.4, .3, 16, 'steel', 3.1)); P.append(beam((479, y+22+8*s), (495, y+22-8*s), 6, .3, .75, 'steel', w2=.1))
    for c in ((24, 26), (238, 26), (24, 180), (238, 180), (24, 280), (238, 280), (24, 488), (238, 488), (424, 26), (424, 110), (284, 488), (434, 488), (434, 150)): P.append(cyl('stud', (-.05, *p2(*c)), X, 1.15, .42, 10, 'steel', .85))
    P += bolts((487,), (24, 106, 200, 440), -.1, .8, .3); return done('enwall19', P, 128, 128)

# ---- plated wall, two broad sheets or four narrow ones (lfwall13)
def sheet(y0, y1, lean, *holes, d=1.1, b=1.3):
    """sheet with a leaning upper lip"""
    o = loft('sheet', [[(x, p/4, 128-y/4) for x, y in ((-b-.3, y0), (-.7, y0), (0, y0+lean), (0, y1-3), (-.35, y1), (-b-.3, y1))] for p in (3, 509)], 'paint')
    for h in holes: hole(o, small(R(*h)), d)
    return bevel(o, .18, 1, 20)
def rim(b): return [slab(R(-20, -20, 1.5, 532), -b-1, 0, 'frame', w=0), slab(R(510.5, -20, 532, 532), -b-1, 0, 'frame', w=0)]
def grips(xs, y, h=30): return [slab(R(x+3, y+3, x+9, y+h*.45, 1), -1.4, -.25, 'steel', w=.08) for x in xs]
def lfwall13g():
    scale(4, 128); P = [ground(128, 128, 1.3)]+rim(1.3); a = [(x, y, x+9, y+44, 2) for x in (12, 491) for y in (28, 188)]
    P.append(sheet(3, 246, 20, *a)); P.append(sheet(262, 508, 30, (120, 284, 136, 318, 2), (376, 284, 392, 318, 2), (14, 476, 50, 492, 2), (462, 476, 498, 492, 2))); P.append(slab(R(3, 248, 509, 259), -2, -.6, 'steel', w=.15))
    P += [slab(R(x, 250, x+60, 257, 1), -.8, -.35, 'frame', w=.1) for x in (40, 226, 412)]; P += grips((121, 377), 286); P += [slab(R(x+2, 479, x+34, 485, 1), -1.4, -.5, 'steel', w=.1) for x in (14, 462)]
    P += bolts((40, 184, 328, 472), (36, 232, 306, 496), 0, .75, .3); P += bolts((256,), (60, 110, 160, 210, 340, 390, 440, 490), 0, .6, .26); return done('lfwall13g', P, 128, 128)
def lfwall13f():
    scale(4, 128); P = [ground(128, 128, 1.3)]+rim(1.3)
    P.append(sheet(3, 122, 18, (14, 30, 23, 74, 2), (489, 30, 498, 74, 2))); P.append(sheet(134, 252, 26, (120, 156, 135, 190, 2), (376, 156, 391, 190, 2), (14, 228, 46, 242, 2), (466, 228, 498, 242, 2))); P.append(sheet(262, 380, 12)); P.append(sheet(390, 508, 12))
    for y in (125, 254, 383): P.append(slab(R(3, y, 509, y+6), -2, -.6, 'steel', w=.15))
    P += grips((120, 376), 158); P += [slab(R(x+2, 230, x+30, 235, 1), -1.4, -.5, 'steel', w=.1) for x in (14, 466)]
    for y in (34, 172, 292, 420): P += bolts((116, 206, 256, 306, 396), (y, y+58), 0, .65, .28)
    return done('lfwall13f', P, 128, 128)

# ---- tall trim with channels and a slotted flange (lfwall2)
def lfwall2():
    scale(4, 128); P = []
    f = profile([(-12, 0), (6, 0), (7, -.15), (8, -1.8), (45, -1.8), (46, -.15), (47, 0), (52, -.5), (60, -.5), (61, 0), (90, 0), (91, -1.2), (99, -1.2), (100, 0), (128, 0), (129, -.6), (142, -.6), (143, -1.0), (149, -1.0), (156, -.8), (204, 0), (210, .15), (244, .15), (245, 0), (268, 0)], 64, 128)
    for y in (0, 128, 256, 384, 512): hole(f, R(168, y-9, 188, y+9, 1), 2.2)
    for y in (0, 256, 512): hole(f, R(247, y-12, 265, y+12, 1), 1.6)
    for y in (128, 384):
        for x in (71, 115): hole(f, R(x, y-14, x+7, y+14, 1), 1.4)
    P.append(f)
    for y in range(32, 512, 64): P += [slab(R(x0, y-13, x0+7, y+13, 1), -2, -.5, 'frame', .1, .1) for x0 in (7, 39)]
    P += [slab(R(20, -20, 33, 532), -2, -1.3, 'steel', w=.2)]; P += [slab(R(17, y-6, 36, y+6, 1), -2, -.95, 'steel', w=.12) for y in (64, 192, 320, 448)]
    P += [slab(R(90, y-7, 100, y+7), -1.4, .2, 'steel', w=.1) for y in (0, 256, 512)]; P += bolts((228,), range(32, 512, 64), .15, .75, .3); return done('lfwall2', P, 64, 128)

# ---- painted steel with a pressed field and a label plate (mcity1)
def mcity1():
    scale(4, 128); P = [ground(128, 128, .8)]; b = .8
    P.append(pocket(box(-20, 9, 361, 243), .7, (20, 16, 345, 176, 3), back=b, mat='paint', taper=.55)); P.append(slab(R(272, 182, 344, 238, 4), -.4, .3, 'paint', .2, .15)); P.append(slab(R(277, 187, 287, 233, 1), .2, .5, 'dark', w=0))
    P.append(pocket(box(366, 9, 430, 84), .7, (374, 68, 422, 75, 1), back=b, x=-.1)); P.append(pocket(box(366, 102, 430, 243), .7, (374, 108, 422, 115, 1), back=b, x=-.1)); P.append(slab(R(366, 87, 430, 99), -1.4, -.35, 'steel', w=.12)); P.append(slab(R(388, 85, 406, 101, 2), -.6, .1, 'frame', w=.1))
    P.append(pocket(box(435, 9, 532, 243), .7, back=b)); P.append(pocket(box(-20, 249, 132, 532), .7, back=b)); P.append(pocket(box(137, 249, 532, 532), .9, (149, 264, 203, 272, 1), (149, 492, 203, 500, 1), back=b)); P.append(pocket(box(-20, -20, 532, 5), .5, back=b, x=-.1))
    P += bolts((14, 122, 446, 498), (260, 500), 0, .7, .28); P += bolts((446, 500), (22, 232), 0, .7, .28); P += bolts((372, 424), (18, 234), -.1, .5, .25); P += bolts((252, 350), (260, 500), 0, .7, .28)
    return done('mcity1', P, 128, 128)

# ---- plant wall, packed with housings (enwall12)
def enwall12():
    scale(4, 128); P = [ground(128, 128, 3.0)]; b = 3.0
    q = lambda pts, *holes, x=0.0, d=.9, w=.3, **k: P.append(pocket(pts, d, *holes, x=x, back=b, w=w, **k))
    q(box(-20, -20, 532, 12), (40, 3, 52, 9), (460, 3, 472, 9), body='frame'); q(box(-20, 498, 532, 532), (40, 501, 52, 507), (460, 501, 472, 507), body='frame')
    # left: stack of coolers between rails
    q(box(-20, 18, 104, 66, 4), (28, 30, 80, 48, 3), (27, 51, 35, 57), (76, 51, 84, 57), x=-.2); q(box(-20, 72, 14, 344), (3, 84, 9, 92), x=-.4, body='frame'); q(box(92, 72, 107, 344), (97, 84, 103, 92), (97, 330, 103, 338), x=0, body='frame')
    P += [slab(R(18, y, 89, y+29, 6), -4, -.5, 'paint', .5, .35) for y in (76, 109, 142, 175, 210)]; P += [slab(R(x, y+20, x+9, y+24), -.8, -.2, 'dark', w=0) for y in (76, 109, 142, 175) for x in (30, 68)]
    q(box(18, 246, 89, 312, 4), (20, 276, 44, 302, 3), (62, 276, 86, 302, 3), x=-.9, d=.8, mat='frame'); q([(40, 334), (76, 334), (90, 360), (90, 376), (24, 376), (24, 360)], (48, 342, 64, 354, 2), x=-.6); q(box(-20, 350, 18, 494, 3), x=-1.0); q(box(22, 438, 90, 470, 2), x=-.8, body='frame'); q(box(22, 474, 116, 492, 2), x=-1.4)
    P.append(tube([(84, 386), (34, 386), (34, 450)], 9, -1.0, 'steel', 9, 26, 3)); P.append(tube([(84, 408), (54, 408), (54, 438)], 5, -1.4, 'frame', 7, 14, 2)); q(box(94, 350, 107, 494, 2), x=-1.6, body='frame')
    # middle: hull pieces, a pipe round them
    P.append(tube([(116, 146), (116, 224), (212, 224)], 8, -1.7, 'steel', 9, 30, 3)); P.append(cyl('ring', (-1.7, *p2(116, 192)), Z, 2.7, 3.4, 12, 'frame'))
    q([(158, 22), (246, 22), (252, 28), (252, 122), (208, 208), (202, 212), (134, 212), (128, 206), (128, 146), (184, 146), (184, 94), (140, 94), (140, 76), (150, 76), (150, 30)], (184, 40, 192, 62, 1), x=0, w=.45); P += [slab(R(228, 120, 236, 127, 2), -.3, .3, 'steel', w=0), slab(R(194, 184, 202, 191, 2), -.3, .3, 'steel', w=0)]
    P += [hp(y, 7.5, 110, 182, -1.4, 'steel', 10) for y in (102, 119, 136)]; P.append(slab(R(152, 92, 160, 144), -2, .05, 'frame', w=.15))
    q(box(258, 34, 350, 100, 3), (316, 54, 360, 88, 4), (266, 44, 278, 52, 1), (266, 82, 278, 90, 1), x=-1.0, d=.6, mat='frame'); P += [slab(R(258, y, 350, y+8, 1), -3.4, -1.2, 'frame', w=.2) for y in (103, 114)]
    q([(258, 126), (362, 126), (366, 130), (366, 158), (354, 166), (354, 220), (346, 226), (226, 226), (218, 218), (218, 200)], [(294, 210), (318, 172), (336, 172), (336, 210)], x=0, d=.7, w=.45, mat='frame', taper=.3); P.append(beam((300, 204), (322, 178), 8, -1, .1, 'steel', w2=.15)); P += [slab(R(263, 137, 271, 144, 2), -.3, .3, 'steel', w=0), slab(R(292, 182, 300, 189, 2), -.3, .3, 'steel', w=0)]
    q([(356, 20), (402, 20), (408, 26), (408, 66), (420, 82), (420, 154), (390, 154), (356, 104)], (388, 32, 396, 37), (396, 138, 404, 143), x=.1, w=.45); q([(414, 20), (492, 20), (492, 68), (468, 70), (454, 80), (426, 80), (414, 64)], (420, 32, 428, 37), (430, 66, 436, 74), x=-.2, w=.4); q([(426, 88), (458, 88), (470, 78), (492, 76), (492, 154), (426, 154)], (432, 94, 438, 102), (430, 138, 438, 143), x=-.2, w=.4)
    q(box(118, 234, 196, 360, 5), (170, 248, 188, 255, 1), (170, 335, 188, 342, 1), x=-.7, w=.35); q(box(201, 234, 214, 362, 2), x=-1.6, body='frame'); P.append(vp(107, 3, 270, 340, -1.6, 'steel', 8))
    q([(222, 234), (258, 234), (264, 230), (322, 230), (338, 250), (362, 250), (362, 346), (344, 350), (344, 296), (266, 296), (266, 350), (248, 350), (248, 264), (222, 260)], (240, 244, 252, 253, 2), (296, 272, 316, 277, 1), x=0, w=.4); q(box(220, 266, 244, 354, 2), x=-1.8, body='frame')
    P += [vp(x, 6, 298, 346, -1.0, 'steel', 8) for x in (275, 289, 303, 317, 333)]; P.append(slab(R(262, 314, 346, 322), -2, -.1, 'frame', w=.15))
    q(box(110, 366, 126, 394, 2), (114, 376, 122, 384), x=-.7); P += [slab(R(x, 364, x+6, 396, 1), -4, -1.2, 'steel', w=.2) for x in range(131, 204, 11)]; q(box(210, 366, 258, 394, 3), x=-1.3, body='frame'); q(box(264, 356, 294, 392, 3), x=-1.0); P.append(hp(374, 17, 296, 374, -3.2, 'paint', 12)); P.append(slab(R(330, 356, 340, 393), -4, -.6, 'steel', w=.2))
    q(box(124, 402, 380, 490, 14), (124, 430, 172, 464, 5), (330, 430, 384, 464, 5), (182, 414, 187, 422), (310, 414, 315, 422), (182, 472, 187, 480), (310, 472, 315, 480), x=.1, d=.8, w=.5, mat='frame'); P.append(slab(R(334, 438, 342, 456, 1), -1, 0, 'dark', w=.1))
    # right: chest with fins, housings
    q(box(390, 160, 410, 290, 2), (397, 270, 403, 282), x=-1.0, body='frame'); q(box(372, 172, 385, 290, 2), x=-1.9, body='frame'); P.append(slab(R(414, 160, 492, 290), -4, -1.5, 'paint', w=.2)); P += [slab(R(416, y, 490, y+18, 2), -2, -.6, 'paint', .3, .25) for y in (164, 188, 206, 230, 254, 272)]
    q([(368, 296), (492, 296), (492, 344), (424, 346), (414, 354), (384, 354), (368, 336)], x=-.2, w=.6)
    q([(388, 362), (438, 358), (440, 366), (478, 366), (478, 494), (388, 494)], (400, 398, 466, 456, 4), x=0, d=1.2, w=.4); P.append(slab(R(406, 404, 460, 450, 5), -2, .35, 'frame', .35, .3)); P += [slab(R(x, 419, x+10, 423), .2, .5, 'dark', w=0) for x in (414, 442)]; P += [slab(R(x0, 430, x0+12, 438, 1), -.4, .3, 'steel', w=.1) for x0 in (386, 466)]
    q(box(497, 18, 532, 494), (502, 40, 508, 50), (502, 250, 508, 260), (502, 474, 508, 484), x=-.5, body='frame')
    return done('enwall12', P, 128, 128)

# ---- screened locker door with two crosses (lfwall15)
def lfwall15():
    scale(4, 128); P = []; b = body(64, 128); hole(b, rounded(19, 29, 237, 479, 28), 3.0, 'dark'); hole(b, R(92, 2, 164, 23, 3), .5, 'frame')
    for y in (60, 238, 416):
        for x in (6, 241): hole(b, R(x, y, x+9, y+24, 2), .6)
    grv(b, -20, 487, 280, 490, .4); P.append(bevel(b, .18)); P.append(slab(R(98, 6, 158, 19, 2), -.8, .15, 'steel', .1, .12))
    s = plate('screen', R(16, 26, 240, 482, 20), -2.2, -1.8, 'frame')
    H_ = []
    for j in range(20):
        for i in range(10):
            c = (24+i*26-(13 if j % 2 else 0), 45+j*22.5)
            if not (26 < c[0] < 230) or 236 < c[1] < 274: continue
            # openings behind the crosses would never be seen
            if min(abs((c[0]-128)*s_-(c[1]-m)) for s_ in (1.0, -1.0) for m in (136, 372)) < 16 and any(abs(c[1]-m) < 100 for m in (136, 372)): continue
            H_.append(plate('h', [(c[0]/4+2.95*math.cos(a), 128-c[1]/4+2.95*math.sin(a)) for a in [math.pi/6+k*math.pi/3 for k in range(6)]], -4, 0, 'frame'))
    cut(s, join('hexes', H_)); P.append(s)
    for m in (136, 372):
        for t in (1, -1): P.append(beam((128-101, m-101*t), (128+101, m+101*t), 34, -2.4, -.75 if t > 0 else -.7, 'paint', w2=.25)); P.append(beam((128-88, m-88*t), (128+88, m+88*t), 13, -1, -.35 if t > 0 else -.3, 'paint', w2=.18))
        P.append(cyl('hub', (-.5, *p2(128, m)), X, 2.4, .75, 14, 'steel', 2.0)); P += bolts((74, 182), (m-54, m+54), -.32, .7, .3)
    P.append(slab(R(18, 235, 238, 275), -2.6, -.25, 'paint', w=.2)); P.append(slab(R(40, 241, 216, 269, 3), -.4, .1, 'paint', w=.12)); P += bolts((29, 227), (244, 266), -.25, .5, .25)
    fr = plate('fr', rounded(17, 27, 239, 481, 30), -3, .3, 'frame', .25); cut(fr, plate('h', rounded(27, 37, 229, 471, 21), -4, 2, 'frame')); P.append(bevel(fr, .15, 1, 28)); return done('lfwall15', P, 64, 128)

# ---- sheet with sixteen pressed ribs (a_rib_panel)
def ribs():
    scale(4, 128); pts = [(BACK, 131)]; 
    for k in range(-1, 17): z = 128-8*k; pts += [(0, z), (0, z-3.4), (-1.0, z-4.5), (-1.0, z-6.9)]
    pts = [p for p in pts if -3 < p[1] < 137]+[(BACK, -2.9)]; pts[0] = (BACK, pts[1][1])
    P = [loft('ribs', [[(x, y, z) for x, z in pts] for y in (-3, 131)], 'paint')]; P += [cyl('stud', (-.05, y, 128-8*k-1.7), X, .85, .4, 8, 'steel', .6) for y in (3.2, 67.2) for k in (0, 4, 8, 12)]
    P.append(slab(R(-20, -20, 1.6, 532), -3, .12, 'paint', w=0)); return done('ribs', P, 128, 128)

# ---- framed sheet with corner pieces (a_r2panel2)
def r2panel2():
    scale(4, 128); b = body(64, 128, 'frame'); hole(b, R(10, 9, 246, 503), .9, 'paint', taper=.25); P = [bevel(b, .2, 1, 28)]
    P += [slab(poly((x, 12), (x+s*26, 12), (x+s*26, 18), (x+s*6, 38), (x, 38)), -1.2, -.15, 'frame', w=.15) for x, s in ((12, 1), (244, -1))]; P += [slab(R(x, 474, x+26, 500, 2), -1.2, .0, 'frame', .1, .18) for x in (16, 214)]
    P += bolts((29, 227), (487,), 0, .9, .35); P += bolts((22, 234), (22,), -.15, .6, .3); P += bolts((22, 234), (130, 246, 362), -.9, .6, .3); P += bolts((90, 166), (22, 490), -.9, .6, .3); return done('r2panel2', P, 64, 128)

# ---- ceilings: concrete coffer with a steel pan, perforated tile in a T rail
def coffer():
    scale(8, 64); b = body(64, 64); hole(b, R(62, 62, 450, 450, 14), 3.2, 'frame', taper=.8); P = [bevel(b, .35, 1, 28)]
    P.append(slab(R(92, 92, 420, 420, 10), -3.6, -2.5, 'frame', .35, .3)); P += [slab(R(112, y, 400, y+14, 4), -2.7, -2.0, 'frame', .2, .2) for y in (150, 249, 348)]; P += bolts((106, 406), (106, 406), -2.5, .9, .4); return done('coffer', P, 64, 64)
def tile():
    scale(8, 64); b = body(64, 64, 'frame'); hole(b, R(30, 30, 482, 482), 1.6, 'dark', taper=.0); P = [bevel(b, .25, 1, 28), slab(R(38, 38, 474, 474, 4), -2, -.7, 'paint', .35, .3)]
    P += [slab(R(x, y, x+22, y+22, 3), -.3, .35, 'steel', .1, .12) for x in (-11, 501) for y in (-11, 501)]; return done('tile', P, 64, 64)
