# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Hatch surround, autopsy table, green Recycling door, slime grate, three tanks that stand on machines, double ceiling lamp, jackhammer."""
from works import *
from washroom import oval

def both_z(objs):
    q = flat(objs); return q+moved([link(bpy.data.objects.new('twin', o.data.copy())) for o in q], Matrix.Scale(-1, 4, Z))
def stripes_h(r, z0, z1, pitch, m):
    """diagonal warning stripes lying flat inside the convex outline r"""
    r = ccw(r); x0, x1, y0, y1 = min(p[0] for p in r), max(p[0] for p in r), min(p[1] for p in r), max(p[1] for p in r); w = x1-x0; out = []
    for k in range(-int(w/pitch)-1, int((y1-y0)/pitch)+2):
        y = y0+k*pitch; q = clip([(x0-1, y-1), (x1+1, y+w+1), (x1+1, y+w+1+pitch/2), (x0-1, y-1+pitch/2)], r)
        if q: out.append(H(ccw(q), z0, z1, m, .06, 1))
    return out

# ---- surround of the floor hatch, 128 x 128 with an eight-cornered opening, same from below ----
def hatch_rim():
    hole = [(40, -32), (40, 32), (32, 40), (-32, 40), (-40, 32), (-40, -32), (-32, -40), (32, -40)]
    b = H(rect(-64, -64, 64, 64), -6.9, 6.9, 'frame', 0); cut(b, H(hole, -9, 9, 'dark', 0)); P = [bevel(b, .3, 2, 30)]
    c = H(inset(hole, -6.4), 6.6, 8, 'paint', 0); cut(c, H(inset(hole, -1.6), 0, 9, 'dark', 0)); S = [bevel(c, .35, 3, 30)]
    r = H(inset(hole, -1.8), 6.5, 7.4, 'rubber', 0); cut(r, H(inset(hole, -.5), 0, 9, 'dark', 0)); S.append(bevel(r, .2, 2, 30))
    for sx in (-1, 1):
        for sy in (-1, 1):
            C = lambda q: ccw([(sx*x, sy*y) for x, y in q]); z = [(62.6, 22), (62.6, 62.6), (22, 62.6)]
            S += [H(C(z), 6.6, 7.4, 'rubber', .2), *stripes_h(inset(C(z), 1.2), 7.2, 7.62, 12, 'accent'), H(C([(63.6, 19), (63.6, 63.6), (19, 63.6), (19, 62.2), (62.2, 62.2), (62.2, 19)]), 6.6, 7.8, 'frame', .2)]
            S += [bolt((sx*x, sy*y, 7.4), Z, 1.5, .55) for x, y in ((57.8, 57.8), (57.8, 34), (34, 57.8))]+[bolt((sx*x, sy*y, 7.9), Z, .8, .35) for x, y in ((44, 20), (20, 44), (39.4, 39.4))]
    for a in range(4):   # middle of each side: sunk grip, hinge block or lock
        c, s = ((1, 0), (0, 1), (-1, 0), (0, -1))[a]; T = lambda q: ccw([(x*c-y*s, x*s+y*c) for x, y in q]); d = lambda x, y, z: (x*c-y*s, x*s+y*c, z)
        o = H(T(rr(48, -17, 62.6, 17, 1)), 6.5, 7.7, 'paint', 0); cut(o, H(T(rr(51, -11, 59.6, 11, 1.4)), 6.9, 9, 'dark', 0)); S += [bevel(o, .25, 2, 30)]+[bolt(d(x, y, 7.7), Z, .7, .28) for x in (49.8, 60.8) for y in (-14.6, 14.6)]
        if a % 2: S += [rod([d(55.3, -9, 6.9), d(55.3, -9, 7.4), d(55.3, 9, 7.4), d(55.3, 9, 6.9)], .55, 'steel', 14)]
        else: S += [H(T(rr(52, y, 58.6, y+4.4, .5)), 6.6, 7.7, 'steel', .25) for y in (-10, -2.2, 5.6)]
        P += [(W if a % 2 == 0 else F)(rr(y-2.4, -3, y+2.4, 3, .6), *sorted(((c or s)*39.2, (c or s)*40.6)), 'steel', .3) for y in (-22, 0, 22)]+[(W if a % 2 == 0 else F)(rr(-31, k*5-.6, 31, k*5+.6, .3), *sorted(((c or s)*39.6, (c or s)*40.6)), 'paint', .2) for k in (-1, 1)]
    return join('hatchrim', flat(P)+both_z(S))
