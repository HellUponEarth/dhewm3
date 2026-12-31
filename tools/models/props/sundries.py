# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Single pieces of many levels: theatre lamp, work lamps, chair, crate, bottles, torn barrels, burst pipes, shutter, floor hatch, glass bay of the transport."""
from cpuhall import *

# --- lamps -------------------------------------------------------------------------------------------------------------------------------------
def theatre_lamp():
    """lamp of the morgue: three round heads on a common shell, tilted towards the table, on a jointed arm"""
    P = []; tilt = T(0, -12, -8) @ R(-17, 'X'); D = lambda c, r, h: [lathe(soft([(.01, h), (r*.3, h*.985), (r*.55, h*.9), (r*.78, h*.7), (r*.93, h*.4), (r, h*.1), (r, -2.2), (r-.7, -3), (r-1.6, -3), (r-2, -2.4), (r-2.2, 1.5), (.01, 2.2)]), (*c, 0), Z, 'paint', 0, 112)]
    for x, y, r, h in ((0, -25, 19, 13), (-20.6, 4, 15.6, 11), (20.6, 5.4, 15.6, 11)):
        G = D((0, 0), r, h)+[lathe(soft([(r-2.6, -1.4), (r-3, -1.2), (r*.62, 1.7), (r*.6, 1.7), (r*.6, 2.4), (r-2.3, 2.4)]), (0, 0, 0), Z, 'steel', 0, 96), lathe([(.01, -.2), (r*.45, .3), (r*.56, 1.2), (r*.56, 2.3), (.01, 2.3)], (0, 0, 0), Z, 'lamp', 0, 80), ring(r*.56, r*.63, -.2, 2.2, 'frame', .25, 80), ring(r-.1, r+.5, 1.4, 4.2, 'frame', .25, 112)]
        G += [o for k in range(3) for o in turned([Hz(rr(r*.6, -.8, r-1.8, .8, .3), -1.7, -.6, 'frame', .2)], 90+120*k)]+[disc((0, 0, -.9), Z, r*.13, .9, 'frame', .2, 40)]
        P += moved(G, T(x, y, 0))
    P += [bevel(loft('saddle', [[(x*w, y*w-1, z) for x, y in ((-12, -13), (12, -13), (21, 4), (15, 16), (-15, 16), (-21, 4))] for z, w in ((4, 1.05), (12, .96), (15.6, .7))], 'paint'), 1.6, 5, 24), Hz(rr(-5, -8, 5, 9, 2.4), 15, 17, 'frame', .5, 3)]+[Hz(rr(-3.4, -6+3*k, 3.4, -4.4+3*k, .7), 16.7, 17.4, 'dark', .15) for k in range(4)]
    P += [bolt((x, y, 15.4), Z, 1, .7, 'steel', 'hex') for x, y in ((-8.4, -6), (8.4, -6), (-9.4, 9), (9.4, 9))]
    P = moved(P, tilt)
    # jointed arm; its last joint hangs from the sleeve at the wall side
    j0, j1, j2 = (0, 12, -7), (0, 27, 1.6), (0, 47, 20)
    P += [sweep([(0, 0, -6), j0, j1], 4.4, 'paint', n=28), sweep([j1, j2], 3.4, 'paint', n=28)]
    for (x, y, z), r, w in ((j0, 5.6, 7), (j1, 6.2, 7.6), (j2, 4.8, 6)): P += [disc((-w, y, z), X, r, 2*w, 'frame', .7, 64)]+[disc((s*w, y, z), (s, 0, 0), r*.66, 1, 'steel', .3, 40) for s in (1, -1)]+[disc((s*(w+1), y, z), (s, 0, 0), r*.26, .8, 'dark', .1, 6) for s in (1, -1)]
    P += [lathe(soft([(.01, 10), (3, 10), (4.2, 11.4), (4.2, 17), (5, 18), (5, 24), (4.2, 25), (4.2, 29), (4.8, 29.6), (4.8, 30.6), (.01, 30.6)]), (0, 52, 0), Z, 'paint', 0, 64), *moved([ring(4.9, 5.5, 20, 22, 'frame', .2, 64)], T(0, 52, 0))]
    P += [sweep(smooth([(3.6, 4, 2), (6.6, 14, 6), (8.2, 25, 11), (6.2, 36, 17), (3, 45, 26), (2, 50, 27)], 50), .8, 'rubber', n=14)]
    return join('mlight', flat(P))
MLAMP = [((-37, -20, -26), (37, 10, 6)), ((-19, -55, -14), (19, -16, 9)), ((-6, 10, -14), (6, 34, 10)), ((-5, 34, 6), (5, 57, 30.6))]
def panel_lamp():
    """flat square ceiling lamp, 48 wide; the game draws the lit panel"""
    b = lambda z, k: (z, [(x, y) for x, y in rr(-k, -k, k, k, 3.4)]); B = bevel(loft('tray', [[(x, y, z) for x, y in q] for z, q in (b(0, 23.8), b(-1.2, 23.8), b(-4, 19.4))], 'paint'), .35, 3, 20); cut(B, Hz(rr(-16.6, -16.6, 16.6, 16.6, 1), -9, -3.2, 'dark', 0)); P = [B]
    P += [Hz(rr(a, b, c, d, .5), -4.5, -3.4, 'frame', .25, 3) for a, b, c, d in ((-17.8, -17.8, 17.8, -15.8), (-17.8, 15.8, 17.8, 17.8), (-17.8, -15.9, -15.8, 15.9), (15.8, -15.9, 17.8, 15.9))]
    P += [bolt((x, y, -4.5), (0, 0, -1), .7, .4, 'steel', 'hex') for x, y in ((-16.8, -16.8), (16.8, -16.8), (16.8, 16.8), (-16.8, 16.8), (0, -16.8), (0, 16.8))]+[Hz(rr(-6, 19.5, 2, 22.6, .6), -2.6, -.6, 'frame', .3)]
    return join('sq_lamp', flat(P))
LAMPSQ = [((-24, -24, -4), (24, 24, 0))]
def panel_lamp_lit(): yield 'textures/base_light/bluetex4a_ed', (-15.9, 15.9, -4), (15.9, 15.9, -4), (15.9, -15.9, -4), (-15.9, -15.9, -4), ((0, 1), (1, 1), (1, 0), (0, 0))
def rod_(z, r=1): return [cyl('rod', (0, 0, z), Z, r, -z, 24, 'dark'), ring(r, r+.8, -3, 0, 'frame', .25, 32), ring(r, r+.5, z+.2, z+2.6, 'frame', .2, 32)]
def saucer():
    """round workshop lamp under a thin rod"""
    P = [lathe(soft([(1, -61.7), (4.4, -61.7), (4.9, -62.2), (4.9, -65.4), (5.4, -66), (13.4, -70), (15.6, -70.5), (15.9, -71), (15.9, -73), (15.4, -73.6), (13.4, -75.2), (12.6, -75.2), (12, -74), (1, -73.6)]), (0, 0, 0), Z, 'paint', 0, 128), lathe([(.01, -76), (6, -75.8), (12.1, -74.5), (12.1, -73.4), (.01, -73.4)], (0, 0, 0), Z, 'lamp', 0, 96)]
    P += [o for k in range(6) for o in turned([sweep([(5.2, 0, -76.2), (9, 0, -75.8), (13.2, 0, -75.4)], .32, 'steel', n=12)], 60*k+7)]+[ring(4.8, 5.5, -76.6, -75.9, 'steel', .15, 64), ring(9.2, 9.8, -76.1, -75.5, 'steel', .15, 80), ring(15.7, 16.2, -72.6, -71.4, 'frame', .2, 128)]
    P += [o for k in range(4) for o in turned([Hz(rr(6.6, -.6, 10.6, .6, .5), -68.6, -66.9, 'paint', .15)], 90*k+20)]+rod_(-61.8)
    return join('saucerlamp', flat(P))
