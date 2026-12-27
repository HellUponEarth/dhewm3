# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The airlock of Mars City Underground. Sizes are the originals', so that its doors, locks and screens still fit."""
from kit import *
from office import rr, X, Y, Z
from washroom import disc
from supplies import soft

# ---- hall: one quarter (x and y positive), mirrored to all four corners. Walls 64 from the middle, a rib 53.6 from it, an arch above ----
OUT = [(64, 64), (61.2, 77), (52.6, 89), (39.5, 97.6), (22, 101.6)]; RIB = [(53.6, 64), (51.6, 74.6), (45.2, 84), (34.6, 91), (18, 93.6)]

def bolt(p, axis, r=.55, h=.35, mat='steel', kind='hex'):
    """kit.bolt with a fifth of the triangles: the airlock has hundreds of them"""
    a = Vector(axis).normalized(); p = Vector(p)
    q = a.to_track_quat('Z', 'Y'); R = lambda k, d, n: [p+q @ Vector((r*k*math.cos(2*math.pi*i/n), r*k*math.sin(2*math.pi*i/n), d)) for i in range(n)]
    return [loft('washer', [R(1.45, -.1, 12), R(1.45, h*.2, 12), R(1.3, h*.32, 12)], mat), loft('head', [R(1, 0, 6), R(1, h*.85, 6), R(.82, h, 6)], mat)]+([loft('socket', [R(.5, h*.9, 6), R(.5, h*1.03, 6)], 'dark')] if kind == 'socket' else [])
def screws(ps, axis, r=.3, mat='steel'): return [bolt(p, axis, r, .15, mat, 'socket') for p in ps]

def curve(pts, t):
    """point and inward normal of the arch at t = 0 (wall) .. 4 (ceiling beam)"""
    q = [Vector(p) for p in pts]; q = [q[0]-Vector((0, 11))]+q+[q[-1]*2-q[-2]]; i = min(3, max(0, int(t))); u = t-i; a, b, c, d = q[i:i+4]
    p = (b*2+(c-a)*u+(a*2-b*5+c*4-d)*u*u+(b*3-a-c*3+d)*u**3)*.5; v = ((c-a)+(a*2-b*5+c*4-d)*2*u+(b*3-a-c*3+d)*3*u*u)*.5; v.normalize(); return p, Vector((-v.y, v.x))

def wall(q, d0, d1, mat='paint', tp=0, e=.14, seg=2, x=64, angle=30):
    """slab on the wall: outline as (y, z), d = distance into the room"""
    o = loft('w', [[(x-d0, y, z) for y, z in q], [(x-d1, y, z) for y, z in (inset(q, tp) if tp else q)]], mat); return bevel(o, e, seg, angle) if e else o

def arch(t0, t1, y0, y1, d0, d1, mat='paint', r=0, e=.14, seg=2, pts=OUT, n=22):
    """slab that follows the arch, r = round corners"""
    def ring(t, c):
        p, m = curve(pts, t); return [(p.x+m.x*d, y, p.y+m.y*d) for y, d in ((y0+c, d0), (y1-c, d0), (y1-c, d1), (y0+c, d1))]
    L = sum((curve(pts, t0+(t1-t0)*(k+1)/40)[0]-curve(pts, t0+(t1-t0)*k/40)[0]).length for k in range(40)); T = [i/n for i in range(n+1)]
    if r: a = [r*(1-math.cos(k*math.pi/12))/L for k in range(6)]; T = a+[r/L+(1-2*r/L)*t for t in T]+[1-v for v in a[::-1]]
    c = lambda t: r-math.sqrt(max(0, r*r-max(0, r-min(t, 1-t)*L)**2)) if r else 0
    o = loft('a', [ring(t0+(t1-t0)*t, c(t)) for t in T], mat); return bevel(o, e, seg, 34) if e else o

def on_arch(t, y, d=0, pts=OUT): p, m = curve(pts, t); return (p.x+m.x*d, y, p.y+m.y*d), (m.x, 0, m.y)
def bar(y, z, a, l, w): c, s = math.cos(a), math.sin(a); return [(y+c*u-s*v, z+s*u+c*v) for u, v in rr(-l/2, -w/2, l/2, w/2, w*.45, 4)]
def post(q, z0, z1, mat, e=.2, seg=3): return bevel(loft('post', [[(x, y, z) for x, y in q] for z in (z0, z1)], mat), e, seg, 30)

def halve(o, n):
    """cuts the model along a mirror plane, so that the copies meet without a gap or an overlap"""
    bm = bmesh.new(); bm.from_mesh(o.data); bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=(0, 0, 0), plane_no=n, clear_inner=True); bm.to_mesh(o.data); bm.free()

