# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Small things to pick up or knock over: first aid boxes, a specimen jar, a ring binder."""
import random
from kit import *
from office import rr, slab, frame_at, X, Y, Z
from washroom import disc, screws
from furniture import bent, sheet

def soft(q, r, n=4):
    """polygon with its corners rounded"""
    out = []
    for a, b, c in zip(q[-1:]+q[:-1], q, q[1:]+q[:1]):
        a, b, c = Vector(a), Vector(b), Vector(c); u, v = a-b, c-b; d = min(r, u.length*.45, v.length*.45); u, v = u.normalized()*d, v.normalized()*d; out += [tuple((b+u)*(1-t)**2+b*2*t*(1-t)+(b+v)*t*t) for t in [i/n for i in range(n+1)]]
    return out
def tier(name, rows, mat, e=.12, seg=2):
    """outline q, scaled about (0, cy), at several heights"""
    return bevel(loft(name, [[(x*k, cy+(y-cy)*k, z) for x, y in q] for q, k, cy, z in rows], mat), e, seg, 30)

TRI = soft([(6.3, -5.9), (6.3, -2.6), (2.3, 4.6), (-2.3, 4.6), (-6.3, -2.6), (-6.3, -5.9)], 1.6)
LID = soft([(6.2, -5.9), (6.2, -2.4), (4.1, 4.7), (-4.1, 4.7), (-6.2, -2.4), (-6.2, -5.9)], 1.5)
def medkit_large():
    """13 x 12 x 19 first aid container: three white shells between dark straps, red foot, lid with a carrying grip"""
    c = -1.0; P = [tier('core', [(TRI, .90, c, .3), (TRI, .93, c, 14.6)], 'dark', .1), tier('foot', [(TRI, .74, c, 0), (TRI, .80, c, .25), (TRI, .97, c, 1.5), (TRI, .97, c, 2.3)], 'accent', .12), tier('hoop', [(TRI, .985, c, 2.5), (TRI, 1.0, c, 2.8), (TRI, 1.0, c, 3.3), (TRI, .985, c, 3.6)], 'rubber', .05), tier('hoop2', [(TRI, .985, c, 12.4), (TRI, 1.0, c, 12.7), (TRI, 1.0, c, 13.3), (TRI, .985, c, 13.6)], 'rubber', .05)]
    sides = [((0, -5.9), (1, 0), 10.0), ((4.3, 1.0), (-.486, .874), 6.6), ((-4.3, 1.0), (-.486, -.874), 6.6)]
    for (x, y), d, w in sides:
        M = frame_at((x, y, 8.0), (*d, 0), Z); o = slab('shell', rect(-w/2, -4.1, w/2, 4.1, 1.1), -.75, .02, 'paint', .28, 3); cut(o, slab('c', rr(-1.5, -2.2, 1.5, 2.2, .6), -.35, 2, 'dark', .02, 1)); A = [o, slab('plate', rr(-1.3, -2.0, 1.3, 2.0, .5), -.5, -.14, 'frame', .08), slab('bar', rr(-.42, -1.4, .42, 1.4, .4), -.2, .1, 'dark', .1)]+screws([(a, b, -.15) for a in (-.95, .95) for b in (-1.65, 1.65)], Z, .13)
        P += moved(A, M)
    for x, y, a in ((5.5, -5.1, -45), (-5.5, -5.1, 225), (0, 4.75, 90)):   # straps with a foot and a head on every corner
        M = Matrix.Translation((x, y, 0)) @ Matrix.Rotation(math.radians(a), 4, 'Z'); P += moved([bevel(loft('strap', [[(u, v*w, z) for u, v in ((-.8, -1), (.12, -1), (.42, -.5), (.42, .5), (.12, 1), (-.8, 1))] for z, w in ((2.2, 1.3), (3.8, 1.3), (5.2, .5), (10.8, .5), (12.2, 1.3), (13.8, 1.3))], 'frame'), .1, 2, 25)], M)
    lid = lambda k, z: (LID, k, c, z); P += [tier('lid', [lid(1.0, 14.1), lid(1.04, 14.5), lid(1.02, 16.6), lid(.95, 17.3), lid(.80, 17.65)], 'paint', .12, 2), tier('gasket', [lid(.97, 13.7), lid(.97, 14.3)], 'rubber', .03, 1)]
    P += [bevel(loft('grip', [[(x*k, y0+(y-y0)*k, z) for x, y in soft([(2.3, -3.1), (2.3, 1.4), (1.1, 3.0), (-1.1, 3.0), (-2.3, 1.4), (-2.3, -3.1)], .7)] for z, k, y0 in ((17.4, 1.12, 0), (18.2, 1, 0), (18.55, .9, 0))], 'dark'), .1, 2)]; cut(P[-1], slab('c', rr(-1.35, -2.4, 1.35, 1.1, .7), 17.9, 20, 'dark', .02, 1)); P.append(bent('bail', [(-1.5, -.8, 18.2), (1.5, -.8, 18.2)], .33, .2, 'steel', 16))
    P += [slab('tray', rr(-3.3, 3.15, 3.3, 4.35, .2), 16.6, 17.15, 'rubber', .05, 1)]
    for x, w in ((0, 3.2), ): P += [bevel(loft('latch', [[(a, y, z) for a, y in ((-w/2, -6.6), (w/2, -6.6), (w/2, -5.6), (-w/2, -5.6))] for z in (13.2, 16.2)], 'frame'), .14, 2), bevel(loft('clip', [[(a, y, z) for a, y in ((-w*.32, -6.85), (w*.32, -6.85), (w*.32, -6.4), (-w*.32, -6.4))] for z in (13.7, 15.3)], 'steel'), .1, 2)]
    P += [slab('mark', rr(s*3.4-.75, -3.9, s*3.4+.75, -.6, .35), 17.45, 17.72, 'accent', .06, 1) for s in (-1, 1)]; return join('medkit_large', P)
