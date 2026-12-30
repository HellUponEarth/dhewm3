# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Things people carry about: cardboard boxes, fire extinguisher, data drive with its cartridge; and the arcade machine in the lounge."""
import random
from facility import *
from furniture import bent, sheet
from washroom import oval, tube, screws
from engines import tube_path, bend
from hazard import ccw
from quarters import ringed, loop

# ---- cardboard ----
def board(hx, hy, z0, z1, seed, bulge=.35, n=20, mat='paint', top=True):
    """box of cardboard: sides swell a little, corners are knocked in after the edges were rounded, so the skin stays closed"""
    rnd = random.Random(seed); c, h = (z0+z1)/2, (z1-z0)/2; H3 = Vector((hx, hy, h)); R = .22; bm = bmesh.new(); V = {}
    line = lambda w: [-w, -w+R*.45, -w+R]+[-w+R+2*(w-R)*k/n for k in range(1, n)]+[w-R, w-R*.45, w]; A = [line(w) for w in H3]; m = n+4
    def vert(i):   # one vertex per grid point of the hull, pulled onto the rounded edge
        if i not in V: p = Vector([A[k][i[k]] for k in range(3)]); q = Vector([max(-H3[k]+R, min(H3[k]-R, p[k])) for k in range(3)]); d = p-q; V[i] = bm.verts.new(q+d.normalized()*R if d.length > 1e-6 else p)
        return V[i]
    for a in range(3):
        j, k = (a+1) % 3, (a+2) % 3
        for side in (0, m):
            for u in range(m):
                for v in range(m):
                    q = []
                    for du, dv in ((0, 0), (1, 0), (1, 1), (0, 1)): i = [0, 0, 0]; i[a], i[j], i[k] = side, u+du, v+dv; q.append(vert(tuple(i)))
                    bm.faces.new(q if side else q[::-1])
    o = obj('carton', bm, mat)
    knocks = [(Vector((rnd.choice((-1, 1))*hx, rnd.choice((-1, 1))*hy, rnd.choice((-1, 1))*h)), rnd.uniform(.12, .3), rnd.uniform(1.8, 3)) for _ in range(5)]; waves = [(rnd.uniform(.15, .5), rnd.uniform(.15, .5), rnd.uniform(0, 6)) for _ in range(3)]
    for v in o.data.vertices:
        p = v.co.copy(); u = [p[k]/H3[k] for k in range(3)]; a = max(range(3), key=lambda k: abs(p[k])-H3[k]); i, k = [q for q in range(3) if q != a]; e = max(0, 1-u[i]**2)*max(0, 1-u[k]**2)
        d = e*(bulge if a < 2 else .12)+e*.09*sum(math.sin(p[i]*f+p[k]*g+w) for f, g, w in waves); r = p.copy(); r[a] += math.copysign(d, p[a])
        for q, s, w in knocks: r -= Vector([math.copysign(1, t) for t in q])*s*math.exp(-((p-q).length/w)**2)
        v.co = r+Vector((0, 0, c))
    if top: cut(o, H(rect(-hx-1, -hy-1, hx+1, hy+1), z1-.28, z1+3, mat, 0))
    return o
def carton(hx, hy, z0, z1, seed, tape=2.4, long='y'):
    """shipping box: four flaps, the outer two meet in the middle under a strip of tape"""
    if long == 'x': return moved(carton(hy, hx, z0, z1, seed, tape), Matrix.Rotation(math.pi/2, 4, 'Z'))
    rnd = random.Random(seed+7); P = [board(hx, hy, z0, z1, seed)]; lift = [rnd.uniform(.1, .38) for _ in range(2)]
    for s, l in zip((-1, 1), lift): P += [sheet(lambda u, v, s=s, l=l: ((.09+(hx-.16-.09)*(u*s+1)/2)*s, v*(hy-.1), z1-.16+l*(1-(u*s+1)/2)**2*(1-v*v*.7)+.05*math.sin(v*7+s)*(1-abs(u))), 'paint', .24, 14, 30, 0)]
    if tape:
        L = hy+3.4; turn = hy+.12   # over the seam and down both ends
        def f(u, v):
            y = v*L; x = u*tape/2; k = .05*math.sin(y*1.3+u)*(1-abs(u))
            return (x, y, z1+.1+max(lift)*(1-(y/hy)**2)*(1-.35*abs(u))+k) if abs(y) < hy-.1 else (x, math.copysign(turn+.12, y), z1-(abs(y)-hy)+.0)
        P += [sheet(f, 'lamp', .07, 4, 72, 0)]
    return P
def arrow(x, z, h, w): return ccw([(x-w*.22, z), (x+w*.22, z), (x+w*.22, z+h*.62), (x+w*.5, z+h*.62), (x, z+h), (x-w*.5, z+h*.62), (x-w*.22, z+h*.62)])
def bars(x, z, h, seed, n=16):   # bar code
    r = random.Random(seed); o = []
    for _ in range(n): w = r.choice((.12, .12, .24, .36)); o.append(rect(x, z, x+w, z+h)); x += w+r.choice((.12, .24))
    return o
