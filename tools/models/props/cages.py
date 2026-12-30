# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Recycling and caverns: the lift cage with wire walls, the big slanted nozzle at the end of a pipe. Washroom: the tall urinal."""
import random
from facility import *
from furniture import bent
from hazard import ccw
from quarters import ringed
import numpy as np

def B(x0, y0, z0, x1, y1, z1, m='paint', e=.15, s=2): return H(rect(min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1)), min(z0, z1), max(z0, z1), m, e, s)
def fence(w, h, pitch=3.4, r=.15, m='steel'):
    """two layers of crossing wires in the plane y = 0, x from 0 to w, z from 0 to h"""
    out = []
    for s in (1, -1):
        k = -h+pitch*.5
        while k < w:   # x = k+z for one layer, mirrored for the other
            z0, z1 = max(0, -k), min(h, w-k); a, b = (k+z0, z0), (k+z1, z1); k += pitch
            if z1-z0 < .4: continue
            f = (lambda p: p) if s > 0 else (lambda p: (w-p[0], p[1])); a, b = f(a), f(b); d = Vector((b[0]-a[0], 0, b[1]-a[1])); out.append(cyl('wire', (a[0], s*r*.8, a[1]), d.normalized(), r, d.length, 5, m))
    return join('fence', out)
def wall(w, h, z0, zt):
    """one side of the cage seen from outside, facing -y: x 0..w, z z0..z0+h, wire above zt, the plates 4 deep"""
    P = []; t = z0+h; P += [B(0, 0, z0, w, 4, z0+7), B(0, .2, zt-5, w, 4.2, zt), B(0, 0, t-5.6, w, 4, t)]
    n = 4; c = w/n; P += [F(rect(0, z0+6, w, zt-4), 2.4, 1.4, 'paint', 0)]
    for i in range(n):
        x = i*c; P += [F(rr(x+3.2, z0+9, x+c-3.2, zt-7, 1.4), 1.6, .7, 'frame', .25, 3), F(rr(x+5.6, z0+11.4, x+c-5.6, zt-9.4, .8), .9, .35, 'paint', .2, 2)]
        P += [bolt((x+a, .7, z), (0, -1, 0), .5, .35, 'steel', 'hex') for a in (4.6, c-4.6) for z in (z0+10.4, zt-8.4)]+[F(rr(x+9, z, x+c-9, z+1.3, .5), .5, -.05, 'dark', .12) for z in (z0+16, z0+19, z0+22)]
    P += [B(i*c-1.1, .1, z0+6, i*c+1.1, 2.1, zt-4, 'paint', .15) for i in range(1, n)]
    # wire in a frame of angle iron, with clamps
    P += moved([fence(w-3, t-zt-5)], T_(1.5, 2.6, zt-.3)); P += [F(q, 1.9, 1.1, 'frame', .12) for q in (rect(0, zt-.2, w, zt+1.5), rect(0, t-7.1, w, t-5.4))]
    P += [F(rr(x-1.1, z-1.1, x+1.1, z+1.1, .3), 1.3, .7, 'steel', .1) for z in (zt+.9, t-6.4) for x in np.linspace(9, w-9, 7)]+[bolt((x, .75, z), (0, -1, 0), .5, .35) for z in (zt+.9, t-6.4) for x in np.linspace(9, w-9, 7)]
    P += [bolt((x, 0, z), (0, -1, 0), .65, .4) for z in (z0+3.5, t-2.8) for x in np.linspace(6, w-6, 6)]; return flat(P)
