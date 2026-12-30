# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""New models for the Phobos labs of Resurrection of Evil: the work lift with its yellow corners and folding arm, and the ropeway: cabin, sliding doors, the arm
that carries it and the head that runs on the rope"""
from digs import *
import cabin, furniture, plant

def along(path, prof, m, e=.3, segs=3, angle=30):
    """solid that follows a flat path: path [(x, y, nx, ny)...] with the outward direction at each point, prof [(outwards, z)...]"""
    return bevel(loft('along', [[(x+nx*d, y+ny*d, z) for d, z in prof] for x, y, nx, ny in path], m), e, segs, angle)
def turn(sx, sy, cx, cy, y0, x1, n=14):
    """from (cx, y0) up to the corner round (cx, cy) and across to x1; the distance outwards counts from the corner's centre"""
    A = [k/n*math.pi/2 for k in range(n+1)]; q = [(cx, y0, 1, 0)]+[(cx, cy, math.cos(a), math.sin(a)) for a in A]+[(x1, cy, 0, 1)]; return [(sx*x, sy*y, sx*nx, sy*ny) for x, y, nx, ny in q]
def bent(pts, r, n=8):
    """bent pipe: straight pieces, every corner an arc-like curve that starts r before it"""
    V = [Vector(p) for p in pts]; out = [V[0]]
    for a, p, b in zip(V, V[1:], V[2:]):
        u, v = a-p, b-p; d = min(r, u.length*.49, v.length*.49); s, e = p+u.normalized()*d, p+v.normalized()*d; k = .55; c1, c2 = s.lerp(p, k), e.lerp(p, k)
        out += [s*(1-t)**3+c1*3*t*(1-t)**2+c2*3*t*t*(1-t)+e*t**3 for t in (i/n for i in range(n+1))]
    return out+[V[-1]]
def rail(pts, r=.95, n=20): return sweep(bent(pts, 5.5), r, 'steel', n=n)
def repaint(o, **to):
    """parts of a finished model in other slots: repaint(o, paint='frame')"""
    for p in o.data.polygons: p.material_index = MATS.index(to.get(MATS[p.material_index], MATS[p.material_index]))
    return o

# --- work lift -------------------------------------------------------------------------------------------------------------------------------------------
def lift_arm():
    """yoke of the folding arm: a knuckle with ribbed middle, two box links up to the platform"""
    c = (0, 8, -65.2); P = [lathe([(.01, -33.4), (8.2, -33.4), (9.2, -32.4), (11.6, -25.8), (11.6, -12.2), (11, -11.4), (11, 11.4), (11.6, 12.2), (11.6, 25.8), (9.2, 32.4), (8.2, 33.4), (.01, 33.4)], c, X, 'accent', .35, 96)]
    P += [lathe([(10.6, x-.55), (11.55, x-.4), (11.55, x+.4), (10.6, x+.55)], c, X, 'dark', .12, 96) for x in np.arange(-10, 10.1, 2)]
    for s in (-1, 1):
        a = (s, 0, 0); P += [lathe([(.01, 32.8), (5.6, 32.8), (5.6, 34), (5, 34.4), (.01, 34.4)], c, a, 'steel', .25, 72), lathe([(.01, 34), (3.6, 34), (3.6, 34.9), (.01, 34.9)], c, a, 'frame', .25, 6)]
        P += [lathe([(11.2, x), (12.1, x+.2), (12.1, x+1.6), (11.2, x+1.8)], c, a, 'steel', .2, 96) for x in (12.4, 23.6)]
        q = [(-29.1, -5.4), (-18.8, .1), (1.2, -37.9), (13.2, -57), (8, -66), (-3, -63.5), (-9.2, -43)]
        link = Wx(ccw(q), *sorted((s*16, s*25.3)), 'accent', 0); M = plane((s*25.3, -13.9, -21.8), (0, .481*s, -.877*s), (0, .877, .481))
        w = moved([Hz(rr(-14, -3, 13, 3, 1.6), -1.4, 3, 'dark', 0)], M); cut(link, *w); P += [bevel(link, .7, 3, 28)]+moved([Hz(rr(-13, -2, 12, 2, 1.1), -1.8, -.7, 'frame', .4, 3)]+[bolt((x, 0, -.75), Z, .7, .45, 'steel', 'hex') for x in (-11, 10)], M)
        P += [Hz(rr(*sorted((s*14.6, s*26.8))[:1], -31.5, sorted((s*14.6, s*26.8))[1], -16.4, 1.2), -9.4, -7.6, 'frame', .35, 3)]+[bolt((s*x, y, -9.4), (0, 0, -1), .75, .5, 'steel', 'hex') for x in (15.9, 25.6) for y in (-30.2, -17.8)]
    # web between the links with an inspection lid, ram that lifts the platform
    web = Wx([(-9.6, -47), (-4.7, -39.6), (.6, -38.4), (8, -56), (2, -62)], -16.4, 16.4, 'accent', .6, 3); P += [web]
    M = plane((0, -9.9, -46.2), (1, 0, 0), (0, 7.4, 11.1)); P += moved([Hz(rr(-9, -9, 9, 2.4, 1.6), -2, 1.1, 'frame', .5, 3), lathe([(.01, .8), (3.6, .8), (3.6, 1.9), (2.6, 2.4), (.01, 2.4)], (0, -3.4, 0), Z, 'dark', .3, 64)]+[bolt((x, y, 1.05), Z, .6, .4, 'steel', 'hex') for x in (-7.4, 7.4) for y in (-7.4, .9)], plane((0, -8.7, -47.6), (1, 0, 0), (0, 5.2, 8)))
    a, b = Vector((0, 3.2, -52)), Vector((0, -13, -8)); d = (b-a).normalized(); P += [lathe([(.01, 0), (4, 0), (4, 27), (3.4, 27.8), (3.4, 28.6), (.01, 28.6)], a, d, 'frame', .35, 64), lathe([(.01, 28), (2, 28), (2, 45.5), (.01, 45.5)], a, d, 'steel', .15, 56), Wx([(-18, -7.6), (-8, -7.6), (-10.6, -12.8), (-14.6, -12.8)], -3.6, 3.6, 'frame', .4, 3)]
    P += [sweep(smooth([(s*4.6, 1, -46), (s*5.4, -3, -36), (s*4.8, -9, -24), (s*6.4, -9, -14), (s*7, -6, -7.6)], 6), .75, 'rubber', n=14) for s in (-1, 1)]
    return P
def lift_deck():
    base = Hz(rr(-53.9, -61, 53.7, 61.6, 1), -8.3, -5, 'frame', .9, 3); core = Hz(rr(-51.4, -58.4, 51.4, 59, 1), -5.4, 4.6, 'frame', 0); top = Hz(rr(-53.9, -61, 53.7, 61.6, 1), 3.9, 6.7, 'frame', .8, 3); P = [base, bevel(core, .2, 2), top]
    P += [Hz(rr(x-1.4, y-1.4, x+1.4, y+1.4, .3), -5.2, 4.2, 'frame', .25, 2) for x in np.linspace(-24, 24, 5) for y in (60, -59.6)]
    # deck plates with open joints, a lid in the middle with two sunk pull rings, grip strips where one steps on
    X_, Y_ = (-43.6, -21, 21, 43.6), (-45.4, -20.6, 20.6, 57.4)
    for i in range(3):
        for j in range(3):
            q = rr(X_[i]+.35, Y_[j]+.35, X_[i+1]-.35, Y_[j+1]-.35, .7); mid = (i, j) == (1, 1); o = Hz(q, 6.2, 7.2, 'frame' if mid else 'dark', 0)
            if mid: cut(o, Hz(rr(-16.6, -16.2, 16.6, 16.2, 1.4), 6.95, 9, 'dark', 0), *[Hz(rr(-3.4, y-1.9, 3.4, y+1.9, 1.7), 6, 9, 'dark', 0) for y in (-11.6, 11.6)]); P += [sweep([(1.9*math.cos(a), y+1.25*math.sin(a), 6.7) for a in np.linspace(0, 2*math.pi, 33)], .3, 'steel', n=10) for y in (-11.6, 11.6)]
            P.append(bevel(o, .15, 2, 40)); P += [bolt((x, y, 7.15), Z, .6, .16, 'steel', 'socket') for x in (X_[i]+2, X_[i+1]-2) for y in (Y_[j]+2, Y_[j+1]-2) if (i, j, x > 0, y > 0) != (0, 2, False, True)]
    P += [Hz(rr(-17+k*3.1, y-3.4, -15.4+k*3.1, y+3.4, .7), 7, 7.55, 'frame', .2, 2) for y in (45,) for k in range(12)]
    P += [Hz(rr(*sorted((s*44.2, s*52.4))[:1], -33.6, sorted((s*44.2, s*52.4))[1], 30.4, .7), 6.3, 7.3, 'paint', .25, 2) for s in (-1, 1)]+[Hz(rr(-24, 57.9, 24, 60.6, .6), 6.3, 7.3, 'paint', .25, 2)]
    return P