WHITE, BLACK, RED, BLUE, GREEN, GREY = (.55, .54, .50), (.018, .017, .015), (.34, .035, .02), (.03, .06, .22), (.02, .10, .05), (.20, .20, .20)
def ink_of(kind):
    """what is printed on a box: (sides, outline seen from in front, linear colour)"""
    k = kind
    if k == 'parcel': return 14.1, 14.1, [('-y', rect(-12, 2.6, -5.4, 9.4), WHITE), ('+x', rect(-4, 8, 7.5, 15.5), WHITE), ('+z', rect(2.4, -6, 11.8, 6), WHITE)]+[('-y', q, BLACK) for q in bars(-11.4, 3.2, 2.6, 3, 14)]+[('+x', q, BLACK) for q in bars(-3.2, 8.7, 2.4, 4, 24)]+[('+z', q, BLACK) for q in bars(3.2, -5.2, 2.2, 5, 18)]
    if k == 'anchors': return 9.7, 7.5, [('-y+y', rect(-20, 11.7, 20, 13.7), WHITE), ('-x+x', rect(-20, 11.7, 20, 13.7), WHITE)]+[('-y+y', rr(x, z, x+6.8, z+3.7, .2, 2), WHITE) for x in (-7.6, .8) for z in (.9, 5.2)]+[('-y+y', q, BLACK) for x in (-7.6, .8) for z in (.9, 5.2) for q in (rr(x+.8, z+1.55, x+6, z+2.05, .1, 2), rr(x+(1.4 if x < 0 else 3.6), z+.7, x+(2 if x < 0 else 4.2), z+2.9, .1, 2))]+[('-x+x', rect(-6, z, 6-(z*7 % 3), z+.18), (.12, .02, .01)) for z in [1+.55*i for i in range(18) if i % 7 != 6]]
    if k == 'tall': return 18.8, 18.8, [('-x+x-y+y', arrow(x, 24, 20, 8), BLACK) for x in (-12.4, 12.4)]+[('+z', rect(4, -7, 15, 7), WHITE)]+[('+z', q, BLACK) for q in bars(5, -6, 2.4, 6, 20)]+[('-x+x', rr(-5, 52, 5, 52.6, .1, 2), RED), ('-x+x', rr(-5, 58.6, 5, 59.2, .1, 2), RED)]
    if k == 'cups': return 9.1, 7.5, [('-x+x-y+y', q, GREEN) for q in (rr(-6.4, 35.4, -1, 40, .3, 3), rr(1, 35.4, 6.4, 40, .3, 3), rr(-6.8, 17.2, 6.8, 17.9, .3, 2), rr(-6.8, 26.3, 6.8, 27, .3, 2), arrow(-4.4, 3, 6, 3), arrow(4.4, 3, 6, 3))]
    if k == 'paper': return 9.2, 13.7, [('-y+y', rect(-8.2, -7.9, 8.2, -6.9), BLUE), ('-x+x', rect(-12, -7.6, 12, -6.6), RED), ('-x+x', rect(-12, -6.3, 12, -5.9), BLUE)]+[('-y', q, GREY) for q in bars(2, -5.8, 2.2, 7, 14)]
    if k == 'archive': return 11.6, 17.1, [('-y+y', rect(-9, 4, 6, 14), WHITE), ('-x+x', rect(-13, 14.9, 13, 15.4), GREY)]+[('-y+y', q, BLACK) for q in bars(-8, 9.6, 3, 9, 22)]+[('-y+y', rr(-8, z, x, z+.4, .1, 2), RED) for z, x in ((8.2, 4), (7.2, 1), (6.2, 3))]
    if k == 'soap': return 10.1, 4.7, [('-y+y', rect(-9.4, .5, 9.4, 4.3), GREEN), ('+z', rect(-9.4, -4, 9.4, 4), GREEN)]+[('-y+y', [(7+r*math.cos(a), 1.7+r*math.sin(a)) for a, r in ((i*math.pi/12, 1.9 if i % 2 else 1.4) for i in range(24))], WHITE), ('+z', [(6.4+r*math.cos(a), -1.6+r*math.sin(a)) for a, r in ((i*math.pi/12, 2.2 if i % 2 else 1.7) for i in range(24))], WHITE)]
    if k == 'paper6': return 9.1, 14.8, [('-y+y', rect(-7, -5, 0, 1), WHITE), ('-x+x', rect(-12, -6.6, 12, -5.4), BLUE), ('-x+x', rect(-12, -5, 12, -4.6), RED)]+[('-y+y', q, BLACK) for q in bars(-6.4, -4.4, 2, 8, 15)]
def inside(q, a, b):
    import numpy as np
    on = np.zeros(len(a), bool)
    for (x0, y0), (x1, y1) in zip(q, q[1:]+q[:1]):
        if y0 != y1: on ^= ((y0 > b) != (y1 > b)) & (a < (x1-x0)*(b-y0)/(y1-y0)+x0)
    return on