HATCHRIM = [((40, -64, -8), (64, 64, 8)), ((-64, -64, -8), (-40, 64, 8)), ((-40, 40, -8), (40, 64, 8)), ((-40, -64, -8), (40, -40, 8))]+[('column', [(sx*32, sy*40), (sx*40, sy*32), (sx*40, sy*40)][::sx*sy*-1], -8, 8) for sx in (-1, 1) for sy in (-1, 1)]

# ---- autopsy table: steel tray with a drain on a flared foot ----
def tray(o=0, n=24):
    y = lambda x: 24-4*(max(0, abs(x)-10)/46)**1.6-o; xs = [-(56-o)+(112-2*o)*i/n for i in range(n+1)]; return [(x, -y(x)) for x in xs]+[(x, y(x)) for x in xs[::-1]]
def autopsy_table():
    t = H(tray(), 25, 31.6, 'paint', 0); cut(t, H(tray(1.6), 27.7, 40, 'paint', 0)); P = [bevel(t, .35, 3, 30), H(tray(3), 23.8, 25.2, 'frame', .3)]
    q = tray(.75); P += [rod([(x, y, 31.6) for x, y in q+q[:2]], .72, 'steel', 12)]
    # ribs that carry the body, falling to a drain with a sieve
    P += [H(ccw([(-51, y-.45), (30-abs(y)*.4, y-.45), (31-abs(y)*.4, y), (30-abs(y)*.4, y+.45), (-51, y+.45)]), 27.6, 28.05, 'paint', .15, 2) for y in (-16, -12, -8, -4, 0, 4, 8, 12, 16)]
    P += [ring(3.0, 4.4, 27.6, 28.1, 'steel', .15, 48), ring(0.5, 3.1, 27.5, 27.8, 'dark', .05, 40)]; P[-2:] = moved(P[-2:], T_((42, 0, 0))); P += [disc((42+1.9*math.cos(a), 1.9*math.sin(a), 27.7), Z, .32, .25, 'steel', .05, 10) for a in round_(8)]+[H(rr(39, -.28+k, 45, .28+k, .2), 27.7, 28, 'steel', .08, 1) for k in (-1.4, 0, 1.4)]
    # apron: handles, rail, label plates, switch box
    edge = lambda x: 24-4*(max(0, abs(x)-10)/46)**1.6
    for s in (-1, 1):
        for x in (-38, 38): y = edge(x); P += [F(rr(x-6, 26, x+6, 30.4, .6), *sorted((s*(y-.7), s*(y+.45))), 'frame', .2), rod([(x-4, s*y, 28.2), (x-4, s*(y+1.5), 28.2), (x+4, s*(y+1.5), 28.2), (x+4, s*y, 28.2)], .42, 'steel', 12)]
        P += [F(rr(-13, 26.2, 13, 30.2, .6), *sorted((s*23, s*24.4)), 'frame', .2), rod([(s*55.6, -12, 28.4), (s*57, -12, 28.4), (s*57, 12, 28.4), (s*55.6, 12, 28.4)], .5, 'steel', 12)]+[bolt((x, s*24.4, z), (0, s, 0), .4, .2) for x in (-12, 12) for z in (27, 29.4)]
    P += [disc((x, -24.4, 28.2), (0, -1, 0), .9, .6, m, .15, 24) for x, m in ((-8, 'accent'), (-5, 'steel'), (-2, 'steel'))]+[F(rr(2, 27.2, 9.6, 29.2, .3), -24.7, -24.2, 'dark', .1)]
    # foot
    O = lambda rx, ry, z: oval(0, 0, rx, ry, z, 2.5, 72)
    P += [bevel(loft('foot', [O(24.2, 16.1, 0), O(24.2, 16.1, 6.6), O(23, 15, 8), O(18.6, 12, 8.6)], 'frame'), .3, 3, 30), loft('neck', [O(18.4, 11.8, 8.2), O(17.6, 11.2, 11), O(17.8, 11.4, 15), O(20.6, 13.2, 18.6), O(28, 17, 21.8), O(37.5, 20.6, 23.6), O(38.4, 21, 24.4)], 'paint')]
    P += [bevel(loft('band', [O(18.2, 11.8, z) for z in (11.6, 13.2)], 'steel'), .15, 2, 30), bevel(loft('mat', [O(24.6, 16.5, z) for z in (0, 1.2)], 'rubber'), .2, 2, 30)]+[bolt((21.6*math.cos(a), 13.8*math.sin(a), 8.1), Z, .8, .45) for a in round_(8, .39)]
    for x in (-6.5, 0, 6.5): P += [bevel(W(ccw([(-20.4, 1.2), (-13, 1.2), (-13, 3.4), (-19.8, 2.4)]), x-2.4, x+2.4, 'rubber', 0), .3, 2, 30)]+[W(rr(-19.6+k*1.3, 2.4+k*.18, -19+k*1.3, 2.9+k*.18, .15), x-2, x+2, 'steel', .06, 1) for k in range(3)]
    return join('autable', flat(P))
