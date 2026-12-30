# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The dome over Sabaoth's arena: plated walls with four piers, and the machinery that hangs under it.
Heights are those of the level's own model (the whole dome sits far below its origin). The plates are half a dome; the other half is the same one turned round."""
from reactor import *
from wreck import carry
from depot import smooth

def pol(r, a, z): a = math.radians(a); return Vector((r*math.cos(a), r*math.sin(a), z))
def face(A, B, C, D):
    """a wall between four corners (lower left, lower right, upper right, upper left, seen from inside): returns a function (u, v, height) -> point"""
    n = (B-A).cross(D-A).normalized(); m = (A+B+C+D)/4; n = -n if n.dot(Vector((0, 0, -2100))-m) < 0 else n
    return lambda u, v, h=0: (A*(1-u)+B*u)*(1-v)+(D*(1-u)+C*u)*v+n*h
def slab_(f, u0, v0, u1, v1, h0, h1, mat, e=1.4, cut_=0):
    """one plate on a wall; cut_: size of the clipped corners, as part of the plate"""
    c = cut_; q = [(u0+(u1-u0)*c, v0), (u1-(u1-u0)*c, v0), (u1, v0+(v1-v0)*c), (u1, v1-(v1-v0)*c), (u1-(u1-u0)*c, v1), (u0+(u1-u0)*c, v1), (u0, v1-(v1-v0)*c), (u0, v0+(v1-v0)*c)] if c else [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]
    return block([f(u, v, h) for h in (h0, h1) for u, v in q], mat, e, 2)
def panels(f, cells, size, gap=1.6, seed=0, back=True):
    """cells: (u0, v0, u1, v1, kind); size: width and height of the wall in units, so that all gaps come out equally wide"""
    G = np.random.default_rng(seed); W, H = size; P = [slab_(f, 0, 0, 1, 1, -14, 0, 'dark', 0)] if back else []; a, b = gap/W, gap/H
    for u0, v0, u1, v1, k in cells:
        r = (u0+a, v0+b, u1-a, v1-b); w, h = (r[2]-r[0])*W, (r[3]-r[1])*H; t = 5+G.uniform(-.8, .8); I = lambda d, x0=0, y0=0, x1=1, y1=1: (r[0]+(r[2]-r[0])*x0+d/W, r[1]+(r[3]-r[1])*y0+d/H, r[0]+(r[2]-r[0])*x1-d/W, r[1]+(r[3]-r[1])*y1-d/H)
        if k == 'v':      # louvres in a frame
            P += [slab_(f, r[0], r[1], r[2], r[1]+7/H, -2, t+2, 'frame'), slab_(f, r[0], r[3]-7/H, r[2], r[3], -2, t+2, 'frame'), slab_(f, r[0], r[1], r[0]+7/W, r[3], -2, t+2, 'frame'), slab_(f, r[2]-7/W, r[1], r[2], r[3], -2, t+2, 'frame')]; n = max(3, int((h-14)/9))
            for i in range(n): y = r[1]+(7+(h-14)*(i+.5)/n)/H; P.append(block([f(u, y+dv/H, hh) for u in (r[0]+5/W, r[2]-5/W) for dv, hh in ((-3.4, .4), (-1.6, .4), (1.8, 5.6), (3.4, 5.6))], 'steel', .3, 1))
            continue
        m = 'frame' if k == 'f' else 'paint'; P.append(slab_(f, *r, -2, t, m, 1.6, .06 if k in 'pf' else .1))
        if k == 'i': P += [slab_(f, *I(12), t-2, t+4, 'frame', 1.2, .1)]                                       # a hatch on the plate
        if k == 'i': P += [slab_(f, *I(12, .4, .06, .6, .17), t+2, t+7, 'steel', .6)]
        if k == 'k':     # a round boss with a slot above it, the mark of these walls
            u, v = (r[0]+r[2])/2, r[1]+(r[3]-r[1])*.42; R_ = min(w, h)*.2; ax = (f(u, v, 1)-f(u, v, 0)).normalized()
            P += [lathe([(R_, 0), (R_, 3), (R_*.8, 4.4), (R_*.72, 1.4), (.1, 1.4)], tuple(f(u, v, t-1)), tuple(ax), 'frame', .4, 40), slab_(f, u-R_*.34/W, v+R_*.8/H, u+R_*.34/W, v+R_*2/H, t-1, t+2, 'frame', .8, .2)]
        if k in 'pi' and w > 60 and h > 40:                                                                       # bolts sit together in two corners
            for x, y in ((r[0]+9/W, r[1]+9/H), (r[0]+16/W, r[1]+9/H), (r[2]-9/W, r[3]-9/H), (r[2]-16/W, r[3]-9/H)): P.append(bolt(tuple(f(x, y, t)), tuple((f(x, y, 1)-f(x, y, 0)).normalized()), 1.9, 1.1, 'steel', 'hex'))
    return P