def ink(kind, v, P, pc):
    """paint step of the boxes: print lies in the cardboard, not on it"""
    import numpy as np
    hx, hy, items = ink_of(kind); x, y, z = P.T; c = np.broadcast_to(np.asarray(pc, 'f4'), P.shape).copy(); ex, ey = np.abs(x)-hx, np.abs(y)-hy; fx, fy = (ex > -.25) & (ex > ey), (ey > -.25) & (ey >= ex); top = ~fx & ~fy & (z > z.max()-1.6)
    rough = .82+.18*np.sin(x*7.3+np.sin(z*5.1)*2)*np.sin(y*6.1+z*8.7)   # worn ink
    for sides, q, col in items:
        for m, tag, a, b in ((fy & (y < 0), '-y', x, z), (fy & (y > 0), '+y', -x, z), (fx & (x > 0), '+x', y, z), (fx & (x < 0), '-x', -y, z), (top, '+z', x, y)):
            if tag in sides: k = np.flatnonzero(m); k = k[inside(q, a[k], b[k])]; c[k] = np.array(col, 'f4')*rough[k, None]
    return c
def flat_top(b): return [((-b[0], -b[1], b[2]), (b[0], b[1], b[3]))]
B1, B2, B3, B5, B6, B7 = (14.3, 14.3, .7, 25.3), (9.9, 7.7, -.3, 14.4), (19.1, 19.1, .5, 71.1), (10.1, 14.6, -8.8, 8.8), (9.3, 15, -8.8, 8.3), (9.3, 7.7, 0, 44)
SB1, SB2, SB3, SB5, SB6, SB7 = map(flat_top, (B1, B2, B3, B5, B6, B7))
def box_parcel(): return join('parcel', flat(carton(14.1, 14.1, .7, 25.1, 1)))
def box_anchors(): return join('anchors', flat(carton(9.7, 7.5, -.3, 14.2, 2, 0, 'x')))
def box_tall(): return join('tall', flat(carton(18.8, 18.8, .5, 70.9, 3, 3)))
def box_cups(): return join('cups', flat(carton(9.1, 7.5, 0, 43.8, 4, 2)))
def paper_lid(hx, hy, z0, z1, seed):
    o = board(hx-.1, hy-.1, z0, z1, seed, .12, 14, 'frame', False); cut(o, H(rr(-hx+.55, -hy+.55, hx-.55, hy-.55, .2, 2), z0-3, z1-.6, 'frame', 0)); return o
def paper_box(z0, z1, zl, hx, hy, lx, ly, seed):
    b = board(hx, hy, z0, z1-.7, seed, .2, 18, 'paint', False); P = [b]
    if ly > lx: P += [F(rr(-2.4, z0+8.2, 2.4, z0+10.0, .85, 6), *sorted((s*(hy-.5), s*(hy+.24)), reverse=True), 'rubber', .05) for s in (-1, 1)]   # hand holes; a real cut leaves ragged shading on the dented side
    return P+[paper_lid(lx, ly, zl, z1, seed+3)]
def box_paper(): return join('paper', flat(paper_box(-8.8, 8.8, 3.3, 9.2, 13.7, 10.1, 14.6, 5)))
def box_paper6(): return join('paper6', flat(carton(9.1, 14.8, -8.8, 8.1, 6, 2.2)))
def box_open():
    """opened: flaps stand up and curl, packing paper inside"""
    cx, cy = .75, -.35; b = board(14.1, 14.1, .3, 24.8, 8, .25, 18, 'paint', False); cut(b, H(rect(-13.7, -13.7, 13.7, 13.7), .9, 40, 'paint', 0)); P = [b]
    for a, reach, up, w in ((0, 6.7, 12.2, 13.4), (math.pi/2, 7.0, 11.1, 13.4), (math.pi, 7.6, 11.3, 13.4), (-math.pi/2, 6.4, 12.6, 13.4)):
        f = lambda u, v, reach=reach, up=up, w=w: (13.9+reach*((u+1)/2)**1.25+.2*math.sin(v*4), v*w*(1-.02*(u+1)), 24.5+up*((u+1)/2)+.25*math.sin(v*3+u*2)*(u+1)); P += moved([sheet(f, 'paint', .26, 14, 22, .03)], Matrix.Rotation(a, 4, 'Z'))
    g = lambda u, v: (u*13.3, v*13.3, 11.5+1.9*math.sin(u*6+2*math.sin(v*5))*math.cos(v*7+u*3)+1.1*math.sin((u+v)*13)*math.sin((u-v)*9+1)+.5*math.sin(u*29+v*11)); P += [sheet(g, 'frame', .12, 46, 46, 0)]
    P += [sheet(lambda u, v: (-9+u*1.2, -14.35-.06*math.cos(u), 21+v*3+0*u), 'lamp', .07, 3, 6, 0)]
    return join('open', moved(flat(P), Matrix.Translation((cx, cy, 0))))