SAUCER = [(16, 6, -76.4, -61.7), ((-1, -1, -61.7), (1, 1, 0))]
def strip_shade():
    """shade of the long workshop lamp on its rod; the tube is a model of its own"""
    q = [(x, z) for x, z in ((-12, -77.1), (-11.7, -76.2), (-5.9, -72.2), (5.9, -72.2), (11.7, -76.2), (12, -77.1), (11.2, -77), (5.6, -73.1), (-5.6, -73.1), (-11.2, -77))]
    P = [bevel(loft('shade', [[(x*k, y, z) for x, z in q] for y, k in ((-59, 1), (59, 1))], 'paint'), .15, 2, 30)]+[Fy([(-11.8, -77), (-5.9, -72.4), (5.9, -72.4), (11.8, -77)], *sorted((s*58.6, s*59.8)), 'paint', .3, 2) for s in (1, -1)]
    P += [Hz(rr(-3.4, -54, 3.4, 54, 1.2), -72.6, -70.6, 'frame', .5, 3)]+[Hz(rr(-2, y-3.2, 2, y+3.2, .7), -78, -72.6, 'frame', .4) for y in (-55, 55)]+[Hz(rr(-2.2, 9*k-2.4+(1 if k < 0 else -1), 2.2, 9*k+2.4+(1 if k < 0 else -1), 1), -70.9, -70.3, 'dark', .15) for k in (-5, -4, -3, -2, 2, 3, 4, 5)]
    P += [bevel(loft('foot', [[(x, y, z) for x, y in rr(-2, -d, 2, d, .7)] for z, d in ((-71, 4), (-64, 2))], 'frame'), .3, 3, 25)]+[bolt((s*2, 0, -67.4), (s, 0, 0), .8, .5, 'steel', 'hex') for s in (1, -1)]+rod_(-64.2)
    return join('swinglight1a', flat(P))
SHADE = [('slab', [(-12, -77), (12, -77), (5.8, -72), (-5.8, -72)], -60, 60), ((-1, -1, -72), (1, 1, 0))]
def pole():
    """yellow post of a site lamp with a cross tube; the lamps are a model of their own"""
    P = [Hz(rr(-1, -1, 1, 1, .35), 13.8, 52.6, 'paint', .12, 3), sweep([(0, -16, 54), (0, 16, 54)], .8, 'steel', n=28), Fy(rr(-1.5, 52.4, 1.5, 55.6, .7), -1.9, 1.9, 'frame', .2, 3), Hz(rr(-1.3, -1.3, 1.3, 1.3, .4), 50, 53, 'frame', .15), Hz(rr(-1.3, -1.3, 1.3, 1.3, .4), 13.8, 16, 'frame', .15)]
    P += [disc((0, s*15.6, 54), (0, s, 0), 1.05, .7, 'rubber', .2, 28) for s in (1, -1)]+[disc((1.4, 0, 54), X, .9, .6, 'steel', .15, 6), disc((1, .2, 38), X, .55, .5, 'steel', .1, 24)]+[bolt((x, 0, z), (1 if x > 0 else -1, 0, 0), .35, .25, 'steel', 'hex') for x in (1.3, -1.3) for z in (51.4,)]
    P += [sweep(smooth([(-.6, 11, 53.4), (-1, 7, 51.6), (-1.1, 2.4, 50.6), (-1.35, .4, 47), (-1.35, .2, 36), (-1.3, .4, 24)], 60), .28, 'rubber', n=12)]+[Hz(rr(-1.75, -1.1, 1.1, 1.1, .3), z, z+.5, 'rubber', .1) for z in (27, 42)]
    return join('utlamp_pole', flat(P))
POLE = [((-1.5, -1.5, 13.8), (1.5, 1.5, 55.5)), ((-1, -16, 53), (1, 16, 55))]
def flood():
    """pair of flood lamps on clamps; the game draws the lit glass, a real grille stands before it"""
    P = []
    for y in (-14, 14):
        b = bevel(loft('house', [[(x, y+u*k, 60+v*q) for u, v in rr(-8, -4, 8, 4, .9)] for x, k, q in ((-2.6, 1, 1), (-1.2, 1, 1), (1.4, .8, .62), (2, .74, .5))], 'paint'), .2, 3, 24); cut(b, Wx(rr(y-7.2, 56.8, y+7.2, 63.2, .6), -9, -1.7, 'dark', 0)); P += [b]
        P += [Wx(rr(y-6+k*2.4-.5, 58, y-6+k*2.4+.5, 62, .4), .9, 2.4, 'paint', .15) for k in range(6)]+[sweep([(-3.6, y+u, 56.6), (-3.6, y+u, 63.4)], .13, 'steel', n=8) for u in np.linspace(-6, 6, 6)]+[sweep([(-3.6, y-7.4, z), (-3.6, y+7.4, z)], .13, 'steel', n=8) for z in (58, 60, 62)]
        f = Wx(rr(y-8, 56, y+8, 64, .9), -3.9, -2.5, 'frame', 0); cut(f, Wx(rr(y-7.1, 56.9, y+7.1, 63.1, .5), -9, 0, 'frame', 0)); P += [bevel(f, .15, 2, 30)]
        P += [Fy([(-1.6, 56.4), (-1.6, 54), (-.8, 52.3), (.8, 52.3), (1.6, 54), (1, 56.6)], y-1, y+1, 'frame', .2, 3), disc((0, y+1, 54), (0, 1, 0), .55, .6, 'steel', .1, 6), disc((0, y-1, 54), (0, -1, 0), .9, .9, 'rubber', .2, 24)]+[bolt((-3.9, y+u, 60+v), (-1, 0, 0), .28, .2, 'steel', 'hex') for u in (-7.5, 7.5) for v in (-3.4, 3.4)]
    return join('utlamp_lights', flat(P))
def flood_lit():
    for a, b in ((-21.2, -6.8), (6.8, 21.2)): yield 'textures/base_light/striplight3', (-2, b, 56.8), (-2, a, 56.8), (-2, a, 63.2), (-2, b, 63.2), ((0, 0), (1, 0), (1, 1), (0, 1))
FLOOD = [((-4, -22, 56), (2, -6, 64)), ((-4, 6, 56), (2, 22, 64))]

