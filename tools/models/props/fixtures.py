# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Fixed machines and frames of single rooms: call station, belt machine, cave door frame, Hell gate frame, radar dish, reactor tube."""
from benchtop import *
from consoles2 import arc, polar
from delta import halfx, both
R = lambda a, ax: Matrix.Rotation(math.radians(a), 4, ax); T = lambda *v: Matrix.Translation(v); LX = (-1, 0, 0)
def Wx(q, a, b, m, e=.2, s=2): return W(ccw(q), min(a, b), max(a, b), m, e, s)
def Fy(q, a, b, m, e=.2, s=2): return F(ccw(q), min(a, b), max(a, b), m, e, s)
def Hz(q, a, b, m, e=.2, s=2): return H(ccw(q), min(a, b), max(a, b), m, e, s)
def hull(p, r0, q, r1, n=24):
    """outline of a belt round two wheels"""
    a = math.atan2(q[1]-p[1], q[0]-p[0]); d = math.hypot(q[0]-p[0], q[1]-p[1]); b = math.acos((r0-r1)/d)
    return ccw([(p[0]+r0*math.cos(t), p[1]+r0*math.sin(t)) for t in np.linspace(a+b, a+2*math.pi-b, n)]+[(q[0]+r1*math.cos(t), q[1]+r1*math.sin(t)) for t in np.linspace(a-b, a+b, n)])

# --- call station of Communications: half of it, x > 0 ----------------------------------------------------------------------------
def call_station():
    """61 wide, 71 deep, 75 high: yellow shell round a sloped desk, two hand rails"""
    out = [(0, 47), (5, 46.6), (9.4, 45.4), (13.6, 43.4), (17.3, 40.7), (20.4, 37.4), (22.6, 33.7), (24, 29.6), (24.5, 25.4), (24.6, 1), (24.3, -8)]
    slope = lambda y: 53.4+.516*y; top = lambda lift: W([(-40, slope(-40)+lift), (80, slope(80)+lift), (80, 160), (-40, 160)], -90, 90, 'dark', 0)
    def shell(d0, d1, z0, z1, m, e, lift=0, y0=-8):   # wall along the outline, d0 outside to d1 inside
        a, b = [inset_open(out, d) for d in (d0, d1)]; o = Hz([(x, max(y, y0)) for x, y in a]+[(max(x, 0), max(y, y0)) for x, y in b[::-1]], z0, z1, m, 0); cut(o, top(lift)); return bevel(o, e, 3, 30)
    P = [shell(0, 8.4, 21.4, 90, 'paint', .45)]
    # dark liner, desk and hood
    P += [shell(8, 9.6, 21, 90, 'dark', .15, -.8, -7.4), Wx([(-7.6, 0), (38.6, 0), (38.6, 60), (24, slope(24)-6), (21.6, 62.4), (-7.6, 47.8)], -2, 16.2, 'frame', .2)]
    P += [Wx([(y, slope(y)-1.15) for y in (-6.6, 20.6)]+[(y, slope(y)-2.8) for y in (20.6, -6.6)], -2, 14.4, 'dark', .12), Wx([(24, slope(24)-1.2), (39.5, slope(39.5)-1.2), (39.5, 60), (24, 60)], -2, 15.8, 'dark', .2)]
    sl = T(0, 0, 53.4) @ Matrix.Rotation(math.atan(.516), 4, 'X'); P += moved([Hz(rr(2+k*4.2, 26.4, 4.6+k*4.2, 41, .8), -1.4, -.5, 'frame', .15) for k in range(3)]+[bolt((x, y, -.1), Z, .55, .3, 'steel', 'socket') for x, y in ((20.4, -5.4), (20.4, 6), (20.4, 18), (18.8, 30), (12, 38.4), (3, 44.6))]+[Hz(rr(17.6, k, 23.4, k+.9, .3), -.4, .12, 'dark', .06) for k in (0, 12, 24)], sl)
    # front: dark plinth, yellow band, vents
    P += [Fy(rr(-3, 26, 15.4, 42.6, 1.2), -8, -6, 'paint', .35), Fy(rr(-2, 28.4, 12.8, 40, 1), -8.2, -7, 'paint', .2), Fy(rr(-4, 32, 5, 36.6, 1), -8.6, -7.6, 'dark', .15)]+[Fy(rr(7.4, 30+k*2.6, 11.6, 31.2+k*2.6, .4), -8.5, -8, 'dark', .1) for k in range(3)]+[bolt((14, -8, z), OUTY, .5, .35, 'steel', 'socket') for z in (27.6, 41)]
    P += [Fy(rr(-3, 2, 15, 24, 1), -8, -6, 'frame', .3)]+[Fy(rr(1+k*3.2, 5, 3+k*3.2, 21, .8), -8.3, -7, 'dark', .2) for k in range(4)]+[Fy(rr(-3, 43.6, 15.6, 47, .5), -8, -6, 'dark', .2)]
    # lower body with the feet that carry the rails
    low = [(0, 43.5), (9.4, 43.5), (13.4, 41), (16.6, 39.6), (22, 33.7), (24, 25.4), (24.4, 7.6), (24.4, -8), (0, -8)]; P += [Hz([(max(x*.985, 0), y*.985) for x, y in low], 0, 21.6, 'frame', .3)]
    P += [Wx([(-24, 0), (1.4, 0), (7, 4), (7, 21.5), (-9, 20.9), (-24, 12)], 24.2, 30.5, 'paint', .5), Wx([(-21.6, 2.6), (-3, 2.6), (3, 6), (3, 17), (-9.4, 17), (-21.6, 10)], 30.1, 30.75, 'accent', .2), Wx([(-24, 0), (-8, 0), (-8, 20.9), (-9, 20.9), (-24, 12)], 16.4, 24.4, 'paint', .5), Wx([(-24.2, 3.4), (-23.6, 3.4), (-23.6, 9.4), (-24.2, 9.4)], 19, 28.4, 'accent', .1)]
    P += [bolt((30.7, y, z), OX, .5, .35, 'steel', 'socket') for y, z in ((-20.4, 4), (-20.4, 9), (1.6, 7), (1.6, 15.6), (-9.6, 15.6))]+[Hz(rr(17.4, -22.8, 29.4, -11, 1), -.2, 1.2, 'dark', .1)]
    # side: ports in a dark bay, two rusty plates
    P += [Wx([(-2, 24), (9, 23), (21.6, 27), (22.6, 36), (15.6, 55), (6, 55), (-3, 44)], 23.6, 24.9, 'dark', .25)]+[q for y, z, r in ((14.6, 45.6, 5), (4, 39.4, 3), (15.8, 33.4, 3.4)) for q in (disc((24.4, y, z), OX, r, 1.1, 'frame', .25, 40), disc((25.4, y, z), OX, r*.66, .4, 'accent', .15, 32), disc((25.7, y, z), OX, r*.25, .35, 'steel', .1, 6))]
    P += [Wx(rr(-.6, 25.4, 10.6, 34.4, 1.4), 24.4, 25.5, 'accent', .3), sweep(smooth([(25.2, 4, 42.4), (26, 8, 47.6), (25.6, 12, 50.4)], 14), .5, 'rubber', n=12), sweep(smooth([(25.2, 10, 30), (26.2, 13.6, 27.4), (25.4, 16.6, 30)], 14), .5, 'rubber', n=12)]
    P += [Wx([(9, 3), (20, 3), (21.6, 6), (21.6, 15), (18, 18.4), (9, 18.4)], 23.6, 24.7, 'dark', .25), Wx(rr(10.6, 5, 19, 16, 1), 24.3, 25.1, 'accent', .25)]+[Wx(rr(26.4, z, 28.4, z+5.4, .3), 23.4, 24.4, 'dark', .15) for z in (26, 40)]
    # back: band of ports, vents and a duct down to the floor
    B1 = inset_open(out[:7], -.25); P += [Hz([p for p in B1]+[(max(0, x*.9), y*.9) for x, y in B1[::-1]], 43, 57, 'dark', .3), Hz([p for p in inset_open(out[:7], -.6)]+[(max(0, x*.9), y*.9) for x, y in B1[::-1]], 41.8, 43.4, 'frame', .2), Hz([p for p in inset_open(out[:7], -.6)]+[(max(0, x*.9), y*.9) for x, y in B1[::-1]], 56.6, 58, 'frame', .2)]
    P += [disc((0, 46.6, 50), OY, 4.8, 1.2, 'frame', .3, 40), disc((0, 47.6, 50), OY, 3, .5, 'accent', .15, 32)]+moved([disc((0, 0, 0), OY, 3.4, 1, 'frame', .25, 36), disc((0, .9, 0), OY, 2, .4, 'accent', .15, 28), disc((-6.6, 0, 0), OY, 1.6, .8, 'steel', .2, 6)], T(13.6, 43.2, 50) @ R(-32, 'Z'))
    P += [Fy(rr(-3, 3, 8.6, 19.4, 1), 42, 43.6, 'dark', .3)]+[Fy(rr(-3, 4.8+k*2.6, 7.2, 6+k*2.6, .4), 43.2, 44, 'frame', .15) for k in range(5)]+[Hz(rr(-3, 9, 8, 36, .8), -16, 1, 'dark', .3), Hz(rr(-3, 8.4, 8.8, 36.8, .8), -6, -3, 'frame', .3)]
    # hand rail with its socket on the shell
    P += [sweep(fillet([(27, -21, 11), (27, -21, 33), (27, -4, 44.4)], 4.6), 2.3, 'rubber', n=24), sweep(fillet([(27, -21, 11), (27, -21, 18)], 1), 2.9, 'steel', n=24)]+[lathe([(2.2, z), (2.62, z+.3), (2.2, z+.6)], (27, -21, 0), Z, 'rubber', .05, 24) for z in np.arange(20.4, 30.6, 1.2)]
    P += [Wx([(-6.6, 47.4), (-3.4, 39.6), (7, 44.8), (3.4, 52.6)], 23.6, 30.5, 'frame', .6), Wx([(-4, 46.2), (-2.4, 42.4), (4.4, 45.8), (2.4, 50)], 30, 30.9, 'dark', .2)]+[bolt((30.8, y, z), OX, .5, .3, 'steel', 'socket') for y, z in ((-2.2, 44.6), (2.6, 47.4))]
    return halfx(join('callstation', flat(P)))
