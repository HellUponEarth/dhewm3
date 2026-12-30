# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resurrection of Evil: the vault over the big machine of the Phobos labs. A stepped steel dome with four bays, two notched ring girders on
a girder grid, hanging tanks, air boxes and two pipes. It is only ever seen from below, from far away: large plates, deep joints, few bolts."""
from hpm import *

def slab_on(p, mat='paint', thick=7, gap=2.2, field=True, e=1.4):
    """plate over a four-cornered field (corners in turn, seen from the room), with a raised rim: gap all round, pressed middle"""
    p = [Vector(q) for q in p]; n = ((p[1]-p[0]).cross(p[2]-p[0])+(p[2]-p[0]).cross(p[3]-p[0])).normalized(); c = sum(p, Vector())/4
    def ring(d, h): return [tuple(q+((c-q).normalized())*d*1.41+n*h) for q in p]
    out = [bevel(loft('plate', [ring(gap, -thick), ring(gap, 0)], mat), e, 2, 30)]
    if field:
        w = min((p[1]-p[0]).length, (p[3]-p[2]).length, (p[2]-p[1]).length, (p[0]-p[3]).length); d = max(9, w*.13); out.append(bevel(loft('field', [ring(d, -3), ring(d, 2.4), ring(d+3, 3.4)], mat), .8, 2, 30))
    return out
def beam(q, z0, z1, mat='frame', e=1.6): return Hz(ccw(q), z0, z1, mat, e, 3)
pol = lambda r, a: (r*math.cos(a), r*math.sin(a))
def wall(q, z0, z1, **k): return [o for a, b in zip(q, q[1:]) for o in slab_on([(*a, z0), (*b, z0), (*b, z1), (*a, z1)], **k)]

def dome():
    P = []; ang = lambda *g: [math.radians(k) for k in g]
    # dark skin behind all plates; it closes the joints
    D = [ang(20.1, 35, 50, 65, 79.9)]
    for sx in (1, -1):
        for sy in (1, -1):
            m = Matrix.Diagonal((sx, sy, 1, 1)); Q = []; a = D[0]
            for u, v in zip(a, a[1:]):   # slope, upright ring, upper cone in the four diagonal sectors. Corners run so that the front looks into the room
                f = lambda r0, z0, r1, z1: [(*pol(r1, u), z1), (*pol(r1, v), z1), (*pol(r0, v), z0), (*pol(r0, u), z0)][::-1]
                Q += slab_on(f(570, -1864, 420, -1684)[::-1])+slab_on(f(420, -1684, 420, -1485)[::-1])
                Q.append(loft('skin', [[(*pol(r, t), z) for r, z in ((574, -1858), (425, -1678), (425, -1480), (448, -1480), (448, -1672), (590, -1846))] for t in (u, v)], 'dark'))
            for u in a[1:-1]:   # ribs over the joints
                d = Vector((math.cos(u), math.sin(u), 0)); s = Vector((-d.y, d.x, 0)); q = [(566, -1870), (416, -1690), (416, -1486), (428, -1486), (428, -1680), (578, -1862)]
                Q.append(bevel(loft('rib', [[tuple(d*r+s*w+Vector((0, 0, z))) for r, z in q] for w in (-7, 7)], 'frame'), 1.6, 2, 30))
            # bay cheeks
            Q += [Fy(ccw([(371, -1682), (371, -1485), (536, -1485), (536, -1862), (522, -1862)]), 195, 203, 'paint', 1.4, 2), Wx(ccw([(400, -1682), (400, -1485), (561, -1485), (561, -1862), (550, -1862)]), 99, 107, 'paint', 1.4, 2)]
            P += moved(Q, m)
    # back walls and lids of the bays
    for s in (1, -1):
        w = [(535.6*s, -195), (570*s, 0), (535.6*s, 195)]; w = w[::-1] if s < 0 else w; P += wall(w, -1864, -1674, thick=8)+wall(w, -1674, -1485, thick=8)
        w = [(-99, 561.3*s), (99, 561.3*s)]; w = w[::-1] if s > 0 else w; P += wall(w, -1864, -1485, thick=8)
        P += [Hz(ccw([(371*s, -203), (576*s, -203), (576*s, 203), (371*s, 203)]), -1487, -1476, 'dark', 0), Hz(ccw([(-107, 398*s), (107, 398*s), (107, 566*s), (-107, 566*s)]), -1487, -1476, 'dark', 0)]
        P += [Wx(ccw([(-203, -1866), (203, -1866), (203, -1476), (-203, -1476)]), *span(s, 578, 582), 'dark', 0), Fy(rect_(-107, -1866, 107, -1476), *span(s, 570, 574), 'dark', 0)]
    # upper cone with the closing lid: twenty-four plates in two rings
    A = np.linspace(0, 2*math.pi, 17)
    for u, v in zip(A, A[1:]): P += slab_on([(*pol(421, u), -1485), (*pol(421, v), -1485), (*pol(376, v), -1325), (*pol(376, u), -1325)], thick=6)+slab_on([(*pol(374, u), -1326), (*pol(374, v), -1326), (*pol(212, v), -1326), (*pol(212, u), -1326)], thick=6)
    P += [lathe([(380, -1322), (.5, -1322), (.5, -1312), (440, -1312), (440, -1486), (426, -1486)], (0, 0, 0), Z, 'dark', 0, 48), lathe([(206, -1329), (212, -1329), (214, -1327), (214, -1318), (206, -1318)], (0, 0, 0), Z, 'frame', .8, 64), lathe([(.5, -1327), (200, -1327), (204, -1324), (204, -1318), (.5, -1318)], (0, 0, 0), Z, 'paint', .8, 64)]
    P += [lathe([(130, -1332), (150, -1332), (152, -1330), (152, -1322), (128, -1322), (128, -1330)], (0, 0, 0), Z, 'frame', .8, 64), lathe([(414, -1492), (424, -1492), (426, -1489), (426, -1478), (414, -1478), (412, -1480), (412, -1490)], (0, 0, 0), Z, 'frame', 1, 96)]
    return P
rect_ = lambda x0, z0, x1, z1: [(x0, z0), (x1, z0), (x1, z1), (x0, z1)]

def rim():
    """outer brim: sloping plates in two rows, a rolled lip at the edge. Cut off straight on the side of the lift shaft"""
    P = []; A = np.radians(np.arange(-180, 181, 15)); clip = lambda x, y: (min(x, 740), y); f = lambda r, a: clip(*pol(r, a)); z = lambda x, y: -1864-50*min(1, max(0, (math.hypot(x, y)-570)/273))
    for u, v in zip(A, A[1:]):
        for r0, r1 in ((843, 706), (704, 571)):
            q = [f(r0, u), f(r0, v), f(r1, v), f(r1, u)]; P += slab_on([(*c, z(*c)) for c in q], thick=8, field=r0 > 800)
        q = [f(850, u), f(850, v), f(566, v), f(566, u)]; P.append(loft('skin', [[(*c, z(*c)+h) for c in q] for h in (5, 12)], 'dark'))
    for a in A[:-1]:
        d = Vector((math.cos(a), math.sin(a), 0)); s = Vector((-d.y, d.x, 0)); r1 = min(836, 733/max(.01, math.cos(a)) if math.cos(a) > 0 else 836); q = [(574, -1), (r1, -1)]
        P.append(bevel(loft('rib', [[tuple(d*r+s*w+Vector((0, 0, z(d.x*r, d.y*r)+h))) for r, h in ((576, -7), (r1, -7), (r1, 6), (576, 6))] for w in (-8, 8)], 'frame'), 1.8, 2, 30))
    P.append(lathe([(562, -1872), (578, -1874), (580, -1872), (580, -1856), (560, -1856), (560, -1870)], (0, 0, 0), Z, 'frame', 1.2, 96))
    e = [f(840, a)+(z(*f(840, a))-1,) for a in A]; P.append(sweep(e, 7, 'steel', n=16)); return P

def ring_girder(k, z0, z1):
    """notched ring: closed box sections between eight cut-outs per side, lugs at both ends of y, wear plates under it"""
    r0, r1 = 146.1*k, 184.6*k; P = []; h = z1-z0; n = 8
    for i in range(n):
        a0, a1 = 2*math.pi*i/n+.012, 2*math.pi*(i+1)/n-.012; a = np.linspace(a0, a1, 14); mid = lambda t: abs((t-a0)/(a1-a0)-.5)
        inner = [pol(r0 if mid(t) > .2 else r0+9*k, t) for t in a]; outer = [pol(r1 if mid(t) > .28 else r1-7*k, t) for t in a]; P.append(beam(outer+inner[::-1], z0, z1, 'paint', 2))
        for t in (a0-.012,): P.append(beam([pol(r1+3, t-.05), pol(r1+3, t+.05), pol(r0-3, t+.05), pol(r0-3, t-.05)], z0-2.5, z1+2.5, 'frame', 1.6))
        t = (a0+a1)/2; q = [pol(r1-14*k, s) for s in np.linspace(t-.2, t+.2, 8)]+[pol(r0+15*k, s) for s in np.linspace(t+.2, t-.2, 8)]; P.append(beam(q, z0-1.6, z0+3, 'steel', .7))
        P += [bolt((*pol(r, t+w), z0-.2), (0, 0, -1), 2.2, 1.6, 'steel', 'hex') for w in (-.29, .29) for r in (r0+15*k, r1-14*k)]
    for s in (-1, 1): P.append(beam([(-37.3*k, s*181*k), (37.3*k, s*181*k), (37.3*k, s*190.7*k), (22*k, s*197.5*k), (-22*k, s*197.5*k), (-37.3*k, s*190.7*k)], z0+h*.25, z1-h*.25, 'frame', 1.6))
    return P

def girder(a, b, w, z0, z1, mat='frame'):
    """I-section along a line with stiffeners; the lower flange is what one sees"""
    a, b = Vector((*a, 0)), Vector((*b, 0)); d = (b-a); L = d.length; d /= L; s = Vector((-d.y, d.x, 0)); t = max(3, (z1-z0)*.16)
    box = lambda u0, u1, v0, v1, h0, h1, m, e: bevel(loft('g', [[tuple(a+d*u+s*v+Vector((0, 0, h))) for u, v in ((u0, v0), (u1, v0), (u1, v1), (u0, v1))] for h in (h0, h1)], m), e, 2, 30)
    P = [box(0, L, -w/2, w/2, z0, z0+t, mat, 1), box(0, L, -w/2, w/2, z1-t, z1, mat, 1), box(0, L, -w*.14, w*.14, z0+t-1, z1-t+1, 'paint', .4)]; n = max(2, round(L/60))
    for k in range(1, n): P.append(box(L*k/n-1.8, L*k/n+1.8, -w*.44, w*.44, z0+t-.6, z1-t+.6, mat, .5))
    return P

def stadium(c, a, L, r, n=10):
    """outline of a tank: two half circles of radius r, L apart, turned by a"""
    d = Vector((math.cos(a), math.sin(a))); q = [Vector(c)+d*L/2+Vector(pol(r, a-math.pi/2+math.pi*k/n)) for k in range(n+1)]+[Vector(c)-d*L/2+Vector(pol(r, a+math.pi/2+math.pi*k/n)) for k in range(n+1)]; return [tuple(p) for p in q]
def tank(c, a, L, r, z0, z1, top=None, mat='paint'):
    s = lambda d, z: [(*p, z) for p in stadium(c, a, L, r-d)]; o = loft('tank', [s(20, z0), s(8, z0+7), s(0, z0+24), s(0, z1-26), s(10, z1-6), s(22, z1)], mat); cut(o, loft('c', [s(34, z0-9), s(30, z0+14)], 'dark')); P = [bevel(o, 1.4, 2, 25)]
    # mouth plate with a rim, straps, rungs of vents
    P += [loft('lip', [s(18, z0-3), s(18, z0+3)], 'steel')]; cut(P[-1], loft('c', [s(31, z0-6), s(31, z0+6)], 'steel')); P[-1] = bevel(P[-1], 1.2, 2, 30)
    for z in (z0+48, (z0+z1)/2, z1-48): P.append(bevel(loft('strap', [s(3, z-7), s(-2.6, z-6), s(-2.6, z+6), s(3, z+7)], 'frame'), 1, 2, 30))
    d = Vector((math.cos(a), math.sin(a), 0)); w = Vector((-d.y, d.x, 0))
    for side in (-1, 1):
        for k in range(5): h = z0+66+k*9; m = Vector((*c, h))+w*side*(r+.2); P.append(bevel(loft('slot', [[tuple(m+d*u+Vector((0, 0, v))+w*side*o) for u, v in ((-L*.36-4, -2.4), (L*.36+4, -2.4), (L*.36+4, 2.4), (-L*.36-4, 2.4))] for o in (-2, 1.6)], 'dark'), .6, 1, 30))
    return P

def hangers():
    P = []
    # two long tanks in the side bays, two in the diagonals, one air box in the y bay
    for s in (-1, 1): P += tank((s*471.3, 0), math.pi/2, 122, 80, -1963, -1638)
    P += tank((-268.8, 240), math.radians(45), 124, 87, -1783, -1438)+tank((-256, -256), math.radians(-45), 66, 80, -1776.8, -1481.8)
    for s in (-1, 1): P += [Hz(rr(s*471.3-30, -84+54*k, s*471.3+30, -42+54*k, 6, 4), -1640, -1484, 'frame', 1.6) for k in (0, 1, 2)]
    P += [Hz(rr(-300, 210, -240, 270, 6, 4), -1440, -1316, 'frame', 1.6), Hz(rr(-286, -286, -226, -226, 6, 4), -1484, -1316, 'frame', 1.6)]
    # shields round the diagonal hangers: curved troughs
    for sx in (-1, 1):
        for sy in (-1, 1):
            q = [(365.7, 217.6), (359.4, 247), (249.5, 356.9), (220.1, 363.2), (192.7, 355.6), (173.3, 339.2), (156.9, 319.8), (149.3, 292.4), (155.6, 263), (265.5, 153.1), (294.9, 146.8), (322.3, 154.4), (341.7, 170.8), (358.1, 190.2)]; c = Vector((257.5, 255)); sc = lambda k: [(sx*(c.x+(x-c.x)*k), sy*(c.y+(y-c.y)*k)) for x, y in q]
            o = beam(sc(1), -1897.5, -1807.5, 'paint', 0); cut(o, beam(sc(.86), -1930, -1780, 'dark', 0)); P.append(bevel(o, 1.8, 3, 30))
            for z0, z1 in ((-1900, -1889), (-1816, -1805)): o = beam(sc(1.025), z0, z1, 'frame', 0); cut(o, beam(sc(.9), z0-9, z1+9, 'dark', 0)); P.append(bevel(o, 1.4, 2, 30))
            u = Vector((sx*.7071, sy*.7071, 0)); w = Vector((-u.y, u.x, 0)); m = Vector((sx*c.x, sy*c.y, 0))
            for k in (-1, 1): P.append(bevel(loft('stay', [[tuple(m+w*k*46+u*a+w*b+Vector((0, 0, z))) for a, b in ((-60, -5), (60, -5), (60, 5), (-60, 5))] for z in (-1862, -1846)], 'frame'), 1, 2, 30))
    # air box over the front bay with its duct and flap
    for q, z0, z1, mat in (([(-70, 560), (-70, 375), (-51.8, 325), (51.8, 325), (70, 375), (70, 560)], -1717, -1517, 'paint'), ([(-138.7, 585.5), (-138.7, 474.5), (-102, 400), (102, 400), (138.7, 474.5), (138.7, 585.5)], -1855, -1765, 'frame')): P.append(beam(q, z0, z1, mat, 4))
    o = Wx(ccw([(385, -1836.2), (385, -1728.8), (405, -1720), (565, -1720), (565, -1890), (425, -1890)]), -72.5, 72.5, 'paint', 0); cut(o, Hz(rr(-56, 440, 56, 550, 8, 5), -1900, -1870, 'dark', 0), Hz(rr(-56, 440, 56, 550, 8, 5), -1900, -1866, 'dark', 0)); P.append(bevel(o, 3, 3, 30))
    P += moved([Wx([(445+k*13.4, -1889), (449+k*13.4, -1889), (458+k*13.4, -1874), (454+k*13.4, -1874)], -56.5, 56.5, 'steel', .6) for k in range(7)], Matrix.Identity(4))
    P.append(Wx(ccw([(342.4, -1740), (342.4, -1712.5), (400, -1712.5), (400, -1762.5), (369.9, -1762.5)]), -37.5, 37.5, 'frame', 2.4, 3)); P += [Fy(rr(-60, z, 60, z+5, 2), 320+(0), 326, 'dark', .8) for z in (-1690, -1676, -1662)]
    P += [Hz(ccw([(-148, 470), (-142, 470), (-142, 590), (-148, 590)]), -1848, -1772, 'dark', .6), Hz(ccw([(148, 470), (142, 470), (142, 590), (148, 590)]), -1848, -1772, 'dark', .6), Hz(rr(-50, 380, 50, 550, 8), -1520, -1484, 'frame', 1.6)]
    return P

def grid():
    P = []
    for s in (-1, 1):
        P += girder((-565, s*141.4), (565, s*141.4), 40, -1470, -1420)+girder((s*140, -528), (s*140, 528), 40, -1820, -1770)
        for t in (-1, 1):
            P += girder((s*245, t*95), (s*145, t*95), 20, -1815, -1795)+girder((s*600, t*182.4), (s*425, t*182.4), 17.5, -1815, -1795)+girder((s*425, t*182.4), (s*245, t*95), 17.5, -1815, -1795)
            # falling struts out to the brim, slanted braces up to the lid
            P += [Wx(ccw([(t*335, -1816), (t*370, -1816), (t*560, -1976), (t*595, -1976), (t*595, -2026), (t*560, -2001), (t*362, -1834)]), *span(s, 130.2, 149.8), 'frame', 2, 3), Wx(rr(min(t*563, t*592), -2020, max(t*563, t*592), -1984, 5), *span(s, 128, 152), 'steel', 1.4), sweep([(s*140, t*119, -1778), (s*140, t*409, -1522)], 6.6, 'frame', n=20)]
            P += [lathe([(5, 0), (10, 0), (10, 13), (5, 13)], (s*140, t*(119+290*k), -1778+256*k), (0, t*290, 256), 'steel', 1, 32) for k in (.03, .93)]
        P += [Hz(ccw([(s*205, -87.3), (s*205, 87.3), (s*232.5, 72.8), (s*240, 60), (s*240, -60), (s*232.5, -72.8)]), -1809.9, -1799.9, 'paint', 1.6, 2)]
        # hangers of the rings: flat bars that bend out to the side walls
        q = [(135, -1317.5), (135, -1630), (172.5, -1737.5), (182.5, -1750), (580, -1750), (580, -1744.6), (185, -1744.6), (177.5, -1735), (141, -1629), (141, -1317.5)]; P.append(Fy(ccw([(s*x, z) for x, z in q]), -13.2, 14.3, 'frame', 1.2, 2)); P += [bolt((s*x, y, -1750), (0, 0, -1), 3, 2, 'steel', 'hex') for x in (250, 330, 560) for y in (-6, 7)]
    # rods that carry both rings
    for r, z in ((165, -1622), (211, -1726)): P += [sweep([(*pol(r, a), z), (*pol(r, a), -1322)], 3.2, 'steel', n=14) for a in np.radians((45, 135, 225, 315))]
    return P

def pipes():
    P = []
    for s in (1, -1):   # each comes out of a side tank, runs along y and turns outwards
        q = bent([(s*453.2, -s*73.2, -1940), (s*453.2, -s*73.2, -2080.7), (s*453.2, s*121.8, -2080.7), (s*615, s*121.8, -2080.7)], 44, 10); P.append(sweep(q, 23.2, 'steel', n=40))
        for p, d in (((453.2*s, -73.2*s, -1966), (0, 0, 1)), ((453.2*s, -73.2*s, -2030), (0, 0, 1)), ((453.2*s, -18*s, -2080.7), (0, 1, 0)), ((453.2*s, 66*s, -2080.7), (0, 1, 0)), ((506*s, 121.8*s, -2080.7), (1, 0, 0)), ((604*s, 121.8*s, -2080.7), (1, 0, 0))): P.append(lathe([(21, -6), (29, -6), (30, -5), (30, -1), (28.4, -.4), (28.4, .4), (30, 1), (30, 5), (29, 6), (21, 6)], p, d, 'frame', .7, 48))
        P += [Hz(rr(453.2*s-5, 24*s-9, 453.2*s+5, 24*s+9, 2), -2060, -1955, 'frame', 1), Hz(rr(555*s-9, 121.8*s-5, 555*s+9, 121.8*s+5, 2), -2060, -1866, 'frame', 1)]
    return P

def ceiling(): return join('berg_ceiling', flat([dome(), rim(), ring_girder(1, -1635.6, -1618), ring_girder(1.2817, -1743.1, -1720.5), hangers(), grid(), pipes()]))
CEIL_S = [('column', [pol(420, a) for a in np.linspace(0, 2*math.pi, 12, endpoint=False)], -1326, -1310), ((-160, -528, -1820), (-120, 528, -1770)), ((120, -528, -1820), (160, 528, -1770)), ((-139, 340, -1890), (139, 586, -1517))]+[((x-80, -141, -1963), (x+80, 141, -1638)) for x in (-471, 471)]+[
    ((-477, -145, -2104), (-430, 96, -1950)), ((430, -96, -2104), (477, 145, -1950))]