def quarter():
    P = []; N = (-1, 0, 0); S = Vector((-11.2, 10.4, 0)).normalized()   # normal of the slanted side of the rib
    slant = lambda t, z, o=0: tuple(Vector((53.6+10.4*t, 28+11.2*t, z))+S*o)
    # structure: the wall with its two niches and the slots of the locking bars, the rib, the arch
    w = wall(rect(39, -64, 112, 64), -6, -.45, 'frame', 0, 0); cut(w, *[wall(rect(a, -17.4, b, 17.4), -4, 2, 'dark', 0, 0) for a, b in ((52.6, 72), (87.6, 113))], *[wall(rect(93, *z, 113, *u), -9, 3, 'dark', 0, 0) for z, u in (((23.6,), (41.4,)), ((-41.4,), (-23.6,)))]); P.append(bevel(w, .25, 2, 30))
    core = [(70, 0), (70, 39.4), (64.4, 39.4), (54, 28.1), (54, 0)]; P.append(loft('core', [[(x, y, z) for x, y in core] for z in (-64, 64.5)], 'dark'))
    def shell(t):
        o, a = curve(OUT, t); i, b = curve(RIB, t); o2, i2 = o-a*3, i-b*3; q = [(i2, 0), (i-b*.4, 0), (i-b*.4, 28.1), (o-a*.4, 39.4), (o-a*.4, 112), (o2, 112), (o2, 40.4), (i2, 29)]; return [(p.x, y, p.y) for p, y in q]
    P.append(loft('shell', [shell(k/8) for k in range(33)], 'frame'))
    # wall, from the top: vent panel, pads, service niche, locking bars
    for s in (-1, 1):
        zz = lambda a, b: (min(s*a, s*b), max(s*a, s*b)); z0, z1 = zz(48.4, 63.6); v = wall(rr(40.2, z0, 103.4, z1, 1.4), -.5, 1.1, 'paint', .35, .3, 3); m = 54.4*s
        cut(v, wall(rr(44.6, m-1.9, 97, m+1.9, .7), .15, 3, 'dark', 0, 0)); P.append(v); P.append(wall(rect(45, m-1.7, 96.6, m+1.7), .05, .22, 'dark', 0, 0)); P += [wall([(46.2+k*2.55, m-1.75), (47.3+k*2.55, m-1.75), (47.3+k*2.55, m+1.75), (46.2+k*2.55, m+1.75)], .1, .85, 'steel', .16, .08, 1) for k in range(20)]
        P += [wall(rect(40.6, *zz(47.4, 48.2)[:1], 103, zz(47.4, 48.2)[1]), -.5, .5, 'dark', 0, 0)]+screws([(62.9, y, s*60.6) for y in (43, 71.5, 100.4)]+[(62.9, y, s*50) for y in (43, 100.4)], N, .5)
        for a, b in ((104.2, 111.6),): P.append(wall(rr(a, z0, b, z1, .8), -.5, .35, 'frame', .15, .15)); P += screws([(63.65, 107.9, s*z) for z in (51, 61)], N, .5)
        # pads beside the pipe
        P.append(wall(rr(39.9, *zz(18.4, 46.4)[:1], 48.2, zz(18.4, 46.4)[1], 1.2), -.5, 1.5, 'paint', .5, .5, 4)); P += [wall(rr(42.3, *zz(z, z+1.0)[:1], 45.8, zz(z, z+1.0)[1], .45), 1.35, 1.62, 'dark', 0, .06, 1) for z in (40.6, 42.6, 44.2)[:2]]
        # cushioned covers in a frame, held by a strap
        q = rr(50.2, *zz(17.6, 46.8)[:1], 74.4, zz(17.6, 46.8)[1], 3); f = wall(q, -.5, .75, 'frame', .2, .22, 3); cut(f, wall(inset(q, 1.0), -.2, 3, 'dark', 0, 0)); P.append(f)
        for a, b, d in ((27.6, 45.6, 2.2), (18.8, 25.2, 1.9)):
            c = rr(51.6, *zz(a, b)[:1], 73, zz(a, b)[1], 2.2, 7); P.append(loft('pad', [[(64-u, y, z) for y, z in inset(c, k)] for u, k in ((-.3, 0), (.7, 0), (1.25, .16), (1.7, .5), (2.0, 1.0), (d, 1.9))], 'frame'))
        P += [wall(rect(52.6, *zz(25.7, 27.1)[:1], 72, zz(25.7, 27.1)[1]), 0, 1.0, 'steel', .1, .1)]+[p for y in (55.4, 69.2) for p in (wall(rr(y-1.3, *zz(24.6, 28.2)[:1], y+1.3, zz(24.6, 28.2)[1], .4), .8, 2.35, 'dark', .2, .15), bolt((61.7, y, s*26.4), N, .5, .25, 'steel', 'socket'))]
        # dark panels round the slots of the locking bars
        q = rr(75.8, *zz(18.2, 47.2)[:1], 111.7, zz(18.2, 47.2)[1], 1.2); f = wall(q, -.5, .45, 'accent', .15, .2, 3); k = wall(rect(91.6, *zz(22.2, 42.8)[:1], 113, zz(22.2, 42.8)[1]), -.6, 2, 'dark', 0, 0)
        cut(f, k, *[wall(bar(82, s*z, a*s, 5.4, 1.4), .1, 2, 'dark', 0, 0) for z, a in ((42, -.7), (23.4, .7))]); P.append(f)
        fr = wall(rect(90.6, *zz(21.2, 43.8)[:1], 111.8, zz(21.2, 43.8)[1]), .2, .8, 'steel', .12, 0); cut(fr, wall(rect(92.6, *zz(23.2, 41.8)[:1], 113, zz(23.2, 41.8)[1]), -.6, 2, 'dark', 0, 0)); P.append(bevel(fr, .12, 2)); P += screws([(63.25, y, s*z) for y in (94.8, 109) for z in (22.2, 42.8)]+[(63.6, 77.8, s*z) for z in (20.4, 45)], N, .36)
        P += [wall(rect(77+3*k, *zz(30.6, 35.2)[:1], 78.6+3*k, zz(30.6, 35.2)[1]), .3, .62, 'dark', .1, .06, 1) for k in range(4)]
    # pipe between the pads, with collars and clamps
    P.append(cyl('pipe', (63.6, 44, -18.4), Z, 2.9, 36.8, 40, 'frame')); P += [bevel(cyl('collar', (63.6, 44, z-h/2), Z, r, h, 40, m), .14, 2) for z, r, h, m in ((-13.4, 3.5, 2.2, 'steel'), (13.4, 3.5, 2.2, 'steel'), (-16.8, 3.7, 1.4, 'dark'), (16.8, 3.7, 1.4, 'dark'), (0, 3.3, 5, 'paint'), (3.4, 3.4, .7, 'steel'), (-3.4, 3.4, .7, 'steel'))]
    # service niche: two pull-out trays over a cable duct
    P.append(wall(rect(52.4, -17.6, 72.2, 17.6), -4.4, -3.9, 'dark', 0, 0))
    for z in (-9.4, 9.4):
        t = wall(rr(54.2, z-6.6, 70.4, z+6.6, .8), -4, -1.4, 'frame', .3, .25, 3); cut(t, wall(rr(57, z-1.6, 67.6, z+3.8, .6), -2.4, 0, 'dark', 0, 0)); P.append(t)
        P += [cyl('grip', (65.5, 57.6, z+.4), Y, .55, 9.4, 20, 'steel'), wall(rr(58.6, z-5, 62.4, z-3, .3), -1.5, -1.2, 'lamp', .05, .05, 1), wall(rr(63.6, z-5, 66.8, z-3, .3), -1.5, -1.1, 'accent', .05, .05, 1)]+screws([(65.4, y, z+u) for y in (55.6, 69) for u in (-5.2, 5.2)], N, .36)
    P += [cyl('cable', (67, y, -17.4), Z, .5, 34.8, 14, 'rubber') for y in (53.3, 71.3)]+[wall(rect(53, -.9, 71.6, .9), -4, -2.6, 'steel', .15, .12)]
    # thick pad and the niche of the locking bar
    P.append(wall(rr(75.8, -17, 87.2, 17, 1.6), -.5, 1.4, 'paint', .5, .45, 4)); P += screws([(62.6, y, z) for y in (78, 85) for z in (-14.6, 14.6)], N, .5)+[wall(rr(79.4, -6, 83.6, 6, 1.2), 1.2, 1.62, 'dark', .1, .1)]
    P.append(wall(rect(87.4, -17.6, 112, 17.6), -4.4, -3.92, 'dark', 0, 0)); P += [wall(rect(88.4, z-1, 111.8, z+1), -4.1, -3.2, 'steel', .2, .15) for z in (-15.8, 15.8)]+[wall(rect(90+k*3.6, -13.6, 91.9+k*3.6, 13.6), -4, -3.62, 'frame', .15, .08, 1) for k in range(6)]
    # rib: rusty face, slanted side with a lit groove, stacked plates in the middle of the wall
    P.append(post([(54.4, 14.6), (54.4, 28), (53.6, 27.7), (53.6, 14.6)], -63.9, 57, 'frame', .15, 2)); f = P[-1]; cut(f, *[wall(rr(17.6, a, 25.4, b, .6), .3, 2, 'dark', 0, 0, x=54) for a, b in ((-54, -39), (43, 51))])
    P += [wall(rect(17.8, a+1+k*1.7, 25.2, a+1.8+k*1.7), .05, .38, 'steel', .1, .06, 1, x=54) for a, n in ((-54, 8), (43, 4)) for k in range(n)]
    side = loft('side', [[slant(t, z, o) for t, o in ((.02, -.3), (.98, -.3), (.98, .3), (.02, .3))] for z in (-63.9, 63.7)], 'frame'); cut(side, loft('g', [[slant(t, z, o) for t, o in ((.3, -.05), (.62, -.05), (.62, 2), (.3, 2))] for z in (-41, 42)], 'dark')); P.append(bevel(side, .16, 2, 30))
    P += [bevel(loft('fin', [[slant(t, z, o) for t, o in ((.32, -.2), (.6, -.2), (.6, .16), (.32, .16))] for z in (a, a+.9)], 'dark'), .06, 1) for a in [-40.4+2.06*k for k in range(40)]]
    P += [bevel(loft('tag', [[slant(t, z+u, o) for t, o in ((.24, .2), (.76, .2), (.74, .75), (.26, .75))] for u in (-.8, .8)], 'steel'), .1, 2) for z in (48.6, -48.6, 58, -58)]+[bolt(slant(.5, z, .3), S, .5, .22, 'steel', 'socket') for z in (45.4, 53.4, -45.4, -53.4)]
    for q, d, m in ((rect(-1, 17.6, 13.8, 39.4), 1.3, 'frame'), (rect(-1, -11.2, 13.8, 17.0), .9, 'frame')):
        o = wall(q, -.2, d, m, .3, .3, 3, x=53.8); P.append(o)
    cut(P[-2], *[wall(rect(-2, z, 11.6, z+1.2), .8, 3, 'dark', 0, 0, x=53.8) for z in (21, 23.6, 26.2)]); P += [wall(rr(9.2, 31, 12.4, 37, .6), 1.2, 1.55, 'steel', .1, .08, x=53.8)]+screws([(52.7, 12.2, z) for z in (-9.4, 15.2)], N, .4)
    P += [wall(rect(-1, -22.6, 14, -11.6), -.2, .1, 'dark', 0, 0, x=53.8), disc((53.9, 8.4, -17.2), N, 4.4, 1.2, 'steel', .3, 48), disc((53, 8.4, -17.2), N, 3.0, .7, 'dark', .15, 48), disc((52.6, 8.4, -17.2), N, 1.2, .8, 'steel', .2, 32)]+[bolt((52.8, 8.4+3.7*math.cos(a), -17.2+3.7*math.sin(a)), N, .34, .2) for a in [k*math.pi/3 for k in range(6)]]
    P += [wall(soft([(-1, -63.6), (9, -63.6), (13.4, -59), (13.4, -30), (7.6, -23.6), (-1, -23.6)], 1, 4), -.2, 1.4, 'paint', .4, .4, 4, x=53.8)]+screws([(52.3, y, z) for y, z in ((11.4, -57), (11.4, -32), (6.6, -26))], N, .5)+[wall(rr(-2, -52, 6, -36, 1), 1.2, 1.6, 'dark', .1, .1, x=53.8)]
    P.append(wall(rect(-1, 40.2, 13.9, 63.8), -.2, 1.0, 'paint', .3, .3, 3, x=53.8)); P += screws([(52.7, 11.6, z) for z in (43, 60.6)], N, .5)
    # arch: rib band and centre plate, two pressed panels with a lamp each, a pipe in the gap between them
    P.append(arch(.03, 3.9, 14.6, 27.9, -.5, .4, 'frame', 0, .16, 2, RIB)); cut(P[-1], arch(1.3, 2.1, 17.8, 24.6, .05, 2, 'dark', .8, 0, 2, RIB)); P += [arch(1.36+k*.1, 1.4+k*.1, 18, 24.4, -.1, .3, 'steel', 0, .05, 1, RIB, 1) for k in range(7)]
    P.append(arch(.05, 3.0, -1, 13.8, -.5, 1.0, 'paint', 0, .28, 3, RIB)); P += [bolt(*on_arch(t, 11.4, 1.0, RIB), .5, .2, 'steel', 'socket') for t in (.25, 1.5, 2.8)]
    for t0, t1, tm in ((.12, 1.72, .95), (2.28, 3.86, 3.05)):
        p = arch(t0, t1, 39.8, 103.4, -.5, 1.3, 'paint', 3.2, .45, 4); c, n = on_arch(tm, 71.5, 0); c, n = Vector(c), Vector(n); u = Vector((0, 1, 0)).cross(n)
        cut(p, cyl('c', tuple(c+n*.35), tuple(n), 4.6, 3, 56, 'dark'), *[cyl('h', tuple(Vector(on_arch(tm+a, y, .5)[0])), on_arch(tm+a, y)[1], .5, 2, 12, 'dark') for a in (-.36, -.18, 0, .18, .36) for y in [46+k*3 for k in range(6)]+[82+k*3 for k in range(6)]]); P.append(p)
        P += [disc(tuple(c-n*.2), tuple(n), 4.4, 1.0, 'steel', .2, 56), disc(tuple(c+n*.6), tuple(n), 3.0, .55, 'lamp', .25, 48), disc(tuple(c+n*.9), tuple(n), 1.0, .6, 'steel', .15, 32)]+[bolt(tuple(c+n*.8+(Vector((0, 1, 0))*math.cos(a)+u*math.sin(a))*3.8), tuple(n), .3, .15) for a in [k*math.pi/3 for k in range(6)]]
        P += [bolt(*on_arch(t, y, 1.3), .5, .2, 'steel', 'socket') for t in (t0+.18, t1-.18) for y in (42.6, 100.6)]
    c, n = on_arch(2.0, 0, .9); P.append(cyl('duct', (c[0], 39.6, c[2]), Y, 1.7, 72.3, 32, 'frame')); P += [bevel(cyl('ring', (c[0], y-.8, c[2]), Y, 2.2, 1.6, 32, 'steel'), .14, 2) for y in (41, 56, 71.5, 87, 102, 110)]
    P += [arch(a, b, 104.2, 111.6, -.5, .35, 'frame', .8, .15) for a, b in ((.05, 1.25), (1.35, 1.88), (2.12, 2.6), (2.7, 3.9))]
    # ceiling beam with a ladder grating
    b = loft('beam', [[(x, y, z) for x, z in ((-1, 104), (-1, 90), (15.4, 90), (17.4, 91.6), (22.6, 101), (22.6, 104))] for y in (-1, 112)], 'frame'); cut(b, loft('c', [[(x, y, z) for x, z in ((-2, 89), (8.4, 89), (8.4, 92.6), (-2, 92.6))] for y in (39.4, 103.6)], 'dark')); P.append(bevel(b, .3, 3, 24))
    P += [bevel(loft('rung', [[(x, y+u, z) for x, z in ((-1, 90.3), (8.5, 90.3), (8.5, 91.5), (-1, 91.5))] for u in (0, .8)], 'steel'), .1, 1) for y in [40.6+k*2.75 for k in range(23)]]+[bevel(loft('rail', [[(x, y, z) for x, z in ((8.2, 89.75), (9.6, 89.75), (9.6, 91), (8.2, 91))] for y in (38.6, 104.4)], 'steel'), .12, 2)]
    P += [bolt((12.6, y, 90), (0, 0, -1), .6, .3, 'steel') for y in (6, 20, 34, 52, 70, 88, 106)]+[bevel(loft('plate', [[(x, y, z) for x, y in rr(-3, -3, 10.4, 10.6, 1)] for z in (89.5, 90.5)], 'frame'), .16, 2)]
    # outside: plain casing, hardly ever seen
    P += [bevel(loft('case', [[(x, y, z) for x, y in q] for z in (a, b)], 'frame'), .5, 2) for q, a, b in ((rect(69.6, -1, 88, 93), -64, 127.8), (rect(64.5, -1, 88, 111.9), 64.1, 127.9), (rect(-1, -1, 87.9, 111.8), 104, 128))]
    P += hood(); o = join('airlockcomp', P); halve(o, X); halve(o, Y); drop_faces(o, lambda c, m: c.z < -63.6 and m.z < -.9); return o

