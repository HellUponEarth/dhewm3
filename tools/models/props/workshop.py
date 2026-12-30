# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Double lab sink and the kinked blast shutter with its hydraulic rams."""
import random
from facility import *
from furniture import bent
from washroom import oval, tube, screws
from engines import tube_path, bend
from office import slab
from hazard import ccw
from quarters import ringed

# ---- double sink, pressed from one sheet of steel ----
def sink2():
    top = H(rr(-19.15, -11, 19.15, 11, .9, 5), -.15, .32, 'steel', 0); P = []
    cut(top, *[loft('c', [oval(s*9.2, -1.5, 8.05, 8.1, z, 4.6, 72) for z in (-2, 2)], 'steel') for s in (-1, 1)]); P += [bevel(top, .14, 3, 30)]
    P += [bent('lip', [(x, y, .3) for x, y in rr(-18.6, -10.5, 18.6, 10.5, .9, 5)]+[(-18.6, -9, .3)], .17, .1, 'steel', 8, 2)]
    for s in (-1, 1):
        c = s*9.2; R = lambda r, z, p=4.6, y=0: oval(c, -1.5+y, r, r+.05, z, p, 72)
        P += [loft('bowl', [R(2.4, -10.15, 2.2), R(6.4, -9.75, 3.4), R(7.5, -8.9, 4), R(7.95, -7.6), R(8.25, -.5), R(8.3, .1), R(8.22, .38), R(8.02, .44), R(7.85, .34), R(7.72, -.05), R(7.5, -7.4), R(7.15, -8.45, 4), R(6.2, -9.2, 3.4), R(2.4, -9.6, 2.2), R(1.75, -9.75, 2)], 'steel')]
        P += [ring(1.0, 1.75, -9.74, -9.5, 'steel', .08, 40)]
        for o in P[-1:]: o.data.transform(Matrix.Translation((c, -1.5, 0)))
        P += [cyl('strainer', (c, -1.5, -9.74), Z, 1.05, .08, 32, 'dark')]+[bevel(cyl('hub', (c, -1.5, -9.7), Z, .3, .22, 20, 'steel'), .06, 2)]+[cyl('hole', (c+.68*math.cos(a), -1.5+.68*math.sin(a), -9.66), Z, .12, .02, 10, 'rubber') for a in round_(8)]
        P += [disc((c, 5.95-.35, -2.2), (0, -1, 0), .7, .3, 'steel', .1, 28), cyl('over', (c, 5.32, -2.2), (0, -1, 0), .42, .06, 18, 'rubber')]
        P += [turned([(1.5, -11.6), (1.5, -10.0)], 'frame', 28, (c, -1.5))]
        P += [strut((-11.02+0, 0), (-11.02, 0), .1, 0, .1, 'steel')] if 0 else []
    # tap on its raised plate: two cross handles and a cast spout
    P += [slab('plate', rr(-5.2, 7.5, 5.2, 10.45, 1.2, 5), .25, .95, 'steel', .22, 4), disc((0, 8.9, .9), Z, 1.5, .55, 'steel', .2, 40), disc((0, 8.9, 1.4), Z, 1.15, 1.5, 'steel', .2, 36)]
    P += [tube('spout', [(0, 8.9, 2.6), (0, 8.5, 3.7), (0, 7, 4.45), (0, 4.4, 4.75), (0, 1.6, 4.72), (0, .2, 4.45), (0, -.15, 3.8)], lambda t: .92-.26*t, 'steel', .3, 26), ringed((0, -.16, 3.62), Z, .78, .55, 'steel', .08, 28), cyl('mouth', (0, -.16, 3.33), Z, .5, .05, 20, 'dark')]
    for s, m in ((-1, 'accent'), (1, 'lamp')):
        x = s*3.6; P += [disc((x, 8.9, .9), Z, .85, .5, 'steel', .15, 32), disc((x, 8.9, 1.35), Z, .55, .5, 'steel', .1, 24)]+[bent('arm', [(x-1.0*math.cos(a), 8.9-1.0*math.sin(a), 2.08), (x+1.0*math.cos(a), 8.9+1.0*math.sin(a), 2.08)], .23, .1, 'steel', 12) for a in (.5, .5+math.pi/2)]
        P += [disc((x+1.0*math.cos(a), 8.9+1.0*math.sin(a), 1.88), Z, .29, .4, 'steel', .12, 16) for a in (.5, .5+math.pi/2, .5+math.pi, .5+math.pi*1.5)]+[disc((x, 8.9, 1.8), Z, .5, .5, 'steel', .12, 24), cyl('dot', (x, 8.9, 2.3), Z, .3, .05, 18, m)]
    # a rubber plug on its ball chain
    P += [ringed((-9.2+3.4, -4.6, -9.2), Z, .95, .5, 'rubber', .12, 28), ringed((-9.2+3.4, -4.6, -8.88), Y, .3, .12, 'steel', .03, 16)]
    path = bend([(-4.6, 7.9, .95), (-4.6, 6.7, .7), (-4.7, 6.2, .1), (-4.9, 5.7, -4), (-5.2, 2.5, -8.9), (-5.8, -4.6, -8.75)], .8, 5); L = [Vector(p) for p in path]
    for a, b in zip(L, L[1:]):
        n = max(1, round((b-a).length/.34)); P += [cyl('bead', a+(b-a)*(k/n)-Vector((0, 0, .08)), Z, .085, .16, 6, 'steel') for k in range(n)]
    return join('sink2', flat(P))
