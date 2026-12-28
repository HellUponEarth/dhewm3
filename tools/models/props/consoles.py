# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Control consoles that stand in rows along the walls of the command rooms, and the computer cart. They face -y.
A console is one outline drawn at several rays (its two ends, and every bend between them); the controls are small modules laid on its flat faces."""
import random
from kit import *
from office import rr, slab, frame_at, key, X, Y, Z
from vending import front_slab, hole
from washroom import tube, disc

GUI = 'textures/common/entitygui'
UV = ((0, 0), (1, 0), (1, 1), (0, 1))
SCREENS = {1: [(GUI, (-27.6, 4.8, 38.1), (-2.5, 4.8, 38.1), (-2.5, 12.6, 53.5), (-27.6, 12.6, 53.5), UV), (GUI+'2', (8.9, 10.1, 48.4), (23.1, 10.1, 48.4), (23.1, 13.0, 54.5), (8.9, 13.0, 54.5), UV), (GUI+'3', (8.9, 6.2, 40.5), (23.1, 6.2, 40.5), (23.1, 9.1, 46.4), (8.9, 9.1, 46.4), UV)],
    4: [(GUI, (-9.6, 34.7, 39.6), (9.2, 24.2, 39.8), (12.8, 30.4, 54.1), (-6.1, 41.0, 54.0), UV), (GUI+'2', (-56.4, 48.6, 47.7), (-49.1, 47.4, 47.7), (-48.5, 50.5, 53.9), (-55.9, 51.8, 53.9), UV), (GUI+'3', (39.8, -23.5, 38.7), (43.9, -55.9, 38.7), (51.2, -55.6, 54.6), (47.1, -23.2, 54.6), UV)],
    'cart': [(GUI, (-17.2, -3.0, 43.95), (-8.3, -3.0, 43.95), (-8.3, 2.1, 48.55), (-17.2, 2.1, 48.55), UV), (GUI+'2', (8.5, .5, 42.5), (16.5, .5, 42.5), (16.5, 5.0, 46.5), (8.5, 5.0, 46.5), UV)]}
def screens1(): yield from SCREENS[1]
def screens4(): yield from SCREENS[4]
def screens_cart(): yield from SCREENS['cart']

# modules: drawn round (0, 0) on a face whose normal is +z
def base(w, h, mat='frame', t=.45, r=.5): return slab('base', rr(-w/2, -h/2, w/2, h/2, r, 3), -.3, t, mat, .12, 2)
def corners(w, h, t=.45, r=.24): return [bolt((sx*(w/2-.6), sy*(h/2-.6), t), Z, r, .12, 'steel', 'socket') for sx in (-1, 1) for sy in (-1, 1)]
def keys(w, h, nx, ny, seed=1, lit=.12):
    rnd = random.Random(seed); P = [base(w, h, 'dark')]; a, b = (w-.9)/nx, (h-.9)/ny
    for i in range(nx):
        for j in range(ny): q = rnd.random(); P.append(key(-w/2+.45+a*(i+.5), -h/2+.45+b*(j+.5), a*.8, b*.78, .43, .32, 'lamp' if q < lit else 'accent' if q < lit*1.4 else 'frame'))
    return P
def faders(w, h, n):
    P = [base(w, h)]; rnd = random.Random(n); a = (w-1)/n
    for i in range(n):
        x = -w/2+.5+a*(i+.5); P.append(slab('slot', rect(x-.13, -h/2+.8, x+.13, h/2-.8), .42, .5, 'rubber', .02, 1)); y = rnd.uniform(-.28, .28)*h; P.append(loft('cap', [rr3(x, y, a*.34, .55, .5), rr3(x, y, a*.34, .55, .85), rr3(x, y, a*.24, .22, 1.0), ], 'accent' if i % 4 == 3 else 'dark'))
        P += [slab('tick', rect(x-a*.36, -h/2+.9+k*(h-1.8)/6-.03, x-a*.2, -h/2+.9+k*(h-1.8)/6+.03), .42, .47, 'steel', .01, 1) for k in range(7)]
    return P+corners(w, h)
def rr3(x, y, a, b, z): return [(u, v, z) for u, v in rr(x-a, y-b, x+a, y+b, .1, 2)]
def knobs(w, h, nx, ny):
    P = [base(w, h)]; rnd = random.Random(nx*7+ny); a, b = (w-1)/nx, (h-1)/ny; r = min(a, b)*.33
    for i in range(nx):
        for j in range(ny):
            x, y, t = -w/2+.5+a*(i+.5), -h/2+.5+b*(j+.5), rnd.uniform(-.5, 3.6); P += [cyl('skirt', (x, y, .42), Z, r*1.25, .12, 28, 'steel'), bevel(loft('knob', [[(x+(r*k+.05*math.cos(12*q))*math.cos(q), y+(r*k+.05*math.cos(12*q))*math.sin(q), z) for q in [2*math.pi*m/36 for m in range(36)]] for z, k in ((.5, 1), (1.15, .9))], 'dark'), .08, 2)]
            P.append(moved([loft('mark', [[(u, v, z) for u, v in rect(r*.25, -.06, r*.82, .06)] for z in (1.1, 1.2)], 'accent')], Matrix.Translation((x, y, 0)) @ Matrix.Rotation(t, 4, 'Z'))[0])
    return P+corners(w, h)
def toggles(w, h, n):
    P = [base(w, h)]; rnd = random.Random(n+3)
    for i in range(n):
        x = -w/2+w*(i+.5)/n; up = rnd.random() < .6; P += [bevel(cyl('ring', (x, -.15, .42), Z, .42, .3, 6, 'steel'), .05, 1), cyl('stick', (x, -.15, .6), (0, .55 if up else -.55, .8), .13, 1.0, 12, 'steel', .2), slab('led', rect(x-.28, h/2-.75, x+.28, h/2-.45), .42, .56, 'lamp' if up else 'dark', .04, 1)]
    return P
def readout(w, h, seed=1, rows=6):
    """small dark display with lit bars"""
    P = bezel(w, h, .55, .7); rnd = random.Random(seed); P.append(slab('glass', rect(-w/2+.4, -h/2+.4, w/2-.4, h/2-.4), -.3, .12, 'rubber', .02, 1)); b = (h-1.4)/rows
    for j in range(rows):
        x = -w/2+.8
        while x < w/2-1.0:
            q = min(rnd.uniform(.3, 1.7), w/2-.8-x)
            if rnd.random() < .72 and q > .15: P.append(loft('bar', [[(u, v, z) for u, v in rect(x, -h/2+.7+b*(j+.25), x+q, -h/2+.7+b*(j+.7))] for z in (.1, .17)], 'lamp'))
            x += q+.22
    return P
def bezel(w, h, f=.9, t=.8, mat='frame'):
    """frame round a w x h picture that lies at z = 0"""
    o = slab('bezel', rr(-w/2-f, -h/2-f, w/2+f, h/2+f, f*.7, 4), -.4, t, mat, min(.2, f*.3), 3); return [cut(o, loft('c', [[(x*k, y*k, z) for x, y in rect(-w/2, -h/2, w/2, h/2)] for z, k in ((-2, 1), (.1, 1), (t+.4, 1+.5/w))], 'dark'))]
def grille(w, h, n):
    o = base(w, h, 'frame', .5); b = (h-1)/n; cut(o, slab('c', rect(-w/2+.5, -h/2+.5, w/2-.5, h/2-.5), -.05, 2, 'dark', .02, 1))
    return [o]+[bevel(plate('blade', [(-h/2+.5+b*i, -.02), (-h/2+.5+b*(i+.35), .45), (-h/2+.5+b*(i+.55), .45), (-h/2+.5+b*(i+.25), -.02)], -w/2+.45, w/2-.45, 'dark'), .03, 1) for i in range(n)]
def gauge(r):
    P = [bevel(cyl('ring', (0, 0, -.2), Z, r, .9, 40, 'steel'), .16, 3)]; cut(P[0], cyl('c', (0, 0, .25), Z, r*.82, 2, 40, 'dark')); P += [cyl('dial', (0, 0, .1), Z, r*.84, .2, 40, 'lamp'), cyl('hub', (0, 0, .3), Z, r*.12, .2, 16, 'rubber')]
    P += [moved([loft('t', [[(x, y, z) for x, y in rect(r*.62, -.05, r*.78, .05)] for z in (.28, .34)], 'rubber')], Matrix.Rotation(a*.42-.6, 4, 'Z'))[0] for a in range(11)]; P.append(moved([loft('n', [[(x, y, z) for x, y in ((-r*.15, -.09), (r*.66, -.02), (r*.66, .02), (-r*.15, .09))] for z in (.42, .47)], 'accent')], Matrix.Rotation(1.9, 4, 'Z'))[0]); return P
def grip(w): return [tube_grip(w)]+[bevel(cyl('foot', (s*w/2, 0, -.1), Z, .6, .4, 20, 'steel'), .08, 1) for s in (-1, 1)]
def tube_grip(w): return hose('grip', [(-w/2, 0, 0), (-w/2, 0, .9), (-w/2+.7, 0, 1.6), (0, 0, 1.6), (w/2-.7, 0, 1.6), (w/2, 0, .9), (w/2, 0, 0)], .28, 'steel', 10, 5)
def hatch(w, h):   # cover plate with a rim, screws and a recessed latch
    o = base(w, h, 'paint', .4, 1.0); i = slab('in', rr(-w/2+1.1, -h/2+1.1, w/2-1.1, h/2-1.1, .7, 3), .2, .75, 'frame', .15, 2); cut(i, slab('c', rr(-1.1, -.5, 1.1, .5, .4, 3), .45, 2, 'dark', .02, 1)); return [o, i, slab('latch', rr(-.8, -.22, .8, .22, .15, 2), .4, .8, 'steel', .06, 1)]+corners(w, h, .4, .28)

PROFILE = [28, 32, 32, 36, 56, 56, 0, 0, 28]   # heights of: under the shelf's edge, shelf's edge, knee, foot of the screens, top front, top back, floor back, floor front, under the shelf
def ring(ray, off=0):
    s, k, a, t, b = [Vector(p) for p in ray]; q = [s, s, k, a, t, b, b, k, k]
    return [(p.x, p.y, z+(off if 0 < i < 5 else 0)) for i, (p, z) in enumerate(zip(q, PROFILE))]
def face(r0, r1, part):
    """frame of one flat face between two rays: its lower edge's middle, width there, height"""
    i, z0, z1 = {'desk': (0, 32, 32), 'low': (1, 32, 36), 'main': (2, 36, 56), 'kick': (1, 0, 28), 'back': (4, 0, 56)}[part]; j = i if part in ('kick', 'back') else i+1
    a0, a1, b0, b1 = [Vector((*p, z)) for p, z in ((r0[i], z0), (r1[i], z0), (r0[j], z1), (r1[j], z1))]
    if part == 'back': a0, a1, b0, b1 = a1, a0, b1, b0
    x = (a1-a0).normalized(); m = (a0+a1)/2; u = (b0+b1)/2-m; h = (u-x*u.dot(x)); return m, x, h, (a1-a0).length