AUTABLE = [('column', [(-56, -20), (-16, -24), (16, -24), (56, -20), (56, 20), (16, 24), (-16, 24), (-56, 20)], 24, 28), ('column', [(-24, -8), (-12, -16), (12, -16), (24, -8), (24, 8), (12, 16), (-12, 16), (-24, 8)], 0, 24)]

# ---- the green Recycling door: same build as the hazard door, without its screens ----
def green_frame():
    o = haz_frame(); S = []
    slant = lambda a, b, d0, d1: ccw([(25.5+6.7*t+.845*d, 118.6+10.6*t-.533*d) for t, d in ((a, d0), (a, d1), (b, d1), (b, d0))])
    S += [F(slant(.02, .98, -.6, .25), -21.4, 21.4, 'frame', .1)]+[F(slant(.14+k*.2, .24+k*.2, .1, .75), *y, 'dark', .15) for k in range(4) for y in ((-19, -7.4), (7.4, 19))]+[F(slant(.1, .9, .1, .6), -5.6, 5.6, 'paint', .15)]
    return join('greenfrm', [o]+both_x(S))
def green_lamps(): return [q for q in haz_lamps() if 'entitygui' not in q[0]]

# ---- half-round grate in front of a slime channel, leaning slats ----
def arc_(r, z=-15, n=56): a = math.asin(-z/r); return [(r*math.cos(t), r*math.sin(t)) for t in [-a+(math.pi+2*a)*i/n for i in range(n+1)]]
def slime_grate():
    R = [[(x, y, z) for x, z in arc_(ro)+arc_(ri)[::-1]] for y, ro, ri in ((5, 48, 34.8), (0, 48, 34.8), (-5.2, 47, 34.8), (-6.8, 45.6, 35.2), (-7.4, 44.2, 36.2))]; P = [bevel(loft('arch', R, 'paint'), .2, 2, 45)]
    P += [bevel(loft('lip', [[(x, y, z) for x, z in arc_(ro)+arc_(ri)[::-1]] for y, ro, ri in ((-7, 38.2, 34.0), (-8.1, 38, 34.2))], 'frame'), .25, 2, 45), bevel(loft('band', [[(x, y, z) for x, z in arc_(48.5)+arc_(46)[::-1]] for y in (1.2, 4.6)], 'frame'), .25, 2, 45)]
    for i, t in enumerate([math.radians(d) for d in range(-6, 187, 16)]):
        u, v = math.cos(t), math.sin(t); P.append(bolt((41.4*u, -7.3, 41.4*v), (0, -1, 0), 1.0, .6))
        if i in (3, 9): q = [(u*r-v*w, v*r+u*w) for r, w in ((36.4, -4), (46.4, -4.6), (46.4, 4.6), (36.4, 4))]; P += [F(ccw(q), -8.3, -6, 'frame', .35, 3)]+[bolt((u*r-v*w, -8.3, v*r+u*w), (0, -1, 0), .7, .4) for r in (38.4, 44.4) for w in (-2.8, 2.8)]
    for k in range(-3, 3):   # slat: wedge that hides the channel behind it
        q = [(1.2, -4.6), (2.5, -6.2), (3.6, -6.3), (6.4, -5.4), (7.0, -4.4), (9.9, 3.4), (9.4, 4.7), (8.4, 4.8), (1.0, 1.9), (.4, .9)]; top = (27, 34.5, 39, 39, 34.5, 25.5)[k+3]
        o = H(ccw([(x+13*k, y) for x, y in q]), -15, top, 'paint', .3, 3); P.append(o)
        P += [H(ccw([(x+13*k, y) for x, y in ((2.8, -6.6), (6.2, -5.6), (6.2, -5.1), (2.6, -6.1))]), -13, top-7, 'frame', .1)]+[bolt((4.4+13*k, -6.0, z), (.28, -.96, 0), .62, .5) for z in (-11, top-10)]
    P += [bevel(cyl('tie', (-33.6, 2.2, z), X, 1.1, 67.2, 20, 'steel'), .1, 1) for z in (-8, 9)]+[bevel(cyl('tie', (-24, 2.2, 25), X, 1.1, 48, 20, 'steel'), .1, 1)]
    return join('goovent', flat(P))
