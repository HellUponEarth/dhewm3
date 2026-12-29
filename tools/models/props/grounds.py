# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Caves, hell and the CPU complex: forged bars, wax candles, loose rocks, a stone block, cave brace and floor tile, machine wall."""
from kit import *
from office import rr, X, Y, Z
from washroom import disc, tube
from airlock import bolt
from station import F, H, W, round_, turned
from facility import rod, flat, both_x
import numpy as np
from skin import fbm, noise

# ---- rock ----
def boulder(lo, hi, seed, flatness=.62, n=112, m=64):
    """loose stone that fills the box lo..hi: a ball cut by a few planes, then roughened"""
    lo, hi = np.array(lo, 'f8'), np.array(hi, 'f8'); g = np.random.default_rng(seed); a = np.arange(n)/n*2*np.pi; b = np.linspace(-np.pi/2+.03, np.pi/2-.03, m)
    D = np.stack([np.cos(b)[:, None]*np.cos(a), np.cos(b)[:, None]*np.sin(a), np.repeat(np.sin(b)[:, None], n, 1)], -1).reshape(-1, 3); r = 1.12/(np.abs(D)**5).sum(1)**.2   # between a ball and a box
    for v in g.normal(size=(15, 3)): v /= np.linalg.norm(v); d = D@v; w = np.where(d > .05, g.uniform(flatness, .98)/np.maximum(d, .05), 9); r = -np.log(np.exp(-r*26)+np.exp(-w*26))/26   # soft minimum = worn edges
    Q = D.astype('f4')+seed; crag = 1-np.abs(2*fbm(Q, 2.4, 3)-1); r = r*(1+.16*(fbm(Q, 2.2, 5, 0, .6)-.5)+.11*(crag-.8)+.05*(fbm(Q, 9., 3)-.5)); P = D*r[:, None]; P = (P-P.min(0))/np.ptp(P, 0)*(hi-lo)+lo
    return loft('rock', [[tuple(p) for p in q] for q in P.reshape(m, n, 3)], 'paint')
def rock1(): return join('rock1', [boulder((-11.8, -8.6, -6.4), (10, 12.1, 6.6), 3)])
def rock2(): return join('rock2', [boulder((-18.1, -23.3, -16.8), (18.1, 34.5, 13.4), 11)])
def rock3(): return join('rock3', [boulder((-27.8, -36, -31.1), (34.5, 43, 27.4), 5, n=128, m=72)])
def rock5(): return join('rock5', [boulder((-30.5, -22, -19), (6, 13, 19), 8), boulder((-3, -19.5, -15), (30.5, 22, 16), 21)])
def rock6(): return join('rock6', [boulder((-18.8, -10.6, -16.4), (14.1, 12.2, 15.1), 14)])
def octagon(x0, y0, x1, y1, c): return [(x0+c, y0), (x1-c, y0), (x1, y0+c), (x1, y1-c), (x1-c, y1), (x0+c, y1), (x0, y1-c), (x0, y0+c)]
ROCK1 = [('column', octagon(-10.6, -7.4, 8.8, 10.8, 5), -5.6, 5.8)]; ROCK2 = [('column', octagon(-16, -21, 16, 32, 10), -14.6, 11.4)]; ROCK3 = [('column', octagon(-25, -33, 31, 40, 15), -28, 24)]
ROCK5 = [('column', octagon(-28, -20, 28, 19, 10), -16, 15)]; ROCK6 = [('column', octagon(-17, -9.4, 12.6, 11, 6), -14.4, 13)]
def block():
    """dressed stone 30 x 64 x 32, chipped edges; the faces stay inside the original so that rows of blocks fit"""
    half = np.array([15, 32, 16.]); r = 1.3; ex = np.linspace(-15, 15, 16)[:-1]; ey = np.linspace(-32, 32, 33)[:-1]; out = np.array([(x, -32) for x in ex]+[(15, y) for y in ey]+[(-x, 32) for x in ex]+[(-15, -y) for y in ey]); z = np.linspace(-16, 16, 17)
    B = [np.c_[out*f, np.full(len(out), -16.)] for f in (.03, .16, .32, .48, .64, .8, .92)]+[np.c_[out, np.full(len(out), k)] for k in z]+[np.c_[out*f, np.full(len(out), 16.)] for f in (.92, .8, .64, .48, .32, .16, .03)]; P = np.stack(B); core = np.clip(P, -(half-r), half-r); n = P-core; n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6); P = core+n*r
    q = P.reshape(-1, 3).astype('f4'); near = np.sort(half-np.abs(q), 1)[:, 1]; d = 1.0*np.clip(fbm(q, .16, 4, 9)-.38, 0, 1)+np.clip(1-near/3.6, 0, 1)**1.4*np.clip(fbm(q, .22, 3, 33)-.32, 0, 1)*4.4
    P = P-n*d.reshape(P.shape[:2])[..., None]+np.array([0, 0, 16]); return join('cbrick', [loft('block', [[tuple(p) for p in k] for k in P], 'paint')])

