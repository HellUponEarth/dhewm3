# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Washroom and cleaning things: basin, toilet, urinal, soap, hand dryer, paper holder, pipe clamp, bin, mop and bucket.
Things on a wall hang at y = 0 and face -y, like the game's; the toilet stands against x = 0 and faces +x."""
import random
from kit import *
from office import rr, slab, X, Y, Z
from vending import front_slab, hole, vents

def ss(a, b, x): t = min(1, max(0, (x-a)/(b-a))); return t*t*(3-2*t)
def oval(cx, cy, rx, ry, z, p=2.4, n=56):
    """rounded outline between an ellipse (p = 2) and a rectangle (large p)"""
    f = lambda v: math.copysign(abs(v)**(2/p), v)
    return [(cx+rx*f(math.cos(2*math.pi*(i+.5)/n)), cy+ry*f(math.sin(2*math.pi*(i+.5)/n)), z) for i in range(n)]

def tube(name, pts, r, mat='steel', step=.6, sides=20, rib=0, pitch=1.2):
    """pipe along a smooth curve through the points; rib makes it a corrugated hose"""
    pts = [Vector(p) for p in pts]; q = [pts[0]*2-pts[1]]+pts+[pts[-1]*2-pts[-2]]; path = []
    for a, b, c, d in zip(q, q[1:], q[2:], q[3:]):
        for k in range(24): t = k/24; path.append(((b*2)+(c-a)*t+(a*2-b*5+c*4-d)*t*t+(b*3-a-c*3+d)*t**3)*.5)
    path.append(pts[-1]); s = [0]
    for a, b in zip(path, path[1:]): s.append(s[-1]+(b-a).length)
    n = max(2, round(s[-1]/step)); out = []; j = 0; u = None
    at = []
    for i in range(n+1):
        d = s[-1]*i/n
        while j < len(s)-2 and s[j+1] < d: j += 1
        at.append(path[j].lerp(path[j+1], (d-s[j])/max(s[j+1]-s[j], 1e-9)))
    for i, p in enumerate(at):
        t = (at[min(i+1, n)]-at[max(i-1, 0)]).normalized(); u = t.orthogonal().normalized() if u is None else (u-t*u.dot(t)).normalized(); v = t.cross(u)
        rad = (r(i/n) if callable(r) else r)+rib*(.5+.5*math.cos(2*math.pi*s[-1]*i/n/pitch)); out.append([p+(u*math.cos(2*math.pi*k/sides)+v*math.sin(2*math.pi*k/sides))*rad for k in range(sides)])
    return loft(name, out, mat)
def disc(p, axis, r, h, mat='steel', e=.15, n=36): return bevel(cyl('disc', p, axis, r, h, n, mat), e, 2)
def screws(ps, axis, r=.3, mat='steel'): return [bolt(p, axis, r, .15, mat, 'socket') for p in ps]