def T_(x, y, z): return Matrix.Translation((x, y, z))
def cage():
    """128 x 124 x 144 lift cage, open at the back (y = 66)"""
    P = []; z0, zt, h = -72, -30, 144
    P += moved(wall(112, h, z0, zt), T_(-56, -58, 0)); L = flat(wall(113, h, z0, zt)); P += moved(L, Matrix.Translation((-64, 61.5, 0)) @ Matrix.Rotation(-math.pi/2, 4, 'Z')); R = flat(wall(113, h, z0, zt)); P += moved(R, Matrix.Translation((64, -51.5, 0)) @ Matrix.Rotation(math.pi/2, 4, 'Z'))
    # posts: square tube with a foot and a head plate
    for sx in (-1, 1):
        for y0, y1 in ((-58, -50.4), (61.2, 66)):
            P += [B(sx*56, y0, z0, sx*64, y1, 72, 'paint', .45, 3)]; my = (y0+y1)/2
            P += [bolt((sx*64, my, z), (sx, 0, 0), .8, .5) for z in (-66, -40, -26, 20, 64)]
            if y0 < 0: P += [bolt((sx*60, -58, z), (0, -1, 0), .8, .5) for z in (-66, -40, -26, 20, 64)]+[F(rr(min(sx*57.4, sx*62.6), z, max(sx*57.4, sx*62.6), z+10, .6), -57.8, -58.5, 'frame', .15) for z in (-20, 44)]
            else: P += [F(ccw([(sx*57.2, z), (sx*62.8, z+4), (sx*62.8, z+7), (sx*57.2, z+3)]), 66.35, 65.8, 'dark', .05, 1) for z in range(-64, 62, 9)]
    # floor: tray with a raised tread, sill at the door
    P += [B(-60.4, -54.4, z0+.3, 60.4, 65.5, -65, 'dark', .2), B(-55.9, 61.5, -65.2, 55.9, 65.9, -63.7, 'steel', .25)]
    for i in range(2):
        for j in range(2): x, y = -59.6+i*59.8, -53.6+j*57.2; P.append(H(rr(x, y, x+59.4, y+56.8, .8), -65.2, -64.3, 'frame', .2)); P += [bolt((x+a, y+b, -64.35), Z, .8, .3, 'steel', 'socket') for a in (3, 56.4) for b in (3, 53.8)]
    for i in range(23):
        for j in range(22):
            x, y = -55.5+i*5.05, -49.6+j*5.02; s = 1 if (i+j) % 2 else -1; d = Vector((1, s, 0)).normalized()
            if abs(x-.1) < 1.8 or abs(y-3.4) < 1.8 or y > 59: continue
            n = Vector((-d.y, d.x, 0)); P.append(loft('tread', [[tuple(Vector((x, y, z))+d*a*k+n*b*k) for a, b in ((-1.7, 0), (-.8, -.42), (.8, -.42), (1.7, 0), (.8, .42), (-.8, .42))] for z, k in ((-64.4, 1), (-64.02, .72))], 'steel'))
    # roof: grating in its frame
    P += [B(-60.2, y, 66.6, 60.2, y+3, 71.4, 'paint', .2) for y in (-54.4, 4.2, 62.8)]+[B(x, -52, 68.2, x+.5, 63.4, 71, 'steel', 0) for x in np.arange(-58.6, 59.4, 2.6)]+[B(-60, y, 70, 60, y+.45, 70.9, 'steel', 0) for y in np.arange(-48.5, 62, 6.2)]
    # handrail inside
    for s in (-1, 1): P += [bent('rail', [(s*59.6, -40, -20), (s*56.2, -40, -20), (s*56.2, 52, -20), (s*59.6, 52, -20)], .95, 2.4, 'steel', 16, 6)]+[disc((s*60.1, y, -20), (-s, 0, 0), 2, .6, 'frame', .15) for y in (-40, 52)]
    # lamp over the console: hood, the lit plate is the game's, a cage in front of it
    P += [W(ccw([(-54.6, 57.4), (-52.2, 57.4), (-46.2, 65.4), (-46.2, 70.4), (-54.6, 70.4)]), *x, 'frame', .15) for x in ((-13.2, -11.8), (11.8, 13.2))]+[B(-12, -54.4, 58.2, 12, -53.3, 70, 'frame', .1), B(-12.6, -54.6, 69, 12.6, -46.4, 70.4, 'frame', .2)]
    P += [bent('bar', [(x, -53.6, 58), (x, -51.8, 56.9), (x, -45.4, 65.4), (x, -46.6, 66.8)], .22, .9, 'steel', 8, 4) for x in np.linspace(-9.6, 9.6, 7)]+[rod([(-12, -51.8+t*6.4, 56.9+t*8.5), (12, -51.8+t*6.4, 56.9+t*8.5)], .2, 'steel', 8) for t in (.25, .75)]
    P += [tube('conduit', [(12.6, -52.6, 66), (17, -52.8, 66), (20, -53, 62), (20.2, -53.2, 30), (20.2, -53.2, -20), (17, -53, -26), (12.4, -52, -27)], .6, 'rubber', 1.2, 12)]+[F(rr(18.6, z, 21.8, z+1.2, .3), -54, -52.3, 'steel', .1) for z in (56, 30, 4)]
    # console: cabinet with a leaning head, the screen is the game's
    q = [(-46.9, -64.4), (-46.9, -21), (-48.4, -19.4), (-56.2, -18.4), (-56.2, -64.4)]; b = W(ccw(q), -12.2, 12.2, 'paint', 0)
    cut(b, F(rr(-9.4, -61, 9.4, -30, 1), -47.8, -40, 'dark', 0)); P += [bevel(b, .35, 3, 30), F(rr(-8.6, -60.2, 8.6, -30.8, .8), -48, -47.2, 'frame', .2)]+[F(rr(-6.6, -57+k*2.2, 6.6, -55.8+k*2.2, .5), -47.4, -46.9, 'dark', .12) for k in range(6)]+[F(rr(-6.4, -41, 1, -33.6, .5), -47.4, -46.8, 'accent', .12), disc((5, -47.3, -37.4), Y, 1.8, .6, 'steel', .15), disc((5, -46.8, -37.4), Y, 1.1, .4, 'rubber', .1)]
    U = Vector((0, -3, 17)).normalized(); N = Vector((0, 17, 3)).normalized(); c = Vector((0, -49, -16)); lay = lambda q, d0, d1, m, e=.2, k=2: (lambda o: bevel(o, e, k, 30) if e else o)(loft('s', [[tuple(Vector((x, 0, 0))+c+U*v+N*d) for x, v in ccw(q)] for d in sorted((d0, d1))], m))
    g = lay(rr(-10.7, -3.6, 10.7, 19.6, 1.2), -5.6, 1.1, 'frame', 0); cut(g, lay(rr(-8.3, -.3, 8.3, 17.6, .5), -.6, 5, 'dark', 0)); P += [bevel(g, .4, 3, 30), lay(rr(-8.4, -.4, 8.4, 17.7, .5), -.9, -.25, 'screen', .04, 1)]
    P += [lay(rr(x-1, 18.1, x+1, 19, .25), .9, 1.35, m, .1) for x, m in ((-6, 'lamp'), (-3, 'steel'), (0, 'steel'))]+[lay(rr(-9.8+k*4.9-.1*k, -2.0, -9.8+k*4.9+3.9, -.9, .3), .9, 1.5, 'steel', .12) for k in range(4)]
    return join('ecage', flat(P))