# ---- forged iron ----
def bar(path, w=1.62, seed=0):
    """square iron along a bent path, hammered and a little eaten away"""
    q = [Vector(p) for p in path]; pts = []; s = 0
    for i, (a, b) in enumerate(zip(q, q[1:])):
        n = max(2, round((b-a).length/2.4)); pts += [a.lerp(b, k/n) for k in range(n)]
    pts.append(q[-1])
    for _ in range(3): pts = [pts[0]]+[(a+b*2+c)/4 for a, b, c in zip(pts, pts[1:], pts[2:])]+[pts[-1]]   # round the bends
    rings = []; prof = [(-1, -.55), (-1, .55), (-.55, 1), (.55, 1), (1, .55), (1, -.55), (.55, -1), (-.55, -1)]
    for i, p in enumerate(pts):
        t = (pts[min(i+1, len(pts)-1)]-pts[max(i-1, 0)]).normalized(); u = Vector((1, 0, 0)); u = (u-t*u.dot(t)).normalized(); v = t.cross(u); P = np.array([p+u*a*w+v*b*w for a, b in prof], 'f4'); k = 1-.24*np.clip(fbm(P+seed, .55, 3)-.42, 0, 1)*2.4-.05*noise(P+seed, 1.9)
        rings.append([tuple(p+(u*a+v*b)*w*float(j)) for (a, b), j in zip(prof, k)])
    return loft('bar', rings, 'paint')
def grille(paths, z=46.1, seed=0):
    P = [bar(p, seed=seed+7*i) for i, p in enumerate(paths)]
    def at(p, z):
        for a, b in zip(p, p[1:]):
            if a[2] <= z <= b[2]: return Vector(a).lerp(Vector(b), (z-a[2])/(b[2]-a[2]))
    k = [at(p, z) for p in paths]
    for a, b in zip(k, k[1:]):
        d = (b-a).normalized(); P.append(bar([a, a.lerp(b, .5)+Vector((0, 0, -.15)), b], .72, seed+50))
    for i, c in enumerate(k):   # riveted collars where the cross bar goes through, one more near the foot
        for h in (c, at(paths[i], 9)):
            P.append(bevel(loft('collar', [[(h.x+x, h.y+y, h.z+dz) for x, y in ((-2.2, -2.2), (2.2, -2.2), (2.2, 2.2), (-2.2, 2.2))] for dz in (-1.9, 1.9)], 'frame'), .4, 3, 30)); P += [bolt((h.x, h.y+s*2.2, h.z), (0, s, 0), .8, .4, 'frame') for s in (-1, 1)]
    return join('bars', P)