def lay(f, u, v, parts, turn=0):
    """puts a module on a face at u (across, from the middle) and v (up)"""
    m, x, h, _ = f; y = h.normalized(); return moved(parts, frame_at(m+x*u+y*v, x, y) @ Matrix.Rotation(turn, 4, 'Z'))
def over(q, parts):
    a, b, c, d = [Vector(p) for p in q[1:5]]; return moved(parts, frame_at((a+b+c+d)/4, b-a, d-a))
def size(q): a, b, _, d = [Vector(p) for p in q[1:5]]; return (b-a).length, (d-a).length
def display(q, f=1.1): return over(q, bezel(*size(q), f, .75))

def shell(rays, walls=None):
    """the body with its edge trims, end cheeks, and what covers the knee wall and the back (walls: rays for these, where the shelf has more bends than they do)"""
    P = [bevel(loft('shell', [ring(r) for r in rays], 'paint'), .3, 2, 14)]; n = len(rays)
    P.append(sweep([r[0] for r in rays], [(-.25, 28.3), (.55, 28.6), (.8, 30), (.55, 31.6), (-.25, 32.0)], rays, 0, 'rubber'))
    P.append(sweep([r[3] for r in rays], [(-.3, 55.0), (.35, 55.2), (.35, 56.1), (0, 56.45), (-1.2, 56.45), (-1.2, 55.8)], rays, 3, 'steel'))
    for r, s in ((rays[0], 1), (rays[-1], -1)):   # end cheeks, a little proud
        d = (Vector(rays[1][4])-Vector(rays[0][4]) if s > 0 else Vector(rays[-2][4])-Vector(rays[-1][4])).normalized()*1.1; g = ring(r, .42); g[1] = (*g[1][:2], 32.42); q = [(p[0]+d.x, p[1]+d.y, p[2]) for p in g]; P.append(bevel(loft('cheek', [g, q], 'frame'), .16, 2, 20))
        m, y = Vector((*r[1], 0)), (Vector(r[4])-Vector(r[1])).normalized(); f = lambda u, v, o: moved(o, frame_at(m+Vector((y.x, y.y, 0))*u+Vector((0, 0, v)), (-y.x*s, -y.y*s, 0), Z)); L = (Vector(r[4])-Vector(r[1])).length
        P += f(L*.5, 17, [slab('press', rr(-L*.36, -9, L*.36, 9, 1.4), -.3, .12, 'paint', .08, 1), slab('bar', rr(-1, -3.4, 1, 3.4, .4), 0, .2, 'dark', .06, 1)])
    walls = walls or rays
    for i in range(len(walls)-1):
        k = face(walls[i], walls[i+1], 'kick'); w = k[3]
        if w > 12:
            c = max(1, round(w/21)); 
            for j in range(c): u = (j-(c-1)/2)*w/c; P += lay(k, u, 16.5, hatch(w/c-2.2, 14) if (i+j) % 2 == 0 else grille(w/c-2.2, 14, 11))
            P += lay(k, 0, 4.2, [slab('skirt', rect(-w/2+.4, -3.9, w/2-.4, 3.9), -.2, .5, 'dark', .15, 2)])
        if (Vector(walls[i][4])-Vector(walls[i+1][4])).length > 12:
            k = face(walls[i], walls[i+1], 'back'); w = k[3]; P += lay(k, 0, 48, [slab('p', rr(-w/2+1.4, -5.6, w/2-1.4, 5.6, .9), -.2, .4, 'paint', .15, 2)]); c = max(2, round(w/20))
            for j in range(c): P += lay(k, (j-(c-1)/2)*w/c, 26, hatch(w/c-2, 26) if j % 2 else grille(w/c-2, 26, 17))
            P += lay(k, 0, 6, [slab('s', rect(-w/2+.4, -5.6, w/2-.4, 4.6), -.2, .6, 'dark', .15, 2)])
    return P