def cage_quads():
    yield ('textures/common/entitygui', (8, -49, -16), (-8, -49, -16), (-8, -52, 1), (8, -52, 1), ((0, 0), (1, 0), (1, 1), (0, 1)))
    yield ('textures/base_light/striplight5a_ed', (11.8, -52.9, 58), (-11.8, -52.9, 58), (-11.8, -46.9, 66), (11.8, -46.9, 66), ((0, 0), (1, 0), (1, 1), (0, 1)))
CAGE = [((-64, -58, -72), (64, 66, -64)), ((-64, -58, 66), (64, 66, 72)), ((-64, -58, -72), (64, -54, -30)), ((-64, -58, -72), (-60, 66, -30)), ((60, -58, -72), (64, 66, -30)), ((-12.4, -56.5, -64), (12.4, -47, 2)), ((-13, -55, 57), (13, -46, 72))]+[((min(s*56, s*64), a, -72), (max(s*56, s*64), b, 72)) for s in (-1, 1) for a, b in ((-58, -50.4), (61.2, 66))]
def cage_wire():
    """the wire stops people, but shots go through it, as in the original"""
    P, T = [], []
    for lo, hi in (((-56, -57, -30), (56, -55, 66)), ((-63, -51, -30), (-61, 62, 66)), ((61, -51, -30), (63, 62, 66))):
        k = len(P); P += [(x, y, z) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])]; T += [(k+a, k+c, k+b) for q in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)) for a, b, c in ((q[0], q[1], q[2]), (q[0], q[2], q[3]))]
    P = np.array(P, float); return [('d3r_models/collision_fence', P, np.tile([0., 0, 1], (len(P), 1)), np.zeros((len(P), 2)), np.array(T))]

# ---- nozzle: a pipe that ends in a slanted snout; sections as centre (x, z), up direction (x, z), radius ----
SEC = [((34.8, -.25), (0, 1), 36.6), ((2.6, -5.1), (-.38, .925), 36.4), ((-4.5, -8), (-.416, .909), 32.2), ((-10.8, -10.1), (-.446, .895), 28.8), ((-16.4, -12.9), (-.446, .895), 23.2)]
def sec(k, a, h=0):
    i = min(int(max(k, 0)), len(SEC)-2); t = k-i; (c0, u0, r0), (c1, u1, r1) = SEC[i], SEC[i+1]; f = lambda p, q: p+(q-p)*t; u = Vector((f(u0[0], u1[0]), f(u0[1], u1[1]))).normalized(); r = f(r0, r1)+h
    return (f(c0[0], c1[0])+u.x*r*math.sin(a), r*math.cos(a), f(c0[1], c1[1])+u.y*r*math.sin(a))
def hull(line, m, n=112, e=.2, cap=True):
    o = loft('hull', [[sec(k, 2*math.pi*i/n, h) for i in range(n)][::-1] for k, h in line], m, cap); return bevel(o, e, 2, 24) if e else o
def pad(a0, a1, k0, k1, h0, h1, m, e=.2, n=8, s=2):
    """plate that follows the hull between two angles and two sections"""
    A = [a0+(a1-a0)*i/n for i in range(n+1)]; q = 4; return bevel(loft('pad', [[sec(k0+(k1-k0)*j/q, a, h1) for a in A][::-1]+[sec(k0+(k1-k0)*j/q, a, h0) for a in A] for j in range(q+1)], m), e, s, 40)