S3 = (-18, 0, 18)
def bars(): return grille([[(x, 0, 0), (x, 0, 172)] for x in S3])
def bent1(): return grille([[(-18, 0, 0), (-18, 0, 30), (-18, 9.6, 84.6), (-21.5, 5.3, 116.4), (-20, -5.1, 147.5)], [(0, 0, 0), (0, -1.5, 20), (0, 9.6, 84.4), (4, 8.8, 115.8), (3, .4, 171)], [(18, 0, 0), (18, .5, 32.7), (22, 7.6, 74), (23.5, 9, 118.5), (20, 2.8, 156.4)]], seed=3)
def bent2(): return grille([[(-18, 0, 0), (-18, .5, 32.7), (-18.4, 6.8, 66), (-23.9, 10.9, 96.8), (-21, 8.7, 129.4)], [(0, 0, 0), (-2, 1.5, 20), (0, -7.6, 67.4), (4, -8.8, 115.8), (3, -.4, 171)], [(18, 0, 0), (17.3, .5, 32.7), (19.4, 6.5, 47.3), (19.4, 15.2, 66.2), (11.4, 20.8, 103.5)]], 46.1, 13)
def bent3(): return grille([[(-18, 0, 0), (-16.5, 1, 32.6), (-17.7, 10, 65), (-11.6, 13.6, 96.4), (-.3, 11.4, 127.2)], [(0, 0, 0), (-5.6, 2.5, 32.6), (-8.5, 9.3, 60.4), (-6, 11.2, 81), (-6.5, 8.9, 101.5), (-4.9, 15.8, 157.9)], [(18, 0, 0), (19.2, 5.4, 32.6), (21.8, 16.5, 73), (14.7, 21, 116.8)]], 45, 29)
BARS = [((-20, -2, 0), (20, 2, 172))]; BENT = [((-20, -2, 0), (20, 4, 50)), ((-24, -4, 50), (24, 12, 130))]

# ---- black wax candles ----
def candle(r, h, seed, drips=9, lean=.0, broken=1.6, wick=(0, 1.4)):
    """burnt down candle: uneven rim, hollow with the wick, runs of wax down the outside"""
    g = np.random.default_rng(seed); n, m = 128, 72; a = np.arange(n)/n*2*np.pi; c = np.array([0, 1.4]); rim = np.zeros(n); ridge = np.zeros((m, n)); t = np.linspace(0, 1, m)
    for k in range(1, 5): rim += np.cos(k*a+g.uniform(0, 6.3))*g.uniform(.25, .6)/k
    rim = rim/np.abs(rim).max()*broken
    for _ in range(drips):
        w, end, at, hi = g.uniform(.09, .19), g.uniform(0, .72), g.uniform(0, 6.3), g.uniform(.3, .62); wob = .10*np.sin(t*g.uniform(3, 9)+g.uniform(0, 6)); d = np.abs((a[None, :]-at-wob[:, None]+np.pi) % (2*np.pi)-np.pi)/w
        run = 1/(1+np.exp(-(t-end)*46)); bulb = .42*np.exp(-((t-end-.05)/.05)**2); ridge = np.maximum(ridge, np.exp(-d**2)*hi*(run*.8+bulb)[:, None])
    R = r*(1+.10*(1-t)**6+.03*np.sin(t*5+seed))[:, None]+ridge*r*.23; q = np.stack([np.repeat(np.cos(a)[None], m, 0)*3, np.repeat(np.sin(a)[None], m, 0)*3, np.repeat(t[:, None]*h*.3, n, 1)], -1).reshape(-1, 3).astype('f4'); R += (fbm(q+seed, .8, 3)-.5).reshape(m, n)*r*.16
    zt = 1.0+t[:, None]*(h+rim*1.0-1.0); rings = [[(c[0]+R[i, j]*math.cos(a[j])+lean*t[i], c[1]+R[i, j]*math.sin(a[j]), zt[i, j]) for j in range(n)] for i in range(m)]; top = R[-1]
    for f, dz in ((.95, .22), (.86, .16), (.76, -.35), (.62, -1.1), (.42, -1.55), (.2, -1.65), (.03, -1.6)): u = rim*f**1.5; rings.append([(c[0]+top[j]*f*math.cos(a[j])+lean, c[1]+top[j]*f*math.sin(a[j]), h+u[j]+dz) for j in range(n)])
    foot = [[(x, y, z) for x, y, z in rings[0]]]; o = loft('candle', rings, 'paint'); wx, wy = wick
    return join('candle', [o, tube('wick', [(wx, wy, h-1.9), (wx+.1, wy, h-.8), (wx+.35, wy+.1, h+.1), (wx+.75, wy+.1, h+.9)], .2, 'rubber', .3, 10), bevel(cyl('ember', (wx+.62, wy+.1, h+.62), (.6, 0, 1), .23, .5, 12, 'lamp'), .06, 2)])