def sink():
    """25 x 27 x 29 porcelain basin on a wall, with tap, waste pipe and trap"""
    P = []
    def rim(w, y0, y1, z, p, bow):   # flat towards the wall, bowed to the front
        c, h = (y0+y1)/2, (y1-y0)/2; return [(x, y-bow*(1-(x/w)**2)*ss(c, y0, y), z) for x, y, z in oval(0, c, w, h, z, p, 88)]
    P.append(loft('bowl', [rim(*a) for a in ((3.0, -14.5, -8.5, 9.4, 2.2, 0), (5.6, -17.5, -6, 10.8, 2.3, 0), (7.6, -20, -4, 13.2, 2.5, .4), (8.9, -21.6, -2.6, 16.6, 2.8, 1), (9.5, -22.4, -1.6, 18.5, 3.2, 1.5), (11.6, -24, -.2, 18.9, 7, 2.8),
        (12.1, -24.3, 0, 19.4, 8, 3), (12.3, -24.4, 0, 21.7, 8, 3), (12.1, -24.2, 0, 22.3, 8, 3), (11.6, -23.8, -.3, 22.6, 7, 2.9), (10.2, -22.8, -5.9, 22.6, 4.5, 2.6), (9.8, -22.5, -6.2, 22.3, 4.2, 2.5), (9.3, -22, -6.6, 21, 3.8, 2.2), (8.4, -21, -7.1, 18, 3.2, 1.6), (6.8, -19.2, -7.8, 15.2, 2.7, .8), (4.2, -17, -9, 13.4, 2.3, .2), (1.7, -14.2, -10.8, 12.7, 2, 0), (1.5, -14, -11, 11.8, 2, 0))], 'paint'))
    P += [disc((0, -12.5, 12.4), Z, 1.65, .45), cyl('drain', (0, -12.5, 12.6), Z, .95, .3, 20, 'rubber')]+[bevel(loft('bar', [[(x, y, z) for x, y in rect(-1, -12.6+o, 1, -12.4+o)] for z in (12.7, 12.95)], 'steel'), .04, 1) for o in (-.5, 0, .5)]
    P += [disc((0, -6.75, 19.6), (0, -.96, .28), .95, .35, 'steel', .1), cyl('over', (0, -7.05, 19.7), (0, -.96, .28), .5, .1, 16, 'rubber')]
    # tap: plate, two levers, bent spout
    P.append(slab('plate', rr(-5.2, -4.5, 5.2, -1.2, 1.5), 22.5, 23.3, 'steel', .22, 3)); P += [disc((0, -2.85, 23.2), Z, 1.35, 1.1, 'steel', .2), tube('spout', [(0, -2.85, 24), (0, -3, 25.9), (0, -5.2, 27.5), (0, -9.2, 27.6), (0, -12.0, 26.4), (0, -12.9, 24.7)], lambda t: .95-.2*t, 'steel', .35, 28), disc((0, -12.95, 24.35), (0, -.35, -.94), .92, .5, 'steel', .1)]
    for s, m in ((-1, 'accent'), (1, 'lamp')): P += [disc((s*3.7, -2.85, 23.2), Z, .95, 1.0, 'steel', .15), bevel(loft('lever', [[(s*3.7+a, -2.85-t, z+t*.12) for a, z in ((-w, 24.1), (w, 24.1), (w, 24.6), (-w, 24.6))] for t, w in ((-.7, .55), (2.9, .38))], 'steel'), .15, 3), cyl('dot', (s*3.7, -2.7, 24.6), Z, .3, .1, 16, m)]
    # waste: pipe, slip nuts, bottle trap, wall flange
    P += [tube('waste', [(0, -12.5, 10), (0, -12.5, 6), (0, -12.4, 2.4), (0, -11, .9), (0, -9, 1.2), (0, -7.8, 3), (0, -6, 4.3), (0, -3, 4.4), (0, 0, 4.4)], 1.1, 'steel', .5, 24), disc((0, -.1, 4.4), (0, -1, 0), 4.7, .7, 'frame', .25, 48), disc((0, -.8, 4.4), (0, -1, 0), 2.3, .6, 'steel', .2)]
    for p, a in (((0, -12.5, 9.2), (0, 0, -1)), ((0, -12.45, 4.4), (0, 0, -1)), ((0, -4.4, 4.45), Y)): P += [bevel(cyl('nut', p, a, 1.65, 1.1, 8, 'frame'), .14, 2), disc(Vector(p)+Vector(a)*1.1, a, 1.45, .35, 'steel', .1)]
    P += screws([(3.4*math.cos(a), -.8, 4.4+3.4*math.sin(a)) for a in (.8, 2.35, 3.95, 5.5)], (0, -1, 0)); P += [tube('feed', [(s*3.7, -2.9, 19), (s*3.9, -2.9, 14), (s*4.6, -1.6, 9.5), (s*4.8, 0, 8.6)], .33, 'steel', .5, 12) for s in (-1, 1)]
    return join('sink', P)