def hood():
    """half-round housing over the sliding doors: 110 round the door's pivot at y = 80, its underside has the groove that the doors run in"""
    P = []; C = Vector((0, 80, 0)); at = lambda a, r, z: (r*math.sin(a), 80+r*math.cos(a), z); A = math.asin(.9)
    def sector(r0, r1, z0, z1, a0, a1, mat, e=.2, n=48, seg=2):
        ring = lambda a: [at(a, r, z) for r, z in ((r0, z0), (r1, z0), (r1, z1), (r0, z1))]; o = loft('s', [ring(a0+(a1-a0)*k/n) for k in range(n+1)], mat); return bevel(o, e, seg, 40) if e else o
    a9 = 1.119   # the housing ends at x = 99
    body = loft('body', [[(x, y, z) for x, y in [(-1, 112), (98.6, 112), (98.6, 80+109*math.cos(a9))]+[(109.6*math.sin(a), 80+109.6*math.cos(a)) for a in [a9*(1-k/40) for k in range(41)]]+[(-1, 189.6)]] for z in (64.6, 127.9)], 'dark'); P.append(body); cut(body, sector(67.4, 90.8, 60, 69, .1, 1.5, 'dark', 0))
    # skin: a row of plates between two bands
    P += [sector(107, 110.6, a, b, 0, a9, m, .3, 64, 3) for a, b, m in ((64, 66.2, 'steel'), (66.5, 76.6, 'frame'), (119.6, 128, 'frame'))]
    E = [0, .21, .53, .85, a9]
    for i, (a, b) in enumerate(zip(E, E[1:])):
        g = .0022; p = sector(107, 110.2 if i % 2 else 109.4, 77.2, 119, a+g, b-g, 'frame', .35, 20, 3); m = (a+b)/2; n = (math.sin(m), math.cos(m), 0)
        if i % 2: cut(p, sector(109.5, 114, 84, 112, a+.05, b-.05, 'dark', 0, 12)); P += [sector(108.4, 110.0, 85.4+k*3.3, 87.4+k*3.3, a+.056, b-.056, 'steel', .12, 12, 1) for k in range(8)]
        else: P += [sector(108.8, 110.0, 92, 110, m-.05, m+.05, 'paint', .3, 10, 3), disc(at(m, 109.9, 101), n, 2.6, .6, 'steel', .15, 40), disc(at(m, 110.3, 101), n, 1.6, .45, 'lamp', .15, 32)] if i else []
        P.append(p); P += [bolt(at(t, 110.2 if i % 2 else 109.4, z), (math.sin(t), math.cos(t), 0), .7, .35) for t in (a+.022, b-.022) for z in (80, 98, 116)]
    # end wall above the doors, seen from inside the hall: plates with a warning lamp and a grille
    def end(q, d0, d1, mat, tp=0, e=.16, seg=2): return bevel(loft('end', [[(x, 112-d0, z) for x, z in q], [(x, 112-d1, z) for x, z in (inset(q, tp) if tp else q)]], mat), e, seg)
    for q, d, m in ((soft([(24.6, 66), (60.6, 66), (60.6, 72), (48, 90), (36, 97), (24.6, 100)], 1.6), 1.0, 'frame'), (rr(12.6, 66, 23.6, 101, 1.2), .7, 'frame'), (rr(-3, 66, 11.6, 101, 1.2), 1.1, 'paint')): P.append(end(q, -.4, d, m, .25, .28, 3))
    g = rr(29, 70.4, 47, 80.6, .8); cut(P[-3], end(g, .2, 3, 'dark', 0, 0)); P += [end(rect(29.4, 71.2+k*1.9, 46.6, 72.3+k*1.9), .1, .85, 'steel', .15, .1) for k in range(5)]
    P += [end(rr(28.6, 84, 38, 91.6, 1), .8, 1.5, 'accent', .2, .15), end(rr(-3, 71, 8, 84, 1.2), .9, 1.5, 'dark', .15, .15), end(rr(-3, 73, 6, 82, 2), 1.3, 2.7, 'lamp', .9, .5, 4)]+[end(rr(14.8, z, 21.4, z+1.3, .5), .5, 1.0, 'dark', .1, .08) for z in (72, 75, 78, 90)]
    P += [bolt((x, 112-d, z), (0, -1, 0), .6, .3) for x, z, d in ((26.6, 68, 1), (58.4, 68, 1), (26.6, 97, 1), (46, 88.6, 1), (14.6, 68, .7), (21.6, 68, .7), (14.6, 99, .7), (21.6, 99, .7), (9.4, 68.2, 1.1), (9.4, 98.6, 1.1), (30.4, 85.8, 1.5), (36.2, 89.8, 1.5))]
    # underside: rails of the groove, rollers in it, the block between the two doors
    P += [sector(r0, r1, 63.9, 66, .115, 1.17 if r1 < 95 else a9-.02, m, .2, 64) for r0, r1, m in ((90.8, 93, 'steel'), (93.4, 106.6, 'frame'))]+[sector(65.2, 67.4, 63.9, 66, .115, 1.05, 'steel', .2, 48)]
    P += [bevel(cyl('roller', at(a, 79, 68.8), Z, 2.2, -2.2, 28, 'steel'), .2, 2) for a in [.24+.13*k for k in range(7)]]+[sector(76, 82, 68.2, 69.2, .115, 1.15, 'frame', .12)]
    P += [bolt(at(a, 100, 63.9), (0, 0, -1), .8, .4) for a in [.18+.15*k for k in range(7)]]
    P.append(bevel(loft('mid', [[(x, y, z) for x, y in rr(-3, 143, 9.0, 186, 1.2)] for z in (63.6, 68)], 'frame'), .3, 3)); cut(P[-1], loft('c', [[(x, y, z) for x, y in rr(-3, 146, 6, 153.6, .8)] for z in (60, 64.6)], 'dark')); P += [bolt((7, y, 63.6), (0, 0, -1), .6, .3) for y in (145, 158, 171, 183)]
    q = [(-1, 112.2)]+[(65*math.sin(a), 80+65*math.cos(a)) for a in [1.056*(1-k/30) for k in range(31)]]+[(-1, 145)]; f = loft('floor', [[(x, y, z) for x, y in q] for z in (64, 66)], 'frame'); P.append(bevel(f, .25, 2, 40))
    P += [bevel(loft('panel', [[(x, y, z) for x, y in s] for z in (63.4, 64.4)], 'paint'), .2, 3) for s in (soft([(4, 116), (44, 116), (36, 128), (4, 136)], 2, 4),)]+[bolt((x, y, 63.4), (0, 0, -1), .55, .25, 'steel', 'socket') for x, y in ((7, 118.6), (39, 118.6), (7, 132.4), (33, 126.6))]
    return P