def GOO_(): return [('slab', [(r*math.cos(a), r*math.sin(a)) for r, a in ((35, a), (48, a), (48, b), (35, b))], -7.6, 5) for a, b in [(math.radians(-18+27*i), math.radians(9+27*i)) for i in range(8)]]
GOO = GOO_()+[((13*k+.3, -6.3, -15), (13*k+9.9, 4.8, t)) for k, t in ((-3, 27), (-2, 34.5), (-1, 39), (0, 39), (1, 34.5), (2, 27))]

# ---- three small tanks ----
def curved(r, a, w, z0, z1, d0, d1, m, e=.15):
    """plate bent round the z axis: middle angle a, width w along the wall, d0 to d1 above radius r"""
    n = max(3, int(w)); t = [a+(w/r)*(i/n-.5) for i in range(n+1)]; q = [((r+d0)*math.cos(k), (r+d0)*math.sin(k)) for k in t]+[((r+d1)*math.cos(k), (r+d1)*math.sin(k)) for k in t[::-1]]; return H(ccw(q), z0, z1, m, e)
def tank_big():
    P = [turned([(13.4, 0), (13.8, .4), (13.8, 1.6), (14.2, 2.0), (14.2, 17.6), (13.9, 17.9)], 'paint', 96), turned([(13.6, 17.6), (13.6, 18.6)], 'dark', 96), turned([(13.9, 18.3), (14.2, 18.6), (14.2, 26.4), (13.9, 27.3), (11.9, 30.9), (11.3, 31.3), (9.6, 31.3), (9.2, 30.9), (.01, 30.9)], 'frame', 96)]
    P += [ring(6.4, 8.6, 30.7, 31.7, 'paint', .3, 72), disc((0, 0, 30.8), Z, 5.2, .5, 'frame', .15, 64), ring(1.4, 2.2, 31.1, 31.6, 'steel', .12, 40), ring(13.6, 14.55, 24.4, 25.6, 'steel', .2, 96), ring(13.6, 14.5, 2.4, 3.4, 'steel', .2, 96)]+[bolt((9*math.cos(a), 9*math.sin(a), 31.3), Z, .45, .3) for a in round_(12)]
    for s in (0, 1):
        S = [F(ccw([(10.6, 0), (14.8, 0), (14.8, 7.8), (13.4, 10.4), (10.6, 10.6)]), -6.1, 6.1, 'frame', .35, 3), W(rr(-4.6, 1.4, 4.6, 7, .6), 14.6, 15.05, 'dark', .15)]+[W(rr(-3.8, 2.2+k*1.5, 3.8, 3+k*1.5, .3), 14.9, 15.4, 'steel', .1, 1) for k in range(3)]+[bolt((14.8, y, z), OX, .4, .25) for y in (-5.4, 5.4) for z in (.9, 7.2)]
        S += [curved(14.2, 1.05, 7, 5, 15, -.2, .45, 'frame'), curved(14.2, 1.05, 5.6, 6.2, 13.8, .3, .7, 'steel'), *[curved(14.2, -1.05, 7, 5+k*2.4, 6.4+k*2.4, -.2, .5, 'frame', .12) for k in range(5)], curved(14.2, 0, 8, 19.6, 23.4, -.2, .5, 'paint', .2), curved(14.2, 0, 6, 20.4, 22.6, .4, .75, 'dark', .1)]
        S += [disc((14.0*math.cos(a), 14.0*math.sin(a), 15.8), (math.cos(a), math.sin(a), 0), .7, .6, 'steel', .15, 24) for a in (.42, -.42)]; P += moved(flat(S), R_(s*math.pi, 4, 'Z'))
    return join('tecknob1', flat(P))
