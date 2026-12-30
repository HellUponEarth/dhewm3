# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Heavy machines of Resurrection of Evil: the sewer pump of Erebus with its tank, the three stages of the Phobos reactor, and the four parts
of the machine in the Erebus dig that lifts things off the floor"""
from ropeway import *

arc_ = lambda c, r, a0, a1, n: [(c[0]+r*math.cos(math.radians(a0+(a1-a0)*k/n)), c[1]+r*math.sin(math.radians(a0+(a1-a0)*k/n))) for k in range(n+1)]
hexes = lambda n, r, p, ax, size, off=0, skip=(): [bolt(at_(p, ax, r, 2*math.pi*(k+off)/n), ax, size, size*.65, 'steel', 'hex') for k in range(n) if k not in skip]
def at_(p, ax, r, a):
    """point on a circle round the axis"""
    M = Vector(ax).to_track_quat('X', 'Z').to_matrix(); return Vector(p)+M @ Vector((0, r*math.cos(a), r*math.sin(a)))

# --- sewer pump -------------------------------------------------------------------------------------------------------------------------------------------
TC = (0, .4, -5.5)
def tank(alone=True):
    r = lambda q, m, e=.4, n=128: lathe(q, TC, X, m, e, n); P = [r([(.01, -24.4), (36.5, -24.4), (38.4, -23.4), (45.4, -17), (45.4, 77.4), (38.4, 84.4), (36.5, 85.3), (.01, 85.3)], 'paint', 1)]
    # two straps with a tightening block, one weld seam between them, a stiff ring round each end
    for x in (1.4, 59.4): P += [r([(44.6, x-2.6), (46.4, x-2.6), (46.4, x+2.6), (44.6, x+2.6)], 'frame', .4), Wx(rr(-49.4, -9.5, -44.6, -1.5, .8), x-2.1, x+2.1, 'frame', .4, 3), sweep([(x, -48, -13), (x, -48, 2)], .8, 'steel', n=14)]+[bolt((x, -48, z), (0, 0, s), 1.5, 1.3, 'steel', 'hex') for z, s in ((-9.6, -1), (-1.4, 1))]
    P += [r([(45, 30), (45.75, 30.3), (45.75, 31.3), (45, 31.6)], 'paint', .2)]
    for x, s in ((-24.4, -1), (85.3, 1)):
        ax = (s, 0, 0); c = (x, TC[1], TC[2]); P += [lathe([(28, -.6), (35.6, -.6), (35.6, 1), (28, 1)], c, ax, 'frame', .35, 112), lathe([(.01, -.6), (25.6, -.6), (25.6, .3), (24.6, .9), (.01, 1.6)], c, ax, 'frame', .3, 96)]+hexes(16, 31.8, (x+s*.9, *TC[1:]), ax, 1.3, .5, (5,) if s > 0 else ())
    # manhole on top, off the middle, with a hinge; drain with a tap low on the back
    c = (43.4, .4, 39); P += [lathe([(.01, 0), (10.4, 0), (10.4, 2.4), (.01, 2.4)], c, Z, 'frame', .5, 72), lathe([(.01, 2.2), (9, 2.2), (9, 3.6), (7.8, 4.3), (.01, 4.8)], c, Z, 'paint', .4, 72)]+[bolt((c[0]+9.7*math.cos(a), c[1]+9.7*math.sin(a), 41.3), Z, .7, .5, 'steel', 'hex') for a in np.linspace(.3, 6, 8)]+[sweep(bent([(39.8, .4, 42), (39.8, .4, 46), (47, .4, 46), (47, .4, 42)], 1.4), .7, 'steel', n=12)] if alone else []
    d = Vector((0, .82, -.57)); p = Vector((70, .4, -5.5))+d*45; P += [lathe([(.01, -1), (4.4, -1), (4.4, 1), (2.6, 1.4), (2.6, 5.4), (3.6, 5.6), (3.6, 7), (.01, 7)], p, d, 'steel', .3, 48)]
    # saddle: two cheeks and a sole, bolted down
    P += [Wx([(-45.4, -53.6), (-26.4, -53.6), (-26.4, -36), (-33, -30), (-40.6, -25), (-45.4, -29)], a, b, 'frame', .8, 3) for a, b in ((6.4, 13.4), (46, 53))]+[Wx([(-44, -52.8), (-28, -52.8), (-28, -39), (-36, -31), (-44, -31)], 12, 47, 'dark', .4)]+[Wx([(-44.9, -50), (-43.4, -50), (-43.4, -30), (-44.9, -30)], 16.6, 42.8, 'frame', .4, 3), Fy(rr(23.4, -45.4, 36, -33.6, 1), -45.6, -44.4, 'dark', .3, 2), Fy(rr(25.4, -43.4, 34, -36.4, .6), -45.9, -45.2, 'lamp', .08, 1), Wx([(-45.6, -53.8), (-26.2, -53.8), (-26.2, -52), (-45.6, -52)], 5.3, 54.1, 'frame', .5)]
    return P
def pump_side(s):
    """collar, cans and hood on one side; s 1 = towards +x"""
    x = lambda a, b: sorted((30.6+s*a, 30.6+s*b)); P = []
    house = lambda r, zc, z0, c=1.3, f=0: ccw([(c+r-f, z0), (c+r, z0+f)]+arc_((c, zc), r, 0, 180, 28)+[(c-r, z0+f), (c-r+f, z0)])
    col = Wx(house(29.9, -8, -52.9, f=1.5), *x(56, 73), 'paint', 0); P += [bevel(col, 1.6, 4, 30)]+[Wx(house(30.8, -8, -52.4), *x(a, a+2.2), 'frame', .5, 3) for a in (57.6, 69)]
    P += [bolt((30.6+s*70.1, y, z), (0, k, 0), 1.1, .8, 'steel', 'hex') for y, k in ((-29.4, -1), (32, 1)) for z in (-46, -30, -14)]
    P += [Hz(rr(*x(72.4, 108)[:1], -37.5, x(72.4, 108)[1], 39.8, 2), -55.2, -47, 'frame', .8, 3), Hz(rr(*x(72.4, 108)[:1], -9.6, x(72.4, 108)[1], 11.6, 2), -48, -21.4, 'paint', 1.2, 4)]
    # neck between collar and hood, bellows round it
    P += [lathe([(.01, 0), (12, 0)]+[q for k in range(8) for q in ((14.6, 1.4+k*4.1), (12.4, 3.4+k*4.1))]+[(12, 34.6), (.01, 34.6)], (30.6+s*72.6, 1.3, -8.5), (s, 0, 0), 'rubber', .5, 56)]
    for y in (-23.4, 24.4):
        c = (30.6+s*89.8, y, -55.4); P += [lathe([(.01, 0), (10.7, 0), (10.7, 9), (10, 9.8), (10, 40), (10.7, 41), (10.7, 47), (8.6, 50), (.01, 50.6)], c, Z, 'paint', .5, 72), lathe([(9.6, 25), (10.7, 25), (10.7, 33), (9.6, 33)], c, Z, 'lamp', .2, 72)]
        P += [lathe([(.01, 50), (3.2, 50), (3.2, 53.4), (.01, 53.4)], c, Z, 'steel', .4, 6), sweep(smooth([(c[0], y, -4), (c[0], y, 2), (c[0]-s*4, y*.8, 6), (c[0]-s*16, y*.72, 6)], 8), 1.5, 'steel', n=18)]
    hood = Wx(house(26.7, -8.7, -52.9, f=1.5), *x(107.6, 130.4), 'paint', 0); cut(hood, lathe([(.01, 0), (21, 0), (21, 30), (.01, 30)], (30.6+s*125.6, 1.3, -8.7), (s, 0, 0), 'dark', 0, 96)); P += [bevel(hood, 1.4, 4, 30)]
    P += [Wx(house(27.6, -8.7, -52.4), *x(109, 111.2), 'frame', .5, 3)]
    c = (30.6+s*125, 1.3, -8.7); ax = (s, 0, 0); P += [lathe([(.01, 0), (19, 0), (19, 8), (17, 11.4), (15.4, 11.9), (13.4, 11.9), (13.4, 9.2), (.01, 9.2)], c, ax, 'frame', .5, 96), lathe([(.01, 9), (10.6, 9), (10.6, 10.4), (9, 11), (.01, 11.6)], c, ax, 'steel', .3, 72)]+hexes(8, 14.6, (c[0]+s*11.8, 1.3, -8.7), ax, 1, .5)
    P += [Hz(rr(*x(107, 131)[:1], y0, x(107, 131)[1], y1, 1), -54, -51, 'frame', .5) for y0, y1 in ((-29.4, -18), (20.6, 32))]
    return P
def pump_tank(): return join('sewerpump_container', flat(tank()))
def pump():
    P = tank(False)+pump_side(-1)+pump_side(1)
    # gauge only on the left, valve wheel only on the right: the two sides are not the same machine
    P += [lathe([(.01, 0), (4.4, 0), (4.4, 2.6), (3.9, 3), (3.4, 3), (3.4, 2.2), (.01, 2.2)], (-34.5, -28.4, -2), (0, -1, 0), 'steel', .2, 56), lathe([(.01, 2), (3.5, 2), (3.5, 2.35), (.01, 2.35)], (-34.5, -28.4, -2), (0, -1, 0), 'lamp', .05, 40), Fy([(-34.8, -2.6), (-34.2, -2.6), (-32.8, .8), (-33.1, .9)], -30.95, -30.7, 'dark', .02)]
    c = (95, -28.2, -4); P += [lathe([(.01, 0), (2.4, 0), (2.4, 4), (1.2, 4.4), (1.2, 8), (.01, 8)], c, (0, -1, 0), 'steel', .25, 40), sweep([(c[0]+6*math.cos(a), -35.4, c[2]+6*math.sin(a)) for a in np.linspace(0, 2*math.pi, 49)], .75, 'accent', n=12)]+[sweep([(c[0], -35.4, c[2]), (c[0]+6*math.cos(a), -35.4, c[2]+6*math.sin(a))], .5, 'accent', n=10) for a in (.4, 2.5, 4.6)]
    return join('sewerpump', flat(P))
_sq = lambda x0, x1, y0, y1, z0, z1: ((x0, y0, z0), (x1, y1, z1))
TANK_S = [([(math.cos(a)*45.4+.4, math.sin(a)*45.4-5.5) for a in np.linspace(0, 2*math.pi, 12, endpoint=False)], -24.6, 85.5), _sq(5.3, 54.1, -45.6, -26.2, -53.8, -25)]
PUMP_S = TANK_S+[_sq(*sorted((30.6+s*a, 30.6+s*b)), *q) for s in (-1, 1) for a, b, *q in ((55, 73.4, -28.6, 31.2, -53, 14), (73, 107.4, -37.6, 39.8, -55.4, -21), (79, 100.6, -34, 35, -21, -2), (107.3, 130.4, -25.5, 28, -53, 14), (130, 137, -18, 20, -27.6, 10.6))]

# --- Phobos reactor ---------------------------------------------------------------------------------------------------------------------------------------
def ringed(parts, n, a0=0): return [q for k in range(n) for q in moved(flat(parts(k)), R(a0+k*360/n, 'Z'))]
def patch(a, w, y0, y1, r, z0, h0, h1, m, e=.6, c=2.5, segs=3):
    """plate that follows a drum: centre angle, width along the wall"""
    return wrap([Hz(rr(-w/2, y0, w/2, y1, c, 3), h0, h1, m, e, segs)], [(r, z0), (r, z0+400)], r, step=4) if a is None else moved(patch(None, w, y0, y1, r, z0, h0, h1, m, e, c, segs), R(a, 'Z'))
def bottom():
    r = lambda q, m, e=.6, n=160: lathe(q, (0, 0, 0), Z, m, e, n)
    P = [r([(100, -696), (173, -696), (177, -690), (177, -676), (165, -663), (165, -659), (173, -656), (177, -651), (171, -589), (166, -584), (128, -576), (100, -576)], 'frame', 1.6), r([(80, -577), (105, -577), (105, -253.6), (80, -253.6)], 'dark', .5), r([(104, -580), (120, -578), (120, -571), (112, -566), (104, -566)], 'frame', .8), r([(100, -266), (114.6, -266), (114.6, -254), (112.6, -253.2), (100, -253.2)], 'frame', .6)]
    P += [r([(104, -398), (110.6, -398), (110.6, -392), (104, -392)], 'steel', .5)]
    base = lambda k: wrap([Hz(rr(-62, 5, 62, 52, 3, 3), -.6, 2, 'frame', .8, 3)]+[bolt((x, y, 1.9), Z, 1.9, 1.3, 'steel', 'hex') for x in (-56, 56) for y in (11, 46) if (k, x, y) != (2, 56, 46)], [(177, -651), (171, -589)], 174, step=4)
    P += ringed(base, 8)+ringed(lambda k: [Hz(rr(170, -9, 184, 9, 1.5), -696, -693, 'frame', .6), Fy([(168, -694), (182, -694), (182, -690), (174, -672), (168, -672)], -2, 2, 'frame', .5), bolt((180, 5.6, -693.1), Z, 1.7, 1.4, 'steel', 'hex'), bolt((180, -5.6, -693.1), Z, 1.7, 1.4, 'steel', 'hex')], 8)
    # grey pillars behind the pipes, painted fields between them with a round port in every second one
    P += ringed(lambda k: patch(None, 46, 14, 296, 107, -566, -3, 6.4, 'frame', 1.2, 4, 4)+wrap([bolt((x, y, 6.3), Z, 1.4, .9, 'steel', 'hex') for x in (-18, 18) for y in (170, 230, 286)], [(107, -566), (107, -166)], 107), 8, 22.5)
    def field(k):
        q = [(-16, 16), (16, 16), (16, 118), (5, 134), (5, 158), (16, 174), (16, 296), (-16, 296), (-16, 174), (-5, 158), (-5, 134), (-16, 118)] if k % 2 == 0 else [(-16, 16), (16, 16), (16, 296), (-16, 296)]
        o = Hz(corners(ccw(q), 2.5), -3, 3.4, 'paint', 0); F = [bevel(o, .7, 3, 30)]
        if k % 2 == 0: F += [lathe([(.01, 0), (15, 0), (15, 5), (12.6, 7), (9.6, 7), (9.6, 3.4), (.01, 3.4)], (0, 146, 0), Z, 'steel', .5, 72), lathe([(.01, 3.2), (4.4, 3.2), (4.4, 6), (.01, 6)], (0, 146, 0), Z, 'dark', .4, 6)]
        else: F += [Hz(rr(-9, 196, 9, 246, 2), 3, 4.8, 'frame', .5, 3)]+[bolt((x, y, 4.7), Z, 1, .7, 'steel', 'hex') for x in (-6.6, 6.6) for y in (199, 243)]+[Hz(rr(-6, 206+j*8, 6, 209+j*8, 1.2), 4.4, 5.4, 'dark', .2) for j in range(4)]
        return wrap(F, [(107, -566), (107, -166)], 107)
    P += ringed(field, 8)
    def bow(k):
        """fat bent pipe with a collar at each end, orange strap, name plate"""
        p = bent([(108, 0, -555), (194, 0, -555), (194, 0, -405), (108, 0, -405)], 46, 12); A = [sweep(p, 19.6, 'paint', n=40)]; ln = lambda q, c, d, m, e=.4: lathe(q, c, d, m, e, 56)
        repaint(A[0], paint='steel'); A += [ln([(18, 0), (24.6, 0), (24.6, 4), (21.4, 5), (21.4, 9), (18, 9)], (111, 0, z), X, 'frame', .6) for z in (-555, -405)]+[bolt(at_((114.9, 0, z), X, 23, a), X, 1.2, .9, 'steel', 'hex') for z in (-555, -405) for a in np.linspace(.4, .4+2*math.pi, 8, endpoint=False)]
        A += [ln([(19, -4), (20.9, -4), (20.9, 4), (19, 4)], (194, 0, -510), Z, 'accent', .5)]+[ln([(19, z-.9), (21.6, z-.9), (21.6, z+.9), (19, z+.9)], (194, 0, -510), Z, 'steel', .35) for z in (-5.2, 5.2)]+[ln([(19, -.8), (20.4, -.5), (20.4, .5), (19, .8)], (194, 0, z), Z, 'steel', .2) for z in (-450,)]
        A +=  [Wx(rr(-3, -515, 3, -505, .8), 212, 217, 'steel', .5, 3), bolt((217, 0, -510), X, 1.4, .9, 'steel', 'hex')]
        if k % 3 != 1: A += [Wx(rr(-5, -496, 5, -474, .8), 211, 214.6, 'dark', .4, 2)]+[bolt((214.5, y, z), X, .7, .4, 'steel', 'socket') for y in (-3.6, 3.6) for z in (-494.4, -475.6)]
        return A
    P += ringed(bow, 8, 22.5); return join('reactor_bottom', flat(P))
_ring = lambda r, z0, z1, n=12, off=0: ('column', [(r*math.cos(2*math.pi*(k+off)/n), r*math.sin(2*math.pi*(k+off)/n)) for k in range(n)], z0, z1)
_rot = lambda q, a: [(x*math.cos(a)-y*math.sin(a), x*math.sin(a)+y*math.cos(a)) for x, y in q]
BOTTOM_S = [_ring(174, -696.2, -576), _ring(113, -576, -253.1)]+[('column', _rot([(105, -20), (214, -20), (214, 20), (105, 20)], math.radians(22.5+45*k)), -575.5, -384) for k in range(8)]
COL = (145.1, 153.3)
def middle():
    r = lambda q, m, e=.6, n=160: lathe(q, (0, 0, 0), Z, m, e, n); P = [r([(107, -250), (112, -252.8), (146, -252.8), (150, -249), (150, -206), (146, -202), (110, -202), (106.4, -205.6)], 'frame', 1.2)]
    P += ringed(lambda k: wrap([Hz(rr(-56, 5, 56, 38, 2.5, 3), -.5, 2, 'paint', .7, 3)]+[bolt((x, y, 1.9), Z, 1.7, 1.1, 'steel', 'hex') for x in (-51, 51) for y in (10, 33) if (k, x, y) != (5, -51, 33)], [(150, -249), (150, -206)], 150, step=4), 8)
    P += [r([(118, -202.6), (138, -202.6), (138, -200.9), (118, -200.9)], 'dark', .4)]+ringed(lambda k: [Hz(rr(117, -7, 139, 7, 1.5), -202.6, -200.2, 'frame', .5), bolt((128, 0, -200.4), Z, 2, 1.2, 'steel', 'hex')], 8, 22.5)
    for k in range(4):
        sx, sy = ((1, 1), (-1, 1), (-1, -1), (1, -1))[k]; c = (sx*COL[0], sy*COL[1]); at = (c[0], c[1], 0); ln = lambda q, m, e=.5, n=72: lathe(q, at, Z, m, e, n); a = math.atan2(c[1], c[0])
        P += [ln([(.01, -343), (24, -343), (27, -340), (27, -262), (25.4, -260.6), (25.4, -257), (27, -255.6), (27, -151), (24.6, -148), (20, -147), (19.3, -145), (19.3, -120.6), (25, -114), (29.6, -113.6), (29.6, -110), (25.2, -108.4), (25.2, -93.4), (22.6, -91), (.01, -90.8)], 'paint', .7)]
        # windows low in the column with orange rods behind bars
        cut(P[-1], *[moved([Hz(rr(16, -4.6, 40, 4.6, .1), -332, -270, 'dark', 0)], T(c[0], c[1], 0) @ R(j*60+15*k, 'Z'))[0] for j in range(6)])
        P += [ln([(.01, -334), (17.6, -334), (17.6, -268), (.01, -268)], 'dark', .2, 48)]+flat([moved([sweep([(20.4, 0, -331), (20.4, 0, -271)], 3, 'accent', n=20), lathe([(2.6, 0), (3.9, 0), (3.9, 4), (2.6, 4)], (20.4, 0, -330), Z, 'steel', .2, 24), lathe([(2.6, 0), (3.9, 0), (3.9, 4), (2.6, 4)], (20.4, 0, -276), Z, 'steel', .2, 24)], T(c[0], c[1], 0) @ R(j*60+15*k, 'Z')) for j in range(6)])
        # clamp, and the forked arm that holds the ring
        P += [ln([(26, -245), (30.8, -245), (32.4, -243), (32.4, -236), (30.8, -234.2), (26, -234.2)], 'frame', .5)]+[bolt((c[0]+32*math.cos(a+t), c[1]+32*math.sin(a+t), -239.6), (math.cos(a+t), math.sin(a+t), 0), 1.6, 1.2, 'steel', 'hex') for t in (-1.2, 0, 1.2)]
        d = math.hypot(*c); arm = Hz(corners(ccw([(d-24, -15), (d-24, 15), (d-40, 11), (150, 22), (146, 22), (146, 10), (152, 4), (152, -4), (146, -10), (146, -22), (150, -22), (d-40, -11)]), 1.2), -244, -235, 'frame', .8, 3)
        P += moved([arm, Wx(rr(-24, -246, -8, -222, 1.5), 148, 153.4, 'frame', .6, 3), Wx(rr(8, -246, 24, -222, 1.5), 148, 153.4, 'frame', .6, 3), Fy([(152, -236), (d-34, -236), (d-34, -232), (156, -224), (152, -224)], -14, -10, 'frame', .5), Fy([(152, -236), (d-34, -236), (d-34, -232), (156, -224), (152, -224)], 10, 14, 'frame', .5)]+[bolt((153.2, y, z), X, 1.4, 1, 'steel', 'hex') for y in (-20.5, 20.5) for z in (-242, -226)], R(math.degrees(a), 'Z'))
    return join('reactor_middle', flat(P))
MIDDLE_S = [('column', [(math.cos(a)*s, math.sin(a)*s) for s, a in ((106, a0), (150, a0), (150, a0+math.pi/6), (106, a0+math.pi/6))], -253.1, -201.6) for a0 in np.arange(12)*math.pi/6]+[('column', [(sx*COL[0]+27*math.cos(a), sy*COL[1]+27*math.sin(a)) for a in np.linspace(0, 2*math.pi, 8, endpoint=False)], -343.1, -90.7) for sx in (-1, 1) for sy in (-1, 1)]+[('column', _rot([(146, -20), (190, -12), (190, 12), (146, 20)], math.atan2(sy*COL[1], sx*COL[0])), -245.3, -222) for sx in (-1, 1) for sy in (-1, 1)]
def top():
    r = lambda q, m, e=.8, n=160: lathe(q, (0, 0, 0), Z, m, e, n)
    P = [r([(90, 0), (138, 0), (139.6, 2), (124, 37.6), (119, 40), (90, 44)], 'frame', 1.4), r([(80, 40), (103, 40), (103, 126), (92, 143), (90.4, 144), (90.4, 273), (54, 299), (24, 319), (24, 321), (.01, 321)], 'dark', .4), r([(100, 42), (107.4, 42), (107.4, 50), (100, 50)], 'frame', .7), r([(100, 121), (106.6, 121), (106.6, 126.6), (93.6, 143.4), (93.6, 147), (88, 147), (88, 121)], 'frame', .8)]
    P += [r([(88, 266), (95, 266), (95, 271.6), (55.4, 300), (52, 300), (52, 290)], 'paint', .9), r([(20, 299), (54.4, 299.6), (54.4, 302.6), (23, 321.4), (12, 326), (.01, 327.4), (.01, 299)], 'lamp', .8)]
    P += ringed(lambda k: [bolt((132.6, 0, 18.4), (.915, 0, .403), 2.6, 1.8, 'steel', 'hex')] if k != 7 else [], 16, 11.25)
    A, B = [(103, 50), (103, 121)], [(90.4, 147), (90.4, 266)]
    # four steel plates and four painted ones on each drum, riveted along the edges; the seams stay open
    def plate(k):
        m = 'frame' if k % 2 else 'paint'; F = [Hz(rr(-38.6, 1.4, 38.6, 69.6, 3, 3), -2, 3, m, .8, 3)]+[bolt((x, y, 2.9), Z, 1.7, .9, 'steel', 'socket') for x in (-33.6, 33.6) for y in (7, 64) if (k, x, y) != (3, 33.6, 7)]
        G = [Hz(rr(-33.6, 1.4, 33.6, 117.6, 3, 3), -2, 3, m, .8, 3)]+[bolt((x, y, 2.9), Z, 1.5, .8, 'steel', 'socket') for x in (-29, 29) for y in (6.6, 40, 78, 112.4)]
        if k % 2 == 0: G += [Hz(corners(ccw([(-9, 22), (9, 22), (9, 34), (4.5, 40), (4.5, 88), (9, 94), (9, 106), (-9, 106), (-9, 94), (-4.5, 88), (-4.5, 40), (-9, 34)]), 1.5), 2.6, 5.4, 'steel', .8, 3)]+[bolt((0, y, 5.3), Z, 1.8, 1.1, 'steel', 'hex') for y in (28, 100)]; F += [Hz(rr(-16, 40, 16, 58, 2), 2.6, 4.8, 'steel', .6, 3), Hz(rr(-12, 44, 12, 54, 1.2), 4.4, 5.2, 'dark', .3)]
        elif k == 5: F += [Hz(rr(-13, 14, 13, 42, 2), 2.6, 5, 'steel', .6, 3), Hz(rr(-9, 18, 9, 38, 1.4), 4.6, 5.6, 'frame', .4, 3)]
        return wrap(F, A, 103)+wrap(G, B, 90.4)
    P += ringed(plate, 8)
    P += ringed(lambda k: [bolt((75, 0, 286.4), (.58, 0, .81), 1.8, 1.2, 'steel', 'hex')], 12)
    P += [sweep(smooth([(math.cos(a)*(98+q), math.sin(a)*(98+q), z) for q, z in ((14, 38), (12, 52), (12, 118), (6, 134), (-1, 150), (-1, 186), (-6, 192))], 8), 2, 'rubber', n=16) for a in (1.15, 1.2)]
    return join('reactor_top', flat(P))
TOP_S = [_ring(136, 0, 20), _ring(127, 20, 40), _ring(106, 40, 127), _ring(98, 127, 144), _ring(94, 144, 273), _ring(76, 273, 300), _ring(38, 300, 327)]

# --- machine in the dig -----------------------------------------------------------------------------------------------------------------------------------
def mach_base():
    c = (0, 0, 0); r = lambda q, m, e=.6, n=128, a=c: lathe(q, a, Z, m, e, n); P = [r([(.01, 58), (53.6, 58), (55.6, 60), (55.6, 67.4), (51.6, 68.6), (51.6, 77.4), (55.6, 78.6), (55.6, 88), (53.6, 90), (46, 90), (45, 89), (.01, 89)], 'paint', .8), r([(50, 69), (53, 69), (53, 77), (50, 77)], 'accent', .5)]
    for a0, a1 in ((2, 118), (122, 208), (212, 358)):
        o = Hz(ccw(arc_((0, 0), 43.6, a0, a1, 24)+arc_((0, 0), 21.6, a1-2.4, a0+2.4, 16)), 88, 90.5, 'paint', .5, 3); P += [o]+[bolt((q*math.cos(math.radians(t)), q*math.sin(math.radians(t)), 90.4), Z, 1.1, .7, 'steel', 'hex') for t in (a0+6, a1-6) for q in (26, 40)]
    P += [r([(14, 88.6), (20.6, 88.6), (20.6, 92.6), (17.6, 95), (14, 95)], 'frame', .6, 72)]+[bolt((18.9*math.cos(a), 18.9*math.sin(a), 93.6), Z, 1, .7, 'steel', 'hex') for a in np.linspace(.2, .2+2*math.pi, 8, endpoint=False)]
    # ribbed column with a sleeve
    n = 160; ring3 = lambda z, d=0: [((15.4+d+.55*math.cos(16*t))*math.cos(t), (15.4+d+.55*math.cos(16*t))*math.sin(t), z) for t in np.linspace(0, 2*math.pi, n, endpoint=False)]
    P += [bevel(loft('column', [ring3(z) for z in (90, 138, 186)], 'steel'), .3, 2, 50), r([(14, 128), (16.9, 128), (16.9, 137), (14, 137)], 'frame', .6, 72), r([(14, 180), (16.6, 180), (16.6, 185.8), (14, 185.8)], 'frame', .5, 72)]+[Fy([(15.6, 90), (28, 90), (28, 92.6), (17.4, 110), (15.6, 110)], -1.6, 1.6, 'frame', .5)]
    P += moved([Fy([(15.6, 90), (28, 90), (28, 92.6), (17.4, 110), (15.6, 110)], -1.6, 1.6, 'frame', .5)], R(118, 'Z'))+moved([Fy([(15.6, 90), (28, 90), (28, 92.6), (17.4, 110), (15.6, 110)], -1.6, 1.6, 'frame', .5)], R(240, 'Z'))
    for x in (-28, 0, 28): P += [Wx([(9.6, 31.2), (46.4, 31.2), (48, 33), (48, 58.6), (8, 58.6), (8, 33)], x-1.2, x+1.2, 'frame', .4, 3)]+[Hz(rr(x-4, 8, x+4, 48, .8), a, b, 'frame', .5, 3) for a, b in ((31.2, 33.6), (56, 58.4))]
    P += [sweep([(-31, 28, 44.6), (31, 28, 44.6)], 2.6, 'steel', n=24)]+[bolt((s*31, 28, 44.6), (s, 0, 0), 3.6, 1.6, 'steel', 'hex') for s in (-1, 1)]; return join('erebus3_mach1', flat(P))
def roller(x0, x1, y, z, r, m='paint'):
    """drum on the end of a cross bar, with a lid on its outer face"""
    c = ((x0+x1)/2, y, z); h = abs(x1-x0)/2; s = 1 if x0+x1 > 0 else -1; q = [(.01, -h), (r-1.2, -h), (r, 1.2-h), (r, h-1.2), (r-1.2, h), (r*.72, h), (r*.72, h-.7), (.01, h-.7)]
    return [lathe(q, c, (s, 0, 0), m, .35, 64), lathe([(r-.5, -1.1), (r+.45, -1.1), (r+.45, 1.1), (r-.5, 1.1)], (c[0]-s*h*.45, y, z), (s, 0, 0), 'frame', .25, 64), lathe([(.01, h-1), (r*.3, h-1), (r*.3, h-.2), (.01, h-.2)], c, (s, 0, 0), 'steel', .2, 6)]
def rod(pts, r, caps=True):
    d = (Vector(pts[-1])-Vector(pts[0])).normalized(); return [sweep(pts, r, 'steel', n=18)]+([lathe([(r*.6, 0), (r*1.55, 0), (r*1.55, 3.4), (r*.6, 3.4)], p, k, 'lamp', .25, 28) for p, k in ((pts[0], d), (pts[-1], -d))] if caps else [])
def beam(x, y0, y1, z0, z1, plate, w=2.15):
    """upright: channel with a bolted steel plate on its outer face"""
    s = 1 if x > 0 else -1; P = [Hz(rr(x-w+.3, y0, x+w-.3, y1, .5), z0, z1, 'paint', .3, 3)]
    a, b = sorted((x+s*(w-.5), x+s*w)); P += [Wx(rr(y0+.7, z0+2, y1-.7, z1-2, .5), a, b+.1 if s > 0 else b, 'steel', .15, 2)]
    return P+[bolt((x+s*w, (y0+y1)/2, z), (s, 0, 0), .7, .45, 'steel', 'hex') for z in plate]
def mach_arms():
    P = [sweep([(-13, 32, 42.5), (13, 32, 42.5)], 6.2, 'paint', n=48)]+[lathe([(6, -.8), (7, -.8), (7, .8), (6, .8)], (x, 32, 42.5), X, 'frame', .25, 48) for x in (-6, 4)]
    for s in (-1, 1):
        x = 20*s; P += roller(*sorted((s*11.5, s*33.5)), 32, 42.5, 9)+beam(x, 32.5, 38.1, -60, 38, (30, 4, -22, -50) if s > 0 else (30, 4, -50))+[Fy(rr(x-2.5, 31, x+2.5, 38.4, .5), 31.6, 39, 'frame', .3)]
        P += rod([(x, 28.8, 36), (x, 21.4, -61)], 1.05)+rod([(x, 36, -29.4), (x, 23, -46.6)], .9, False)+[lathe([(.9, -1.6), (1.9, -1.6), (1.9, 1.6), (.9, 1.6)], (x, 22.9, -46.9), (0, 7.4, 97), 'frame', .2, 24)]
        # round pad: yellow faces in a rusty rim
        P += [lathe([(.01, -1.9), (10.2, -1.9), (10.2, 1.9), (.01, 1.9)], (x, 32, -70), X, 'accent', .3, 72), lathe([(9.8, -2.5), (12.2, -2.5), (12.2, 2.5), (9.8, 2.5)], (x, 32, -70), X, 'paint', .4, 72)]+[lathe([(.01, -2.6), (2.4, -2.6), (2.4, 2.6), (.01, 2.6)], (x, 32, -70), X, 'steel', .3, 32)]+hexes(5, 6.4, (x+s*1.85, 32, -70), (s, 0, 0), .7, .3)
    return join('erebus3_mach2', flat(P))
def mach_ladder():
    P = [sweep([(-15, 32, -165.8), (15, 32, -165.8)], 5.2, 'paint', n=44), sweep([(-10, 32, -70), (10, 32, -70)], 6.2, 'paint', n=48), lathe([(5, -.8), (6, -.8), (6, .8), (5, .8)], (1.5, 32, -165.8), X, 'frame', .25, 44)]
    for s in (-1, 1):
        P += roller(*sorted((s*8.8, s*30.9)), 32, -165.8, 7.5)+roller(*sorted((s*8.5, s*25)), 32, -70, 9)+beam(s*12, 34.1, 38.4, -162, -74, (-80, -104, -132, -156) if s < 0 else (-80, -132, -156))+rod([(s*5.7, 28.9, -162.6), (s*5.7, 28.9, -74.6)], 1.05)
        P += [sweep(bent([(s*5.7, 28.9, z), (s*8.8, 29.6, z), (s*12, 34.6, z)], 2.4, 6), .85, 'steel', n=16) for z in (-127.3, -138.2, -148.5)]
    return join('erebus3_mach3', flat(P))
JAW = [(42.2, -175.1), (48, -182), (52, -186), (72, -186), (72, -184), (68, -182), (64, -182), (57, -181), (52, -178), (49, -173), (48, -166), (49, -159), (52, -154), (57, -151), (64, -150), (68, -150), (72, -148), (72, -146), (52, -146), (48, -150), (42.2, -156.9)]
def mach_jaws():
    P = []; body = [(21.8, -172.1), (25.2, -175.1), (38.8, -175.1), (42.2, -172.1), (42.2, -159.9), (38.8, -156.9), (25.2, -156.9), (21.8, -159.9)]
    for s in (-1, 1):
        x = lambda a, b: sorted((s*a, s*b)); jaw = corners(ccw(JAW), 1.2, 3); P += [Wx(corners(ccw(body), 1, 3), *x(20.6, 29.5), 'paint', .5, 3), Wx(jaw, *x(22.8, 27.3), 'frame', .5, 3), Wx(ccw([(40, -173), (47, -177), (47, -155), (40, -159)]), *x(21.6, 28.5), 'paint', .5, 3)]
        P += [lathe([(.01, 0), (4.6, 0), (4.6, 1), (3.8, 1.5), (.01, 1.5)], (s*29.3, 32, -166), (s, 0, 0), 'frame', .25, 56), bolt((s*30.7, 32, -166), (s, 0, 0), 2.1, 1.2, 'steel', 'hex')]+[bolt((s*29.4, y, z), (s, 0, 0), .8, .6, 'steel', 'hex') for y, z in ((25, -171.6), (39, -171.6), (39, -160.4), (25, -160.4))][:4 if s > 0 else 3]
        P += [bolt((s*27.2, y, z), (s, 0, 0), .8, .5, 'steel', 'hex') for y, z in ((51, -181.6), (51, -150.4))]+[Wx(rr(22.4, b, 41.6, b+1.8, .5), *x(20.2, 29.9), 'frame', .3) for b in (-170,) if s < 0]
    return join('erebus3_mach4', flat(P))
BASE_S = [('column', [(55.6*math.cos(a), 55.6*math.sin(a)) for a in np.linspace(0, 2*math.pi, 12, endpoint=False)], 58, 90), ('column', [(16*math.cos(a), 16*math.sin(a)) for a in np.linspace(0, 2*math.pi, 8, endpoint=False)], 90, 186), ((-32, 8, 31.2), (32, 48, 58))]
ARMS_S = [((-33.5, 23, 33.5), (33.5, 41, 51.6))]+[((min(s*17.5, s*22.5), a, b), (max(s*17.5, s*22.5), c, d)) for s in (-1, 1) for a, b, c, d in ((20, -82, 44, -58), (21, -58, 38.1, 34))]
LADDER_S = [((-30.9, 24.4, -173.4), (30.9, 39.5, -158.3)), ((-25, 23, -79), (25, 41, -61)), ((-14.2, 28, -159), (-4.5, 38.4, -78)), ((4.5, 28, -159), (14.2, 38.4, -78))]
JAWS_S = [((min(s*20.6, s*29.5), a, b), (max(s*20.6, s*29.5), c, d)) for s in (-1, 1) for a, b, c, d in ((21.8, -175, 48, -157), (46, -186, 72, -180), (46, -152, 72, -146))]