MEDGLOW = 'models/items/medkit/medlight'
def large_light(): yield (MEDGLOW, (3.0, 4.25, 17.19), (-3.0, 4.25, 17.19), (-3.0, 3.3, 17.32), (3.0, 3.3, 17.32), ((0, .01), (.99, .01), (.99, .99), (0, .99)))
def small_light(): yield (MEDGLOW, (3.0, 4.95, 5.95), (-3.0, 4.95, 5.95), (-3.0, 4.0, 6.22), (3.0, 4.0, 6.22), ((0, .01), (.99, .01), (.99, .99), (0, .99)))

def medkit_small():
    """13 x 12.5 x 7.6 first aid case: white, with dark corner guards and a carrying grip"""
    q = lambda d: soft([(6.0-d, -6.1+d), (6.0-d, 5.3-d), (-6.0+d, 5.3-d), (-6.0+d, -6.1+d)], 1.0); L = lambda n, rows, m, e=.12: bevel(loft(n, [[(x, y, z) for x, y in q(d)] for d, z in rows], m), e, 2, 30)
    P = [L('foot', [(.35, 0), (.05, .3), (0, 1.0)], 'accent'), L('body', [(.12, 1.05), (.05, 4.75)], 'paint'), L('seam', [(.4, .9), (.4, 5.2)], 'rubber', .03), L('lid', [(.0, 4.95), (-.05, 5.15), (.0, 5.75), (.75, 6.4), (1.2, 6.55)], 'paint')]
    for sx in (-1, 1):
        for y, sy in ((-5.7, -1), (4.9, 1)):
            o = bevel(loft('guard', [[(sx*(5.6+a*k), y+sy*b*k, z) for a, b in ((-1.2, .72), (.4, .72), (.85, .3), (.85, -1.2), (-.2, -1.2), (-.2, -.1), (-1.2, -.1))] for z, k in ((1.2, .85), (1.5, 1), (4.6, 1), (4.9, .85))], 'dark'), .12, 2, 30); P.append(o); P += [bolt((sx*6.42, y-sy*.55, z), (sx, 0, 0), .17, .08, 'steel', 'socket') for z in (2.1, 4.0)]
    for s in (-1, 1): P += [bevel(loft('side', [[(s*x, y, z) for y, z in rr(-3.3, 1.8, 2.5, 4.2, .4)] for x in (5.7, 6.12)], 'frame'), .1, 2), bevel(loft('sidebar', [[(s*x, y, z) for y, z in rr(-1.8, 2.7, 1.0, 3.3, .25)] for x in (6.0, 6.24)], 'dark'), .06, 1)]
    P += [bevel(loft('back', [[(x, y, z) for x, z in rr(-3.2, 1.7, 3.2, 4.2, .4)] for y in (5.0, 5.42)], 'frame'), .1, 2), bevel(loft('latch', [[(x, y, z) for x, z in rr(-1.7, 3.2, 1.7, 5.9, .3)] for y in (-6.62, -5.8)], 'frame'), .12, 2), bevel(loft('clip', [[(x, y, z) for x, z in rr(-1.1, 3.5, 1.1, 5.0, .25)] for y in (-6.72, -6.4)], 'steel'), .07, 2)]
    g = bevel(loft('grip', [[(x*k, y*k, z) for x, y in soft([(2.4, -3.2), (2.4, 1.6), (1.4, 2.9), (-1.4, 2.9), (-2.4, 1.6), (-2.4, -3.2)], .7)] for z, k in ((6.4, 1.1), (7.2, 1), (7.55, .9))], 'dark'), .1, 2); cut(g, slab('c', rr(-1.4, -2.5, 1.4, 1.3, .7), 6.9, 9, 'dark', .02, 1)); P += [g, bent('bail', [(-1.6, -.8, 7.2), (1.6, -.8, 7.2)], .3, .2, 'steel', 16), slab('tray', rr(-3.3, 3.75, 3.3, 4.75, .2), 5.6, 6.05, 'rubber', .05, 1)]
    P += [slab('mark', rr(s*3.7-.7, -3.6, s*3.7+.7, 1.2, .35), 6.4, 6.62, 'accent', .06, 1) for s in (-1, 1)]; return join('medkit_small', P)

