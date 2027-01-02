# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Body scanner of Mars City's security checkpoint. Faces +y, right half, mirrored at x = 0.
It is modelled as a straight column, z along its length, and then bent forwards over the visitor: straight up to z = 88, a quarter circle around y = 42, z = 88, then level"""
import bmesh
from kit import *
from office import rr, X, Y, Z
from washroom import disc
from airlock import bolt, halve

ARC, TOP, END = 72.26, 160.26, 228.0; FRONT, BACK = 10.0, -17.2   # the scanning eye runs in the channel: it needs x +-16 and y down to -10
def bent(o):
    """bends a straight part along the scanner's path. It is sliced first, because kit.bevel() joins flat faces"""
    zs = [v.co.z for v in o.data.vertices]; bm = bmesh.new(); bm.from_mesh(o.data)
    if max(zs)-min(zs) > 3:
        for z in rows(-6, END): bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=(0, 0, z), plane_no=(0, 0, 1), dist=.004)
    bm.to_mesh(o.data); bm.free()
    for v in o.data.vertices:
        x, y, z = v.co; r = 42-y
        if z > TOP: v.co = (x, 42+z-TOP, 88+r)
        elif z > 88: a = (z-88)/ARC*math.pi/2; v.co = (x, 42-r*math.cos(a), 88+r*math.sin(a))
    return o
def rows(a, b, step=3.8):
    """heights at which a long part needs vertexes to follow the bend"""
    n = max(1, round((min(b, TOP)-max(a, 88))/step)) if b > 88 and a < TOP else 0
    return sorted({round(z, 3) for z in [a, b]+[max(a, 88)+(min(b, TOP)-max(a, 88))*i/n for i in range(n+1) if n]})
half = lambda z: 44 if z < TOP+24 else max(6, 44*math.sqrt(max(0, 1-((z-TOP-24)/43.9)**2)))   # the arm's round nose
def groove(z, w=24, lo=4, hi=214, r=24, p=2.6):
    """half the width of the channel at height z"""
    t = max(0, (lo+r-z)/r, (z-hi+r)/r); return w*max(.0, 1-min(1, t)**p)**(1/p)
def strip(q, a, b, m, e=.12, s=2):
    """profile q in x, y along the scanner"""
    o = loft('s', [[(x, y, z) for x, y in q] for z in rows(a, b)], m); return bevel(o, e, s, 30) if e else o
def front(q, y0, y1, m, e=.12, s=2):
    """plate with the outline q in x, z that faces the visitor"""
    o = loft('p', [[(x, y, z) for x, z in q] for y in (y0, y1)], m); return bevel(o, e, s, 30) if e else o
box = lambda x0, z0, x1, z1, r=.5: rr(x0, z0, x1, z1, r)

def channel(d, w=24, lo=4, hi=214, r=24):
    near = [lo+r*(1-math.cos(math.pi/2*i/10)) for i in range(11)]; far = [hi-r*(1-math.cos(math.pi/2*i/10)) for i in range(11)]; Zs = sorted({round(z, 3) for z in near+far+rows(lo+r, hi-r)})
    return loft('c', [[(x, y, z) for x, y in ((-k, 20), (k, 20), (k, d), (-k, d))] for z in Zs for k in [max(.6, groove(z, w, lo, hi, r))]], 'frame')