SINK2 = [((-19.2, -11, -.8), (19.2, 11, .3)), ((-17.6, -9.9, -10.1), (-.8, 6.9, -.8)), ((.8, -9.9, -10.1), (17.6, 6.9, -.8)), ((-5, 7.4, .3), (5, 10.5, 2.4))]

# ---- blast shutter: two leaves with a kink between them, held up by two rams ----
AX = Vector((-9.2, 0, -105.6)).normalized()
def ram(y):
    top, low = Vector((-4.95, y, -44.95)), Vector((-14.15, y, -150.55)); at_ = lambda t: top+AX*t; L = (low-top).length; P = []
    cylr = lambda t0, t1, r, m, e=.18, n=36: disc(at_(t0), AX, r, t1-t0, m, e, n)
    P += [cylr(1.6, 34.4, 2.75, 'accent', .3), cylr(3.4, 5.2, 3.05, 'accent', .25), cylr(29.8, 31.8, 3.05, 'accent', .25), cylr(34.2, 36.4, 2.35, 'frame', .25), cylr(36.2, 37, 1.95, 'rubber', .15), cylr(36.5, 92, 1.45, 'steel', .05, 32), cylr(91, 93.4, 2.1, 'frame', .25), cylr(93, L-1.6, 2.6, 'accent', .35), cylr(97, 98.2, 2.85, 'frame', .15)]
    for p in (top, low): P += [ringed(p, Y, 3.0, 4.6, 'accent', .3, 36), ringed(p, Y, 1.55, 8.4, 'steel', .2, 28)]+[ringed(p+Vector((0, s*4.35, 0)), Y, 2.0, .5, 'frame', .12, 6) for s in (-1, 1)]
    # ports and hoses down to the hinge
    q = Vector((AX.z, 0, -AX.x))*-1
    for t in (7, 27.5): c = at_(t)+q*2.6; P += [disc(c, q, .8, .7, 'frame', .12, 6), disc(c+q*.6, q, .5, .6, 'steel', .1, 18)]
    a, b = at_(7)+q*3.6, at_(27.5)+q*3.6; s = math.copysign(1, y); P += [tube_path(bend([a, a+q*.9+Vector((0, -s*.2, -1.4)), at_(17)+q*4.0+Vector((0, -s*1.7, 0)), at_(30)+q*3.2+Vector((0, -s*3.4, 0)), Vector((-9.4, y-s*6.2, -84)), Vector((-17.6, y-s*8.6, -90))], 1.4, 5), .42, 'rubber', 10), tube_path(bend([b, b+q*.8+Vector((0, s*.2, -1.4)), at_(35)+q*2.4+Vector((0, -s*2.2, 0)), Vector((-11.4, y-s*5.0, -88)), Vector((-17.6, y-s*6.6, -94))], 1.2, 5), .42, 'rubber', 10)]
    return P