# --- things ------------------------------------------------------------------------------------------------------------------------------------------
def pad(q, z0, z1, m, crown_=1.1):
    """upholstery: outline in x and y, softly rounded"""
    c = np.mean(q, 0); r = lambda k, z: [(c[0]+(x-c[0])*k, c[1]+(y-c[1])*k, z) for x, y in q]; h = z1-z0; return loft('pad', [r(k, z0+h*t) for k, t in ((.93, 0), (.985, .12), (1, .35), (1, .6), (.985, .8), (.95, .92), (.88, .985), (.7, 1+.03*crown_), (.4, 1+.05*crown_))], m)
def chair():
    """swivel chair on three feet"""
    seat = [(-13.8, -11), (-9.6, -13.6), (9.6, -13.6), (13.8, -11), (11.4, 6), (10, 7.6), (-10, 7.6), (-11.4, 6)]; seat = [tuple(p) for p in smooth_loop(seat, 72)]
    P = [pad(seat, 21.6, 25.6, 'rubber'), Hz(ccw([(x*.93, y*.93) for x, y in seat]), 20.8, 21.9, 'frame', .35, 3), bevel(loft('pan', [[(x, y, z) for x, y in rr(-w, -d-1.5, w, d-1.5, 1.6)] for z, w, d in ((16.6, 3.6, 4.6), (20.9, 9, 10))], 'frame'), .5, 3, 25)]
    P += [sweep([(x, -11.4, 25.7), (x, -4, 26), (x, 5.4, 25.6)], .16, 'dark', n=8) for x in (-5, 5)]
    back = smooth_loop([(-12.2, 36), (12.2, 36), (10.6, 53.6), (5, 55.4), (-5, 55.4), (-10.6, 53.6)], 72); P += moved([pad([tuple(p) for p in back], 0, 3.4, 'rubber')], T(0, 11.4, 0) @ R(90, 'X'))+[Fy([(x*.97, 45.4+(z-45.4)*.97) for x, z in map(tuple, back)], 11, 13.2, 'frame', .6, 3)]
    P += [bevel(loft('stem', [[(x*w, y, z) for x, y, z in ((-1, y0, z0), (1, y0, z0), (1, y1, z1), (-1, y1, z1))] for w, y0, z0, y1, z1 in ((2.6, 2, 16.8, 2, 19.4), (2.4, 8, 17.4, 7.4, 20), (2.2, 11.4, 21.6, 9.6, 22.8), (2, 13.4, 28, 11.4, 28.4), (1.9, 14, 35, 12.4, 35), (2.1, 13.9, 46, 12.6, 46))], 'frame'), .45, 3, 30)]+[bolt((x, 14, z), (0, 1, 0), .7, .4, 'steel', 'hex') for x in (-1, 1) for z in (40, 44)]
    P += [lathe(soft([(.01, 4), (3.2, 4), (3.2, 6.4), (2, 7.2), (2, 13), (1.4, 13.2), (1.4, 16.8), (.01, 16.8)]), (0, -.8, 0), Z, 'steel', 0, 56), sweep(smooth([(3, 0, 17.6), (8, -1, 18.4), (12, -2, 18.2)], 20), .45, 'steel', n=14), disc((11.4, -2, 18.2), X, .9, 2.6, 'rubber', .3, 24)]
    for a in (-20, 90, 200): P += moved([bevel(loft('leg', [[(x, y, z) for y, z in ((-w, z0), (w, z0), (w*.7, z1), (-w*.7, z1))] for x, w, z0, z1 in ((0, 2.4, 3.6, 7), (4, 2.1, 2.8, 5.8), (10, 1.7, 1.2, 3), (13.6, 1.6, .8, 2.2))], 'frame'), .4, 3, 30), lathe([(.01, 0), (1.8, 0), (2, .3), (1.7, 1.2), (.01, 1.2)], (12.6, 0, 0), Z, 'rubber', 0, 40)], T(0, -.8, 0) @ R(a, 'Z'))
    return join('chair5', flat(P))