# ---- one door leaf: a curved plate that runs round the pivot at the origin, from the gap at x = 0 to the wall at x = -88. The maps use it upside down too, so nothing on it has an upper end ----
IN, EX = 78.4, 89.6
def leaf():
    P = []; at = lambda a, r, z: (-r*math.sin(a), r*math.cos(a), z); A1 = 1.432
    def curved(a0, a1, z0, z1, r0, r1, mat, tp=0, c=0, e=.2, seg=2, n=None):
        """slab on the curve from angle a0 to a1; tp: how much smaller its face at r1 is, c: round corners"""
        R = (r0+r1)/2; L = (a1-a0)*R; n = n or max(3, int(L/2)); T = [i/n for i in range(n+1)]
        if c: k_ = [c*(1-math.cos(k*math.pi/12))/L for k in range(6)]; T = k_+[c/L+(1-2*c/L)*t for t in T]+[1-v for v in k_[::-1]]
        def ring(t):
            i = c-math.sqrt(max(0, c*c-max(0, c-min(t, 1-t)*L)**2)) if c else 0; g = tp/R; s, u = a0+(a1-a0)*t, a0+g+(a1-a0-2*g)*t
            return [at(s, r0, z0+i), at(s, r0, z1-i), at(u, r1, z1-i-tp), at(u, r1, z0+i+tp)]
        o = loft('c', [ring(t) for t in T], mat); return bevel(o, e, seg, 34) if e else o
    out = lambda a: (-math.sin(a), math.cos(a), 0); inn = lambda a: (math.sin(a), -math.cos(a), 0)
    body = curved(.012, A1, -63.9, 63.9, IN, EX-1, 'dark', e=0, n=60); cut(body, curved(.86, 1.06, -17.6, 17.6, IN-2, IN+4, 'dark', e=0)); P.append(body)
    # outside: painted skin in three plates on a dark ground, two pressed covers, a grip plate, the seal along the gap
    for z0, z1 in ((-63.8, -22.6), (-22.2, 22.2), (22.6, 63.8)): P.append(curved(.318, A1, z0, z1, EX-1.4, EX, 'paint', .15, 0, .22, 3))
    for s in (-1, 1):
        q = curved(.395, 1.165, *sorted((s*27, s*49)), EX-.4, EX+.75, 'paint', .5, 2.4, .35, 3); P.append(q); P += [curved(.445, .525, *sorted((s*31.4, s*42.6)), EX+.3, EX+.95, 'frame', .15, .8, .12), curved(.462, .508, *sorted((s*33, s*41)), EX+.6, EX+1.15, 'steel', .15, .5, .1)]
        P += [bolt(at(a, EX+.72, s*z), out(a), .75, .35) for a, z in ((1.12, 30), (1.12, 46), (.425, 30), (.425, 46), (.78, 30), (.78, 46))]+[curved(a, a+.028, *sorted((s*33, s*43)), EX+.5, EX+1.15, 'dark', .1, .5, .08, 1) for a in (.86, .92, .98)]
        P += [curved(.345, 1.40, *sorted((s*56, s*58.4)), EX-.3, EX+.35, 'steel', .2, .6, .1)]+[bolt(at(a, EX+.35, s*57.2), out(a), .5, .25, 'steel', 'socket') for a in (.4, .7, 1.0, 1.35)]
    g = curved(.86, 1.12, -11, 11, EX-.4, EX+.5, 'frame', .3, 1.8, .25, 3); cut(g, curved(.90, 1.08, -7, 7, EX-.3, EX+3, 'dark', 0, 1.4, 0)); P += [g]; ps = [at(.99, EX+r, z) for r, z in ((-.4, -8.6), (1.5, -7.2), (1.5, 7.2), (-.4, 8.6))]; P.append(hose('grip', ps, .75, 'steel', 14, 4)); P += [bolt(at(a, EX+.5, z), out(a), .5, .25) for a in (.88, 1.10) for z in (-9, 9)]
    # edge column on the outside: clamps, a window over the lock, hinge blocks
    P.append(curved(.012, .305, -63.9, 63.9, EX-1.6, EX-.3, 'frame', .1, 0, .2, 3)); cut(P[-1], curved(.095, .222, -60, 60, EX-1.0, EX+2, 'dark', 0, .8, 0)); P.append(curved(.1, .217, -59.6, 59.6, EX-1.8, EX-.95, 'dark', 0, 0, 0))
    for z, h, m, d in ((0, 9.8, 'paint', .8), (-42.4, 4.2, 'steel', .6), (42.4, 4.2, 'steel', .6), (-53.8, 3.6, 'frame', .3), (53.8, 3.6, 'frame', .3)): P.append(curved(.092, .226, z-h, z+h, EX-1.2, EX+d, m, .3, .8, .22, 3)); P += [bolt(at(a, EX+d, z+u), out(a), .5, .25) for a in (.112, .206) for u in ((-h+1.4, h-1.4) if h > 4 else (0,))]
    P += [curved(.13, .188, z-9, z+9, EX-1.2, EX-.2, 'steel', .2, .8, .15) for z in (-24, 24)]+[curved(.115, .203, z-.5, z+.5, EX-1.2, EX+.05, 'frame', .1, 0, .08, 1) for z in [s*(17+k*2.6) for s in (-1, 1) for k in range(8)]]+[bolt(at(.05, EX-.3, z), out(.05), .5, .25) for z in range(-60, 61, 15)]+[bolt(at(.27, EX-.3, z), out(.27), .5, .25) for z in range(-60, 61, 15)]
    # inside: ribbed shell plates round a sunk middle
    for s in (-1, 1):
        q = curved(.60, A1, *sorted((s*19, s*63.8)), IN+1, IN-.4, 'frame', .2, 0, .22, 3); cut(q, loft('c', [[at(a, r, s*z) for a, z in ((1.36, 27.6), (.97, 27.6), (.83, 51.6), (1.36, 51.6))] for r in (IN-3, IN+.6)], 'dark')); P.append(q); P.append(bevel(loft('sunk', [[at(a, r, s*z) for a, z in ((1.345, 28.8), (.985, 28.8), (.855, 50.4), (1.345, 50.4))] for r in (IN+1.3, IN+.35)], 'accent'), .2, 3))
        P.append(curved(.02, .59, *sorted((s*42.4, s*63.8)), IN+1, IN-.4, 'frame', .2, 0, .22, 3)); cut(P[-1], curved(.30, .53, *sorted((s*50.4, s*52.8)), IN-3, IN+.3, 'dark', 0, 1.1, 0)); P += [disc(at(.565, IN-.3, s*47), inn(.565), 1.5, .5, 'steel', .15, 28)]+[bolt(at(a, IN-.4, s*z), inn(a), .5, .25) for a, z in ((.64, 60.6), (1.0, 60.6), (1.38, 60.6), (1.38, 22), (1.0, 22), (.55, 60.6), (.28, 60.6), (.68, 22))]
        P.append(curved(.52, .70, *sorted((s*61, s*62.6)), IN, IN-.62, 'accent', .1, .3, .08, 1))
        # locking bar in its guides, with the flat front of the original at y = 63
        b = loft('bar', [[(x, y, s*z) for y, z in ((68.6, 23.6), (68.6, 41.2), (64.6, 41.2), (63.0, 39.4), (63.0, 25.4), (64.6, 23.6))] for x in (-46.6, -.25)], 'steel'); cut(b, loft('c', [[(x, y, s*z) for x, z in rr(-43.6, 27.4, -40, 37.4, .6)] for y in (60, 65)], 'dark'), loft('c', [[(x, y, s*z) for x, z in rr(-34, 30.6, -10, 34.2, 1.7)] for y in (60, 64)], 'dark')); P.append(bevel(b, .3, 3, 30))
        P.append(loft('web', [[(x, y, s*z) for x, z in rect(-45, 24.6, -.3, 40.2)] for y in (68, 80)], 'dark')); P += [bevel(cyl('rod', (-32, 64.1, s*32.4), X, .8, 20, 24, 'dark'), .1, 1)]
        for x in (-37, -7.4): P += [bevel(loft('guide', [[(x+u, y, s*z) for y, z in ((79, 22.4), (79, 42.4), (64, 42.4), (62.3, 41), (62.3, 23.8), (64, 22.4))] for u in (-1.5, 1.5)], 'frame'), .25, 3)]+[bolt((x, 62.3, s*z), (0, -1, 0), .6, .3) for z in (26, 38.8)]
        # end post beside the gap, above and below the bars
        P += [bevel(loft('post', [[(x, y, s*z) for x, y in ((-18.4, 77.6), (-11.8, 68.5), (-7.2, 68.5), (-7.2, 80), (-18.4, 80))] for z in (42, 63.8)], 'frame'), .25, 3, 24), bevel(loft('step', [[(x, y, s*z) for x, y in ((-7.4, 77.2), (-.3, 77.2), (-.3, 81), (-7.4, 81))] for z in (42, 63.8)], 'paint'), .2, 2)]+[bevel(loft('slit', [[(x, y, s*z) for x, y in ((-16.6, 74.9), (-14, 71.3), (-14.4, 71), (-17, 74.6))] for z in (48.6, 61)], 'dark'), .1, 1)]+[bolt((-9.4, 68.5, s*z), (0, -1, 0), .55, .28) for z in (46, 60)]
    mid = loft('mid', [[(x, y, z) for x, y in ((-18.4, 77.6), (-11.8, 68.5), (-.3, 68.5), (-.3, 81), (-18.4, 81))] for z in (-23.4, 23.4)], 'frame'); P.append(bevel(mid, .25, 3, 24))
    P += [bevel(loft('stripe', [[(x, y, z) for x, z in rect(-6.8, -15.6, -.3, 15.6, 0)] for y in (69, 67.7)], 'lamp'), .2, 2)]+[bolt((-9.4, 68.5, z), (0, -1, 0), .55, .28) for z in (-19, 19)]+[bevel(loft('rib', [[(x, y, z+u) for x, y in ((-6.4, 68.4), (-.4, 68.4), (-.4, 67.1), (-6.4, 67.1))] for u in (-.35, .35)], 'dark'), .08, 1) for z in (-10.4, -5.2, 0, 5.2, 10.4)]
    q = curved(.25, .59, -22.8, 22.8, IN+1, IN-.4, 'frame', .2, 0, .22, 3); cut(q, loft('c', [[at(a, r, z) for a, z in ((.285, -17.6), (.49, -17.6), (.555, -8), (.555, 8), (.49, 17.6), (.285, 17.6))] for r in (IN-3, IN+.7)], 'dark')); P.append(q); P += [curved(.30+k*.05, .325+k*.05, -14.6+k*k*.35, 14.6-k*k*.35, IN+1, IN+.1, 'steel', .1, .4, .1, 1) for k in range(5)]
    # hand wheel lock in the middle of the wide side
    P.append(curved(1.07, A1, -17.4, 17.4, IN+1, IN-.5, 'paint', .2, 0, .25, 3)); P.append(curved(.61, .85, -17.4, 17.4, IN+1, IN-.4, 'frame', .2, 0, .22, 3)); P.append(curved(.86, 1.06, -17.2, 17.2, IN+4.4, IN+3.6, 'frame', 0, 0, .1)); a = .96; c = Vector(at(a, IN+3.6, 0)); n = Vector(inn(a)); u = Vector((0, 0, 1)).cross(n)
    P += [disc(tuple(c), tuple(n), 5.4, .7, 'steel', .2, 48), disc(tuple(c+n*.6), tuple(n), 2.0, 2.4, 'steel', .25, 32)]; w = lambda t, r: tuple(c+n*2.5+u*(r*math.cos(t))+Vector((0, 0, r*math.sin(t)))); K = 40; R = []
    for k in range(K): t = 2*math.pi*k/K; R.append([tuple(Vector(w(t, 5.4+.55*math.cos(v)))+n*(.55*math.sin(v))) for v in [2*math.pi*m/10 for m in range(10)]])
    P.append(loft('wheel', R+R[:1], 'accent', False)); P += [cyl('spoke', tuple(c+n*2.5), tuple(u*math.cos(t)+Vector((0, 0, math.sin(t)))), .42, 5.3, 12, 'steel') for t in (.52, 2.62, 4.71)]
    P += [bolt(at(b, IN-.45, z), inn(b), .6, .3) for b in (1.11, 1.39) for z in (-14.4, 14.4)]+[bolt(at(.64, IN-.4, z), inn(.64), .5, .25) for z in (-14.4, 14.4)]+[curved(1.16, 1.34, z-.8, z+.8, IN-.3, IN-.75, 'dark', .1, .7, .08, 1) for z in (-5, 0, 5)]
    P += [curved(.655, .70, -15, 15, IN, IN-1.5, 'steel', .3, .8, .25, 3)]+[curved(.735, .82, *z, IN, IN-.65, 'lamp', .1, .3, .08, 1) for z in ((-15.6, -11.6), (11.6, 15.6))]
    # rubber edges
    P += [curved(A1-.004, A1+.01, -63.8, 63.8, IN+.6, EX-.6, 'rubber', 0, 0, .2), bevel(loft('seal', [[(x, y, z) for x, y in ((-1.1, 78), (-.02, 78.4), (-.02, 87.6), (-1.1, 88))] for z in (-63.9, 63.9)], 'rubber'), .2, 2)]
    return join('airlockdoor', P)