def shutter_small():
    fr, bk = [(-18.5, -167), (-18.5, -85.4), (3.1, -31), (3.1, 4)], [(-23.5, -167), (-23.5, -82.6), (-3.6, -31), (-3.6, 4)]; P = []
    slope = math.asin(.3694); S = Matrix.Translation((-18.5, 0, -85.4)) @ Matrix.Rotation(slope, 4, 'Y')   # local x out of the slanted leaf, z up along it, 58.5 long
    core = F(ccw(fr+bk[::-1]), 57.8, -57.8, 'dark', 0)
    P += [bevel(core, .3, 2, 30)]
    # side beams follow the kink; flanges, stiffeners and bolts
    out = [(-16.2, -169.1), (-16.2, -88.8), (5.6, -32.4), (5.6, 6), (-6.0, 6), (-6.0, -30.6), (-26.4, -83.4), (-26.4, -169.1)]
    inn = [(-18, -167.4), (-18, -88.4), (3.9, -32), (3.9, 4.4), (-4.3, 4.4), (-4.3, -31), (-24.6, -83.8), (-24.6, -167.4)]
    for s in (-1, 1):
        b = F(ccw(out), *sorted((s*57.6, s*64.1), reverse=True), 'frame', 0); cut(b, F(ccw(inn), *sorted((s*62.7, s*70), reverse=True), 'dark', 0)); P += [bevel(b, .35, 3, 30)]
        for x0, z0, x1, z1 in [(-18, z, -24.6, z) for z in (-150, -128, -106)]+[(3.9, -13, -4.3, -13), (-7.8, -61.5, -14.6, -58.4)]: P += [F(ccw([(x0, z0-.5), (x0, z0+.5), (x1, z1+.5), (x1, z1-.5)]), *sorted((s*62.6, s*63.9), reverse=True), 'frame', .1)]
        P += [bolt((-21.3, s*62.7, z), (0, s, 0), .85, .5) for z in (-161, -139, -117, -95)]+[bolt((-.2, s*62.7, z), (0, s, 0), .85, .5) for z in (-22, -4)]+[bolt((x, s*62.7, z), (0, s, 0), .85, .5) for x, z in ((-13.7, -70), (-6.6, -49))]
        P += [bolt((-16.2, s*60.9, z), X, .8, .5) for z in range(-160, -92, 14)]+[bolt((5.6, s*60.9, z), X, .8, .5) for z in (-26, -14, -2)]
    L = lambda q, x0, x1, m, e=.25, seg=3: W(q, x0, x1, m, e, seg)
    def leaf(x, z0, z1, cols, ribs, bay):   # face plates with rivets; the bay is a recess with ribs in it
        o = L(rr(-56.6, z0, 56.6, z1, 1.2, 3), x-.2, x+1.1, 'paint', 0); cut(o, *[L(rr(a, z, b, z+1.0, .3, 2), x+.45, x+9, 'dark', 0) for a, b, z in ribs]); b = bay
        if b: cut(o, L(rr(*b, 1.6, 4), x+.1, x+9, 'dark', 0))
        r = [bevel(o, .22, 3, 30)]+[ringed((x+1.1, y, z), X, .62, .5, 'paint', .2, 16) for y in cols for z in (z0+2.4, z1-2.4)]
        if b: n = int((b[2]-b[0]-4)/6); r += [L(rr(b[0]+3+k*(b[2]-b[0]-6)/n-1.1, b[1]+2.2, b[0]+3+k*(b[2]-b[0]-6)/n+1.1, b[3]-2.2, .9, 4), x, x+1.05, 'frame', .3) for k in range(n+1)]+[bolt((x+1.1, y, z), X, .55, .35) for y in (b[0]-1.8, b[2]+1.8) for z in (b[1]+2, (b[1]+b[3])/2, b[3]-2)]
        return r
    cols = [-54, -36, -18, 0, 18, 36, 54]
    P += leaf(-18.5, -165.6, -87, cols, [(-34, 34, -141)], (-29, -132, 29, -98))
    P += moved(leaf(0, 1.6, 57, cols, [(-34, 34, 9)], (-27, 17, 27, 45)), S)
    P += leaf(3.1, -29.4, 3, cols, [], None)+[L(rr(-20, -22, 20, -5, 1, 3), 4.1, 4.75, 'frame', .2)]+[L(rr(-18+k*4.1, -20, -15.4+k*4.1, -7, 1, 3), 4.6, 5.0, 'dark', .1) for k in range(9)]+[bolt((4.75, y, z), X, .45, .3) for y in (-19, 19) for z in (-20.8, -6.2)]
    P += [L(rr(-26+k*7.6, -161.6, -20.8+k*7.6, -146, 1, 3), -17.5, -17.1, 'dark', .1) for k in range(7)]+[L(rr(s*50-3.8, -28+k*3.2, s*50+3.8, -26.4+k*3.2, .6, 3), 4.1, 4.6, 'dark', .1) for s in (-1, 1) for k in range(8)]
    # back of the leaves
    B = lambda q, x0, x1, m, e=.25: W(q, x0, x1, m, e, 3); P += [B(rr(a, -164, a+36.4, -86, 1.2), -24.2, -23.3, 'paint') for a in (-56.4, -18.2, 20)]+[B(rr(a, -29, a+55.6, 2.6, 1.2), -4.3, -3.4, 'paint') for a in (-56.4, .8)]
    B2 = Matrix.Translation((-23.5, 0, -82.6)) @ Matrix.Rotation(math.atan2(19.9, 51.6), 4, 'Y'); P += moved([B(rr(a, 1.4, a+36.4, 53.6, 1.2), -.8, .2, 'paint') for a in (-56.4, -18.2, 20)], B2)
    # hinge along the kink
    for k in range(9): P += [ringed((-17.4, -46.4+k*11.6, -86.6), Y, 1.75, 10.6, 'frame' if k % 2 else 'paint', .3, 28)]
    P += [ringed((-17.4, 0, -86.6), Y, 1.2, 112, 'steel', .1, 20)]
    # lugs of the rams
    lug = lambda q, y, w, m, h=None: [bevel((cut(o, cyl('hole', (h[0], y-w, h[1]), Y, 1.6, 2*w, 24, m)) if h else None, o)[1], .3, 3, 30) for o in [F(ccw(q), y+w/2, y-w/2, m, 0)]]
    for y in (-45.8, 45.8):
        P += ram(y)
        for s in (-1, 1):
            c = y+s*6.9; P += lug([(-18.6, -96.4), (-18.6, -73.4), (-11.5, -75.5), (-8.2, -80), (-7.7, -84.1), (-8.2, -88.4), (-11.3, -92.8)], c, 3.2, 'frame')+[ringed((-12.6, c+t*1.7, -84.1), Y, 2.3, .4, 'steel', .1, 28) for t in (-1, 1)]
            c = y+s*4.3; P += lug([(-18.6, -161), (-18.6, -141.1), (-14.5, -145.2), (-11.6, -147.8), (-10.8, -150.6), (-11.6, -153.6), (-14.5, -156)], c, 1.9, 'frame', (-14.15, -150.55))
            q = [(-12.4, -55.8), (-4.0, -36.0), (-1.8, -41.5), (-1.9, -45.6), (-4.4, -48.6)]; P += lug(q, c, 1.9, 'frame', (-4.95, -44.95))
        P += [L(rr(y-8.6, -162.6, y+8.6, -139.4, 1.2, 3), -17.8, -17.0, 'frame', .2)]+[bolt((-17.0, y+a, z), X, .7, .45) for a in (-7.4, 7.4) for z in (-161, -141)]
        P += moved([L(rr(y-8.6, 31, y+8.6, 55.6, 1.2, 3), .8, 1.6, 'frame', .2)]+[bolt((1.6, y+a, z), X, .7, .45) for a in (-7.4, 7.4) for z in (33, 53.6)], S)
    return join('shutter_small', flat(P))