def knob(a, k, h, r=.8, l=.6, kind='hex'): p, q = Vector(sec(k, a, h)), Vector(sec(k, a, h+1)); return bolt(tuple(p), (q-p).normalized(), r, l, 'steel', kind)
def nozzle():
    P = [hull([(.0, -1), (.0, 0), (.93, 0), (.93, -2)], 'paint', 128)]
    P += [hull([(0, -.5), (0, 2.6), (.09, 2.6), (.09, -.5)], 'frame', 128), hull([(.1, -.5), (.1, 1.5), (.14, 1.5), (.14, -.5)], 'steel', 128)]
    P += [hull([(.86, -.5), (.86, 1.5), (1.02, 1.5), (1.02, -1)], 'frame', 128, .35), hull([(.80, -.5), (.80, .7), (.86, .7), (.86, -.5)], 'steel', 128, .15)]
    # snout: turned steps, a rolled lip and a deep mouth
    line = [(1.0, .4), (1.35, .3), (1.42, -.5), (1.9, -.2), (2.0, .7), (2.35, .7), (2.45, -.1), (3.0, 0), (3.1, .7), (3.45, .7), (3.55, 0), (3.92, .2), (4.0, -.9), (4.0, -3.2)]; P.append(hull(line, 'frame', 128, .22, False))
    c, u = Vector((-16.4, 0, -12.9)), Vector((-.446, 0, .895)); n = Vector((-.895, 0, -.446)); inn = lambda r, d, N_=112: [tuple(c+Vector(Y)*r*math.cos(2*math.pi*i/N_)+u*r*math.sin(2*math.pi*i/N_)-n*d) for i in range(N_)][::-1]
    P += [loft('bore', [inn(r, d) for r, d in ((22.3, .1), (20.0, .1), (19.4, .7), (18.6, 4), (18.6, 6), (17.4, 6.4), (16.6, 13), (14.8, 13.4), (14.2, 19), (1, 19))], 'dark', False)]
    ax = lambda r, a, d: tuple(c+Vector(Y)*r*math.cos(a)+u*r*math.sin(a)-n*d)
    P += [disc(ax(0, 0, 18.8), tuple(n), 5.2, 6.5, 'frame', .5, 40), disc(ax(0, 0, 12.4), tuple(n), 3.4, 1.4, 'steel', .4, 32), disc(ax(0, 0, 11), tuple(n), 1.3, .8, 'rubber', .2, 20)]
    for a in round_(9): P.append(bevel(loft('vane', [[ax(r, a+w+.35*(18.8-d)/7, d) for r, w in ((4.4, -.05), (14.6, -.014), (14.6, .014), (4.4, .05))] for d in (18.8, 16.6, 14.6, 13.6)], 'steel'), .08, 1))
    P += [bolt(ax(21.1, a, .0), tuple(n), .75, .45) for a in round_(18, .1)]
    # straps along the pipe, louvred pockets between them, like the original's
    for a in round_(6, math.pi/6):
        P += [pad(a-.045, a+.045, .13, .87, -.3, 1.0, 'accent', .2, 3), pad(a+.1, a+.44, .62, .84, -.3, 1.3, 'frame', .3, 8, 3)]+[pad(a+.14+j*.15, a+.24+j*.15, .655, .805, 1.0, 1.55, 'accent', .15, 4) for j in range(2)]+[knob(a, k, .95, .7, .4, 'socket') for k in (.2, .42, .64, .82)]
        P += [pad(a+.24, a+.82, .2, .54, -.3, .55, 'paint', .25, 10, 3), pad(a+.33, a+.73, .33, .41, .3, 1.0, 'frame', .3, 8, 3)]+[knob(a+d, k, .5, .6, .35) for d in (.28, .78) for k in (.235, .505)]
    P += [knob(a, .945, 1.5, 1.05, .6) for a in round_(24, .07)]+[pad(a-.07, a+.07, .99, 1.32, .2, 2.0, 'steel', .3, 3, 3) for a in round_(12, .2)]+[knob(a, 1.16, 1.95, .75, .4, 'socket') for a in round_(12, .2)]
    P += [pad(a-.03, a+.03, 2.0, 3.45, .3, 1.3, 'dark', .15, 2) for a in round_(12, .2)]
    for d in (1.0, 1.2): P.append(tube('hose', [sec(.05, d, 2.5), sec(.3, d+.03, 2.3), sec(.6, d+.01, 2.2), sec(.9, d, 3.2), sec(1.3, d, 2.6), sec(1.7, d, 1.2), sec(1.95, d, -.4)], .75, 'rubber', 1.0, 16))
    P += [pad(.93, 1.27, k, k+.035, -.2, 3.3, 'steel', .15, 5) for k in (.27, .58)]
    P.append(loft('back', [[sec(0, 2*math.pi*i/96, h) for i in range(96)][::-1] for h in (-.4, -30)], 'dark')); return join('nozzle', flat(P))
NOZZLE = [((0, -36, -30), (34.8, 36, 30)), ((8, -30, -37), (34.8, 30, 34)), ((-12, -27, -27), (2, 27, 22)), ((-22, -20, -16), (-10, 20, 14))]