SB_OPEN = [((-13.4, -14.5, .3), (14.9, 13.8, 1.2)), ((-13.4, -14.5, 1), (-12.7, 13.8, 24.8)), ((14.2, -14.5, 1), (14.9, 13.8, 24.8)), ((-13.4, -14.5, 1), (14.9, -13.8, 24.8)), ((-13.4, 13.1, 1), (14.9, 13.8, 24.8))]

# ---- fire extinguisher ----
def extinguisher():
    P = [turned([(3.05, -13), (3.3, -12.85), (3.3, -12.2), (3.5, -11.9), (3.55, -11.2), (3.55, 6.6), (3.5, 7.2), (3.3, 7.9), (2.85, 8.6), (2.2, 9.1), (1.5, 9.4)], 'paint', 48), turned([(1.35, 9.2), (1.35, 9.9)], 'steel', 28), turned([(1.75, 9.75), (1.75, 10.35)], 'steel', 6)]
    P += [turned([(3.62, a), (3.72, a+.15), (3.72, b-.15), (3.62, b)], 'frame', 48) for a, b in ((-2.9, -1.5),)]+[ringed((0, 0, z), Z, 3.6, .22, 'paint', .08, 48) for z in (-11.3, 6.5)]
    # valve: body, gauge, pin with its ring and seal
    P += [H(rr(-1.05, -2.6, 1.05, 1.9, .5, 4), 10.2, 12.3, 'steel', .22, 3), disc((0, -.2, 10.1), Z, 1.2, .5, 'steel', .1)]
    P += [disc((1.0, 0, 10.9), X, .5, .8, 'steel', .1, 20), disc((1.7, 0, 10.9), X, 1.6, 1.0, 'steel', .2, 40), cyl('dial', (2.72, 0, 10.9), X, 1.32, .06, 36, 'lamp'), W([(1.0*math.cos(t), 10.9+1.0*math.sin(t)) for t in (.5, .9, 1.3, 1.7, 2.1, 2.5)]+[(.72*math.cos(t), 10.9+.72*math.sin(t)) for t in (2.5, 2.1, 1.7, 1.3, .9, .5)], 2.77, 2.83, 'accent', 0), W([(-.09, 10.75), (.09, 10.75), (.42, 11.75)], 2.8, 2.86, 'rubber', 0), disc((2.74, 0, 10.9), X, .17, .14, 'steel', .04, 14)]
    pin = (.1, 1.25, 12.0); P += [ringed((0, 1.25, 12.0), X, .2, 3.2, 'steel', .05, 14), bent('ring', [( -1.9, 1.25+.75*math.cos(t), 11.35+.75*math.sin(t)) for t in round_(18)]+[(-1.9, 2.0, 11.35), (-1.9, 1.25+.75*math.cos(.35), 11.35+.75*math.sin(.35))], .09, .02, 'steel', 8, 2), bent('seal', [(1.6, 1.25, 12), (1.9, 1.8, 11.2), (1.2, 2.3, 10.6), (.2, 2.2, 10.4)], .06, .3, 'accent', 6, 3)]
    # handles: pressed channels, the upper one is the trigger
    def channel(line, w, d, m='steel'):
        q = lambda y, z, k: [(-w*k, y, z), (-w*k*.86, y, z+d), (w*k*.86, y, z+d), (w*k, y, z)]; return bevel(loft('handle', [q(y, z, k) for y, z, k in line], m), .12, 3, 30)
    P += [channel([(-.6, 12.6, .9), (.4, 12.75, 1), (3, 13.0, 1.05), (7, 13.1, 1.05), (8.8, 13.05, 1), (9.55, 12.8, .8)], 1.08, .85), channel([(.4, 9.55, .9), (1.8, 9.6, 1), (4.6, 9.1, 1), (6.4, 8.05, .95), (7.7, 6.8, .85), (8.6, 5.9, .7)], 1.0, .55)]
    P += [W(ccw([(-.9, 11.4), (1.3, 11.4), (1.3, 13.5), (-.4, 13.6), (-.9, 13)]), *x, 'steel', .1) for x in ((-1.3, -1.02), (1.02, 1.3))]+[ringed((0, -.1, 12.9), X, .33, 2.9, 'steel', .08, 16)]
    # hose down to the horn in its clip
    P += [disc((0, -2.4, 11.2), (0, -1, 0), .75, .9, 'steel', .12, 6), tube_path(bend([(0, -3.1, 11.2), (0, -4.6, 11.4), (0, -5.75, 10.4), (0, -5.95, 6), (0, -5.95, 1.6)], 1.3, 6), .5, 'rubber', 16)]
    P += [ringed((0, -5.95, 1.4), Z, .66, 1.2, 'steel', .1, 20), turned([(.55, 1), (.6, -.6), (.75, -2.6), (.92, -4.4), (.8, -4.5), (.6, -3)], 'rubber', 28, (0, -5.95)), ringed((0, -5.95, -2.2), Z, .95, .7, 'frame', .1, 24), H(rr(-.35, -5.2, .35, -3.4, .1, 2), -2.5, -1.9, 'frame', .08)]
    P += [turned([(3.585, -.6), (3.6, -.55), (3.6, 5.75), (3.585, 5.8)], 'frame', 48)] if 0 else []
    return join('extinguisher', flat(P))