SHUTTER_S = [((-26, -64, -169), (-16, 64, -86)), ((-24, -64, -86), (-9, 64, -67)), ((-17, -64, -67), (-3, 64, -49)), ((-10, -64, -49), (4, 64, -31)), ((-6, -64, -31), (5.6, 64, 6))]

# ---- fluorescent tubes: caps and pins are ours, the glass keeps the game's glowing material, so it still switches and flickers ----
def tube_caps(x0, x1, z):
    P = []
    for x, s in ((x0, 1), (x1, -1)):
        P += [disc((x, 0, z), (s, 0, 0), 1.56, 2.3, 'steel', .2, 32), disc((x+s*2.2, 0, z), (s, 0, 0), 1.5, .35, 'frame', .08, 32), disc((x-s*.02, 0, z), (s, 0, 0), 1.15, .1, 'rubber', .03, 24)]+[bevel(cyl('pin', (x-s*.75, y, z), (s, 0, 0), .16, .8, 10, 'steel'), .05, 1) for y in (-.62, .62)]+[ringed((x+s*1.1, 0, z), X, 1.6, .14, 'steel', .04, 32)]
    return P
def bulb_long(): return join('bulb', flat(tube_caps(4, 56, -75.5)))
def bulb_short(): return join('bulb', flat(tube_caps(0, 52, 0)))
def broken(x0, x1, z, seed):
    """the tube is gone: glass teeth, dust and a loose filament at both sockets"""
    P = tube_caps(x0, x1, z); r = random.Random(seed)
    for x, s in ((x0+2.4, 1), (x1-2.4, -1)):
        n = 28; L = [max(.5, 1.2+1.5*math.sin(k*2*math.pi/n*2+r.random()*2)+r.uniform(-.7, .9)+(2.2 if k % 9 == 4 else 0)) for k in range(n)]; ring_ = lambda rr_, f: [(x+s*f(k), rr_*math.cos(2*math.pi*k/n), z+s*rr_*math.sin(2*math.pi*k/n)) for k in range(n)]
        P += [loft('glass', [ring_(1.42, lambda k: -.1), ring_(1.42, lambda k: L[k]*.5), ring_(1.42, lambda k: L[k]), ring_(1.34, lambda k: L[k]-.03), ring_(1.34, lambda k: L[k]*.5), ring_(1.34, lambda k: -.05)], 'lamp')]
        P += [bent('lead', [(x, y, z), (x+s*1.1, y*.9, z), (x+s*1.5, y*.6, z-.1)], .07, .2, 'steel', 8, 3) for y in (-.5, .5)]+[bent('coil', [(x+s*(1.5+.1*k*(1 if k < 6 else .3)), -.3+.05*k+.09*math.cos(k*2.1), z-.1-.012*k*k+.09*math.sin(k*2.1)) for k in range(16)], .035, .05, 'steel', 6, 2)]
    return P