def jar():
    """5.8 across, 9 high: plastic bottle with a ribbed screw cap and a paper label"""
    n = 64; ring = lambda r, z: [(r*math.cos(2*math.pi*i/n), r*math.sin(2*math.pi*i/n), z) for i in range(n)]
    P = [loft('bottle', [ring(r, z) for r, z in ((2.1, .12), (2.35, 0), (2.62, .06), (2.82, .3), (2.9, .7), (2.9, 5.7), (2.84, 6.1), (2.62, 6.5), (2.35, 6.8), (2.22, 7.05), (2.18, 7.35), (2.18, 7.9))], 'frame'), loft('collar', [ring(r, z) for r, z in ((2.2, 7.3), (2.45, 7.36), (2.5, 7.5), (2.45, 7.64), (2.2, 7.7))], 'frame')]
    m = 180; k = lambda r, d, z: [((r+(d if i % 3 == 0 else 0))*math.cos(2*math.pi*i/m), (r+(d if i % 3 == 0 else 0))*math.sin(2*math.pi*i/m), z) for i in range(m)]
    P.append(loft('cap', [k(2.5, 0, 7.8), k(2.55, .06, 7.88), k(2.55, .06, 8.75), k(2.5, 0, 8.9), k(2.4, 0, 8.98), k(2.05, 0, 9.0), k(2.0, 0, 8.93)], 'paint'))
    def wrap(z0, z1, a0, a1, r, mat, s=48): return loft('label', [[(q*math.cos(a), q*math.sin(a), z) for q, z in ((r-.05, z0), (r, z0), (r, z1), (r-.05, z1))] for a in [math.radians(a0+(a1-a0)*i/s) for i in range(s+1)]], mat)
    P += [wrap(1.25, 4.85, 100, 440, 2.925, 'lamp'), wrap(4.1, 4.85, 100, 440, 2.94, 'paint'), wrap(1.25, 1.6, 100, 440, 2.94, 'paint'), wrap(1.6, 4.1, 100, 122, 2.94, 'paint', 6)]; return join('jar', P)