Z0, Z1, Z2, Z3 = -1864, -1684, -1485, -1325
def quarter(a, k):
    """bay and pier of one quarter: a is the angle of the bay's middle"""
    p = lambda r, d, z: pol(r, a+d, z); P = []; W = 195
    for s, sd in ((-1, 1), (0, 2)):
        d0, d1 = (-20, 0) if s else (0, 20); f = face(p(570, d1, Z0), p(570, d0, Z0), p(570, d0, Z2), p(570, d1, Z2)); q = k*9+sd
        P += panels(f, [(0, 0, 1, .2, 'k'), (0, .2, 1, .52, 'i' if (k+sd) % 2 else 'p'), (0, .52, 1, .62, 'f'), (0, .62, .5, .92, 'p'), (.5, .62, 1, .92, 'v' if sd == 1 else 'p'), (0, .92, 1, 1, 'f')], (W, 379), seed=q)
        f = face(p(570, d1, Z2), p(570, d0, Z2), p(377, d0, Z3), p(377, d1, Z3)); P += panels(f, [(0, 0, 1, .3, 'k'), (0, .3, 1, .72, 'p'), (0, .72, 1, 1, 'f')], (165, 250), seed=q+3)
    for d0, d1, r0, r1 in ((20, 28, 570, 421), (80, 72, 570, 421)):                       # cheeks of the bay
        f = face(p(r1, d1, Z1), p(r0, d0, Z0), p(r0, d0, Z2), p(r1, d1, Z2)); P += panels(f, [(0, 0, .5, .55, 'p'), (.5, 0, 1, .55, 'i'), (0, .55, 1, 1, 'p')], (165, 290), seed=k+int(d0)); f = face(p(r1, d1, Z2), p(r0, d0, Z2), p(377, d0, Z3), p(278, d1, Z3)); P += panels(f, [(0, 0, 1, .5, 'p'), (0, .5, 1, 1, 'p')], (140, 250), seed=k+int(d0)+1)
    S = [(28, 421, 570, 277), (43, 431, 570, 284), (57, 431, 570, 284), (72, 421, 570, 278)]       # pier: angle, radius, radius of the foot, radius at the top
    for i in range(3):
        (d0, r0, b0, t0), (d1, r1, b1, t1) = S[i], S[i+1]; w = r0*math.radians(d1-d0); L = (20, 43, 57, 80)
        P += panels(face(p(b1, L[i+1], Z0), p(b0, L[i], Z0), p(r0, d0, Z1), p(r1, d1, Z1)), [(0, 0, 1, .3, 'k'), (0, .3, 1, .86, 'p'), (0, .86, 1, 1, 'f')] if i != 1 else [(0, 0, 1, .62, 'p'), (0, .62, 1, 1, 'v')], (w*1.2, 228), seed=k+i)
        P += panels(face(p(r1, d1, Z1), p(r0, d0, Z1), p(r0, d0, Z2), p(r1, d1, Z2)), [(0, 0, 1, .34, 'p'), (0, .34, 1, .9, 'i' if i != 1 else 'p'), (0, .9, 1, 1, 'f')], (w, 199), seed=k+i+4)
        P += panels(face(p(r1, d1, Z2), p(r0, d0, Z2), p(t0, d0, Z3), p(t1, d1, Z3)), [(0, 0, 1, .64, 'p'), (0, .64, 1, 1, 'f' if i != 1 else 'v')], (w*.84, 214), seed=k+i+7)
    for i, (d0, d1) in enumerate([(-20, 0), (0, 20), (20, 43), (43, 57), (57, 70)]):                    # skirt: the ceiling around the dome
        f = face(p(844, d1, -1914), p(844, d0, -1914), p(570, d0, Z0), p(570, d1, Z0)); w = 700*math.radians(d1-d0)
        P += panels(f, [(0, 0, 1, .17, 'f'), (0, .17, .5 if w > 150 else 1, .8, 'k'), (.5, .17, 1, .8, 'p' if i % 2 else 'k')][:3 if w > 150 else 2]+[(0, .8, 1, 1, 'f')], (w, 278), seed=k*5+i)
    # ribs along the edges
    rib = lambda q, o, w=9, h=11, m='frame': carry([tuple(x) for x in q], [(-w, -h*.4), (w, -h*.4), (w*.7, h), (-w*.7, h)], m, 0, 1.4, tuple(o))
    for d, r, t in ((28, 421, 277), (72, 421, 278)): P.append(rib([p(570, 20 if d == 28 else 80, Z0), p(r, d, Z1), p(r, d, Z2), p(t, d, Z3-2)], p(1, d+90, 0)))
    for d in (-20, 20): P.append(rib([p(566, d, Z0+4), p(566, d, Z2), p(374, d, Z3-2)], p(1, d+90, 0), 6, 8))
    return P