def bulb_long_broken(): return join('bulb', flat(broken(4, 56, -75.5, 3)))
def bulb_short_broken(): return join('bulb', flat(broken(0, 52, 0, 5)))
def glass(mat, x0, x1, z, r, uv, flare=None, n=32):
    import numpy as np
    xs = np.linspace(x0, x1, 9); a = np.arange(n+1)*2*math.pi/n; X_, A = np.meshgrid(xs, a, indexing='ij'); N = np.stack([0*A, np.cos(A), np.sin(A)], -1).reshape(-1, 3); P = N*r+np.stack([X_, 0*A, 0*A+z], -1).reshape(-1, 3); t = (X_-x0)/(x1-x0); U = np.stack(uv(t, A), -1).reshape(-1, 2); T = []
    for i in range(len(xs)-1):
        for j in range(n): k = i*(n+1)+j; T += [(k, k+1, k+n+1), (k+1, k+n+2, k+n+1)]
    T = np.array(T); p = P[T[0]]
    if np.dot(np.cross(p[1]-p[0], p[2]-p[0]), N[T[0][0]]) > 0: T = T[:, ::-1]   # clockwise from outside, as the writers want it
    return [(mat, P, N, U, T)]
def glass_long(): return glass('textures/base_light/gottubelight', 6.4, 53.6, -75.5, 1.45, lambda t, A: (.045+.91*t, .5+.5*__import__('numpy').cos(A)))
def glass_short(): return glass('models/mapobjects/swinglights/work/swinglighttex2', 2.4, 49.6, 0, 1.45, lambda t, A: (A/(2*math.pi), .954-.908*t))
def flare_long(): yield ('textures/sfx/flare', (15, .3, -78), (47, .3, -78), (47, -.3, -78), (15, -.3, -78), ((1, 1), (0, 1), (0, 0), (1, 0)))
def flare_short(): yield ('textures/sfx/flaresizeable', (5, .5, -2.5), (47, .5, -2.5), (47, -.5, -2.5), (5, -.5, -2.5), ((0, 1), (1, 1), (1, 0), (0, 0)))
BULB_L = [((4, -1.5, -77), (56, 1.5, -74))]; BULB_S = [((0, -1.5, -1.5), (52, 1.5, 1.5))]