OUTY = (0, -1, 0)
def inset_open(p, d):
    """an open line moved d to its left (inwards for a line drawn from the back round to the front on the right side)"""
    r = []
    for i, q in enumerate(p):
        a, b = p[max(0, i-1)], p[min(len(p)-1, i+1)]; t = (b[0]-a[0], b[1]-a[1]); l = math.hypot(*t); r.append((q[0]+t[1]/l*d, q[1]-t[0]/l*d) if i else (q[0], q[1]-d))
    return r
CALLST = [([(-8, 0), (43.4, 0), (47, 21), (47, 64), (41.4, 74.7), (-8, 49)], -16, 16)]+[c for s in (-1, 1) for c in (([(-8, 0), (30, 0), (37, 20), (36, 60), (31, 69), (-8, 49)], min(s*16, s*24.5), max(s*16, s*24.5)), ([(-24, 0), (4, 0), (6.9, 21.5), (-9.1, 20.9), (-24, 12)], min(s*24, s*30.5), max(s*24, s*30.5)), ([(-24, 11), (-18, 11), (-18, 32), (-3, 42), (-6, 47), (-24, 35)], min(s*24, s*30), max(s*24, s*30)))]

# --- belt machine ------------------------------------------------------------------------------------------------------------------
def belt_machine():
    """57 x 80 x 87: drive block on a tub, belt arm on its -y side, wheels and pipes on the +y side"""
    ring_ = lambda d, z, x0=-24, x1=28.4, y0=-36.4, y1=32.8, r=7: [(x, y, z) for x, y in rr(x0+d, y0+d, x1-d, y1-d, max(1, r-d), 6)]
    P = [bevel(loft('tub', [ring_(1.4, -.4), ring_(.6, 0), ring_(0, 10.8), ring_(-.3, 12.2), ring_(1.4, 12.4), ring_(2.6, 10.4), ring_(3, 8)], 'paint'), .2, 3, 25)]
    for s, y in ((-1, -36.4), (1, 32.8)):   # ends of the tub: grille of holes and a handle
        P += [Fy(rr(-15, 2.4, 19, 10, 1.4), y-s*.4, y+s*.5, 'frame', .2)]+[disc((-12.6+i*2.5+(j % 2)*1.2, y+s*.45-(.3 if s < 0 else 0), 4+j*2), OY, .7, .32, 'dark', 0, 12) for i in range(8) for j in range(3)]+[sweep(fillet([(9.6, y+s*.4, 6.2), (9.6, y+s*1.7, 6.2), (16.6, y+s*1.7, 6.2), (16.6, y+s*.4, 6.2)], .7), .35, 'steel', n=12)]
    for s, x in ((-1, -24), (1, 28.4)): P += [q for y in (-26, 13) for q in (Wx(rr(y, 4, y+9, 8.6, .8), x-s*.6, x+s*.35, 'frame', .2), Wx(rr(y+1, 5, y+4, 7.6, .4), x, x+s*.6, 'dark', .1), disc((x+(s*.3 if s > 0 else -.7), y+6.8, 6.3), OX, .9, .4, 'steel', .1, 16))]+[bolt((x, y, z), (s, 0, 0), .5, .35, 'steel', 'socket') for y in (-12, 6) for z in (3, 9)]
    # middle block with a slanted control face towards +x
    P += [Fy([(27.4, 11), (27.4, 16), (25, 31), (22.6, 39), (13, 50), (12, 54.6), (-19, 54.6), (-20.4, 50.4), (-22, 48), (-22, 11)], -11, 15.6, 'paint', .6, 3)]
    a = math.atan2(50-39, 13-22.6); f = T(17.8, 2.3, 44.5) @ Matrix.Rotation(math.atan2(9.6, 11), 4, 'Y'); g = T(25.6, 2.3, 26) @ Matrix.Rotation(-math.radians(9), 4, 'Y')
    P += moved([Hz(rr(-6, -11.6, 6, 11.6, 1), -.4, .5, 'frame', .25), Hz(rr(-4.6, -9.6, 1, 2, .8), .3, .8, 'dark', .15), Hz(rr(-4.6, 4, 4, 9.6, .8), .3, .9, 'accent', .2)]+[Hz(rr(2+0*k, -9+k*2.8, 4.2, -7+k*2.8, .3), .4, 1, 'dark' if k % 2 else 'lamp', .1) for k in range(4)]+[bolt((x, y, .5), Z, .45, .3, 'steel', 'socket') for x in (-5.2, 5.2) for y in (-10.6, 10.6)], f)
    P += moved([Wx(rr(-11.6, -10, 11.6, 11, 1.2), -1, .8, 'frame', .3), Wx(rr(-9.4, 1.4, 9.4, 9, 1), .4, 1.3, 'dark', .2)]+[Wx(rr(-8+k*3.4, 2.4, -5.6+k*3.4, 8, .5), 1, 1.8, 'frame', .15) for k in range(5)]+[Wx(rr(-9.4, -8.6, 4, -.4, 1), .4, 1.4, 'paint', .25), Wx(rr(-4.6, -3, -.6, -2, .4), 1.2, 1.9, 'dark', .1), disc((.6, 7.4, -4.6), OX, 1.9, .9, 'steel', .2, 24)]+[bolt((.8, y, z), OX, .5, .35, 'steel', 'socket') for y in (-10.6, 10.6) for z in (-9, 10)], g)
    P += [Wx(rr(-10, 14+k*7.6, 14, 20+k*7.6, 1), -22, -23.4, 'frame', .3) for k in range(4)]+[Wx(rr(-8, 15.8+k*7.6, 2, 18.2+k*7.6, .7), -23.2, -23.8, 'dark', .15) for k in range(4)]+[Fy([(-20, 30), (-28.2, 36), (-20.6, 50), (-12, 50), (-12, 30)], -15.8, -4, 'frame', .6), disc((-27, -10, 39.6), LX, 2.6, .9, 'steel', .2, 6)]
    # head
    head = [(15, 57), (14, 60), (14, 70.6), (15.1, 74.5), (13.2, 77.8), (10, 78.2), (.6, 83.5), (-2, 86.4), (-14.4, 84.2), (-22.6, 75.2), (-21.5, 71), (-21.1, 60), (-22.6, 57), (-20.6, 53.8), (13.4, 53.8)]
    P += [Fy(head, -18.3, 21.4, 'paint', .7, 3), Fy(inset(ccw(head), 2), 21, 22.2, 'frame', .4), Fy(inset(ccw(head), 2), -18, -19.2, 'frame', .4)]+[Fy([(x+(.5 if x > -4 else -.5), z) for x, z in head], y, y+1.4, 'frame', .25) for y in (-12, 14.8)]
    P += [Wx(rr(-9.4, 60.4, 3, 70, 1), 13.6, 14.7, 'frame', .25), Wx(rr(-8, 61.8, 1.6, 68.6, .8), 14.4, 15.1, 'dark', .15), Wx(rr(5, 60.6, 13, 70, 1), 13.6, 14.9, 'accent', .25)]+[Wx(rr(-6.8+k*2.2, 62.8, -5.6+k*2.2, 67.6, .4), 14.8, 15.4, 'frame', .1) for k in range(4)]+[Wx(rr(-9, 61+k*3.2, 12, 62.8+k*3.2, .7), -20.9, -21.9, 'dark', .15) for k in range(3)]
    P += moved([Hz(rr(-6, -10, 5, 13, 1), -.4, .6, 'frame', .25)]+[Hz(rr(-4.6, -8+k*3, 3.6, -6.4+k*3, .6), .4, 1, 'dark', .15) for k in range(7)], T(5.6, 0, 80.6) @ Matrix.Rotation(math.radians(29.5), 4, 'Y'))
    # belt arm: two plates, belt between them, wheel covers
    top_, bot = (-2.6, 67.6), (19.4, 31.4)
    P += [Fy(hull(top_, 11.2, bot, 6.6), a_, b_, 'paint', .4) for a_, b_ in ((-37, -34.4), (-20.6, -18.4))]+[Fy(hull(top_, 9.8, bot, 5.4), -35, -20, 'rubber', .15), Fy(hull(top_, 8, bot, 3.8), -38, -36.6, 'frame', .35)]
    P += [loft('cleat', [[(x, y, z) for x, z in c] for y in (-34.2, -20.8)], 'rubber') for t in np.linspace(.1, .9, 9) for s in (-1, 1) for c in [belt_cleat(top_, 9.8, bot, 5.4, t, s)]]
    for (x, z), r in ((top_, 7), (bot, 4.4)): P += [disc((x, -39.4, z), OY, r, 1.8, 'frame', .35, 48), disc((x, -40.4, z), OY, r*.62, 1.2, 'accent', .25, 40), disc((x, -40.9, z), OY, r*.24, .7, 'steel', .1, 6)]+[bolt((x+r*.81*math.cos(q), -39.4, z+r*.81*math.sin(q)), OUTY, .42, .3) for q in round_(8)]
    P += [bolt((top_[0]+(bot[0]-top_[0])*t, -38, top_[1]+(bot[1]-top_[1])*t), OUTY, .5, .35, 'steel', 'socket') for t in (.36, .52, .68)]+[Fy([(12.4, 50), (17, 43), (14, 41.4), (9, 48.4)], -19, -10, 'frame', .4), Fy(rr(13, 12, 25, 26, 1.4), -30, -18, 'frame', .5)]
    # +y side: motors, pump, link and pipes
    for x, r, y1 in ((6, 6.4, 31.4), (-12.8, 6.4, 31.4)): P += [disc((x, 21, 69), OY, r, y1-21, 'frame', .6, 48)]+[lathe([(r-.2, y), (r+.35, y+.15), (r+.35, y+.75), (r-.2, y+.9)], (x, 0, 69), OY, 'steel', .1, 48) for y in (23.4, 26, 28.6)]+[disc((x, y1, 69), OY, r*.7, .7, 'paint', .2, 40), disc((x, y1+.6, 69), OY, r*.3, .6, 'steel', .15, 6)]+[bolt((x+r*.84*math.cos(q), y1, 69+r*.84*math.sin(q)), OY, .45, .3) for q in round_(6)]
    P += [disc((-3.4, 21, 75), OY, 3.6, 13.6, 'accent', .5, 36), disc((-3.4, 34.4, 75), OY, 2, 1, 'steel', .2, 6), Fy([(-3.4, 48.6), (5, 57.4), (-3.4, 66), (-11.8, 57.4)], 20, 24.6, 'frame', .6), disc((-3.4, 24.4, 57.4), OY, 4.2, .9, 'steel', .25, 32), disc((-3.4, 25.2, 57.4), OY, 1.6, .8, 'dark', .15, 6)]
    P += [disc((14.4, 15, 33.4), OY, 8.2, 14.6, 'paint', .6, 56), disc((14.4, 29.4, 33.4), OY, 6.2, .9, 'frame', .25, 48), disc((14.4, 30.2, 33.4), OY, 2.2, .7, 'steel', .2, 6)]+[bolt((14.4+4.4*math.cos(q), 30.2, 33.4+4.4*math.sin(q)), OY, .55, .35) for q in round_(6)]+[lathe([(8, y), (8.6, y+.2), (8.6, y+1), (8, y+1.2)], (14.4, 0, 33.4), OY, 'steel', .1, 56) for y in (17, 26)]
    P += [Fy(hull((-11.6, 36), 6.6, (-3.6, 23.6), 5.4), 15, 27.6, 'frame', .7, 3), disc((-11.6, 27.4, 36), OY, 4.4, 1.1, 'accent', .3, 40), disc((-3.6, 27.4, 23.6), OY, 3.4, 1.1, 'accent', .3, 40)]+[disc((x, 28.4, z), OY, 1.3, .6, 'steel', .1, 6) for x, z in ((-11.6, 36), (-3.6, 23.6))]
    P += [Hz(rr(-20, 16, 22, 28.6, 1.6), 9, 17.6, 'paint', .6), Fy(rr(-16, 11.4, -2, 16.2, .8), 28.4, 29.4, 'dark', .2)]+[Fy(rr(4+k*4, 11.4, 6.6+k*4, 16, .5), 28.4, 29.2, 'dark', .15) for k in range(4)]
    P += [tube('hose', p, r, m, 2, 18, .3 if m == 'rubber' else 0, 1.5) for p, r, m in (([(20, 26, 40), (24, 27, 50), (15, 26, 58), (8, 24, 61)], 1.5, 'rubber'), ([(-18, 23, 42), (-23, 24, 50), (-20, 24, 60), (-17, 24, 66)], 1.3, 'rubber'), ([(4.4, 26, 40), (4.6, 28, 47), (1, 27, 53)], 1, 'steel'), ([(-4, 30, 27), (4, 32, 24), (12, 29, 17)], 1.1, 'rubber'))]
    return join('skbeltmachine', flat(P))