def candle_a(): return candle(4.7, 14.0, 4, 10, broken=1.3, wick=(-.2, 1.1))
def candle_b(): return candle(5.0, 12.9, 9, 11, broken=1.5, wick=(-.6, 1.1))
def candle_c(): return candle(4.7, 13.8, 17, 9, broken=2.0, wick=(-1.1, .5))
def candle_d(): return candle(4.6, 26.8, 23, 8, broken=.6, wick=(-.2, 1.4))
CANDLE = lambda h: [((-4.4, -3, 1), (4.4, 5.8, h))]
CANDLE_A, CANDLE_B, CANDLE_C, CANDLE_D = CANDLE(14), CANDLE(14), CANDLE(16), CANDLE(27.6)

# ---- caverns: rusty cross brace 112 x 128, 2 thick, and the hexagonal floor tile ----
def cavern_cross():
    P = [F(rect(-56, z0, 56, z1), -.35, .35, 'frame', .08) for z0, z1 in ((57, 64), (-64, -57))]
    for s in (-1, 1): P += [F(rect(-56, s*57.0-(.0 if s > 0 else .9), 56, s*57.0+(.9 if s > 0 else 0)), -1, 1, 'frame', .15), F(rect(-56, min(s*63.1, s*64), 56, max(s*63.1, s*64)), -1, 1, 'frame', .15)]
    def limb(a, b, w, y0, y1, m='frame', e=.12): a, b = Vector(a), Vector(b); n = (b-a).normalized(); k = Vector((-n.y, n.x))*w/2; return F([tuple(a+k), tuple(b+k), tuple(b-k), tuple(a-k)][::-1], y0, y1, m, e)
    for s, y in ((1, -.55), (-1, .55)):
        a, b = Vector((-s*48, -53.5)), Vector((s*48, 53.5)); n = (b-a).normalized(); k = Vector((-n.y, n.x)); P += [limb(a, b, 4.4, y-.4, y+.4)]+[limb(a+k*o, b+k*o, .7, min(y, y+math.copysign(1.1, y))-(0 if y > 0 else 0), max(y, y+math.copysign(1.1, y)), e=.1) for o in (-1.9, 1.9)]
    P += [disc((0, y0, 0), (0, d, 0), 6.2, .5, 'paint', .15, 8) for y0, d in ((-.95, -1), (.95, 1))]+[bolt((3.6*math.cos(t), d*1.45, 3.6*math.sin(t)), (0, d, 0), .75, .45) for t in round_(4, .785) for d in (-1, 1)]
    for sx in (-1, 1):
        for sz in (-1, 1):
            q = [(sx*x, sz*z) for x, z in ((55.6, 63.6), (55.6, 50.4), (50, 47.4), (41.6, 51.4), (38, 57.6), (38, 63.6))]; q = q if sx*sz < 0 else q[::-1]; q = q[::-1] if sum(a[0]*b[1]-b[0]*a[1] for a, b in zip(q, q[1:]+q[:1])) < 0 else q
            for d in (-1, 1): P += [F(q, *sorted((d*.95, d*1.45)), 'paint', .12)]+[bolt((sx*x, d*1.45, sz*z), (0, d, 0), .8, .5) for x, z in ((53, 60.4), (47, 60.4), (41, 60.4), (53, 54), (47.4, 53))]
    P += [bolt((x, d*.35, z), (0, d, 0), .55, .3) for x in range(-30, 31, 12) for z in (-60.4, 60.4) for d in (-1, 1)]
    return join('cavcross', P)
