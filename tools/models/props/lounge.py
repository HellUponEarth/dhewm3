# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Drinking fountain of Mars City's common area and the desks of its reception. They face the original's own way"""
from kit import *
from office import rr, X, Y, Z
from washroom import disc
from supplies import soft
from airlock import bolt, halve

F = lambda q, y0, y1, m, e=.12, s=2, tp=0: (lambda o: bevel(o, e, s, 30) if e else o)(loft('f', [[(x, y, z) for x, z in (inset(q, tp) if tp and y == y1 else q)] for y in (y0, y1)], m))   # plate facing -y: y0 the back
H = lambda q, z0, z1, m, e=.12, s=2: (lambda o: bevel(o, e, s, 30) if e else o)(loft('h', [[(x, y, z) for x, y in q] for z in (z0, z1)], m))

def fountain():
    """18 x 12 x 39, faces -y, hangs on a wall at y = 5.6"""
    P = []
    # splash plate with a rolled edge
    q = soft([(-8.5, .2), (8.5, .2), (8.5, 15.9), (7.7, 18.5), (5.3, 19.4), (-5.3, 19.4), (-7.7, 18.5), (-8.5, 15.9)], 1.6, 4)
    P.append(F(q, 5.6, 4.1, 'steel', .3, 3)); r = F(q, 4.6, 3.7, 'steel', 0); cut(r, F(inset(q, .8), 6, 3, 'steel', 0)); P.append(bevel(r, .28, 3, 30)); P += [bolt((x, 4.1, z), (0, -1, 0), .32, .16, 'steel', 'socket') for x in (-6.2, 6.2) for z in (3.2, 15.6)]
    # basin: deck with a raised rim round an oval bowl
    deck = soft([(-9.1, 5.6), (-9.1, -3.4), (-6.2, -6.3), (6.2, -6.3), (9.1, -3.4), (9.1, 5.6)], 1.2, 5); n = 72
    oval = lambda a, b, z, cx=-.8, cy=-.8, p=2.6: [(cx+a*abs(math.cos(t))**(2/p)*math.copysign(1, math.cos(t)), cy+b*abs(math.sin(t))**(2/p)*math.copysign(1, math.sin(t)), z) for t in [2*math.pi*i/n for i in range(n)]]
    d = H(deck, -.75, .55, 'steel', 0); cut(d, loft('c', [oval(6.4, 3.9, -2), oval(6.4, 3.9, 2)], 'steel')); P.append(bevel(d, .26, 3, 30))
    P.append(loft('bowl', [oval(1.3, 1.1, -2.6, p=2), oval(6.75, 4.25, -2.6), oval(6.75, 4.25, .62), oval(6.55, 4.05, .74), oval(6.3, 3.8, .62), oval(6.0, 3.5, .1), oval(5.5, 3.05, -.75), oval(4.5, 2.3, -1.45), oval(2.8, 1.4, -1.85), oval(1.3, 1.1, -1.98, p=2)], 'steel'))
    P += [disc((-.8, -.8, -2.0), Z, 1.15, .16, 'steel', .05, 28)]+[cyl('hole', (-.8+.62*math.cos(a), -.8+.62*math.sin(a), -1.86), Z, .15, .05, 8, 'dark') for a in [2*math.pi*i/6 for i in range(6)]]+[cyl('hole', (-.8, -.8, -1.86), Z, .15, .05, 8, 'dark')]
    # bubbler: base, bent pipe, mouth guard
    c = (7.0, -3.2); P += [disc((*c, .5), Z, 1.45, .5, 'steel', .15, 28), disc((*c, .95), Z, .95, .8, 'steel', .15, 24)]
    P.append(hose('spout', [(7.0, -3.2, 1.6), (7.35, -3.3, 2.8), (7.3, -3.2, 3.9), (6.5, -2.9, 4.6), (5.6, -2.6, 4.45)], .48, 'steel', 14, 8)); P += [bevel(cyl('mouth', (5.75, -2.64, 4.5), (-.93, .32, -.12), .72, .8, 20, 'steel'), .12, 2), cyl('in', (5.02, -2.39, 4.405), (-.93, .32, -.12), .42, .03, 14, 'dark')]
    P.append(bevel(loft('guard', [[(5.6+1.0*math.cos(a)*k, -2.6+1.0*math.sin(a)*k, z) for a in [2*math.pi*i/20 for i in range(20)]] for z, k in ((5.0, .75), (5.25, .9), (5.4, .55))], 'steel'), .06, 1))
    # body: painted shell, push bar on the front and sides, sticker, vents
    b = soft([(-8.9, 5.6), (-8.9, -3.3), (-6.1, -6.05), (6.1, -6.05), (8.9, -3.3), (8.9, 5.6)], 1.1, 5); s = H(b, -12.6, -.95, 'paint', 0)
    cut(s, F(rr(-5.4, -4.2, 5.4, -1.9, .5), -5.3, -8, 'dark', 0)); P.append(bevel(s, .25, 3, 30)); P.append(H(inset(b, .25), -1.0, -.7, 'rubber', .05, 1))
    P += [F(rr(-5.0, -3.95, 5.0, -2.15, .4), -5.2, -6.35, 'steel', .2, 3, .1), F(rr(-3, -3.4, 3, -2.7, .3), -6.2, -6.42, 'dark', .05, 1)]
    P += [F(rr(-2.0, -10.6, 2.0, -9.3, .15), -6.0, -6.1, 'accent', .02, 1), F(rr(-7.0, -11.9, 7.0, -11.3, .25), -4.9, -5.6, 'frame', .08, 1)]
    for sx in (-1, 1): P += [bevel(loft('v', [[(x, y, z) for y, z in rr(-1.6, z0, 3.4, z0+.45, .2)] for x in (sx*8.7, sx*9.02)], 'dark'), .05, 1) for z0 in (-10.6, -9.6, -8.6, -7.6, -6.6)]+[bolt((sx*8.9, y, z), (sx, 0, 0), .28, .14, 'steel', 'socket') for y in (-2.4, 4.3) for z in (-2.2, -11.6)]
    # drain: tray, trap and supply pipe under the body
    t = soft([(-7.4, 5.6), (-7.4, -1.6), (-5.0, -4.8), (5.0, -4.8), (7.4, -1.6), (7.4, 5.6)], .9, 4); k = lambda f: [(x*f, 5.6+(y-5.6)*f) for x, y in t]
    P.append(bevel(loft('tray', [[(x, y, z) for x, y in k(f)] for z, f in ((-19.1, .72), (-17.6, .9), (-15.2, .97), (-12.5, 1))], 'frame'), .3, 3, 24)); P += [F(rr(-3.2, -16.6, 3.2, -13.4, .7), -3.6, -5.5, 'frame', .25, 3, .3), F(rr(-2.2, -15.8, 2.2, -14.3, .4), -5.3, -5.75, 'steel', .12, 2)]
    P += [bolt((x, -4.75, -13.6), (0, -1, 0), .3, .2) for x in (-4.4, 4.4)]+[hose('trap', [(3.6, -1.6, -17.2), (3.6, -2.0, -18.6), (4.8, -1.2, -19.0), (5.6, 1.0, -18.4), (5.8, 5.4, -17.4)], .62, 'steel', 12, 8), hose('supply', [(-3.8, -1.4, -17), (-3.9, -1.6, -18.5), (-4.4, .4, -18.9), (-4.8, 5.4, -18.4)], .36, 'steel', 10, 6)]
    P += [bevel(cyl('nut', (3.6, -1.7, -17.9), Z, .95, .7, 6, 'steel'), .1, 1), bevel(cyl('nut', (-3.82, -1.45, -17.7), Z, .62, .6, 6, 'steel'), .08, 1)]
    return join('bubbler2', P)