def tank_small():
    P = [turned([(5.0, 0), (5.3, .3), (5.3, 3), (5.6, 3.4), (7.0, 4.9), (7.2, 5.4), (7.2, 14.4), (6.9, 14.7), (6.9, 15.5), (7.2, 15.8), (7.2, 17.3), (6.9, 18), (5.8, 19.4), (5.3, 19.7), (.01, 19.7)], 'paint', 72), ring(4.8, 5.6, .5, 1.3, 'steel', .12, 60), ring(4.8, 5.6, 1.9, 2.7, 'steel', .12, 60), ring(6.4, 7.0, 14.6, 15.6, 'rubber', .15, 72)]
    s = H(rr(-4.4, -.55, 4.4, .55, .5), 19.2, 21, 'dark', 0); cut(P[0], s); P += [disc((0, 0, 18.9), Z, 4.6, .4, 'dark', .05), curved(7.2, -1.57, 5.6, 8.2, 13.4, -.1, .28, 'frame', .1)]
    for a in (0, 2.1, 4.2): P += [curved(7.2, a, 3.2, 6.2, 10.4, -.1, .4, 'frame', .15), curved(7.2, a, 1.6, 7, 9.6, .3, .7, 'steel', .12)]
    P += [disc((7.0*math.cos(a), 7.0*math.sin(a), 16.6), (math.cos(a), math.sin(a), 0), .42, .4, 'steel', .1, 16) for a in round_(8, .2)]
    return join('tecknob2', flat(P))
def tank_white():
    P = [turned([(13.7, .5), (14.4, .9), (14.7, 1.5), (14.7, 17.4), (14.4, 17.7)], 'paint', 96), turned([(14.1, 17.2), (14.1, 18.4)], 'dark', 96), turned([(14.4, 18.1), (14.7, 18.4), (14.65, 28), (14.2, 28.9), (12.8, 30.6), (10.8, 31.8), (7.6, 33), (3.2, 34), (2.7, 34.3), (.01, 34.3)], 'frame', 96)]
    P += [ring(14, 15.0, 26.6, 27.8, 'steel', .2, 96), ring(13.9, 15, 2.2, 3.2, 'steel', .2, 96), ring(5.2, 6.4, 33.1, 34.0, 'steel', .2, 60)]
    for i, a in enumerate(round_(4, .4)):
        P += [curved(14.7, a, 6.4, 1.6, 9.6, -.2, .55, 'frame', .3), curved(14.7, a, 4.6, 3, 8.4, .4, .85, 'dark', .15)]+[curved(14.7, a+(k-1)*.105, .7, 3.4, 8, .7, 1.1, 'steel', .1) for k in range(3)]
        b = a+math.pi/4; u, v = math.cos(b), math.sin(b); P += [curved(14.7, b, 3.4, 10.2, 14.6, -.2, .5, 'frame', .25), disc((14.9*u, 14.9*v, 12.4), (u, v, 0), 1.0, .7, 'steel', .2, 24), curved(14.7, a, 9, 20.4, 24.4, -.2, .35, 'steel', .2)]
    return join('tecknob3', flat(P))