def sweep(line, prof, rays, k, mat):
    """profile (outwards, z) drawn along the front line of the rays"""
    out = []
    for i, p in enumerate(line):
        d = (Vector(rays[i][k])-Vector(rays[i][k+1 if k < 4 else k-1])).normalized(); a = (Vector(line[min(i+1, len(line)-1)])-Vector(line[max(i-1, 0)])).normalized(); nn = Vector((a.y, -a.x)); nn = nn if nn.dot(d) > 0 else -nn; out.append([(p[0]+nn.x*o, p[1]+nn.y*o, z) for o, z in prof])
    return bevel(loft('trim', out, mat), .1, 2, 25)

def straight(edge=((-32, -24), (32, -24))): return [[(x, y), (x, -4), (x, 4), (x, 14), (x, 24)] for x, y in edge]
CUTOUT = ((-32, -24), (-28, -24), (-16, -12), (16, -12), (28, -24), (32, -24))

def console1():
    """64 x 48 x 56: one large and two small screens"""
    R = straight(); d, l, m = [face(*R, p) for p in ('desk', 'low', 'main')]; P = shell(R); S = SCREENS[1]; P += display(S[0], 1.3)+display(S[1], .9)+display(S[2], .9)
    P += lay(m, 3.4, 11, faders(6.0, 16, 4))+lay(m, 27.6, 11, toggles(4.4, 5, 2))+lay(m, 27.6, 4.4, knobs(4.4, 5, 1, 1))+lay(m, 27.6, 17.6, grille(4.4, 5.4, 6))
    P += lay(l, -20, 4.4, toggles(18, 5.6, 9))+lay(l, -4, 4.4, readout(9.6, 4.2, 5, 4))+lay(l, 8, 4.4, toggles(9, 5.6, 4))+lay(l, 21.5, 4.4, readout(14.5, 4.2, 8, 4))
    P += lay(d, -19, 11.6, keys(20, 10, 11, 5, 3))+lay(d, -2.4, 11.6, knobs(9.6, 10, 2, 2))+lay(d, 11, 11.6, keys(14, 10, 7, 5, 6, .2))+lay(d, 24.6, 11.6, faders(10, 10, 5))
    P += lay(d, 0, 3.0, [slab('rest', rr(-30, -1.9, 30, 1.9, .8), -.2, .55, 'dark', .3, 3)]); return join('console1', P)