def belt_cleat(p, r0, q, r1, t, s):
    a = math.atan2(q[1]-p[1], q[0]-p[0]); b = s*math.acos((r0-r1)/math.hypot(q[0]-p[0], q[1]-p[1])); n = (math.cos(a+b), math.sin(a+b)); u = (-n[1], n[0]); r = r0+(r1-r0)*t; c = (p[0]+(q[0]-p[0])*t+n[0]*r, p[1]+(q[1]-p[1])*t+n[1]*r)
    return ccw([(c[0]+n[0]*i+u[0]*j, c[1]+n[1]*i+u[1]*j) for i, j in ((-.4, -.7), (.75, -.45), (.75, .45), (-.4, .7))])
BELTM = [((-24, -36, -.5), (28.6, 32.8, 12.2)), ((-22.6, -11.5, 12), (26, 30, 54)), ((-22.6, -18.5, 53), (15, 32, 85)), ([(-12, 60), (-3, 78.4), (6, 74), (25, 38), (24, 25), (14, 26)], -40, -18.4)][:3]

# --- cave door frame: rusty steel, half of it, x > 0 --------------------------------------------------------------------------------
def cave_frame():
    """32 deep, 96 wide, 137 high round a sliding door, with a lamp box over the lintel"""
    out = [(48, -7), (48, 108), (46.6, 112.2), (43.4, 115.4), (40.2, 118.6), (36, 120), (0, 120)]; P = []
    post = [(-3, 48), (16, 48), (16, 44.2), (10.6, 40.4), (2.1, 40.4), (2.1, 42), (-3, 42)]
    J = [Hz(post, -.5, 108, 'paint', .35, 3)]+[Hz([(-3.3, 48.3), (16.3, 48.3), (16.3, 42.5), (12.2, 39.8), (12.2, 39.2), (2.3, 39.2), (2.3, 46), (-3.3, 46)], z0, z1, 'frame', .35, 3) for z0, z1 in ((.3, 3), (103, 107.4))]
    # inner cheek: ribbed liner, cable, lamp niches; outer face: long plate with rivets
    J += [Hz([(2.4, 41), (10.2, 41), (13.2, 43), (13.2, 44), (2.4, 44)], z0, z1, 'frame', .25) for z0, z1 in ((5, 46), (66, 101))]+[Hz(rr(3.4, 39.75, 9.2, 40.8, .3), z, z+1.6, 'frame', .15) for z in list(np.arange(8, 45, 4.4))+list(np.arange(69, 100, 4.4))]
    J += [Wx(rr(43.2, 4, 47.2, 104, .8), 15.6, 16.35, 'frame', .2), Wx(rr(44, 9, 46.4, 40, .7), 16.1, 16.7, 'dark', .15)]+[bolt((16.3, 45.2, z), OX, .6, .4, 'steel', 'hex') for z in (6.6, 44, 58, 74, 88, 101)]+[Wx(rr(43.8, 60+k*5, 46.6, 62.4+k*5, .5), 16.2, 16.8, 'accent', .15) for k in range(2)]
    c = Matrix.Translation((13.3, 41.9, 0)) @ R(35, 'Z'); J += moved([Hz(rr(-2.4, -.5, 2.4, .3, .25), 48.4, 63.6, 'dark', .15), Hz(rr(-2.3, -.9, 2.3, -.2, .25), 47.4, 49.4, 'steel', .15), Hz(rr(-2.3, -.9, 2.3, -.2, .25), 62.6, 64.6, 'steel', .15)], c)
    J += [Hz([(9.6, 33.4), (16, 39.4), (16, 45), (2.2, 45), (2.2, 33.4)], -.4, 2.4, 'frame', .3), Hz([(9.6, 34.4), (15, 39.6), (15, 45), (2.4, 45), (2.4, 34.4)], 2, 6.4, 'paint', .6), Hz([(9.8, 37.4), (15.4, 42), (15.4, 46), (2.2, 46), (2.2, 37.4)], 100, 112, 'paint', .6), sweep(fillet([(11.6, 38.8, 7), (11.9, 39.7, 12), (11.9, 39.7, 96), (11.4, 38.8, 101)], 2), .6, 'rubber', n=12)]
    J += [Fy(rr(-1, 6+k*25, 14.4, 27+k*25, 1.2), 47.3, 48.15, 'frame', .2) for k in range(4)]+[bolt((13, 48.1, z), OY, .5, .3, 'steel', 'hex') for z in (8, 25, 33, 50, 58, 75, 83, 100)]
    P += both_y_(J)
    # lintel, sill with a tread and the slot of the door leaf
    lint = lambda x0, x1, m, e=.35: Wx([(-48, 107), (-46.6, 112.2), (-43.4, 115.4), (-40.2, 118.6), (-36, 120), (36, 120), (40.2, 118.6), (43.4, 115.4), (46.6, 112.2), (48, 107), (44, 107), (39.6, 113), (36, 116), (-36, 116), (-39.6, 113), (-44, 107)], x0, x1, m, e, 3)
    P += [lint(2.1, 16, 'paint'), Wx(rr(-38, 116.6, 38, 119.6, .5), -3, 14, 'dark', .1), Wx([(-36, 112), (36, 112), (39, 114.6), (39, 117), (-39, 117), (-39, 114.6)], 2.1, 10, 'paint', .35), Wx(rr(-41, 115.6, -21, 119, .8), 15.6, 16.4, 'frame', .2), Wx(rr(21, 115.6, 41, 119, .8), 15.6, 16.4, 'frame', .2)]
    P += [Wx([(-47.8, -7), (47.8, -7), (47.8, -.3), (-47.8, -.3)], -3, 16, 'paint', .3), Wx(rr(-39.6, -3, 39.6, 0, .3), 2.1, 3.4, 'steel', .15), Wx(rr(-33, -2, 33, -.05, .3), 14.2, 15.6, 'steel', .15)]+[Hz([(x+a_*1.1-b_*.35, y+a_*1.1*t+b_*.35*t) for a_, b_ in ((-1, -1), (1, -1), (1, 1), (-1, 1))], -.5, .02, 'frame', 0) for i, x in enumerate(np.arange(5.2, 13.6, 2.7)) for j, y in enumerate(np.arange(-31, 32, 2.95)) for t in ((1,) if (i+j) % 2 else (-1,))]
    # lamp box: hood, frame of the grate, cooling ribs
    hood = [(-3, 129.8), (16, 129.8), (20.9, 126.5), (24.4, 124)]
    P += [Fy(hood+[(20.8, 121.6), (17, 112.4), (-3, 112.4)], s*15.4, s*19.8, 'paint', .4, 3) for s in (-1, 1)]+[Fy(hood+[(23.4, 122.6), (19.8, 122.6), (14, 126), (-3, 126)], -16, 16, 'paint', .4, 3), Fy([(-3, 112.6), (16.6, 112.6), (18.4, 116), (18.4, 121), (-3, 127)], -16, 16, 'dark', .1), Fy([(17.2, 112.2), (18.8, 112.2), (20.6, 115.2), (19.4, 116)], -15.6, 15.6, 'frame', .1)]
    P += [Fy([(18.6, 111.9), (24.6, 115.9), (24.6, 116.7), (24.2, 116.7), (18.3, 112.7)], y-.35, y+.35, 'steel', .1) for y in (-15.2, 15.2)]+[Fy(rr(24, 115.8, 24.68, 124, .1), y-.4, y+.4, 'steel', .08) for y in (-15.1, 15.1)]+[Hz(rr(24, -15.4, 24.68, 15.4, .1), z, z+.6, 'steel', .08) for z in (115.8, 123.3)]
    P += [Hz(rr(-3, y, 13.6, y+1.6, .3), 129.4, 130.3, 'frame', .15) for y in np.arange(-15, 14, 4.2)]+[bolt((x, s*19.8, z), (0, s, 0), .55, .35, 'steel', 'hex') for s in (-1, 1) for x, z in ((3, 115), (15, 115), (3, 127.4), (15, 127.4))]+[Fy(rr(3.6, 117, 14.4, 125.6, 1), s*19.5, s*20.3, 'frame', .2) for s in (-1, 1)]+[Fy(rr(5+k*3, 118.4, 6.4+k*3, 124.2, .5), s*20.1, s*20.6, 'dark', .12) for k in range(3) for s in (-1, 1)]
    return halfx(join('cavedoor2frm', flat(P)))
