# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resurrection of Evil, Erebus' surface: the 1,300 units high smokestack with its warning-light ring, exhaust pipes, burner housing and fan
box. It stands far off on the skyline, so the big shapes and seams count, not the screws."""
from hpm import *

C = Vector((0, -42.5, 0))
def turn_(prof, mat, e=1.2, n=96): return lathe(prof, tuple(C), Z, mat, e, n)
def on_(a, r, z): return Vector((C.x+r*math.cos(a), C.y+r*math.sin(a), z))
def rib(a, r0, r1, z0, z1, w, mat, e=1.0):
    """upright bar that follows the wall from radius r0 at z0 to r1 at z1"""
    d = Vector((math.cos(a), math.sin(a), 0)); s = Vector((-d.y, d.x, 0)); q = lambda r, z, t: [tuple(on_(a, r+o, z)+s*k) for o, k in ((-3, -w), (t, -w), (t, w), (-3, w))]
    return bevel(loft('rib', [q(r0, z0, 3.4), q(r1, z1, 3.4)], mat), e, 2, 30)

def stack():
    P = []
    # drum: six plates stand off a dark core, so the joints are real gaps
    P.append(turn_([(100, 548.5), (122, 548.5), (122, 1008), (100, 1010)], 'dark', 0))
    for k in range(6):
        a0 = math.pi/2+(k-.5)*math.pi/3; a = np.linspace(a0+.013, a0+math.pi/3-.013, 18); sec = lambda r0, r1, z: [tuple(on_(t, r1, z)) for t in a]+[tuple(on_(t, r0, z)) for t in a[::-1]]
        for z0, z1 in ((566, 776), (780, 994)): P.append(bevel(loft('plate', [sec(118, 129, z0), sec(118, 129, z1)], 'paint'), 1.6, 3, 40))
    P += [turn_([(112, 546), (130.5, 546), (132, 548), (132, 564), (130, 566.5), (112, 566.5)], 'frame', .8), turn_([(112, 993), (130, 993), (132, 995), (132, 1008), (128, 1013), (112, 1013)], 'frame', .8)]
    # cone and neck
    P += [turn_([(70, 1010), (127, 1010), (124, 1018), (93, 1098), (90, 1106), (83.5, 1168), (81, 1188), (79, 1284), (78.5, 1476), (72, 1500), (68.5, 1519), (67, 1521), (67, 1586), (65, 1588), (59, 1588), (58, 1580), (58, 1440), (40, 1440), (40, 1010)], 'paint', .7)]
    for z, r in ((1100, 93), (1186, 83), (1284, 81), (1392, 80.6), (1476, 80), (1520, 69.6)): P.append(turn_([(r-10, z-6), (r+1, z-6), (r+3, z-4), (r+3, z+4), (r+1, z+6), (r-10, z+6)], 'frame', .7))
    for k in range(6): a = k*math.pi/3; P += [rib(a, 124.5, 92.5, 1018, 1094, 5, 'frame'), rib(a, 78.8, 78.4, 1398, 1470, 4, 'frame')]
    P += [turn_([(66, 1572), (69.6, 1572), (70.4, 1574), (70.4, 1586), (69, 1588.6), (62, 1588.6)], 'frame', .5), turn_([(1, 1446), (58, 1446), (58, 1452), (1, 1452)], 'dark', 0)]
    # ring of warning lights on real struts
    P += [turn_([(113, 1335), (124, 1335), (127, 1338), (127, 1349), (124.5, 1351.5), (113, 1351.5), (111, 1349), (111, 1337.5)], 'frame', .8)]
    for k in range(8):
        a = (k+.5)*math.pi/4; d = Vector((math.cos(a), math.sin(a), 0)); s = Vector((-d.y, d.x, 0))
        P += [bevel(loft('strut', [[tuple(on_(a, r+o, z)+s*w) for o, w in ((-4, -3.2), (3, -3.2), (3, 3.2), (-4, 3.2))] for r, z in ((79, 1287), (119, 1338))], 'frame'), .7, 2, 30), sweep([tuple(on_(a, 80, 1339)), tuple(on_(a, 113, 1343))], 1.8, 'steel', n=16)]
        b = k*math.pi/4; e = Vector((math.cos(b), math.sin(b), 0)); o = tuple(on_(b, 126, 1343.2)); P += [lathe([(.1, 0), (5.6, 0), (5.6, 2), (4.4, 2.6), (4.4, 1.4), (.1, 1.4)], o, tuple(e), 'dark', .2, 32), lathe([(.1, 0), (4.4, 0), (4, 2.6), (2.4, 4.4), (.1, 5)], o, tuple(e), 'lamp', .2, 32)]
    # ladder up the west side, from the drum's top to the ring
    a = math.pi; s = Vector((0, -1, 0))
    for w in (-6, 6): P += [sweep([tuple(on_(a, r, z)+s*w) for r, z in ((137, 560), (137, 1012), (130, 1024), (100, 1100), (90, 1190), (87, 1284), (88, 1326))], 1.1, 'steel', n=12)]
    lad = [(137, 560), (137, 1012), (130, 1024), (100, 1100), (90, 1190), (87, 1284), (88, 1326)]
    for z in np.arange(568, 1322, 14): r = float(np.interp(z, [q[1] for q in lad], [q[0] for q in lad])); P.append(sweep([tuple(on_(a, r, z)+s*w) for w in (-6, 6)], .8, 'steel', n=10))
    for z in (600, 720, 840, 960, 1110, 1200, 1280): r = float(np.interp(z, [q[1] for q in lad], [q[0] for q in lad])); P += [sweep([tuple(on_(a, r-14, z)+s*w), tuple(on_(a, r+.5, z)+s*w)], 1, 'frame', n=10) for w in (-6, 6)]
    # inspection hatches on the two flanks
    for a in (0, -math.pi/2-.02, -math.pi*.28):
        M = Matrix.Translation(on_(a, 129, 0)) @ Matrix.Rotation(a+math.pi/2, 4, 'Z'); h = [Fy(rr(-24, 822, 24, 930, 5, 4), -5.5, 8, 'frame', 1.0, 3), Fy(rr(-19.5, 827, 19.5, 925, 3, 4), -7.4, -4, 'paint', .8, 3), Fy(rr(10, 868, 14, 884, 1.4, 4), -10, -7, 'steel', .5, 3)]+[Fy(rr(-23.5, z-5, -15, z+5, 1.4, 3), -8.4, -5, 'steel', .5) for z in (846, 906)]
        P += moved(h, M)
    return P

def burner():
    """housing on the front with the big lamp, exhaust pipes on both sides, curved wing plates"""
    P = []; oct_ = lambda w, y0, y1, c, z: [(-w, y0, z), (w, y0, z), (w, y1-c, z), (w-c*.8, y1, z), (-w+c*.8, y1, z), (-w, y1-c, z)]
    lo = loft('lower', [oct_(31, 50, 111, 9, 525), oct_(41, 50, 128.8, 12.3, 537), oct_(41, 50, 128.8, 12.3, 642), oct_(37.4, 50, 121, 11, 662)], 'paint'); cut(lo, Fy(rr(-17, 556, 17, 628, 7, 6), 120.5, 140, 'dark')); P.append(bevel(lo, 1.3, 3, 25))
    up = loft('upper', [oct_(37.2, 50, 120.5, 11, 663), oct_(37.2, 50, 120.5, 11, 812), oct_(35, 50, 104, 10, 836)], 'paint'); cut(up, Fy(rr(-24, 768, 24, 800, 3, 4), 118, 130, 'dark', 0), Fy(rr(-24, 726, 24, 760, 3, 4), 118, 130, 'dark', 0)); P.append(bevel(up, 1.3, 3, 25))
    P += [Fy(rr(-21, 552, 21, 632, 9, 6), 117, 121.5, 'dark', .4), Fy(rr(-13, 561, 13, 623, 6, 6), 119, 126.2, 'lamp', 1.4, 4)]+[Fy(rr(-18, z-1.6, 18, z+1.6, 1), 125.4, 128.4, 'steel', .5) for z in (574, 592, 610)]
    P += [Fy(rr(-23, z, 23, z+4.4, 1.2), 117.4, 120, 'frame', .4) for z in (730, 738.5, 747, 755)]+[Fy(rr(-22, 770, 22, 798, 2.4), 117, 119.4, 'frame', .5)]
    P += [Hz([(-39.6, 50), (39.6, 50), (39.6, 113), (31, 124.4), (-31, 124.4), (-39.6, 113)], 645, 660, 'dark', .6), Hz([(-30, 52), (30, 52), (30, 84), (-30, 84)], 519, 527, 'frame', .8)]
    for s in (-1, 1):
        P.append(Wx(rr(64, 690, 104, 756, 4, 4), *span(s, 36, 39.4), 'frame', .7, 3))
        # exhausts: two gauges of pipe that turn back into the drum
        for x, y, r, z0, z1, ex, ey in ((59.2, 80, 8.4, 517, 843, 38, 50), (77.6, 67.2, 5.9, 600, 808.5, 60, 49)):
            ex, ey = (x-14, 62) if r > 8 else (x-10, 53); P += [sweep(bent([(s*x, y, z0), (s*x, y, z1), (s*(x-.55*r*3), y-40, z1)], r*1.5, 8), r, 'paint' if r > 8 else 'frame', n=36)]
            P += [lathe([(r-1, z), (r+1.8, z), (r+2.4, z+.6), (r+2.4, z+6), (r+1.8, z+6.6), (r-1, z+6.6)], (s*x, y, 0), Z, 'steel', .2, 40) for z in ((730, 790) if r > 8 else (722, 776))]
            P.append(Fy(rr(min(s*(x-5), s*(x+5)), (752 if r > 8 else 742)-3, max(s*(x-5), s*(x+5)), (752 if r > 8 else 742)+3, 1), y-34, y-r+1, 'frame', .5))
        # wing: three folds of thick plate round the burner, lower towards the back, on arms
        for q, z0, z1a, z1b in (([(38.8, 91.4), (64.4, 90.6), (64.8, 94.6), (38.8, 95.4)], 548.5, 710, 710), ([(64.4, 90.6), (82.6, 71.4), (85.4, 73.8), (64.8, 94.6)], 548.5, 710, 710), ([(82.6, 71.4), (104, 49.7), (107, 52.1), (85.4, 73.8)], 550, 710, 671)):
            z = [z1a, z1b, z1b, z1a]; P.append(bevel(loft('wing', [[(s*x, y, z0) for x, y in q], [(s*x, y, h) for (x, y), h in zip(q, z)]], 'paint'), .7, 3, 25))
        P += [bevel(loft('wing', [[(s*x, y, z) for x, y in q] for z in (555, 613.4)], 'paint'), .7, 2, 25) for q in ([(111.6, 21.4), (118.6, -5.6), (122, -5.2), (115.4, 22.6)], [(92, 51), (111.6, 21.4), (115.4, 22.6), (95, 53.4)])]
        P += [Hz(rr(*span(s, 40, 58), 84, 92.4, 2) if s > 0 else rr(-58, 84, -40, 92.4, 2), z, z+7, 'frame', .8) for z in (566, 690)]
        for (x, y), t in (((94, 60), .77), ((74, 82), .77), ((114, 8), .24)):
            for z in ((570, 650) if x < 100 else (584,)): d = Vector((s*x, y+42.5, 0)).normalized(); o = Vector((s*x, y, z)); P.append(sweep([tuple(o+d*1), tuple(o-d*44)], 2.6, 'frame', n=16))
    return P

def fan_box():
    """fan housing under the burner, with louvres and the big intake elbow"""
    prof = [(3.9, 336), (3.9, 515.5), (9.8, 522), (89, 522), (95, 515.2), (95, 343.5), (78.8, 328.1), (10.3, 328.1)]; o = Wx(ccw(prof), -70, 70, 'paint', 0); cut(o, Fy(rr(-50, 408, 50, 474, 4, 4), 90.5, 100, 'dark', 0)); P = [bevel(o, 1.6, 3, 25)]
    P += [moved([Fy(rr(-49, -5.2, 49, 5.2, .8), -.9, .9, 'frame', .4)], T(0, 93, 416+k*10.2) @ R(28, 'X'))[0] for k in range(6)]+[Fy(rr(-55, 403, 55, 408.6, 1.5), 93.8, 97, 'frame', .6), Fy(rr(-55, 473.4, 55, 479, 1.5), 93.8, 97, 'frame', .6)]+[Fy(rr(min(s*49.4, s*55), 405, max(s*49.4, s*55), 477, 1.5), 93.8, 97, 'frame', .6) for s in (-1, 1)]
    for s in (-1, 1): P += [Wx(rr(16, 362, 82, 500, 6, 5), *span(s, 69, 72.6), 'frame', 1, 3), Wx(rr(24, 372, 74, 490, 4, 5), *span(s, 71.6, 74), 'paint', .8, 3)]
    # intake: short pipe towards the front that bends up into the box
    a = (0, 0, 333.2); P += [lathe([(30, 88), (42.3, 88), (42.3, 124), (46, 125), (47, 126.5), (47, 134.5), (45.5, 136), (37, 136), (36, 134), (36, 100), (30, 100)], a, Y, 'frame', .6, 72), lathe([(.5, 101), (36.5, 101), (36.5, 104), (.5, 104)], a, Y, 'dark', 0, 48)]
    P += [bevel(cyl('bar', (x, 132.4, 333.2-math.sqrt(36.6**2-x*x)), Z, 1.1, 2*math.sqrt(36.6**2-x*x), 12, 'steel'), .1, 1) for x in (-27, -18, -9, 0, 9, 18, 27)]
    P += [sweep(smooth([(0, 90, 333.2), (0, 64, 336), (0, 48, 346), (0, 40, 362)], 6), 41, 'paint', n=64), lathe([(38, 84), (44.6, 84), (45.4, 85), (45.4, 91), (44.6, 92), (38, 92)], a, Y, 'steel', .4, 72)]
    return P

def smokestack(): return join('e6_smokestack', flat([stack(), burner(), fan_box()]))
STACK_S = [('column', [tuple(on_(a, 128, 0))[:2] for a in np.linspace(0, 2*math.pi, 12, endpoint=False)], 548, 1012), ('column', [tuple(on_(a, 88, 0))[:2] for a in np.linspace(0, 2*math.pi, 12, endpoint=False)], 1012, 1588), ((-41, 50, 525), (41, 128, 836)), ((-70, 4, 328), (70, 95, 522)), ((-42, 88, 291), (42, 136, 376))]