def toilet():
    """42 x 36 x 29: pedestal with a split seat, flushing block at the wall, corrugated suction hoses on both sides"""
    P = []; O = lambda cx, rx, ry, z, p: oval(cx, 0, rx, ry, z, p, 72)
    P.append(loft('bowl', [O(*a) for a in ((19, 17.0, 11.0, 0, 3), (19, 17.4, 11.4, .3, 3), (19, 17.4, 11.4, 1.7, 3), (19, 16.6, 10.7, 2.4, 2.9), (19.2, 14.6, 9.0, 4.6, 2.6), (19.8, 13.4, 8.0, 8, 2.5), (20.8, 13.6, 8.2, 11.5, 2.4), (22.4, 15.2, 10.3, 15.5, 2.3), (23.9, 16.6, 12.8, 19.6, 2.25), (24.5, 17.0, 14.0, 23, 2.25), (24.6, 17.1, 14.3, 25.8, 2.25), (24.6, 16.9, 14.1, 26.5, 2.25), (24.6, 16.3, 13.5, 26.9, 2.25),
        (25.4, 13.4, 10.4, 26.9, 2.2), (25.5, 12.7, 9.7, 26.4, 2.2), (25.5, 12.5, 9.5, 24.6, 2.2), (25.3, 11.4, 8.7, 21, 2.2), (24.6, 8.6, 6.6, 17.6, 2.1), (23.4, 5.4, 4.4, 15.4, 2), (22.8, 4.2, 3.4, 14.2, 2), (22.6, 3.8, 3.0, 12, 2))], 'paint'))
    P.append(loft('water', [oval(23.2, 0, 5.2, 4.3, z, 2, 36) for z in (14.6, 15.25)], 'lamp'))
    seat = loft('seat', [oval(24.9, 0, 17.0, 14.4, z, 2.25, 72) for z in (27.25, 28.45)], 'frame'); cut(seat, loft('c', [oval(25.6, 0, 11.6, 8.8, z, 2.2, 72) for z in (25, 30)], 'frame'), slab('c', rect(33, -3.7, 50, 3.7), 25, 30, 'frame', .01, 1), slab('c', rect(0, -20, 10.4, 20), 25, 30, 'frame', .01, 1)); P.append(bevel(seat, .38, 4, 35))
    P += [slab('pad', rr(x-1.1, y-.6, x+1.1, y+.6, .4), 26.8, 27.35, 'rubber', .1) for x, y in ((35, 9.0), (35, -9.0), (16, 11.5), (16, -11.5))]
    P += [bevel(cyl('hinge', (10.2, s*8.2-1.6, 27.7), Y, .95, 3.2, 24, 'steel'), .15, 2) for s in (-1, 1)]
    # flushing block
    P.append(bevel(loft('tank', [oval(4.9, 0, 4.8, 9.6, z, 9, 48) for z in (13.6, 25.6)], 'paint'), .6, 4, 40)); P.append(bevel(loft('foot', [oval(4.4, 0, 4.2, 7.4, z, 9, 48) for z in (0, 13.8)], 'dark'), .3, 2, 40))
    P.append(bevel(loft('head', [[(x, y, z) for x, z in ((5.4, 25.2), (12.6, 25.2), (14.3, 26.2), (14.3, 27.6), (13.3, 28.5), (6.8, 28.5), (5.4, 27.4))] for y in (-4.7, 4.7)], 'frame'), .3, 3)); P += [disc((10, 0, 28.4), Z, 2.3, .3, 'steel', .12), disc((10, 0, 28.6), Z, 1.7, .35, 'accent', .14), disc((6.5, 0, 28.4), Z, .4, .2, 'steel', .06)]
    for s in (-1, 1):
        a = (0, s, 0); P += [disc((14.0, s*6, 14.0), a, 3.5, 6.2, 'frame', .3), disc((14, s*12.1, 14), a, 2.9, .9, 'steel', .25), disc((14, s*12.9, 14), a, 2.0, .45, 'accent', .15)]+[bolt((14+3.1*math.cos(k*1.047), s*12.1, 14+3.1*math.sin(k*1.047)), a, .33, .2) for k in range(6)]
        P += [tube('hose', [(14.2, s*9.4, 11), (13.6, s*12.2, 7.6), (10.5, s*14.4, 5.2), (6, s*15.0, 5.0), (0.2, s*14.9, 5.6)], 2.15, 'rubber', .24, 24, .5, 1.25), disc((.1, s*14.9, 5.6), X, 3.2, 1.0, 'steel', .2), disc((1.0, s*14.9, 5.6), X, 2.8, 1.2, 'frame', .2)]
        P += [bolt((x, s*(11.2-.02*(x-19)**2), 1.75), Z, .7, .45) for x in (13, 26)]; P.append(tube('pipe', [(2, s*8.0, 22), (3, s*11.4, 22), (4.5, s*12.4, 19), (9, s*12.2, 15.5), (12, s*10, 14.2)], .7, 'steel', .5, 16))
    return join('toilet', P)