KNOB = lambda r, z0, z1: [([(r*math.cos(a), r*math.sin(a)) for a in round_(8, .39)], z0, z1)]
KNOB1, KNOB2, KNOB3 = [[('column', *q) for q in KNOB(*k)] for k in ((14.6, 0, 31.7), (7.4, 0, 19.8), (14.9, .5, 34.3))]

# ---- double ceiling lamp ----
def pill(r, l, n=40): return [(r*math.cos(t), l+r*math.sin(t)) for t in [math.pi*i/n for i in range(n+1)]]+[(r*math.cos(t), -l+r*math.sin(t)) for t in [math.pi+math.pi*i/n for i in range(n+1)]]
def double_lamp():
    b = H(pill(7.6, 8), -19.4, -.6, 'paint', 0); cut(b, H(pill(6.6, 8), -30, -18.2, 'dark', 0), *[H([(x, y+s*8) for x, y in [(5.6*math.cos(a), 5.6*math.sin(a)) for a in round_(48)]], -30, -12, 'dark', 0) for s in (-1, 1)]); P = [bevel(b, .25, 2, 30)]
    P += [H(pill(8, 8), z0, z1, m, .3, 3) for z0, z1, m in ((-1.8, 0, 'frame'), (-8.4, -7.0, 'frame'), (-15.4, -14, 'frame'))]
    r = H(pill(8, 8), -20, -18.4, 'frame', 0); cut(r, H(pill(6.7, 8), -30, 0, 'dark', 0)); P.append(bevel(r, .3, 3, 30))
    for s in (-1, 1):
        S = [ring(4.7, 6.1, -19.2, -17.8, 'steel', .3, 64), turned([(.01, -18.6), (2, -18.5), (3.6, -18.1), (4.9, -17.4), (4.9, -16.8)], 'lamp', 56), turned([(5.5, -18), (5.1, -14), (3, -12.2), (.01, -12)], 'steel', 48)]+[rod([(4.9*math.cos(a), 4.9*math.sin(a), -18.6), (0, 0, -19.4), (-4.9*math.cos(a), -4.9*math.sin(a), -18.6)], .16, 'frame', 8) for a in (.4, 1.97)]
        P += moved(flat(S), T_((0, s*8, 0)))
    P += [bolt((s*5, 0, -18.3), (0, 0, -1), .5, .3) for s in (-1, 1)]+[H(rr(-2.4, -1.1, 2.4, 1.1, .4), -18.7, -18, 'frame', .15)]
    for s in (-1, 1): P += [W(rr(y-1.6, -13.4, y+1.6, -9, .4), *sorted((s*7.4, s*8)), 'frame', .2) for y in (-5.4, 0, 5.4)]+[W(rr(y-.9, -6.4, y+.9, -2.4, .3), *sorted((s*7.4, s*7.85)), 'dark', .1) for y in (-7, -4.2, -1.4, 1.4, 4.2, 7)]
    return join('doublegood', flat(P))