def lift():
    P = lift_deck()+lift_arm(); arc = lambda: [(4.4, 14.1)]+[(4.6+6.2*math.cos(a)**.8, 5.2+8.9*math.sin(a)**.9) for a in np.linspace(math.pi/2, 0, 9)[1:-1]]+[(10.8, 5.2), (10.8, -4), (10.2, -4.6), (4.4, -4.6)]
    for sx in (-1, 1):
        for sy, cy, y0 in ((1, 54.9, 31.4), (-1, 58.6, 34.7)):
            path = turn(sx, sy, 45, cy, y0, 28.2); bump = along(path, arc(), 'paint', 0)
            # joint lines, pockets for the forks, round plug on the corner
            gap = [Wx([(sy*(y0+9), -9), (sy*(y0+9.7), -9), (sy*(y0+9.7), 20), (sy*(y0+9), 20)][::sy], *sorted((sx*53.2, sx*60)), 'dark', 0), Fy([(sx*37.6, -9), (sx*38.3, -9), (sx*38.3, 20), (sx*37.6, 20)][::sx], *sorted((sy*(cy+8), sy*(cy+15))), 'dark', 0)]
            cut(bump, *gap, Fy(rr(sx*32.6-2.6, .4, sx*32.6+2.6, 3.6, .7), *sorted((sy*(cy+8.6), sy*(cy+15))), 'dark', 0)); P.append(bevel(bump, .4, 3, 35))
            P += [along(path, [(3.9, 14.7), (4.7, 14.2), (4.7, 0), (-2, 0), (-2, 11.4), (1.4, 14.7)][::-1], 'frame', .35), Fy([(sx*x, z) for x, z in ((25, 0), (28.6, 0), (28.6, 12.4), (25, 12.4))][::sx], *sorted((sy*(cy+3.6), sy*(cy+11.3))), 'frame', .5, 3), Fy([(sx*x, z) for x, z in ((25, 0), (28.6, 0), (28.6, 14.8), (25, 14.8))][::sx], *sorted((sy*(cy+3.6), sy*(cy+8.2))), 'frame', .5, 3)]
            d = Vector((sx*.94, sy*.342, 0)).normalized(); o = Vector((sx*45, sy*cy, 0))+d*10.6+Vector((0, 0, .4)); P += [lathe([(.01, 0), (3.4, 0), (3.4, .5), (2.9, .9), (.01, .9)], o, d, 'rubber', .2, 56)]
            P += [bolt((sx*55.65, sy*(y0+t), 2), (sx, 0, 0), .8, .45, 'steel', 'hex') for t in (3, 14)]
        # side boxes with a lit middle
        a, b = sorted((sx*51.2, sx*55.9)); side = Wx(rr(-50.8, -4.8, 51.4, 3.6, .8), a, b, 'frame', 0); cut(side, Wx(rr(-11.2, -3.6, 11.8, 2.6, .8), *sorted((sx*53.9, sx*60)), 'dark', 0), *[Wx(rr(y-8, -2.4, y+8, 1.2, .6), *sorted((sx*55.2, sx*60)), 'dark', 0) for y in (-24.6, 25)])
        P += [bevel(side, .5, 3, 30), Wx(rr(-10.6, -3.1, 11.2, 2.1, .6), *sorted((sx*53.4, sx*54.5)), 'lamp', .3, 2)]+[Wx(rr(y-.3, -3.8, y+.3, 2.8, .1), *sorted((sx*54.2, sx*55.4)), 'steel', .12, 1) for y in (-5, .3, 5.6)]+[Wx(rr(y-7, -2+k*1.3, y+7, -1.4+k*1.3, .2), *sorted((sx*55, sx*55.6)), 'frame', .12, 1) for y in (-24.6, 25) for k in range(3)]
    # working lamp across the front
    prof = [(-59.6, -1.2), (-65.6, -.6), (-68.3, .3), (-72.6, 10.1), (-69.3, 13.7), (-59.6, 15)]; M = plane((0, -68.3, .3), (1, 0, 0), (0, -4.3, 9.8)); box = Wx(ccw(prof), -25.8, 25.6, 'dark', 0); cut(box, *moved([Hz(rr(-22.6, 1.8, 22.4, 9.4, 1), -1.8, 4, 'dark', 0)], M))
    P += [bevel(box, .6, 3, 25)]+moved([Hz(rr(-22, 2.3, 21.8, 8.9, .8), -2.2, -.9, 'lamp', .3, 2)]+[Hz(rr(x-.35, 1.4, x+.35, 9.8, .1), -.6, .5, 'steel', .15, 2) for x in (-11.2, 0, 11.2)]+[bolt((x, y, 0), Z, .5, .35, 'steel', 'socket') for x in (-24.2, 24) for y in (1.8, 9.2)], M)
    P += [Wx([(-60, 14.4), (-60, 15.6), (-67.6, 14.7), (-70.4, 13.7), (-69.6, 12.8)], x-1.3, x+1.3, 'frame', .3, 3) for x in (-19, 19)]
    # rails: low one round three sides, tall hoops front and back
    for s in (-1, 1): P += [rail([(s*43.8, -30, 6), (s*43.8, -30, 44.5), (s*43.8, -49, 44.5), (s*17, -49, 44.5), (s*17, -49, 6)])]
    P += [rail([(-43.8, 34.8, 6), (-43.8, 34.8, 44.5), (-43.8, 53.8, 44.5), (43.8, 53.8, 44.5), (43.8, 34.8, 44.5), (43.8, 34.8, 6)]), rail([(0, 53.8, 6), (0, 53.8, 44.4)])]
    P += [rail([(-36.2, y, 6), (-36.2, y, 78.7), (36.2, y, 78.7), (36.2, y, 6)]) for y in (-49, 53.8)]
    feet = [(s*x, y) for s in (-1, 1) for x, y in ((43.8, -30), (17, -49), (36.2, -49), (43.8, 34.8), (36.2, 53.8))]+[(0, 53.8)]
    P += [lathe([(.01, 6.4), (2.2, 6.4), (2.2, 7.7), (1.5, 8.2), (1.5, 9.4), (.01, 9.4)], (x, y, 0), Z, 'frame', .2, 40) for x, y in feet]+[lathe([(.8, -1.1), (1.35, -1.1), (1.35, 1.1), (.8, 1.1)], (s*36.2, y, 44.5), X if y > 0 else Z, 'frame', .2, 32) for s in (-1, 1) for y in (-49, 53.8)]
    # console with its screen, alarm lamp below
    S_ = lambda k, z=None: Matrix.Diagonal((k, k, z or k, 1)); P += moved([repaint(cabin.stand(), paint='frame')], T(0, -46.5, 10.1) @ R(180, 'Z') @ S_(.95, .9))+moved([repaint(furniture.flat_monitor(), paint='frame', accent='paint')], SCREEN)+moved([repaint(plant.alarm_light(), paint='frame')], T(0, -50.7, -7.6) @ S_(.94))
    P += [sweep(smooth([(8, -57, 13), (12, -57.6, 9), (15.6, -58.4, 8.2), (22.6, -58, 8), (25.4, -58.6, 7)], 6), .6, 'rubber', n=12)]
    P += [Hz(rr(-4, -56, 4, -50.2, .8), 51.4, 56.4, 'frame', .3, 2)]
    return join('p_lift', flat(P))
SCREEN = T(0, -49.1, 54.3) @ R(15, 'X') @ R(180, 'Z') @ Matrix.Scale(.475, 4) @ T(0, 4.1, 0)
def lift_screen(): p = [tuple(SCREEN @ Vector(c)) for c in ((-24, -4.13, -17.9), (24, -4.13, -17.9), (24, -4.13, 17.9), (-24, -4.13, 17.9))]; yield ('textures/common/entitygui', *p, ((0, 0), (1, 0), (1, 1), (0, 1)))
LIFT = [((-54, -61, -8.3), (54, 61.6, 7.2)), ((-56, -70, -4.6), (56, -61, 14)), ((-56, 31, -4.6), (-43, 66, 14)), ((43, 31, -4.6), (56, 66, 14)), ((-56, -61, -4.6), (-43, -34.6, 14)), ((43, -61, -4.6), (56, -34.6, 14)), ((-26, -72.6, -1.2), (26, -61, 15)), ((-21, -61.8, 7), (21, -46.5, 14.4)), ((-13, -61, 14.4), (13, -47, 65)), ((-45, 52.8, 7), (45, 54.8, 45.5)), ((-37, 52.8, 45.5), (37, 54.8, 79.7)), ((-45, -50, 7), (-16, -48, 45.5)), ((16, -50, 7), (45, -48, 45.5)), ((-37, -50, 45.5), (37, -48, 79.7)),
    ((-45, -49, 7), (-43, -29, 45.5)), ((43, -49, 7), (45, -29, 45.5)), ((-45, 34, 7), (-43, 54, 45.5)), ((43, 34, 7), (45, 54, 45.5)), ((-26, -29, -38), (26, 6, -8)), ((-34, -3.5, -76.7), (34, 19.6, -38))]

# --- cabin of the ropeway ---------------------------------------------------------------------------------------------------------------------------------
from scipy.interpolate import PchipInterpolator
class Side:
    """half width and half length of the cabin's skin at a height: straight below the belt and in the roof, one smooth curve along the windows"""
    def __init__(s, P): s.P = P; s.f = PchipInterpolator([p[0] for p in P], [p[1:] for p in P])
    def at(s, z):
        i = next((i for i, (a, b) in enumerate(zip(s.P, s.P[1:])) if z <= b[0]), len(s.P)-2); a, b = s.P[i:i+2]
        if -17 <= a[0] and b[0] < 54.1: return tuple(float(v) for v in s.f(z))
        t = (z-a[0])/(b[0]-a[0]); return tuple(u+(v-u)*t for u, v in zip(a[1:], b[1:]))
    def x(s, z): return s.at(z)[0]
    def y(s, z): return s.at(z)[1]
OUT = Side([(-59.6, 26, 93.3), (-54.4, 37.6, 101.6), (-23.5, 55.8, 109.8), (-17, 55.8, 109.8), (1.5, 54.7, 106.2), (17.6, 52.1, 100.5), (32.3, 48.9, 94), (46.9, 44.2, 86.9), (54, 41.5, 83), (66, 29, 60)])
IN = Side([(-57.3, 23, 83.9), (-52.7, 33.1, 91.5), (-24.8, 49.3, 98.8), (-16.9, 50.2, 104.2), (1.5, 49.1, 100.6), (17.6, 46.5, 95), (32.3, 43.3, 88.5), (46.9, 38.6, 81.6), (50, 35, 75), (60, 25, 54)])
def skin(name, S, Z, r, m): return loft(name, [[(x, y, z) for x, y in rr(-S.x(z), -S.y(z), S.x(z), S.y(z), r(z), 10)] for z in Z], m)
SIDE_WIN = [(48.6, -14.6), (102.2, -14.6), (99.6, 1.5), (93.8, 17.6), (87.4, 32.3), (79.6, 47), (38.4, 47), (41, 32.3), (43.6, 17.6), (46, 1.5)]
MID_WIN = [(-39.8, -14.6), (39.8, -14.6), (38.6, 1.5), (36.6, 17.6), (33.8, 32.3), (28, 47), (-28, 47), (-33.8, 32.3), (-36.6, 17.6), (-38.6, 1.5)]
DOORWAY = [(-34, -54.2), (34, -54.2), (44, -23.5), (44, -14), (42.1, 2), (39.9, 17.6), (37, 32.3), (32, 48.8), (-32, 48.8), (-37, 32.3), (-39.9, 17.6), (-42.1, 2), (-44, -14), (-44, -23.5)]
END_WIN = [(-46.4, -14.6), (46.4, -14.6), (47.2, -6), (47, 1.5), (45, 17.6), (42.2, 32.3), (37.6, 47), (-37.6, 47), (-42.2, 32.3), (-45, 17.6), (-47, 1.5), (-47.2, -6)]
def dense(q, step=3):
    out = []
    for a, b in zip(q, q[1:]+q[:1]):
        k = max(1, int(math.dist(a, b)/step)); out += [(a[0]+(b[0]-a[0])*i/k, a[1]+(b[1]-a[1])*i/k) for i in range(k)]
    return out