# ---- tall urinal: porcelain shell down to the floor, with a sensor head above ----
def tall_urinal():
    lerp = lambda a, b, x: ss_(a, b, x); w0 = 9.4
    def front(x, z): return -(4.3+4.0*lerp(12, 2, z)+8.6*lerp(9.5, 1.8, z)*max(0, 1-(x/9.9)**2)**.8)
    def outline(w, z0, z1, r, n=240):
        q = rr(-w, z0, w, z1, r, 10); q = q+[q[0]]; s = [0]
        for a, b in zip(q, q[1:]): s.append(s[-1]+math.dist(a, b))
        out = []; j = 0
        for i in range(n):
            d = s[-1]*i/n
            while s[j+1] < d: j += 1
            t = (d-s[j])/max(s[j+1]-s[j], 1e-9); out.append((q[j][0]+(q[j+1][0]-q[j][0])*t, q[j][1]+(q[j+1][1]-q[j][1])*t))
        return out
    def lay(w, z0, z1, r, y): return [(x*(1-.1*z/54), y(x, z), z) for x, z in outline(w, z0, z1, r)]
    f = front; back = lambda x, z: -.7-7.5*lerp(9, 1.6, z)
    P = [loft('shell', [lay(*a) for a in ((9.3, 0, 54.5, .5, lambda x, z: 0), (9.4, 0, 54.6, .6, lambda x, z: .5*f(x, z)), (9.4, 0, 54.6, .8, lambda x, z: f(x, z)+1.0), (9.25, .25, 54.45, .9, lambda x, z: f(x, z)+.45), (8.9, .7, 54.1, 1.1, lambda x, z: f(x, z)+.1), (8.3, 1.4, 53.5, 1.4, f),
        (6.6, 3.1, 51.9, 2.6, lambda x, z: f(x, z)+.05), (6.1, 3.3, 51.5, 2.9, lambda x, z: f(x, z)+.35), (5.7, 3.2, 51.1, 3, lambda x, z: f(x, z)+.9), (5.5, 2.3, 50.8, 3, lambda x, z: .88*f(x, z)), (5.3, 1.5, 50.4, 3, lambda x, z: min(-1.7, .76*f(x, z))), (4.8, 1.1, 49.7, 3, lambda x, z: min(back(x, z)-.7, .6*f(x, z)*lerp(6, 1.6, z))), (3.8, 1.2, 48.4, 2.6, back))], 'paint')]
    P += [disc((0, -10.3, 1.0), Z, 2.0, .45, 'steel', .15)]+[cyl('hole', (1.2*math.cos(a), -10.3+1.2*math.sin(a), 1.4), Z, .28, .1, 10, 'rubber') for a in round_(6)]+[loft('cake', [[(2.2+1.4*k*math.cos(a), -12.3+1.2*k*math.sin(a), 1.95+h) for a in round_(24)] for h, k in ((-.3, .9), (.2, 1), (.7, .95), (.9, .75))], 'lamp')]
    P += [disc((0, -1.2, 45.4), (0, -1, 0), 1.6, .5, 'steel', .15), bevel(cyl('jet', (0, -1.7, 45.4), (0, -.75, -.66), .75, 1.3, 20, 'steel', .5), .1, 2)]+[bolt((s*6.2, f(6.2, 2)+.35, 1.75), (s*.55, -.83, 0), .5, .35, 'steel', 'socket') for s in (-1, 1)]
    # collar, stem and the sensor's head
    P += [H(rr(-6.2, -6.9, 6.2, -1.4, 1.6), 54.1, 55.2, 'frame', .3, 3), H(rr(-4.9, -6.3, 4.9, -1.7, 1.3), 55, 56.2, 'steel', .4, 3), disc((0, -4, 56), Z, 1.5, .7, 'frame', .2), cyl('stem', (0, -4, 56.4), Z, .8, 3.6, 24, 'steel'), ringed((0, -4, 58.2), Z, 1.15, .9, 'steel', .15)]+[bolt((s*5.2, -4.1, 55.15), Z, .5, .3, 'steel', 'socket') for s in (-1, 1)]
    hd = [(.2, -2.0), (1.6, -2.1), (2.3, -2.6), (2.65, -3.6), (2.7, -4.2), (2.7, -6.2), (2.55, -7.1), (2.1, -8.1), (1.6, -8.5), (1.35, -8.55), (1.25, -8.2), (.2, -8.2)]; o = loft('head', [[(r*math.cos(a), y, 61.9+1.18*r*math.sin(a)) for a in round_(48)] for r, y in hd], 'frame'); P += [bevel(o, .12, 2, 40), cyl('lens', (0, -8.15, 61.9), (0, -1, 0), 1.15, .15, 28, 'screen'), cyl('eye', (0, -8.28, 61.9), (0, -1, 0), .4, .1, 16, 'accent')]
    P += [loft('band', [[(r*math.cos(a), y, 61.9+1.18*r*math.sin(a)) for a in round_(48)] for r, y in ((2.6, -4.7), (2.95, -4.75), (2.95, -5.55), (2.6, -5.6))], 'steel')]+[tube('pipe', [(0, -2.4, 60.6), (0, -1.1, 60.2), (0, -.5, 58.8), (0, -.6, 56.6), (0, -.9, 54.2)], .55, 'steel', .4, 16)]
    return join('urinal', flat(P))