def smooth_loop(q, n):
    """closed outline with soft corners"""
    q = [Vector((*p, 0)) for p in q]; m = len(q); out = []
    for i in range(m):
        a, b, c = q[i-1], q[i], q[(i+1) % m]; d = min((b-a).length, (c-b).length)*.42; e, f = b+(a-b).normalized()*d, b+(c-b).normalized()*d; out += [tuple(e*(1-t)**2+b*2*t*(1-t)+f*t*t)[:2] for t in np.linspace(0, 1, n//m)]
    return ccw(out)
CHAIR5 = [((-14, -14, 16.6), (14, 9, 25.8)), ((-12.4, 7, 34), (12.4, 14, 55.8)), ((-3, 7, 16.6), (3, 14, 34)), ((-12, -11, 0), (12, 13, 5)), ((-2, -3, 5), (2, 1.4, 16.6))]
def cut_crate():
    """transport box with a sloped front edge, straps on its back"""
    q = [(-24.6, 9.6), (-17.6, .2), (21.6, .2), (23.2, 2), (23.2, 48.6), (21.4, 50.4), (-9.4, 50.4), (-24.6, 37)]; P = [bevel(loft('box', [[(x, a*k+m*(1-k), 25.2+(b-25.2)*k) for a, b in ccw(q)] for x, k, m in ((-20.4, .945, -.4), (-18.2, 1, 0), (18.2, 1, 0), (20.4, .945, -.4))], 'frame'), .45, 3, 20)]
    c = lambda pts, x0, x1, m, e=.4: Wx(ccw(pts), x0, x1, m, e, 3)
    for s in (1, -1):   # sides: a thick edge band, a sunken field with a diagonal
        f = lambda pts, a, b, m, e=.4: c(pts, min(s*a, s*b), max(s*a, s*b), m, e); rim = f([(-22.2, 11), (-16.4, 3), (20.4, 3), (20.4, 47.6), (-8.6, 47.6), (-22.2, 35.6)], 20, 21, 'paint', 0); cut(rim, f([(-18.6, 12.4), (-14.4, 6.6), (16.8, 6.6), (16.8, 44), (-7.2, 44), (-18.6, 34)], 10, 30, 'paint', 0)); P += [bevel(rim, .35, 3, 30)]
        P += [f([(-17.4, 13), (12, 43.2), (16, 43.2), (16, 40.4), (-14.4, 9.2), (-17.4, 9.6)], 20.1, 20.7, 'paint', .3)]+[bolt((s*21, y, z), (s, 0, 0), .8, .45, 'steel', 'hex') for y, z in ((-20.3, 12), (-15.4, 4.8), (18.6, 4.8), (18.6, 45.8), (-7.6, 45.8), (-20.3, 34.4))]+[f(rr(2, 14, 11, 18.6, .5), 20.2, 20.7, 'accent', .1)]
    P += [Fy(rr(-17, 12, 17, 34.6, 1.6), -25.2, -24, 'paint', .5, 3), Fy(rr(-7, 15, 7, 25.4, 1), -25.8, -24.8, 'steel', .3, 3), Fy(rr(-5.6, 22, 5.6, 23.6, .5), -26, -25.4, 'dark', .15)]+[Fy(rr(x-2, z-4, x+2, z+4, 1.8), -25.9, -24.6, 'dark', .5, 3) for x in (-13.2, 13.2) for z in (18, 29)]+[disc((x, -25.9, z-2), (0, -1, 0), .9, .4, 'steel', .1, 6) for x in (-13.2, 13.2) for z in (18, 29)]
    sl = T(0, -17, 43.7) @ R(-48.6, 'X'); P += moved([Hz(rr(-17, -8.4, 17, 8.4, 1.4), -.8, .8, 'paint', .5, 3), Hz(rr(-7, -3, 7, 4, 1.4), .3, 1, 'dark', .2), sweep(smooth([(-5.4, .4, .6), (-5, .4, 2.6), (0, .4, 3), (5, .4, 2.6), (5.4, .4, .6)], 30), .55, 'steel', n=16)], T(0, -17, 43.7) @ R(41.4, 'X'))
    P += [Fy(rr(x-2.6, 2, x+2.6, 48.6, .6), 22.6, 24, 'paint', .35, 3) for x in (-15, -5, 5, 15)]+[bolt((x, 24, z), (0, 1, 0), .8, .45, 'steel', 'hex') for x in (-15, -5, 5, 15) for z in (6, 25, 44.6)]+[Hz(rr(-16, -4, 16, 18, 2), 50, 51, 'paint', .4, 3)]+[Hz(rr(x-1.6, 1, x+1.6, 13, 1.4), 50.7, 51.4, 'dark', .2) for x in (-11, 11)]
    return join('shipping_crates3', flat(P))
CRATE3 = [([(-24.6, 9.6), (-17.6, .1), (23.2, .1), (23.2, 50.5), (-9.4, 50.5), (-24.6, 37)], -20.8, 20.8)]
def bottle():
    """pressure bottle for the kitchen, 35 high"""
    P = [lathe(soft([(.01, .5), (4.6, .5), (5, 0), (5.6, 0), (6, .5), (6, 27.6), (5.7, 29), (4.9, 30.8), (3.6, 32), (2.6, 32.4), (2.4, 33), (.01, 33)]), (0, 0, 0), Z, 'paint', 0, 96), ring(5.95, 6.16, 24.4, 25, 'accent', .06, 96), ring(5.95, 6.16, 2, 6.6, 'accent', .06, 96), ring(5.95, 6.12, 7.4, 8, 'accent', .05, 96), ring(5.9, 6.3, .2, 1.4, 'frame', .15, 96)]
    P += [lathe([(1.4, 32.6), (2.2, 32.6), (2.2, 34), (1.8, 34.4), (.01, 34.4)], (0, 0, 0), Z, 'steel', .1, 48), sweep([(0, -.4, 33.6), (0, -3.4, 34), (0, -4.6, 33.4)], .75, 'steel', n=20), Hz(rr(-1.3, -3, 1.3, 2.6, .9), 34.3, 35, 'frame', .25, 3), sweep(smooth([(2, 1.2, 32.8), (3.6, 2, 33.6), (3, 3.4, 34), (0, 4, 34.1), (-3, 3.4, 34), (-3.6, 2, 33.6), (-2, 1.2, 32.8)], 40), .3, 'steel', n=12)]
    lab = lambda a, z0, z1, w, r, m: (lambda c, d: (cut(c, d, op='INTERSECT'), bevel(c, .04, 1, 50))[1])(cyl('l', (0, 0, z0-1), Z, r, z1-z0+2, 160, m), moved([Fy(rr(-w, z0, w, z1, .4), -9, -3, m, 0)], R(a, 'Z'))[0])
    P += [lab(20, 12, 18.6, 3, 6.1, 'accent'), lab(-6, 20, 21.8, 1, 6.12, 'frame'), lab(150, 14, 22, 2, 6.1, 'frame')]
    return join('cannister', flat(P))
BOTT = [(6, 3.4, 0, 33)]
def skin_(rings, m, thick=.7, seed=1, amp=.35):
    """torn sheet metal: rows of points from the whole edge to the torn one, given a thickness"""
    A = [np.array(r, float) for r in rings]; G = np.random.default_rng(seed); out = []
    for i, r in enumerate(A):
        u = np.gradient(r, axis=0); v = (A[min(i+1, len(A)-1)]-A[max(i-1, 0)]); n = np.cross(u, v); n /= np.maximum(np.linalg.norm(n, axis=1), 1e-6)[:, None]; r = r+n*G.normal(size=(len(r), 1))*amp*(i/(len(A)-1)); out.append([tuple(p) for p in r+n*thick/2]+[tuple(p) for p in (r-n*thick/2)[::-1]])
    o = loft('torn', out, m); bmesh_fix(o); return bevel(o, .14, 2, 28)
def bmesh_fix(o):
    bm = bmesh.new(); bm.from_mesh(o.data); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(o.data); bm.free()
def barrel_top():
    """what is left of a barrel's upper half: the lid, a ring of wall that is torn and splayed out"""
    n = 57; a = np.linspace(0, 2*math.pi, n); G = np.random.default_rng(5); w = np.array([.0, .15, .6, 1, .8, .5, .9, .4, .1, 0]); s = np.interp(a, np.linspace(0, 2*math.pi, 10), w); jag = G.uniform(-1, 1, n)*2.2; jag[-1] = jag[0]; s[-1] = s[0]
    rows = []
    for t in (0, .12, .3, .5, .7, .86, 1): h = 47-t*(9+16*s)+(jag if t == 1 else jag*.4 if t > .8 else 0); r = 17.1+(t**2.2)*(2+20*s); rows.append([(r[i]*math.cos(a[i]), r[i]*math.sin(a[i]), h[i]) for i in range(n)])
    P = [skin_(rows, 'paint', .8, 3, .4)]; lid = lathe(soft([(.01, 47.6), (6, 47.4), (13, 46.6), (15.6, 46.2), (16.3, 46.9), (16.6, 48), (17.4, 48.1), (17.7, 47.4), (17.5, 46.2), (17, 45.4), (15.4, 45.2), (.01, 46)]), (0, 0, 0), Z, 'frame', 0, 112); bm = bmesh.new(); bm.from_mesh(lid.data)
    for v in bm.verts: r = math.hypot(v.co.x, v.co.y); v.co.z += 6.2*max(0, 1-(r/15)**2.2)+(.5*math.sin(3*math.atan2(v.co.y, v.co.x)+1)*(r/17) if r > 3 else 0)
    bm.to_mesh(lid.data); bm.free(); P += [lid]
    for x, y, r in ((9.4, 4, 2.1), (-10, -3.6, 1.4)): P += [disc((x, y, 48.2), Vector((x*.05, y*.05, 1)), r, 2.2, 'steel', .15, 40)]
    P += [skin_([[(17.4*math.cos(t), 17.4*math.sin(t), z) for t in np.linspace(3.5, 6.1, 30)] for z in (42.4, 41.6, 40.6, 40)], 'frame', .5, 4, .02)]
    return join('exp_barrel2c', flat(P))
def barrel_side():
    """a torn sheet of barrel wall"""
    top = [(-27.8, -.6, 39), (-24, 1, 40.4), (-19.8, 2.8, 41.2), (-17, 5.6, 40), (-15, 8.8, 39.2), (-13.8, 12.4, 43), (-12.8, 18.4, 47.4), (-11.4, 22, 41)]; low = [(-27.8, -.9, 29.4), (-23.6, .2, 28.8), (-19.6, 2, 28.4), (-17.2, 4.6, 26.6), (-15, 8.4, 25), (-12.6, 12.4, 27), (-10.8, 17, 28.4), (-9, 23.6, 35)]
    g = lambda q: np.stack([np.interp(np.linspace(0, 1, 34), np.linspace(0, 1, len(q)), np.array(q)[:, i]) for i in range(3)], 1); G = np.random.default_rng(8); A, B = g(top), g(low); A[1:-1, 2] += G.uniform(-.7, .7, 32); B[1:-1, 2] += G.uniform(-.7, .7, 32); m = np.array([(-.8, .9, 0)])
    rows = [A*(1-t)+B*t-m*(1.5*math.sin(math.pi*t)+(.7 if abs(t-.42) < .05 else 0)) for t in (0, .1, .25, .36, .42, .48, .65, .85, 1)]; P = [skin_(rows, 'paint', .9, 6, .3)]
    return join('exp_barrel2b', flat(P))
PIECE = [((-27, -1, 27), (-10, 23, 41))]; TOPP = [((-18, -24, 30), (24, 28, 52))]
def drum():
    """dented steel container with a harness at the top and a keypad box on its back"""
    R_ = lambda pr, m, e=0: lathe(soft(pr), (0, 0, 0), Z, m, e, 112); P = [R_([(.01, .4), (6.6, .4), (7, 0), (8, .4), (8.7, 2), (8.7, 14.4), (8.2, 16.6), (7.3, 18.4), (7.3, 20), (8.2, 21.8), (8.7, 23.4), (8.7, 32), (8.2, 34.6), (6.6, 37.4), (4.4, 39), (.01, 39.4)], 'paint'), ring(7.2, 8.1, 18.2, 20.2, 'accent', .3, 112), ring(8.5, 9.1, 3, 4.6, 'frame', .25, 112), ring(8.5, 9.1, 12.4, 13.6, 'frame', .25, 112), ring(8.5, 9.1, 25, 26.4, 'frame', .25, 112)]
    P += [lathe(soft([(3.4, 38.4), (4.4, 38.4), (4.4, 40.6), (3.4, 41.4), (3.4, 43), (2.6, 44), (.01, 44)]), (0, 0, 0), Z, 'steel', 0, 64), disc((0, 0, 43.8), Z, 1.5, 1, 'frame', .2, 6)]
    for s in (1, -1):   # carrying loops, bolted to the shoulder
        P += [sweep(smooth([(s*5.4, -6, 35), (s*7.4, -8.6, 39.4), (s*9.2, -6, 43), (s*9.6, 0, 44), (s*9.2, 4.6, 41), (s*7.6, 5.6, 35.4), (s*6.2, 4.4, 31)], 60), .85, 'steel', n=22), sweep(smooth([(s*9.2, -5, 43.2), (s*9.65, 0, 44), (s*9.4, 3, 42.6)], 30), 1.3, 'rubber', n=26), Wx(rr(-7.6, 32, -4, 36.6, .8), min(s*5, s*7.8), max(s*5, s*7.8), 'frame', .4, 3)]
    for x in (-3.6, 3.6): P += [cyl('valve', (x, -4, 36.4), (0, -1, .12), 1.9, 8.6, 48, 'steel'), moved([lathe([(1.2, 0), (2.5, 0), (2.5, 1.8), (1.2, 1.8)], (0, 0, 0), Z, 'frame', .25, 40)], T(x, -12.4, 37.4) @ R(83, 'X'))[0], disc((x, -13, 37.5), (0, -1, .12), 1.4, 1.1, 'accent', .3, 32)]
    P += [bevel(loft('box', [[(x, y, z) for x, y in rr(-w, 6, w, d, .8)] for z, w, d in ((9.6, 3, 10), (13, 3.8, 12.6), (24, 3.8, 11.8), (28, 3, 10))], 'frame'), .4, 3, 24)]
    k = T(0, 12.1, 18.6) @ R(-4.2, 'X') @ R(180, 'Z'); P += moved([F(rr(-3, -5, 3, 4.8, .5), -1, .6, 'dark', .15)]+[F(rr(-2.3+1.6*i, -.4-1.5*j, -1+1.6*i, .8-1.5*j, .2), -1.35, 0, 'steel', .1) for i in range(3) for j in range(3)]+[F(rr(-2.3, 1.8, 2.3, 4, .3), -1.3, 0, 'screen', .1)], k)
    P += [sweep(smooth([(2.4, 9, 27), (3.6, 9.6, 30), (3.2, 8, 35), (2.4, 3.6, 39.2), (2, 1, 40)], 40), .5, 'rubber', n=14)]
    return join('p_barrel', flat(P))
DRUMP = [(8.8, 5, 0, 39.4), ((-10, -12, 32), (10, 9, 44)), ((-3.8, 6, 9.6), (3.8, 12.6, 28))]

# --- burst pipes, shutter, hatch ----------------------------------------------------------------------------------------------------------------------------
def burst(c, u, v, d, r, seed, n=7, long=8, m='paint'):
    """torn end of a pipe: strips of its wall bent outward. d: the way the pipe points, u and v across it"""
    G = np.random.default_rng(seed); c, u, v, d = (np.array(x, float) for x in (c, u, v, d)); P = []; e = np.sort(G.uniform(-.16, .16, n)+np.arange(n)*2*math.pi/n)
    for i in range(n):
        a0, a1 = e[i]+.03, (e[(i+1) % n]+(2*math.pi if i == n-1 else 0))-.03; L = long*G.uniform(.35, 1); b = G.uniform(.15, 1.15); tw = G.uniform(-.25, .25); rows = []
        for t in np.linspace(0, 1, 7):
            w = 1-.72*t**1.5; mid = (a0+a1)/2+tw*t; an = b*t*1.1; out = r+L*(1-math.cos(an))/max(an, .01)*t if an > .01 else r; fw = L*t*(math.sin(an)/an if an > .01 else 1)
            rows.append([c+d*fw+(u*math.cos(a)+v*math.sin(a))*out for a in np.linspace(mid-(a1-a0)/2*w, mid+(a1-a0)/2*w, 7)])
        P += [skin_(rows, m, .42, seed*10+i, .22)]
    return P
def three_pipes():
    """three pipes that a blast tore apart: straight stumps on one side, elbows on the other"""
    P = []; X_, Z_ = (1, 0, 0), (0, 0, 1); arc = [(8-8*math.cos(t), 20.8+8.2*math.sin(t)) for t in np.linspace(0, math.pi/2, 20)]
    for i, (z, m) in enumerate(((12, 'paint'), (0, 'accent'), (-12, 'accent'))):
        y0, y1 = (-38.4, -38, -39)[i], (20.4, 20, 20.7)[i]
        a = lathe([(3.4, 0), (4, 0), (4, 45+y0), (3.4, 45+y0)], (0, 0, 0), Z, m, 0, 64); P += moved([a], T(0, -45, z) @ R(-90, 'X'))
        P += moved([ring(4, 4.7, 1.2, 3, 'frame', .2, 56)], T(0, -45, z) @ R(-90, 'X'))
        el = sweep([(0, y1, z), (0, y1+.6, z)]+[(x, y+.4, z) for x, y in arc], 4, m, n=64); P += [el]; cut(el, sweep([(0, y1-2, z), (0, y1+3.4, z)], 3.4, 'dark', n=48))
        P += burst((0, y0-.3, z), X_, Z_, (0, 1, 0), 3.75, 3+i, 7, 9, m)+burst((0, y1+.3, z), X_, Z_, (0, -1, 0), 3.75, 13+i, 7, 7, m)+moved([ring(4, 4.7, 0, 1.6, 'frame', .2, 56)], T(6, 29.4, z) @ R(90, 'Y'))
    return join('mcburst', flat(P))
def hole_flaps(c, axis_r, pts, seed, length, m='paint'):
    """tongues of sheet round a hole in a pipe that lies along x. pts: outline (x, angle); each side becomes a pointed flap that stands off the wall"""
    G = np.random.default_rng(seed); P = []; q = [np.array(p, float) for p in pts]; mid = np.mean(q, 0); at = lambda p, h: np.array([p[0], c[0]+(axis_r+h)*math.cos(p[1]), c[1]+(axis_r+h)*math.sin(p[1])])
    for i, a in enumerate(q):
        b = q[(i+1) % len(q)]; L = length*G.uniform(.55, 1.1); e = (a+b)/2; go = (e-mid)*np.array([1, axis_r]); go = go/np.linalg.norm(go)/np.array([1, axis_r]); tip = e+go*L*G.uniform(-.1, .5); rows = []
        for t in np.linspace(0, 1, 6): w = 1-.9*t; s = np.linspace(-.5, .5, 5); base = e*(1-t)+tip*t; rows.append([at(base+(b-a)*k*w, -.2+L*.75*t**1.25) for k in s])
        P += [skin_(rows, m, .45, seed*7+i, .3)]
    return P
def big_burst():
    """wide pipe blown open from inside, its cables hanging in the hole"""
    P = moved([lathe(soft([(14.6, -64), (16, -64), (16, 64), (14.6, 64)]), (0, 0, 0), Z, 'paint', 0, 128)], R(90, 'Y')); H_ = [(21, 2.90), (27, 2.70), (33, 2.62), (40, 2.66), (46.6, 2.86), (44, 3.10), (38, 3.24), (32, 3.18), (26, 3.12)]
    f = lambda k: [(p[0], k*math.cos(p[1]), k*math.sin(p[1])) for p in H_]; cut(P[0], loft('c', [f(8), f(24)], 'dark')); P += hole_flaps((0, 0), 16, H_, 4, 7)
    P += [disc((s*64-(1 if s > 0 else 0), 0, 0), X, 15, 1, 'frame', .2, 96) for s in (1, -1)]+[lx([(15.8, x-w), (16.7, x-w), (16.7, x+w), (15.8, x+w)], 'frame', n=128, e=.3) for x, w in ((-60, 2), (-20, 1.4), (12, 1.4), (60, 2))]
    P += [sweep(smooth([(-6, y, z), (14, y-1, z+1), (30, y-3+i % 2*2, z-1.5+i), (40, y-1, z+.6), (60, y, z)], 60), 1.5, m, n=18) for i, (y, z, m) in enumerate(((-8, 3, 'rubber'), (-7, 7, 'accent'), (-8.6, -.8, 'rubber'), (-4, 5, 'rubber')))]+[Fy(rr(-50, -5, -34, 5, 1.4), -16.7, -14, 'frame', .4, 3)]+[bolt((x, -16.7, z), (0, -1, 0), .7, .4, 'steel', 'hex') for x in (-48, -36) for z in (-3, 3)]
    return join('alphaburst1', flat(P))
def small_burst():
    """narrower pipe, bent and torn on its underside"""
    p = lathe([(6.9, -64), (8, -64)]+[(8, x) for x in np.linspace(-62, 62, 40)]+[(8, 64), (6.9, 64)], (0, 0, 0), Z, 'paint', 0, 96); P = moved([p], T(0, 0, 2) @ R(90, 'Y')); bm = bmesh.new(); bm.from_mesh(P[0].data); dent = lambda x: 3*math.exp(-((x+20)/15)**2)+1.2*math.exp(-((x-36)/9)**2)
    for v in bm.verts:
        if v.co.z < 2: v.co.z -= dent(v.co.x)*((2-v.co.z)/8)
    bm.to_mesh(P[0].data); bm.free(); D_ = -math.pi/2; H_ = [(39, D_-.2), (43, D_-.44), (48, D_-.38), (53, D_-.42), (57.4, D_-.05), (54, D_+.36), (48, D_+.44), (43, D_+.36)]
    f = lambda k: [(x, k*math.cos(a), 2+k*math.sin(a)) for x, a in H_]; cut(P[0], loft('c', [f(4), f(14)], 'dark')); P += hole_flaps((0, 2), 8, H_, 9, 3.6)+[lx([(7.8, x-w), (8.8, x-w), (8.8, x+w), (7.8, x+w)], 'frame', (0, 2), 96, .25) for x, w in ((-61, 1.6), (6, 1.2), (61.6, 1.4))]
    P += [disc((s*64-(1 if s > 0 else 0), 0, 2), X, 7.2, 1, 'frame', .2, 64) for s in (1, -1)]+[sweep(smooth([(30, y, 0), (42, y, -3+i), (49, y*1.2, -4.6+i*1.4), (62, y, 0)], 40), .9, m, n=16) for i, (y, m) in enumerate(((-2, 'rubber'), (1.6, 'accent')))]
    return join('alphaburst2', flat(P))
PB1, PB2 = [((-64, -13, -13), (64, 13, 13))], [((-64, -7, -5), (64, 7, 9))]
PB3 = [((-4, -45, z-4), (4, -36, z+4)) for z in (12, 0, -12)]+[((-3, 21, z-4), (8, 33, z+4)) for z in (12, 0, -12)]
def shutter():
    """folding hangar shutter, bent twice, with two rams"""
    beam = [(-6, 6), (6, 6), (6, -40), (-26, -99), (-26, -197), (-37, -197), (-37, -96), (-6, -40)]; skin = [(-4, 3), (3.6, 3), (3.6, -40), (-28, -99), (-28, -194), (-34, -194), (-34, -96), (-4, -40)]
    P = [Fy(ccw(beam), *sorted((s*57.6, s*64)), 'frame', .7, 3) for s in (1, -1)]+[Fy(ccw(skin), -57.8, 57.8, 'dark', .3)]; at = lambda t: (3.8-32*t, -40-59*t); d = Vector((-32, -59)).normalized(); n = Vector((-d.y, d.x)); M = Matrix(((0, d.x, n.x, 3.6), (1, 0, 0, 0), (0, d.y, n.y, -40), (0, 0, 0, 1))); L = math.hypot(32, 59)
    for side in (1, -1):   # both faces: plates with one ribbed field
        W_ = lambda q, x, h, m, e=.5: Wx(ccw(q), min(x, x+side*h), max(x, x+side*h), m, e, 3); xa, xb = (3.4, -28.2) if side > 0 else (-3.8, -33.8)
        P += [W_(rr(-57, -38, 57, 2.4, 1.6), xa, 1.4, 'paint'), W_(rr(-57, -146, -1, -102, 1.6), xb, 1.4, 'paint'), W_(rr(1, -146, 57, -102, 1.6), xb, 1.4, 'paint'), W_(rr(-57, -193, 57, -148, 1.6), xb, 1.4, 'paint'), W_(rr(-24, -141, -7, -108, 2), xb+side*1, 1, 'frame'), W_(rr(-52, -34, -20, -30, .8), xa+side*1, .9, 'accent', .2)]
        P += [W_(rr(-30, -188+7*k, 30, -184+7*k, 1.6), xb+side*1, 1, 'paint') for k in range(5)]
    P += moved([Hz(rr(a, 1.5, b, L-1.5, 1.6), .1, 1.5, 'paint', .5, 3) for a, b in ((-57, -1), (1, 57))]+[Hz(rr(-26, 12, -6, L-12, 2), 1.2, 2.2, 'frame', .4, 3)], M)+moved([Hz(rr(a, 1.5, b, L-1.5, 1.6), -9, -6.9, 'paint', .5, 3) for a, b in ((-57, 57),)], M)
    for y in (-45.6, 45.6):
        a, b, c = (-6, y, -58), (-13.4, y, -109), (-22, y, -169); P += [sweep([a, b], 3.1, 'accent', n=40), sweep([b, c], 1.7, 'steel', n=32), sweep([(-12.6, y, -104), (-13.5, y, -110)], 3.7, 'frame', n=40), disc((-2, y-4, -53), Y, 3.6, 8, 'frame', .6, 48), Fy(ccw([(-2, -48), (2, -48), (3, -58), (-8, -62), (-9, -54)]), y-3, y+3, 'frame', .5, 3), disc((-24, y-4.4, -176), Y, 3.2, 8.8, 'steel', .5, 48), sweep([c, (-23.6, y, -176)], 2.6, 'frame', n=36)]
        P += [Fy(ccw([(-28, -168), (-21, -171), (-20.6, -180), (-21, -190), (-28, -193)]), y+s*6-1.5, y+s*6+1.5, 'frame', .5, 3) for s in (1, -1)]+[Fy(ccw([(-28, -92), (-19.6, -98), (-21, -108), (-28, -112)]), y+s*7-1.8, y+s*7+1.8, 'paint', .5, 3) for s in (1, -1)]
    P += [bolt((x, s*60.8, z), X, 1.3, .8, 'steel', 'hex') for s in (1, -1) for x, z in ((6, 0), (6, -18), (6, -34), (-26, -106), (-26, -130), (-26, -160), (-26, -190))]
    return join('shutter_big', flat(P))
SHUT = [((-6, -64, -40), (6, 64, 6)), ((-37, -64, -197), (-26, 64, -96)), ((-22, -64, -72), (-2, 64, -40)), ((-33, -64, -98), (-15, 64, -70))]
def hatch():
    """triangular floor hatch with a turning lock"""
    o = [(-10, 43.8), (10, 43.8), (43.8, -23), (34, -43.8), (-34, -43.8), (-43.8, -23)]; k = lambda q, f: [(x*f, (y+6)*f-6) for x, y in q]
    b = bevel(loft('rim', [[(x, y, z) for x, y in ccw(q)] for z, q in ((0, o), (.7, o), (3.6, k(o, .83)))], 'frame'), .3, 3, 20); inner = ccw(k(o, .70)); cut(b, Hz(inner, 1.6, 9, 'dark', 0)); P = [b]; lid = ccw(k(o, .685)); P += [Hz(lid, .8, 3.2, 'paint', .5, 3)]
    band = Hz(ccw(k(o, .60)), 2.8, 3.7, 'dark', 0); cut(band, Hz(ccw(k(o, .50)), 0, 9, 'dark', 0)); P += [bevel(band, .15, 2, 30)]; A, B_ = [Vector((*p, 0)) for p in ccw(k(o, .592))], [Vector((*p, 0)) for p in ccw(k(o, .508))]
    for i in range(6):   # yellow fields of the band
        a, b_, c, d = A[i], A[(i+1) % 6], B_[(i+1) % 6], B_[i]; m = max(1, int((b_-a).length/8)); P += [Hz(ccw([tuple(p)[:2] for p in (a.lerp(b_, (j+.1)/m), a.lerp(b_, (j+.55)/m), d.lerp(c, min(1, (j+.75)/m)), d.lerp(c, (j+.3)/m))]), 3.3, 3.95, 'accent', .12) for j in range(m)]
    P += [disc((0, -4, 3), Z, 7.4, .8, 'frame', .25, 72), disc((0, -4, 3.6), Z, 5.8, .5, 'steel', .2, 64)]+[Hz(rr(-4.6, -4.9, 4.6, -3.1, .8), 4, 4.35, 'dark', .1)]+[bolt((x, y, 3.2), Z, .8, .45, 'steel', 'hex') for x, y in ((0, 18), (-19, -21), (19, -21))]
    P += [Hz(rr(-12, -40, 12, -36.4, .6), 2.4, 3.9, 'accent', .15)]+[disc((s*31, -30, 3), Z, 1.4, .6, 'steel', .15, 6) for s in (1, -1)]+[disc((s*9.4, 32, 3), Z, 1.2, .6, 'steel', .15, 6) for s in (.5, -.5)]
    return join('trihatch', flat(P))
TRIH = [('column', [(-10, 43.8), (10, 43.8), (43.8, -23), (34, -43.8), (-34, -43.8), (-43.8, -23)], 0, 1), ((-30, -36, 1), (30, 0, 4))]

# --- glass bay of the transport ------------------------------------------------------------------------------------------------------------------------------
CY, CZ_, RB = 64, 128, 68
def corner(cy, cz, r, a0, n=20): return [(cy+r*math.cos(a), cz+r*math.sin(a)) for a in np.linspace(a0, a0+math.pi/2, n)]
def round_(r, n=20): return [p for i, (sy, sz) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))) for p in corner(sy*CY, sz*CZ_, r, i*math.pi/2, n)]
def rib(half, r0, r1):
    """outline of a rib that runs over the bay: from the collar forward, round the corner, across the front and back"""
    a = np.linspace(0, math.pi/2, 24); f = lambda r: [(62, half+r)]+[(122+r*math.sin(t), half+r*math.cos(t)) for t in a]; g = lambda r: f(r)+[(x, -y) for x, y in f(r)[::-1]]; return ccw(g(r1)+g(r0)[::-1])