def loop(pts, r, m, n=10): return sweep(pts, r, m, closed=True, n=n)
def shell():
    zs = [-59.6, -58.8, -54.4, -23.5, -17]+[float(z) for z in np.linspace(-13, 50, 18)]+[54, 65, 66]; o = skin('cabin', OUT, zs, lambda z: 9 if z < 55 else 7, 'paint')
    hole = skin('room', IN, [-57.3, -52.7, -24.8, -16.9]+[float(z) for z in np.linspace(-12, 46.9, 16)]+[50, 60], lambda z: 5.5, 'paint'); cut(o, hole)
    W = [Wx(soft_(SIDE_WIN, 4.5), 30, 70, 'paint', 0), Wx(soft_([(-y, z) for y, z in SIDE_WIN], 4.5), 30, 70, 'paint', 0), Wx(soft_(DOORWAY, 2.5), 28, 70, 'paint', 0), Wx(soft_(MID_WIN, 4.5), -70, -30, 'paint', 0)]+[Wx(soft_([(s*y, z) for y, z in SIDE_WIN], 4.5), -70, -30, 'paint', 0) for s in (-1, 1)]+[Fy(soft_(END_WIN, 5), *sorted((s*70, s*120)), 'paint', 0) for s in (-1, 1)]
    # louvres low on the corners, seam between the skirt and the window band
    slot = lambda s, t: [Wx([(t*a, z), (t*b, z), (t*b, z+1.5), (t*a, z+1.5)], *sorted((s*(OUT.x(z+.7)-1.1), s*70)), 'dark', 0) for a, b, z in ((70, 92, -33), (74, 96, -37), (78, 100, -41))]
    for q in W: cut(o, q)
    cut(o, *[c for s in (-1, 1) for t in (-1, 1) for c in slot(s, t)]); P = [bevel(o, .45, 2, 32)]
    # seals round the panes
    for q, s in ((SIDE_WIN, 1), ([(-y, z) for y, z in SIDE_WIN], 1), (MID_WIN, -1), (SIDE_WIN, -1), ([(-y, z) for y, z in SIDE_WIN], -1)): P += [loop([(s*(OUT.x(z)-1.2), y, z) for y, z in dense(inset(ccw(soft_(q, 4.5)), .3))], .95, 'rubber'), loop([(s*(IN.x(z)+.6), y, z) for y, z in dense(inset(ccw(soft_(q, 4.5)), .2))], .6, 'rubber', 8)]
    for s in (-1, 1): P += [loop([(x, s*(OUT.y(z)-1.2), z) for x, z in dense(inset(ccw(soft_(END_WIN, 5)), .3))], .95, 'rubber'), loop([(x, s*(IN.y(z)+.5), z) for x, z in dense(inset(ccw(soft_(END_WIN, 5)), .2))], .6, 'rubber', 8)]
    # worn rubbing strip at the belt, open at the doorway
    r = 9; X0, Y0 = 55.8, 109.8; A = np.linspace(0, math.pi/2, 9); quarter = lambda sx, sy: [(sx*(X0-r+r*math.cos(a)), sy*(Y0-r+r*math.sin(a)), sx*math.cos(a), sy*math.sin(a)) for a in A]
    path = [(X0, 47, 1, 0)]+quarter(1, 1)+quarter(-1, 1)[::-1]+quarter(-1, -1)+quarter(1, -1)[::-1]+[(X0, -47, 1, 0)]; P += [along(path, [(-.8, -22.4), (.9, -21.9), (1.2, -20.9), (1.2, -19.9), (.9, -18.9), (-.8, -18.4)], 'steel', .2, 2)]
    P += [bolt((-57, y, -20.4), (-1, 0, 0), .8, .35, 'steel', 'socket') for y in (-88, -44, 0, 44, 88)]
    # doorway frame: seal, sill plate, rail that the leaves hang from
    P += [sweep([(OUT.x(z)-2.6, y, z) for y, z in dense(inset(ccw(soft_(DOORWAY, 2.5)), .25))], 1.0, 'rubber', closed=True, n=10), Hz(rr(29, -33, 40, 33, 1), -55.2, -53.7, 'steel', .3, 2)]+[Hz(rr(38.2, y-1.4, 39.4, y+1.4, .5), -54, -53.4, 'dark', .1, 1) for y in range(-28, 29, 8)]
    # both ends: raised apron with the lamp, vents on either side
    for s in (-1, 1):
        M = plane((0, s*101.6, -54.4), (-s, 0, 0), (0, s*8.2, 30.9)); ap = [(-41, 31), (-39, 23.6), (-24, 21.4), (-18.4, 11), (-12.6, 1.6), (12.6, 1.6), (18.4, 11), (24, 21.4), (39, 23.6), (41, 31)]; a = Hz(soft_(ap, 2.4), -.6, 1.3, 'frame', 0)
        cut(a, *[Hz([(t*(x), 24.4), (t*(x+1.6), 24.4), (t*(x+4), 28), (t*(x+2.4), 28)][::t], .3, 5, 'dark', 0) for t in (-1, 1) for x in (8, 11.4, 14.8)], Hz([(4.8*math.cos(k), 20+4.8*math.sin(k)) for k in np.linspace(0, 2*math.pi, 48, endpoint=False)], -.2, 5, 'dark', 0)); P += moved([bevel(a, .4, 3, 30)], M)
        P += moved([lathe([(3.4, .1), (4.7, .1), (4.7, 1.8), (4.2, 2.2), (3.6, 2.2), (3.4, 1.6)], (0, 20, 0), Z, 'steel', .15, 64), lathe([(.01, -.3), (3.6, -.3), (3.6, .9), (2.4, 1.5), (.01, 1.75)], (0, 20, 0), Z, 'lamp', .1, 48)]+[bolt((x, y, 1.25), Z, .7, .35, 'steel', 'socket') for x, y in ((-36, 27.4), (36, 27.4), (-9, 4.6), (9, 4.6), (-7, 13), (7, 13))], M)
        P += moved([Hz(rr(t*32-9+k*1.4*t, 6+k*4, t*32+9-abs(k)*.2+k*1.4*t, 7.4+k*4, .6), -.5, .35, 'dark', .1, 1) for t in (-1, 1) for k in range(3)], M)
    # roof: lit slot over each side, ribs, hatch, four pads for the arm
    for s in (-1, 1):
        M = plane((s*41.5, 0, 54), (0, s, 0), (-s*12.5, 0, 12)); h = Hz(soft_([(-17, 2.6), (17, 2.6), (13.4, 13), (-13.4, 13)], 1.8), -.8, 1.5, 'frame', 0); cut(h, Hz(rr(-11.6, 5, 11.6, 10.2, 2.5), .2, 5, 'dark', 0)); P += moved([bevel(h, .4, 3, 30), Hz(rr(-10.6, 5.9, 10.6, 9.3, 1.6), -.2, .95, 'lamp', .3, 3)], M)
        P += [Hz(rr(-24, s*y-1.6, 24, s*y+1.6, 1.5), 65.5, 67, 'paint', .5, 3) for y in (31, 39)]
    P += [Hz(rr(-13, -11, 13, 11, 2), 65.5, 67.2, 'frame', .5, 3), Hz(rr(-4, 8.6, 4, 12.4, .8), 66, 67.9, 'steel', .3, 2)]
    return P
def room():
    """floor plates, ceiling, hand rails and lower wall panels"""
    P = [Hz(rr(-32.6, -90.6, 32.6, 90.6, 2), -57.6, -55, 'dark', 0)]; ys = (-89.6, -53, -17.8, 17.8, 53, 89.6)
    for i, y in enumerate(ys[:-1]):
        for x0, x1 in ((-31.8, -.2), (.2, 31.8)):
            P.append(Hz(rr(x0+.15, y+.35, x1-.15, ys[i+1]-.35, .8), -55.4, -54, 'frame', .2, 2)); P += [bolt((x, v, -54.05), Z, .8, .22, 'steel', 'socket') for x in (x0+2.6, x1-2.6) for v in (y+3, ys[i+1]-3) if (i, x > 10, v < 20) != (2, True, False)]
            if i in (1, 3): P += [Hz(rr((x0+x1)/2-10+k*4.4, y+14, (x0+x1)/2-8.4+k*4.4, y+22, .7), -54.1, -53.65, 'frame', .15, 1) for k in range(5)]
    P += [Hz(rr(-31.6, -67, 31.6, 67.8, 3), 53.6, 56, 'frame', .5, 3), Hz(rr(-27.6, -62, 27.6, 62.8, 3), 53.3, 54.4, 'accent', .5, 3)]+[Hz(rr(-23.6, y-1.2, -9.4, y+1.2, 1.1), 52.7, 54, 'accent', .5, 3) for y in np.linspace(-54, 54, 13)]+[Hz(rr(9.4, y-1.2, 23.6, y+1.2, 1.1), 52.7, 54, 'accent', .5, 3) for y in np.linspace(-54, 54, 13)]
    # twin tubes in a tray along the middle
    P += [loft('tray', [[(x*k, y, z) for x, y in rr(-7.2, -62, 7.2, 62, 2)] for z, k in ((55, 1), (52.8, 1), (51.4, .86))], 'frame')]
    for s in (-1, 1): P += [lathe([(.01, 17), (1.9, 17), (1.9, 57), (.01, 57)], (0, 0, 50), (0, s, 0), 'lamp', .4, 32), lathe([(.01, 11.6), (2.6, 11.6), (2.6, 17.6), (.01, 17.6)], (0, 0, 50), (0, s, 0), 'dark', .4, 32), lathe([(.01, 56.4), (2.6, 56.4), (2.6, 60), (.01, 60)], (0, 0, 50), (0, s, 0), 'dark', .4, 32)]+[sweep([(3*math.cos(a), s*y, 50.8-3*math.sin(a)) for a in np.linspace(0, math.pi, 17)], .3, 'steel', n=8) for y in (27, 37, 47)]
    P += [Hz(rr(-3.6, -8, 3.6, 8, 1), 48.6, 52, 'frame', .6, 3)]
    for s in (-1, 1):
        P += [sweep(bent([(s*33.4, -75.6, 57), (s*33.4, -75.6, 41.8), (s*33.4, 75.6, 41.8), (s*33.4, 75.6, 57)], 4), 1.0, 'steel', n=18)]+[lathe([(.01, 0), (.8, 0), (.8, 14.4), (.01, 14.4)], (s*33.4, y, 42), Z, 'steel', .1, 20) for y in (-19.6, 19.6, -58)]+[Hz(rr(s*33.4-1.6, y-1.6, s*33.4+1.6, y+1.6, .6), 40.2, 43.4, 'frame', .4, 3) for y in (-19.6, 19.6, -58)]
    # wall panels under the windows, a grab bar on the closed side
    M = lambda s: plane((s*32.9, 0, -52.6), (0, -s, 0), (s*16.4, 0, 28.6)); P += moved([Hz(rr(a, 3, b, 29.5, 2.2), -1.2, .9, 'frame', .5, 3) for a, b in ((8, 47), (-31, 6), (-60, -33))]+[Hz(rr(a, 13, b, 19, 1.6), .5, 1.7, 'accent', .4, 3) for a, b in ((11, 44), (-28, 3), (-57, -36))]+[bolt((x, y, .85), Z, .7, .35, 'steel', 'socket') for x in (10.4, 44.6, -28.6, 3.6) for y in (5.6, 27)], M(-1))
    for a, b in ((-60, -46), (46, 53)): P += moved([Hz(rr(a, 3, b, 29.5, 2), -1.2, .9, 'frame', .5, 3)], M(1))
    return P