def scanner():
    P = []
    # shell: one long casting with a round nose, the channel cut out of it, a rolled lip around the channel
    Zs = sorted({round(z, 3) for z in rows(-6, END-.6)+[TOP+24+43.3*math.sin(math.pi/2*i/14) for i in range(15)]}); shell = loft('shell', [[(x, y, z) for x, y in rr(-half(z), BACK, half(z), FRONT, min(3.2, half(z)*.5))] for z in Zs], 'paint')
    cut(shell, channel(-13.4)); seams = [loft('g', [[(x, y, z) for x, y in rr(-46, BACK-2, 46, FRONT+2, 1)] for z in (c-.22, c+.22)], 'dark') for c in (34, 92, 156)]
    inner = [loft('g', [[(x, y, z) for x, y in rr(-half(c)+.55, BACK+.55, half(c)-.55, FRONT-.55, 2.6)] for z in (c-2, c+2)], 'dark') for c in (34, 92, 156)]
    for g, i in zip(seams, inner): cut(g, i)
    pocket = loft('k', [[(x, y, z) for x, y in ((30, FRONT-15.5), (50, FRONT-15.5), (50, 20), (30, 20))] for z in rows(102, 138)], 'dark'); vent = [front(box(30.5, 1.5, 50, 25.5, 1), 8.6, 20, 'dark', 0), loft('v', [[(x, y, z) for y, z in rr(-7, 1.5, 20, 25.5, 1)] for x in (42.8, 50)], 'dark')]
    cut(shell, *seams, pocket, *vent); P.append(bevel(shell, .3, 3, 34))
    # channel: side rails with clips, toothed belt, guide shoes, end buffers
    for s in (1,):
        P += [strip([(s*x, y) for x, y in ((24.2, 3.2), (19.6, 3.2), (19.0, 2.6), (19.0, 1.2), (20.6, .6), (20.6, -1.4), (19.0, -2.0), (19.0, -3.4), (19.6, -4), (24.2, -4))], 24, 193, 'steel', .15, 2)]
        P += [strip([(24.2, 8.2), (22.9, 8.2), (22.9, 5.4), (24.2, 5.4)], 20, 197, 'rubber', .15, 2), strip([(24.2, -7.6), (21.2, -7.6), (21.2, -10.6), (24.2, -10.6)], 24, 193, 'dark', .2, 2)]
        for z in range(30, 192, 18): P += [front(box(20.2, z-2, 24.3, z+2, .4), 2.8, 4.5, 'frame', .12), bolt((22.2, 4.5, z), Y, .55, .3)]+[front(box(16.8, z-2.4, 21.4, z+2.4, .4), -13.4, -11.6, 'frame', .12), bolt((19, -11.6, z), Y, .6, .3)]
    P += [strip([(-6.4, -13.6), (6.4, -13.6), (6.4, -11.5), (5.4, -11.5), (5.4, -12.4), (-5.4, -12.4), (-5.4, -11.5), (-6.4, -11.5)], 14, 206, 'steel', .1, 1), strip([(-4.7, -12.8), (4.7, -12.8), (4.7, -11.9), (-4.7, -11.9)], 14, 206, 'rubber', .06, 1)]
    P += [front(box(-4.7, z, 4.7, z+1.35, .2), -12.0, -11.15, 'rubber', .1, 1) for z in [14.6+2.7*i for i in range(71)]]
    P += [front(box(9.2, z, 14.6, z+5, .7), -13.4, -12.2, 'dark', .15) for z in range(40, 190, 24)]
    P += [front([(-9, 9.2), (9, 9.2), (9, 13.4), (6, 14.6), (-6, 14.6), (-9, 13.4)], -13.4, -8.8, 'frame', .4, 3), front(box(-9, 205, 9, 208.5, 1), -13.4, -8.8, 'frame', .4, 3)]+[bolt((x, -8.8, z), Y, .7, .35) for x in (6.4,) for z in (11.4, 206.8)]
    P += [front(box(12, 8.6+0*k, 16.5, 12, .6), -13.4, -11.4, 'steel', .2) for k in (0,)]
    # red warning lamps where the column turns into the arm
    dome = lambda z, w, h, m, up: loft('dome', [[(38.2+w*c*math.cos(a), -1.0+up+w*h/.7*q, z+w*c*math.sin(a)) for a in [2*math.pi*i/36 for i in range(36)]] for c, q in ((1, 0), (.96, .3), (.82, .58), (.58, .82), (.3, .96), (.08, 1))], m)
    for z, r in ((112, 7.0), (128, 5.2)):
        P += [disc((38.2, -5.6, z), Y, r, 3.2, 'frame', .35, 40), disc((38.2, -2.6, z), Y, r*.84, 1.7, 'steel', .2, 40), dome(z, r*.7, .42, 'steel', 0), dome(z, r*.42, .3, 'lamp', r*.36), disc((38.2, -1+r*.22, z), Y, r*.5, r*.16, 'dark', .1, 36)]
        P += [bolt((38.2+r*.92*math.cos(a), -2.4, z+r*.92*math.sin(a)), Y, .42, .25) for a in [math.pi/4+math.pi/2*i for i in range(4)] if 38.2+r*.92*math.cos(a) < 43.6]
    P += [strip([(30.2, -5.4), (43.8, -5.4), (43.8, -4.6), (30.2, -4.6)], 102.3, 137.7, 'frame', .08, 1)]
    # cooling vents at the foot
    P.append(front(box(31, 2, 43.6, 25, .9), 8.4, 9.7, 'accent', .2)); P.append(bevel(loft('sv', [[(x, y, z) for y, z in rr(-6.4, 2, 9.2, 25, .9)] for x in (42.6, 43.9)], 'accent'), .2, 2, 30))
    g = P[-2], P[-1]; cut(g[0], *[front(box(33+(k % 2)*4.6, 5+k*2.6, 37+(k % 2)*4.6, 6.5+k*2.6, .5), 9.1, 12, 'dark', 0) for k in range(7)]); cut(g[1], *[loft('sl', [[(x, y, z) for y, z in rr(-4.4+(k % 2)*5.6, 5+k*2.6, .6+(k % 2)*5.6, 6.5+k*2.6, .5)] for x in (43.3, 46)], 'dark') for k in range(7)])
    P += [bolt((x, 9.7, z), Y, .5, .25) for x in (32.6, 42) for z in (3.6, 23.4)]
    # sockets beside the channel, service hatch and fasteners
    P += [front(box(27, 38.6, 33.4, 45.4, .8), 9.4, 10.7, 'frame', .25, 3), disc((30.2, 10.6, 42), Y, 2.1, .7, 'steel', .15, 28), disc((30.2, 11.2, 42), Y, 1.3, .25, 'dark', .05, 24)]+[bolt((x, 10.7, z), Y, .35, .2) for x in (28, 32.4) for z in (39.6, 44.4)]
    P += [bolt((x, 10, z), Y, .75, .35, 'steel', 'socket') for x, z in ((27.6, 31), (41, 31), (41, 37.2), (28, 88.6), (41, 88.6), (28, 95.4), (41, 95.4), (28, 146), (41, 146), (27.6, 160), (41, 160), (27.6, 180), (38.4, 188), (31, 201), (17, 219.6))]
    P += [disc((33.4, 9.9, 172), Y, 3.2, .7, 'steel', .2, 32), disc((33.4, 10.5, 172), Y, 2.5, .35, 'dark', .1, 28), disc((8, 9.9, 219.5), Y, 1.6, .6, 'steel', .15, 24), disc((8, 10.4, 219.5), Y, 1.05, .3, 'dark', .08, 20)]
    hatch = lambda y, z0, z1: bevel(loft('h', [[(x, a, z) for a, z in rr(-12, z0, 5, z1, 1)] for x in (43.7, 44.5)], 'paint'), .22, 2, 30)
    P += [hatch(0, 164, 180)]+[bolt((44.5, y, z), X, .5, .25) for y in (-10.6, 3.6) for z in (165.4, 178.6)]+[bevel(loft('lr', [[(x, a, z) for a, z in rr(-8, 169+3*k, 1, 170.2+3*k, .4)] for x in (44.3, 44.8)], 'dark'), .08, 1, 30) for k in range(3)]
    # back and top: cable duct with saddles, lifting eyes
    P += [strip([(8, BACK+.3), (18, BACK+.3), (17, BACK-1.9), (9, BACK-1.9)], 96, 196, 'frame', .3, 3)]+[front(box(6.6, z, 19.4, z+3, .5), BACK+.3, BACK-2.4, 'steel', .2) for z in (100, 128, 156, 184)]
    for o in P: [bent(k) for k in (o if isinstance(o, list) else [o])]
    # foot
    P += [bevel(loft('foot', [[(x, y, z) for x, y in rr(-45.4+i, BACK, 45.4-i, FRONT+1.8-i, 1.2)] for z, i in ((-7, 0), (-3.2, 0), (-2.4, .8))], 'rubber'), .15, 2, 30)]+[bolt((x, FRONT+.9, -4.6), Y, .8, .5, 'steel') for x in (14, 30)]
    # screen pods: barrel through the column, dark swivel ring, head turned towards the visitor
    c, n = Vector((32.6, 20.5, 65)), Vector((-math.sin(math.radians(19)), math.cos(math.radians(19)), 0)); ring = lambda q, m, seg=64, at=(35.2, 0, 65), ax=Y: (lambda F: loft('r', [[Vector(at)+Vector(ax)*h+(F@Vector((r*math.cos(a), r*math.sin(a), 0))) for a in [2*math.pi*i/seg for i in range(seg)]] for r, h in q], m))(Vector(Z).rotation_difference(Vector(ax)).to_matrix())
    pod = ring([(26, BACK), (27, BACK+1), (27, -3), (26.4, -2.4), (26.4, -1.6), (27, -1), (27, 6.4), (26.2, 7.4), (23, 7.8)], 'paint'); cut(pod, channel(-30, 24.3)); P.append(pod)   # a little wider than the shell's channel, or the two would share its floor
    P += [ring([(21.5, 7.2), (21.5, 9.2), (20.2, 10.4), (19, 10.6)], 'steel', at=(38.4, 0, 65)), ring([(17.6, 9.8), (18.4, 10.6), (18.4, 12.4), (17.4, 13.0)], 'rubber', at=(36.6, 0, 65))]+[bolt((35.2+24.9*math.cos(a), 7.3, 65+24.9*math.sin(a)), Y, .75, .5) for a in [math.radians(k) for k in (-78, -52, -26, 0, 26, 52, 78)]]
    b = c-n*8.4; P.append(ring([(12.4, 0), (14.2, .8), (15.1, 2.2), (15.1, 4.2), (14.7, 4.5), (14.7, 5.1), (15.1, 5.4), (15.1, 7.7), (14.6, 8.6), (13.9, 8.9), (13.3, 8.6), (13.1, 7.6)], 'paint', 72, b, n)); P.append(ring([(13.2, 7.3), (13.2, 8.1)], 'dark', 48, b, n))
    P += [disc(b+n*3.2+Vector((0, 0, s*15.0)), Vector((0, 0, s)), 1.6, .7, 'steel', .15, 24) for s in (-1, 1)]+[hose('lead', [(48, 9.8, 52), (50, 13, 51), (48.4, 16.2, 53), (44.6, 16.4, 56)], .75, 'rubber', 10, 8), hose('lead', [(51, 9.6, 54.4), (53, 13.4, 53.6), (50.6, 16.8, 55.8), (45.8, 17, 58)], .55, 'rubber', 10, 8)]
    o = join('bioscanner', P); halve(o, (1, 0, 0)); return o

def screens():
    """the two screens, a little further out than the game has them, in front of the rim around them"""
    l, r = [(-20.2, 16.83), (-44.6, 25.23)], [(44.6, 25.23), (20.2, 16.83)]
    return [(m, (*a, 52.1), (*b, 52.1), (*b, 77.9), (*a, 77.9)) for m, (a, b) in (('textures/common/entitygui', l), ('textures/common/entitygui2', r))]

SOLID = [((-44, -17, -7), (44, 10, 88)), ((-61, -17, 38), (61, 7, 92)), ((-48, 7, 50), (-19, 24, 80)), ((19, 7, 50), (48, 24, 80)), ([(-17, 88), (10, 88), (19, 111), (0, 130)], -44, 44), ([(0, 130), (19, 111), (42, 120), (42, 147)], -44, 44), ('column', [(-44, 42), (44, 42), (44, 66), (33, 95), (13, 110), (-13, 110), (-33, 95), (-44, 66)], 120, 147)]