def urinal():
    """17 x 20 x 44 porcelain shell with flush pipe and valve above"""
    P = []; front = lambda z: -10.6-8.6*ss(25, 10.5, z)
    def ring(w, z0, z1, y, n=72):
        out = []
        for i in range(n):
            a = 2*math.pi*(i+.5)/n; c, s = math.cos(a), math.sin(a); z = (z0+z1)/2+(z1-z0)/2*math.copysign(abs(s)**.86, s); out.append((w*math.copysign(abs(c)**.86, c)*(1-.33*ss(15, 31, z)), y(z), z))
        return out
    P.append(loft('shell', [ring(*a) for a in ((3.6, 5, 33.5, lambda z: -.1), (6.6, 2.6, 35.6, lambda z: -.9), (7.8, 1.6, 36.4, lambda z: .28*front(z)), (8.3, 3.4, 36.9, lambda z: .6*front(z)), (8.5, 6.6, 37.1, lambda z: .86*front(z)), (8.5, 8.6, 37.1, lambda z: front(z)+.9), (8.2, 9.2, 36.9, lambda z: front(z)+.2), (7.6, 9.9, 36.4, lambda z: front(z)),
        (6.5, 11, 35.3, lambda z: front(z)+.1), (6.1, 11.3, 34.9, lambda z: front(z)+.6), (5.8, 11.0, 34.5, lambda z: .84*front(z)), (5.4, 9.6, 33.6, lambda z: .6*front(z)), (4.6, 9.4, 32.4, lambda z: min(-3.2, .4*front(z))), (3.0, 11.5, 30, lambda z: -2.9))], 'paint'))
    P += [disc((0, -8.6, 9.3), (0, -.15, 1), 2.3, .5, 'steel', .15)]+[cyl('hole', (1.35*math.cos(k*1.047), -8.65-1.35*math.sin(k*1.047), 9.78), (0, -.15, 1), .3, .06, 10, 'rubber') for k in range(6)]
    rnd = random.Random(4); P.append(loft('cake', [oval(.4, -11.0-.1*h, 1.9*k, 1.5*k, 10.7+h, 2.6, 24) for h, k in ((-.6, .9), (.1, 1), (.5, .95), (.7, .75))], 'lamp'))
    P += [disc((0, -3.1, 28.2), (0, -1, 0), 1.7, .5, 'steel', .15), bevel(cyl('jet', (0, -3.6, 28.2), (0, -.8, -.6), .8, 1.3, 20, 'steel', .55), .1, 2)]+[bevel(front_slab('sensor', rr(-1.5, 32.0, 1.5, 33.7, .4), -4.4, -2.8, 'dark', .12), .02, 1)]
    P += [tube('pipe', [(0, -6.4, 35.5), (0, -6.4, 38.0), (.5, -6.2, 40.0), (1.2, -4.6, 41), (1.3, -2, 41), (1.3, 0, 41)], 1.25, 'steel', .4, 28), disc((1.3, 0, 41), (0, -1, 0), 3.1, .7, 'frame', .22, 40), bevel(cyl('nut', (1.3, -.7, 41), (0, -1, 0), 1.9, 1.1, 6, 'steel'), .15, 2), bevel(cyl('nut', (0, -6.4, 36.6), Z, 1.9, 1.1, 6, 'steel'), .15, 2), disc((0, -6.4, 36.0), Z, 2.3, .6, 'frame')]
    a = (-.55, -.83, 0); P += [bevel(cyl('body', (0, -6.3, 38.6), a, 1.7, 3.4, 28, 'frame'), .2, 2), bevel(cyl('valve', (-1.7, -8.9, 38.6), a, 2.5, 1.5, 10, 'steel', 2.3), .25, 3), disc((-2.6, -10.2, 38.6), a, 1.5, .4, 'accent', .12)]
    P += screws([(1.3+2.45*math.cos(k), -.65, 41+2.45*math.sin(k)) for k in (.8, 2.35, 3.95, 5.5)], (0, -1, 0)); return join('urinal', P)

def soap():
    """5.8 x 5.4 x 9.3 soap dispenser: coloured shell on a grey back, push lever below"""
    P = [bevel(loft('back', [[(x, y, z) for x, z in rr(-2.6, .1, 2.6, 8.7, .7)] for y in (0, -1.3)], 'frame'), .12, 2)]
    P.append(loft('shell', [oval(0, y, rx, ry, z, p, 48) for rx, ry, y, z, p in ((1.5, 1.5, -2.2, 2.5, 3), (1.75, 1.75, -2.35, 2.7, 3), (2.5, 2.25, -2.5, 4.1, 3), (2.85, 2.5, -2.6, 5.4, 3), (2.8, 2.55, -2.6, 6.9, 3), (2.6, 2.4, -2.45, 7.9, 3), (2.2, 2.0, -2.2, 8.6, 3), (1.6, 1.4, -1.9, 8.85, 3))], 'paint'))
    P += [bevel(loft('rib', [[(x, y, z) for x, y in rr(-1.2, -5.2, 1.2, -4.0, .3)] for z in (5.0+i*.42, 5.2+i*.42)], 'paint'), .05, 1) for i in range(4)]; P.append(front_slab('level', rr(-.7, 7.0, .7, 7.35, .15), -4.98, -4.4, 'lamp', .06))
    P.append(bevel(plate('lever', [(-4.6, .5), (-1.2, 1.2), (-1.2, 2.4), (-3.2, 2.6), (-4.9, 1.0)], -1.3, 1.3, 'dark'), .18, 3)); P.append(front_slab('mark', rr(-.45, 1.35, .45, 1.65, .1), -4.72, -4.2, 'accent', .04, 1)); P += [disc((0, -2.6, .35), Z, .5, .5, 'steel', .08), cyl('spout', (0, -2.6, -.4), Z, .27, .9, 14, 'rubber', .34)]
    P += [disc((s*2.75, -.7, 4.5), (s, 0, 0), .5, .2, 'steel', .06) for s in (-1, 1)]; return join('soap', P)