def bench():
    """seat for two at the closed end"""
    P = [bevel(hull('base', [(t*x, y, z) for t in (-1, 1) for x, y, z in ((29, -88, -54.6), (29, -72, -54.6), (38, -92, -38), (38, -66.2, -38), (38.6, -92, -34.4), (38.6, -65.4, -34.4))], 'frame'), .7, 3, 25)]
    M = plane((0, -72, -54), (-1, 0, 0), (0, 5.6, 15)); MB = lambda x: plane((x, -90.4, -30.4), (-1, 0, 0), (0, -6.6, 26))
    P += [Wx([(-91.6, -35.4), (-66.6, -35.4), (-66.6, -25), (-85.4, -24), (-91.6, -28)], *sorted((s*38.4, s*45.8)), 'frame', .9, 4) for s in (-1, 1)]+[Wx([(-89, -25.4), (-66.8, -25.4), (-66.4, -23.4), (-68, -22.4), (-87, -21.4)], *sorted((s*38.8, s*45.4)), 'rubber', .7, 4) for s in (-1, 1)]
    P += [bevel(hull('rear', [(t*x, y, z) for t in (-1, 1) for x, y, z in ((36, -91.4, -44), (36, -84, -44), (45, -97.4, -28), (45, -86, -28))], 'frame'), .6, 3, 25)]
    for s in (-1, 1):
        pl = Hz(rr(s*18.6-14, 3.4, s*18.6+14, 12.6, 1.4), -.6, .7, 'dark', 0); cut(pl, *[Hz([(s*18.6-9+k*3.6+(j % 2)*1.8+.62*math.cos(a), 5.6+j*2.4+.62*math.sin(a)) for a in np.linspace(0, 2*math.pi, 16, endpoint=False)], 0, 3, 'dark', 0) for k in range(5) for j in range(3)]); P += moved([bevel(pl, .25, 2, 35)], M)
        # cushion in three quilted parts, back with a shoulder pad and head bolster
        P += [bevel(loft('cushion', [[(x, y, z) for x, y in rr(s*20-w, y0+d, s*20+w, y1-d, 3, 6)] for z, w, d in ((-35, 17, .6), (-33, 17.6, 0), (-31.4, 17.2, .5), (-30.5, 15.4, 2.2))], 'rubber'), .4, 3, 25) for y0, y1 in ((-87.4, -77), (-76.8, -65))]
        back = [Hz(rr(-14.6, -3, 14.6, 25.6, 5), -3, -.4, 'frame', .8, 4)]+[bevel(loft('pad', [[(x, y, z) for x, y in rr(-w+d, a+d, w-d, b-d, r, 6)] for z, d in ((-1, .3), (1.2, 0), (2.6, .8), (3.3, 2.4))], 'rubber'), .4, 3, 25) for a, b, w, r in ((-2, 9.4, 13.2, 2.6), (9.8, 17.6, 13.2, 2.6), (18.2, 25.4, 11, 3.2))]
        P += moved(back, MB(s*19.4))+moved([bolt((x, 24.4, -.6), Z, .7, .5, 'steel', 'hex') for x in (-12.4, 12.4)], MB(s*19.4))
        # belts, one left lying across the seat
        P += [sweep(smooth([(s*6, -88, -29), (s*6.6, -84, -29.6), (s*9, -78, -29.8), (s*(14 if s > 0 else 8), -72, -29.9), (s*(20 if s > 0 else 7.6), -68, -30)], 8), .5, 'dark', n=8), Hz(rr(*sorted((s*(20 if s > 0 else 7.6)-1.7, s*(20 if s > 0 else 7.6)+1.7))[:1], -69.6, sorted((s*(20 if s > 0 else 7.6)-1.7, s*(20 if s > 0 else 7.6)+1.7))[1], -66.4, .5), -30.7, -29.3, 'steel', .3, 2)]
    P += moved([Hz(rr(-2.6, 0, 2.6, 22, 1.4), -2.4, 1.4, 'steel', .5, 3)], MB(0))
    return P
GUI_M = plane((0, 81.65, -16.2), (1, 0, 0), (0, 9.05, 7.3))
def console():
    """driver's desk: broad top cut out for the driver, padded knee side, two instrument pods beside the screen"""
    half_ = [(0, 76.2), (7, 76.6), (12.4, 74.8), (19.4, 71), (23, 63.4), (31.4, 54.6), (46, 54.6), (48.6, 58), (49, 98), (45, 101.6)]; ring = [(-x, y) for x, y in half_[:0:-1]]+half_; top = soft_(ring, 2.4)
    P = [Hz(top, -26.6, -23.2, 'frame', .9, 4), Hz(inset(ccw(top), 2.2), -23.8, -22.7, 'frame', .35, 2)]
    lo_ = [(0, 84), (7, 84), (12, 85), (17.4, 80), (22, 74.6), (28, 73.8), (34, 75), (34, 78), (33, 88), (31, 90)]; hi_ = [(x*.955, y+2.2) for x, y in half_[:-2]]+[(46.4, 95), (43, 97.6)]; ringz = lambda q, z: [(-x, y, z) for x, y in q[:0:-1]]+[(x, y, z) for x, y in q]
    P.append(bevel(loft('skirt', [ringz(lo_, -54.6), ringz([(a+(c-a)*.62, b+(d-b)*.62) for (a, b), (c, d) in zip(lo_, hi_)], -38), ringz(hi_, -25.6)], 'frame'), .8, 3, 24))
    # middle pod with louvres, knee pads, pale conduit that joins them
    pod = loft('pod', [[(x, y, z) for x, y in rr(-w, y0, w, 96, 4, 6)] for z, w, y0 in ((-54, 9.6, 80.4), (-40, 10.6, 77.2), (-28.6, 10.8, 74.4), (-26.4, 10, 75.4))], 'accent'); cut(pod, *[Fy(rr(t*5.6-2.7, z, t*5.6+2.7, z+1.3, .5), 60, 82.2 if z < -46 else 79.6, 'dark', 0) for t in (-1, 1) for z in (-50, -47, -44, -41)]); P.append(bevel(pod, .6, 3, 30))
    for s in (-1, 1):
        M = plane((s*33.6, 66.4, -40), (1, 0, 0), (0, -9.4, 12.6)); P += moved([bevel(loft('knee', [[(x, y, z) for x, y in rr(-9+d, -7.6+d, 9-d, 9-d, 3, 6)] for z, d in ((-3, 0), (2, 0), (3.6, .9), (4.4, 2.6))], 'accent'), .5, 3, 25)], M)+moved([bolt((x, 7, 4), Z, .7, .5, 'steel', 'hex') for x in (-6.4, 6.4)], M)
        P += [sweep(smooth([(s*10.4, 76.4, -34), (s*13.6, 76, -35.6), (s*18, 72, -38), (s*24, 68.6, -42.4), (s*33, 67.6, -45.4), (s*41, 70, -44)], 8), 1.15, 'steel', n=16)]+[lathe([(.01, -1.4), (1.9, -1.4), (1.9, 1.4), (.01, 1.4)], p, d, 'steel', .4, 28) for p, d in (((s*13.4, 76, -35.4), (1, -.3*s, -.4*s)), ((s*24.4, 68.5, -42.6), (1, -.2*s, -.5*s)))]
        P += moved([lathe([(.01, 0), (2.4, 0), (2.4, 1.6), (1.6, 2), (1.6, .8), (.01, .8)], (0, 0, 0), Z, 'steel', .2, 40)], T(s*7.4, 75.6, -33) @ R(90, 'X'))
        # instrument pod: slanted face towards the driver with a gauge, a slot and three switches
        q = [(s*x, y, z) for x, y, z in ((13.4, 79, -23.4), (33.6, 79, -23.4), (32, 98, -23.4), (13.4, 98, -23.4), (15.2, 83.2, -17.6), (31, 83.2, -17.6), (17.2, 94, -10.4), (28.4, 94, -10.4), (17.6, 97, -11.4), (28, 97, -11.4))]; P.append(bevel(hull('pod2', q, 'paint'), .8, 3, 22))
        F_ = plane((s*23.2, 79.72, -22.4), (1, 0, 0), (0, 4.2, 5.8)); G = plane((s*23, 85.6, -16), (1, 0, 0), (0, 10.8, 7.2))
        P += moved([Hz(rr(-6.2, .4, 6.2, 5.4, 1.2), -2.2, .5, 'frame', .35, 3)]+[lathe([(.01, .2), (.9, .2), (.8, 1.5), (.01, 1.5)], (x, 2.9, 0), Z, m, .15, 24) for x, m in ((-4, 'accent'), (-1.3, 'dark'), (1.4, 'dark'), (4.1, 'steel'))], F_)
        P += moved([lathe([(1.9, -1), (3, -1), (3, .8), (2.5, 1.1), (1.9, .7)], (s*2.6, 2.8, 0), Z, 'steel', .15, 48), lathe([(.01, -1), (2, -1), (2, .35), (.01, .35)], (s*2.6, 2.8, 0), Z, 'lamp', .05, 40), Hz(rr(-s*3.4-1, -.6, -s*3.4+1, 6.6, .8), -1.4, .55, 'dark', .2, 2)], G)
        # big rotary and small knobs on the desk, corner caps
        P += [lathe([(.01, -23), (3.2, -23), (3.2, -21.8), (2.4, -21), (2.2, -19.4), (.01, -19.2)], (s*36.6, 68, 0), Z, 'steel', .25, 56), Hz(rr(s*36.6-.5, 65.8, s*36.6+.5, 70.2, .4), -19.6, -18.8, 'dark', .15, 1)]+[lathe([(.01, -23), (1.3, -23), (1.2, -21.4), (.01, -21.3)], (s*x, y, 0), Z, 'steel' if x < 20 else 'dark', .2, 32) for x, y in ((17, 77.6), (26.6, 71), (29.6, 73.4))]
        P += [Hz(rr(s*42-3.6, 80, s*42+3.6, 95, 1.4), -23, -21.8, 'accent', .4, 3)]+[bolt((s*42, y, -21.9), Z, .7, .35, 'steel', 'socket') for y in (82, 93)]+[bolt((s*x, y, -22.8), Z, .7, .3, 'steel', 'socket') for x, y in ((45.6, 58.6), (33.6, 58), (46, 76))]
    # screen in a deep frame, hood with two small readouts above it
    f = Hz(rr(-9.2, -2.8, 9.2, 14.4, 1.8), -7.5, 1.5, 'paint', 0); cut(f, Hz(rr(-6.2, -.3, 6.2, 11.9, 1.8), -.5, 6, 'dark', 0)); P += moved([bevel(f, .35, 3, 30), Hz(rr(-6.4, -.5, 6.4, 12.1, .6), -1.6, -.3, 'screen', .05, 1)], GUI_M)
    P += [hull('neck', [(s*x, y, z) for s in (-1, 1) for x, y, z in ((10.6, 80, -23.4), (10.6, 99, -23.4), (8.8, 82.6, -18.4), (8.8, 98.6, -9))], 'paint'), bevel(hull('hood', [(s*x, y, z) for s in (-1, 1) for x, y, z in ((13.4, 93.4, -9.4), (13.4, 99.4, -9.4), (9, 91.6, -6.4), (9, 98.8, -4), (6.4, 92, -5), (6.4, 98, -3.6))], 'accent'), .6, 3, 22)]
    P += moved([Hz(rr(t*2.9-2.1, -1.3, t*2.9+2.1, 1.3, .4), -1, .35, 'dark', .15, 2) for t in (-1, 1)]+[Hz(rr(t*2.9-1.6, -.8, t*2.9+1.6, .8, .2), -.2, .5, 'lamp', .05, 1) for t in (-1, 1)], plane((0, 91.7, -7.4), (1, 0, 0), (0, .5, 2.4)))
    return P