def ss_(a, b, x): t = min(1, max(0, (x-a)/(b-a))); return t*t*(3-2*t)
TALL_URINAL = [((-9, -8, 0), (9, 0, 54.6)), ((-7, -16, 0), (7, -8, 3.4)), ((-2.8, -8.4, 54.6), (2.8, -2, 65))]

# ---- hose block: a control unit that a bundle of padded hoses runs into; the wall is at y = 61.5 ----
def bulge(y): return -7.2*((y-17)/40)**2
def curved(objs, step=5):
    """parts drawn flat in the y, z plane, bent with the side of the block"""
    out = flat(objs)
    for o in out:
        bm = bmesh.new(); bm.from_mesh(o.data); ys = [v.co.y for v in bm.verts]; y = math.ceil(min(ys)/step)*step
        while y < max(ys)-.05:
            if y > min(ys)+.05: bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=(0, y, 0), plane_no=(0, 1, 0), dist=.001)
            y += step
        for v in bm.verts: v.co.x += bulge(v.co.y)
        bm.to_mesh(o.data); bm.free()
    return out
def buckle(y, z):
    """over-centre clip that holds the two side plates together"""
    return [W(rr(y-3.6, z-1, y+3.6, z+9.6, .7), 25.0, 25.7, 'steel', .15), W(rr(y-2.9, z-5.6, y+2.9, z+4.4, .6), 25.3, 26.6, 'frame', .25, 3), W(rr(y-2.3, z-4.6, y+2.3, z-.2, .4), 26.4, 27.0, 'steel', .15), W(rr(y-3.2, z+4.2, y+3.2, z+5.4, .5), 25.5, 26.9, 'steel', .2)]+[W(rr(y+s*2.75-.4, z+4.6, y+s*2.75+.4, z+11.6, .3), 25.4, 26.3, 'steel', .12) for s in (-1, 1)]+[W(rr(y-3.4, z+10.6, y+3.4, z+12.2, .5), 25.2, 26.5, 'steel', .2)]
def dial(y, z, a):
    P = [disc((24.6, y, z), OX, 7.6, 1.3, 'frame', .3, 56), disc((25.6, y, z), OX, 6.4, .7, 'dark', .15, 48)]+[bolt((25.85, y+7*math.cos(t), z+7*math.sin(t)), OX, .42, .25, 'steel', 'socket') for t in round_(6, a)]
    c, s = math.cos(a), math.sin(a); R = lambda q: [(y+u*c-v*s, z+u*s+v*c) for u, v in q]; return P+[W(R(rr(-1.7, -4.8, 1.7, 4.8, .8)), 26.2, 28.2, 'frame', .4, 3), W(R(rr(-.35, 1.4, .35, 4.2, .2)), 28.1, 28.4, 'lamp', .05, 1), disc((26.2, y, z), OX, 3.2, .8, 'steel', .2, 32)]