def both_y_(objs): return moved(dup(objs), Matrix.Diagonal((1, -1, 1, 1)))+objs
def cave_lights():
    g, d, l = 'textures/decals/lightgrate', 'textures/base_door/doorlightcav', 'textures/base_door/doorlight'; Q = lambda *p: tuple(p)
    for s in (1, -1):
        def face(m, a, b, c, e, u0, u1, v0, v1):   # (x, z) of the lower and upper edge, y0 to y1
            q = [((s*a[0], -15.3, a[1]), (u1, v0)), ((s*a[0], 15.3, a[1]), (u0, v0)), ((s*b[0], 15.3, b[1]), (u0, v1)), ((s*b[0], -15.3, b[1]), (u1, v1))]; q = q if s > 0 else q[::-1]; return (m, *[p for p, _ in q], tuple(t for _, t in q))
        yield face(d, (18.7, 112), (20.8, 116), 0, 0, 0, 1, 0, .43); yield face(d, (20.8, 116), (20.9, 121.3), 0, 0, 0, 1, .43, 1); yield face(g, (24.7, 116), (24.7, 123.9), 0, 0, 0, 5.03, .34, 1.02); yield face(g, (18.7, 112), (24.7, 116), 0, 0, 0, 5.03, 0, .34)
        q = [(s*21.4, -3.5, 116.2), (s*21.4, 4, 116.2), (s*21.4, 4, 117.7), (s*21.4, -3.5, 117.7)]; t = ((1, 0), (1, 0), (1, 1), (1, 1)) if s > 0 else ((0, 0), (0, 0), (0, 1), (0, 1)); yield ('textures/sfx/flare_cv'+('2' if s > 0 else ''), *(q if s > 0 else q[::-1]), t if s > 0 else t[::-1])
        for y in (1, -1): q = [(s*12, y*41, 50), (s*14.6, y*42.8, 50), (s*14.6, y*42.8, 62), (s*12, y*41, 62)]; t = ((.99, 1), (.99, 0), (0, 0), (0, 1)); f = s*y > 0; yield (l, *(q[::-1] if not f else q), t[::-1] if not f else t)
CAVEF = [((-16, s*40 if s > 0 else -48, -7), (16, 48 if s > 0 else -40, 112)) for s in (1, -1)]+[((-16, -48, -7), (16, 48, 0)), ((-16, -44, 112), (16, 44, 120)), ((-24.7, -19.8, 112), (24.7, 19.8, 130))]