def cabin_(): return join('gon_shell_1', flat(shell()+room()+bench()+console()))
BANDS = ((-18.4, 51.9, 107.7), (2.9, 50.9, 103.5), (24.1, 47.1, 95), (50.5, 39.4, 82.3))
def panes():
    """the cabin's own glass, one strip of panes per bend"""
    g = 'textures/glass/glass1'
    for (z0, x0, y0), (z1, x1, y1) in zip(BANDS, BANDS[1:]):
        v0, v1 = (z0+18.4)/68.9, (z1+18.4)/68.9; inner = lambda z: 45.6-(z+18.4)/68.9*11.4
        for s in (-1, 1):
            u = lambda c, w: .5+c/(2*w); yield (g, (s*x0, s*y0, z0), (-s*x0, s*y0, z0), (-s*x1, s*y1, z1), (s*x1, s*y1, z1), ((0, v0), (1, v0), (.5+x1/(2*x0), v1), (.5-x1/(2*x0), v1)))
        yield (g, (-x0, y0, z0), (-x0, -y0, z0), (-x1, -y1, z1), (-x1, y1, z1), ((0, v0), (2, v0), (2, v1), (0, v1)))
        for a, b, c, d in ((inner(z0), y0, y1, inner(z1)), (-y0, -inner(z0), -inner(z1), -y1)): yield (g, (x0, a, z0), (x0, b, z0), (x1, c, z1), (x1, d, z1), ((0, v0), (1, v0), (1, v1), (0, v1)))
    U = ((0, 0), (1, 0), (1, 1), (0, 1)); yield ('textures/common/entityGui', *[tuple(GUI_M @ Vector((x, y, .02))) for x, y in ((-5.9, 0), (5.9, 0), (5.9, 11.6), (-5.9, 11.6))], U)
def _walls():
    Z_ = (-54, -23.5, -12, 17.6, 54, 66); out = []
    for a, b in zip(Z_, Z_[1:]):
        (xa, ya), (xb, yb) = OUT.at(a), OUT.at(b); q = [(xa-5, a), (xa, a), (xb, b), (xb-5, b)]; L = max(ya, yb); out.append(('slab', [(-x, z) for x, z in q][::-1], -L, L)); d = {-54: 34, -23.5: 44, -12: 40, 17.6: 32, 54: 0}[a]
        out += [('slab', q, d, L), ('slab', q, -L, -d)] if d else [('slab', q, -L, L)]
        for s in (-1, 1): e = [(s*(ya-5), a), (s*ya, a), (s*yb, b), (s*(yb-5), b)]; out.append((ccw(e), -max(xa, xb), max(xa, xb)))
    return out
CABIN = [((-38, -101, -59.6), (38, 101, -54)), ((-34, -66, 54), (34, 66, 66)), ((-46, -97, -54), (46, -65.4, -30)), ((-34, -99, -30), (34, -88, -4)), ((-49, 60, -54), (49, 102, -22.7)), ((-49, 54.6, -40), (-24, 60, -22.7)), ((24, 54.6, -40), (49, 60, -22.7)), ((-33, 80, -22.7), (33, 99, -8))]+_walls()

# --- doors ------------------------------------------------------------------------------------------------------------------------------------------------
LEAF_OUT = [(-54.4, 39.4), (-51.6, 42.6), (-23, 58.7), (-16, 58.7), (2.5, 57.6), (15.7, 55.3), (28.3, 52.6), (37.2, 50.4), (46.5, 47), (53.6, 44.4), (56.4, 42.4)]
def leaf_door(s):
    """one leaf; s = 1 slides to +y, -1 to -y"""
    zz = [p[0] for p in LEAF_OUT]; f = PchipInterpolator(zz[3:], [p[1] for p in LEAF_OUT[3:]]); X_ = lambda z: float(f(z)) if z > -16 else float(np.interp(z, zz, [p[1] for p in LEAF_OUT])); zs = [-54.4, -51.6, -23, -16]+[float(z) for z in np.linspace(-11, 53.6, 18)]+[56.4]
    prof = [(X_(z), z) for z in zs]+[(X_(z)-4.9, z) for z in zs[::-1]]; body = Fy(prof, -1, 48, 'paint', 0); edge = [(.1, -54.6), (36, -54.6), (45.4, -23), (45.5, -16), (43.2, 1.6), (40.9, 18), (38.2, 33), (34.4, 48), (30, 57.6), (2, 57.6), (.1, 55)]; win = [(6, -14.8), (40.4, -14.8), (39.2, 2), (37, 17.6), (34, 32.3), (28.6, 47.2), (4.8, 47.2), (5.2, 17.6)]
    cut(body, Wx(soft_(edge, 2.4), 20, 80, 'paint', 0), op='INTERSECT'); cut(body, Wx(soft_(win, 4), 20, 80, 'paint', 0)); M = plane((42.6, 0, -51.6), (0, 1, 0), (16.1, 0, 28.6)); step = ccw([(8, 27), (8, 21), (13, 16), (13, 9), (17, 5), (33, 5), (38, 21), (39.4, 27)]); cut(body, *moved([Hz(soft_(step, 1.8), -1.5, 6, 'dark', 0)], M)); P = [bevel(body, .45, 3, 32)]
    P += moved([Hz(soft_(inset(step, 1), 1.4), -2, -.4, 'frame', .4, 3)]+[Hz(rr(15+k*1.2, 8+k*4, 33+k*1.1, 9.5+k*4, .6), -.6, .15, 'dark', .15, 1) for k in range(4)]+[bolt((x, y, -.45), Z, .7, .35, 'steel', 'socket') for x, y in ((11.4, 24.4), (36.2, 24.4), (18.6, 7))], M)
    Mi = plane((38, 0, -51.4), (0, -1, 0), (16, 0, 28.4)); P += moved([Hz(rr(-37 if y > 14 else -34, y, -6, y+8.6, 1.5), -.9, .8, 'frame', .4, 3) for y in (5, 16)], Mi)
    P += [loop([(X_(z)-1, y, z) for y, z in dense(inset(ccw(soft_(win, 4)), .3))], .9, 'rubber'), loop([(X_(z)-4.4, y, z) for y, z in dense(inset(ccw(soft_(win, 4)), .3))], .7, 'rubber', 8)]
    # rubber nose down the closing edge, grab rail, lamp above the window, hangers
    P += [sweep([(X_(z)-2.45, .5, z) for z in np.linspace(-51, 53, 40)], 1.25, 'rubber', n=12), sweep(smooth([(X_(-15)-1, 3.2, -15), (X_(-13)+1.6, 3.2, -12), (X_(0)+1.8, 3.1, 0), (X_(12)+1.6, 3, 12), (X_(15)-1, 3, 15)], 8), .7, 'steel', n=14)]
    N = plane((X_(51.6), 17, 51.6), (0, 1, 0), (X_(53.6)-X_(49), 0, 4.6)); P += moved([lathe([(1.5, -.4), (2.4, -.4), (2.4, .7), (1.9, 1), (1.5, .7)], (0, 0, 0), Z, 'steel', .12, 40), lathe([(.01, -.4), (1.6, -.4), (1.5, .5), (.01, .8)], (0, 0, 0), Z, 'lamp', .08, 32)]+[Hz([(x, -1.7), (x+1, -1.7), (x+2.4, 1.7), (x+1.4, 1.7)], -.3, .22, 'dark', .1, 1) for x in (-10, -7.8, -5.6)], N)
    P += [Fy(rr(37.8, 54.6, 42.4, 59.4, 1), y-3, y+3, 'steel', .4, 3) for y in (8, 24)]+[along([(58.7, 1.6, 1, 0), (58.7, 44.4, 1, 0)], [(-.7, -21.9), (.6, -21.4), (.8, -20), (.6, -18.9), (-.7, -18.4)], 'steel', .15, 2)]
    o = join('gon_door_%s_1' % ('r' if s > 0 else 'l'), flat(P)); return o if s > 0 else mirrored_y(o)