def console2():
    """64 x 48 x 56: closed upper panel and a wide desk"""
    R = straight(); d, l, m = [face(*R, p) for p in ('desk', 'low', 'main')]; P = shell(R); big = slab('panel', rr(-29.6, -9.4, 29.6, 9.4, 2.2), -.3, .55, 'frame', .2, 3); cut(big, *[slab('c', rr(x-1.0, -5.2, x+1.0, 5.2, .5), .1, 2, 'dark', .02, 1) for x in (-24.5, -20.5, 20.5, 24.5)]); P += lay(m, 0, 11.2, [big]+corners(59.2, 18.8, .5, .4)+[slab('b', rr(-15, 4.2, 15, 7.4, .5), .4, .75, 'dark', .1, 2)]+[loft('bar', [[(x+a, b, z) for a, b in rect(-.8, 5.0, .8, 6.6)] for z in (.7, .85)], 'lamp') for x in range(-12, 13, 4)])
    P += lay(m, 0, 8.4, grille(24, 7.4, 8))+[g for x in (-24.5, 24.5) for g in lay(m, x, 11.2, [slab('h', rr(-.45, -4, .45, 4, .3), 0, .5, 'steel', .1, 2)])]
    P += lay(l, -11, 4.4, readout(12, 4.4, 2, 4))+lay(l, 9.5, 4.4, bezel(15.5, 4.4, .6, .7)+[slab('g', rect(-7.7, -2.2, 7.7, 2.2), -.2, .15, 'lamp', .02, 1)])+lay(l, -25, 4.4, toggles(12, 5.6, 6))+lay(l, 25.4, 4.4, toggles(12, 5.6, 6))
    P += lay(d, -13, 14.2, keys(16, 6.6, 9, 4, 9))+lay(d, 9, 14.2, keys(22, 6.6, 12, 4, 10, .06))+lay(d, -26, 14.2, knobs(8, 6.6, 2, 2))+lay(d, 26.2, 14.2, [q for x in (-1.9, 1.9) for q in moved(gauge(1.7), Matrix.Translation((x, 0, 0)))]+[base(8.4, 6.6)])
    P += lay(d, 0, 5.2, [slab('top', rr(-30.2, -4.4, 30.2, 4.4, 1.0), -.2, .3, 'frame', .12, 2)])+corners_on(d, 60.4, 8.8, 5.2); return join('console2', P)