def plates():
    P = quarter(0, 0)+quarter(90, 1)
    # the lid, half a disc: flat rings round a hub
    half = lambda q, m, e=1: sector(q, -20, 160, m, e, 2, 72)
    return join('sab_dome', flat(P+[half([(60, Z3-3), (400, Z3-3), (400, Z3+12), (60, Z3+12)], 'dark', 0), half([(318, Z3-9), (366, Z3-9), (374, Z3-1), (310, Z3-1)], 'frame'), half([(168, Z3-8), (300, Z3-8), (304, Z3), (164, Z3)], 'paint'), half([(76, Z3-14), (150, Z3-14), (156, Z3), (70, Z3)], 'frame'), half([(.5, Z3-8), (62, Z3-8), (66, Z3), (.5, Z3)], 'paint')]
        +[half([(844-14, -1922), (846, -1922), (850, -1904), (826, -1904)], 'frame', 2)]))
def plan(q, z0, z1, m, e=3, s=4): return Hz(ccw(q), z0, z1, m, e, s)
def turn_(q, a, c): a = math.radians(a); return [(c[0]+x*math.cos(a)-y*math.sin(a), c[1]+x*math.sin(a)+y*math.cos(a)) for x, y in q]
def gear():
    """everything that hangs under the plates"""
    P = []; I_ = lambda y, z0, z1, w=20, t=5, b=8: [(y-w, z0), (y+w, z0), (y+w, z0+b), (y+t, z0+b+4), (y+t, z1-b-4), (y+w, z1-b), (y+w, z1), (y-w, z1), (y-w, z1-b), (y-t, z1-b-4), (y-t, z0+b+4), (y-w, z0+b)]
    # girders, slimmer in the middle, with stiffeners and end plates
    for s in (1, -1):
        for x in (1, -1): P += [Wx(I_(s*141, -1470, -1420), *sorted((x*88, x*566)), 'frame', 1)]+[Wx(rr(s*141-19, -1468, s*141+19, -1422, 2), *sorted((x*u, x*(u+5))), 'paint', .8) for u in (90, 210, 330, 450)]+[Fy(I_(s*140, -1820, -1770), *sorted((x*82, x*530)), 'frame', 1)]+[Fy(rr(s*140-19, -1818, s*140+19, -1772, 2), *sorted((x*u, x*(u+5))), 'paint', .8) for u in (84, 200, 316, 432)]
        P += [Wx(I_(s*141, -1466, -1424, 11, 4, 7), -92, 92, 'steel', .8), Fy(I_(s*140, -1816, -1774, 11, 4, 7), -86, 86, 'steel', .8)]
        # bent hanger straps, posts, braces, struts and tie rods
        P += [carry([(s*x, 0, z) for x, z in ((578, -1747), (183, -1747), (174, -1736), (137.5, -1630), (137.5, -1316))], [(-13, -3), (13, -3), (13, 3), (-13, 3)], 'paint', 0, .8), Fy(ccw([(s*x, z) for x, z in ((135, -1940), (178, -1940), (178, -1895), (160, -1868), (160, -1805), (135, -1775))]), -33, 35, 'paint', 3, 3)]
        P += [Fy(ccw([(s*x, z) for x, z in ((178, -1932), (182, -1932), (182, -1903), (178, -1903))]), -24, 26, 'dark', .6)]+[Wx([(y0, -1890), (y0+7, -1890), (y0+7, -1800), (y0, -1800)], *sorted((s*158, s*163)), 'frame', .8) for y0 in (-26, -2, 22)]
        for t in (1, -1):
            P += [carry([(s*142, t*95, -1805), (s*245, t*95, -1805), (s*425, t*182, -1805), (s*602, t*182, -1805)], [(-9, -10), (9, -10), (9, 10), (-9, 10)], 'frame', 0, 1.2, (0, t, 0)), carry([(s*140, t*340, -1812), (s*140, t*570, -1990), (s*140, t*578, -2026)], [(-10, -9), (10, -9), (10, 9), (-10, 9)], 'frame', 0, 1.4, (1, 0, 0))]
            P += [sweep([(s*140, t*116, -1782), (s*140, t*412, -1519)], 5, 'steel', n=20), sweep([(s*140, t*232, -1679), (s*140, t*290, -1627.5)], 9, 'frame', n=20)]+[Wx(rr(t*y-12, z-12, t*y+12, z+12, 5), *sorted((s*133, s*147)), 'frame', 1.2, 3) for y, z in ((116, -1782), (412, -1512))]+[Wx(rr(t*412-7, -1512, t*412+7, -1424, 2), s*140-5, s*140+5, 'frame', 1)]
        P += [Hz(rr(s*222-14, -87, s*222+14, 87, 4), -1812, -1800, 'steel', 1), Hz(rr(-140, s*300-9, 140, s*300+9, 1.5), -1819, -1790, 'frame', 1.4)]
    P += [Hz(rr(-140, -9, 140, 9, 1.5), -1819, -1790, 'frame', 1.4)]
    # two rings; the upper one is gripped by the straps, the lower one lies on them
    for r, w, z, h, c in ((150, 34, -1636, 18, 1.0), (204, 33, -1744, 23, 1.06)):
        P += [hoop([(r-10, z), (r+w-10, z), (r+w-8, z+h*.3), (r+w-8, z+h*.7), (r+w-10, z+h), (r-10, z+h), (r-12, z+h*.7), (r-12, z+h*.3)], 'paint', 1.6, 3)]+[hoop([(r-2, z-3), (r+w-18, z-3), (r+w-18, z+1), (r-2, z+1)], 'frame', .8)]
        for i in range(8): a = i*45+22.5; q = turn_([(r-18, -17), (r+w-2, -21), (r+w-2, 21), (r-18, 17)], a, (0, 0)); P += [plan(q, z-5, z+h+5, 'frame', 2)]+[bolt((*turn_([(r+w/2-10, y)], a, (0, 0))[0], z-5), (0, 0, -1), 3, 2, 'steel', 'hex') for y in (-9, 9)]
    # generators on both sides, each with a big pipe
    for s in (1, -1):
        st = [(y, x) for x, y in rr(-141, -80, 141, 80, 62, 10)]; c = (s*471, 0); at_ = lambda q: [(c[0]+x, y) for x, y in q]; sc = lambda k, d=0: at_([(x*k-d*(x > 0)+d*(x < 0), y*k) for x, y in st])
        P += [plan(at_(st), -1936, -1670, 'paint', 14, 5), plan(sc(.94), -1963, -1930, 'frame', 8, 4), plan(sc(.94), -1674, -1640, 'frame', 8, 4)]+[plan(sc(1.028), z, z+13, 'frame', 2.4) for z in (-1912, -1806, -1704)]
        P += [Wx(rr(y-32, -1786, y+32, -1722, 6), *sorted((s*387, s*400)), 'frame', 2, 3) for y in (-42, 42)]+[Wx(rr(y-25, -1779, y+25, -1729, 4), *sorted((s*384.5, s*390)), 'dark', 1, 2) for y in (-42, 42)]+[Wx(rr(-60, -1884+j*11, 60, -1879+j*11, 2), *sorted((s*386, s*394)), 'steel', .6) for j in range(6)]
        P += [Wx(rr(y-16, z-14, y+16, z+14, 3), *sorted((s*545, s*574)), 'frame', 2) for y in (-60, 60) for z in (-1880, -1730)]
        q = [(453, -73, -1950), (453, -73, -2020), (453, -66, -2052), (453, -46, -2074), (453, -20, -2081), (453, 82, -2081), (460, 108, -2081), (480, 121, -2081), (510, 122, -2081), (617, 122, -2081)]; q = [(s*x, s*y, z) for x, y, z in q]
        P += [sweep(smooth(q, 90), 22, 'frame', n=40), lathe([(22, 0), (33, 0), (33, 7), (30, 10), (22, 10)], (s*453, s*-73, -1972), Z, 'steel', .8, 48), lathe([(22, -9), (28, -9), (28, 9), (22, 9)], (s*453, s*30, -2081), (0, 1, 0), 'steel', 1.2, 48), lathe([(22, -8), (28, -8), (28, 8), (22, 8)], (s*560, s*122, -2081), (1, 0, 0), 'steel', 1.2, 48)]
    # four flat drums over the pillars of the arena, held by brackets on the piers
    for i in range(4):
        a = 45+90*i; c = pol(364, a, 0); c = (c.x, c.y); st = [(y, x) for x, y in rr(-154, -77, 154, 77, 72, 10)]; T_ = lambda q: turn_(q, a, c); k = lambda f_: T_([(x*f_, y*f_) for x, y in st])
        P += [plan(k(.97), -1893, -1812, 'paint', 7, 4), plan(k(1), -1868, -1852, 'frame', 3), plan(k(.86), -1814, -1800, 'frame', 5)]
        lip = plan(k(1.0), -1900, -1886, 'steel', 0); cut(lip, plan(k(.74), -1910, -1870, 'dark', 0)); P += [bevel(lip, 2.4, 3, 30), plan(k(.78), -1894, -1888, 'dark', 1)]
        P += [plan(T_(rr(-44, y-9, 44, y+9, 6)), -1897, -1890, 'frame', 1.6) for y in (-62, 0, 62)]+[bolt((*T_([(x*66, y*88)])[0], -1900), (0, 0, -1), 4, 2.4, 'steel', 'hex') for x in (-1, 1) for y in (-1, 1)]
        for y in (-70, 70): P += [plan(T_([(66, y-12), (170, y-12), (170, y+12), (66, y+12)]), -1858, -1834, 'frame', 2.4), plan(T_([(70, y-20), (90, y-20), (90, y+20), (70, y+20)]), -1866, -1826, 'steel', 2)]
    # two counterweights, hung from the dome by rods
    c = (-269, 240); T_ = lambda q: turn_(q, 137, c); st = [(y, x) for x, y in rr(-122, -61, 122, 61, 40, 8)]
    P += [plan(T_(st), -1768, -1452, 'paint', 12, 4), plan(T_([(x*.93, y*.96) for x, y in st]), -1784, -1762, 'frame', 7), plan(T_([(x*.93, y*.96) for x, y in st]), -1456, -1436, 'frame', 7)]+[plan(T_([(x*1.03, y*1.02) for x, y in st]), z, z+16, 'frame', 3) for z in (-1740, -1500)]
    P += [bolt((*T_([(x, y)])[0], -1784), (0, 0, -1), 7, 4, 'steel', 'hex') for x in (-26, 26) for y in (-66, -22, 22, 66)]+[plan(T_([(-66, y-30), (-56, y-30), (-56, y+30), (-66, y+30)]), -1690, -1560, 'frame', 3) for y in (-46, 46)]
    c2 = [(-337, -257), (-257, -337), (-212, -337), (-186, -326), (-175, -300), (-175, -255), (-255, -175), (-300, -175), (-326, -186), (-337, -212)]; g = lambda k: [(-256+(x+256)*k, -256+(y+256)*k) for x, y in c2]
    P += [plan(g(1), -1758, -1500, 'paint', 7), plan(g(.92), -1777, -1752, 'frame', 7), plan(g(.92), -1504, -1482, 'frame', 7)]+[plan(g(1.04), z, z+14, 'frame', 3) for z in (-1732, -1540)]+[bolt((-256+x*24+y*24, -256+x*24-y*24, -1777), (0, 0, -1), 6, 4, 'steel', 'hex') for x in (-1, 0, 1) for y in (-1, 1)]
    for (x, y), z in (((-315, 285), -1440), ((-225, 205), -1440), ((-300, 265-75), -1440), ((-285, -285), -1486), ((-228, -228), -1486)): r = math.hypot(x, y); top = Z3-(max(0, r-277))*160/144; P += [sweep([(x, y, z-4), (x, y, top+4)], 9, 'steel', n=24), lathe([(9, 0), (19, 0), (17, 9), (9, 9)], (x, y, z-1), Z, 'frame', 1, 32)]
    # hoist over the gate
    P += [Wx([(425, -1890), (565, -1890), (565, -1720), (405, -1720), (385, -1729), (385, -1836)], -72, 72, 'paint', 6, 4), plan([(52, 325), (70, 375), (70, 575), (-70, 575), (-70, 375), (-52, 325)], -1717, -1517, 'paint', 6, 4), plan([(139, 474), (139, 586), (-139, 586), (-139, 474), (-102, 400), (102, 400)], -1855, -1765, 'frame', 6, 4), Wx([(370, -1762), (402, -1762), (402, -1712), (342, -1712), (342, -1740)], -38, 38, 'steel', 3)]
    P += [Wx([(430, -1872), (520, -1872), (520, -1738), (430, -1738)], s*73.5-3, s*73.5+3, 'frame', 2.4) for s in (1, -1)]+[Fy(rr(-50+j*34, -1700, -26+j*34, -1536, 4), 320, 327, 'frame', 2, 3) for j in range(3)]+[Fy(rr(-60, -1822+j*13, 60, -1815+j*13, 2), 381, 388, 'steel', .8) for j in range(6)]
    P += [plan([(x-7, 440), (x+7, 440), (x+7, 454), (x-7, 454)], -1768, -1500, 'steel', 2) for x in (-88, 88)]+[plan(rr(-100, 430, 100, 464, 6), -1530, -1500, 'frame', 3)]+[Wx(rr(556, -1840+j*70, 580, -1816+j*70, 4), -50, 50, 'frame', 3) for j in (0, 2, 4)]
    return join('sab_gear', flat(P))