def bay():
    c = Wx(round_(RB), -2, 62, 'paint', 0); cut(c, Wx(round_(RB-8), -9, 70, 'paint', 0)); P = [bevel(c, .8, 3, 30)]
    for x0, x1 in ((-2, 5), (54, 63)): f = Wx(round_(RB+.6), x0, x1, 'frame', 0); cut(f, Wx(round_(RB-10), x0-9, x1+9, 'frame', 0)); P += [bevel(f, .8, 3, 30)]
    # plates inside the collar, one field of vents on each side
    P += [Fy(rr(8, z0, 51, z1, 3), *sorted((s*121.6, s*124.6)), 'paint', .8, 3) for s in (1, -1) for z0, z1 in ((-126, -45), (-41, 41), (45, 126))]+[Hz(rr(8, y0, 51, y1, 3), *sorted((s*185.6, s*188.6)), 'paint', .8, 3) for s in (1, -1) for y0, y1 in ((-62, -2), (2, 62))]
    P += [Fy(rr(14+k*6, -30, 17.4+k*6, 30, 1.6), *sorted((s*121, s*122.4)), 'dark', .3) for s in (1, -1) for k in range(6)]+[bolt((x, s*121.6, z), (0, -s, 0), 1.6, 1, 'steel', 'hex') for s in (1, -1) for x in (12, 47) for z in (-121, -50, 50, 121)]
    # ribs
    P += [Fy([(x, z) for x, z in rib(CZ_, RB-8, RB)], *sorted((s*56, s*64)), 'frame', .9, 3) for s in (1, -1)]+[Hz(rib(CY, RB-8, RB), *sorted((s*120, s*128)), 'frame', .9, 3) for s in (1, -1)]
    for s in (1, -1): arc_ = lambda r: [(CY+r, s*121)]+[(y, s*z) for y, z in corner(CY, CZ_, r, 0)]+[(y, s*z) for y, z in corner(-CY, CZ_, r, math.pi/2)]+[(-CY-r, s*121)]; P += [Wx(ccw(arc_(RB)+arc_(RB-8)[::-1]), 118, 126, 'frame', .9, 3)]
    P += [bolt((190, y, z), (1, 0, 0), 1.6, 1, 'steel', 'hex') for y in (-60, 60) for z in np.arange(-108, 109, 36)]+[bolt((190, y, z), (1, 0, 0), 1.6, 1, 'steel', 'hex') for y in (-34, 0, 34) for z in (-124, 124)]
    return join('site3_transportcall', flat(P))