# ---- small parts ----
def flat(q, d0, d1, mat, tp=0, e=.12, seg=2, x=0):
    """slab facing +x, outline as (y, z)"""
    o = plate('p', q, x+d0, x+d1, mat, tp); return bevel(o, e, seg, 30) if e else o

def brace():
    """locking bar that slides out of the wall into the door: a yellow head on a bar between two rails, 76 long"""
    P = [flat(rect(-76, -15.6, -13, 15.6), .05, 2.0, 'dark', 0, .12)]
    P += [flat(rr(-75.9, a, -13.6, b, .5), 1.4, 2.95, 'accent', .2, .18) for a, b in ((-15.6, -6.6), (6.6, 15.6))]+[flat(rect(-75.8, a, -14, a+.9), 2.6, 3.3, 'steel', .15, .1) for a in (-7.4, 6.5)]
    P += [flat(rect(-75.8, -5.9, -40.6, 5.9), 1.6, 2.9, 'steel', .2, .2), flat(rect(-30.8, -5.9, -13, 5.9), 1.6, 2.9, 'steel', .2, .2), flat(rr(-52.8, -1.2, -45.4, 1.2, 1.1), 2.5, 3.1, 'dark', .1, .1)]
    P += [cyl('rod', (2.3, -41.5, z), Y, 1.5, 12, 28, 'steel') for z in (-3, 3)]+[bevel(cyl('nut', (2.3, y-.7, z), Y, 2.0, 1.4, 6, 'frame'), .12, 2) for y in (-39.8, -31.6) for z in (-3, 3)]
    P += [flat(rr(-52.8, s*9.4-1.8, -45, s*9.4+1.8, .5), 2.6, 3.4, 'frame', .2, .15) for s in (-1, 1)]+[bolt((3.4, y, z), X, .45, .22) for y in (-51.2, -46.6) for z in (-9.4, 9.4)]+[bolt((2.95, y, z), X, .5, .25, 'steel', 'socket') for y in (-72, -60, -36, -20) for z in (-11.4, 11.4)]+[bolt((2.9, y, z), X, .45, .22) for y in (-73.4, -57) for z in (-4, 4)]
    P += [flat(bar(-66+k*3.4, 0, 1.0, 9, 1.1), 2.75, 3.05, 'dark', 0, .06, 1) for k in range(3)]
    q = soft([(-14, -17.4), (-1, -17.4), (-.1, -16.4), (-.1, 16.4), (-1, 17.4), (-14, 17.4), (-14, 6.4), (-23.4, 6.4), (-23.4, -6.4), (-14, -6.4)], .9, 4); h = flat(q, .1, 5.5, 'paint', .5, .4, 4)
    cut(h, flat(rr(-9.4, -10.4, -3.6, 10.4, .8), 4.2, 9, 'dark', 0, 0), flat(rr(-23, -4.6, -20.2, 4.6, .6), 3.6, 9, 'dark', 0, 0)); P.append(h)
    P += [flat(rect(-9, z, -4, z+1.3), 4.0, 5.1, 'steel', .2, .12) for z in [-9.6+2.12*k for k in range(9)]]+[cyl('pin', (4.4, -21.6, -4.4), Z, .6, 8.8, 18, 'steel')]
    P += [p for z in (-14, 14) for p in (disc((5.4, -6.6, z), X, 1.5, .35, 'steel', .1, 28), bolt((5.7, -6.6, z), X, .8, .4))]+[bolt((5.45, y, z), X, .45, .22, 'steel', 'socket') for y, z in ((-12, -15), (-12, 15), (-12, -8.6), (-12, 8.6), (-17.4, -5), (-17.4, 5))]+[flat(rect(-18.6, -4.4+k*2.4, -15, -3.2+k*2.4), 5.3, 5.62, 'dark', 0, .05, 1) for k in range(4)]
    return join('airlockbrace', P)