FIREEXT = [((-3.4, -3.4, -13), (3.4, 3.4, 11))]

# ---- the drive on the lab consoles, and the cartridge that goes into it ----
def drive():
    P = []; half = []; cheek = ccw([(0, 0), (0, 5.5), (-4.5, 10), (-15.5, 10), (-20, 5.5), (-20, -11), (-17, -14.2), (-15.5, -14.2), (-10, 0)])
    deep = ccw([(-1.6, 1.6), (-1.6, 4.9), (-5.1, 8.4), (-14.9, 8.4), (-18.4, 4.9), (-18.4, -10.3), (-16.6, -12), (-11.1, 1.6)])
    o = W(cheek, 7.5, 13.8, 'frame', 0); cut(o, W(deep, 13.45, 20, 'dark', 0)); half += [bevel(o, .45, 4, 25), W([(y*.96-.4, z*.94) for y, z in deep], 13.2, 13.62, 'frame', .15)]+[bolt((13.6, y, z), X, .55, .35) for y, z in ((-3.4, 4.2), (-14.6, 7.2), (-17.4, 3.6), (-17.2, -9.6), (-13.4, -5.4))]
    half += [F(rr(9.2, -9, 12.4, 3.6, .8, 4), -19.6, -20.25, 'frame', .2)]+[F(rr(9.9, -7.6+k*1.7, 11.7, -6.8+k*1.7, .35, 3), -20.1, -20.4, 'dark', .06, 1) for k in range(6)]+[F(rr(10, 2.0, 11.6, 2.9, .2, 2), -20.1, -20.42, 'lamp', .05, 1)]
    half += [bolt((10.65, -17.75, 7.75), (0, -.7071, .7071), .6, .4)]
    P = both_x(half)
    up = ccw([(-17.2, -.2), (-17.2, 4), (-14.2, 9.6), (-4, 9.6), (-1, 5), (-1, 0), (-11.7, -1.7)]); lo = ccw([(-19.8, -20.2), (-22, -16.6), (-22, -6.2), (-20, -4.1), (-13.7, -6), (-8, -6), (-13.5, -14.6)])
    a = W(up, -7.4, 7.4, 'paint', 0); cut(a, F(rr(-5, .5, 5, 3.4, .5, 3), -16.6, -30, 'dark', 0)); P += [bevel(a, .3, 3, 25)]
    P += [F(rr(-4.6+k*.95, .8, -4.1+k*.95, 3.1, .2, 2), -16.5, -17.05, 'steel', .05, 1) for k in range(10)]
    b = W(lo, -7.2, 7.2, 'paint', 0); cut(b, F(rr(-1.9, -20.4, 1.9, -15.2, .5, 3), -20.4, -40, 'dark', 0), F(rr(-3, -13.6, 3, -8.4, .4, 3), -21.75, -40, 'dark', 0)); P += [bevel(b, .3, 3, 25)]
    P += [F(rr(-2.8, -13.4, 2.8, -8.6, .3, 3), -21.6, -21.85, 'accent', .05), F(arrow(0, -12.9, 3.8, 3.6), -21.8, -21.98, 'lamp', .02, 1), F(rr(-1.3, -18.6, 1.3, -16.4, .4, 3), -20.3, -21.4, 'steel', .2)]
    P += [F(rr(s*5.6-1.1, -14, s*5.6+1.1, -8, .5, 3), -21.9, -22.45, 'frame', .15) for s in (-1, 1)]+[F(rr(s*5.6-.7, z, s*5.6+.7, z+1.2, .3, 3), -22.3, -22.75, 'dark' if z > -12 else 'steel', .1) for s in (-1, 1) for z in (-13.3, -11.6, -9.9)]
    # slot: throat, rollers and a row of contacts
    P += [W(ccw([(-19.4, -4.4), (-15, -5.6), (-2, -5.6), (-2, -.6), (-11, -1.9), (-16.6, -.4), (-16.6, -1.2), (-10.4, -2.6), (-10.4, -4.9), (-19.4, -4)]), -7.4, 7.4, 'dark', 0)]+[ringed((0, y, z), X, r, 14, 'rubber' if k else 'steel', .1, 24) for k, (y, z, r) in enumerate(((-15.6, -1.4, .55), (-14.2, -4.3, .6)))]+[F(rr(-6+k*1.02, -4.6, -5.5+k*1.02, -2.9, .1, 2), -10.2, -10.8, 'steel', .04, 1) for k in range(12)]
    P += [F(rr(-9.4, -9.6, 9.4, 4.8, .8, 3), -.4+.4, -9, 'dark', .2)]+[bolt((x, -9.5, z), (0, -1, 0), .4, .25) for x in () for z in ()]
    n = Vector((0, -5.6, 3)).normalized(); m = Matrix.Translation((0, -15.7, 6.8)) @ Matrix.Rotation(-math.atan2(3.0, 5.6), 4, 'X')   # hazard edge above the slot
    P += moved([F(rr(-6.2, -1.6, 6.2, 1.6, .3, 3), .3, -.18, 'frame', .08)]+[F(ccw([(-5.6+k*2.1, -1.2), (-4.6+k*2.1, -1.2), (-3.4+k*2.1, 1.2), (-4.4+k*2.1, 1.2)]), 0, -.28, 'accent', .02, 1) for k in range(5)], m)
    return join('drive', flat(P))