def mirrored_y(o):
    bm = bmesh.new(); bm.from_mesh(o.data)
    for v in bm.verts: v.co.y *= -1
    bmesh.ops.reverse_faces(bm, faces=bm.faces); bm.to_mesh(o.data); bm.free(); return o
def door_r(): return leaf_door(1)
def door_l(): return leaf_door(-1)
def _pane(s):
    B = ((-17.5, 55.9, 3.4, 42.4), (2.9, 54.6, 3.4, 40.8), (25.8, 50.4, 3.4, 37), (48.4, 44, 3.4, 31.4))
    for (z0, x0, a0, b0), (z1, x1, a1, b1) in zip(B, B[1:]):
        v = lambda z: (z+17.5)/65.9; q = [(x0, a0, z0), (x0, b0, z0), (x1, b1, z1), (x1, a1, z1)]; u = [(1, v(z0)), (0, v(z0)), (.02, v(z1)), (1, v(z1))]
        if s < 0: q = [(x, -y, z) for x, y, z in (q[1], q[0], q[3], q[2])]; u = [u[1], u[0], u[3], u[2]]
        yield ('textures/glass/glass1', *q, tuple(u))
def pane_r(): return _pane(1)
def pane_l(): return _pane(-1)
def _leaf_solid(s): return [('slab', [(a-5, z0), (a, z0), (b, z1), (b-5, z1)], *sorted((s*.1, s*w))) for (z0, a), (z1, b), w in (((-54, 40), (-23, 58.7), 42), ((-23, 58.7), (2.5, 57.6), 45), ((2.5, 57.6), (28, 52.6), 42), ((28, 52.6), (56, 42.5), 36))]
DOOR_R, DOOR_L = _leaf_solid(1), _leaf_solid(-1)

# --- hanger ------------------------------------------------------------------------------------------------------------------------------------------------
def hanger():
    """yoke on the roof with four feet, two curved beams up to the clamp"""
    P = [Hz(soft_(ccw([(19.6, 38.5), (19.6, 49), (10, 49), (-1.4, 26.4), (-16.6, 26), (-19.4, 20), (-17, 14.6), (-11.4, 10), (-11.4, -10), (-17, -14.6), (-19.4, -20), (-16.6, -26), (-1.4, -26.4), (10, -49), (19.6, -49), (19.6, -38.5), (14.7, -38.3), (7.4, -17.4), (7.4, 17.4), (14.7, 38.3)]), 1.8), 65.9, 69, 'frame', .6, 3)]
    for s in (-1, 1):
        P += [bevel(hull('limb', [(x, s*y, z) for x, y, z in ((8.6, 47.4, 68.6), (18.6, 47.4, 68.6), (18.6, 39.6, 68.6), (9.6, 45.8, 71.6), (17.6, 45.8, 71.4), (16.4, 39, 71.8), (.2, 25.4, 68.6), (6.6, 17.6, 68.6), (1, 24.4, 74.6), (6, 17.6, 74.6))], 'paint'), .8, 4, 25), bevel(hull('hub', [(x, s*y, z) for x, y, z in ((-10.4, .1, 68.6), (6.8, .1, 68.6), (6.8, 17.6, 68.6), (-10.4, 14, 68.6), (.4, 25.6, 68.6), (-7, 25.4, 68.6), (-6.6, 24.6, 72), (.8, 24.6, 74.8), (6.4, 17.6, 74.8), (2.8, 17, 78), (2.8, .1, 78), (6.4, .1, 74.8), (-15, .1, 75.6), (-12, .1, 79), (-15, 11.4, 75.6), (-12, 11.2, 79))], 'paint'), .8, 4, 25)]
        P += [lathe([(.01, z0), (r+1, z0), (r+1, z0+.8), (.01, z0+.8)], (x, s*y, 0), Z, 'steel', .2, 48) for x, y, z0, r in ((13.6, 43.4, 71.2, 2.3), (-14.6, 20.2, 68.8, 2.3))]+[bolt((x, s*y, z0), Z, 2, 1.5, 'steel', 'hex') for x, y, z0 in ((13.6, 43.4, 71.9), (-14.6, 20.2, 69.5))]
        mid = [Vector((p[0], 0, p[2])) for p in smooth([(-7, 0, 74), (-15.6, 0, 77.6), (-22, 0, 81), (-27.6, 0, 86.4), (-34.8, 0, 96.6), (-37.8, 0, 106.4), (-39, 0, 114), (-38.4, 0, 121)], 56)]
        def off(d): return [((p.x-(b-a).normalized().z*d), (p.z+(b-a).normalized().x*d)) for p, a, b in zip(mid, [mid[0]]+mid[:-1], mid[1:]+[mid[-1]])]
        beam = Fy(ccw(off(2.6)+off(-2.6)[::-1]), *sorted((s*3.6, s*10.2)), 'paint', 0); cut(beam, *[Fy(ccw(off(1.25)[a:b]+off(-1.25)[a:b][::-1]), *sorted((s*9.3, s*20)), 'dark', 0) for a, b in ((12, 27), (29, 44))]); P.append(bevel(beam, .5, 3, 35))
        P += [sweep([(p.x+(b-a).normalized().z*2.9, s*2.6, p.z-(b-a).normalized().x*2.9) for p, a, b in list(zip(mid, [mid[0]]+mid[:-1], mid[1:]+[mid[-1]]))[6:50]], .75, 'rubber', n=12)]
    P += [Fy(rr(x-1.8, z-1.8, x+1.8, z+1.8, .8), -4.6, 4.6, 'frame', .5, 3) for x, z in ((-24.6, 83.4), (-36.6, 101.8))]
    # clamp that takes the head's back plate
    box = lambda x, a, z0, z1: [(x, y, z) for y, z in rr(-a, z0, a, z1, 1.4, 4)]; c = loft('clamp', [box(-42.6, 9.6, 114.4, 125.8), box(-36, 10.6, 115, 127.8), box(-28, 14.8, 117.4, 130), box(-25.2, 16.8, 117.8, 130.8), box(-23, 16.8, 117.8, 130.8)], 'paint'); cut(c, bevel(loft('in', [box(-34, 8.6, 119.6, 126.4), box(-26, 13.6, 119.2, 129.2), box(-20, 14.6, 118.9, 129.6)], 'dark'), .3, 1)); P.append(bevel(c, .6, 3, 28))
    P += [bolt((-29.4, s*14, z), (-.55, s*.83, 0), .95, .6, 'steel', 'hex') for s in (-1, 1) for z in (120.4, 127.4)]+[Fy(rr(-37, 118.4, -30, 124, 1.2), *sorted((s*9.6, s*12.6)), 'frame', .4, 3) for s in (-1, 1)]
    return join('gon_arm_1', flat(P))
HANGER = [((-19, -26, 65.9), (7, 26, 77)), ((0, 17, 65.9), (19.6, 49, 74)), ((0, -49, 65.9), (19.6, -17, 74)), ((-32, -10, 78), (-14, 10, 92)), ((-42, -10, 90), (-30, 10, 118)), ((-42.6, -16.8, 115), (-23, 16.8, 130.8))]
def head():
    """carriage that runs on the rope: back plate, armoured body, a rope sheave behind each side opening, louvred nose"""
    make = lambda _: hull('body', [(x, s*y, z) for s in (-1, 1) for x, y, z in ((-18.4, 15, 104), (-18.4, 27, 121.3), (-18.4, 26, 133.8), (-18.4, 14.4, 137.4), (17, 36.6, 107.4), (18, 36.6, 120.3), (18, 30.2, 132.3), (18, 24.6, 138.1), (18, 14.4, 140), (19, 14.4, 107.1), (27.5, 21, 112.6), (27.5, 21, 134.1), (31, 12.8, 119.6), (31, 12.8, 126))], 'paint'); body = make(1)
    core = make(1); core.data.transform(T(2, 0, 123) @ Matrix.Diagonal((1, .955, .93, 1)) @ T(-2, 0, -123)); seam = Wx([(-60, 90), (60, 90), (60, 160), (-60, 160)], 13.4, 14.3, 'dark', 0); cut(seam, core); body = bevel(body, .8, 4, 22); cut(body, seam)
    S_ = [plane((0, s*32, 117), (-s, 0, 0), (0, 0, 1)) for s in (-1, 1)]; nose = plane((29.4, 0, 122.8), (0, 1, 0), (0, 0, 1))
    for s in (-1, 1): cut(body, Fy([(-10, 120.4), (8, 116.4), (11.4, 119), (11.4, 128.4), (8, 131), (-7, 131), (-10, 128)][::-1], *sorted((s*19, s*50)), 'dark', 0))
    cut(body, *moved([Hz(rr(-10.6, z-1.9, 10.6, z+1.9, 1.8), -1.4, 9, 'dark', 0) for z in (-2.4, 3.4)], nose)); P = [body]
    P += moved([Hz(rr(-9.8+k*1.8, z-1.8, -9+k*1.8, z+1.8, .2), -1.8, .9, 'frame', .12, 1) for z in (-2.4, 3.4) for k in range(12)], nose)+[bolt((30.2, y, z), X, .8, .7, 'steel', 'hex') for y in (-11.6, 11.6) for z in (120.6, 125.4)]
    P += [Wx(ccw([(-17, 97.8), (17, 97.8), (17, 131), (14, 136.2), (-14, 136.2), (-17, 131)]), -23, -17.6, 'frame', .7, 3)]+[bolt((-19.2, s*y, z), X, 1.1, .8, 'steel', 'hex') for s in (-1, 1) for y, z in ((14, 100.6), (8, 100.6))]+[Wx(ccw([(s*13.4, 99), (s*15.4, 99), (s*15.4, 112), (s*13.4, 115)]), -18.4, -8, 'frame', .5, 3) for s in (-1, 1)]
    P += [bevel(hull('ridge', [(x, s*y, z) for s in (-1, 1) for x, y, z in ((-18.2, 10.4, 135), (-18.2, 10.4, 138.8), (17.4, 10.4, 147.2), (19.6, 14.2, 145.6), (18.2, 14.2, 137.4), (-14, 13.4, 135))], 'paint'), .7, 3, 22)]+[Hz(rr(x-1.2, -7.6, x+1.2, 7.6, 1.1), 138, 140.3+(x+18)*.236, 'frame', .4, 3) for x in (-10, -4, 2, 8)]
    for s in (-1, 1):   # sheave: grooved wheel on its axle, half seen
        P += [lathe([(.01, 20), (7.2, 20), (7.2, 21), (5.4, 22), (5.4, 24), (7.2, 25), (7.2, 26), (4.4, 26), (3.6, 25.2), (.01, 25.2)], (.6, 0, 123.6), (0, s, 0), 'steel', .25, 72), lathe([(.01, 24), (2, 24), (2, 27.6), (1.4, 28.2), (.01, 28.2)], (.6, 0, 123.6), (0, s, 0), 'frame', .25, 40)]+[bolt((.6+3.2*math.cos(a), s*25.1, 123.6+3.2*math.sin(a)), (0, s, 0), .5, .4, 'steel', 'hex') for a in np.linspace(.4, .4+2*math.pi, 6, endpoint=False)]
        P += [lathe([(.01, 0), (2.6, 0), (2.6, .9), (.01, .9)], (15, s*32.7, 125.6), (.0, s*.88, .47), 'steel', .25, 40)]
    return join('gon_nobby_1', flat(P))