def bolt_lock():
    """block that slides into the gap of the doors from the floor or the ceiling: a yellow jaw towards the room on a steel slide.
    The original also has a flat triangle at z = 18, but that lies in the floor and is never seen"""
    P = [bevel(loft('core', [[(x, y, z) for x, y in rect(-5.9, 69.2, 5.9, 77)] for z in (0, 18)], 'frame'), .25, 3)]
    face = lambda q, a, b, m, tp=0, e=.12: bevel(loft('f', [[(x, y, z) for x, z in (inset(q, tp) if tp and y == b else q)] for y in (a, b)], m), e, 2)
    jaw = bevel(loft('jaw', [[(x, y, z) for y, z in ((69.4, .1), (67.7, 1.1), (67.0, 2.0), (67.0, 7.6), (67.7, 8.6), (69.2, 10.4), (76.9, 10.4), (76.9, .1))] for x in (-6, 6)], 'paint'), .25, 3)
    cut(jaw, loft('c', [[(x, y, z) for x, z in rr(-2.6, 2.9, 2.6, 6.7, .8)] for y in (66, 67.9)], 'dark')); P.append(jaw)
    P += [face(rr(-1.9, 4.2, 1.9, 5.4, .5), 68.1, 67.3, 'steel')]+[bolt((x, 67.0, z), (0, -1, 0), .5, .25) for x in (-4.4, 4.4) for z in (2.9, 6.7)]
    P += [face(rect(x-1.5, 11.0, x+1.5, 17.7), 69.4, 68.8, 'steel', .15) for x in (-3.9, 3.9)]+[face(rect(-1.9, 11.0, 1.9, 17.7), 69.4, 69.0, 'dark')]
    P += [bevel(cyl('rod', (0, 68.9, 10.2), Z, .75, 7.6, 24, 'steel'), .1, 1), bevel(cyl('collar', (0, 68.9, 10.3), Z, 1.15, 1.1, 24, 'frame'), .12, 2)]+[bolt((x, 68.8, z), (0, -1, 0), .38, .2, 'steel', 'socket') for x in (-3.9, 3.9) for z in (12.2, 16.4)]
    return join('airlockvertlock', P)