def dryer():
    """18 x 11 x 11 hot air hand dryer, enamelled steel"""
    P = []; b = plate('case', [(0, 0), (0, 11.1), (-7.1, 11.1), (-9.1, 8.2), (-9.1, 2.3), (-7.4, 0)], -8.9, 9.1, 'paint'); bevel(b, .4, 4, 24); cut(b, hole(rr(-8.2, 6.0, -1.4, 7.8, .3), -20, -8.85), hole(rr(.7, 4.2, 7.3, 7.4, .4), -20, -8.8), hole(rect(.8, 1.95+.75, 7.2, 3.75), -20, -8.2)); P.append(b)
    P += [front_slab('panel', rr(-8.0, 6.15, -1.6, 7.65, .2), -9.0, -8.8, 'dark', .06), front_slab('door', rr(.95, 4.45, 7.05, 7.15, .25), -9.05, -8.7, 'steel', .1), front_slab('plate', rr(4.3, 8.75, 8.2, 9.4, .15), -9.02, -8.2, 'steel', .06, 1)]
    P += [disc((-7.2, -8.95, 6.9), (0, -1, 0), .42, .3, 'accent', .1), disc((-6, -8.95, 6.9), (0, -1, 0), .25, .15, 'lamp', .05, 20)]+[front_slab('tick', rect(-5+i*.55, 6.6, -4.75+i*.55, 7.2), -9.06, -8.9, 'steel', .03, 1) for i in range(5)]
    P += [bevel(plate('blade', [(-8.3, z), (-9.0, z-.1), (-9.0, z), (-8.3, z+.18)], .9, 7.1, 'steel'), .03, 1) for z in (2.85, 3.13, 3.41)]; P.append(front_slab('stripe', rr(2.2, 1.6, 7.3, 2.15, .1), -8.95, -8.0, 'accent', .04, 1))
    # nozzle: hood, mouth with a grating, ring where it turns
    P.append(disc((-5.6, -7.2, 1.5), (0, -.75, -.4), 2.5, 1.6, 'steel', .2)); n = plate('nozzle', [(-8.2, 4.6), (-10.4, 3.7), (-11.1, 1.3), (-11.1, .7), (-7.0, .5), (-7.0, 3.4)], -7.7, -3.5, 'paint'); bevel(n, .4, 4, 30); cut(n, slab('c', rr(-7.2, -10.7, -4.0, -7.6, .5), -1, 2.2, 'dark', .02, 1)); P.append(n)
    P += [bevel(loft('grate', [[(x, y, z) for x, y in rect(-7.3, -10.4+i*.55, -3.9, -10.25+i*.55)] for z in (.75, 1.1)], 'steel'), .03, 1) for i in range(6)]; P += screws([(x, -9.05, z) for x, z in ((-8.3, 5.2), (8.4, 1.6), (8.4, 7.9))], (0, -1, 0), .22); P += [bolt((s, -3.5, z), (1 if s > 0 else -1, 0, 0), .3, .12, 'steel', 'socket') for s in (-8.85, 9.05) for z in (2, 9)]
    return join('dryer', P)