HEAD = [((-23, -17, 97.7), (-18, 17, 136.4)), ((-18, -27, 112), (8, 27, 137)), ((8, -34, 108), (27, 34, 137)), ((8, -13, 112), (31, 13, 134)), ((-18, -11, 137), (19, 11, 146))]

# --- covered walk of the bridge: one bay modelled flat (x along the wall, y into the room, z up) and laid along the curve ---------------------------------
PAN, WNG = [(0, 145), (27, 210), (26.2, 262.4), (60, 304.1), (198, 304.1), (254, 269.8)], [(0, 145), (15.4, 216), (15.4, 269.8), (55, 317.5), (205, 317.5), (254, 269.8)]
def on(A, B):
    """matrix onto the plate between two points (y, z) of the section, facing the room"""
    return plane((0, (A[0]+B[0])/2, (A[1]+B[1])/2), (-1, 0, 0), (0, B[0]-A[0], B[1]-A[1])), math.hypot(B[0]-A[0], B[1]-A[1])
def r3(x0, y0, x1, y1, r): return rr(x0, y0, x1, y1, r, 1 if r < .45 else 2 if r < 1.4 else 3)   # the bays stand in rows of eight: few points per corner
def shell_(pan, wng, half, wing):
    """plates of the section with their slanted cheeks"""
    P = []
    for A, B, a, b in zip(pan, pan[1:], wng, wng[1:]):
        M, L = on(A, B); n = Vector((0, B[1]-A[1], A[0]-B[0])).normalized(); P += moved([Hz(r3(-half, -L/2+.7, half, L/2-.7, 1.3), -1.8, 0, 'paint', .55, 2), Hz(r3(-half-.6, -L/2-1, half+.6, L/2+1, .2), -3.2, -1.7, 'dark', 0)], M)
        for s in (-1, 1):
            q = [Vector((s*(half+.5), *A)), Vector((s*(half+.5), *B)), Vector((s*wing, *b)), Vector((s*wing, *a))]; c = sum(q, Vector())/4
            q = [Vector(t) for t in {tuple(round(v, 3) for v in t) for t in q}]
            if (Vector((0, *B))-Vector((0, *b))).length+(Vector((0, *A))-Vector((0, *a))).length > .5: P.append(bevel(hull('cheek', [tuple(p-n*k) for p in q for k in (.25, 2.6)], 'frame'), .35, 2, 28))
    return P
def niche(back=-8.6):
    """eight-sided recess with a thick collar"""
    o = lambda w, z0, z1, c: [(-w+c, z0), (w-c, z0), (w, z0+c), (w, z1-c), (w-c, z1), (-w+c, z1), (-w, z1-c), (-w, z0+c)]; at = lambda q, y: [(x, y, z) for x, z in q]
    c = loft('collar', [at(o(16.4, 21, 143, 8.6), -1), at(o(16.4, 21, 143, 8.6), 2.6), at(o(12.6, 25.4, 138.6, 7), 9.6), at(o(10.4, 28, 136, 6), 9.6), at(o(9.6, 31, 133, 5.6), 4)][::-1], 'paint'); cut(c, Fy(o(8.6, 32, 132, 5), -30, 30, 'dark', 0)); P = [bevel(c, .5, 2, 24)]
    w = Fy(o(10.6, 30, 134, 6), back, 1, 'paint', 0); cut(w, Fy(o(8.6, 32, 132, 5), back+1.2, 30, 'paint', 0)); P.append(w)
    return P+[Hz(r3(s*7.6-1.1, back+1, s*7.6+1.1, 7.6, .4), z-.7, z+.7, 'frame', .25, 1) for s in (-1, 1) for z in (47, 64.5, 82, 99.5, 117)]+[bolt((s*14.2, 5.4, z), (s*.78, .62, 0), .8, .5, 'steel', 'hex') for s in (-1, 1) for z in (38, 82, 126)]
def bay(open_=True):
    """one bay: wall panel (with the lit niche or a blank shield), cable posts, braced slab above it, ceiling plates, brown channels at both ends"""
    P = shell_(PAN, WNG, 28, 42.8); half = 57
    # wall: main panel, posts with a cable slot, dark halves at both ends, sill and head strip
    m = Fy(r3(-30.6, 17, 30.6, 141, 1.6), -2.4, .5, 'paint', 0)
    if open_: cut(m, Fy([(x*.93, z) for x, z in ((-7.8, 23), (7.8, 23), (15, 31), (15, 133), (7.8, 141.4), (-7.8, 141.4), (-15, 133), (-15, 31))], -9, 9, 'dark', 0)); P += niche()
    else:
        sh = [(-15, 36), (0, 30.4), (15, 36), (15, 119), (12, 123.4), (0, 125.6), (-12, 123.4), (-15, 119)]; cut(m, Fy(inset(ccw(sh), -1.1), -.5, 9, 'dark', 0)); P += [Fy(sh, -1.4, 1.7, 'paint', .8, 3), Fy(r3(-6, 104, 6, 109, 1), 1.2, 2.1, 'frame', .3, 2)]+[bolt((x, 1.7, z), Y, .8, .45, 'steel', 'hex') for x in (-12.4, 12.4) for z in (39, 116.6)]
    P += [bevel(m, .5, 3, 30), Fy(r3(-57, 14.2, 57, 16.2, .1), -3, .9, 'frame', .4, 2), Fy(r3(-56.8, 141.8, 56.8, 146.4, .1), -3, .4, 'rubber', .3, 2), Fy(r3(-57, 14.4, 57, 145, .1), -4, -2.2, 'dark', 0)] if not open_ else [bevel(m, .5, 3, 30), Fy(r3(-57, 14.2, 57, 16.2, .1), -3, .9, 'frame', .4, 2), Fy(r3(-56.8, 141.8, 56.8, 146.4, .1), -3, .4, 'rubber', .3, 2)]+[Fy(r3(*sorted((s*13.5, s*57))[:1], 14.4, sorted((s*13.5, s*57))[1], 145, .1), -4, -2.2, 'dark', 0) for s in (-1, 1)]
    P += [bolt((s*26.8, .5, z), Y, .8, .4, 'steel', 'socket') for s in (-1, 1) for z in (21.5, 25.4, 136.4)]+[Fy(r3(s*24-3, 129, s*24+3, 131.4, .8), .2, 1, 'dark', .2, 2) for s in (-1, 1)]
    for s in (-1, 1):
        X0 = lambda a, b: sorted((s*a, s*b)); a, b = X0(33, 41.6); post = Fy(r3(a, 16.4, b, 141.4, .8), -2.4, 2.6, 'frame', 0); a, b = X0(36, 38.6); cut(post, *[Fy(r3(a, z0, b, z1, 1.2), 1.2, 9, 'dark', 0) for z0, z1 in ((24, 58), (64, 98), (104, 134))]); P.append(bevel(post, .6, 2, 30))
        P += [sweep([Vector((s*37.3, 1.5, z)) for z in np.linspace(24.6, 133.6, 14)], .75, 'rubber', n=12)]+[Fy(r3(*X0(x0, x1)[:1], 16.4, X0(x0, x1)[1], 141.4, .3), -2.4, .3, 'rubber', .3, 2) for x0, x1 in ((31.2, 32.6), (42, 43.2))]
        a, b = X0(43.8, 56.7); d = Fy(r3(a, 16.6, b, 141, .7), -2.4, -.2, 'paint', 0); a, b = X0(46, 56.71); cut(d, Fy(r3(a, 84, b, 134, .5), -1.1, 9, 'dark', 0), *[Fy(r3(a, z, b, z+2, .4), -1.6, 9, 'dark', 0) for z in np.arange(26, 50, 4.2)]); P += [bevel(d, .35, 1, 30)]
        a, b = X0(47.2, 56.5); P += [Fy(r3(a, 85.4, b, 132.6, .5), -1.6, -.5, 'paint', .3, 2)]+[bolt((s*45, -.2, z), Y, .55, .35, 'steel', 'socket') for z in (56, 72)]
        # brown channel over the dark strip, all the way over the ceiling
        for A, B in zip(WNG, WNG[1:]):
            M, L = on(A, B); a, b = X0(43.4, 56.7); P += moved([Hz(r3(a, -L/2+.4, b, L/2-.4, .8), -2.2, 0, 'accent', .5, 2), Hz(r3(*X0(43, 57)[:1], -L/2-.8, X0(43, 57)[1], L/2+.8, .1), -3.4, -2.1, 'dark', 0)], M)
        P += [Fy(r3(*X0(44.4, 56)[:1], 214, X0(44.4, 56)[1], 217.6, .8), 13, 17, 'frame', .6, 2)]
    # channel's own conduit on one side only
    run = [Vector((50.4, y+n.x*1.7, z+n.y*1.7)) for (y, z), n in zip(WNG, [Vector((1, -.1)), Vector((1, -.2)), Vector((.93, -.36)), Vector((.36, -.93)), Vector((-.3, -.95)), Vector((-.55, -.84))])]; run[0].z += 3; P += [sweep(bent(run, 7, 5), 1.25, 'steel', n=12)]
    # braced slab: crossed bars on a boss, name plate, grip slots
    M, L = on(PAN[0], PAN[1]); l = L/2-6; bars = []
    for s in (-1, 1):
        a = math.degrees(math.atan2(l*2, 46)); bars.append(moved([Hz(r3(-math.hypot(23, l), -1.7, math.hypot(23, l), 1.7, .9), -.6, 1.2 if s > 0 else 1.25, 'paint', .5, 2)], M @ R(s*a, 'Z')))
    P += bars[0]+bars[1]+moved([lathe([(.01, -.5), (4.6, -.5), (4.6, 1.5), (3.8, 2.1), (.01, 2.1)], (0, 0, 0), Z, 'paint', .3, 20), bolt((0, 0, 2.1), Z, 1.5, .8, 'steel', 'hex'), Hz(r3(-6, l-7.6, 6, l-1.4, .8), -.5, .7, 'frame', .3, 2)]+[bolt((s*20.6, t*(l-2.6), 1.1), Z, .8, .5, 'steel', 'hex') for s in (-1, 1) for t in (-1, 1)], M)
    # upright plate: shallow field with a vent below; slope and ceiling: broad plates with few parts
    M, L = on(PAN[1], PAN[2]); P += moved([Hz(r3(-22.6, -16, 22.6, 20, 2.2), -.6, .55, 'paint', .5, 2), Hz(r3(-7, -23, 7, -20, 1.2), -.6, .5, 'dark', .3, 2)]+[bolt((s*20, -13.4, .55), Z, .8, .45, 'steel', 'socket') for s in (-1, 1)]+[bolt((20, 17.4, .55), Z, .8, .45, 'steel', 'socket')], M)
    M, L = on(PAN[3], PAN[4]); P += moved([Hz(r3(-28.4, -.7, 28.4, .7, .1), -1.2, .15, 'rubber', .2, 2), Hz(r3(-20, 14, 20, 52, 2), -.5, .7, 'paint', .5, 2)]+[Hz(r3(-15, y, 15, y+2.2, .9), .4, .95, 'dark', .15, 1) for y in np.arange(20, 46, 4.4)]+[bolt((s*18, y, .7), Z, .8, .45, 'steel', 'hex') for s in (-1, 1) for y in (16.4, 49.6)], M)
    M, L = on(PAN[4], PAN[5]); P += moved([Hz(r3(-9, -4, 9, -.6, 1.4), -.4, .6, 'frame', .3, 2)], M)
    # flat edge towards the middle of the hall, tread plates along the foot of the wall
    P += [Hz(r3(-56.6, 255, 56.6, 300, .8), 269.9, 272.4, 'paint', .5, 2), Hz(r3(-56.6, 301, 56.6, 354, .8), 269.9, 272.4, 'paint', .5, 2), Hz(r3(-57, 254, 57, 354, .1), 271.6, 273, 'dark', 0)]+[bolt((s*50, y, 269.9), (0, 0, -1), 1, .5, 'steel', 'hex') for s in (-1, 1) for y in (260, 295)]
    P += [Hz(r3(-56.7, .4, 56.7, 36, .6), 12.4, 14.25, 'steel', .35, 2)]+[cyl('stud', (x+(k % 2)*5, y, 14.2), Z, 1, .25, 8, 'steel') for k, y in enumerate((7, 14, 21, 28)) for x in np.arange(-50, 47, 10)]
    return P