def door_panel():
    """egg-shaped control box that rides on the outside of the doors: valve wheel, lever, screen. The front follows a bent line, z is up"""
    P = []; F = [(-1.2, 4), (-10, 4), (-22.5, 3.9), (-34, -1.0), (-45, -6.2), (-54, -13), (-62, -19.4), (-67.6, -24.2)]; G = [Vector(p) for p in F]; G = [G[0]*2-G[1]]+G+[G[-1]*2-G[-2]]
    def at(t):   # t = 0 (gap) .. 7 (outer end): point on the front, its normal and direction
        i = min(6, max(0, int(t))); u = t-i; a, b, c, d = G[i:i+4]; p = (b*2+(c-a)*u+(a*2-b*5+c*4-d)*u*u+(b*3-a-c*3+d)*u**3)*.5; v = (((c-a)+(a*2-b*5+c*4-d)*2*u+(b*3-a-c*3+d)*3*u*u)*.5).normalized(); return p, Vector((v.y, -v.x)), v
    def half(x): return 21.6*math.sqrt(max(.002, 1-(max(0, -x-46)/22.2)**2))
    def ring(t, i, d0, d1):
        p, n, _ = at(t); w = half(p.x)-i; w = max(w, .3); c = min(3.2, w*.5); return [(p.x+n.x*d, p.y+n.y*d, z) for d, z in ((d0, -w), (d1-1.7, -w), (d1-.5, -w+c*.45), (d1, -w+c), (d1, w-c), (d1-.5, w-c*.45), (d1-1.7, w), (d0, w))]
    T = [k/8 for k in range(41)]+[5+k/14 for k in range(1, 29)]
    P.append(bevel(loft('back', [ring(t, .5, -6.6, -3.2) for t in T], 'dark'), .2, 2, 40)); P.append(bevel(loft('body', [ring(t, 0, -3.6, -.1) for t in T], 'frame'), .25, 3, 40))
    def frame(t):   # local x along the front, y = up, z = out of it
        p, n, v = at(t); M = Matrix(((v.x, 0, n.x, p.x), (v.y, 0, n.y, p.y), (0, 1, 0, 0), (0, 0, 0, 1))); return M
    def put(t, parts): P.extend(moved(parts, frame(t)))
    L = lambda q, a, b, m, tp=0, e=.12, seg=2: (lambda o: bevel(o, e, seg, 30) if e else o)(loft('l', [[(x, y, z) for x, y in (inset(q, tp) if tp and z == b else q)] for z in (a, b)], m))
    # valve wheel
    K = 48; rim_ = [[((8.6+.75*math.cos(v))*math.cos(t), (8.6+.75*math.cos(v))*math.sin(t), 2.6+.75*math.sin(v)) for v in [2*math.pi*m/12 for m in range(12)]] for t in [2*math.pi*k/K for k in range(K)]]
    put(5.0, [disc((0, 0, -.6), Z, 10.2, .9, 'steel', .2, 64), disc((0, 0, 0), Z, 8.8, .5, 'dark', .1, 64), loft('wheel', rim_+rim_[:1], 'paint', False), disc((0, 0, .2), Z, 2.4, 3.2, 'steel', .3, 40), disc((0, 0, 3.3), Z, 1.2, .5, 'dark', .1, 28)]+[cyl('spoke', (0, 0, 2.6), (math.cos(a), math.sin(a), 0), .6, 8.6, 14, 'steel') for a in (.8, .8+math.pi/2, .8+math.pi, .8-math.pi/2)]+[bolt((9.5*math.cos(a), 9.5*math.sin(a), .3), Z, .36, .2) for a in [k*math.pi/4 for k in range(8)]])
    # lever housing, pad, rails
    h = L(rr(-5, -10, 5, 10, 1), -.4, 1.1, 'paint', .3, .25, 3); cut(h, L(rr(-2.4, -7, 2.4, 7, 1), .3, 3, 'dark', 0, 0)); put(3.3, [h, cyl('axle', (0, -7, .9), Y, .5, 14, 16, 'steel'), L(rr(-.9, -1.2, .9, 6, .7), .6, 2.3, 'accent', .2, .2, 3)]+[bolt((x, y, 1.1), Z, .5, .25) for x in (-3.8, 3.8) for y in (-8.6, 8.6)])
    put(2.13, [L(rr(-2.1, -7.2, 2.1, 7.2, .8), -.4, .8, 'paint', .25, .22, 3)]+[L(rect(-1.4, y, 1.4, y+.9), .6, .95, 'dark', 0, .05, 1) for y in (-5.4, -2.6, .2, 3)])
    put(4.0, [bolt((0, y, 0), Z, .8, .4) for y in (-14, 14)])
    P += [bolt((x, 3.95, z), Y, .6, .3) for x in (-3.4, -20) for z in (-17.2, 17.2)]
    # screen frame, open where the game draws the screen
    f = loft('f', [[(x, y, z) for x, z in rr(-21.9, -15, -2.4, 15, 1.6)] for y in (3.6, 5.3)], 'paint'); cut(f, loft('c', [[(x, y, z) for x, z in rect(-20.3, -7.7, -4.4, 7.9)] for y in (0, 9)], 'dark')); P.append(bevel(f, .3, 3, 30)); P.append(loft('bed', [[(x, y, z) for x, z in rect(-20.6, -8, -4.1, 8.2)] for y in (3.6, 4.0)], 'dark'))
    P += [bevel(loft('b', [[(x+u, y, w-11.4) for u, w in rr(-.75, -.75, .75, .75, .3)] for y in (5.2, 5.75)], m), .1, 2) for x, m in ((-18, 'accent'), (-15.4, 'steel'), (-12.8, 'steel'), (-10.2, 'steel'), (-7.6, 'lamp'))]+[bevel(loft('v', [[(x, y, z) for x, z in rr(-15.6, a, -8.2, a+.8, .35)] for y in (5.2, 5.45)], 'dark'), .05, 1) for a in (10.2, 11.8)]+[bolt((x, 5.3, z), Y, .45, .22, 'steel', 'socket') for x in (-20.4, -3.9) for z in (-13.4, 13.4)]
    return join('airlockdoorgui', P)