def bay_glass(n=8):
    G, r = 'textures/glass/outdoor_glass1', RB-4; Q = [(sy*CY, sz*CZ_, i*math.pi/2+math.pi/2*j/n) for i, (sy, sz) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))) for j in range(n+1)]; F_ = [(62, 0)]+[(122, 0)]+[(122, math.pi/2*j/n) for j in range(1, n+1)]
    at = lambda q, f: (f[0]+r*math.sin(f[1]), q[0]+r*math.cos(f[1])*math.cos(q[2]), q[1]+r*math.cos(f[1])*math.sin(q[2])); s = 0; U = []
    for i, q in enumerate(Q): U.append(s); b = Q[(i+1) % len(Q)]; s += math.dist(at(q, F_[0]), at(b, F_[0]))
    U.append(s); V = [0, 60]+[60+r*math.pi/2*j/n for j in range(1, n+1)]
    for i, q in enumerate(Q):
        b = Q[(i+1) % len(Q)]
        for j in range(len(F_)-1):
            c = [at(q, F_[j]), at(b, F_[j]), at(b, F_[j+1]), at(q, F_[j+1])]
            if j == len(F_)-2 and math.dist(c[2], c[3]) < .01 and math.dist(c[0], c[1]) < .01: continue
            yield (G, *c, tuple((a/128, d/128) for a, d in ((U[i], V[j]), (U[i+1], V[j]), (U[i+1], V[j+1]), (U[i], V[j+1]))))
    yield G, (122+r, -CY, -CZ_), (122+r, CY, -CZ_), (122+r, CY, CZ_), (122+r, -CY, CZ_), ((0, 0), (1, 0), (1, 2), (0, 2))