def hoseblock():
    P = [B(-15.5, -21, -65.6, 15.5, 60, 2, 'dark', .4), B(-13, -39, -64, 13, -18, 3, 'dark', .5), B(-12.6, 40, 0, 12.6, 60.5, 58, 'dark', 1)]
    # ---- side: base plate, upper plate with two dials, lower plate, both held by clips
    S = [W(ccw([(-22, -66), (15, -65.6), (54.6, -65.6), (56.6, -24), (39, -9), (-3, -9), (-22, -20)]), 21.6, 23.4, 'frame', .2)]
    up = [(-20.4, -24.6), (56, -24.6), (57.4, -20), (57, -8), (53, -1), (46, 1.6), (20, 1.6), (2, 4.6), (-8, 7), (-15, 6), (-19.4, 1), (-21, -8)]; lo = [(-20.6, -65), (54.4, -65), (55.6, -29), (-20.6, -29)]
    a = W(ccw(up), 23, 25.2, 'paint', 0); cut(a, *[disc((20, y, z), OX, .95, 9, 'dark', 0, 16) for y, z in [(6+k*6.6, -6.5) for k in range(5)]+[(9+k*6.6, -13.6) for k in range(4)]]); b = W(ccw(lo), 23, 25.1, 'paint', 0); cut(b, W(rr(-17, -61.6, 0, -53, .8), 24.5, 30, 'dark', 0))
    S += [bevel(a, .45, 3, 30), bevel(b, .4, 3, 30), W(ccw(inset(ccw(lo), 2.6)), 24.9, 25.35, 'paint', .15, 1)]+[W(rr(-16, -60.6+k*2.2, -1, -59.4+k*2.2, .4), 24.4, 25.0, 'steel', .12) for k in range(4)]
    S += dial(-8.6, -8.6, .1)+dial(46, -9.6, -.6)+buckle(-3, -38.4)+buckle(43, -38.4)+[bolt((25.1, y, z), OX, .7, .4) for y, z in ((-18.4, -62.8), (52, -62.8), (53.2, -31.4), (-18.4, -31.4), (18, -62.8), (18, -31.4), (18, -.9), (18, -22), (54.4, -21), (-16, 2.6))]
    S += [W(rr(y, -27.6, y+4, -25.6, .4), 24.2, 25.7, 'steel', .2) for y in (9, 24)]+[W(rr(8.6, -57.2, 35, -40.6, .5), 25.2, 25.5, 'frame', .08, 1), W(rr(46, -61, 51.6, -47.2, .3), 25.2, 25.5, 'accent', .06, 1)]
    # strip in front of the plates, with studs and a small meter
    S += [W(rr(-32.6, -65.6, -22.6, 9.6, .8), 24.0, 27.2, 'frame', .35, 3), W(rr(-30.6, -4, -24.6, 7.6, 2.8), 27, 27.5, 'steel', .15)]+[disc((27.2, -27.6+y, z), OX, .8, .5, 'dark', .15, 18) for y, z in ((-1.4, 4.6), (1.4, 4.6), (0, 1.8), (-1.4, -1), (1.4, -1))]
    S += [W(rr(-28.8+j*1.5, z+i*1.5, -27.9+j*1.5, z+.9+i*1.5, .2), 27.1, 27.5, 'lamp', .06, 1) for z in (-12, -22, -32, -41) for i in range(2) for j in range(2)]+[W(rr(-30.6, -60, -24.6, -47.6, .5), 27.1, 27.9, 'dark', .15), W(rr(-29.6, -56, -25.6, -50, .3), 27.8, 28.1, 'lamp', .05, 1), disc((27.8, -27.6, -58), OX, .7, .5, 'steel', .1, 18)]
    P += both_x(curved(S))
    # ---- head: the casing the hoses enter, belted down
    q = [(-18, 8), (-18, 51.8), (-21, 53.2), (-45.6, 52.2), (-54.6, 44.2), (-54, 28.4), (-46.4, 25), (-44, 3), (-40, 1)]; o = W(ccw(q), -15.6, 15.6, 'paint', 0)
    for s in (-1, 1): cut(o, W(ccw([(-40, 27.4), (-22, 27.4), (-22, 33), (-26, 36), (-36, 36), (-40, 33)]), *sorted((s*14.2, s*20)), 'dark', 0))
    cut(o, F(rr(-9, 29.6, 9, 42, 1.2), -53.4, -60, 'dark', 0)); P += [bevel(o, 1.1, 4, 30), F(rr(-8.2, 30.4, 8.2, 41.2, .8), -52.6, -54, 'frame', .25)]+[F(rr(-6.6, 32+k*2, 6.6, 33+k*2, .4), -53.7, -54.4, 'dark', .12) for k in range(4)]
    P += [W(ccw([(-47.6, 9), (-17.2, 9), (-17.2, 17), (-48.4, 17)]), -16.3, 16.3, 'frame', .35, 3), F(rr(-5, 8.2, 5, 17.8, .8), -47.8, -49.6, 'steel', .3, 3), F(rr(-3, 10, 3, 16, .5), -49.2, -50.4, 'frame', .25), F(rr(-16.4, 21, 16.4, 23.4, .4), -45.6, -47.2, 'steel', .2)]
    H1 = [W(rr(-34, 10, -28, 16, .6), 16.1, 17.8, 'steel', .3, 3), W(rr(-32.6, 11.2, -29.4, 14.8, .4), 17.5, 18.5, 'frame', .25), W(rr(-27, 11, -20, 15, .5), 16.1, 17.2, 'steel', .2)]+[W(rr(-38.6+k*4.6, 28.6, -35.6+k*4.6, 31.4, .4), 14.1, 14.9, 'steel', .15) for k in range(4)]
    H1 += [bolt((15.6, y, z), OX, .7, .4) for y, z in ((-21, 48.6), (-44, 48), (-21, 38), (-44.6, 37), (-43, 21), (-21, 21))]+[W(rr(-43, 41, -33, 46, .4), 15.5, 15.85, 'lamp', .05, 1), W(rr(-31.4, 41, -25, 46, .4), 15.5, 15.85, 'steel', .08, 1), W(ccw([(-20.6, 38), (-17.8, 38), (-17.8, 53.4), (-20.6, 53.4)]), 14.9, 16.4, 'frame', .25)]
    # ---- nose below it: chamfered casing with a cable tray behind
    n = loft('nose', [[(w*x, y, z) for x, y in ((-1, y1), (-1, (y0+y1)/2-1), (-.5, y0), (.5, y0), (1, (y0+y1)/2-1), (1, y1))] for z, y0, y1, w in ((-65.4, -51.6, -31, 15.6), (-48, -56.6, -31.5, 15.8), (-29, -61.6, -32, 14.4), (-20, -60, -33, 13.8), (-12.4, -56, -34, 12.8), (-10, -51, -35, 11.6))], 'paint'); P.append(bevel(n, .8, 4, 26))
    P += [loft('cover', [[(x, y0-(.9 if abs(x) < 4 else .2), z) for x in (-4.6, -3.8, 3.8, 4.6)]+[(4.6, y0+1.5, z), (-4.6, y0+1.5, z)] for z, y0 in ((-62, -52.6), (-48, -56.6), (-30, -61.4))], 'frame'), F(rr(-3, -26.6, 3, -20.6, .6), -59, -61.8, 'dark', .25)]
    H1 += [bolt((14.6, y, z), OX, .8, .5) for y, z in ((-37, -60), (-37, -36), (-37, -19))]+[tube('lead', [(9+j*1.8, -34, -9), (10+j*1.8, -30-j, -2), (10.4+j*1.8, -30, 6)], .8, 'dark', .8, 12) for j in range(3)]
    H1 += [bent('handle', [(12.5, -45, 10.9), (16, -46.4, 10.9), (16, -61.4, 10.9), (16, -61.4, -35.8), (16, -41, -35.8), (13, -39, -35.8)], 1.15, 3.4, 'steel', 18, 8), ringed((16, -45.6, 10.9), Y, 2.1, 2.4, 'frame', .3), ringed((16, -41.4, -35.8), Y, 2.1, 3, 'frame', .3), ringed((16, -61.4, -12), Z, 1.55, 16, 'dark', .3)]
    # ---- hoses: padded jackets, collars at both ends, saddles in the middle; (x, z, radius) at the casing, half way and at the wall
    rnd = random.Random(3); lines = [((5.6, 44.4, 6.6), (6, 42.6, 7.4), (8, 56.6, 8.2)), ((9.2, 36, 6.4), (11.6, 35, 7.6), (14.6, 46.2, 7.4)), ((9.6, 27.6, 6.4), (15, 26, 7.4), (16.4, 34.4, 7.2)), ((9.4, 19.4, 6.2), (15.4, 17, 6.8), (17.4, 23.8, 7.0)), ((8.8, 11.6, 5.6), (12.8, 10.4, 6.6), (12.6, 13, 6.6))]
    for k, (a, m, w) in enumerate(lines):
        pts = [(a[0], -19, a[1]), (a[0]+.4, -9, a[1]-.3), (m[0]-.6, 6, m[1]+rnd.uniform(-.6, .6)), (m[0], 18, m[1]), ((m[0]+w[0])/2+.8, 34, (m[1]*.55+w[1]*.45)-.6), (w[0]-.2, 50, w[1]-.8), (w[0], 61.4, w[1])]; f = lambda t, a=a, m=m, w=w, k=k: (a[2]+(m[2]-a[2])*min(1, t*2.2) if t < .45 else m[2]+(w[2]-m[2])*(t-.45)/.55)+.22*math.sin(t*61+k*2)+.16*math.sin(t*113+k)-.75*math.exp(-((t-.62)/.018)**2)-.6*math.exp(-((t-.3)/.016)**2)
        H1.append(tube('jacket', pts, f, 'rubber', .7, 36)); d = Vector((w[0]-(m[0]+w[0])/2, 26, w[1]-m[1]*.55-w[1]*.45)).normalized()
        H1 += [ringed((w[0], 58.4, w[1]), Y, w[2]+.9, 4.4, 'frame', .35, 44), ringed((a[0]+.1, -15.4, a[1]-.1), Y, a[2]+.8, 3.4, 'frame', .3, 40), ringed((a[0]+.1, -15.4, a[1]-.1), Y, a[2]+1.2, .9, 'steel', .2, 40)]
        i = int(.62*200); p = Vector(pts[4]); H1 += [ringed(tuple(p+Vector((0, 1.4, .9))), tuple(d), f(.5)+.35, 2.0, 'steel', .3, 40)]
    P += both_x(H1)+[tube('jacket', [(0, -19, 45), (0, -5, 45), (0, 12, 43), (0, 34, 49), (0, 50, 56), (0, 61.4, 57)], lambda t: 7+.2*math.sin(t*70), 'rubber', .8, 28)]
    # saddle plates that hold the upper hoses down
    P += both_x([bevel(loft('saddle', [[(x, y, z+h) for x, z in ((0.2, 0), (6, 1.4), (10.4, -.6), (13.4, -5.4))]+[(x, y, z+h-.9) for x, z in ((13.4, -5.4), (10.4, -.6), (6, 1.4), (0.2, 0))] for y, h in ((21, 51.4), (31, 54.6))], 'frame'), .2, 2, 30)]+[bolt((x, y, z), (.15, -.3, .95), .8, .45, 'steel', 'socket') for x, y, z in ((3, 23, 52.7), (3, 29, 54.6), (8.6, 23, 52.7), (8.6, 29, 54.7))])
    return join('hoseblock', flat(P))
HOSEBLOCK = [((-19, -33, -66), (19, 61.5, 8)), ((-25, 0, -66), (25, 36, 2)), ((-16, -55, 1), (16, -17, 53)), ((-15.8, -58, -65.5), (15.8, -31, -10)), ((-17.4, -63, -37), (-14.4, -40, 12)), ((14.4, -63, -37), (17.4, -40, 12)), ((-20, -18, 5), (20, 34, 50)), ((-24, 34, 5), (24, 61.5, 60))]