def corners_on(f, w, h, v): return lay(f, 0, v, corners(w, h, .3, .3))

def console5():
    """64 x 48 x 56: desk cut out for the operator"""
    R = straight(CUTOUT); W = straight(((-32, -12), (32, -12))); d, l, m = [face(*W, p) for p in ('desk', 'low', 'main')]; P = shell(R, W)
    big = slab('panel', rr(-20.5, -8.8, 20.5, 8.8, 2.2), -.3, .5, 'frame', .2, 3); P += lay(m, 0, 11.2, [big]+corners(41, 17.6, .5, .36)+[slab('rib', rr(-16+i*2.4, -5.6, -14.8+i*2.4, 5.6, .5, 3), .4, .75, 'dark', .1, 2) for i in range(4)]+[slab('rib', rr(6.4+i*2.4, -5.6, 7.6+i*2.4, 5.6, .5, 3), .4, .75, 'dark', .1, 2) for i in range(4)])
    P += lay(m, 0, 11.2, [o for o in moved(readout(9, 8, 14, 7), Matrix.Translation((0, 1.4, .5)))]+[o for o in moved(toggles(9, 3, 5), Matrix.Translation((0, -5.6, .3)))])
    for s in (-1, 1): P += lay(m, s*26.4, 16.2, moved(gauge(3.0), Matrix.Translation((0, 0, .4)))+[base(8.6, 8.4)])+lay(m, s*26.4, 6.4, faders(8.6, 9.6, 4))
    P += lay(l, -20, 4.4, toggles(17, 5.6, 8))+lay(l, 0, 4.4, readout(18, 4.2, 21, 4))+lay(l, 20, 4.4, toggles(17, 5.6, 8)); P += lay(d, 0, 4.2, keys(27, 6.4, 15, 4, 12))
    for s in (-1, 1): P += lay(d, s*23.6, 3.9, keys(14.4, 6.2, 7, 4, 15+s, .25))+lay(d, s*28.4, -5.6, knobs(5.6, 10, 1, 2) if s > 0 else faders(5.6, 10, 3))
    return join('console5', P)