def walk(open_=True):
    o = join('bay', flat(bay(open_))); bm = bmesh.new(); bm.from_mesh(o.data)
    for x in (-28.55, -14.3, 0, 14.3, 28.55): bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=(x, 0, 0), plane_no=(1, 0, 0), dist=.02)
    dead = [f for f in bm.faces if f.calc_area() > 4 and (f.normal.y < -.99 and f.calc_center_median().z < 270 or f.normal.z > .99 and f.calc_center_median().z > 262)]; bmesh.ops.delete(bm, geom=dead, context='FACES'); bm.to_mesh(o.data); return o
def walk_blank(): return walk(False)
# the curve the walls stand on, and where the dark strips begin and end along it
CURVE = [(-576, 224), (-567.1, 119.4), (-539.4, 8.7), (-495.5, -97), (-429.8, -186.7), (-343.3, -259.5), (-241.3, -309.7), (-134, -340.5), (0, -352)]
STRIPS = [(0, 25.1), (105, 134.9), (219.3, 251.3), (334.5, 362), (446, 477), (559.3, 591), (673, 700.3), (784.7, 814.9), (898.4, 919.3)]
def curve():
    """point, direction and bend at a length along the wall"""
    from scipy.interpolate import CubicSpline
    Q = np.array(CURVE, 'f8'); u = np.r_[0, np.cumsum(np.hypot(*np.diff(Q, axis=0).T))]; f = CubicSpline(u, Q, bc_type=((1, (0, -1)), (1, (1, 0)))); g = np.linspace(0, u[-1], 4000); p = f(g); l = np.r_[0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))]; back = lambda s: np.interp(np.asarray(s)*l[-1]/STRIPS[-1][1], l, g)
    def at(s): v = back(s); d, e = f(v, 1), f(v, 2); k = np.hypot(d[..., 0], d[..., 1]); return f(v), d/k[..., None], (d[..., 0]*e[..., 1]-d[..., 1]*e[..., 0])/k**3
    return at
def along_wall(surfs):
    """eight bays of the finished flat one, every second turned over, bent along the curve"""
    at = curve(); out = []
    for m, P, N, U, F in surfs:
        P, N, F = (np.asarray(v) for v in (P, N, F)); A = []
        for i, (a, b) in enumerate(zip(STRIPS, STRIPS[1:])):
            t, nx, G = (P[:, 0], N[:, 0], F) if i % 2 == 0 else (-P[:, 0], -N[:, 0], F[:, ::-1]); K = [0 if i == 0 else sum(a)/2, a[1], b[0], b[1] if i == 7 else sum(b)/2]; s = np.interp(t, [-57, -43, 43, 57], K); k = np.interp(np.clip(np.abs(t), 0, 57), [0, 42.9, 43.1, 57], [(b[0]-a[1])/86]*2+[1, 1])
            c, d, r = at(s); n = np.stack([-d[:, 1], d[:, 0]], 1); q = c+n*P[:, 1:2]; w = nx/np.maximum(.2, k*(1-r*P[:, 1])); v = np.c_[d*w[:, None]+n*N[:, 1:2], N[:, 2]]; A.append((np.c_[q, P[:, 2]], v/np.linalg.norm(v, axis=1)[:, None], U, G+i*len(P)))
        out.append((m, *(np.concatenate([x[j] for x in A]) for j in range(4))))
    return out
def wall_solids():
    at = curve(); out = []
    for s0, s1 in zip(np.linspace(0, STRIPS[-1][1], 17), np.linspace(0, STRIPS[-1][1], 17)[1:]):
        c, d, _ = at(np.array([s0, s1])); n = np.stack([-d[:, 1], d[:, 0]], 1); ring = lambda a, b: [tuple(v) for v in ccw([tuple(c[0]+n[0]*a), tuple(c[1]+n[1]*a), tuple(c[1]+n[1]*b), tuple(c[0]+n[0]*b)])]
        out += [('column', ring(-8, .4), 12, 146), ('column', ring(-8, 14), 146, 216), ('column', ring(-2, 26), 210, 266), ('column', ring(20, 62), 290, 319), ('column', ring(60, 204), 304, 319), ('column', ring(200, 254), 288, 319), ('column', ring(252, 354), 270, 274), ('column', ring(-1, 36), 8, 14.2)]
    return out
# straight piece of roof between two walls
RPAN, RWNG = [(0, 216), (21.8, 262.4), (62.9, 286.1), (199.4, 286.1), (254.4, 270)], [(0, 216), (0, 270), (54.5, 317.5), (204.4, 317.5), (254.4, 270)]
def roof():
    P = shell_(RPAN, RWNG, 48.6, 63.8); M, L = on(RPAN[0], RPAN[1]); P += moved([Hz(r3(-41, -17, 41, 17, 2.4), -.5, .6, 'paint', .5, 2), Hz(r3(-14, -23, 6, -20, 1.2), -.6, .5, 'dark', .3, 2)]+[bolt((x, y, .6), Z, .9, .5, 'steel', 'hex') for x, y in ((-37.6, -13.6), (37.6, -13.6), (37.6, 13.6))], M)
    M, L = on(RPAN[2], RPAN[3]); P += moved([Hz(r3(-49, -.7, 49, .7, .1), -1.2, .15, 'rubber', .2, 2), Hz(r3(-32, 15, 20, 55, 2.2), -.5, .7, 'paint', .5, 2)]+[Hz(r3(-26, y, 14, y+2.4, 1), .4, .95, 'dark', .15, 1) for y in np.arange(21, 49, 4.6)]+[bolt((x, y, .7), Z, .9, .5, 'steel', 'hex') for x in (-29.6, 17.6) for y in (17.6, 52.4)], M)
    M, L = on(RPAN[3], RPAN[4]); P += moved([Hz(r3(-10, -20, 10, -16, 1.4), -.4, .6, 'frame', .3, 2)], M)+[Hz(r3(-63.7, 255.4, 63.7, 302, .8), 269.9, 272.4, 'paint', .5, 2), Hz(r3(-63.7, 303, 63.7, 353, .8), 269.9, 272.4, 'paint', .5, 2), Hz(r3(-64, 254.4, 64, 353, .1), 271.6, 273, 'dark', 0)]+[bolt((s*56, y, 269.9), (0, 0, -1), 1, .5, 'steel', 'hex') for s in (-1, 1) for y in (261, 296)]
    o = join('bridge_roof', flat(moved(flat(P), T(64, -352, 0)))); bm = bmesh.new(); bm.from_mesh(o.data)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.calc_area() > 4 and (f.normal.y < -.99 or f.normal.z > .99)], context='FACES'); bm.to_mesh(o.data); return o
ROOF = [((0, -354, 216), (128, -336, 262)), ((0, -340, 286), (128, -152, 319)), ((0, -156, 270), (128, 1, 288))]
def row(out): s = along_wall(out); return s, wall_solids()
def wall_paint(p, c):
    """second colours of the wall: dark strips at the ends of a bay, pale collar round the niche"""
    from skin import lin
    c[(np.abs(p[:, 0]) > 43.4) & (p[:, 2] < 145)] = lin(40, 45, 52); x = np.abs(p[:, 0]); c[(x < 17) & (p[:, 2] > 20) & (p[:, 2] < 144) & ((p[:, 1] > 2) | (p[:, 1] < -.2)) & ((p[:, 1] > 2.65) | (p[:, 1] < -.2) | (x > 14)) | (x > 16.2) & (x < 17) & (p[:, 1] > .6) & (p[:, 2] < 145)] = lin(158, 158, 143); return c