# ---- jackhammer left behind in the caves ----
def jackhammer():
    R = lambda a, b, z, c=1.6: [(x, y, z) for x, y in rr(-a, -b, a, b, c, 5)]; P = [bevel(loft('case', [R(5.2, 3.8, 32.1, 1.2), R(6, 5.4, 33.2), R(6, 6.4, 35), R(6, 6.4, 50), R(6, 5.6, 51.8), R(5, 4.2, 53, 1.2)], 'paint'), .2, 2, 35)]
    for s in (-1, 1):   # broad sides: air grille above, screwed cover below
        P += [F(rr(-4, 43, 4, 50, .8), *sorted((s*6, s*6.65)), 'dark', .2)]+[F(rr(-3.4, 43.8+k*1.55, 3.4, 44.7+k*1.55, .3), *sorted((s*6.4, s*6.95)), 'frame', .12, 1) for k in range(4)]+[F(rr(-4, 35.8, 4, 41.6, .7), *sorted((s*6, s*6.75)), 'frame', .2)]+[bolt((x, s*6.75, z), (0, s, 0), .4, .25) for x in (-3.4, 3.4) for z in (36.5, 40.9)]
        pod = [(-4.2, 36.4), (-2.2, 34.6), (2.2, 34.6), (4.2, 36.4), (4.2, 43), (.8, 47.4), (-4.2, 47.4)]; P += [W(ccw(pod), *sorted((s*5.6, s*9.2)), 'paint', .4, 3), W(ccw(inset(ccw(pod), 1)), *sorted((s*9, s*9.5)), 'frame', .15)]+[bolt((s*9.5, y, z), (s, 0, 0), .4, .25) for y, z in ((-2.6, 36.6), (2.6, 36.6), (-2.6, 45.8))]
        P += [bevel(cyl('stem', (s*9, 0, 41.7), (s, 0, 0), 1.5, 9.6, 28, 'steel'), .15, 1), bevel(cyl('collar', (s*9.2, 0, 41.7), (s, 0, 0), 2.6, 1.6, 36, 'frame'), .25, 2)]
        n, g = 27, []
        for i in range(n+1): x = 11.2+7.6*i/n; g.append((x, 2.42 if i % 3 else 2.15))
        g = [(11, 1.4), (11.1, 2.3)]+g+[(18.9, 2.5), (19.3, 2.2), (19.3, .01)]; P += [loft('grip', [[(s*x, r*math.cos(a)*(1 if s > 0 else -1), 41.7+r*math.sin(a)) for a in round_(28)] for x, r in g], 'rubber')]
    P += [rod([(-4, -4.6, 43.4), (-9, -5.6, 44), (-13, -3.6, 44), (-17, -3.2, 43.4)], .35, 'steel', 10), H(rr(-3.6, -2.6, 3.6, 2.6, .6), 52.8, 53.3, 'frame', .15), rod([(-3, 0, 53), (-3, 0, 54.2), (3, 0, 54.2), (3, 0, 53)], .4, 'steel', 12)]
    P += [bevel(cyl('inlet', (0, 6.2, 34.2), (0, 1, .1), 1.1, 2.6, 6, 'steel'), .15, 1)]
    # barrel, spring chuck, chisel
    P += [turned([(3.6, 32.4), (4, 31.8), (4, 28.8), (3.7, 28.6), (3.7, 28.1), (4, 27.9), (4, 19.4), (3.5, 18.4)][::-1], 'paint', 48), turned([(3.0, 18.6), (2.7, 17.4), (3.0, 16.4), (3.7, 14.2), (4, 13.5), (4, 10.7), (3.6, 10.2), (1.2, 10.2)][::-1], 'steel', 48)]+[ring(3.4, 4.25, z, z+1, 'steel', .15, 48) for z in (19.8, 30.2)]+[bolt((4*math.cos(a), 4*math.sin(a), 12.1), (math.cos(a), math.sin(a), 0), .55, .35) for a in round_(4, .78)]
    P += [curved(4, a, 2.6, 21.6, 27, -.1, .4, 'frame', .15) for a in round_(3, 1.57)]+[bevel(loft('bit', [[(x*k, y*q, z) for x, y in [(1.25*math.cos(a), 1.25*math.sin(a)) for a in round_(6)]] for z, k, q in ((0, .16, 1.35), (2.0, .8, 1.3), (4.4, 1, 1), (10.6, 1, 1))], 'steel'), .08, 1, 20)]
    return join('jackhammer', flat(P))
JACK = [((-6, -6.6, 32), (6, 6.6, 53)), ((-19.3, -2.5, 39.2), (19.3, 2.5, 44.2)), ((-4, -4, 10.2), (4, 4, 32)), ((-1.2, -1.7, 0), (1.2, 1.7, 10.2))]