# --- frame round the gate of the Sabaoth arena: half of it, x > 0 -------------------------------------------------------------------
def gate_frame():
    """873 wide, 285 high, 37 deep: two slanted legs with ribbed panels, a stepped lintel. Its front looks along -y"""
    q = lambda p, y0, y1, m, e=1, s=2: Fy(p, y0, y1, m, e, s); P = [q([(0, 97), (106, 97), (127, 76), (127, -100), (431, -100), (436.6, -92.5), (175.8, 167.5), (160, 172.4), (96, 172.4), (60, 178), (0, 178)], -20, .2, 'dark', 0)]
    # along a leg: u from the foot (0) to the shoulder (1); across: v from the outer edge
    A, B_ = Vector((436.6, -92.5)), Vector((175.8, 167.5)); d = (B_-A).normalized(); n = Vector((-d.y, d.x)); n = n if n.x < 0 else -n; at2 = lambda s, v: tuple(A+d*s+n*v)
    S = lambda s0, s1, v0, v1, c=6: [at2(s, v) for s, v in ((s0+c, v0), (s1-c, v0), (s1, v0+c), (s1, v1-c), (s1-c, v1), (s0+c, v1), (s0, v1-c), (s0, v0+c))]
    L = (B_-A).length; P += [q([(431, -100), (436.4, -92.5), (175.8, 167.3), (165, 170.4), (112, 120), (322, -92), (322, -100)], -30, -4, 'frame', 2.4, 3)]
    foot = lambda p: [(x, max(z, -99.6)) for x, z in p]
    for k, (s0, s1) in enumerate(((22, 96), (100, 190), (194, 284), (288, 362))): P += [q(foot(S(s0, s1, 7, 50, 8)), -35.8, -24, 'paint', 1.8, 3), q(S(s0+12, s1-12, 16, 41, 7), -37.2, -34, 'frame' if k % 2 else 'dark', .9)]+[bolt((*(lambda p: (p[0], -35.8, p[1]))(at2(s, v)),), OUTY, 1.8, 1.4, 'steel', 'hex') for s in (s0+7, s1-7) for v in (13, 44)]
    P += [q(S(36+k*9, 41+k*9, 20, 37, 2), -38.4, -36, 'paint', .6) for k in range(6)]+[q(S(120, 170, 21, 36, 5), -38, -35, 'accent', .8), q(S(128, 162, 25, 32, 3), -39, -37, 'dark', .5)]+[q(S(212+k*11, 218+k*11, 20, 37, 2), -36.6, -33, 'frame', .6) for k in range(6)]+[q(S(306, 344, 22, 35, 5), -38.4, -36, 'steel', .8)]
    P += [q(S(12, L-2, 53.6, 60, 2), -33.6, -20, 'frame', 1), q(S(16, L-30, 62.6, 70, 3), -30, -20, 'steel', 1)]+[q(S(s, s+7, 52, 72, 2), -35, -20, 'frame', .8) for s in range(40, 330, 58)]
    # ribbed triangle between leg and doorway
    tri = [(133, -96), (133, 78), (147, 78), (312, -87), (312, -96)]; P += [q(tri, -25.6, -10, 'frame', 1.4), q([(142, -88), (142, 58), (286, -86), (286, -88)], -23, -8, 'dark', .4)]
    P += [q([(146, z), (min(278, 200-z*1.0-14), z), (min(278, 200-z*1.0-14)-9, z+8.4), (146, z+8.4)], -25.8, -16, 'paint', 1.3, 3) for z in range(-84, 24, 14)]+[q([(144, 34), (156, 34), (144, 46)], -25.4, -16, 'frame', .6)]
    P += [q(p, -27.4, -20, 'frame', .9) for p in ([(300, -96), (320, -96), (320, -78), (300, -74)], [(134, 60), (150, 60), (150, 82), (134, 86)])]+[bolt((x, -27.4, z), OUTY, 1.6, 1.2, 'steel', 'hex') for x, z in ((310, -90), (310, -80), (142, 66), (142, 78))]
    # jamb of the doorway: deep plates, lamps' slots, rubber seal
    P += [q([(125.7, -100), (138, -100), (138, 72), (110, 99.6), (0, 99.6), (0, 94.4), (105, 94.4), (125.7, 73.4)], -16, .2, 'frame', .6, 3), q([(127, -97), (131.4, -97), (131.4, 74.6), (107.6, 98.4), (0, 98.4), (0, 95.4), (106.4, 95.4), (127, 74.6)], -18.4, -10, 'rubber', .5)]
    P += [Hz(rr(125.2, -13.6, 127, -2, .6), z, z+22, 'paint', .4) for z in (-92, -66, -40, -14, 12, 38)]+[Hz(rr(124.9, -10.4, 126, -5.2, .4), z+5, z+17, 'dark', .2) for z in (-92, -66, -40, -14, 12, 38)]+[Wx(rr(-14, 93.6, -2, 96, .6), x, x+22, 'paint', .4) for x in (2, 28, 54, 80)]
    # lintel: broad visor, arrow plates, raised bridge in the middle
    vis = [(0, 104), (108, 104), (128, 96), (150, 118), (112, 157), (0, 157)]; P += [q(vis, -33.4, -10, 'paint', 2.2, 3), q([(0, 108.6), (98, 108.6), (114, 104), (126, 115), (100, 141), (0, 141)], -35.6, -30, 'frame', 1.4, 3), q([(0, 113), (12, 113), (26, 121), (72, 121), (82, 113), (104, 113), (108, 119), (96, 134), (0, 134)], -37, -33, 'dark', .8)]
    P += [q([(6+k*13, 124), (14+k*13, 124), (17+k*13, 131), (9+k*13, 131)], -38.2, -35, 'steel', .5) for k in range(6)]+[q(rr(86, 118, 98, 126, 2), -38.6, -35, 'accent', .7)]+[bolt((x, -35.6, z), OUTY, 1.5, 1.2, 'steel', 'hex') for x, z in ((6, 137.4), (40, 137.4), (74, 137.4), (98, 137.4), (118, 115))]
    P += [q([(0, 143.6), (99, 143.6), (90, 155), (0, 155)], -34.6, -28, 'frame', 1)]+[q(rr(8+k*15, 146.6, 18+k*15, 151.6, 1.4), -35.6, -32, 'dark', .5) for k in range(5)]
    P += [q([(0, 150), (92, 150), (95, 170), (84, 178), (60, 178), (52, 184), (0, 184)], -22.4, -2, 'paint', 1.6, 3), q([(0, 158), (39.8, 158), (39.8, 175), (33.6, 183.6), (0, 183.6)], -29, -18, 'frame', 1.6, 3), q(rr(-10, 162, 32, 176, 2), -30.4, -26, 'dark', .8), q(rr(-10, 165, 24, 173, 1.6), -31.4, -28, 'lamp', .7)]+[q(rr(50+k*9, 161, 56+k*9, 174, 1.6), -23.6, -18, 'dark', .5) for k in range(4)]
    P += [q([(98, 160), (120, 158), (160, 158), (170, 164), (160, 171.8), (98, 171.8)], -26, -8, 'paint', 1.6, 3), q(rr(108, 161, 150, 168, 2), -27.2, -22, 'frame', .7)]+[Hz(rr(4+k*21, -18, 20+k*21, -4, 1.6), 176+(7.4 if k < 2 else 0), 178.6+(7.4 if k < 2 else 0), 'frame', .6) for k in range(3)]
    o = halfx(join('sab_doorframe', flat(P))); bm = bmesh.new(); bm.from_mesh(o.data); bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=(0, 0, -100), plane_no=(0, 0, -1), dist=.001, clear_outer=True); bm.to_mesh(o.data); bm.free(); return o   # the legs end at the floor
GATEF = [('column', ccw([(s*x, y) for x, y in ((125.7, 0), (125.7, -16), (147, -26), (322, -36), (436, -24), (436, 0))]), -100, -60) for s in (1, -1)]+[c for s in (1, -1) for c in (('column', ccw([(s*x, y) for x, y in ((125.7, 0), (125.7, -16), (147, -26), (300, -36), (380, -24), (380, 0))]), -60, 0), ('column', ccw([(s*x, y) for x, y in ((125.7, 0), (125.7, -16), (147, -26), (240, -36), (320, -24), (320, 0))]), 0, 60))]+[((-250, -36, 95), (250, 0, 158)), ((-168, -28, 158), (168, 0, 184))]