CROSS = [((-56, -1, 50), (56, 1, 64)), ((-56, -1, -64), (56, 1, -50)), ('slab', [(-50, -50), (-43, -50), (50, 50), (43, 50)], -1, 1), ('slab', [(43, -50), (50, -50), (-43, 50), (-50, 50)], -1, 1)]
HEX = [(0, -42), (32, -21), (32, 21), (0, 42), (-32, 21), (-32, -21)]
def hextile():
    P = [H(HEX, -1.9, 1.25, 'frame', .35, 3)]; rim = H(inset(HEX, 1.1), .8, 1.95, 'paint', 0); cut(rim, H(inset(HEX, 7), 0, 9, 'dark', 0)); P.append(bevel(rim, .3, 3, 30)); I = inset(HEX, 7.4)
    ribs = []
    for k in range(-22, 23):   # slanted tread
        a = Vector((math.cos(.46), math.sin(.46))); n = Vector((-a.y, a.x)); c = n*(k*2.3); t0, t1 = -99, 99
        for p, q in zip(I, I[1:]+I[:1]):
            p, q = Vector(p), Vector(q); e = (q-p).normalized(); m = Vector((-e.y, e.x)); den = a.dot(m); num = (p-c).dot(m)
            if abs(den) > 1e-6: t0, t1 = (max(t0, num/den), t1) if den > 0 else (t0, min(t1, num/den))
        if t1-t0 > 3: u, v = c+a*(t0+.5), c+a*(t1-.5); ribs.append(H([tuple(u-n*.55), tuple(v-n*.55), tuple(v+n*.55), tuple(u+n*.55)], 1.0, 1.85, 'rubber', .22, 2))
    P += ribs+[bolt((x*.9, y*.9, 1.95), Z, 1.0, .02+.25, 'steel', 'socket') for x, y in HEX]
    for (xa, ya), (xb, yb) in zip(HEX, HEX[1:]+HEX[:1]): d = Vector((xb-xa, yb-ya)).normalized(); m = Vector((xa+xb, ya+yb))/2*.955; n = Vector((-d.y, d.x)); P.append(H([tuple(m-d*3-n*1), tuple(m+d*3-n*1), tuple(m+d*3+n*1), tuple(m-d*3+n*1)], 1.7, 2.0, 'dark', .1, 1))
    return join('cavhextile', P)
HEXTILE = [('column', HEX, -2, 2)]

# ---- CPU complex: edge trim and the machine wall ----
def trim():
    """128 high edge strip, 16 wide, with two raised cheeks at x = 0"""
    P = []; half = [F([(0, 0), (16, 0), (16, 64), (0, 64), (0, 54.6), (8.2, 49.6), (8.2, 14.4), (0, 9.4)], 0, -.95, 'dark', 0)]
    q = [(0, 1), (16, 1), (16, 63.8), (0, 63.8), (0, 55), (8.6, 49.8), (8.6, 14.2), (0, 9)]; face = F(q, -.5, -1.3, 'paint', 0); cut(face, F(rr(10.6, 12, 14, 52, 1), -1, -9, 'dark', 0), F(rr(3, 58.4, 13, 60, .6), -1, -9, 'dark', 0), F(rr(3, 3.4, 13, 5, .6), -1, -9, 'dark', 0)); half.append(bevel(face, .16, 3, 30))
    half += [F(rr(11.2, 13.4+k*4.7, 13.4, 16.8+k*4.7, .4), -.8, -1.2, 'frame', .1, 1) for k in range(8)]+[bolt((x, -1.3, z), (0, -1, 0), .5, .25, 'steel', 'socket') for x, z in ((14.6, 9), (14.6, 56), (9.6, 9), (9.6, 56))]
    # cheek: pressed trough that rises to y 3.8 at x = 0
    sect = lambda k: [(0, 3.75-k), (1.6, 3.5-k), (7.7, .1-k), (7.7, -.95), (0, -.95)]; c = loft('cheek', [[(x, max(y, -.95), z) for x, y in sect(k)] for z, k in ((9.4, 4.4), (14.4, 0), (49.6, 0), (54.6, 4.4))], 'paint'); inner = loft('in', [[(-1, -3, z), (-1, 2.7-k, z), (1.3, 2.5-k, z), (6.9, -.7, z), (6.9, -3, z)] for z, k in ((12.4, 3.0), (15.6, 0), (48.4, 0), (51.6, 3.0))], 'dark'); cut(c, inner); half.append(bevel(c, .15, 2, 30))
    half += [bevel(loft('slat', [[(.2, y+1.2, z+d), (.2, y+2.3, z+d), (1.2, y+2.1, z+d), (6.7, -.8+y*0, z+d), (6.0, -1.0, z+d)] for d in (0, .9)], 'frame'), .1, 1, 30) for y in (0,) for z in np.arange(18, 47, 3.2)]
    half += [bevel(loft('rib', [[(x, y+.35, z+dz) for x, y in ((.4, 3.4), (1.7, 3.35), (7.2, .3), (6.6, -.5), (.4, 2.6))] for dz in (0, 1.3)], 'frame'), .12, 2, 30) for z in (22, 31.4, 40.8)]
    q = flat(half); return join('trim', P+q+moved([link(bpy.data.objects.new('t', o.data.copy())) for o in q], Matrix.Scale(-1, 4, Z)))