DRIVE = [((-13.8, -20, -11), (13.8, 0, 10)), ((-7.3, -22, -20.2), (7.3, -14, -6))]
def cartridge():
    out = ccw([(-7.3, 0), (-7.3, -9.8), (-4.4, -11.4), (4.4, -11.4), (7.3, -9.8), (7.3, 0), (4.8, 0), (4.8, -2), (-4.8, -2), (-4.8, 0)]); P = []
    P += [H(out, .12, 2.3, 'paint', .28, 4), H(out, -2.3, -.12, 'paint', .28, 4), H(inset(out, .25), -.2, .2, 'dark', 0)]
    P += [ringed((0, -.95, 0), X, .85, 9.8, 'steel', .1, 28)]+[ringed((x, -.95, 0), X, .97, .35, 'steel', .1, 28) for x in [-3.6+i*.8 for i in range(10)]]
    for s in (-1, 1):
        z = s*2.3; hz = lambda q, d, m, e=.05: H(q, *sorted((z-s*.15, z+s*d)), m, e, 2); P += [hz(rr(-4.4, -9.6, 4.4, -3, .5, 3), .06, 'accent'), hz(rr(-3.9, -5.7, 3.9, -3.4, .15, 2), .1, 'lamp', .02), hz([(x, y-9.2) for x, y in arrow(0, 0, 2.9, 2.8)], .1, 'lamp', .01)]+[bolt((x, y, z), (0, 0, s), .28, .14, 'steel', 'socket') for x, y in ((-6.2, -1.2), (6.2, -1.2), (-6.2, -9), (6.2, -9))]+[hz(rr(sx*5.9-.55, -7.8+k*1.1, sx*5.9+.55, -7.2+k*1.1, .2, 2), .12, 'frame') for sx in (-1, 1) for k in range(5)]
    P += [F(rr(-3.6, -1.5, 3.6, 1.5, .4, 3), -11.2, -11.6, 'accent', .08)]+[F(rr(-3.1+k*.62, -.9, -2.75+k*.62, .9, .1, 2), -11.5, -11.72, 'steel', .03, 1) for k in range(11)]+[W(rr(-8.4, -1.1, -2.4, 1.1, .35, 3), *sorted((s*7.1, s*7.48)), 'accent', .08) for s in (-1, 1)]
    return join('cartridge', flat(P))
CARTRIDGE = [((-7.3, -11.4, -2.3), (7.3, 0, 2.3))]