_xy = lambda r, a: (r*math.cos(math.radians(a)), r*math.sin(math.radians(a)))
def _ring(r0, r1, z0, z1, step=20): return [('column', [_xy(r0, a), _xy(r1, a), _xy(r1, a+step), _xy(r0, a+step)], z0, z1) for a in range(-20, 340, step)]
DOME = _ring(570, 590, Z0, Z2)+_ring(500, 520, Z2, -1405)+_ring(420, 440, -1405, Z3)+_ring(570, 844, -1900, -1885)+[('column', [_xy(444, a) for a in range(0, 360, 30)], Z3, Z3+14)]+[('column', [_xy(431, a+43), _xy(570, a+28), _xy(570, a+72), _xy(431, a+57)], Z1, Z2) for a in (0, 90, 180, 270)]
GEAR = [((s*471-80, -141, -1963), (s*471+80, 141, -1640)) for s in (1, -1)]+[((-565, s*141-20, -1470), (565, s*141+20, -1420)) for s in (1, -1)]+[((s*140-20, -530, -1820), (s*140+20, 530, -1770)) for s in (1, -1)]
GEAR += [('column', turn_([(-77, -110), (-40, -154), (40, -154), (77, -110), (77, 110), (40, 154), (-40, 154), (-77, 110)], a, _xy(364, a)), -1897, -1808) for a in (45, 135, 225, 315)]+[((-72, 385, -1890), (72, 565, -1517)), ((-139, 440, -1855), (139, 586, -1765)), ((-337, -337, -1777), (-175, -175, -1482)), ('column', turn_([(-61, -122), (61, -122), (61, 122), (-61, 122)], 137, (-269, 240)), -1783, -1438)]