TRIM = [('column', [(0, -1.3), (16, -1.3), (16, 0), (0, 3.6)], -64, 64)]

def maze():
    """64 x 20 x 128 machine wall: hood with louvres on top, ribbed belly, column with a boot, two finned coolers at the foot"""
    P = [F(rect(-31.6, -63, 31.4, 64.2), 0, -1.6, 'frame', .2)]; h = []
    # backing: side frames with clamps, corner plates
    h += [bevel(F([(24.6, -62), (31.2, -62), (31.2, 36), (28.8, 40), (24.6, 40)], -1, -3.4, 'frame', 0), .3, 3)]+[F(rr(25.6, z, 30.6, z+9, .8), -3.2, -4.8, 'paint', .3, 3) for z in (-60, -48, -36, -24, 2, 14, 26)]+[bolt((x, -4.8, z+4.5), (0, -1, 0), .7, .4) for x in (27, 29.4) for z in (-60, -48, -36, -24, 2, 14, 26)]
    h += [bevel(cyl('pipe', (25.0, -4.6, -62), Z, 1.1, 96, 20, 'steel'), .1, 1), bevel(cyl('pipe', (22.4, -4.0, -62), Z, .8, 98, 16, 'rubber'), .1, 1)]+[H(rr(20.8, -5.9, 27, -2, .5), z, z+1.6, 'frame', .2) for z in (-14, -3, 9, 22, 33)]
    h += [F([(18, 57.6), (30.6, 57.6), (30.6, 63.4), (6, 63.4)], -1.2, -2.2, 'paint', .15)]+[bolt((x, -2.2, z), (0, -1, 0), .7, .4) for x, z in ((28.6, 61), (22, 61), (28.6, 59.2))]
    # hood: bow across the top
    arc = lambda r, zc, a0, a1, n=20: [(r*math.sin(a0+(a1-a0)*k/n), zc+r*math.cos(a0+(a1-a0)*k/n)) for k in range(n+1)]
    up = [(29.2, 44), (28.8, 52), (26, 58), (19, 61.6), (0, 63.2)]; lowr = [(0, 52.6), (12, 51.4), (22, 48.4), (26, 43.6)]; bow = up+[(-x, z) for x, z in up[-2::-1]]+[(-x, z) for x, z in lowr[::-1]]+lowr[1:]
    b = F(bow[::-1] if sum(p[0]*q[1]-q[0]*p[1] for p, q in zip(bow, bow[1:]+bow[:1])) < 0 else bow, -1.2, -6.6, 'accent', 0); cut(b, *[bevel(cyl('c', (s*x, -5.2, z), (0, -1, 0), r, 4, 28, 'dark'), .01, 1) for s in (-1, 1) for x, z, r in ((19.6, 56.4, 2.1), (25.9, 48.4, 1.4))]); P.append(bevel(b, .7, 5, 25))
    h += [bevel(cyl('stud', (19.6, -4.6, 56.4), (0, -1, 0), 1.4, 1.2, 6, 'steel'), .15, 1), bevel(cyl('stud', (25.9, -4.6, 48.4), (0, -1, 0), .9, 1.2, 6, 'steel'), .12, 1)]+[F(rr(x-1.3, z-2.6, x+1.3, z+1.4, .6), -2.4, -5.4, 'frame', .3, 3) for x, z in ((5.4, 51.4), (13.6, 50), (20.6, 47.4))]
    # instrument panel under the hood
    pan = [(-26, 34.4), (26, 34.4), (27.2, 38), (25.4, 44), (14, 48.8), (0, 50), (-14, 48.8), (-25.4, 44), (-27.2, 38)]; p = F(pan, -1.2, -3.8, 'paint', 0); cut(p, F(rr(-5, 38, 5, 47, 1), -3, -9, 'dark', 0), F(rr(-20, 39, -9, 46, .8), -3.1, -9, 'dark', 0), F(rr(9, 39, 20, 46, .8), -3.1, -9, 'dark', 0)); P.append(bevel(p, .4, 3, 30)); P += [F(rr(-4, 39+k*2.6, 4, 40.6+k*2.6, .4), -2.8, -3.6, 'steel', .15) for k in range(3)]
    h += [F(rr(10.2+k*2.5, z, 11.8+k*2.5, z+1.2, .2, 2), -3, -3.5, 'lamp', .06, 1) for z in (40.4, 43.4) for k in range(4) if (k+int(z)) % 3]
    # shoulders: domes and stub pins
    h += [bevel(turned([(6.4, -1), (6.4, -4), (4.6, -7.4), (1.6, -8.6)], 'paint', 40), .2, 2, 25) if 0 else disc((13.4, -3, 29), (0, -1, 0), 6.2, 4.4, 'paint', 1.4, 44), disc((13.4, -7.2, 29), (0, -1, 0), 3.4, .8, 'frame', .25, 32), disc((13.4, -7.9, 29), (0, -1, 0), 1.6, .5, 'steel', .15, 6)]+[bevel(cyl('pin', (x, -4, z), (0, -1, 0), 1.05, 6, 20, 'steel'), .2, 2) for x, z in ((17, 34), (9.8, 34), (21.7, 24.4))]
    slab = [(12, -4), (19, -4), (23.4, 10), (23.4, 19), (18.6, 23), (12, 21)]; h.append(bevel(loft('cheek', [[(x, y, z) for x, z in (inset(slab, k) if k else slab)] for y, k in ((-1.5, 0), (-8.2, 0), (-10.6, 1.8))], 'paint'), .4, 3, 25)); h += [bolt((x, -10.6, z), (0, -1, 0), .7, .4) for x, z in ((15, 18), (20.4, 16.4), (15, 0))]+[F(rr(14.6, 4, 20, 12, .8), -10.2, -11.4, 'frame', .3)]
    head = [(-10.6, 13), (10.6, 13), (11.6, 23), (8, 32), (-8, 32), (-11.6, 23)]; P.append(bevel(loft('head', [[(x, y, z) for x, z in (inset(head, k) if k else head)] for y, k in ((-1.5, 0), (-10.2, 0), (-12.2, 1.6))], 'paint'), .5, 3, 25)); P += [F(rr(-8, 21.6, 8, 28, 1.6, 5), -11.8, -12.9, 'accent', .35, 3), F(rr(-3.6, 14.4, 3.6, 19.4, .8), -11.8, -13, 'frame', .25)]; h += [disc((5, -12.9, 24.8), (0, -1, 0), 1.7, .4, 'dark', .12, 28)]
    P += [F(rr(-8.4, 29.4, 8.4, 34.2, 1.2, 4), -7.5, -12.7, 'frame', .35, 3), F(rr(-6.7, 30.5, 6.7, 33.1, .5), -12.4, -13.0, 'lamp', .12)]   # small blue display
    # ribbed belly and its skirt
    P += [bevel(loft('belly', [[(-10.6, -1.5, z), (10.6, -1.5, z), (10.6, -9.6, z), (8, -12.2, z), (-8, -12.2, z), (-10.6, -9.6, z)][::-1] for z in (-9, 11.6)], 'frame'), .3, 2)]+[bevel(loft('rib', [[(-10.9, -4, z+d), (10.9, -4, z+d), (10.9, -10, z+d), (8.2, -12.8, z+d), (-8.2, -12.8, z+d), (-10.9, -10, z+d)][::-1] for d in (0, 1.25)], 'paint'), .28, 2, 30) for z in [-7.6+k*2.15 for k in range(9)]]
    skirt = [(7.4, -2), (12.6, -2), (17.2, -8), (17.2, -19), (3.6, -19), (3.6, -14), (7.4, -12.6)]; h.append(bevel(F(skirt, -1.5, -13.2, 'paint', 0), .5, 4, 25)); h += [bolt((x, -13.2, z), (0, -1, 0), .7, .4) for x, z in ((14.6, -9.4), (14.6, -16.6), (6, -16.6))]+[F(rr(9.4, -15, 12.6, -6.4, .5), -12.9, -13.7, 'frame', .2)]
    h += [F(rr(18.4, z0, 23.6, z1, .7), -1.5, -7.2, 'frame', .35, 3) for z0, z1 in ((-29, -19), (-16.4, -5))]+[F(rr(19.2, z0+1.4, 22.8, z1-1.4, .5), -6.9, -8, 'paint', .2) for z0, z1 in ((-29, -19), (-16.4, -5))]
    # column with its boot
    P += [bevel(loft('column', [[(-w, -4, z), (w, -4, z), (w, y+1.4, z), (w-1, y, z), (-w+1, y, z), (-w, y+1.4, z)][::-1] for z, w, y in ((-42.4, 3.9, -17), (-21, 3.4, -17), (-14, 2.6, -13.6))], 'accent'), .35, 3, 25), F(rr(-1.2, -20.6, 1.2, -15.6, .5), -14.8, -17.4, 'dark', .2)]+[bolt((s*2, -17.05, z), (0, -1, 0), .5, .35, 'steel', 'socket') for s in (-1, 1) for z in (-24.6, -39.6)]+[bevel(cyl('neck', (0, -12.6, -50), Z, 3.2, 8, 32, 'rubber'), .3, 2)]+[bevel(cyl('n', (0, -12.6, -50+k*1.7), Z, 3.7, .9, 32, 'steel'), .3, 2) for k in range(5)]
    # coolers: fins between a head box and a foot
    h += [bevel(loft('core', [[(9, -2, z), (23.4, -2, z), (23.4, -13, z), (20.4, -15.4, z), (9, -15.4, z)][::-1] for z in (-57, -35)], 'dark'), .4, 2)]+[bevel(loft('fin', [[(8.4, -4, z+d), (24.2, -4, z+d), (24.2, -13.4, z+d), (21, -16.7, z+d), (8.4, -16.7, z+d)][::-1] for d in (0, 1.0)], 'frame'), .22, 2, 30) for z in [-55+k*2.1 for k in range(9)]]
    h += [bevel(loft('box', [[(12.8, -6, z), (19.4, -6, z), (19.4, -19.9, z), (12.8, -19.9, z)][::-1] for z in (-35.6, -30.2)], 'accent'), .5, 4), F(rr(14, -34.4, 18.2, -31.4, .5), -19.7, -20.1, 'dark', .1, 1), bevel(loft('lid', [[(8, -3, z), (24.8, -3, z), (24.8, -13, z), (21.6, -16.6, z), (8, -16.6, z)][::-1] for z in (-36.8, -34.6)], 'paint'), .4, 3), F(rr(21.4, -54, 23.2, -38, .6), -14.2, -16.9, 'steel', .2)]
    h += [bevel(cyl('foot', (20, -13, -62), Z, 4.2, 6.4, 40, 'paint'), .9, 4), bevel(cyl('foot', (20, -13, -56), Z, 3.2, 1.4, 32, 'steel'), .3, 2), tube('hose', [(16.6, -12, -23), (18.6, -13.6, -27), (21.6, -11, -30), (24.4, -7, -33)], 1.3, 'rubber', .6, 16, .3, 1.2)]
    foot = loft('sill', [[(-16.4, -4, z), (16.4, -4, z), (12.8, y, z), (-12.8, y, z)][::-1] for z, y in ((-63, -16), (-54.6, -14.4))], 'paint'); P.append(bevel(foot, .4, 3)); h += [F(rr(2.4, -61.4, 10, -57, .6), -15.0, -16.0, 'lamp', .15), F(rr(4, -60.4, 8.4, -58, .4), -15.8, -16.3, 'dark', .1)]
    return join('maze', P+both_x(h))
MAZE = [('column', [(-32, -.4), (-22.5, -18.4), (21.5, -18.4), (31, -.4)], -63, 1), ((-31, -10, 1), (31, 0, 65))]

def flame(x, y0, y1, z0, z1): yield ('textures/particles/candlefire', (x, y0, z0), (x, y1, z0), (x, y1, z1), (x, y0, z1), ((0, 0), (1, 0), (1, 1), (0, 1)))
def flame_a(): return flame(.4, -.1, 2.6, 14.6, 24)
def flame_b(): return flame(0, -.1, 2.6, 13.4, 22.8)
def flame_c(): return flame(-.5, -.8, 1.9, 14.2, 23.6)
def flame_d(): return flame(.4, .1, 2.8, 27.4, 36.8)