def paper():
    """20 x 8 x 9 holder with two rolls"""
    P = [bevel(loft('back', [[(x, y, z) for x, z in rr(-9.8, 0, 9.8, 9, .6)] for y in (0, -.9)], 'frame'), .16, 2)]; rnd = random.Random(2); P += screws([(x, -.9, z) for x in (-9.1, 0, 9.1) for z in (.75, 8.25)], (0, -1, 0), .28)
    c = (-4.4, 4.5)
    for x0, x1, r in ((-7.7, -.85, 3.35), (.85, 7.7, 2.75)):
        n = 72; prof = [(x0, .8), (x0, r*.55), (x0+.02, r-.12), (x0+.12, r), (x1-.12, r), (x1-.02, r-.12), (x1, r*.55), (x1, .8)]   # a soft roll, not quite round
        P.append(loft('roll', [[(x, c[0]+math.cos(2*math.pi*i/n)*q*(1+.012*math.sin(3*2*math.pi*i/n)), c[1]-.25*(q/r)+math.sin(2*math.pi*i/n)*q) for i in range(n)] for x, q in prof], 'paint'))
        k = 14; s = [(c[0]-r-.02, c[1]-.3-j*(3.1 if x0 < 0 else 2.2)/k) for j in range(k+1)]; P.append(loft('sheet', [[(x, y-.05*math.sin(j*.7)-.04*math.sin(x*1.7+j*.5), z) for x in (x0+.15, (x0+x1)/2, x1-.15)]+[(x, y+.07-.05*math.sin(j*.7)-.04*math.sin(x*1.7+j*.5), z) for x in (x1-.15, (x0+x1)/2, x0+.15)] for j, (y, z) in enumerate(s)], 'paint'))
        P += [bevel(cyl('core', (x0-.1, *c), X, .85, x1-x0+.2, 24, 'dark'), .08, 1)]
    for x in (-8.6, 0, 8.6):   # arms: a cast bracket with a bearing
        P.append(bevel(plate('arm', [(-.8, 1.2), (-3.4, 2.9), (-5.6, 3.3), (-6.1, 4.5), (-5.6, 5.7), (-3.4, 6.2), (-.8, 7.8)], x-.38, x+.38, 'frame'), .16, 2, 24)); P += [disc((x+s*.36, *c), (s, 0, 0), 1.05, .2, 'steel', .07) for s in (-1, 1)]
    P.append(bevel(loft('hood', [[(x, c[0]+math.cos(a)*q, c[1]+math.sin(a)*q) for a, q in [(math.radians(d), 4.15) for d in range(20, 141, 8)]+[(math.radians(d), 3.95) for d in range(140, 19, -8)]] for x in (-8.3, 8.3)], 'steel'), .05, 1, 40)); return join('paper', P)

def clamp():
    """8 x 8 x 3 cast bracket that holds pipes off the wall"""
    P = [bevel(loft('base', [[(x, y, z) for x, z in rr(-4.1, 0, 4.1, 3, .5)] for y in (.1, -.55)], 'frame'), .14, 2)]
    P.append(bevel(loft('arm', [[(x, y, z) for x, y in ((-2.6, -.4), (2.6, -.4), (1.5, -1.9), (1.5, -7.2), (1.0, -7.9), (-1.0, -7.9), (-1.5, -7.2), (-1.5, -1.9))] for z in (.35, 2.65)], 'paint'), .2, 3, 25)); P += [bolt((s*3.4, -.55, 1.5), (0, -1, 0), .5, .35) for s in (-1, 1)]
    P += [bevel(loft('rib', [[(x, y, z) for x, y in ((-3.3, -.5), (3.3, -.5), (.4, -3.2), (-.4, -3.2))] for z in (1.3, 1.7)], 'paint'), .08, 1)]; P += [bevel(cyl('pin', (-1.75, y, 1.5), X, .42, 3.5, 20, 'steel'), .08, 1) for y in (-4.4, -6.5)]+[bevel(cyl('nut', (s*1.5-(.35 if s < 0 else 0), y, 1.5), X, .75, .35, 6, 'steel'), .06, 1) for s in (-1, 1) for y in (-4.4, -6.5)]
    return join('clamp', P)