# ---- desks: right half, mirrored. The user sits at -y ----
def desk(wide, legs=True):
    P = []; hx = 32 if wide else 0; t = lambda q: [(x+hx, y) for x, y in q]
    out = [(-1, 24)]+t([(18, 24), (32, 10), (32, -16), (24, -24)])+([(36, -24), (28, -16), (-1, -16)] if wide else [(-1, -24)]); back = -16 if wide else -24
    top = H(out, 33.8, 35.8, 'lamp', 0); pad = [(-2, 21.6)]+t([(17.0, 21.6), (29.6, 9.0), (29.6, -13.6), (23, -20.2), (18.6, -20.2), (15.2, -15.6), (15.2, -4), (5, 9.4)])+[(-2, 9.4)]
    bay = [(-2, 7.0)]+t([(3.6, 7.0), (12.0, -4), (12.0, -10)])+([(26, -10), (20, -4), (-2, -4)] if wide else [(-2, -10)])
    cut(top, H(pad, 35.45, 37, 'dark', 0), H([(x, y) for x, y in bay], 35.5, 37, 'dark', 0)); P.append(bevel(top, .22, 3, 30)); P.append(H(inset(pad, .16), 35.2, 35.72, 'rubber', .1, 2)); P.append(H(inset(bay, .2), 35.2, 35.6, 'frame', .06, 1))
    # rail under the edge, so that the top does not look like one thin board
    P += [H(inset(out, .9), 32.9, 33.9, 'frame', .15, 2)]
    # working bay: lamp buttons, marked strips, vent, cable grommet
    b = lambda x0, y0, x1, y1, m, z=35.72, r=.25: H(rr(x0, y0, x1, y1, r), 35.5, z, m, .05, 1)
    for x in ((8, 24) if wide else (6,)): P += [disc((x, 4.6, 35.5), Z, 1.05, .32, 'steel', .08, 24), disc((x, 4.6, 35.7), Z, .75, .18, 'accent', .06, 20)]
    P += [b(k*1.5+(11.6 if wide else -.4), 1.0, k*1.5+(12.4 if wide else .4), 3.0, 'dark', 35.66, .2) for k in range(6 if wide else 2)]
    if wide: P += [b(-2, -2.6, 17, -.8, 'dark', 35.68), b(-2, 5.6, 5, 6.2, 'steel', 35.68, .1)]
    P += [b(hx+4.6, -8.4, hx+10.4, -5.6, 'steel', 35.7), b(hx+5.4, -7.8, hx+9.6, -6.2, 'dark', 35.74)]
    P += [disc((hx+21, 15.2, 35.6), Z, 1.7, .26, 'steel', .08, 28), disc((hx+21, 15.2, 35.8), Z, 1.15, .1, 'dark', .03, 24)]+[b(hx+19.4, -17.8, hx+23, -17.2, 'steel', 35.78, .1)]
    # edge: trim groove, corner guards with screws, label holders
    e = [Vector(p) for p in out[1:6 if wide else 5]]
    for a, c in zip(e, e[1:]):
        d = (c-a); L = d.length; d.normalize(); m = Vector((-d.y, d.x)); m = m if m.dot(a+c-Vector((2*hx, 0))) > 0 else -m
        if L > 9: P += [bolt((*(a+d*u), 34.8), (*m, 0), .28, .12, 'steel', 'socket') for u in (2.2, L-2.2)]
        if L > 12: w = [a+d*(L*.25)+m*o for o in (-.1, .12)]+[a+d*(L*.75)+m*o for o in (.12, -.1)]; P.append(H([tuple(v) for v in w], 34.35, 35.1, 'dark', .04, 1))
    if not legs: o = join('top', P); halve(o, (1, 0, 0)); return o
    # leg: slanted fin with a pressed panel, foot rail on glides, beam, cable tray
    lx = hx+20.45; side = lambda q, x0, x1, m, e=.15, s=2: bevel(loft('l', [[(x, y, z) for y, z in q] for x in (x0, x1)], m), e, s, 26)
    fin = [(-17.2, 1.8), (-2.2, 1.8), (15.2, 21.6), (15.2, 33.4), (4, 33.4), (4, 28)]; f = side(fin, lx-1.05, lx+1.05, 'paint', 0); inn = [(-10.4, 5.4), (-4.4, 5.4), (11.6, 23.4), (11.6, 29.4), (7.2, 29.4), (6.2, 25.4)]
    cut(f, *[loft('c', [[(x, y, z) for y, z in inn] for x in (lx+s*.65, lx+s*3)], 'dark') for s in (-1, 1)]); P.append(bevel(f, .25, 3, 30))
    for s in (-1, 1):
        P.append(side(inset(inn, .5), lx+s*.5, lx+s*.86, 'frame', .08, 1)); P += [bolt((lx+s*1.05, y, z), (s, 0, 0), .5, .25) for y, z in ((-12.6, 3.4), (-3.2, 3.4), (12.8, 31.4), (5.6, 31.4))]
    P += [bevel(loft('foot', [[(x, y, z) for x, y in rr(lx-2.4+i, -20+i, lx+2.4-i, 20-i, .9)] for z, i in ((.55, 0), (1.7, 0), (2.1, .5))], 'frame'), .12, 2, 30)]+[disc((lx, y, 0), Z, 1.5, .6, 'rubber', .1, 20) for y in (-17.6, 17.6)]+[bolt((lx, y, 2.1), Z, .55, .25) for y in (-18, 18, 6)]
    bx = lx-1.0; beam = [(11.7, 23.6), (13.4, 23.1), (14.6, 26.9), (12.8, 27.5)]; P.append(side(beam, -1, bx, 'paint', .25, 3)); P.append(side([(8.6, 29.4), (14.4, 29.4), (14.4, 32.6), (13.9, 32.6), (13.9, 29.9), (9.1, 29.9), (9.1, 32.6), (8.6, 32.6)], -1, bx, 'steel', .06, 1))
    P += [hose('cable', [(-1, 11+o, 30.3), (bx*.4, 11.4+o, 30.4), (bx-3, 11+o, 30.3), (bx-1.4, 11.6+o, 28), (bx-1.2, 12.2+o, 22)], .32, 'rubber', 8, 6) for o in (-.6, .7)]+[side([(10.9, 22.8), (14.2, 21.8), (15.4, 27.4), (12.2, 28.4)], bx-1.4, bx+.05, 'frame', .15, 2)]
    if wide: P += [side([(11.2, 22.9), (13.9, 22.1), (15.0, 27.2), (12.4, 28.1)], x-1.2, x+1.2, 'frame', .15, 2) for x in (24,)]
    o = join('gendesk', P); halve(o, (1, 0, 0)); return o