# ---- arcade machine; front towards -y. The game's own display, marquee and stickers stay the game's ----
def arcade():
    side = ccw([(-3, 0), (-3, 40), (-8.6, 45.4), (-7.6, 52), (-1, 53.4), (-.4, 78.2), (4.4, 81.6), (17.2, 81.6), (20, 79.2), (20, 34), (14.2, 22.5), (14.2, 11.5), (20, 6.8), (20, 0)]); half = []
    s = W(side, 15.6, 17.8, 'paint', 0); cut(s, W(inset(side, 1.3), 17.45, 30, 'dark', 0)); half += [bevel(s, .3, 3, 25)]
    from hazard import clip
    half += [W(inset(side, 1.55), 17.0, 17.55, 'frame', .08)]
    # chevrons of the side art, thin plates that follow the outline
    for k in range(7):
        z = -6+k*13.5; q = clip([(-10, z), (24, z+17), (24, z+23.5), (-10, z+6.5)], rect(-1.2, 1.8, 18.2, 77.4))
        for a in (q,):
            if len(a) >= 3:
                b = W(a, 17.4, 17.62, 'accent', 0); cut(b, W(inset(side, 1.75), 10, 30, 'accent', 0), op='INTERSECT'); half += [b]
    half += [bent('tmold', loop([(17.8, y, z) for y, z in inset(side, .25)], .4), .32, .1, 'rubber', 8, 2)]
    half += [F(rr(11, 0, 14.8, 38.6, .6, 3), -2.6, -8.5, 'frame', .3), F(rr(11.7, 2, 14.1, 6, .3, 3), -8.4, -8.75, 'steel', .12)]+[bolt((12.9, -8.5, z), (0, -1, 0), .5, .35) for z in (9, 34)]
    half += [H(rr(12, -7.6, 16.8, -3.4, 1, 3), 0, .6, 'rubber', .15), bolt((17.6, 12, 73), X, .6, .4), bolt((17.6, 17, 38), X, .6, .4), bolt((17.6, 10, 4), X, .6, .4)]
    # screen hood
    half += [W(rr(-5.6, 53.8, .2, 77.6, .6, 3), 15.6, 18.2, 'frame', .35, 3)]
    P = both_x(half)
    core = W(ccw([(-1.5, .5), (-1.5, 38), (-7.8, 45.4), (-6.6, 51), (0, 52), (.6, 78.4), (5, 80.8), (17, 80.8), (19.2, 78.8), (19.2, 34.3), (13.4, 22.7), (13.4, 11.3), (19.2, 6.4), (19.2, .5)]), -15.7, 15.7, 'dark', .2); P += [core]
    # kick panel with the coin door
    P += [F(rr(-11.2, .6, 11.2, 38, .5, 3), -1.4, -2.7, 'dark', .15), F(rr(-6.2, 12.4, 6.2, 31, .8, 4), -2.5, -3.3, 'frame', .2)]
    d = F(rr(-5.4, 13.2, 5.4, 30.2, .6, 4), -3.1, -3.9, 'steel', 0); cut(d, *[F(rr(x-1.7, 20.4, x+1.7, 28.4, .4, 3), -3.55, -9, 'dark', 0) for x in (-2.6, 2.6)], F(rr(-3.6, 14.4, 3.6, 18.2, .4, 3), -3.4, -9, 'dark', 0)); P += [bevel(d, .12, 3, 30)]
    for x in (-2.6, 2.6): P += [F(rr(x-1.2, 24.6, x+1.2, 27.8, .25, 3), -3.4, -4.15, 'accent', .1), F(rr(x-.12, 25.2, x+.12, 27.2, .06, 1), -4.1, -4.2, 'rubber', 0), F(rr(x-1.1, 21.1, x+1.1, 23.6, .3, 3), -3.4, -3.75, 'steel', .08), F(rr(x-.75, 21.4, x+.75, 22.7, .2, 2), -3.7, -3.8, 'dark', .02, 1)]
    P += [disc((0, -3.8, 19.4), (0, -1, 0), .62, .45, 'steel', .1, 24), F(rr(-.08, 19.1, .08, 19.7, .03, 1), -4.2, -4.28, 'rubber', 0), F(rr(-3.2, 14.8, 3.2, 17.8, .3, 3), -3.3, -3.6, 'dark', .1)]+[bolt((x, -3.3, z), (0, -1, 0), .32, .22, 'steel', 'socket') for x in (-5.8, 5.8) for z in (13.2, 21.8, 30.2)]
    P += [F(rr(-9.4+k*1.3, 4, -8.7+k*1.3, 9.4, .3, 3), -2.6, -2.9, 'rubber', .06, 1) for k in range(15)]
    # control deck: wedge with a rubber lip; slope runs from z 47.6 (y -19.2) to 52 (y -7)
    deck = ccw([(-8, 43.2), (-14.2, 43.2), (-18, 42.8), (-19.2, 43.5), (-19.2, 47.2), (-18.4, 47.9), (-7, 52), (-6.5, 46)]); P += [W(deck, -14.75, 14.75, 'paint', .35, 4), bent('lip', [(-14.9, -19.0, 47.5), (14.9, -19.0, 47.5)], .42, .1, 'rubber', 14)]
    S = Matrix.Translation((0, -18.6, 47.83)) @ Matrix.Rotation(math.atan2(4.1, 11.4), 4, 'X'); D = []   # x across, y up the slope
    D += [H(rr(-13.6, .8, 13.6, 11, .8, 4), -.2, .14, 'dark', .08)]+[bolt((x, y, .14), Z, .3, .14, 'steel', 'socket') for x in (-12.8, 12.8) for y in (1.6, 10.2)]
    D += [disc((-7.8, 5.6, .1), Z, 1.7, .22, 'rubber', .08, 36), cyl('stick', (-7.8, 5.6, .2), Z, .32, 4.2, 18, 'steel'), bevel(loft('ball', [[(-7.8+1.05*math.sin(t)*math.cos(a), 5.6+1.05*math.sin(t)*math.sin(a), 5.0-1.05*math.cos(t)) for a in round_(26)] for t in [.18+i*(math.pi-.36)/12 for i in range(13)]], 'accent'), .01, 1, 80)]
    for i, (x, y, m) in enumerate([(x, y, m) for x, col in ((3, ('accent', 'paint')), (6.2, ('lamp', 'accent')), (9.4, ('paint', 'lamp'))) for y, m in zip((3.4+.25*(x-3), 6.7+.25*(x-3)), col)]+[(-1.4, 8.8, 'steel'), (.9, 8.8, 'steel')]):
        r = 1.15 if i < 6 else .75; D += [ringed((x, y, .22), Z, r+.28, .3, 'rubber', .08, 32), disc((x, y, .3), Z, r, .62, m, .18, 32), disc((x, y, .86), Z, r*.72, .1, m, .04, 28)]
    P += moved(D, S)
    # display: hood frame round the game's screen (y -7.1, z 55.3 to 75.7, x +-15.4)
    fr = F(rr(-18.0, 52.6, 18.0, 78.4, 1, 4), -.4, -8.2, 'frame', 0); cut(fr, F(rect(-15.35, 55.35, 15.35, 75.65), -6.3, -20, 'dark', 0)); P += [bevel(fr, .4, 4, 30), F(rect(-15.4, 55.3, 15.4, 75.7), -6.2, -6.75, 'screen', 0)]
    P += [bolt((x, -8.2, z), (0, -1, 0), .4, .22, 'steel', 'socket') for x in (-16.8, 0, 16.8) for z in (53.8, 77.2)]
    # marquee box with lamp hood, speaker slots below
    q = ccw([(-10.7, 80.6), (-10.7, 90.6), (-6.3, 90.6), (4.8, 82), (4.8, 80), (-.4, 78.0), (-8.0, 78.0)]); m = W(q, -14.9, 14.9, 'frame', 0); cut(m, F(rr(-12.7, 81.7, 12.7, 89.8, .2, 2), -10.2, -20, 'dark', 0)); P += [bevel(m, .4, 4, 25), F(rect(-12.6, 81.8, 12.6, 89.7), -10.1, -10.6, 'lamp', 0)]
    P += [W(ccw([(-11.2, 80.4), (-11.2, 91), (-6.2, 91), (5.2, 82.2), (5.2, 79.8), (-.4, 77.6), (-8.4, 77.6)]), *sorted((s*14.7, s*15.8)), 'paint', .3, 3) for s in (-1, 1)]
    n = math.atan2(2.6, 2.7); G = Matrix.Translation((0, -9.35, 79.3)) @ Matrix.Rotation(n*0+.8, 4, 'X'); P += moved([F(rr(s*8-4.5+k*1.5, -.9, s*8-3.8+k*1.5, .9, .3, 3), .3, -.12, 'rubber', .04, 1) for s in (-1, 1) for k in range(7)], G)
    # back: service door, louvres, plinth with the mains lead
    B = lambda q, y0, y1, m, e=.2: F([(-a, b) for a, b in q][::-1], y1, y0, m, e, 3)
    P += [B(rr(-13.6, 37, 13.6, 77, 1.4, 4), 19, 19.9, 'frame'), B(rr(-12, 38.6, 12, 75.4, 1, 4), 19.7, 20.15, 'dark')]+[B(rr(-9, 66+k*1.7, 9, 67+k*1.7, .4, 3), 20.0, 20.4, 'frame', .08) for k in range(5)]+[ringed((0, 20.3, 42), Y, .9, .5, 'steel', .1, 24)]+[bolt((x, 19.9, z), Y, .45, .3) for x in (-12.9, 12.9) for z in (38, 57, 76)]
    P += [B(rr(-13, 12.6+k*2.1, 13, 13.8+k*2.1, .5, 3), 13.2, 14.1, 'frame', .15) for k in range(5)]+[B(rr(-14.6, 1, 14.6, 6, .8, 3), 19, 20.1, 'frame'), ringed((9, 20.2, 3.5), Y, .8, .6, 'rubber', .1, 20)]
    P += [H(rr(-15.4, -1, 15.4, 19.6, 1, 3), 0, .7, 'rubber', .15)]
    return join('arcade', flat(P))