def bin():
    """22 x 21 x 24 bin with a bag turned over the edge and crumpled paper on top"""
    from mathutils import noise as N
    P = []; n = 96; flute = lambda r, z, k=.12: [((r+k*math.cos(24*2*math.pi*i/n))*math.cos(2*math.pi*i/n), (r+k*math.cos(24*2*math.pi*i/n))*math.sin(2*math.pi*i/n), z) for i in range(n)]
    P.append(loft('can', [flute(*a) for a in ((6.6, 0, 0), (6.9, .25, 0), (6.95, 1.6, 0), (6.8, 1.9, .16), (7.9, 14.5, .18), (8.1, 15, 0), (8.35, 20.5, 0), (8.0, 20.5, 0), (7.6, 12, 0))], 'paint')); P.append(disc((0, 0, .1), Z, 6.7, .5, 'frame', .1, 48))
    def wall(r, z, k, amp):   # folds of the bag: ridges that run down, plus creases
        out = []
        for i in range(168):
            a = 2*math.pi*i/168; c, s = math.cos(a), math.sin(a); f = N.fractal(Vector((c*3.1, s*3.1, z*.07)), 1., 2., 3)+.8*abs(N.noise(Vector((c*7, s*7, z*.16)))); q = r+amp*f; zz = z+k*N.noise(Vector((c*1.7+5, s*1.7, .3))); out.append((q*c, q*s, zz))
        return out
    P.append(loft('bag', [wall(*a) for a in ((8.3, 16.2, 1.9, .2), (9.1, 14.4, 1.9, .9), (9.5, 14.6, 1.9, 1.1), (9.5, 16.5, 1.4, 1.1), (9.3, 18.6, .9, .9), (9.0, 20.6, .7, .6), (8.8, 21.8, .7, .45), (8.4, 22.3, .7, .4), (7.9, 21.9, .7, .4), (7.6, 20.4, .5, .5), (7.3, 18, .2, .5), (6.6, 15, 0, .3))], 'rubber', False))
    rnd = random.Random(11)
    for k in range(17):   # balls of paper: a sphere with sharp creases
        a, d = rnd.random()*6.28, 5.6*rnd.random()**.6; r = rnd.uniform(1.5, 2.5); bm = bmesh.new(); bmesh.ops.create_icosphere(bm, subdivisions=4, radius=1); off = Vector((rnd.random()*50, k*3.7, 1)); o = Vector((d*math.cos(a), d*math.sin(a), rnd.uniform(16.5, 18)+2.4*(1-d/5.6)))
        for v in bm.verts: q = v.co*1.7+off; f = sum(abs(N.noise(q*2**j))/1.8**j for j in range(4)); v.co = o+v.co*r*(1.18-.62*f)
        P.append(obj('ball', bm, 'lamp'))
    c = loft('cup', [oval(-2.2, 2.6, r, r, z, 2, 32) for r, z in ((1.1, 19), (1.5, 22.6), (1.62, 22.7), (1.62, 22.9), (1.42, 22.9), (1.05, 19.6))], 'accent'); P.append(moved([c], Matrix.Translation((-2.2, 2.6, 20)) @ Matrix.Rotation(.5, 4, 'Y') @ Matrix.Translation((2.2, -2.6, -20)))[0]); return join('bin', P)

def mop():
    """71 high: cotton strands on a clamp, painted handle"""
    rnd = random.Random(8); P = [cyl('stick', (.4, .7, 11.5), Z, .72, 58, 24, 'accent'), bevel(cyl('cap', (.4, .7, 69.3), Z, .8, 2.0, 24, 'rubber'), .3, 3), bevel(cyl('sock', (.4, .7, 10.2), Z, 1.05, 3.6, 24, 'steel', .85), .12, 2), disc((.4, .7, 9.3), Z, 1.5, 1.3, 'frame', .3), bevel(cyl('pin', (-.8, .7, 12.4), X, .25, 2.4, 12, 'steel'), .05, 1)]
    P += [bevel(cyl('band', (.4, .7, 66+i*.8), Z, .78, .4, 24, 'steel'), .08, 1) for i in range(2)]
    for k in range(104):
        a = k*2.39996; q = ((k+.5)/104)**.5; R = 1.6+4.3*q; c, s = math.cos(a), math.sin(a); f = rnd.uniform(.8, 1.1); w = lambda m: rnd.uniform(-m, m); r = rnd.uniform(.27, .36)
        P.append(tube('strand', [(.4+c*q*1.0, .7+s*q*1.0, 9.9), (.4+c*(R*.55+.5)*f, .4+s*(R*.55+.5)*f, 7.4+w(.5)), (.35+c*R*.85*f+w(.3), 0+s*R*.92*f+w(.3), 3.8+w(.7)), (.35+c*R*f*.95+w(.6), -.6+s*R*f+w(.6), .45+(1-q)*.9), (.35+c*R*f*(.6+.25*rnd.random())+w(.9), -.6+s*R*f*.8+w(.9), .32)], r, 'paint', .8, 6))
    return join('mop', P)