RAYS4 = [[(-64, 16), (-64, 36), (-64, 44), (-64, 54), (-64, 64)], [(-28, 13), (-20, 30), (-17, 37), (-12, 47), (-8, 56)], [(-2, -2), (12, 12), (18, 18), (25, 25), (32, 32)], [(11, -29), (30, -20), (38, -16), (47, -12), (56, -8)], [(16, -64), (36, -64), (44, -64), (54, -64), (64, -64)]]
def console4():
    """128 x 128 corner console with three screens"""
    P = shell(RAYS4); F = lambda i, p: face(RAYS4[i], RAYS4[i+1], p)
    for q, f in zip(SCREENS[4], (1.2, .8, 1.2)): P += display(q, f)
    P += lay(F(0, 'main'), -4, 14.6, readout(12, 7.4, 31, 6))+lay(F(0, 'main'), 13, 14.6, readout(12, 7.4, 32, 6))+lay(F(0, 'main'), -2, 5.0, toggles(38, 5, 16))+lay(F(2, 'main'), -8.5, 11, faders(9, 16, 4))+lay(F(2, 'main'), 8.5, 11, grille(9, 16, 14))+lay(F(2, 'main'), 0, 15, [base(6, 7)]+moved(gauge(2.6), Matrix.Translation((0, 0, .4))))+lay(F(2, 'main'), 0, 5.6, knobs(6, 8, 1, 2))
    for i, w in enumerate((40, 32, 32, 38)): P += lay(F(i, 'low'), 0, 4.2, toggles(w*.45, 5, max(3, round(w*.2))) if i % 2 else readout(w*.5, 4, 40+i, 4)); P += [q for s in (-1, 1) for q in lay(F(i, 'low'), s*w*.37, 4.2, toggles(w*.2, 5, 3))]
    P += lay(F(0, 'desk'), -10, 10, keys(17, 9, 9, 5, 21))+lay(F(0, 'desk'), 8, 10, knobs(12, 9, 3, 2))+lay(F(1, 'desk'), 0, 12, keys(24, 9, 13, 5, 22))+lay(F(2, 'desk'), 0, 12, faders(16, 9, 8))+lay(F(3, 'desk'), -6, 11, keys(16, 9, 9, 5, 23))+lay(F(3, 'desk'), 9.5, 11, keys(11, 9, 5, 4, 24, .3)); return join('console4', P)

def castor(x, y, top, r=1.9):
    a = [bevel(cyl('wheel', (x-.55, y+.5, r-.02), X, r, 1.1, 32, 'rubber'), .3, 3), bevel(cyl('hub', (x-.65, y+.5, r-.02), X, r*.5, 1.3, 20, 'steel'), .08, 1), bevel(cyl('stem', (x, y, 2*r+.1), Z, .7, max(.3, top-2*r), 18, 'steel'), .08, 1), bevel(cyl('ring', (x, y, 2*r), Z, 1.35, .45, 28, 'steel'), .1, 2)]
    return a+[bevel(plate('fork', [(y, r-.6), (y+1.0, r-.6), (y+1.4, 2*r+.2), (y-1.2, 2*r+.2)], x+s*.95-.13, x+s*.95+.13, 'steel'), .06, 1) for s in (-1, 1)]