ARCADE = [((-17.8, -3, 0), (17.8, 20, 81.6)), ((-14.8, -8.5, 0), (14.8, -3, 53)), ((-14.8, -19.2, 42.8), (14.8, -8.5, 51.5)), ((-18, -8.2, 52.6), (18, -3, 78.4)), ((-14.8, -10.7, 78.4), (14.8, 0, 90.6))]
def arcade_art():   # the game's own pictures, where the original has them
    A = 'models/mapobjects/arcade_machine/arcade_'; U = lambda a, b: ((0, a), (1, a), (1, b), (0, b))
    yield ('textures/common/entitygui', (-15.39, -7.1, 55.32), (15.39, -7.1, 55.32), (15.39, -7.1, 75.68), (-15.39, -7.1, 75.68), U(0, 1))
    yield (A+'logo', (-12.5, -10.75, 81.89), (12.5, -10.75, 81.89), (12.5, -10.75, 89.61), (-12.5, -10.75, 89.61), U(0, 1))
    yield (A+'decal1', (-10.27, -7.21, 55.4), (10.27, -7.21, 55.4), (10.27, -7.21, 59.14), (-10.27, -7.21, 59.14), U(0, 1))
    yield (A+'decal2', (14.95, -16.95, 44.49), (14.95, -7.9, 47.3), (14.95, -8.47, 49.11), (14.95, -17.53, 46.3), U(.15, .85))
    yield (A+'decal2', (-14.95, -7.9, 47.3), (-14.95, -16.95, 44.49), (-14.95, -17.53, 46.3), (-14.95, -8.47, 49.11), U(.15, .85))
