# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Wall panels of Mars City and its Underground: machinery walls, shutters, the X brace, pipe sets and the lattice column.

Modelled facing +x (see neo/renderer/WallPanels.h). Walls are recessed: rim at x = 0, everything behind it. Pipe sets stand
on the wall: everything in front of x = 0. Measures are drawing points, S points to a game unit, y counted from the top."""
from kit import *
X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1); BACK = -7.0; S, H = 7.28, 128.0

def scale(s, h):
    global S, H; S, H = s, h
def p2(px, py): return (px/S, H-py/S)
def poly(*pts): return [p2(*p) for p in pts]
def R(x0, y0, x1, y1, c=0): return rect(x0/S, H-y1/S, x1/S, H-y0/S, c/S)
def slab(r, x0, x1, mat='paint', taper=0.0, w=.16, seg=1): o = plate('slab', r, x0, x1, mat, taper); return bevel(o, w, seg) if w else o
def hole(o, r, d, mat='dark', x=0.0, taper=0.0): return cut(o, plate('h', r, x-d, x+1, mat, -taper))
def grv(o, x0, y0, x1, y1, d, x=0.0, mat='dark'): return cut(o, plate('g', R(x0, y0, x1, y1), x-d, x+1, mat))
def bolt(px, py, x=0.0, r=.42, h=.18, n=6): y, z = p2(px, py); return cyl('bolt', (x-.02, y, z), X, r, h, n, 'steel', r*.86)
def bolts(xs, ys, x=0.0, r=.42, h=.18, n=6): return [bolt(a, b, x, r, h, n) for a in xs for b in ys]
def vp(px, r, y0, y1, x, mat='frame', n=12):
    n = n if r < 5 else max(n, 16 if r < 9 else 20 if r < 14 else 26); return cyl('pipe', (x, px/S, H-y1/S), Z, r/S, (y1-y0)/S, n, mat)
def hp(py, r, x0, x1, x, mat='frame', n=10):
    n = max(n, 14); return cyl('pipe', (x, x0/S, H-py/S), Y, r/S, (x1-x0)/S, n, mat)
def ring(px, r, y0, y1, x, mat='steel', n=12): return bevel(vp(px, r, y0, y1, x, mat, n), .1, 1)
def beam(a, b, w, x0, x1, mat='paint', wide=0.0, w2=.16):
    """bar between two drawing points; wide widens its foot at x0"""
    a, b = Vector(p2(*a)), Vector(p2(*b)); d = (b-a).normalized(); n = Vector((-d.y, d.x)); q = lambda h: [tuple(a-n*h), tuple(b-n*h), tuple(b+n*h), tuple(a+n*h)]
    o = loft('beam', [[(x0, *v) for v in q(w/2/S+wide)], [(x1, *v) for v in q(w/2/S)]], mat); return bevel(o, w2, 1) if w2 else o

def tube(pts, r, x, mat='frame', n=10, fil=16, seg=4):
    """pipe along drawing points with round corners; x is one depth or one for each point"""
    n = n if r < 5 else max(n, 16 if r < 11 else 20 if r < 30 else 30); xs = x if isinstance(x, (list, tuple)) else [x]*len(pts); P = [Vector((d, *p2(*p))) for p, d in zip(pts, xs)]; path = [P[0]]
    for a, b, c in zip(P, P[1:], P[2:]):
        u, v = (a-b).normalized(), (c-b).normalized(); f = min(fil/S, (a-b).length*.49, (c-b).length*.49); s, e = b+u*f, b+v*f
        path += [s*(1-t)**2+b*2*t*(1-t)+e*t*t for t in (k/seg for k in range(seg+1))]
    path.append(P[-1]); d = (path[1]-path[0]).normalized(); up = d.orthogonal().normalized(); rings = []
    for i, p in enumerate(path):
        e = ((path[min(i+1, len(path)-1)]-path[max(i-1, 0)])).normalized(); up = (d.rotation_difference(e) @ up); up = (up-e*up.dot(e)).normalized(); s = e.cross(up); d = e
        rings.append([p+(up*math.cos(2*math.pi*k/n)+s*math.sin(2*math.pi*k/n))*r/S for k in range(n)])
    return loft('tube', rings, mat)

def done(name, P, w, h, wall=True, rays=160, back=BACK):
    """wall: a recessed panel, trimmed to its exact size with an open back. Otherwise something that stands on a wall"""
    if not wall: P = P+[plate('wall', rect(-20, -20, w+20, h+20), -1, 0, 'dark')]
    o = join(name, P); print('INFO buried', cull_hidden(o, rays, 30, mirrored=False)); bm = bmesh.new(); bm.from_mesh(o.data)
    for ax, v, s in ((1, 0, -1), (1, w, 1), (2, 0, -1), (2, h, 1)):
        n = Vector([s if i == ax else 0 for i in range(3)]); bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=n*(v*s), plane_no=n, dist=1e-4, clear_outer=True)
    low = back+.01 if wall else .002
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.calc_center_median().x < low], context='FACES'); bm.to_mesh(o.data); bm.free(); return o

def body(w=64, h=128, mat='paint'): return plate('body', rect(-3, -3, w+3, h+3), BACK, 0, mat)
def grille(o, x0, y0, x1, y1, cols, rows, d=2.6, gap=7, mat='dark'):
    """openings with a slanted fin in each; cols = edges of the columns"""
    P = []; h = (y1-y0-gap*(rows-1))/rows
    for a, b in cols:
        hole(o, R(a, y0, b, y1, 2), d, mat)
        for k in range(rows):
            t = y0+k*(h+gap); q = lambda y, x: (x, y)
            prof = [(-d+.3, t+h*.1), (-.35, t+h*.62), (-.12, t+h+gap*.2), (-.12, t+h+gap*.8), (-.5, t+h+gap*.8), (-d+.3, t+h*.45)]
            P.append(loft('fin', [[(x, a/S-.05, H-y/S) for x, y in prof], [(x, b/S+.05, H-y/S) for x, y in prof]], 'frame'))
    return P

# ---- Mars City, white and olive machinery wall (mcityc5)
def mcityc5():
    scale(7.28, 128); b = body(); P = []
    for x0, x1 in ((3, 12), (454, 463)): grv(b, x0, 4, x1, 868, .8)
    grv(b, 12, 347, 454, 352, .5); grv(b, 12, 578, 454, 583, .8)
    hole(b, R(50, 24, 412, 244, 6), .7, 'frame'); hole(b, R(54, 254, 326, 316, 4), 1.2, 'dark'); hole(b, R(338, 250, 398, 310, 6), 2.2, 'dark')
    for x0, x1 in ((34, 134), (182, 282), (332, 432)): hole(b, R(x0, 546, x1, 566, 3), 1.6)
    y, z = p2(231, 467); cut(b, cyl('c', (-6, y, z), X, 8.2, 8, 32, 'dark'))
    hole(b, poly((38, 612), (128, 612), (128, 640), (78, 700), (38, 700)), 3.0, 'paint', taper=.4)
    hole(b, R(166, 734, 300, 818, 5), .5, 'paint'); hole(b, R(8, 876, 458, 930, 0), 2.2, 'dark')
    P.append(bevel(b, .16, 1, 28))
    v = slab(R(56, 30, 406, 238, 6), -.9, .0, 'frame', w=0); P += grille(v, 0, 40, 0, 164, ((86, 142), (152, 226), (236, 310), (320, 376)), 5, 3.4, 9); P.append(bevel(v, .1, 1, 28))
    P += bolts((66, 396), (40, 228), 0, .5, .2)
    P.append(slab(R(140, 200, 322, 226, 3), -.4, .42, 'steel', .1)); P += bolts((150, 312), (213,), .42, .28, .12)
    P.append(slab(R(88, 180, 130, 222, 2), -.3, .26, 'paint', w=.05)); P.append(slab(R(328, 178, 390, 218, 5), -.3, .26, 'paint', w=.05))
    s = slab(R(58, 258, 322, 312, 3), -1.4, -.25, 'frame', w=.1); P.append(s)
    P.append(slab(R(136, 262, 262, 308, 3), -.4, .26, 'dark', .1, .08))
    for k in range(4): P.append(cyl('key', (.1, *p2(156+22*k, 285)), X, .8, .35, 10, 'steel' if k else 'accent', .65))
    for x0 in (66, 274): P.append(slab(R(x0, 262, x0+40, 274, 1), -.4, -.1, 'dark', w=0)); P.append(slab(R(x0, 288, x0+40, 304, 1), -.4, 0, 'accent', w=.05))
    P.append(beam((352, 264), (384, 298), 13, -2.1, -.4, 'steel', w2=.15)); P.append(cyl('hub', (-2.3, *p2(368, 281)), X, 1.6, 1.0, 14, 'dark', 1.4))
    P.append(tube([(252, 322), (400, 322), (420, 300), (420, 60)], 5, -.05, 'frame', 8, 20)); P += [slab(R(x, y, x+16, y+7), -.3, .5, 'steel', w=.08) for x, y in ((412, 90), (412, 200), (300, 318))]
    P.append(slab(R(52, 324, 218, 370, 2), -.4, .26, 'paint', w=.06)); P += bolts((44, 226), (347,), 0, .35, .15)
    f = cyl('ring', (-.6, y, z), X, 9.0, 1.3, 32, 'paint', 8.5); cut(f, cyl('c', (-3, y, z), X, 6.7, 8, 32, 'paint')); P.append(bevel(f, .16, 2, 28))
    P.append(cyl('seat', (-6, y, z), X, 7.4, .6, 24, 'dark')); g = cyl('rim', (-4.6, y, z), X, 6.9, 2.6, 28, 'steel', 6.8); cut(g, cyl('c', (-6, y, z), X, 5.7, 8, 28, 'steel')); P.append(bevel(g, .12, 1, 28))
    for k in range(9):
        a = 2*math.pi*k/9; u = Vector((0, math.cos(a), math.sin(a))); t = Vector((0, -u.z, u.y)); c = Vector((-4.6, y, z))
        P.append(loft('blade', [[c+u*1.4-t*.7+Vector((1.2, 0, 0)), c+u*1.4+t*.7, c+u*1.4+t*.7+Vector((-.25, 0, 0)), c+u*1.4-t*.7+Vector((.9, 0, 0))], [c+u*5.9-t*1.6+Vector((1.5, 0, 0)), c+u*5.9+t*1.6, c+u*5.9+t*1.6+Vector((-.25, 0, 0)), c+u*5.9-t*1.6+Vector((1.2, 0, 0))]], 'steel'))
    P.append(bevel(cyl('hub', (-5, y, z), X, 1.9, 2.6, 16, 'dark', 1.4), .2, 1))
    for k in range(8): a = 2*math.pi*(k+.5)/8; P.append(cyl('b', (.6, y+7.75*math.cos(a), z+7.75*math.sin(a)), X, .36, .2, 6, 'steel', .3))
    P.append(beam((56, 686), (112, 634), 22, -2.8, -.1, 'steel', w2=.25)); P += [cyl('b', (-.12, *p2(*q)), X, .5, .2, 6, 'steel') for q in ((64, 678), (104, 642))]
    P.append(slab(R(170, 738, 296, 814, 4), -.6, -.08, 'frame', w=.1)); h = slab(R(196, 794, 270, 812, 3), -.6, .5, 'dark', .15, .1); P.append(h); P += bolts((178, 288), (746, 805), -.08, .32, .14)
    P.append(slab(R(104, 756, 152, 818, 2), -.3, .26, 'paint', w=.05)); P.append(slab(poly((142, 602), (192, 602), (142, 650)), -.3, .26, 'accent', w=0))
    for x0, x1 in ((66, 110), (192, 276), (356, 400)): P.append(slab(R(x0, 852, x1, 859), -.3, .3, 'steel', w=.07))
    P += bolts((36, 430), (16, 344, 526, 600, 856), 0, .5, .2)
    P += [slab(R(4, 884, 52, 926, 6), -2.4, -.05, 'frame', .2), slab(R(414, 884, 462, 926, 6), -2.4, -.05, 'frame', .2), hp(905, 9, 40, 426, -1.2, 'steel', 12)]
    P += [slab(R(x, 892, x+14, 918, 2), -2.3, .0, 'dark', w=.1) for x in (112, 226, 340)]; P += bolts((28, 438), (905,), -.05, .6, .25)
    return done('mcityc5', P, 64, 128)

# ---- Mars City, white and olive wall with the striped box and the twelve shutters (mcityc2)
def mcityc2():
    scale(8, 128); b = body(); P = []
    hole(b, R(48, 14, 464, 620, 8), 2.0, 'paint', taper=.5); hole(b, R(76, 594, 436, 630, 3), 3.0, 'dark')
    hole(b, R(84, 704, 428, 940, 6), 1.5, 'dark')
    for x0, x1 in ((-8, 12), (500, 520)): hole(b, R(x0, -24, x1, 962), 1.0, 'frame')
    for x0, x1 in ((14, 48), (464, 498)): grv(b, x0, 320, x1, 324, .5)
    grv(b, 12, 640, 500, 645, .6); grv(b, 12, 914, 84, 918, .5); grv(b, 428, 914, 500, 918, .5); hole(b, R(-24, 962, 536, 1050), .9, 'paint')
    P.append(bevel(b, .18, 1, 28))
    # raised lining of the recess, behind the box
    for r in (R(82, 48, 430, 376, 5), R(82, 388, 188, 586, 4), R(322, 388, 430, 586, 4)): P.append(slab(r, -3, -1.55, 'paint', .1, .14))
    P += [slab(R(56, y, 72, y+44, 3), -3, -1.6, 'paint', w=.1) for y in (120, 300, 480)]+[slab(R(438, y, 454, y+44, 3), -3, -1.6, 'paint', w=.1) for y in (120, 300, 480)]
    for y in (100, 552):          # rubber buffers in steel cups
        for x in (149, 358):
            c = p2(x, y); P.append(bevel(cyl('cup', (-1.7, *c), X, 2.5, .75, 26, 'frame', 2.25), .14, 1)); P.append(bevel(cyl('pad', (-1.2, *c), X, 1.75, 1.0, 24, 'rubber', 1.45), .2, 2)); P.append(cyl('b', (-.25, *c), X, .55, .22, 6, 'steel', .46))
    P += bolts((64, 448), (70, 198, 326, 454, 580), -2.0, .42, .22); P += bolts((96, 256, 416), (62, 362), -1.55, .36, .22); P += bolts((172, 340), (402, 572), -1.55, .36, .22)
    # the box: frame, slanted louvres behind it, slot, orange plate with a grip
    f = plate('box', R(190, 336, 320, 614, 6), -4, .55, 'frame', .25); hole(f, R(204, 356, 306, 504, 4), 1.9, 'dark', .55); hole(f, R(222, 514, 288, 529, 2), 1.4, 'dark', .55); hole(f, R(205, 556, 305, 603, 4), .5, 'dark', .55); P.append(bevel(f, .16, 1, 28))
    lo, hi = p2(204, 504), p2(306, 356)
    for k in range(-3, 8):
        z0 = lo[1]+k*2.75; a, e = (lo[0]-.1, z0), (hi[0]+.1, z0+(hi[0]-lo[0])*.6); q = []
        for y, z in (a, e): q.append((y, z))
        # keep every louvre inside the opening
        t = lambda zz: a[0]+(zz-a[1])/(e[1]-a[1])*(e[0]-a[0])
        if q[0][1] < lo[1]-.1: q[0] = (t(lo[1]-.1), lo[1]-.1)
        if q[1][1] > hi[1]-.6: q[1] = (t(hi[1]-.6), hi[1]-.6)
        if q[1][0]-q[0][0] < .8: continue
        P.append(loft('louvre', [[(-1.3, y, z), (.12, y, z+.55), (.12, y, z+1.35), (-.15, y, z+1.35), (-1.3, y, z+.35)] for y, z in q], 'steel'))
    P.append(slab(R(208, 559, 302, 600, 3), -.2, .5, 'accent', w=.1)); P.append(slab(R(228, 564, 282, 595, 5), .3, .78, 'dark', .1, .1))
    P += [beam((236, 568), (274, 591), 8, .6, 1.0, 'steel', w2=.08), beam((236, 591), (274, 568), 8, .6, .98, 'steel', w2=.08)]
    P += bolts((198, 312), (346, 440, 542, 604), .55, .36, .22); P.append(cyl('lock', (.5, *p2(212, 521)), X, .6, .3, 14, 'steel', .5))
    P.append(hp(612, 7, 82, 188, -1.4, 'steel')); P.append(hp(612, 7, 322, 430, -1.4, 'steel'))
    for x0 in (22, 460): P.append(slab(R(x0, 594, x0+30, 636, 3), -.4, .5, 'paint', .15, .12))
    # belt with the notice
    P += [slab(R(14, 660, 216, 696, 3), -.4, .22, 'paint', w=.08), slab(R(292, 660, 498, 696, 3), -.4, .22, 'paint', w=.08), slab(R(228, 650, 280, 699, 3), -.4, .3, 'frame', w=.08), slab(R(232, 654, 276, 695, 2), .1, .38, 'paint', w=.04)]
    # vent: twelve shutters and the service strip
    v = plate('vent', R(90, 710, 422, 934, 4), -3, -.1, 'frame'); cols = ((107, 145), (157, 195), (208, 246), (260, 298), (312, 350), (364, 402)); hole(v, R(166, 894, 306, 928, 2), .5, 'frame', -.1)
    for y0, y1 in ((720, 790), (810, 880)):
        for a, c in cols:
            hole(v, R(a, y0, c, y1, 2), 2.2, 'dark', -.1)
            for k in range(6):
                y = y0+k*(y1-y0)/6; P.append(loft('fin', [[(x-.1, q/S+o, H-yy/S) for x, yy in ((-1.9, y+1), (-.2, y+7.5), (-.08, y+9.5), (-.35, y+10), (-1.9, y+3.5))] for q, o in ((a, -.05), (c, .05))], 'steel'))
    for x in (104, 146, 236, 300): grv(v, x, 893, x+1.6, 930, .3, -.1)
    P.append(bevel(v, .1, 1, 28)); P += [slab(R(108, 899, 142, 926, 2), -.4, .12, 'paint', w=.05), slab(R(252, 899, 300, 924, 2), -1, -.2, 'paint', w=.05), slab(R(374, 899, 408, 926, 2), -.4, .12, 'paint', w=.05)]
    P += [slab(R(x, y, x+12, y+8, 1), -1, -.25, 'dark', w=.05) for x in (178, 196) for y in (901, 914)]; P += [cyl('key', (-.2, *p2(x, 912)), X, .8, .4, 14, 'steel' if x != 330 else 'accent', .66) for x in (318, 342)]
    P += bolts((97, 415), (717, 800, 889, 927), -.1, .34, .2); P += bolts((201, 305), (717, 800), -.1, .34, .2)
    P += bolts((30, 482), (40, 180, 290, 360, 470, 560, 780, 885), 0, .46, .24)
    P += [slab(R(x, 976, x+22, 984, 2), -1.2, -.5, 'dark', w=0) for x in (16, 474)]; P += [slab(R(-24, 1008, 536, 1050), -2, -.35, 'paint', w=.12)]; P += bolts((128, 384), (992,), -.9, .46, .3)
    return done('mcityc2', P, 64, 128)

# ---- Mars City, grey plates with the cable slot (mcityc12)
def mcityc12():
    scale(7.28, 128); b = body(); P = []
    for x0, x1 in ((6, 14), (452, 460)): grv(b, x0, 4, x1, 868, .8)
    grv(b, 50, 8, 53, 684, .5); grv(b, 409, 8, 412, 684, .5); grv(b, 178, 8, 181, 684, .5); grv(b, 53, 232, 130, 238, .7)
    hole(b, R(131, 40, 178, 642, 3), 3.4, 'dark'); hole(b, R(54, 688, 411, 698), 1.2); hole(b, R(54, 756, 411, 858, 5), 1.0, 'paint', taper=.3); hole(b, R(8, 876, 458, 930, 0), 2.2, 'dark')
    P.append(bevel(b, .16, 1, 28))
    for k in range(43): P.append(slab(R(133, 46+13.9*k, 176, 53+13.9*k, 0), -3.3, -1.5, 'frame', .12, w=0))
    for x in (145, 164): P.append(vp(x, 6.2, 40, 642, -1.0, 'rubber', 10))
    P += [slab(R(130, 8, 179, 44, 4), -.4, .35, 'frame', .15), slab(R(130, 640, 179, 682, 4), -.4, .35, 'frame', .15)]; P += bolts((140, 169), (18, 672), .35, .32, .15)
    for y in (190, 340, 490): P.append(slab(R(124, y, 185, y+12, 2), -1.2, .3, 'steel', w=.1)); P += bolts((128, 181), (y+6,), .3, .26, .12)
    P.append(slab(R(60, 14, 124, 226, 4), -.3, .26, 'paint', w=.1)); P += bolts((68, 116), (22, 218), .22, .34, .14)
    P += bolts((36, 430), (20, 254, 486, 670), 0, .5, .2)
    P += [cyl('rivet', (-.02, *p2(*q)), X, .42, .2, 8, 'paint', .22) for q in ((200, 312), (270, 312), (340, 312), (400, 312), (200, 374), (270, 374), (340, 374), (400, 374), (260, 500), (70, 312), (112, 312), (70, 450), (112, 450))]
    P.append(slab(R(184, 632, 282, 676, 3), -.3, .26, 'paint', w=.06)); P += bolts((189, 277), (638, 670), .16, .2, .1)
    for x in (64, 368): P.append(slab(R(x, 644, x+36, 676, 2), -.3, .26, 'paint', w=.05))
    P.append(slab(R(256, 10, 384, 38, 3), -.3, .26, 'dark', w=.06))
    P.append(slab(R(58, 702, 407, 752, 4), -.4, .26, 'frame', w=.12)); P.append(slab(R(184, 712, 282, 742, 3), -.3, .4, 'paint', w=.06)); P += bolts((70, 395), (712, 742), .25, .42, .18)
    g = slab(R(68, 774, 397, 846, 5), -1.8, -.2, 'frame', w=0); P += [o for o in moved(grille(g, 0, 794, 0, 836, ((86, 120), (128, 154), (162, 230), (240, 306), (314, 340), (348, 380)), 3, 2.6, 8), Matrix.Translation((-.15, 0, 0)))]; P.append(bevel(g, .1, 1, 28)); P += bolts((76, 389), (783, 838), -.2, .32, .14)
    P += [slab(R(4, 884, 52, 926, 6), -2.4, -.05, 'frame', .2), slab(R(414, 884, 462, 926, 6), -2.4, -.05, 'frame', .2), hp(905, 9, 40, 426, -1.2, 'steel', 12)]
    P += [slab(R(x, 892, x+14, 918, 2), -2.3, .0, 'dark', w=.1) for x in (112, 226, 340)]; P += bolts((28, 438), (905,), -.05, .6, .25)
    return done('mcityc12', P, 64, 128)

# ---- the shutter walls of the Underground and the energy plant (enwall8a3, enwall8a2)
def shutter(x0, x1):
    """ten rolled slats"""
    P = []; prof = []
    for k in range(10):
        t = 322+30.4*k; prof += [(-4.6, t), (-3.1, t+7), (-2.7, t+11), (-2.7, t+18), (-3.1, t+22), (-4.6, t+28)]
    prof = [(-6, 322)]+prof+[(-6, 626)]
    return [loft('slats', [[(x, x0/S, H-y/S) for x, y in prof], [(x, x1/S, H-y/S) for x, y in prof]], 'frame')]
def low(b):
    """sill, hazard band and foot: cuts in the body and the parts on it"""
    P = []; grv(b, 5, 700, 461, 704, .5); grv(b, 5, 772, 461, 776, .7)
    for x in (28, 357): hole(b, R(x, 681, x+84, 691), 1.4)
    hole(b, R(5, 790, 461, 870, 4), 1.6, 'dark'); hole(b, R(5, 880, 461, 922, 4), 1.0, 'dark')
    for r in (R(8, 794, 54, 866, 4), R(62, 794, 176, 866, 8), R(290, 794, 404, 866, 8), R(412, 794, 458, 866, 4)): P.append(slab(r, -1.8, -.1, 'paint', .25))
    P.append(slab(R(184, 812, 282, 866, 6), -1.8, .25, 'frame', .3, .2)); P.append(hp(803, 5, 178, 288, -.7, 'steel', 10)); P += bolts((194, 272), (838,), .25, .5, .25)
    P.append(slab(R(8, 884, 200, 918, 4), -1.2, -.1, 'paint', .15)); P.append(slab(R(268, 884, 458, 918, 4), -1.2, -.1, 'paint', .15)); P.append(slab(R(206, 888, 262, 914, 3), -1.2, -.5, 'steel', .1, .1))
    for x in (49, 420): P.append(slab(R(x-5, 862, x+5, 904, 2), -1.2, .4, 'steel', w=.1))
    P += bolts((74, 164, 302, 392), (804, 856), -.1, .34, .15); return P
def enwall8a3():
    scale(7.28, 128); b = body(); P = low(b); grv(b, 5, 75, 461, 82, 1.2); hole(b, R(9, 316, 457, 628, 3), 6, 'dark')
    for y0, y1 in ((138, 171), (252, 288)): hole(b, R(204, y0, 264, y1, 7), 2.4)
    for x0, x1 in ((24, 180), (288, 442)): hole(b, R(x0, 176, x1, 268, 8), .35, 'paint', taper=.15)
    P.append(bevel(b, .18, 1, 28)); P += shutter(8, 458)
    P += [slab(R(8, 306, 458, 324, 0), -5.5, -.5, 'dark', w=.2)]+[slab(R(x, 298, x+52, 326, 4), -1.5, .3, 'steel', .12, .1) for x in (22, 393)]
    for x in (20, 446): P.append(slab(R(x-8, 324, x+8, 628), -4.9, -1.7, 'frame', .15, .15))   # rails the slats run in
    P.append(slab(R(200, 596, 266, 616, 4), -3.2, -1.7, 'steel', .2, .12))
    P += [cyl('bar', (-1.2, 206/S, H-y/S), Y, .55, 56/S, 8, 'steel') for y in (155, 270)]
    P += bolts((28, 186, 285, 440), (155,), 0, .42, .18); P += bolts((28, 440), (60,), 0, .42, .18); P += bolts((36, 170, 298, 430), (186, 258), -.35, .4, .16); P += bolts((14, 452), (650,), 0, .5, .2)
    return done('enwall8a3', P, 64, 128)
def enwall8a2():
    scale(7.28, 128); b = body(); P = low(b)
    cut(b, plate('g', poly((343, -30), (352, -30), (352, 78), (470, 78), (470, 84), (349, 84), (128, 236), (5, 236), (5, 229), (125, 229), (343, 76)), -1.4, 1, 'dark'))
    # keep the rim closed where the grooves reach it
    al = poly((132, 628), (132, 290), (150, 262), (222, 246), (296, 322), (296, 628)); hole(b, al, 6, 'dark'); hole(b, R(343, 316, 457, 628, 3), 6, 'dark')
    hole(b, poly((140, 276), (140, 248), (222, 190), (226, 238), (206, 242), (152, 258)), 2.2)
    cut(b, plate('g', poly((226, 180), (230, 180), (230, 240), (300, 306), (470, 306), (470, 310), (298, 310), (226, 243)), -1.0, 1, 'dark'))
    for x in (120,): grv(b, x, 236, x+5, 628, 1.0)
    for x in (26, 91):
        for y in (277, 532): hole(b, R(x-4, y, x+4, y+30), 1.2)
    hole(b, R(64, 166, 81, 190, 4), 1.6); y, z = p2(422, 256); cut(b, cyl('c', (-2, y, z), X, 2.5, 4, 18, 'dark')); cut(b, beam((398, 224), (418, 250), 10, -2, 1, 'dark', w2=0)); cut(b, beam((296, 176), (316, 198), 20, -1.6, 1, 'dark', w2=0))
    P.append(bevel(b, .18, 1, 28)); P += shutter(342, 458)
    P += [slab(R(12, 246, 112, 618, 5), -.3, .3, 'paint', w=.12), slab(R(302, 326, 340, 622, 3), -.3, .4, 'frame', .15, .12), slab(R(342, 306, 458, 324, 0), -5.5, -.5, 'dark', w=.2), slab(R(393, 298, 445, 326, 4), -1.5, .3, 'steel', .12, .1), slab(R(438, 324, 454, 628), -4.9, -1.7, 'frame', .15, .15)]
    P = [o for o in P]; P += bolts((22, 102), (258, 420, 606), .3, .42, .18); P += bolts((312,), (350, 480, 600), .4, .36, .16)
    P += [cyl('cap', (-2.1, *p2(154, 256)), X, 1.3, 1.6, 12, 'steel', 1.0), cyl('cap', (-2.1, *p2(203, 222)), X, 1.7, 1.7, 14, 'steel', 1.3)]
    # what is in the niche: pump, elbow, tank and drawers
    P += [tube([(182, 640), (182, 330), (205, 290), (250, 300), (250, 350)], 13, -4.2, 'frame', 12, 30, 5), slab(R(212, 338, 280, 432, 14), -6.2, -1.8, 'paint', .5, .3, 2), slab(R(216, 440, 284, 640, 4), -6.2, -2.4, 'frame', .2, .2)]
    P += [slab(R(222, y, 278, y+34, 2), -2.6, -2.0, 'paint', w=.1) for y in (450, 492, 534, 576)]; P += [slab(R(238, y+13, 262, y+20, 1), -2.1, -1.5, 'steel', w=.08) for y in (450, 492, 534, 576)]
    P += [ring(182, 18, y, y+12, -4.2, 'steel') for y in (345, 440, 560)]; P += [slab(R(146, 452, 166, 640, 3), -6.2, -3.4, 'frame', .2, .15), vp(152, 4, 300, 460, -4.8, 'rubber', 8), ring(250, 17, 330, 342, -4.2, 'steel')]
    P += [cyl('dial', (-1.9, *p2(246, 370)), X, 2.2, .5, 18, 'steel', 2.0), cyl('glass', (-1.6, *p2(246, 370)), X, 1.7, .3, 16, 'dark', 1.6)]
    P += bolts((222, 272), (400, 422), -1.8, .3, .16); P += bolts((380, 440), (60, 155), 0, .42, .18); P += bolts((20, 300), (40,), 0, .5, .2); P += bolts((330,), (214,), 0, .5, .2); P += bolts((14, 452), (650,), 0, .5, .2)
    return done('enwall8a2', P, 64, 128)

# ---- the round lock on a plate (enwall21)
def hexa(cx, cy, r, t=1.0): return poly(*[(cx+r*math.cos(math.radians(60*k)), cy+r*t*math.sin(math.radians(60*k))) for k in range(6)])
def enwall21():
    scale(7.28, 128); b = body(); P = []; cx, cy = 234, 275; y, z = p2(cx, cy)
    fr = lambda a: poly((70+a, 125+a), (92+a, 104+a), (378-a, 104+a), (400-a, 125+a), (400-a, 712-a), (378-a, 732-a), (92+a, 732-a), (70+a, 712-a))
    g = plate('g', fr(0), -.8, 1, 'dark'); cut(g, plate('i', fr(6), -3, 3, 'dark')); cut(b, g)
    hole(b, hexa(cx, cy, 142), 4.8, 'dark'); grv(b, 6, 764, 460, 770, .8); grv(b, 6, 852, 460, 858, .8); hole(b, R(138, 696, 328, 712, 4), 1.8); hole(b, R(187, 24, 281, 48, 6), 1.6); hole(b, R(258, 868, 404, 904, 14), 1.2)
    P.append(bevel(b, .18, 1, 28))
    h = plate('hex', hexa(cx, cy, 138), -4.5, .9, 'paint', .5); cut(h, cyl('c', (-3.2, y, z), X, 11.2, 6, 36, 'dark', 13.2)); P.append(bevel(h, .22, 2, 24))
    for r0, r1, a, c, m in ((10.6, 8.6, -3.4, -1.6, 'frame'), (7.4, 5.2, -3.4, -.7, 'steel')):
        o = cyl('ring', (a, y, z), X, r0, c-a, 36, m, r0-.35); cut(o, cyl('c', (a-1, y, z), X, r1, 6, 32, m)); P.append(bevel(o, .14, 1, 28))
    P += [cyl('dish', (-3.5, y, z), X, 11.5, .5, 24, 'dark'), bevel(cyl('hub', (-3.4, y, z), X, 3.2, 3.6, 20, 'frame', 2.6), .25, 2, 28)]
    P += [beam((cx-34, cy-34), (cx+34, cy+34), 13, -1.6, .8, 'steel', w2=.2), cyl('knob', (.6, *p2(cx+22, cy+22)), X, 1.1, 1.3, 12, 'accent', .9)]
    for k in range(12): a = math.pi*k/6+.26; P.append(cyl('b', (-1.65, y+9.6*math.cos(a), z+9.6*math.sin(a)), X, .36, .22, 6, 'steel', .3))
    for k in range(6): a = math.radians(60*k+30); P.append(bevel(cyl('lug', (-1, y+17.2*math.cos(a), z+17.2*math.sin(a)), X, 1.35, 2.3, 8, 'steel', 1.1), .15, 1))
    for x in (52, 368): P.append(slab(R(x, 218, x+49, 336, 4), -.5, 1.0, 'frame', .15, .2, 2)); P += bolts((x+10, x+39), (232, 322), 1.0, .45, .2)
    P.append(slab(R(96, 470, 376, 686, 3), -.3, .26, 'paint', w=.07)); P += bolts((104, 368), (478, 678), .16, .32, .14); P.append(slab(R(208, 438, 260, 468, 2), -.3, .26, 'paint', w=.05))
    P.append(cyl('bar', (-.7, 142/S, H-704/S), Y, .55, 182/S, 10, 'steel'))
    for x0, y0, y1 in ((12, 72, 182), (12, 756, 862), (444, 486, 612)): P.append(tube([(x0, y0), (x0, y0+1), (x0, y1-1), (x0, y1)], 5, [-.4, 1.0, 1.0, -.4], 'steel', 8, 6, 3)); P += [slab(R(x0-9, q-8, x0+9, q+8, 2), -.3, .26, 'frame', w=.08) for q in (y0, y1)]
    n = cyl('nut', (-.2, *p2(420, 803)), X, 2.9, 1.4, 6, 'steel', 2.7); cut(n, cyl('c', (.2, *p2(420, 803)), X, 1.8, 3, 6, 'dark')); P.append(bevel(n, .2, 1, 28))
    for x in (324, 354, 384): P.append(bevel(cyl('lens', (-1.3, *p2(x, 886)), X, 1.5, 1.2, 14, 'steel', 1.2), .25, 2))
    P.append(slab(R(268, 880, 306, 892, 4), -1.3, -.4, 'steel', w=.12)); P.append(slab(R(24, 18, 158, 60, 3), -.3, .26, 'dark', w=.05)); P.append(slab(R(140, 21, 155, 57), 0, .2, 'accent', w=0))
    for y0 in (740, 782, 836): P.append(slab(R(198, y0, 270, y0+8, 1), -.3, .35, 'steel', w=.08))
    P += bolts((36, 440), (110, 420, 660), 0, .5, .2); P += bolts((44,), (782, 838), 0, .55, .25); P += bolts((36, 220, 440), (914,), 0, .45, .2)
    return done('enwall21', P, 64, 128)

# ---- the X brace (enwall7), 128 x 128
def enwall7():
    scale(900/128, 128); b = body(128); P = []
    hole(b, poly((104, 118), (250, 118), (282, 140), (630, 140), (664, 118), (798, 118), (798, 672), (104, 672)), 6.5, 'dark')
    for x in (90, 808): grv(b, x, 124, x+5, 894, .9)
    grv(b, 5, 108, 895, 114, .9); grv(b, 98, 712, 804, 718, 1.0)
    for x in (30, 842): hole(b, R(x, 156, x+30, 224, 3), 2.2)
    hole(b, R(362, 720, 542, 776, 6), 1.6, 'dark'); hole(b, R(104, 742, 206, 774, 3), .6, 'dark'); hole(b, R(696, 742, 798, 774, 3), .6, 'dark')
    for x in (204, 694): grv(b, x, 6, x+5, 104, .7)
    hole(b, R(300, 826, 600, 886, 4), .5, 'paint'); hole(b, R(5, 858, 86, 864), .7); hole(b, R(814, 858, 895, 864), .7)
    P.append(bevel(b, .2, 1, 28))
    prof = [(-6.8, 116)]
    for k in range(5): t = 122+111*k; prof += [(-6.2, t), (-4.2, t+22), (-4.2, t+74), (-6.2, t+96)]
    prof.append((-6.8, 676)); P.append(loft('sheet', [[(x, 103/S, H-y/S) for x, y in prof], [(x, 799/S, H-y/S) for x, y in prof]], 'frame'))
    for m in (0, 1):   # scalloped edges of the recess
        f = lambda x: 900-x if m else x; q = poly(*[(f(x), y) for x, y in ((102, 200), (130, 236), (130, 330), (106, 366), (106, 366.5), (130, 402), (130, 496), (106, 532), (106, 532.5), (130, 568), (130, 640), (102, 668))]); P.append(slab(q if not m else q[::-1], -4.4, -2.6, 'paint', w=.15))
        P += bolts((f(117),), (260, 310, 426, 472, 592), -2.6, .5, .25)
    P.append(beam((104, 142), (796, 674), 88, -4.6, -.35, 'paint', .8, .25));
    for a, c in (((796, 142), (478, 386)), ((422, 430), (104, 674))): P.append(beam(a, c, 88, -4.6, -.9, 'paint', .8, .25))
    for a, c, x in (((225, 235), (395, 366), -.35), ((505, 450), (675, 581), -.35), ((675, 235), (520, 354), -.9), ((380, 462), (225, 581), -.9)): P.append(beam(a, c, 50, x-.2, x+.35, 'frame', .1, .12))
    for sx, x in ((1, -.35), (-1, -.9)):
        for t in (.155, .845):
            for o in (-30, 30): cx, cy = 86+728*t, 128+560*t; dx, dy = .61*o, -.79*o; px = cx+dx; px = px if sx == 1 else 900-px; P.append(bolt(px, cy+dy, x, .6, .3))
    y, z = p2(450, 408); P += [bevel(cyl('boss', (-1, y, z), X, 7.6, 1.6, 8, 'steel', 7.1), .25, 2), bevel(cyl('washer', (.5, y, z), X, 4.2, .6, 24, 'frame', 3.8), .15, 1), bevel(cyl('head', (1.0, y, z), X, 2.7, 1.4, 6, 'steel', 2.5), .25, 2)]
    for k in range(8): a = math.pi*k/4+math.pi/8*0; P.append(cyl('b', (.55, y+5.7*math.cos(a), z+5.7*math.sin(a)), X, .5, .35, 6, 'steel', .42))
    P.append(slab(R(218, 20, 682, 96, 6), -.3, .9, 'paint', .25, .25, 2)); P += [slab(R(x, 38, x+7, 58), .5, 1.1, 'dark', w=0) for x in (232, 662)]; P += bolts((300, 450, 600), (34, 82), .9, .4, .2)
    P.append(slab(poly((262, 100), (638, 100), (618, 132), (282, 132)), -3, .3, 'paint', .2, .2))
    P += bolts((100, 800), (28,), 0, .9, .4, 6); P += bolts((54, 150, 750, 850), (88,), 0, .8, .35)
    for x0 in (22, 820): P.append(slab(R(x0, 244, x0+58, 838, 5), -.3, .35, 'paint', w=.15)); P += bolts((x0+10, x0+48), (256, 540, 826), .35, .45, .2); P += [cyl('bar', (-1.2, x0/S+1, H-q/S), Y, .6, 6.4, 8, 'steel') for q in (180, 200)]
    P.append(slab(R(100, 680, 802, 708, 3), -.4, .5, 'frame', .15, .15)); P += bolts((190, 712, 320, 580, 450), (694,), .5, .5, .22)
    P.append(slab(R(372, 728, 532, 768, 4), -1.8, -.2, 'steel', .15, .12)); P += [bevel(cyl('bar', (-.1, x/S, H-758/S), Y, .5, 11.4, 8, 'steel'), .05, 1) for x in (114, 706)]
    P.append(slab(R(306, 832, 594, 882, 4), -.6, .1, 'frame', w=.12)); P += bolts((318, 582), (842, 872), .1, .4, .18)
    for x in (108, 740): P.append(slab(R(x, 838, x+54, 868, 3), -.3, .5, 'steel', .15, .12))
    P += bolts((230, 270, 630, 670), (800,), 0, .5, .2); P += bolts((44, 856), (878,), 0, .5, .2)
    return done('enwall7', P, 128, 128)

# ---- pipe sets, they stand on the wall
def label(r, x, mat='paint'): return slab(r, x-.1, x+(.26 if mat == 'paint' else .34), mat, w=0)
def sopanel18():
    scale(7.28, 128); P = []
    P += [vp(65, 7, 0, 590, 1.6), ring(65, 10, 552, 578, 1.6), ring(65, 10, 0, 14, 1.6)]+[slab(R(47, y, 83, y+12, 3), 0, 1.4, 'steel', .1, .1) for y in (120, 300, 450)]+[ring(65, 9, y+2, y+10, 1.6) for y in (120, 300, 450)]
    P += [slab(R(4, 587, 80, 742, 4), 0, 3.4, 'paint', .35, .2, 2), slab(R(12, 598, 72, 664, 3), 3.2, 3.75, 'frame', .1, .12)]; P += bolts((13, 71), (680, 733), 3.4, .32, .15)
    P += [slab(R(20, 610, 45, 652, 2), 3.6, 4.6, 'accent', .25, .12), slab(R(50, 612, 66, 650, 2), 3.6, 4.1, 'dark', w=.08)]+[slab(R(18, 688+9*k, 66, 693+9*k), 3.2, 3.75, 'dark', w=0) for k in range(4)]
    v = plate('vent', R(146, -8, 356, 100, 8), 0, 6.0, 'paint', .6); hole(v, R(164, 14, 344, 58, 3), 2.6, 'dark', 6.0); P.append(bevel(v, .25, 2)); P += [slab(R(162, 17+9*k, 346, 21+9*k), 3.6, 5.7, 'steel', w=0) for k in range(5)]
    P.append(slab(R(156, 8, 352, 13), 5.6, 6.3, 'steel', w=.1)); P.append(slab(poly((137, 78), (160, 78), (160, 108), (240, 112), (240, 126), (152, 126), (137, 112)), 0, 2.2, 'dark', .2)); P += bolts((160, 342), (70, 88), 5.9, .4, .2)
    P += [tube([(256, 70), (256, 158), (327, 160), (327, 930)], 11, [4.2, 3.6, 2.6, 2.4], 'frame', 12, 34, 6), tube([(292, 70), (292, 126), (354, 128), (354, 930)], 10, [4.2, 3.8, 2.6, 2.2], 'frame', 12, 34, 6)]
    P += [bevel(cyl('collar', (4.2, *p2(x, 112)), Z, 2.0, 1.8, 14, 'steel'), .15, 1) for x in (256, 292)]
    P += [vp(394, 17, 0, 932, 3.4, 'frame', 16), vp(428, 9, 0, 932, 2.4, 'frame', 12)]
    for y0, y1 in ((118, 134), (143, 174), (248, 279)): P.append(slab(R(366, y0, 452, y1, 5), 0, 6.3, 'paint', .4, .2)); P += bolts((374, 444), ((y0+y1)/2,), 6.2, .45, .25)
    P += [ring(394, 21, 84, 106, 3.4, 'paint', 16), ring(394, 18.4, 298, 309, 3.4, 'accent', 16), ring(394, 18.4, 335, 346, 3.4, 'accent', 16), ring(428, 12, 190, 226, 2.4), ring(428, 12, 800, 842, 2.4), ring(428, 12, 60, 98, 2.4)]
    P += [slab(R(254, 185, 314, 263, 10), 0, 4.0, 'paint', .5, .25, 2), slab(R(264, 197, 304, 251, 4), 3.8, 4.35, 'paint', .1, .12)]+[hp(y, 6, 304, 352, 2.6, 'steel') for y in (207, 246)]; P += bolts((270, 298), (204, 244), 4.35, .28, .15)
    P += [ring(327, 15, 272, 290, 2.5), ring(354, 13, 272, 326, 2.3, 'paint')]
    P.append(slab(poly((214, 540), (290, 540), (306, 522), (344, 522), (344, 690), (344, 706), (282, 706), (270, 694), (214, 694), (208, 686), (208, 548)), 0, 1.6, 'dark', .2)); P.append(ring(327, 17, 530, 690, 2.4, 'paint', 14))
    for y0 in (534, 621): P.append(slab(R(209, y0, 295, y0+73, 11), 0, 4.2, 'paint', .5, .25, 2)); P.append(slab(R(226, y0+12, 280, y0+58, 4), 4.0, 4.5, 'frame', .12, .1)); P += bolts((218, 287), (y0+12, y0+60), 4.2, .32, .16)
    P += [label(R(240, 554, 272, 582), 4.5), label(R(242, 555, 270, 562), 4.5, 'accent'), label(R(230, 640, 276, 674), 4.5)]
    P += [ring(394, 22, 650, 884, 3.4, 'paint', 16), ring(394, 24, 640, 652, 3.4, 'steel', 16)]
    y, z = p2(394, 690); P += [bevel(cyl('valve', (5.6, y, z), X, 2.6, 1.6, 18, 'steel', 2.3), .2, 1), beam((382, 702), (406, 678), 7, 7.0, 7.7, 'accent', w2=.1)]
    P += [slab(R(312, y, 368, y+9, 2), 0, 4.5, 'steel', .1, .12) for y in (420, 746, 822)]
    P += [slab(R(314, 885, 368, 916, 5), 0, 4.8, 'paint', .3, .2), slab(R(372, 900, 444, 932, 5), 0, 6.4, 'paint', .4, .2)]; P += bolts((380, 436), (916,), 6.3, .45, .25); P += bolts((341,), (900,), 4.8, .45, .25)
    return done('sopanel18', P, 64, 128, False)

def sopanel20():
    scale(7.28, 128); P = [vp(49, 5, 0, 760, 1.7), vp(201, 14.5, 0, 932, 3.0, 'frame', 16)]
    P += [tube([(93, 0), (93, 640), (64, 652), (64, 770)], 3.4, 2.0, 'steel', 8, 14), vp(118, 20, 0, 322, 3.6, 'frame', 16), cyl('cone', (3.6, *p2(118, 350)), Z, 11/S, 28/S, 16, 'frame', 20/S), vp(118, 11, 345, 932, 3.0, 'frame', 12)]
    P += [tube([(49, 76), (148, 76), (148, 932)], 9.5, [1.7, 4.4, 2.2], 'frame', 12, 24, 5), ring(148, 13, 205, 226, 2.4), ring(118, 24, 302, 326, 3.6, 'paint', 16), ring(118, 24, 212, 236, 3.6, 'paint', 16)]
    for y0 in (97, 682): P += [slab(R(28, y0, 82, y0+38, 3), 0, 3.6, 'paint', .4, .2, 2), slab(R(38, y0+8, 72, y0+30, 2), 3.4, 3.85, 'frame', w=.08)]; P += bolts((34, 76), (y0+7, y0+31), 3.5, .24, .14)
    P += [slab(R(38, 34, 142, 57, 4), 0, 6.6, 'paint', .35, .2), slab(R(184, 88, 218, 167, 4), 0, 5.6, 'paint', .35, .2, 2), cyl('dial', (5.5, *p2(201, 148)), X, 1.4, .4, 14, 'steel', 1.2), slab(R(192, 98, 210, 130, 2), 5.4, 5.85, 'dark', w=.08)]; P += bolts((46, 134), (46,), 6.6, .42, .22)
    P += [slab(R(97, 235, 224, 297, 5), 0, 6.8, 'paint', .4, .25, 2), label(R(142, 248, 200, 282), 6.8)]; P += bolts((106, 215), (244, 288), 6.7, .42, .22)
    for y in (441, 607): P.append(slab(R(84, y, 160, y+12, 3), 0, 5.0, 'steel', .15, .12)); P += bolts((89, 155), (y+6,), 5.0, .3, .16)
    for y in (392, 800): P += [hp(y, 7.5, 124, 200, 2.8, 'frame', 12), cyl('fl', (2.8, 178/S, H-y/S), Y, 12/S, 10/S, 12, 'steel'), ring(118, 14.5, y-18, y+18, 3.0, 'frame'), ring(201, 17.5, y-20, y+20, 3.0, 'frame', 16)]
    P += [ring(148, 11, 414, 428, 2.2, 'accent')]+[ring(201, 15.8, y, y+21, 3.0, 'paint', 16) for y in (432, 479, 529)]+[ring(148, 13.5, y, y+9, 2.2) for y in (700, 716)]+[ring(148, 11.5, 724, 746, 2.2, 'paint')]
    b = plate('box', R(11, 757, 92, 920, 3), 0, 4.6, 'paint', .4); hole(b, R(28, 850, 76, 894, 3), 1.6, 'dark', 4.6); P.append(bevel(b, .22, 2)); P += [slab(R(20, 772, 82, 838, 4), 4.4, 5.1, 'frame', .15, .15), label(R(40, 784, 68, 824), 5.1), slab(R(30, 852, 74, 862), 3.0, 4.9, 'steel', w=.1)]+[slab(R(32, 868+9*k, 72, 873+9*k), 2.8, 3.8, 'steel', w=0) for k in range(3)]; P += bolts((26, 76), (778, 832), 5.1, .28, .15)
    P += [slab(R(99, 910, 164, 932, 3), 0, 5.4, 'paint', .3, .2), ring(201, 20, 892, 904, 3.0, 'steel', 16), ring(201, 18, 0, 14, 3.0, 'steel', 16), ring(118, 23, 0, 10, 3.6, 'steel', 16)]
    P += [slab(R(180, y, 222, y+12, 3), 0, 5.4, 'steel', .15, .12) for y in (600, 720)]
    return done('sopanel20', P, 32, 128, False)

def sopanel21():
    scale(7.28, 128); P = [hp(45, 11, -20, 260, 3.2, 'frame', 14)]
    for m in (0, 1):
        f = lambda x: 233-x if m else x; bx = lambda a, y0, c, y1, k=0: R(min(f(a), f(c)), y0, max(f(a), f(c)), y1, k)
        P += [vp(f(17), 8.5, 0, 932, 2.2, 'frame', 12), ring(f(17), 13, 60, 82, 2.2), ring(f(17), 11, 340, 352, 2.2), ring(f(17), 11, 235, 247, 2.2), slab(bx(4, 28, 30, 62, 4), 0, 5.2, 'paint', .3, .2)]
        P.append(tube([(f(42), 50), (f(42), 184), (f(70), 184)], 5, [3.0, 2.0, 2.4], 'steel', 10, 14)); P.append(ring(f(42), 8, 120, 142, 2.3))
        P += [slab(bx(10, 405, 50, 513, 5), 0, 1.4, 'dark', .2), slab(bx(10, 412, 26, 506, 3), 1.2, 4.6, 'frame', .2, .15), slab(bx(24, 404, 58, 416, 3), 0, 4.2, 'steel', .15, .12), slab(bx(24, 498, 58, 510, 3), 0, 4.2, 'steel', .15, .12), vp(f(44), 5, 410, 504, 2.6, 'steel', 8)]; P += bolts((f(18),), (430, 460, 490), 4.6, .3, .16)
        P += [slab(bx(4, 533, 30, 596, 3), 0, 4.8, 'paint', .3, .2), tube([(f(24), 542), (f(52), 542), (f(52), 650)], 6, 2.2, 'frame', 10, 16), ring(f(52), 9, 610, 622, 2.2), ring(f(17), 12, 612, 628, 2.2), ring(f(17), 13, 880, 912, 2.2, 'paint')]
    b = plate('box', R(60, 66, 174, 200, 14), 0, 5.2, 'paint', .6); P.append(bevel(b, .3, 2)); P += [slab(R(78, 98+10*k, 156, 103+10*k, 1), 5.0, 5.6, 'frame', w=.08) for k in range(8)]
    P += [tube([(88, 82), (88, 92), (126, 92), (140, 76), (160, 76)], 4, 5.7, 'steel', 8, 8), slab(R(134, 70, 160, 90, 3), 5, 6.4, 'frame', .15, .12)]+[vp(x, 5, 196, 212, 2.6, 'steel', 8) for x in (86, 146)]; P += bolts((72, 162), (90, 188), 5.1, .34, .18)
    g = plate('plate', R(0.5, 634, 232.5, 872, 5), 0, 5.0, 'paint', .4); hole(g, R(96, 644, 138, 656, 2), 1.5, 'dark', 5.0); hole(g, R(96, 672, 138, 692, 2), 1.5, 'dark', 5.0); hole(g, R(-10, 706, 250, 716), 1.0, 'dark', 5.0)
    for y in (737, 783, 828):
        for k in range(6): hole(g, R(45+26.4*k, y, 58+26.4*k, y+29, 2), 2.6, 'dark', 5.0)
    P.append(bevel(g, .16, 1, 28)); P += [label(R(44, 648, 76, 692), 5.0), label(R(156, 648, 188, 692), 5.0)]
    for x in (7, 208): P += [label(R(x, 726, x+18, 754), 4.95), label(R(x+3, 740, x+15, 752), 4.95, 'accent')]
    P += [slab(R(68, 860, 166, 898, 9), 0, 6.0, 'frame', .4, .25, 2), slab(R(80, 870, 154, 888, 3), 5.8, 6.4, 'steel', .1, .12)]; P += bolts((10, 223), (646, 696, 780, 862), 4.95, .4, .2)
    return done('sopanel21', P, 32, 128, False)

# ---- lattice column (sgirder1a), 32 x 32, less than one unit deep because it is seen from both sides
def girder():
    scale(450/32, 32); P = []; a, c = -.95, 0.0
    for m in (0, 1):
        f = lambda x: 450-x if m else x; bx = lambda x0, y0, x1, y1, k=0: R(min(f(x0), f(x1)), y0, max(f(x0), f(x1)), y1, k)
        P += [slab(bx(-40, -40, 36, 490), a+.1, c-.12, 'frame', w=0), slab(bx(-40, -40, 9, 490), a, c, 'frame', w=0), slab(bx(26, -40, 37, 490), a, c, 'frame', w=.06)]
        for y0, y1 in ((8, 44), (404, 440)): P.append(slab(bx(50, y0, 66, y1, 2), a, .22, 'paint', w=.08))
        P += [cyl('rivet', (c-.14, *p2(f(18), y)), X, .32, .2, 7, 'steel', .2) for y in (60, 125, 190, 260, 325, 390)]
    P += [slab(R(30, -40, 420, 22), a+.1, c-.12, 'frame', w=0), slab(R(30, 428, 420, 490), a+.1, c-.12, 'frame', w=0), slab(R(38, 15, 412, 23), a, c, 'frame', w=.05), slab(R(38, 427, 412, 435), a, c, 'frame', w=.05)]
    for m in (0, 1):
        f = lambda x: 450-x if m else x; x0, x1 = (-.5, -.12) if m else (-.92, -.52)
        P += [beam((f(40), 40), (f(410), 410), 15, x0, x1, 'frame', w2=.05), beam((f(40), 40), (f(410), 410), 4, x0-.02 if not m else x0, x1+.1, 'frame', w2=0)]
        for p, q in (((60, 60), (96, 96)), ((354, 354), (390, 390))): P.append(beam((f(p[0]), p[1]), (f(q[0]), q[1]), 27, a, .1, 'paint', w2=.1)); P += [bolt(f((p[0]+q[0])/2+d), (p[1]+q[1])/2+d, .1, .3, .16) for d in (-8, 8)]
        for y0, y1, y2 in ((0, 66, 20), (450, 384, 430)): P.append(slab(poly(*[(f(x), y) for x, y in ((30, y1), (30, y2), (74, y2))]), a+.05, -.05, 'frame', w=0))
    y, z = p2(225, 225); P += [bevel(cyl('hub', (a, y, z), X, 1.9, 1.05, 8, 'paint', 1.8), .1, 1), cyl('b', (.1, y, z), X, .6, .3, 6, 'steel', .5)]
    P += [slab(R(292, y0, 328, y1), -.4, .26, 'accent', w=.05) for y0, y1 in ((2, 13), (437, 448))]
    o = join('girder', P); print('INFO buried', cull_hidden(o, 160, 30, mirrored=False)); bm = bmesh.new(); bm.from_mesh(o.data)
    for ax, v, s in ((1, 0, -1), (1, 32, 1), (2, 0, -1), (2, 32, 1)):
        n = Vector([s if i == ax else 0 for i in range(3)]); bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=n*(v*s), plane_no=n, dist=1e-4, clear_outer=True)
    bm.to_mesh(o.data); bm.free(); return o

# ---- machine cabinet with the lagged pipe (lfwall16)
def lfwall16():
    scale(7.28, 128); b = body(); P = []
    hole(b, poly((54, 52), (414, 52), (414, 800), (352, 866), (118, 866), (54, 800)), 3.4, 'paint', taper=.3)
    for y in (4, 130, 330, 430, 640, 738): grv(b, 6, y, 38, y+4, .5); grv(b, 428, y, 460, y+4, .5)
    for x in (38, 424): grv(b, x, 6, x+4, 800, .5)
    hole(b, R(94, -30, 376, 46, 0), 1.2, 'frame'); hole(b, R(126, 872, 344, 920, 4), 3.0, 'dark'); P.append(bevel(b, .18, 1, 28))
    # upper door with the louvres
    d = plate('door', poly((66, 100), (92, 76), (378, 76), (404, 100), (404, 488), (212, 488), (196, 472), (196, 396), (178, 378), (66, 378)), -3.6, -.5, 'paint', .8)
    for y in (142, 296): hole(d, R(64, y, 92, y+46, 7), 1.4, 'dark', -.5)
    hole(d, poly((336, 412), (366, 382), (390, 382), (390, 478), (336, 478)), 1.6, 'dark', -.5); hole(d, R(352, 324, 420, 346, 4), 1.4, 'dark', -.5)
    for k in range(3): hole(d, R(112, 140+37*k, 358, 164+37*k, 10), 1.8, 'dark', -.5)
    P.append(bevel(d, .25, 2, 28))
    for k in range(3):
        y = 140+37*k; prof = [(-2.4, y+2), (.5, y+12), (.75, y+18), (.55, y+21), (-2.4, y+10)]; P.append(loft('hood', [[(x, 116/S, H-q/S) for x, q in prof], [(x, 354/S, H-q/S) for x, q in prof]], 'paint')); P += [slab(R(x, y, x+6, y+20), -2.2, .4, 'paint', w=.05) for x in (112, 352)]
    P += [slab(R(70, y+8, 86, y+38, 3), -1.8, -.2, 'steel', w=.12) for y in (142, 296)]
    P += [bevel(cyl('pivot', (-1.9, *p2(362, 335)), X, 1.7, 2.2, 14, 'steel', 1.5), .15, 1), slab(R(362, 329, 414, 341, 3), -1.6, -.1, 'steel', w=.12)]
    P += [slab(R(341, 430, 386, 474, 2), -2, -.6, 'steel', w=.1), slab(poly((350, 422), (380, 392), (380, 422)), -2, -.4, 'accent', w=.05), slab(R(217, 418, 307, 478, 3), -.6, -.22, 'paint', w=.05)]; P += bolts((102, 380), (112, 230, 360), -.5, .42, .2); P += bolts((222, 302), (423, 473), -.22, .24, .12)
    # lower plate, meter and switch
    d = plate('low', poly((66, 520), (404, 520), (404, 796), (346, 854), (124, 854), (66, 796)), -3.6, -1.5, 'paint', .7); hole(d, R(194, 520, 282, 564, 3), 1.2, 'dark', -1.5); hole(d, poly((334, 546), (390, 546), (390, 634), (376, 634), (334, 592)), 1.3, 'dark', -1.5); cut(d, cyl('c', (-6, *p2(234, 840)), X, 11.6, 8, 32, 'dark')); P.append(bevel(d, .25, 2, 28))
    P += [slab(R(340, 552, 360, 588, 2), -2.6, -.9, 'accent', .15, .12), slab(R(364, 552, 385, 588, 2), -2.6, -1.4, 'steel', w=.1), slab(R(200, 526, 276, 558, 2), -2.6, -2.0, 'steel', w=.08)]; P += bolts((100, 368), (700, 762), -1.5, .5, .25)
    # wheel round the foot of the pipe
    y, z = p2(234, 842)
    for r0, r1, a, c, m in ((11.2, 9.2, -3.4, .1, 'frame'), (6.6, 5.2, -3.4, -.6, 'steel')):
        o = cyl('ring', (a, y, z), X, r0, c-a, 32, m, r0-.3); cut(o, cyl('c', (a-1, y, z), X, r1, 8, 32, m)); P.append(bevel(o, .18, 1, 28))
    for k in range(10):
        a = 2*math.pi*k/10+.3; u, t = Vector((0, math.cos(a), math.sin(a))), Vector((0, -math.sin(a), math.cos(a))); c = Vector((-3.2, y, z)); q = [c+u*6-t*.45, c+u*9.6-t*.45, c+u*9.6+t*.45, c+u*6+t*.45]; P.append(loft('spoke', [q, [v+Vector((2.3, 0, 0)) for v in q]], 'frame'))
    # collar and the lagged pipe, which comes out of the wall and goes back in
    o = plate('collar', poly((58, 545), (58, 406), (72, 390), (172, 390), (190, 406), (190, 545), (172, 545), (172, 414), (164, 406), (84, 406), (76, 414), (76, 545)), -3.6, .5, 'frame', .15); P.append(bevel(o, .2, 1, 28))
    P.append(tube([(122, 430), (122, 446), (122, 570), (234, 672), (234, 836), (234, 850)], 35, [-6.5, -1.0, -1.0, -1.0, -1.0, -6.5], 'paint', 18, 46, 6))
    P += [ring(122, 38, 514, 534, -1.0, 'frame', 18), ring(234, 37, 694, 748, -1.0, 'steel', 18), ring(234, 41, 764, 778, -1.0, 'steel', 18), ring(234, 38.5, 690, 698, -1.0, 'frame', 18)]
    for m in (0, 1):
        f = lambda x: 466-x if m else x
        P.append(slab(poly(*[(f(x), y) for x, y in ((6, 812), (44, 812), (116, 868), (116, 916), (6, 916))]), -.5, .5, 'frame', .15, .18)); P += [bolt(f(68), 874, .5, .7, .3), bolt(f(20), 900, .5, .45, .2)]
        P += [slab(poly(*[(f(x), y) for x, y in ((8, y0+14), (34, y0), (34, y0+150), (8, y0+136))]), -.3, .4, 'frame', .25, .1) for y0 in (12, 312, 620)]; P += bolts((f(20),), (60, 130, 360, 430, 670, 738), .4, .4, .18)
        P.append(slab(R(min(f(60), f(80)), 6, max(f(60), f(80)), 40, 3), -.3, .3, 'steel', w=.1))
    P.append(slab(R(104, -20, 366, 40, 4), -1.3, -.15, 'frame', w=.15)); P += bolts((120, 350), (26,), -.15, .4, .2)
    return done('lfwall16', P, 64, 128)