BAY = [((-2, s*124 if s > 0 else -132, -128), (62, 132 if s > 0 else -124, 128)) for s in (1, -1)]+[((-2, -120, 188 if s > 0 else -196), (62, 120, 196 if s > 0 else -188)) for s in (1, -1)]+[((62, -118, 184 if s > 0 else -192), (150, 118, 192 if s > 0 else -184)) for s in (1, -1)]+[((182, -90, -150), (190, 90, 150))]+[((62, 124 if s > 0 else -130, -150), (150, 130 if s > 0 else -124, 150)) for s in (1, -1)]

# --- fridge whose door is gone --------------------------------------------------------------------------------------------------------------------------------
def fridge_open():
    b = Hz(rr(-21.6, -7.4, 23.6, 26.1, 1.2), 0, 86.4, 'paint', 0); cut(b, Hz(rr(-16.4, -20, 18.4, 20, 1.6), 5.2, 72, 'dark', 0)); P = [bevel(b, .5, 3, 30)]; bow = lambda k: [(23.4, -7)]+[(1+22*k*math.sin(a), -7-16.6*k*math.cos(a)**.8 if math.cos(a) > 0 else -7) for a in np.linspace(math.pi/2-.02, -math.pi/2+.02, 40)]+[(-21.4, -7)]
    P += [Hz(ccw(bow(1)), z0, z1, m, .5, 3) for z0, z1, m in ((-.6, 5.2, 'frame'), (75.8, 80.6, 'frame'))]+[Hz(ccw([(x, y-2.4) for x, y in bow(1.02)]), 80.2, 86.6, 'paint', .8, 3)]
    for x0, x1 in ((-21.4, -15.6), (17.6, 23.4)): P += [Hz(rr(x0, -16.6, x1, -6, 1.4), 5, 76, 'paint', .5, 3)]
    P += [Fy(rr(-16.4, 4.4, 18.4, 72.8, 2.4), -9, -7, 'rubber', 0)]; cut(P[-1], Fy(rr(-15, 5.8, 17, 71.4, 1.8), -20, 9, 'rubber', 0))
    P += [Hz(rr(-24, -14.6, -21, -3, 1), z, z+3.4, 'steel', .3, 3) for z in (4, 70)]+[lathe([(.01, 0), (1.1, 0), (1.1, 5), (.01, 5)], (-22.6, -13, z), Z, 'steel', .2, 32) for z in (3.2, 69.2)]
    P += [sweep([(-16.6, y, z), (18.6, y, z)], .3, 'steel', n=12) for z in (22, 38.4) for y in np.arange(-3, 20, 2.5)]+[sweep([(x, -3.4, z), (x, 20, z)], .4, 'steel', n=12) for z in (22, 38.4) for x in (-16, 1, 18)]+[Wx(rr(-4, z-1.4, 19, z-.2, .3), min(a, b), max(a, b), 'frame', .15) for z in (22, 38.4, 55) for a, b in ((-16.6, -15.2), (18.6, 17.2))]
    P += [Hz(rr(-14, 3, 16, 17, 1), 70.6, 72.4, 'frame', .4, 3), Fy(rr(-9, 77, 11, 78.6, .5), -24.2, -20, 'dark', .2), Hz(rr(-12, 18.6, 14, 20.4, .6), 8, 60, 'frame', .3)]+[Fy(rr(-10+k*4, 12, -8+k*4, 50, .9), 18.2, 19, 'dark', .15) for k in range(6)]
    P += [Fy(rr(19.4, 30, 22.4, 38, 1), -18.2, -16, 'frame', .4, 3), Fy(rr(20.2, 32, 21.6, 36, .5), -18.4, -17.8, 'dark', .1)]
    return join('fridge1_nodoor', flat(P))
FRO = [((-21.6, -8, 0), (-16, 26, 86)), ((18, -8, 0), (23.6, 26, 86)), ((-21.6, 20, 0), (23.6, 26, 86)), ((-21.6, -24, -.6), (23.6, 26, 5)), ((-21.6, -24, 72), (23.6, 26, 86.6))]