# --- lift door leaf of the Delta labs that slides behind another ---------------------------------------------------------------------
def inner_leaf():
    """44 x 4 x 128 plain steel leaf, grille and stripes at its foot"""
    f = lambda q, d0, d1, m, e=.15, s=2: Fy(q, 2-d0, 2-d1, m, e, s); b = f(rect(-22, 0, 22, 128), 0, 1.6, 'paint', 0); cut(b, f(rr(-19, 34, 19, 43.6, 1), .7, 9, 'dark', 0), f(rr(-19, 3.4, 19, 30, 1.2), 1.2, 9, 'dark', 0), f(rr(-15.6, 100, 15.6, 120, 1.6), 1.1, 9, 'dark', 0)); P = [bevel(b, .15, 2, 30)]
    P += [f(rr(-17.6+(k % 9)*4+(.0 if k//9 % 2 else 1.4), 35.2+k//9*2.2, -15+(k % 9)*4+(.0 if k//9 % 2 else 1.4), 36.4+k//9*2.2, .4), .6, 1.5, 'steel', .12) for k in range(36) if -15+(k % 9)*4+(.0 if k//9 % 2 else 1.4) < 18.4]
    P += [f(rr(-18.4, 4, 18.4, 29.4, 1), .9, 1.7, 'frame', .15), f(rr(-14.8, 100.8, 14.8, 119.2, 1.3), .8, 1.6, 'frame', .15)]+[f(rr(-12.6, 103+k*3.2, 12.6, 104.6+k*3.2, .6), 1.4, 1.85, 'dark', .1) for k in range(5)]
    P += [f(rr(-20.6, z0, -12, z1, .8), 1.4, 1.85, 'paint', .15) for z0, z1 in ((48, 70), (73, 96))]+[f(rr(-10, 48, 20.6, 96, 1), 1.4, 1.85, 'paint', .15), f(rr(12.4, 60, 17, 84, 1), 1.7, 1.99, 'dark', .1), f(rr(13.4, 61.4, 16, 82.6, .8), 1.8, 1.98, 'steel', .08)]
    P += [bolt((x, .1, z), OUTY, .55, .1, 'steel', 'socket') for x, z in ((-18.6, 50), (-14, 68), (-18.6, 75), (-14, 94), (-8, 50), (18.6, 50), (-8, 94), (18.6, 94), (5, 50), (5, 94))]+[bolt((x, .3, z), OUTY, .5, .25, 'steel', 'socket') for x in (-20.4, 20.4) for z in (2, 32, 45.6, 98, 125)]
    return join('delelevin', both(P, 2))
def leaf_stripes(v, P, pc):
    x, y, z = P.T; on = (np.abs(x) < 17.4) & (z > 5) & (z < 28.4) & (np.abs(y-2) > 1.55) & (np.modf(((x*np.sign(y-2)+z)/7)+20)[0] < .5); pc = pc.copy(); pc[on] = (.33, .25, .05); return pc
LEAFIN = [((-22, 0, 0), (22, 4, 128))]

# --- radar dish: half of it, x > 0. Its axis is y, it looks along +y -----------------------------------------------------------------
def dish():
    turn = Matrix.Rotation(-math.pi/2, 4, 'X')   # built along z, laid down so that z becomes y
    back = depth_curve([(0, 0), (56.9, 0), (109.6, 15.4), (150, 41), (189.9, 71.7), (211.8, 108.8)]); face = depth_curve([(0, 5.9), (56.2, 11.1), (108.4, 26.3), (153.5, 50.5), (188, 82.1), (204.9, 110.6)])
    P = [arc(back+[(211.8, 110.4), (209, 112), (206, 112)]+face[::-1], -90, 90, 'paint', 0, 1, 60)]; zf, zb = lambda r: float(np.interp(r, *zip(*face))), lambda r: float(np.interp(r, *zip(*back)))
    for k in range(9):   # ribs on the back, seams and bolts on the face
        a = -80+20*k
        P += [arc([(r, zf(r)-.5) for r in np.linspace(30, 203, 16)]+[(r, zf(r)+.9) for r in np.linspace(203, 30, 16)], a+10-.35, a+10+.35, 'dark', 0, 1, 2)] if k < 8 else []
        P += polar([bolt((0, 0, 0), Z, 1.3, 1, 'steel', 'hex')], a+7.4, 199, zf(199)+.6)+polar([bolt((0, 0, 0), Z, 1.3, 1, 'steel', 'hex')], a-7.4, 120, zf(120)+.4)
    P += [arc([(r-1.6, zf(r-1.6)-.3), (r+1.6, zf(r+1.6)-.3), (r+1.6, zf(r+1.6)+1), (r-1.6, zf(r-1.6)+1)], -90, 90, 'frame', .3, 2, 60) for r in (56, 110, 156)]+[arc([(r-3, zb(r-3)+.5), (r+3, zb(r+3)+.5), (r+3, zb(r+3)-4), (r-3, zb(r-3)-5)], -90, 90, 'frame', .6, 2, 60) for r in (62, 126)]
    P += [arc([(204, 104), (213, 106), (214, 112), (210, 115), (204, 113)], -90, 90, 'frame', .9, 3, 60)]
    # back: leaning armour plates around the rim with a step in each, a sunk lattice inside them
    def slab_(r0, r1, a0, a1, lean, h, m, e, up=0):
        S = []
        for r in np.linspace(r0, r1, 12):
            t = (r-r0)/(r1-r0); mid = [math.radians(x+lean*t) for x in np.linspace(a0+3*abs(t-.5), a1-3*abs(t-.5), 7)]
            S.append([(r*math.cos(q), r*math.sin(q), zb(r)+.4-up) for q in mid]+[(r*math.cos(q), r*math.sin(q), zb(r)-h-up) for q in mid[::-1]])
        return bevel(loft('plate', S, m), e, 2, 30)
    for k in range(-3, 4):
        a = 32*k; P += [slab_(133, 205, a-14.4, a+14.4, 18, 5, 'paint', 1), slab_(150, 190, a-7.4, a+8.6, 11, 1.6, 'frame', .5, 4.6), slab_(141, 146, a-7, a+3, 1, 1, 'steel', .3, 4.6)]
        P += [q for r, d in ((139, -10.4), (139, 11.6), (199, 5.6), (199, 26)) for q in polar([bolt((0, 0, 0), (0, 0, -1), 1.8, 1.6, 'steel', 'hex')], a+d, r, zb(r)-4.6)]
    P += [arc([(r, zb(r)+.4) for r in np.linspace(66, 122, 12)]+[(r, zb(r)-1) for r in np.linspace(122, 66, 12)], -90, 90, 'dark', 0, 1, 60)]+[arc([(r-.9, zb(r)+.2), (r+.9, zb(r)+.2), (r+.9, zb(r)-3), (r-.9, zb(r)-3)], -90, 90, 'accent', .2, 1, 60) for r in range(74, 120, 9)]
    P += [slab_(65, 123, a-.6, a+.6, 0, 3.4, 'accent', .2) for a in range(-87, 90, 6) if a % 45]+[slab_(64, 125, a-4, a+4, 0, 6, 'frame', .8) for a in (-90, -45, 0, 45, 90)]+[slab_(76, 113, a-1.6, a+1.6, 0, 1, 'dark', .3, 5.8) for a in (-45, 0, 45)]
    # gearbox behind, receiver on its stem in front, three struts
    P += [arc([(.01, 2), (54, 2), (54, -5), (46, -11), (.01, -11)], -90, 90, 'frame', 1, 3, 48), arc([(.01, -10), (30, -10), (30, -16), (26, -19), (.01, -19)], -90, 90, 'dark', .8, 3, 40)]+[q for a in range(-75, 90, 30) for q in polar([bolt((0, 0, 0), (0, 0, -1), 2.6, 2, 'steel', 'hex')], a, 50, -7.4)+polar([Hz(rr(-9, -5, 6, 5, 2), -14, -10, 'paint', .7)], a, 38)]
    P += [arc([(.01, 5), (30, 5), (28, 12), (25, 14), (25, 78), (22, 86), (14, 94), (.01, 94)], -90, 90, 'frame', .8, 3, 40), arc([(24, 30), (26.4, 31), (26.4, 37), (24, 38)], -90, 90, 'steel', .4, 2, 40), arc([(24, 62), (26.4, 63), (26.4, 69), (24, 70)], -90, 90, 'steel', .4, 2, 40), arc([(.01, 93), (9, 93), (6, 103), (.01, 103)], -90, 90, 'dark', .6, 3, 32)]+[q for a in range(-72, 90, 36) for q in polar([Wx(rr(-3, 42, 3, 58, 1.2), 24.4, 25.8, 'dark', .4)], a)]
    P += [arc([(.01, 206), (12, 206), (15, 209), (15, 245), (8.5, 253.7), (.01, 253.7)], -90, 90, 'paint', .8, 3, 36), arc([(14, 214), (16.6, 215), (16.6, 221), (14, 222)], -90, 90, 'steel', .4, 2, 36), arc([(14, 236), (16.2, 237), (16.2, 241), (14, 242)], -90, 90, 'accent', .4, 2, 36), arc([(.01, 200), (7, 197), (10, 206.5), (.01, 206.5)], -90, 90, 'dark', .4, 2, 32)]
    for a in (-90, 30):   # strut in the plane at the angle a: box beam with lacing
        u = Vector((math.cos(math.radians(a)), math.sin(math.radians(a)), 0)); p0, p1 = u*166+Vector((0, 0, 60)), u*10+Vector((0, 0, 239)); w = Vector((-u.y, u.x, 0)); n_ = (p1-p0).normalized().cross(w)
        P += [sweep([tuple(p+w*i*3.2+n_*j*3.2) for p in (p0, p1)], 1.5, 'steel', n=12) for i, j in ((1, 1), (1, -1), (-1, 1), (-1, -1))]+[sweep([tuple(p0.lerp(p1, (k+(0 if s > 0 else 1)*1)/16)+w*i*3.2+n_*j*3.2) if e else tuple(p0.lerp(p1, (k+(1 if s > 0 else 0))/16)+w*i2*3.2+n_*j2*3.2) for e in (0, 1)], .7, 'frame', n=8) for k in range(16) for s in ((1,) if k % 2 else (-1,)) for i, j, i2, j2 in ((1, 1, 1, -1), (-1, 1, -1, -1), (1, 1, -1, 1), (1, -1, -1, -1))]
        P += [sweep([tuple(p0-(p1-p0)*.02), tuple(p0.lerp(p1, .05))], 7.4, 'frame', n=6), sweep([tuple(p0.lerp(p1, .95)), tuple(p1)], 6.4, 'frame', n=6)]
    return halfx(join('dish', moved(flat(P), turn)))
def depth_curve(p, n=26): r = np.linspace(p[0][0], p[-1][0], n); return [(max(.01, a), z) for a, z in zip(r, np.interp(r, *zip(*p))*.35+np.polyval(np.polyfit(*[np.array(c) for c in zip(*p)], 4), r)*.65)]
DISH = [('column', ccw([(-150, 40), (150, 40), (204, 111), (-204, 111)]), -150, 150), ('column', ccw([(-60, 0), (60, 0), (150, 41), (-150, 41)]), -150, 150), ((-15, 205, -15), (15, 253, 15)), ((-25, 5, -25), (25, 94, 25))]

# --- hexagon bars of the CPU walls ---------------------------------------------------------------------------------------------------
def hexbars(whole=True):
    """rods between knuckles on a hexagon of 56 radius, flat in y"""
    P = []; C = [(56*math.sin(math.radians(60*k)), 56*math.cos(math.radians(60*k))) for k in range(6)]; pairs = [(k, (k+1) % 6) for k in (range(6) if whole else (3, 4, 5))]
    for a, b in pairs:
        A, B_ = Vector((C[a][0], .1, C[a][1])), Vector((C[b][0], .1, C[b][1])); d = (B_-A).normalized(); n = Vector((-d.z, 0, d.x)); L = (B_-A).length; m = Matrix(((d.x, 0, n.x, A.x), (0, 1, 0, A.y), (d.z, 0, n.z, A.z), (0, 0, 0, 1)))
        P += moved([Wx([(-1.3, -.8), (-.8, -1.5), (.8, -1.5), (1.3, -.8), (1.3, .8), (.8, 1.5), (-.8, 1.5), (-1.3, .8)], 3, L-3, 'paint', .15), Fy(rr(9, -.5, L-9, .5, .4), -1.5, 1.5, 'dark', .1)]+[Wx(rr(-1.5, -1.75, 1.5, 1.75, .5), x-.9, x+.9, 'steel', .15) for x in (7, L/2, L-7)]+[Wx([(-1.4, -1.6), (1.4, -1.6), (1.4, 1.9), (-1.4, 1.9)], x-1.3, x+1.3, 'frame', .25) for x in (4, L-4)], m)
    for k in sorted({i for p in pairs for i in p}):
        m = T(C[k][0], .1, C[k][1]) @ Matrix.Rotation(math.radians(60*k), 4, 'Y'); P += moved([Fy([(-2.9, -2.6), (0, -4), (2.9, -2.6), (3.2, 0), (1.3, 2.9), (-1.3, 2.9), (-3.2, 0)], -1.5, 1.5, 'frame', .3, 3), disc((0, -1.85, -.4), OY, 1.7, 3.7, 'steel', .25, 28), disc((0, -2.0, -.4), OY, .8, 4, 'dark', .1, 6)], m)
    return join('cpuhex', flat(P))
def hexbars_half(): return hexbars(False)
HEXB = [((-51, -1.9, -30), (-44, 2.1, 29)), ((44, -1.9, -30), (51, 2.1, 29))]+[('slab', [(-50*s, 24*t), (-44*s, 24*t), (0, 50*t), (0, 58*t), (-50*s, 30*t)], -1.9, 2.1) for s in (1, -1) for t in (1, -1)]
HEXB2 = [HEXB[0], *HEXB[4:]]

# --- reactor tube: one ring with four lamps, half of it, x > 0. Its axis is x ----------------------------------------------------------
def reactor():
    """992 across, 419 long: shell, and eight groups of machines inside, a lamp in every second gap"""
    lay = Matrix(((0, 0, 1, 0), (1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 0, 1)))   # z of the parts becomes x; the angle runs from y to z
    A = lambda p, a0, a1, m, e=1, s=2, n=None: arc(p, a0, a1, m, e, s, n)
    P = [A([(496, -4), (496, 204), (490, 209.6), (426, 209.6), (420, 204), (420, -4)], -180, 180, 'paint', 0, 1, 96), A([(430, 206), (484, 206), (484, 211.4), (430, 211.4)], -180, 180, 'frame', 0, 1, 96)]
    for k in range(24): a = 15*k; P += polar([bolt((r, 0, 210.8), Z, 5, 4, 'steel', 'hex') for r in (440, 474)]+[Hz(rr(448, -14, 468, 14, 4), 210, 213.6, 'dark' if k % 2 else 'frame', 1)], a+7.5)+polar([Hz(rr(494, -9, 500, 9, 1.4), -4, 206, 'frame', 1)], a)
    def u(q, r0, r1, m, e=1.2, s=2):   # plate facing the middle: outline (tangent, x), between two radii
        return loft('plate', [[(r, a, b) for a, b in ccw(q)] for r in (r0, r1)], m) if not e else bevel(loft('plate', [[(r, a, b) for a, b in ccw(q)] for r in (r0, r1)], m), e, s, 30)
    for g in range(4):
        G = []
        # lamp holder: two arms, clamps at the end of the tube, and cooling plates behind
        G += [loft('arm', [[(r, y, z) for y, z in rr(-w, z0, w, z1, 3, 4)] for r, w, z0, z1 in ((424, 44, 140, 186), (380, 32, 142, 184), (350, 22, 145, 176), (322, 15, 146, 172), (290, 9, 148, 170))], 'paint'), u(rr(-7, 143, 7, 175, 3), 286, 300, 'frame'), u(rr(-34, -4, 34, 134, 5), 420, 372, 'dark', 1.5), u(rr(-26, -4, 26, 126, 4), 374, 352, 'frame', 2)]
        G += [u(rr(-22, 8+j*19, 22, 18+j*19, 3), 354, 344, 'steel', 1.4) for j in range(6)]+[disc((LAMP_R, 0, 134), Z, 25, 14, 'frame', 1.6, 48), disc((LAMP_R, 0, 124), Z, 22, 12, 'steel', 1, 48), disc((LAMP_R, 0, 60), Z, 20.4, 3, 'steel', .5, 48)]+[u([(s*26, 142), (s*40, 146), (s*40, 184), (s*22, 184)], 360, 392, 'accent', 1.4) for s in (-1, 1)]+[sweep(smooth([(318, s*10, 150), (330, s*30, 166), (366, s*44, 150), (404, s*50, 120)], 20), 4, 'rubber', n=14) for s in (-1, 1)]
        P += polar(G, 90*g)
        # block between two lamps: base with stepped cover, ribs, pipes and a hatch
        G = [u([(-150, -4), (150, -4), (150, 120), (126, 176), (-126, 176), (-150, 120)], 424, 372, 'frame', 4, 3), loft('hood', [[(r, y*k, z*k2) for y, z in ccw([(-104, -4), (104, -4), (104, 96), (84, 150), (-84, 150), (-104, 96)])] for r, k, k2 in ((374, 1, 1), (356, .97, .98), (338, .8, .86), (334, .76, .84))], 'paint')]
        G += [u(rr(-52, -4, 52, 74, 6), 336, 326, 'frame', 2.4, 3), u(rr(-40, -4, 40, 62, 5), 328, 321, 'dark', 1.6)]+[u(rr(-34, 6+j*12, 34, 12+j*12, 2.4), 323, 317, 'steel', 1.2) for j in range(5)]+[u(rr(-22, 88, 22, 114, 4), 336, 329, 'accent', 1.6), u(rr(-12, 97, 12, 105, 3), 330, 326, 'dark', .8)]
        for s in (-1, 1):
            G += [loft('fin', [[(r, s*y, z) for y, z in (rr(112, 6+j*24, 146, 20+j*24, 3, 4) if s > 0 else [(y, z) for y, z in rr(112, 6+j*24, 146, 20+j*24, 3, 4)][::-1])] for r in (376, 356)], 'steel') for j in range(5)]+[sweep(fillet([(368, s*92, 168), (344, s*78, 158), (326, s*62, 100), (326, s*62, -4)], 12), 6, 'steel', n=18), sweep(smooth([(372, s*120, 140), (356, s*108, 128), (340, s*86, 90), (342, s*84, 40), (352, s*92, -4)], 26), 4.6, 'rubber', n=14)]
            G += [bevel(cyl('c', (326, s*62, z), Z, 8.6, 9, 24, 'frame'), 1, 2) for z in (20, 70)]+[bolt((336.5, s*y, z), LX, 3.4, 2.6, 'steel', 'hex') for y, z in ((70, 12), (70, 100), (56, 118))]+[bolt((373, s*y, z), LX, 4, 3, 'steel', 'hex') for y, z in ((138, 132), (116, 166))]
        P += polar(G, 90*g+45)
    return halfx(join('reactortube', moved(flat(P), lay)))
def reactor_glow(n=24):
    """the game's glowing picture wrapped round each lamp: once over the side that looks at the middle, mirrored behind"""
    m = 'models/seneca/reactor/reactortubeglow'
    for a in range(4):
        c, s = [round(f(a*math.pi/2)) for f in (math.cos, math.sin)]; at_ = lambda x, t: (x, *(lambda r, w: (r*c-w*s, r*s+w*c))(LAMP_R-20*math.cos(t), 20*math.sin(t)))
        for k in range(n):
            t0, t1 = 2*math.pi*k/n-math.pi/2, 2*math.pi*(k+1)/n-math.pi/2; v = lambda t: .5+math.asin(max(-1, min(1, math.sin(t))))/math.pi*.94
            yield (m, at_(-126, t1), at_(-126, t0), at_(126, t0), at_(126, t1), ((0, v(t1)), (0, v(t0)), (1, v(t0)), (1, v(t1))))
LAMP_R = 322

# --- console of the communications floor: half of it, x > 0. Its screen looks up along -y ----------------------------------------------
def floor_console():
    """48 wide, 139 long: flat box that rises to a hood with a sunk screen"""
    side = [(0, 0), (0, 28.3), (-54.4, 28.3), (-91, 64.7), (-98.4, 68.8), (-103.4, 66.6), (-126, 44), (-134.6, 31.6), (-137, 20.6), (-134.4, 9.6), (-127.6, 0)]; P = []
    b = Wx(side, -2, 22.4, 'frame', 0); hole = [(-128, 45.6), (-106, 67.6), (-100, 61.4), (-122, 39.4)]; cut(b, Wx(hole, -40, 14.4, 'dark', 0)); P += [bevel(b, 1.6, 3, 30)]
    P += [Wx(inset(ccw(side), 3.2), 21, 23.4, 'paint', .6, 3), Wx([(-6, 5), (-6, 22.6), (-52, 22.6), (-58, 26), (-70, 14), (-70, 5)], 23, 24, 'frame', .35), Wx([(-60, 30), (-90, 59.4), (-96, 59.4), (-96, 48), (-74, 26)], 23, 24, 'frame', .35), disc((23, -113, 24), OX, 14, 1.1, 'frame', .4, 48), disc((23.9, -113, 24), OX, 10.4, .5, 'dark', .15, 48)]
    P += [disc((23.9, -113+8*math.cos(a), 24+8*math.sin(a)), OX, 1.7, .8, 'steel', .2, 16) for a in round_(8)]+[disc((23.9, -113, 24), OX, 4, 1, 'accent', .3, 32)]+[Wx(rr(-12-k*7, 8, -7.6-k*7, 19.6, 1.2), 23.8, 24.6, 'dark', .2) for k in range(6)]+[Wx([(-66-k*6, 34+k*6-3), (-62.6-k*6, 34+k*6), (-70-k*6, 41.4+k*6), (-73.4-k*6, 38+k*6)], 23.8, 24.6, 'steel', .2) for k in range(4)]+[bolt((24, y, z), OX, .9, .6, 'steel', 'hex') for y, z in ((-9, 21), (-50, 21), (-66, 7), (-9, 6.4), (-93, 57), (-93, 50))]
    P += [Wx(rr(-134.6, z, -130.6, z+7, .6), 22, 23.8, 'accent', .2) for z in (12, 24)]
    # screen: glass at the bottom of the hole, bezel, buttons under it
    t = T(0, -117, 56.6) @ Matrix.Rotation(math.radians(45), 4, 'X') @ T(0, 0, 0); P += moved([Hz(rr(-20, -14.4, 13.4, 14.4, 1), -7.4, -6.2, 'screen', .1), Hz([(13, -15), (14.6, -15), (14.6, 15), (13, 15)], -7, 1.0, 'dark', .15), Hz(rr(-20, 14.6, 15.4, 17, .4), -4, 1.1, 'dark', .2), Hz(rr(-20, -17, 15.4, -14.6, .4), -4, 1.1, 'dark', .2)]+[bolt((18.8, y, .1), Z, .8, .5, 'steel', 'socket') for y in (-13, 0, 13)], t)
    f = T(0, -130.3, 37.8) @ Matrix.Rotation(math.radians(55), 4, 'X'); P += moved([Hz(rr(-2, -5, 19, 5, 1), -1, .8, 'paint', .3)]+[Hz(rr(1+k*4.4, -3, 4+k*4.4, 0, .5), .6, 1.5, 'lamp' if k == 1 else 'dark', .15) for k in range(4)]+[Hz(rr(-2, 1.6, 17, 3.4, .4), .6, 1.2, 'dark', .1)], f)
    # nose under the buttons: ribs that follow its bend, louvres, framed marker lights on the edge
    nose = [(-133.4, 30.4), (-136.2, 20.6), (-133.6, 10.4), (-128.6, 2.6)]; out = lambda d: [(y-d*c, z+d*n) for (y, z), c, n in zip(nose, (.93, 1, .95, .85), (.3, .02, -.3, -.5))]
    P += [Wx(ccw(out(-1)+out(2.4)[::-1]), x-1.5, x+1.5, 'frame', .5, 3) for x in (2.6, 7.8, 13, 18.2)]+[Wx(ccw(out(-1)+out(.7)[::-1]), -2, 20.4, 'dark', .3)]
    P += [Fy(rr(3+k*5.2, 13, 7.4+k*5.2, 15, .6), -139.4, -136, 'steel', .15) for k in range(3)]
    P += [Wx(rr(y-4.6, z-2.2, y+4.6, z+2.2, 1), 23, 24.2, 'steel', .3) for y, z in ((-120, 45.4), (-130, 33))]+[Wx(rr(y-3.6, z-1.3, y+3.6, z+1.3, .6), 24, 24.9, 'accent', .2) for y, z in ((-120, 45.4), (-130, 33))]
    P += [disc((23, -84-6*i+3*(j % 2), 8+5.2*j), OX, 1.9, 1.5, 'dark', .3, 20) for i in range(3) for j in range(3)]
    # top of the low box and the slope behind the hood
    P += [Hz(rr(-2, -50, 17, -4, 1.6), 27, 29.4, 'paint', .4, 3)]+[Hz(rr(1, -12-k*5, 13, -9.4-k*5, .9), 29.2, 30, 'dark', .2) for k in range(4)]+[Hz(rr(-2, -47, 14, -34, 1), 29.2, 30.2, 'frame', .3), Hz(rr(4, -44, 10, -37, .8), 30, 30.7, 'accent', .2)]+[bolt((15.2, y, 29.4), Z, .8, .5, 'steel', 'hex') for y in (-6.4, -27, -47.6)]
    g = T(0, -72.7, 46.5) @ Matrix.Rotation(math.radians(-45), 4, 'X'); P += moved([Hz(rr(-2, -20, 17, 21, 1.6), -1.4, 1.2, 'paint', .4, 3)]+[Hz(rr(-2, -15+k*4.4, 13, -12.6+k*4.4, .9), 1, 1.9, 'dark', .2) for k in range(5)]+[Hz(rr(-2, 9.4, 11, 17, 1), 1, 2.1, 'frame', .3)]+[bolt((15, y, 1.2), Z, .8, .5, 'steel', 'hex') for y in (-17.4, 0, 18.4)], g)
    P += [Fy(rr(-2, 5, 18, 23.6, 1.6), -1, .8, 'paint', .4)]+[Fy(rr(1+k*4.4, 8, 3.6+k*4.4, 20.6, .9), .6, 1.4, 'dark', .2) for k in range(4)]+[Hz([(0, 0), (25, 0), (25, -124), (22, -129), (0, -129)], -.3, 2.2, 'dark', .3)]
    return halfx(join('com_floor', flat(P)))
FLOORC = [((-24, -70, 0), (24, 0, 29)), ([(-54, 28), (-91, 65), (-98.4, 69), (-126, 44), (-137, 20), (-127, 0), (-54, 0)], -24, 24)]

# --- four bent legs that carry the ceiling ring of the same room ------------------------------------------------------------------------
def legs():
    """each leg is a box beam: flanges along its edges, web plates with holes between them"""
    C = [(-96, 56, 72), (-64, 56, 72), (-24, 24, 32), (0, 24, 24)]; at_ = lambda x: [float(np.interp(x, *zip(*[(c[0], c[k]) for c in C]))) for k in (1, 2)]
    def beam(q, xs, m, e=.3): return bevel(loft('beam', [[(x, at_(x)[0]+a, at_(x)[1]+b) for a, b in ccw(q)] for x in xs], m), e, 2, 30)
    X_ = (-96, -64, -24, 0); P = [beam(rect(-6, -6, 6, 6), X_, 'dark', 0)]+[beam([(s*u, t*v) for u, v in ((8, 8), (4.6, 8), (4.6, 6.8), (6.8, 4.6), (8, 4.6))], X_, 'paint', .35) for s in (-1, 1) for t in (-1, 1)]
    for x0, x1 in ((-93, -67), (-59, -45), (-43, -29), (-19, -3)):
        for k in range(4): r = lambda q: [(a, b) if k == 0 else (-b, a) if k == 1 else (-a, -b) if k == 2 else (b, -a) for a, b in q]; P += [beam(r(rect(-3.6, 5.4, 3.6, 7.0)), (x0, x1), 'frame', .3), beam(r(rect(-1.6, 6.8, 1.6, 7.6)), (x0+3, x1-3), 'accent' if k == 0 and x0 == -43 else 'steel', .2)]
    for x in (-94.5, -64, -44, -24, -1.6): P += [beam(rr(-9, -9, 9, 9, 1.6), (x-1.5, x+1.5), 'frame', .4)]+[bolt((x, at_(x)[0]+s*9*(k == 0)+(k == 1)*s*5, at_(x)[1]+s*9*(k == 1)+(k == 0)*t*5), (0, s*(k == 0), s*(k == 1)), .9, .6, 'steel', 'hex') for s in (-1, 1) for t in (-1, 1) for k in (0, 1) if k == 0 or t == 1]
    P += [sweep(smooth([(x, at_(x)[0]-s*8.2, at_(x)[1]-8.6) for x in np.linspace(-95, -.5, 24)], 60), .9, 'rubber', n=12) for s in (1,)]
    P = flat(P); P = moved(dup(P), Matrix.Diagonal((1, -1, 1, 1)))+P; return join('com_spid', moved(dup(P), Matrix.Diagonal((1, 1, -1, 1)))+P)
LEGS = [([(s*56-8, t*72-8), (s*56+8, t*72-8), (s*56+8, t*72+8), (s*56-8, t*72+8)], -96, -60) for s in (1, -1) for t in (1, -1)]+[([(s*24-8, t*28-10), (s*24+8, t*28-10), (s*24+8, t*28+10), (s*24-8, t*28+10)], -26, 0) for s in (1, -1) for t in (1, -1)]

# the ring in twelve pieces, and the machines inside it; every piece is an outline across the ring (y, z), stretched along x
def react_solid():
    p = lambda r, a: (r*math.cos(math.radians(a)), r*math.sin(math.radians(a))); S = [(ccw([p(424, a-15), p(496, a-15), p(496, a), p(496, a+15), p(424, a+15)]), -209.6, 209.6) for a in range(0, 360, 30)]
    return S+[([p(326, a-14), p(424, a-20), p(424, a+20), p(326, a+14)], -174, 174) for a in range(45, 360, 90)]+[([p(296, a-3), p(424, a-6), p(424, a+6), p(296, a+3)], s*160-24, s*160+24) for a in range(0, 360, 90) for s in (-1, 1)]
REACT = react_solid()