def cart():
    """40 x 21 x 57 computer on wheels: sloping panel with two screens, handle on top. Its floor is at z = -3.5"""
    P = []; side = [(-10.4, 0), (9.6, 0), (9.6, 49.6), (6.6, 51.4), (4.6, 51.4), (-10.4, 38.2)]
    for x0, x1 in ((-20.2, -18.6), (18.4, 20.0)): P.append(bevel(plate('cheek', side, x0, x1, 'paint'), .35, 3, 24))
    inn = [(-9.6, .5), (8.9, .5), (8.9, 49.0), (6.4, 50.7), (4.8, 50.7), (-9.6, 38.0)]; b = plate('body', inn, -18.8, 5.6, 'paint'); q = plate('column', [(y-(.5 if y < 0 else 0), z) for y, z in inn], 6.3, 18.6, 'frame'); P += [bevel(b, .3, 2, 24), bevel(q, .3, 2, 24), plate('gap', [(-8.6, 1), (8.6, 1), (8.6, 48.6), (4.8, 49.6), (-8.6, 37.6)], 5.4, 6.5, 'dark')]
    S = SCREENS['cart']; P += display(S[0], .9); w, h = size(S[1]); cut(q, *over(S[1], [slab('c', rect(-w/2-.25, -h/2-.25, w/2+.25, h/2+.25), -.15, 12, 'dark', .02, 1)]))   # the second screen lies deep in a shaft
    # the slope as a face: from (y -9.6, z 38) to (4.8, 50.7)
    a, t = Vector((0, -9.6, 38.0)), Vector((0, 14.4, 12.7)); f = (a, Vector((1, 0, 0)), t, 40)
    P += lay(f, -1.8, 13.7, readout(8.6, 7.6, 3, 7))+lay(f, -12.6, 4.6, keys(10.4, 6.6, 6, 4, 5))+lay(f, -1.6, 4.6, knobs(9, 6.6, 3, 2))+lay(f, 12.5, 4.7, toggles(10.2, 6, 4))+lay(f, 12.5, 13.56, bezel(w+.5, h+.5, .8, .7))
    k = (Vector((-6.6, -9.6, 0)), Vector((1, 0, 0)), Vector((0, 0, 38)), 24); P += lay(k, 0, 25, hatch(22, 20))+lay(k, 0, 8.6, grille(21, 9, 9))+[o for x in (-9.4, 9.4) for z in (16.8, 33.2) for o in lay(k, x, z, [slab('clip', rr(-.9, -.5, .9, .5, .2), .3, .95, 'steel', .1, 2)])]
    k = (Vector((12.5, -10.1, 0)), Vector((1, 0, 0)), Vector((0, 0, 38)), 12); P += lay(k, 0, 27.5, hatch(10.4, 16))+lay(k, 0, 15, [base(10.4, 7)]+moved(gauge(2.5), Matrix.Translation((0, 0, .4))))+lay(k, 0, 6, grille(10.4, 8, 8))
    k = (Vector((0, 8.9, 0)), Vector((-1, 0, 0)), Vector((0, 0, 49)), 37); P += lay(k, 0, 26, hatch(18, 44))+[o for s in (-1, 1) for o in lay(k, s*13.8, 14, grille(7.6, 20, 16))+lay(k, s*13.8, 37, hatch(7.6, 20))]
    for s, x in ((-1, -20.2), (1, 20.0)):
        k = (Vector((x, 0, 0)), Vector((0, s, 0)), Vector((0, 0, 40)), 20); P += lay(k, 0, 18, [slab('press', rr(-7, -11, 7, 11, 1.2), -.2, .18, 'paint', .1, 2)]+[bolt((u, v, .18), Z, .45, .25) for u in (-5.8, 5.8) for v in (-9.8, 9.8)]); P += lay(k, 0, 33, moved(grip(8), Matrix.Scale(.5, 4, Z)))
    P.append(tube('handle', [(-17, 6.8, 48), (-17, 6.8, 50.8), (-16.6, 6.8, 52.0), (-15.2, 6.8, 52.6), (-10, 6.8, 52.6), (10, 6.8, 52.6), (15.2, 6.8, 52.6), (16.6, 6.8, 52.0), (17, 6.8, 50.8), (17, 6.8, 48)], .7, 'steel', .5, 20)); P += [bevel(cyl('foot', (x, 6.6, 50), Z, 1.3, .9, 24, 'steel'), .12, 2) for x in (-17, 17)]
    P.append(slab('floor', rr(-19.6, -9.8, 19.4, 9.2, .8), -.5, .6, 'dark', .15, 2)); P += moved([o for x in (-17.6, 17.4) for y in (-7.6, 6.8) for o in castor(x, y, 3.3, 1.55)], Matrix.Translation((0, 0, -3.5))); return join('cart', P)