def binder():
    """12 x 15 x 4.6 ring binder lying on its back cover, paper and dividers inside"""
    rnd = random.Random(4); P = []; box = lambda n, q, y0, y1, m, e=.05: bevel(loft(n, [[(x, y, z) for x, z in q] for y in (y0, y1)], m), e, 2, 30)
    P += [box('under', [(-5.2, .1), (6.3, .1), (6.3, .34), (-5.2, .34)], -7.5, 7.5, 'paint'), box('spine', [(-5.5, .3), (-5.24, .3), (-5.24, 4.3), (-5.5, 4.3)], -7.5, 7.5, 'paint'), box('over', [(-5.2, 4.36), (6.25, 2.36), (6.25, 2.60), (-5.2, 4.6)], -7.5, 7.5, 'paint')]+[bevel(cyl('hinge', (-5.36, -7.5, z), Y, .15, 15, 12, 'paint'), .03, 1) for z in (.24, 4.42)]
    top = lambda x: 4.2-(x+5.2)*.175; n = 26
    for i in range(n):   # leaves fan out with the cover's slope
        t0, t1 = i/n, (i+.97)/n; dx, dy = rnd.uniform(-.13, .13), rnd.uniform(-.10, .10); x0, x1 = -4.3, 5.4+dx; q = lambda x, t: .42+(top(x)-.42)*t
        P.append(loft('leaf', [[(x, y+dy, z) for x, z in ((x0, q(x0, t0)), (x1, q(x1, t0)), (x1, q(x1, t1)), (x0, q(x0, t1)))] for y in (-6.7, 6.7)], 'lamp'))
        if i % 5 == 3: y = -6.0+2.5*(i//5); P.append(loft('tab', [[(x, v, z) for x, z in ((5.2, q(5.2, t0)), (6.0, q(6.0, t0)), (6.0, q(6.0, t0)+.05), (5.2, q(5.2, t0)+.05))] for v in (y, y+2.0)], 'accent'))
    for y in (-4.4, 0, 4.4): P.append(hose('ring', [(-4.9, y, .5), (-3.6, y, .45), (-3.1, y, 2.2), (-3.8, y, 3.95), (-4.9, y, 3.9)], .11, 'steel', 8, 6))
    P += [box('rail', [(-5.24, .5), (-4.7, .5), (-4.7, 3.9), (-5.24, 3.9)], -5.8, 5.8, 'steel', .1), box('pocket', [(-5.56, 1.2), (-5.48, 1.2), (-5.48, 3.4), (-5.56, 3.4)], -5.6, 1.6, 'frame', .02), box('card', [(-5.58, 1.4), (-5.54, 1.4), (-5.54, 3.2), (-5.58, 3.2)], -5.3, 1.3, 'lamp', .01), bevel(cyl('eye', (-5.58, 5, 2.3), X, .55, .1, 24, 'steel'), .03, 1), cyl('hole', (-5.6, 5, 2.3), X, .34, .1, 20, 'dark')]
    a = math.atan2(-2.0, 11.45); M = Matrix.Translation((.6, 0, 3.58)) @ Matrix.Rotation(-a, 4, 'Y'); P += moved([slab('title', rr(-1.9, -3.2, 1.9, 3.2, .2), -.02, .05, 'lamp', .01, 1)], M); return join('binder', P)

def clip():
    """4.5 x 22 x 4.3 rifle magazine lying on its side"""
    sec = lambda y0, y1, d, m, e=.12: bevel(loft('b', [[(x, y, z) for x, z in rr(-2.05+d, .08+d, 2.1-d, 4.22-d, .45, 4)] for y in (y0, y1)], m), e, 2, 35); P = []
    b = sec(-10.6, 8.4, 0, 'frame', .15); cut(b, *[loft('c', [[(x, y, z) for y, z in rr(-9.0, c-.28, 2.2, c+.28, .27, 4)] for x in sorted((s*1.72, s*3))], 'dark') for s in (-1, 1) for c in (1.35, 2.95)], *[loft('c', [[(x, y, z) for x, y in rr(c-.28, -9, c+.28, 1, .27, 4)] for z in q], 'dark') for c in (-.75, .8) for q in ((3.95, 6), (-2, .35))]); P.append(b)
    P += [sec(y, y+.7, -.09, 'dark', .1) for y in (-10.4, 3.3, 5.6)]+[sec(-11, -10.3, -.04, 'rubber', .2), sec(7.0, 9.4, -.1, 'paint', .15), sec(9.3, 10.3, .12, 'dark')]
    tip = loft('tip', [[(x*k, y, 2.1+(z-2.1)*k) for x, z in rr(-1.9, .3, 1.95, 4.0, .4, 4)] for y, k in ((10.2, 1), (10.75, .72), (11.0, .62))], 'frame'); cut(tip, loft('c', [[(x, y, z) for x, z in rr(-.8, 1.2, .85, 3.0, .2, 3)] for y in (10.6, 12)], 'dark')); P += [bevel(tip, .06, 1), bevel(cyl('round', (0, 9.6, 2.1), Y, .55, .9, 28, 'accent'), .08, 1), cyl('nose', (0, 10.45, 2.1), Y, .42, .45, 24, 'accent', .12)]
    for s in (-1, 1):
        P += [bevel(cyl('stud', (s*2.0, 4.8, 2.15), (s, 0, 0), .62, .22, 28, 'steel'), .06, 1), bevel(cyl('stud2', (s*2.05, 8.2, 2.15), (s, 0, 0), .5, .2, 28, 'steel'), .05, 1)]+[bevel(loft('vent', [[(x, y, z) for y, z in rr(7.35, .8+k*.5, 7.75, 1.05+k*.5, .1, 2)] for x in sorted((s*1.9, s*2.22))], 'dark'), .02, 1) for k in range(6)]
    for k in range(6): P += [bevel(cyl('bullet', (-1.72, -8.4+k*1.9, z), (0, 1, 0), .24, 1.35, 16, 'accent'), .05, 1) for z in (1.35, 2.95)]+[bevel(cyl('bullet', (1.75, -8.4+k*1.9, z), (0, 1, 0), .24, 1.35, 16, 'accent'), .05, 1) for z in (1.35, 2.95)]
    return join('clip_small', P)

def grenades():
    """14 x 14 x 12: four hand grenades in a carrier"""
    P = []; q = lambda k: [(x*k, y*k) for x, y in rect(-7.05, -7.05, 7.05, 7.05, 2.7)]; tray = loft('tray', [[(x, y, z) for x, y in q(k)] for z, k in ((.1, .95), (.6, 1), (5.9, 1), (6.6, .98))], 'dark'); cut(tray, *[cyl('c', (sx*3.0, sy*3.0, 1.2), Z, 2.9, 8, 40, 'dark') for sx in (-1, 1) for sy in (-1, 1)]); P.append(bevel(tray, .18, 2, 30))
    lip = slab('lip', q(1.0), 5.3, 6.9, 'paint', .16); cut(lip, slab('c', q(.93), 4, 8, 'dark', .02, 1)); P.append(lip)
    for a in range(4):
        M = Matrix.Rotation(a*math.pi/2, 4, 'Z'); P += moved([bevel(loft('louvre', [[(x, y, z) for y, z in ((-6.95, .9+k*.62), (-7.22, 1.0+k*.62), (-7.22, 1.18+k*.62), (-6.95, 1.35+k*.62))] for x in (-2.7, 2.7)], 'frame'), .04, 1) for k in range(6)]+[bevel(loft('clip', [[(x, y, z) for y, z in ((-7.2, 4.4), (-6.9, 4.4), (-6.1, 7.3), (-6.1, 7.7), (-6.6, 7.5), (-7.25, 5.6))] for x in (-.45, .45)], 'steel'), .07, 1)]+[bolt((x, -7.05, 6.1), (0, -1, 0), .24, .14, 'steel', 'socket') for x in (-3.4, 3.4)], M)
        n = 48; ring = lambda r, z, w=0: [((r-w*(i % 8 == 0))*math.cos(2*math.pi*i/n), (r-w*(i % 8 == 0))*math.sin(2*math.pi*i/n), z) for i in range(n)]
        g = [bevel(loft('body', [ring(r, z, w) for z, r, w in ((1.3, 2.3, 0), (1.8, 2.65, .12), (6.6, 2.65, .12), (7.0, 2.5, 0))], 'paint'), .05, 1, 40), loft('band', [ring(r, z) for z, r in ((7.0, 2.45), (7.1, 2.7), (8.5, 2.7), (8.6, 2.45))], 'accent'), bevel(loft('head', [ring(r, z, w) for z, r, w in ((8.6, 2.5, 0), (8.8, 2.66, .22), (10.3, 2.6, .22), (11.1, 2.2, .1), (11.5, 1.55, 0))], 'paint'), .05, 1, 40), disc((0, 0, 11.35), Z, 1.25, .45, 'frame', .1), disc((0, 0, 11.7), Z, .7, .35, 'steel', .1, 28)]
        t = a*math.pi/2+.785; g += [bolt((1.6*math.cos(t+k*1.05), 1.6*math.sin(t+k*1.05), 11.3), Z, .16, .12, 'steel', 'socket') for k in range(6)]+[bevel(loft('spoon', [[(x, v, z) for x, z in ((1.1, 11.75), (2.35, 11.35), (2.95, 9.9), (2.95, 7.6), (3.1, 7.6), (3.1, 10.0), (2.45, 11.6), (1.1, 12.0))] for v in (-.42, .42)], 'steel'), .05, 1)]+[hose('pin', [(.5+.62*math.cos(u), -1.5+.62*math.sin(u), 11.9) for u in [k*math.pi/4 for k in range(8)]], .08, 'steel', 8, 4)]
        P += moved(g, Matrix.Translation((3.0*math.sqrt(2)*math.cos(t), 3.0*math.sqrt(2)*math.sin(t), 0)) @ Matrix.Rotation(t, 4, 'Z'))
    P += [bevel(cyl('post', (0, 0, 1), Z, .55, 10.2, 24, 'steel'), .1, 1), disc((0, 0, 11.0), Z, .9, .7, 'dark', .15, 28)]; return join('grenade', P)

def cone():
    """16 x 16 x 23 rubber traffic cone with two reflecting bands"""
    n = 64; ring = lambda r, z: [(r*math.cos(2*math.pi*i/n), r*math.sin(2*math.pi*i/n), z) for i in range(n)]; f = lambda z: 5.25-(z-1.6)*(5.25-2.45)/(21.6-1.6); q = lambda d: rr(-7.9+d, -7.9+d, 7.9-d, 7.9-d, 2.2, 8)
    P = [bevel(loft('base', [[(x, y, z) for x, y in q(d)] for z, d in ((-.1, .3), (.1, 0), (1.0, 0), (1.35, .35))], 'rubber'), .12, 2, 30), loft('skirt', [ring(r, z) for r, z in ((7.0, 1.2), (6.9, 1.45), (5.9, 1.7), (5.4, 2.0))]+[ring(f(z), z) for z in (2.5, 6, 12, 18, 21.6)]+[ring(2.2, 22.2), ring(1.9, 22.4), ring(1.5, 22.3), ring(1.3, 21.4)], 'paint')]
    for z0, z1 in ((8.2, 12.2), (14.6, 17.4)): P += [loft('band', [ring(f(z)+d, z) for z, d in ((z0, -.02), (z0+.05, .06), (z1-.05, .06), (z1, -.02))], 'lamp')]
    P += [loft('rib', [ring(f(z)-.02, z), ring(f(z)+.14, z+.1), ring(f(z)+.14, z+.35), ring(f(z)-.04, z+.45)], 'paint') for z in (4.4, 19.6)]+[slab('pad', rr(sx*5.8-1, sy*5.8-1, sx*5.8+1, sy*5.8+1, .6), 1.2, 1.5, 'rubber', .08, 1) for sx in (-1, 1) for sy in (-1, 1)]; return join('cone', P)