def desk_wide(): return desk(True)
def desk_small(): return desk(False)

LEG = lambda x: [((x-2, -20, 0), (x+2, 20, 2)), ([(-17.2, 2), (-2.2, 2), (15.2, 21.6), (4, 28)], x-1, x+1), ([(4, 28), (15.2, 21.6), (15.2, 33.8), (4, 33.8)], x-1, x+1)]
SOLID_SMALL = [('column', [(-24, -24), (24, -24), (32, -16), (32, 10), (18, 24), (-18, 24), (-32, 10), (-32, -16)], 33, 35.8), ((-20, 11.6, 23), (20, 14.7, 27.5))]+LEG(-20.45)+LEG(20.45)
SOLID_WIDE = [('column', [(-64, -16), (64, -16), (64, 10), (50, 24), (-50, 24), (-64, 10)], 33, 35.8), ((-52, 11.6, 23), (52, 14.7, 27.5))]+[('column', [(s*a, y) for a, y in ((28, -16), (36, -24), (56, -24), (64, -16))][::s], 33, 35.8) for s in (1, -1)]+LEG(-52.45)+LEG(52.45)

# ---- bodies of the reception's desks, which are part of the level. Same axes as the desks: the visitor stands at +y ----
def body(wide, top):
    """half body, mirrored: armoured front, wings with drawers round the knee hole; the small desk is closed at the back"""
    w = 62 if wide else 30; P = []; q = [(-1, 22), (w-13, 22), (w, 9), (w, -15), (w-7, -22)]+([(46, -22), (46, 11), (-1, 11)] if wide else [(-1, -22)])
    core = H(inset(q, 1.0), 2.6, 33.6, 'dark', 0); P.append(core); P.append(H(inset(q, 2.2), 0, 3.2, 'rubber', .2, 2)); P += [H(inset(q, .1), 3.0, 5.6, 'frame', .3, 3), H(inset(q, .1), 31.6, 34, 'frame', .3, 3)]
    # panels on the outer faces: a point on the face, along it, out of it
    def face(a, b):
        a, b = Vector((*a, 0)), Vector((*b, 0)); d = b-a; L = d.length; d.normalize(); n = Vector((-d.y, d.x, 0)); n = n if n.dot(a-Vector((0, 0, 0))) > 0 else -n
        def pl(u0, z0, u1, z1, h0, h1, m, e=.12, r=.4, tp=0):
            poly = lambda k: [a+d*u+n*k+Vector((0, 0, z)) for u, z in (inset(rr(u0, z0, u1, z1, r, 3), tp) if tp and k == h1 else rr(u0, z0, u1, z1, r, 3))]; o = loft('p', [[tuple(v) for v in poly(k)] for k in (h0, h1)], m); return bevel(o, e, 2, 30) if e else o
        return L, pl, lambda u, z, r=.45, h=0, k='hex': bolt(tuple(a+d*u+n*h+Vector((0, 0, z))), tuple(n), r, .3, 'steel', k), lambda u, z, h=0: tuple(a+d*u+n*h+Vector((0, 0, z))), n
    ch, sd = ((w-13, 22), (w, 9)), ((w, 9), (w, -15))
    # front
    L, pl, bl, at, n = face((0, 22), (w-13, 22)); half = L
    P += [pl(-2, 25.6, L-.4, 31.2, -1.4, -.1, 'paint', .2), pl(-2, 6.0, L-.4, 13.4, -1.4, -.1, 'paint', .2), pl(-2, 14.0, L-.4, 25.0, -1.4, -.45, 'paint', .15), pl(-2, 17.0, L-.4, 21.4, -.9, -.12, 'lamp', .1), pl(-2, 27.8, L-5, 28.7, -.3, .12, 'dark', .06, .3)]
    P += [pl(L-9.6, 23.4, L-5.2, 30.2, -.3, .75, 'lamp', .22, .5, .2), pl(L-8.6, 24.4, L-6.2, 26.2, .6, 1.0, 'dark', .1), pl(L-8.4, 28.0, L-6.4, 28.7, .6, .95, 'steel', .08, .3)]+[bl(u, z, .38) for u in [2.5+k*7.5 for k in range(int((L-12)/7.5)+1)] for z in (30.2, 26.6)]+[bl(u, z, .38) for u in [6+k*9 for k in range(int((L-6)/9)+1)] for z in (7.2, 12.2)]
    P += [disc(at(0, 9.8, -.4), Y, 3.0, .8, 'steel', .2, 48), disc(at(0, 9.8, .3), Y, 2.5, .3, 'lamp', .08, 44)]
    hz = lambda u: [pl(u, 8.0, u+5.6, 11.6, -.3, .22, 'steel', .1, .3)]+[(lambda c: c)(loft('hz', [[at(u+.7+k*1.1+x, z, h) for x, z in ((0, 8.5), (.55, 8.5), (1.25, 11.1), (.7, 11.1))] for h in (.15, .3)], 'dark')) for k in range(3)]; P += hz(5.2)
    if wide: P += [pl(24, 14.6, 24.7, 16.6, -.6, -.1, 'frame', .08, .2), pl(24, 21.8, 24.7, 24.6, -.6, -.1, 'frame', .08, .2), pl(30, 7.6, 40, 12.0, -.2, .3, 'frame', .15, .5, .1)]+[pl(31+k*1.5, 8.4, 31.7+k*1.5, 11.2, .2, .42, 'dark', .04, .25) for k in range(6)]
    # slanted corner and side
    for a, b in (ch, sd):
        L, pl, bl, at, n = face(a, b); P += [pl(.4, 25.6, L-.4, 31.2, -1.4, -.1, 'paint', .2), pl(.4, 6.0, L-.4, 13.4, -1.4, -.1, 'paint', .2), pl(.4, 14.0, L-.4, 25.0, -1.4, -.45, 'paint', .15), pl(.4, 17.0, L-.4, 21.4, -.9, -.12, 'lamp', .1)]+[bl(u, z, .38) for u in (1.8, L-1.8) for z in (30.2, 26.6, 7.2, 12.2)]
        if a == sd[0]:
            P += [pl(5, 6.8, 19, 12.6, -.2, .25, 'frame', .15, .6, .1)]+[bevel(loft('blade', [[at(u, z+dz, h) for h, dz in ((.1, 0), (.75, -.5), (.85, -.25), (.1, .4))] for u in (6, 18)], 'steel'), .05, 1) for z in [7.9+k*1.05 for k in range(5)]]
            P += [pl(3.5, 25.9, 9.5, 30.9, -.3, .4, 'frame', .2, .7, .15), pl(4.5, 27.0, 8.5, 29.8, .3, .55, 'dark', .1, .5), disc(at(12.6, 28.4, -.2), tuple(n), 1.1, .6, 'steel', .15, 24), disc(at(12.6, 28.4, .3), tuple(n), .6, .2, 'accent', .06, 16)]
        else: P += [pl(L/2-2.2, 26.6, L/2+2.2, 30.2, -.3, .35, 'frame', .15, .5), pl(L/2-1.4, 28.0, L/2+1.4, 28.8, .25, .5, 'accent', .06, .3)]
    if wide:   # wing: drawers at its end, dark lining and cable tray in the knee hole
        L, pl, bl, at, n = face((w-7, -22), (46, -22)); fy = lambda x0, z0, x1, z1, y0, y1, m, e=.1, r=.35: F(rr(x0, z0, x1, z1, r, 3), y0, y1, m, e)
        for z0, z1 in ((6.0, 15.4), (15.9, 23.4), (23.9, 31.2)): P += [fy(46.5, z0, 54.6, z1, -20.6, -22.4, 'paint', .15), fy(48.2, z1-2.6, 52.9, z1-1.2, -22.2, -23.0, 'steel', .12), fy(48.6, z1-2.3, 52.5, z1-1.7, -22.8, -23.05, 'dark', .05, .2)]
        P += [bevel(loft('i', [[(x, y, z) for y, z in rr(-20.6, 5.6, 9.6, 31.4, .8, 3)] for x in (46.6, 45.7)], 'frame'), .15, 2, 30), F(rr(-2, 5.6, 45.4, 31.4, .8, 3), 11.6, 10.7, 'frame', .15), bevel(loft('tray', [[(x, y, z) for y, z in ((10.8, 25.6), (6.4, 25.6), (6.4, 28.2), (6.8, 28.2), (6.8, 26.0), (10.8, 26.0))] for x in (-1, 43)], 'steel'), .06, 1, 30), hose('c', [(-1, 8.6, 26.6), (14, 8.9, 26.7), (30, 8.4, 26.6), (41, 8.8, 26.6), (43.8, 9.4, 24), (44, 9.8, 14), (44, 10, 6)], .5, 'rubber', 10, 6), hose('c', [(-1, 7.6, 26.6), (18, 7.8, 26.6), (39, 7.6, 26.6), (42.6, 8.6, 23.4), (42.8, 9.8, 15), (42.8, 10, 6)], .35, 'accent', 8, 6)]
        P += [F(rr(8, 12, 30, 22, .8, 3), 10.9, 10.3, 'dark', .1), bolt((9.4, 10.3, 13.4), (0, -1, 0), .35, .2), bolt((28.6, 10.3, 20.6), (0, -1, 0), .35, .2)]
    else:      # cupboard doors at the back
        P += [F(rr(.35, 6.0, 22.6, 31.2, .5, 3), -20.6, -22.4, 'paint', .2), F(rr(2.6, 8.4, 20.4, 28.8, .7, 3), -22.2, -22.75, 'frame', .15), F(rr(4, 9.8, 19, 27.4, .5, 3), -22.6, -22.95, 'paint', .1), F(rr(1.0, 17, 2.0, 22, .4, 3), -22.2, -23.3, 'steel', .15)]+[F(rr(6, 11.4+k*1.3, 17, 12.1+k*1.3, .3, 2), -22.9, -23.1, 'dark', .04) for k in range(5)]
        L, pl, bl, at, n = face((30, -15), (23, -22)); P += [pl(.3, 6, L-.3, 31.2, -1.4, -.1, 'paint', .2)]+[bl(L/2, z, .4) for z in (7.4, 29.8)]
    if wide: L, pl, bl, at, n = face((62, -15), (55, -22)); P += [pl(.3, 6, L-.3, 31.2, -1.4, -.1, 'paint', .2)]+[bl(L/2, z, .4) for z in (7.4, 29.8)]
    if top: t = desk(True, False); t.data.transform(Matrix.Translation((0, 0, .2))); P.append(t)
    o = join('desk_body', P); halve(o, (1, 0, 0)); return o
def reception(): return body(True, True)
def body_wide(): return body(True, False)
def body_small(): return body(False, False)