def bucket():
    """20 x 30 x 39 mop bucket on castors with a wringer on top"""
    P = []; cx = 1.6; T = lambda w, d, z, c=2.6: [(cx+x, y, z) for x, y in rect(-w, -d, w, d, c)]
    b = loft('tub', [T(*a) for a in ((7.2, 8.0, 3.0), (7.5, 8.3, 3.4), (8.5, 9.4, 14.2), (9.1, 10.0, 14.4), (9.2, 10.1, 15.6), (8.1, 9.0, 15.6), (7.1, 7.9, 4.2))], 'paint'); P.append(bevel(b, .22, 3, 20))
    for sx in (-1, 1):
        for sy in (-1, 1):   # corner fins that carry the castors
            x, y = cx+sx*7.7, sy*8.0; q = [(0, 0), (sx*1.1, 0), (sx*1.1, sy*.6), (sx*.5, sy*1.5), (0, sy*1.5)]; P.append(bevel(loft('fin', [[(x+a*k-sx*.4, y+b*k-sy*.4, z) for a, b in q] for z, k in ((2.7, 1.5), (4.2, 1.5), (14.3, .9))], 'paint'), .14, 2, 24))
            P += [disc((x, y, 2.45), Z, 1.25, .4, 'steel', .1), bevel(cyl('stem', (x, y, 1.9), Z, .45, .8, 14, 'steel'), .05, 1)]; w = (x, y+.35, 1.35)
            P += [bevel(cyl('wheel', (w[0]-.42, w[1], w[2]), X, 1.33, .84, 32, 'rubber'), .22, 3), disc((w[0]-.5, w[1], w[2]), X, .65, 1.0, 'steel', .08)]+[bevel(plate('fork', [(w[1]-.45, w[2]-.4), (w[1]+.45, w[2]-.4), (w[1]+.9, 2.55), (w[1]-1.0, 2.55)], w[0]+s*.68-.09, w[0]+s*.68+.09, 'steel'), .05, 1) for s in (-1, 1)]
    P += [tube('wire', [(cx+s*9.0, -2, 14.9), (cx+s*9.8, 0, 14.6), (cx+s*9.0, 2, 14.9)], .22, 'steel', .4, 10) for s in (-1, 1)]
    # wringer: slotted basket, presser plate, hangers over the edge of the tub
    x0, x1 = -3.6, 6.9; W = lambda e, y0, y1, z: [(x0+e, y0, z), (x1-e, y0, z), (x1-e, y1, z), (x0+e, y1, z)]; k = loft('basket', [W(.7, 3.2, 9.6, 11.4), W(0, -3.2, 10.9, 25.2), W(-.45, -3.7, 11.3, 25.3), W(-.45, -3.7, 11.3, 25.9), W(.5, -2.7, 10.4, 25.9), W(1.2, 3.6, 9.1, 12.2)], 'paint')
    bevel(k, .16, 3, 24); cut(k, *[hole(rr(-2.3+i*1.75, z, -1.1+i*1.75, z+.55, .25, 3), -8, 6) for i in range(5) for z in (14.5, 16.4, 18.3, 20.2, 22.1)]); P.append(k)
    P += [bevel(loft('press', [[(x, y+d, z) for x, y, z in ((-2.6, 9.0, 13.6), (5.9, 9.0, 13.6), (5.9, 9.8, 24.6), (-2.6, 9.8, 24.6))] for d in (-.5, 0)], 'steel'), .12, 2)]+[bevel(cyl('roll', (-2.4, 5.4+i*1.0, 13.6+.6*(i % 2)), X, .55, 8.1, 16, 'frame'), .06, 1) for i in range(3)]
    for x in (x0-.7, x1+.1): P += [bevel(plate('hang', [(7.6, 9.6), (10.0, 9.6), (13.2, 17.4), (13.2, 20.6), (10.4, 24.6), (-.4, 17.8), (-.9, 15.7), (7.6, 15.7)], x, x+.6, 'paint'), .14, 2)]+[bolt((x+(.6 if x > 0 else 0), y, z), (1 if x > 0 else -1, 0, 0), .5, .25) for y, z in ((9, 11), (11.6, 18.4))]
    P += [bevel(cyl('axle', (-4.6, 9.1, 21.4), X, .7, 14.4, 20, 'steel'), .1, 2), disc((8.2, 9.1, 21.4), X, 1.3, 1.2, 'frame', .2)]; d = Vector((0, 9.6, 16.8)).normalized(); P += [bevel(cyl('lever', Vector((8.8, 9.1, 21.4))-d*.8, d, .55, 15.6, 16, 'steel'), .08, 1), bevel(cyl('grip', Vector((8.8, 9.1, 21.4))+d*13.4, d, .85, 5.7, 24, 'rubber'), .25, 3)]+[bevel(cyl('ring', Vector((8.8, 9.1, 21.4))+d*(14.2+i*.7), d, .92, .3, 24, 'rubber'), .08, 1) for i in range(6)]
    P.append(loft('water', [T(7.6, 8.5, z) for z in (8.6, 9)], 'lamp')); return join('bucket', P)
