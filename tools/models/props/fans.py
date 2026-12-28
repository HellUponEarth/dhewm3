# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Ceiling fan: grille with its motor, and the blades as a model of their own so that they can turn. Both face +x (out of the ceiling) and have the fan's axis as x.
The gaps are open and every part is closed, so light and its shadows pass between the blades."""
from kit import *
from office import rr, X, Y, Z
from washroom import disc

C = lambda r, a, x: (x, r*math.cos(a), r*math.sin(a))

def ring(r, w, x0, x1, mat, n=72, e=.1, seg=2):
    """flat ring of width w around radius r"""
    q = [(-w/2, x0), (w/2, x0), (w/2, x1), (-w/2, x1)]; bm = bmesh.new()
    vs = [[bm.verts.new(C(r+d, 2*math.pi*k/n, x)) for d, x in q] for k in range(n)]
    for k in range(n):
        for i in range(4): bm.faces.new((vs[k][i], vs[k][(i+1) % 4], vs[(k+1) % n][(i+1) % 4], vs[(k+1) % n][i]))
    return bevel(obj('ring', bm, mat), e, seg, 40)

def wire(r, x, t, mat='steel', n=72, m=8):
    """round wire bent to a ring"""
    bm = bmesh.new(); vs = [[bm.verts.new(C(r+t*math.cos(b), a, x+t*math.sin(b))) for b in [2*math.pi*j/m for j in range(m)]] for a in [2*math.pi*k/n for k in range(n)]]
    for k in range(n):
        for i in range(m): bm.faces.new((vs[k][i], vs[k][(i+1) % m], vs[(k+1) % n][(i+1) % m], vs[(k+1) % n][i]))
    return obj('wire', bm, mat)

def rod(a, b, r, mat='steel', n=8): a, b = Vector(a), Vector(b); return cyl('rod', a, b-a, r, (b-a).length, n, mat)

def centred(o, r): moved([o], Matrix.Translation((0, r, r))); return o   # a wall panel starts at the picture's corner

def housing():
    """26 across: mounting ring on the ceiling, wire grille on four arms, motor behind it"""
    P = [ring(11.95, 1.5, -.15, .55, 'frame', 96, .16, 3), ring(11.35, .5, -3, .85, 'frame', 96, .12), ring(11.62, .16, -2.6, -.9, 'dark', 96, .03, 1)]
    P += [wire(r, .95, .13) for r in (10.0, 8.6, 7.2, 5.9)]+[wire(2.55, .95, .2, 'steel', 48)]
    for k in range(4):   # arms with lugs
        a = math.pi/2*k; u = Vector((0, math.cos(a), math.sin(a))); v = Vector((0, -math.sin(a), math.cos(a))); at = lambda r, s, x: tuple(u*r+v*s+Vector((x, 0, 0)))
        P.append(bevel(loft('arm', [[at(r, s*w, x) for s, x in ((-1, .55), (1, .55), (1, 1.25), (-1, 1.25))] for r, w in ((2.2, .42), (6, .3), (11.4, .3))], 'steel'), .1, 2, 40))
        P.append(bevel(loft('lug', [[at(12.2+p, q, x) for p, q in rr(-1.3, -.85, 1.05, .85, .8, 6)] for x in (.3, 1.0)], 'steel'), .12, 2, 40)); P.append(bolt(at(12.35, 0, 1.0), X, .42, .3))
        P += [bevel(cyl('clip', at(r, 0, .72), X, .34, .72, 14, 'steel'), .08, 2) for r in (10.0, 8.6, 7.2, 5.9)]
        for j in (1, 2): b = a+j*math.pi/6; P.append(rod(C(10.0, b, .95), C(5.9, b, .95), .1))
    prof = [(2.3, -3.1), (2.75, -2.8), (2.75, -.5), (2.45, 0), (2.45, .5), (1.9, .75)]
    P.append(bevel(loft('motor', [[C(r, 2*math.pi*i/40, x) for i in range(40)] for r, x in prof], 'paint'), .06, 1, 40))
    P += [bevel(loft('fin', [[(x, r*math.cos(a)-s*math.sin(a), r*math.sin(a)+s*math.cos(a)) for r, x in ((2.6, -2.6), (3.05, -2.4), (3.05, -.8), (2.6, -.6))] for s in (-.09, .09)], 'paint'), .04, 1, 40) for a in [2*math.pi*i/20 for i in range(20)]]
    P += [disc((.7, 0, 0), X, 1.75, .5, 'steel', .12, 36), disc((1.15, 0, 0), X, .7, .25, 'dark', .08, 24)]+[bolt(C(1.25, math.pi/4+k*math.pi/2, 1.2), X, .2, .15, 'steel', 'socket') for k in range(4)]
    P.append(hose('cable', [C(2.6, .4, -1.2), C(5, .42, -.6), C(8.2, .4, .3), C(11.2, .4, -.4)], .17, 'rubber', 8, 6))
    return centred(join('fan_housing', P), 13)

def blades():
    """hub and four twisted blades that cover a third of the circle, so that a light behind them flickers through. x = 0 is the plane of the picture it replaces, everything lies behind it"""
    P = []; n = 11; S = 14
    def section(t):
        r = 2.0+9.0*t; tw = math.radians(44-22*t); c = 3.5+1.5*t-.7*t**6; q = []
        for side in (1, -1):   # upper then lower skin, cambered, blunt edges
            for i in range(S+1):
                k = i/S if side == 1 else 1-i/S
                if side == -1 and i in (0, S): continue
                h = .42*(1-t*.45)*math.sqrt(max(k, .012))*(1-k*.86)+.05; q.append(((k-.42)*c, .5*c*.16*4*k*(1-k)*.5+side*h*.5))
        a0 = .10*t*t   # swept tip
        return r, [(p*math.cos(tw)-w*math.sin(tw), p*math.sin(tw)+w*math.cos(tw)) for p, w in q], a0
    for b in range(4):
        A = math.pi/2*b; rings = []
        for i in range(n+1):
            r, q, a0 = section(i/n); rings.append([(-2.25+w, r*math.cos(A+a0+p/r*(1 if r > 4 else r/4)), r*math.sin(A+a0+p/r*(1 if r > 4 else r/4))) for p, w in q])
        P.append(loft('blade', rings, 'paint'))
        u = Vector((0, math.cos(A), math.sin(A))); P += [bolt(tuple(u*2.3+Vector((-.62, 0, 0))), X, .22, .15)]
    prof = [(1.6, -4.0), (2.5, -3.75), (2.7, -3.3), (2.7, -1.0), (2.45, -.65), (1.2, -.6)]
    P.append(bevel(loft('hub', [[C(r, 2*math.pi*i/48, x) for i in range(48)] for r, x in prof], 'steel'), .07, 2, 30)); P.append(ring(2.72, .16, -2.4, -1.9, 'dark', 48, .04, 1))
    return centred(join('fan_blades', P), 11)