def wall_panel():
    """screen box in the hall, 9 x 26 x 26, faces +x"""
    P = []; q = [(-5, 12.9), (-.6, 12.9), (2.6, 11.5), (3.9, 8.6), (3.9, -10.8), (3.2, -12.2), (2, -12.9), (-2.8, -12.9), (-4.2, -12.2), (-5, -10.8)]
    P.append(bevel(loft('box', [[(x, y, z) for x, z in q] for y in (-13.05, 13.05)], 'frame'), .3, 3, 24)); f = flat(rr(-11.9, -10.8, 11.9, 7.6, 1.2), 3.4, 5.6, 'paint', .4, .35, 4); cut(f, flat(rect(-9.3, -9, 9.8, 5.7), 0, 9, 'dark', 0, 0)); P += [f, flat(rect(-9.5, -9.2, 10, 5.9), 3.6, 4.5, 'dark', 0, 0)]
    P += [flat(rect(s*12.3-.5, -11.4, s*12.3+.5, 8.4), 3.5, 4.4, 'steel', .1, .1) for s in (-1, 1)]+[bolt((5.6, y, z), X, .4, .2, 'steel', 'socket') for y in (-10.8, 10.8) for z in (-9.7, 6.6)]
    n = Vector((2.9, 0, 1.3)).normalized(); P += [bevel(loft('key', [[(3.25+n.x*d+u*-1.3/3.18, y+v, 10.05+n.z*d+u*2.9/3.18) for v, u in rr(-1.1, -.8, 1.1, .8, .3)] for d in (-.1, .5)], m), .1, 2) for y, m in ((-7, 'accent'), (-3.5, 'steel'), (0, 'steel'), (3.5, 'steel'), (7, 'lamp'))]
    for s in (-1, 1): P += [disc((-.6, s*12.9, 7.9), (0, s, 0), 2.5, .5, 'steel', .12, 36), disc((-.6, s*13.3, 7.9), (0, s, 0), 1.7, .3, 'dark', .08, 32), bevel(loft('door', [[(x, s*y, z) for x, z in rr(-2.6, -7, 1.8, 3, .5)] for y in (12.9, 13.4)], 'frame'), .1, 2)]+[bolt((x, s*13.05, -10.4), (0, s, 0), .4, .2) for x in (-2.6, 1.8)]
    P += [cyl('cable', (-2.6, y, -16), Z, .6, 4, 16, 'rubber') for y in (-6, -4.2)]
    return join('airlockhallgui', P)
