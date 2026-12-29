# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""EnPro, caverns, Communications: sliding doors with an interlocking middle, the cave door in its frame, ceiling pump, server rack,
girders under the walkways. The doors stand in the plane x = 0 and look the same from both sides, like the game's."""
from kit import *
from office import rr, X, Y, Z
from washroom import disc, tube
from airlock import bolt
from station import F, H, W, round_, turned, ring
from delta import both

def flat(objs):
    out = []
    for o in objs: out += flat(o) if isinstance(o, (list, tuple)) else [o]
    return out
def both_x(objs):
    """the same parts once more on the other side of x = 0, as a real copy"""
    q = flat(objs); return q+moved([link(bpy.data.objects.new('twin', o.data.copy())) for o in q], Matrix.Scale(-1, 4, X))
def strut(a, b, w, x0, x1, m, e=.15, s=2):
    """flat bar from a to b in the y, z plane, w wide"""
    a, b = Vector(a), Vector(b); n = (b-a).normalized(); n = Vector((-n.y, n.x))*w/2
    return W([tuple(a+n), tuple(a-n), tuple(b-n), tuple(b+n)], x0, x1, m, e, s)
def flip(q): return [(-y, z) for y, z in q][::-1]
OX = (1, 0, 0)
def rod(pts, r, m='steel', n=12):
    """straight wire through the points, sharp bends"""
    q = [Vector(p) for p in pts]; return [cyl('rod', tuple(a-(b-a).normalized()*r*.6), tuple((b-a).normalized()), r, (b-a).length+r*1.2, n, m) for a, b in zip(q, q[1:])]
stud = lambda y, z, x=1.9, r=.75, h=.3: bolt((x, y, z), OX, r, h, 'steel', 'socket')

# ---- EnPro sliding door: the right leaf's bow reaches round the hexagonal lock plate of the left one ----
def grid(P, q, face, floor, sgn):
    """framed window with a wire grid, cut into the plate 'face'"""
    q = [(sgn*y, z) for y, z in q][::sgn]; cut(face, W(q, floor, 9, 'dark', 0))
    rim = loft('rim', [[(x, y, z) for y, z in inset(q, k)] for x, k in ((1.6, -2.3), (1.95, -2.3), (2.75, -1.1), (2.75, 0))], 'paint'); cut(rim, W(inset(q, .35), 0, 9, 'dark', 0)); P.append(bevel(rim, .18, 3, 30))
    y0, y1, z0, z1 = min(y for y, _ in q), max(y for y, _ in q), min(z for _, z in q), max(z for _, z in q); W0 = [W(rect(y0-1, z0+k*2.6, y1+1, z0+k*2.6+.62), floor+.35, floor+.8, 'frame', 0) for k in range(int((z1-z0)/2.6)+1)]+[W(rect(y0+k*2.6, z0-1, y0+k*2.6+.62, z1+1), floor+.6, floor+1.05, 'frame', 0) for k in range(int((y1-y0)/2.6)+1)]
    mesh = join('mesh', W0); clip = W(inset(q, -.2), -9, 9, 'steel', 0); bm = bmesh.new(); bm.from_mesh(mesh.data)
    for (ya, za), (yb, zb) in zip(q, q[1:]+q[:1]):   # keep what lies inside the window
        n = Vector((0, zb-za, ya-yb)); c = Vector((0, sum(y for y, _ in q)/len(q), sum(z for _, z in q)/len(q))); n = -n if (c-Vector((0, ya, za))).dot(n) > 0 else n
        bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=(0, ya, za), plane_no=n, dist=.001, clear_outer=True)
    bm.to_mesh(mesh.data); bm.free(); bpy.data.objects.remove(clip); P.append(mesh)
WIN = [[(12, 97), (12, 112.5), (15, 115), (50, 115), (53.5, 111), (53.5, 99), (50, 94.5), (33, 88), (27, 88.4)], [(29.5, 47), (29.5, 73), (33, 79.5), (47, 86.5), (53.5, 82), (53.5, 38), (47, 33.5), (33, 40.5)], [(12, 8.5), (12, 23), (27, 31.6), (33, 32), (50, 25.5), (53.5, 21), (53.5, 15), (45, 5), (15, 5)]]
def enpro(s):
    """s = 1: left leaf with the lock plate, y 0..60; s = -1: right leaf with the bow, y -60..0"""
    P = []; body = [(.0, 0), (60, 0), (60, 120), (0, 120), (0, 88.9), (18.5, 77.8), (18.5, 41.6), (0, 30.3)]; T = lambda q: [(s*y, z) for y, z in q][::s]
    half = [W(T(body), 0, 1.0, 'dark', 0)]; face = W(T(body), .8, 1.9, 'frame', 0)
    for q in WIN: grid(half, q, face, .15+.85, s)
    for q in ([(2.5, 92), (9.5, 95.2), (9.5, 116), (2.5, 116)], [(2.5, 4), (9.5, 4), (9.5, 24.8), (2.5, 28)]): cut(face, W(T(q), 1.5, 9, 'dark', 0)); half += [W(T([(3.4, z), (8.6, z), (8.6, z+2.2), (3.4, z+2.2)]), 1.4, 1.8, 'paint', .12) for z in [q[0][1]+4+k*3.6 for k in range(5)]]
    half.append(bevel(face, .22, 3, 30))
    # clasp beside the lock: seam plate, two hazard strips, studs along the ribs
    lock = [(18.7, 40), (22.4, 42.4), (22.4, 77), (18.7, 79.4)]; half += [W(T(lock), 1.6, 2.2, 'paint', .15), W(T([(23.2, 52), (26.4, 52), (26.4, 67.5), (23.2, 67.5)]), 1.6, 2.15, 'dark', .1)]+[W(T([(23.8, z), (25.8, z+1.2), (25.8, z+3), (23.8, z+1.8)]), 2.0, 2.3, 'accent', .06, 1) for z in (53, 56.4, 59.8, 63.2)]
    half += [stud(s*y, z) for y, z in ((20.6, 45), (20.6, 74.4), (14, 87.4), (14, 32), (57, 5), (57, 60), (57, 115), (42, 90.6), (42, 29.6), (26, 82.6), (26, 37), (5.9, 90.8), (5.9, 28.9), (30, 2.4), (30, 117.6))]
    half += [W(T([(56, 8), (58.6, 5.4+4), (58.6, 48), (56, 48)]), 1.8, 2.1, 'steel', .1, 1), W(T([(56, 72), (58.6, 72), (58.6, 110), (56, 110)]), 1.8, 2.1, 'steel', .1, 1)]
    if s > 0:   # lock plate: thin, the bow slides over it
        hexa = [(-18, 41.6), (0, 30.9), (19, 41.9), (19, 77.5), (0, 88.4), (-18, 77.8)]; p = W(hexa, 0, .52, 'steel', 0); half.append(p)
        half += [W(inset(hexa, 2.2), .4, .66, 'paint', .08, 1), disc((.45, 0, 59.7), OX, 7.6, .3, 'accent', .06, 48), disc((.45, 0, 59.7), OX, 6.9, .32, 'steel', .08, 48)]+[strut((-math.cos(.9)*5.4+k*math.sin(.9), 59.7-math.sin(.9)*5.4-k*math.cos(.9)), (math.cos(.9)*5.4+k*math.sin(.9), 59.7+math.sin(.9)*5.4-k*math.cos(.9)), 1.5, .6, .8, 'dark', .04, 1) for k in (-3.1, 0, 3.1)]
        half += [bolt((.62, y, z), OX, .7, .16, 'steel', 'socket') for y, z in ((0, 72), (0, 47.4), (-10.6, 65.8), (-10.6, 53.6), (10.6, 65.8), (10.6, 53.6))]
    else:   # bow: two plates with the lock between them
        out = [(-18.8, 41.4), (0, 31.8), (16.8, 43.4), (16.8, 76.3), (0, 87.4), (-18.8, 78)]; o = W(out, .86, 1.42, 'paint', 0); cut(o, W([(-4.5, 41.8), (-2.2, 38.8), (0, 37.9), (11.4, 44.3), (12.9, 46.4), (12.9, 74.2), (11.4, 76.1), (0, 82), (-2.2, 81.6), (-4.5, 78.5)], 0, 9, 'dark', 0)); half.append(bevel(o, .14, 2, 30))
        half += [W([(-13, 48), (-8.6, 48), (-7.2, 52), (-7.2, 68), (-8.6, 72), (-13, 72)], 1.3, 1.8, 'dark', .15), W([(-12, 50), (-9.6, 50), (-8.6, 53), (-8.6, 67), (-9.6, 70), (-12, 70)], 1.7, 2.3, 'steel', .25, 3)]+[bolt((1.4, y, z), OX, .5, .2, 'steel', 'socket') for y, z in ((-6, 44), (-6, 76), (4, 37.2), (4, 82.4), (14.9, 49), (14.9, 71))]+[W([(13.5, z), (16.1, z+1), (16.1, z+2.6), (13.5, z+1.6)], 1.38, 1.56, 'accent', .03, 1) for z in (55, 58.6, 62.2)]
    return join('enpro', both_x(half))
def enpro_lf(): return enpro(1)
def enpro_rt(): return enpro(-1)
ENPRO_LF, ENPRO_RT = [((-1.9, 0, 0), (1.9, 60, 120))], [((-1.9, -60, 0), (1.9, 0, 120))]

# ---- cave door: two plates that close like teeth, up and down ----
def plate(half, q, cuts=(), m='paint', top=1.95):
    """pressed plate that stands on the leaf with a channel around it; cuts = holes through it"""
    o = loft('plate', [[(x, y, z) for y, z in inset(q, k)] for x, k in ((1.15, 0), (1.55, 0), (top, .55))], m); cut(o, *[W(c, .5, 9, 'dark', 0) for c in cuts]); half.append(bevel(o, .14, 3, 30))
def recess(half, q, ribs=0):
    """frame and ribs for a hole that a plate has"""
    o = W(inset(q, -.7), 1.7, 2.1, 'frame', 0); cut(o, W(inset(q, .35), 0, 9, 'dark', 0)); half.append(bevel(o, .12, 2, 30)); y0, y1, z0, z1 = min(y for y, _ in q), max(y for y, _ in q), min(z for _, z in q), max(z for _, z in q); grid = []
    for k in range(ribs):
        z = z0+(z1-z0)*(k+.6)/ribs; at = []
        for (ya, za), (yb, zb) in zip(q, q[1:]+q[:1]):   # the rib ends at the sides of the hole
            if (za-z)*(zb-z) < 0: at.append(ya+(yb-ya)*(z-za)/(zb-za))
        if len(at) == 2 and abs(at[0]-at[1]) > 1.2: grid.append(W(rect(min(at), z, max(at), z+(z1-z0)/ribs*.5), 1.0, 1.6, 'steel', .1, 1))
    half += grid
def cave(up):
    tooth = [(-40, 40), (-30.2, 40), (-14.3, 70), (14.3, 70), (30.2, 40), (40, 40)]; q = tooth+[(40, 116), (-40, 116)] if up else tooth[::-1]+[(-40, -4), (40, -4)]
    half = [W(q, 0, 1.0, 'dark', 0), bevel(W(inset(q, .05), .8, 1.3, 'paint', 0), .3, 3, 30)]; bolts = []; slot = lambda z, w: rr(-w, z-.7, w, z+.7, .55, 3)
    if up:
        plate(half, [(-26, 114.6), (26, 114.6), (26, 104), (13, 88.6), (-13, 88.6), (-26, 104)][::-1], [slot(91, 6.6), slot(111.4, 6.6)])
        plate(half, [(-13.6, 86.6), (13.6, 86.6), (37.8, 42.6), (31.2, 41.2), (15, 71.6), (-15, 71.6), (-31.2, 41.2), (-37.8, 42.6)][::-1], [slot(84, 6.6)])
        half += [W(rr(-6.8, 73, 6.8, 77.6, .5), 1.7, 2.35, 'frame', .2), W(rr(-5, 74.2, 5, 76.4, .5), 2.2, 2.6, 'dark', .15), bevel(W([(-16.5, 95.6), (16.5, 95.6), (16.5, 107.6), (-16.5, 107.6)], 1.8, 2.12, 'paint', 0), .15, 2)]
        for s in (-1, 1):
            S = lambda q: [(s*y, z) for y, z in q][::s]; tri, box = S([(25.6, 83), (33, 83), (33, 60)]), S([(30, 96), (35, 96), (35, 104), (30, 104)])
            plate(half, S([(39, 114.6), (27.6, 114.6), (27.6, 103.4), (15, 88.4), (15.4, 86.4), (39, 43.6)])[::-1], [tri, box]); recess(half, tri, 11); recess(half, box, 4); bolts += [(s*y, z) for y, z in ((37, 110), (37, 90), (37, 72), (37, 54), (29.8, 111), (18.6, 87), (30, 108), (33, 45), (26, 57.4), (19.6, 69), (24, 111.6), (14, 91), (22.6, 101))]
            half.append(strut((s*20.6, 80), (s*30.4, 62.2), 1.5, 1.8, 2.15, 'frame', .15))
    else:
        tri = lambda s: [(s*y, z) for y, z in [(13.6, 27), (21.6, 27), (13.6, 14.6)]][::s]
        plate(half, [(-13, 68.6), (13, 68.6), (27.8, 39), (15, 8.6), (-15, 8.6), (-27.8, 39)][::-1], [slot(z, 9.6) for z in (25.6, 20.6, 15.6)]+[slot(61.6, 6.4), tri(1), tri(-1)]); plate(half, [(-14.8, 6.8), (14.8, 6.8), (14.8, -3), (-14.8, -3)][::-1], [slot(3.4, 6.4)])
        for s in (-1, 1):
            S = lambda q: [(s*y, z) for y, z in q][::s]; box = S([(29.6, 2), (35, 2), (35, 11), (29.6, 11)]); plate(half, S([(39, 38.8), (29.6, 38.8), (16.8, 8.4), (16.8, -3), (39, -3)])[::-1], [box]); recess(half, tri(s), 7); recess(half, box, 4)
            half.append(strut((s*17.2, 57), (s*24.8, 41.8), 1.5, 1.8, 2.15, 'frame', .15)); bolts += [(s*y, z) for y, z in ((37, 35), (37, 20), (37, 0), (31.6, 36.4), (24, 21), (19, -.4), (19, 8.6), (23.4, 38), (18.4, 32), (13, 4.4), (11, 65.4))]
        yoke = [(-13, 38.6), (-10.2, 35.6), (10.2, 35.6), (13, 38.6), (12.6, 42), (4.6, 57.4), (2.4, 59), (-2.4, 59), (-4.6, 57.4), (-12.6, 42)]; half += [bevel(W(yoke, 1.6, 2.0, 'frame', 0), .15, 2), W(inset(yoke, .9), 1.7, 2.55, 'accent', .35, 3)]   # yellow clevis plate with three pins
        for y, z in ((0, 53), (-7.4, 41.4), (7.4, 41.4)): half += [disc((2.45, y, z), OX, 2.5, .35, 'frame', .14, 32), disc((2.75, y, z), OX, 1.45, .5, 'steel', .16, 6)]
        half += [W(rr(-6.8, 64.6, 6.8, 68, .5), 1.7, 2.35, 'frame', .2)]
    half += [stud(y, z, 1.9, .8, .32) for y, z in bolts]
    return join('cave', both_x(half))
def cave_up(): return cave(True)
def cave_dn(): return cave(False)
CAVE_UP = [((-2, -40, 70), (2, 40, 116)), ([(-40, 40), (-30.2, 40), (-14.3, 70), (-40, 70)], -2, 2), ([(30.2, 40), (40, 40), (40, 70), (14.3, 70)], -2, 2)]
CAVE_DN = [((-2, -40, -4), (2, 40, 40)), ([(-30.2, 40), (30.2, 40), (14.3, 70), (-14.3, 70)], -2, 2)]

def cave_frame():
    """32 (hood 49) x 96 x 137 frame round the cave door"""
    out = [(-48, -7), (48, -7), (48, 108), (46.6, 112.2), (40.2, 118.6), (36, 120), (-36, 120), (-40.2, 118.6), (-46.6, 112.2), (-48, 108)]
    P = []; big = [(-38, 0), (38, 0), (44, 6), (44, 106), (34, 116), (-34, 116), (-44, 106), (-44, 6)]; mid = [(-32, 0), (32, 0), (40, 8), (40, 104), (32, 112), (-32, 112), (-40, 104), (-40, 8)]
    a = W(out, 9.6, 16, 'paint', 0); cut(a, W(big, 0, 30, 'dark', 0)); P.append(bevel(a, .6, 4, 25)); b = W(inset(out, 1.0), 2, 10, 'paint', 0); cut(b, W(mid, 0, 30, 'dark', 0)); P.append(bevel(b, .35, 3, 25))
    c = W(inset(out, 2.0), 0, 2.4, 'dark', 0); cut(c, W([(-40, -4), (40, -4), (40, 116), (-40, 116)], -1, 9, 'dark', 0)); P.append(c)
    P.append(W([(-33, -.8), (33, -.8), (33, .06), (-33, .06)], 2, 15.6, 'frame', .05, 1)); P += [W([(-31+k*4.2, 0), (-29.4+k*4.2, 0), (-29.4+k*4.2, .3), (-31+k*4.2, .3)], 3.4, 14.8, 'steel', .1, 1) for k in range(15)]
    for s in (-1, 1):
        S = lambda q: [(s*y, z) for y, z in q][::s]
        # posts: bolted straps, cable trunk, reveal plates
        P += [W(S([(44.8, z), (48.4, z), (48.4, z+7), (44.8, z+7)]), 8, 16.5, 'frame', .25, 3) for z in (8, 44, 84)]+[bolt((16.5, s*46.6, z+d), OX, .75, .45) for z in (8, 44, 84) for d in (1.6, 5.4)]
        P += [bevel(cyl('pipe', (6.4, s*48.6, -6), Z, 1.5, 112, 20, 'steel'), .1, 1), bevel(cyl('pipe', (10.4, s*48.4, -6), Z, 1.0, 112, 16, 'dark'), .1, 1)]+[H([(3.8, s*47.4), (13, s*47.4), (13, s*50.4), (3.8, s*50.4)][::s], z, z+2.2, 'frame', .2) for z in (4, 32, 60, 88)]
        P += [H([(4.0, s*39.2), (8.4, s*39.2), (8.4, s*40.4), (4.0, s*40.4)][::s], z0, z1, 'paint', .15) for z0, z1 in ((12, 44), (68, 100))]+[bolt((6.2, s*39.2, z), (0, -s, 0), .55, .3, 'steel', 'socket') for z in (15, 41, 71, 97)]
        # housing of the signal lamp at (12..14.6, 41..42.8, 50..62)
        n = Vector((1.8, -2.6*s, 0)).normalized(); P += [H([(11.4, s*41.4), (15.4, s*44.2), (15.4, s*46), (9, s*46), (9, s*41.4)][::s], z0, z1, 'frame', .15) for z0, z1 in ((48.4, 49.8), (62.2, 63.6))]+[H([(11.2, s*40.6), (11.9, s*41.2), (10.6, s*42.8), (9.6, s*42.4)][::s], 48.6, 63.4, 'frame', .1), H([(14.7, s*43.0), (15.5, s*43.4), (15, s*45), (14, s*44.6)][::s], 48.6, 63.4, 'frame', .1)]
        P += [strut((s*42.6, 107.6), (s*34.6, 115.6), 2.6, 15.6, 16.6, 'frame', .2)]+[bolt((16.6, s*y, z), OX, .6, .4) for y, z in ((41.6, 108.6), (35.6, 114.6))]
        P += [W(S([(44.6, z), (47.4, z), (47.4, z+10), (44.6, z+10)]), 15.8, 16.25, 'dark', .1) for z in (20, 26+44)]
    # hood with the lamp: slanted housing, wire guard in front of the lit panel
    hood = [(8, 112.6), (18.4, 111.8), (24.7, 115.8), (24.7, 124.1), (16.4, 130), (0, 130), (0, 118)]
    h = loft('hood', [[(x, y, z) for x, z in hood] for y in (-19.8, 19.8)], 'paint'); cut(h, loft('c', [[(x, y, z) for x, z in [(17, 111.0), (18.6, 111.9), (20.6, 116), (20.7, 121.4), (30, 122.6), (30, 110), (17, 110)]] for y in (-15.4, 15.4)], 'dark')); P.append(bevel(h, .45, 3, 30))
    P += [bevel(cyl('wire', (24.2, y, 116.0), Z, .24, 7.8, 10, 'steel'), .04, 1) for y in [-14+k*2.8 for k in range(11)]]+[tube('wire', [(18.9, y, 112.2), (24.1, y, 115.9)], .24, 'steel', .1, 10) for y in [-14+k*2.8 for k in range(11)]]+[bevel(cyl('wire', (24.4, -15.4, z), Y, .3, 30.8, 10, 'steel'), .04, 1) for z in (116, 119.8, 123.4)]+[bevel(cyl('wire', (21.6, -15.4, 114.0), Y, .3, 30.8, 10, 'steel'), .04, 1)]
    P += [bolt((x, y, 130), Z, .7, .4) for x in (4, 13) for y in (-16.6, 16.6)]+[bolt((24.7, y, z), OX, .5, .3, 'steel', 'socket') for y in (-17.6, 17.6) for z in (117.4, 122.4)]+[W(rr(-12, 125.6, 12, 128, .3), 14, 21.4, 'dark', .1)]
    return join('cavefrm', both_x(P))
def cave_lamps():
    U = ((0, 0), (1, 0), (1, .43), (0, .43)); V = ((0, .43), (1, .43), (1, 1), (0, 1)); D = ((0, 0), (0, 1), (1, 1), (1, 0))
    for s in (1, -1):
        y = 15.3*s; yield ('textures/base_door/doorlightcav', (18.7*s, -y, 112.0), (18.7*s, y, 112.0), (20.8*s, y, 116.0), (20.8*s, -y, 116.0), U); yield ('textures/base_door/doorlightcav', (20.8*s, -y, 116.0), (20.8*s, y, 116.0), (20.9*s, y, 121.3), (20.9*s, -y, 121.3), V)
        yield ('textures/sfx/flare_cv2' if s > 0 else 'textures/sfx/flare_cv', (21.4*s, -3.5*s, 116.2), (21.4*s, 3.5*s, 116.2), (21.4*s, 3.5*s, 117.7), (21.4*s, -3.5*s, 117.7), ((0, 0), (0, 1), (1, 1), (1, 0)))
        for t in (1, -1):
            a, b = (12.0*s, 41.0*t), (14.6*s, 42.8*t); a, b = (a, b) if s*t > 0 else (b, a); yield ('textures/base_door/doorlight', (*a, 50), (*b, 50), (*b, 62), (*a, 62), ((1, 1), (1, 0), (0, 0), (0, 1)) if s*t > 0 else ((1, 0), (1, 1), (0, 1), (0, 0)))
CAVE_FRM = [((-16, 40, -7), (16, 48, 112)), ((-16, -48, -7), (16, -40, 112)), ((-16, -40, 112), (16, 40, 120)), ((-16, -40, -7), (16, 40, 0)), ((-24.7, -19.8, 112), (24.7, 19.8, 130))]

# ---- ceiling pump, 65 x 65 x 43, the dish touches the ceiling at z = 21.9 ----
def ceiling_pump():
    P = [bevel(turned([(14.4, 11.6), (22.0, 12.4), (31.8, 21.0), (32.6, 21.9), (30.8, 21.9), (21.6, 13.6), (14, 13.0)], 'paint', 72), .12, 2, 40)]
    P += [moved([W([(-15, 12.2), (-22.2, 12.7), (-30.8, 20.2), (-30.8, 21.4), (-22, 14.0), (-15, 13.4)], -.45, .45, 'frame', .12)], Matrix.Rotation(a, 4, 'Z')) for a in round_(12, .26)]+[bolt((29.4*math.cos(a), 29.4*math.sin(a), 18.6), (math.cos(a)*.6, math.sin(a)*.6, -.75), .6, .5) for a in round_(12)]
    b = turned([(9.8, -20.6), (13.6, -17.6), (14.5, -11), (14.5, 9.6), (15.2, 10.4), (15.2, 12.2)], 'paint', 72); cut(b, ring(14.05, 18, -8.4, -5.6, 'dark', 0, 72), ring(14.1, 18, 3.4, 4.2, 'dark', 0, 72)); P.append(bevel(b, .16, 2, 24))
    P += [bevel(ring(14.2, 15.0, z, z+1.1, 'steel', 0, 72), .16, 2, 30) for z in (-10.4, -4.6, 7.4)]+[disc((0, 0, -20.4), (0, 0, -1), 9.0, .6, 'frame', .2, 48), disc((0, 0, -20.8), (0, 0, -1), 4.2, .8, 'steel', .2, 6)]+[bolt((7.2*math.cos(a), 7.2*math.sin(a), -21.0), (0, 0, -1), .55, .4) for a in round_(10)]
    P += [moved([F(rr(-.5, -3.4, .5, 6.8, .2), -14.2, -15.2, 'frame', .12, 1)], Matrix.Rotation(a, 4, 'Z')) for a in round_(24) if math.cos(a) < .86]
    # hazard field and rating plate, on both flanks
    for a in (1.15, -1.15, 2.6, -2.6): P += [moved([F(rr(-4.6, -16.0, 4.6, -11.4, .4), -13.6, -14.7, 'lamp' if abs(a) < 2 else 'frame', .1), F(rr(-3.4, .2, 3.4, 5.6, .3), -14.2, -15.1, 'paint', .15), bevel(cyl('knob', (0, -14.9, 2.8), (0, -1, 0), 1.1, .9, 20, 'steel'), .16, 2)], Matrix.Rotation(a, 4, 'Z'))]
    # control box on the front, with its actuator
    box = W([(-11.3, -16.3), (-19.7, -16.3), (-21, -15.1), (-23.6, -1.8), (-23.6, 15.7), (-22.8, 16.4), (-11, 16.4)], -5.2, 5.2, 'frame', 0); cut(box, *[F(q, -23.0+d, -30, 'dark', 0) for q, d in ((rr(-3.9, 4.6, 3.9, 14, .7), 0), (rr(-3.9, -12.6, 3.9, -2.0, .7), 1.6))]); P.append(bevel(box, .4, 3, 25))
    P += [disc((0, -22.9, 10), (0, -1, 0), 2.7, .6, 'steel', .15, 32), disc((0, -23.4, 10), (0, -1, 0), 1.3, .4, 'dark', .1, 6), F(rr(-3.2, 5.2, 3.2, 6.4, .2), -22.8, -23.3, 'lamp', .06, 1)]+[F(rr(-3.3, -11.6+k*1.8, 3.3, -10.6+k*1.8, .2), -21.2, -21.9-k*.18, 'steel', .1, 1) for k in range(5)]
    P += [W(rr(-20.6, z, -15, z+3.6, .6), *sorted((s*5.1, s*5.8)), 'paint', .15) for s in (-1, 1) for z in (-8, 6)]+[bolt((s*4.4, -23.6, z), (0, -1, 0), .45, .3, 'steel', 'socket') for s in (-1, 1) for z in (1.2, 15.2)]
    P += [tube('hose', [(s*3.6, -20, 16), (s*4.0, -20.4, 18.6), (s*5.4, -17.4, 20), (s*7, -13, 20.6)], 1.0, 'rubber', .6, 16, .2, 1.1) for s in (-1, 1)]+[tube('hose', [(s*5.6, -16.4, -3), (s*8.4, -15.4, -3), (s*12.4, -10.6, -2.4), (s*14.6, -6, -1), (s*15.2, -2.6, 4), (s*14.8, -1.8, 11.4)], .75, 'rubber', .5, 14) for s in (-1, 1)]
    return join('skdisc', P)
PUMP = [((-14, -14, -21.5), (14, 14, 12.4)), ((-6, -23.6, -16), (6, -12, 16)), ((-23, -23, 12.4), (23, 23, 21.9))]

# ---- server rack, 74 x 26 x 63, open towards both long sides ----
def server_rack():
    P = [bevel(loft('plinth', [[(x, y, z) for x, y in q] for q, z in (([(-30.1, -13.1), (36.9, -13.1), (39.2, -8.6), (39.2, 8.6), (36.9, 13.1), (-30.1, 13.1), (-34.7, 8.6), (-34.7, -8.6)], 0), ([(-26.4, -10.4), (32.8, -10.4), (34.8, -7), (34.8, 7), (32.8, 10.4), (-26.4, 10.4), (-30.4, 7), (-30.4, -7)], 2.5))], 'frame'), .25, 3, 25)]
    side = lambda x: [(x, y) for y in ()]
    shell = loft('shell', [[(x, y, z) for x, y in q] for q, z in (([(-26, -10.2), (32.4, -10.2), (34.4, -6.7), (34.4, 6.7), (32.4, 10.2), (-26, 10.2), (-30, 6.7), (-30, -6.7)], 2.2), ([(-26, -10.2), (32.4, -10.2), (34.4, -6.7), (34.4, 6.7), (32.4, 10.2), (-26, 10.2), (-30, 6.7), (-30, -6.7)], 59.2), ([(-26, -7.5), (32.4, -7.5), (34.4, -4.4), (34.4, 4.4), (32.4, 7.5), (-26, 7.5), (-30, 4.4), (-30, -4.4)], 61.4), ([(-25, -3), (31.4, -3), (33, -1.6), (33, 1.6), (31.4, 3), (-25, 3), (-28.6, 1.6), (-28.6, -1.6)], 63.1))], 'paint')
    cut(shell, F(rect(-10.1, 2.4, 27.8, 57.8), 20, -20, 'dark', 0)); P.append(bevel(shell, .35, 3, 22)); P.append(F(rect(-10.4, 2.2, 28.1, 58), 1.2, -1.2, 'dark', 0))
    half = [F(rect(x0, 2.6, x1, 57.8), -1, -9.6, 'frame', .15) for x0, x1 in ((-10.2, -8.9), (26.6, 27.9))]; fr = F(rect(-10.4, 2.3, 28.1, 58.1, .8), -9.4, -10.75, 'frame', 0); cut(fr, F(rect(-8.7, 3.8, 26.4, 56.6, .6), 0, -20, 'dark', 0)); half.append(bevel(fr, .2, 3, 30))
    z = 4.2; X0, X1 = -8.6, 26.3
    def unit(h, kind):
        nonlocal z; z0, z1 = z+.25, z+h-.25; z += h; q = [bevel(F(rect(X0, z0, X1, z1), -.8, -7.0, 'dark', 0), .18, 2, 30)]; w = X1-X0
        if kind == 'drives': n = 12; q += [F(rr(X0+1+k*2.75, z0+.6, X0+3.4+k*2.75, z1-.6, .2, 2), -6.8, -7.6, 'frame', .1, 1) for k in range(n)]+[F(rr(X0+1.5+k*2.75, z1-1.7, X0+2.9+k*2.75, z1-1.2, .1, 1), -7.5, -7.75, 'lamp' if k % 4 == 1 else 'accent' if k == 6 else 'steel', .03, 1) for k in range(n)]
        if kind == 'vent': q += [F(rr(X0+1+k*1.55, z0+.7, X0+1.8+k*1.55, z1-.7, .2, 2), -6.9, -7.35, 'steel', .08, 1) for k in range(14)]+[F(rr(X0+23.6, z0+.7, X1-1, z1-.7, .3, 2), -6.9, -7.5, 'frame', .12)]+[disc((X0+25.6+k*2.4, -7.4, (z0+z1)/2), (0, -1, 0), .7, .4, 'accent' if k == 0 else 'steel', .1, 16) for k in range(4)]
        if kind == 'panel': q += [F(rr(X0+.8, z0+.6, X0+13, z1-.6, .3, 2), -6.9, -7.6, 'frame', .12), F(rr(X0+14, z0+.6, X1-.8, z1-.6, .3, 2), -6.9, -7.4, 'paint', .12), F(rr(X0+2, z0+1.6, X0+7.6, z1-1.6, .2, 2), -7.5, -7.75, 'lamp', .05, 1)]+[F(rr(X0+8.8+k*1.3, z0+1.8, X0+9.6+k*1.3, z0+2.8, .1, 1), -7.5, -7.9, 'accent' if k == 1 else 'steel', .05, 1) for k in range(3)]+[bevel(cyl('jack', (X0+16+k*2.1, -7.3, z0+1.7+j*2.2), (0, -1, 0), .55, .45, 12, 'steel'), .08, 1) for k in range(8) for j in range(max(1, int((h-3.2)/2.2)))]
        q += [bolt((x, -7.0, zz), (0, -1, 0), .35, .25, 'steel', 'socket') for x in (X0+.45, X1-.45) for zz in (z0+.8, z1-.8)]; half.extend(q)
    for h, k in ((7.6, 'drives'), (4.4, 'vent'), (8.2, 'panel'), (4.2, 'vent'), (7.6, 'drives'), (6.4, 'panel'), (4.4, 'vent'), (9.2, 'drives')): unit(h, k)
    half += [tube('lead', [(X0+x, -7.4, a), (X0+x+.4, -8.8, a-1.2), (X0+x+2, -9.0, (a+b)/2), (X0+x+3, -8.6, b+1), (X0+x+3.4, -7.4, b)], .26, m, .6, 10) for x, a, b, m in ((16.0, 20.6, 40.5, 'rubber'), (20.2, 20.6, 40.5, 'accent'), (24.4, 20.6, 40.5, 'rubber'))]
    # doors left and right of the racks: grips, vents, tie plates
    half += [F(rr(x0, 6, x1, 54, .6), -10.0, -10.55, 'paint', .18, 3) for x0, x1 in ((-25.4, -12), (29.0, 32.0))]+[F(rr(-24, 40, -21.6, 50, .4), -10.4, -10.9, 'dark', .12), F(rr(-15.8, 40, -13.6, 50, .4), -10.4, -10.9, 'dark', .12), F(rr(-20.4, 34, -13.6, 36.4, .3), -10.4, -10.75, 'accent', .06, 1), F(rr(-24, 9, -17, 28, 2.4, 5), -10.4, -10.95, 'frame', .2, 3), disc((-20.5, -10.9, 12.6), (0, -1, 0), 1.8, .5, 'steel', .15, 28), F(rr(-14.8, 12, -13.4, 26, .5), -10.4, -11.4, 'steel', .2, 3)]+[bolt((x, -10.5, z), (0, -1, 0), .45, .28, 'steel', 'socket') for x in (-24.6, -12.8) for z in (7, 30.6, 52.8)]
    P += flat(half)+moved([link(bpy.data.objects.new('t', o.data.copy())) for o in flat(half)], Matrix.Translation((17.7, 0, 0)) @ Matrix.Rotation(math.pi, 4, 'Z') @ Matrix.Translation((0, 0, 0)) if 0 else Matrix.Scale(-1, 4, Y))
    # ends: louvres and a carrying grip
    for s, x in ((-1, -30), (1, 34.4)):
        G = lambda q, d, m, e=.12: W(q, *sorted((x-s*.3, x+s*d)), m, e); P += [G(rr(-5.4, 22, 5.4, 53, .6), .45, 'paint', .15), G(rr(-3.6, 6, 3.6, 18, 2.4, 5), .5, 'frame', .2), disc((x+s*.4, 0, 10.4), (s, 0, 0), 1.7, .4, 'steel', .12, 28)]+[G(rr(-3.6, 25+k*2.9, 3.6, 26.7+k*2.9, .3), .75, 'dark', .15) for k in range(9)]+[bolt((x+s*.4, y, z), (s, 0, 0), .45, .3, 'steel', 'socket') for y in (-4.7, 4.7) for z in (23, 52)]
    P += [H(rr(-22, -2.4, -8, 2.4, .6), 62.9, 63.7, 'frame', .2), H(rr(12, -2.4, 28, 2.4, .6), 62.9, 63.7, 'frame', .2)]+[H(rr(-20.8+k*1.9, -1.7, -19.8+k*1.9, 1.7, .3), 63.5, 63.95, 'dark', .08, 1) for k in range(6)]
    return join('serverplate', P)
RACK = [((-30, -10.2, 0), (34.4, 10.2, 61.5)), ((-34.7, -13.1, 0), (39.2, 13.1, 2.4))]

# ---- Communications: swivel plate and the girders under the walkways ----
def joint():
    arc = lambda r, n=20: [(-32-r*math.sin(math.pi*k/n), -r*math.cos(math.pi*k/n)) for k in range(n+1)]
    P = [W(arc(15.4)[::-1]+[(0, -15.4), (0, 15.4)], -2.8, 2.8, 'dark', .2)]; half = []
    pl = W(arc(16)[::-1]+[(0, -16), (0, 16)], 2.4, 4, 'paint', 0); cut(pl, W(rr(-19, -6.4, -11, 6.4, 1), 3.2, 9, 'dark', 0), W(rr(-6, -6.4, 9, 6.4, 1), 3.2, 9, 'dark', 0)); half.append(bevel(pl, .4, 4, 30))
    half += [disc((3.8, -32, 0), OX, 9.6, .7, 'frame', .25, 56), disc((4.4, -32, 0), OX, 7.4, .5, 'paint', .2, 48), disc((4.8, -32, 0), OX, 4.2, 1.2, 'steel', .3, 6), disc((5.9, -32, 0), OX, 2.0, .5, 'steel', .2, 24)]+[bolt((4.4, -32+8.5*math.cos(a), 8.5*math.sin(a)), OX, .55, .4) for a in round_(8, .39)]
    half += [W(rr(-18, -5.4, -12, 5.4, .7), 3.1, 3.8, 'frame', .2), W(rr(-5, -5.4, .2, 5.4, .7), 3.1, 3.8, 'frame', .2), W(rr(-17, 10, -5, 13.2, .4), 3.9, 4.25, 'accent', .08, 1)]+[strut((-15.6+k*2.6, 10.4), (-13.8+k*2.6, 12.8), 1.0, 4.15, 4.4, 'lamp', .03, 1) for k in range(4)]
    half += [bolt((4, y, z), OX, .7, .45) for y, z in ((-2.4, 13), (-2.4, -13), (-20.5, 13), (-20.5, -13), (-8, -13))]+[W(rr(-17+k*2.4, -13.6, -15.6+k*2.4, -10, .3), 3.9, 4.3, 'dark', .1) for k in range(3)]
    return join('joint', P+both_x(half))
JOINT = [((-4, -32, -16), (4, 0, 16)), ([(-32, -16), (-32, 16), (-43.3, 11.3), (-48, 0), (-43.3, -11.3)], -4, 4)]

def ibeam(a, b, h, w, m='frame', t=.9):
    """rolled girder from a to b in the y, z plane; h high in that plane, w wide along x"""
    a, b = Vector(a), Vector(b); n = (b-a).normalized(); n = Vector((-n.y, n.x)); up, dn = n*(h/2-t/2), -n*(h/2-t/2)
    return [strut(a+up, b+up, t, -w/2, w/2, m, .16), strut(a+dn, b+dn, t, -w/2, w/2, m, .16), strut(a, b, h-t*1.6, -.45, .45, m, .05, 1)]
def girder(half):
    """trapezoid truss, 256 long, 8 wide, 40 high; half = its shorter version that ends straight at y = -64"""
    y0 = -64 if half else -128; P = ibeam((y0, -16), (128, -16), 8, 8)+ibeam((-64, 18), (64, 18), 4, 8)+ibeam((66, 16.6), (122, -13.4), 4.6, 6.4)
    if not half: P += ibeam((-66, 16.6), (-122, -13.4), 4.6, 6.4)
    nodes = [(64, 15)]+([(-64, 15)] if not half else [])+[(120, -12)]+([(-120, -12)] if not half else [])
    for y, z in nodes:
        s = 1 if y > 0 else -1; q = [(y-s*9, z+3.4), (y+s*2, z+3.4), (y+s*9, z-2.6), (y+s*3, z-6), (y-s*9, z-3)] if abs(y) == 64 else [(y-s*13, z+7.6), (y-s*8, z+7.6), (y+s*4, z+1.2), (y+s*4, z-3), (y-s*13, z-3)]
        for x in (-1, 1): P += [W(q[::s], *sorted((x*.4, x*1.15)), 'paint', .15)]+[bolt((x*1.15, y+s*dy, z+dz), (x, 0, 0), .7, .45) for dy, dz in (((-6.6, 1), (-2, 1), (-6.6, -1.6), (2.6, .4), (5.6, -2)) if abs(y) == 64 else ((-10.6, 5), (-10.6, 0), (-6, 3), (-2, 0), (2, -1.6)))]
    ys = [y for y in range(int(y0)+12, 124, 16)]
    P += [strut((y, -19), (y, -13), .8, *sorted((x*.4, x*3.6)), 'frame', .08, 1) for y in ys for x in (-1, 1)]+[bolt((x*2.4, y, -12), Z, .65, .4) for y in ys[::2] for x in (-1, 1)]+[bolt((x*2.6, y, 16), (0, 0, -1), .6, .4) for y in range(-56, 60, 16) for x in (-1, 1)]
    return join('girder', P)
def undersupport1(): return girder(False)
def undersupport1a(): return girder(True)
def undersupport2():
    """zigzag brace, 4 thick, of paired angle irons with gusset plates at the corners"""
    pts = [(-62, 14.2), (-32, -10.2), (0, 14.2), (32, -10.2), (62, 14.2)]; P = []
    for a, b in zip(pts, pts[1:]): P += [strut(a, b, 3.6, *sorted((x*.5, x*1.1)), 'frame', .12) for x in (-1, 1)]+[strut(Vector(a)+Vector((-.0, 1.5)), Vector(b)+Vector((0, 1.5)), .7, -2, 2, 'frame', .1)]+[bolt((x*1.1, a[0]+(b[0]-a[0])*t, a[1]+(b[1]-a[1])*t), (x, 0, 0), .5, .35) for t in (.36, .64) for x in (-1, 1)]
    for y, z in pts:
        s = 1 if z > 0 else -1; q = [(y-6, z+s*1.8), (y+6, z+s*1.8), (y+7, z-s*3), (y+3, z-s*5.4), (y-3, z-s*5.4), (y-7, z-s*3)]; q = [(max(-64, min(64, a)), b) for a, b in q]; o = W(q[::-s], -.45, .45, 'paint', .08); P.append(o)
        P += [bolt((x*1.1, max(-61, min(61, y+dy)), z-s*dz), (x, 0, 0), .55, .4) for x in (-1, 1) for dy, dz in ((-3.6, 2.6), (3.6, 2.6), (0, .4))]+[H(rr(-2, max(-64, y-4.4), 2, min(64, y+4.4), .3), *sorted((z+s*1.4, z+s*2.1)), 'frame', .12)]
    return join('brace', P)
def undersupport3():
    """level cross brace between four posts, 48 x 52, with a turned hub"""
    c = (28, 0); P = [H([(c[0]+7.2*math.cos(a), 7.2*math.sin(a)) for a in round_(8, .39)], -17.4, -16.6, 'paint', .15), bevel(turned([(5.8, -14.6), (6, -17.8), (4.4, -19.4), (2.6, -20)], 'frame', 40, c), .15, 2, 25), disc((*c, -14.7), Z, 5.8, .6, 'frame', .2, 40), disc((*c, -14.2), Z, 2.4, .5, 'steel', .2, 6)]
    for sx in (-1, 1):
        for sy in (-1, 1):
            a, b = Vector((c[0]+sx*3.6, sy*3.9)), Vector((c[0]+sx*23.4, sy*23.6)); n = (b-a).normalized(); m = Vector((-n.y, n.x)); bar = lambda w, off, z0, z1, k='frame', e=.1: H([tuple(p) for p in (a+m*(off-w/2), b+m*(off-w/2), b+m*(off+w/2), a+m*(off+w/2))], z0, z1, k, e)
            P += [bar(3.2, 0, -15.6, -15.0), bar(.7, -1.25, -17, -15.2), bar(.7, 1.25, -17, -15.2)]+[bolt((*(a+n*t), -15), Z, .6, .4) for t in (3, 8, 22)]+[H([tuple(p) for p in (b-n*5+m*2.4, b-n*5-m*2.4, b+n*.6-m*2.4, b+n*.6+m*2.4)], -17.0, -16.4, 'paint', .1)]+[bolt((*(a+n*t), -16.9), (0, 0, -1), .55, .4) for t in (24.4, 27)]
    return join('cross', P)
GIRDER = [((-4, -128, -20), (4, 128, -12)), ((-4, -64, 16), (4, 64, 20))]; GIRDER_A = [((-4, -64, -20), (4, 128, -12)), ((-4, -64, 16), (4, 64, 20))]
BRACE = [((-2, -64, -12), (2, 64, 16))]; CROSS = [((4, -26, -17), (52, 26, -15))]

# ---- Recycling: long twin tube lamp under its rusty hood ----
def recycle_lamp():
    ring_ = lambda x, y, z: [(-x, -y, z), (x, -y, z), (x, y, z), (-x, y, z)]
    h = loft('hood', [ring_(16, 46, -5), ring_(24, 48, 7), ring_(24, 48, 11)], 'paint'); cut(h, loft('c', [ring_(14.6, 44.4, -6), ring_(21, 46, 5.6)], 'dark')); P = [bevel(h, .35, 3, 25)]
    P.append(loft('mirror', [ring_(20, 45, 4.4), ring_(20, 45, 5.2)], 'steel'))
    P += [H(rect(x-.35, -48.4 if 0 else -47.6, x+.35, 47.6), 10.8, 11.0, 'frame', .05, 1) for x in (-12, 0, 12)]
    # pressed ribs on the flanks, edge band, hanger brackets
    for s in (-1, 1):
        for y in range(-40, 41, 16): P.append(loft('rib', [[(s*(16.2+o), y-w, -3.6), (s*(23.0+o), y-w, 5.4), (s*(23.0+o), y+w, 5.4), (s*(16.2+o), y+w, -3.6)][::s] for o, w in ((-.5, 1.1), (.75, .7))], 'frame'))
        P += [W(rr(-48.3, 7.6, 48.3, 10.4, .4), *sorted((s*23.6, s*24.5)), 'frame', .15)]+[bolt((s*24.5, y, 9), (s, 0, 0), .7, .4) for y in range(-44, 45, 11)]
        P += [F(rr(-24.4, 7.6, 24.4, 10.4, .4), *((-47.6, -48.5) if s < 0 else (48.5, 47.6)), 'frame', .15)]+[bolt((x, s*48.5, 9), (0, s, 0), .7, .4) for x in (-18, -6, 6, 18)]
        # sockets and tubes
        P += [F(rr(x-3.4, -10.2, x+3.4, 4.6, 1), *((-43.4, -40.6) if s < 0 else (40.6, 43.4)), 'dark', .25) for x in (-6, 6)]+[bevel(cyl('cap', (x, s*38.6, -7), (0, s, 0), 1.95, 2.6, 32, 'steel'), .2, 2) for x in (-6, 6)]
    # wire guard: rim, long and cross wires
    c = [(-14, -44, -11), (14, -44, -11), (14, 44, -11), (-14, 44, -11)]; u = [(-16, -46, -5), (16, -46, -5), (16, 46, -5), (-16, 46, -5)]
    P += [rod((q[i], q[(i+1) % 4]), .42) for q in (c, u) for i in range(4)]
    P += [rod([(-15.9, y, -5), (-14, y*.957, -11), (14, y*.957, -11), (15.9, y, -5)], .26, n=10) for y in range(-42, 43, 7)]+[rod([(x*1.14, -45.9, -5), (x, -44, -11), (x, 44, -11), (x*1.14, 45.9, -5)], .26, n=10) for x in (-9.3, -4.7, 0, 4.7, 9.3)]
    return join('recyclight', flat(P))

# ---- Delta: shutter that slides upwards, with pressed ribs and a lift bar ----
SHUT = [(-39.8, 0), (39.8, 0), (39.8, 16), (48, 32), (48, 128), (-48, 128), (-48, 32), (-39.8, 16)]
def shutter():
    half = [W(SHUT, 0, 1.0, 'dark', 0)]; face = W(inset(SHUT, .15), .8, 1.75, 'paint', 0); T = lambda q: W(q, 1.25, 9, 'dark', 0)
    cut(face, *[T(rr(-32, z, 32, z+1.4, .6)) for z in (36, 40, 44)], T(rr(-29, 80, 29, 98, 1)), T(rr(-9, 108, 7, 116, .8)), T(rr(-34, 12, 34, 13, .4)), *[T(rr(s*24-6, 54, s*24+6, 72, 2.5, 4)) for s in (-1, 1)]); half.append(bevel(face, .3, 3, 30))
    half += [W(rr(-28.4, 80.6, -15.4, 97.4, .7), 1.1, 1.9, 'lamp', .18), W(rr(15.4, 80.6, 28.4, 97.4, .7), 1.1, 1.9, 'lamp', .18), W(rr(-14.6, 80.6, 14.6, 85.6, .5), 1.1, 1.9, 'lamp', .18), W(rr(-14.6, 92, 14.6, 97.4, .5), 1.1, 1.9, 'accent', .18), bevel(cyl('bar', (1.75, -14, 88.8), Y, .85, 28, 24, 'steel'), .15, 2)]+[W(rr(y-1, 87.4, y+1, 90.2, .4), 1.1, 2.4, 'frame', .15) for y in (-13, 0, 13)]
    half += [disc((1.6, 0, 62), OX, 9.4, .5, 'frame', .2, 56), disc((2.0, 0, 62), OX, 7.2, .4, 'paint', .15, 48), disc((2.3, 0, 62), OX, 2.6, .5, 'steel', .15, 6)]+[bolt((2.05, 8.3*math.cos(a), 62+8.3*math.sin(a)), OX, .55, .3) for a in round_(8, .39)]
    half += [W(rr(s*24-5, 55, s*24+5, 71, 2, 4), 1.1, 1.55, 'frame', .15) for s in (-1, 1)]+[W(rr(s*24-3.8, 57+k*2.8, s*24+3.8, 58.5+k*2.8, .4, 2), 1.4, 1.95, 'steel', .15, 1) for s in (-1, 1) for k in range(5)]
    half += [W(rr(-8, 109, -1.6, 115, .4), 1.1, 1.8, 'steel', .12), W(rr(-.8, 109, 6, 115, .4), 1.1, 1.8, 'dark', .12), W(rr(.8, 111, 4.4, 113, .3), 1.7, 2.0, 'accent', .06, 1)]
    for s in (-1, 1):
        S = lambda q: [(s*y, z) for y, z in q][::s]; half += [W(S([(44.4, 34), (47.4, 34), (47.4, 122), (44.4, 122)]), 1.5, 2.05, 'frame', .15)]+[stud(s*45.9, z, 2.05, .8, .3) for z in range(38, 122, 14)]+[W(S([(36.6, 1), (39.2, 1), (39.2, 15), (46.4, 30.4), (43.6, 31.6), (36.6, 16.6)]), 1.5, 2.05, 'frame', .15)]+[stud(s*y, z, 2.05, .7, .3) for y, z in ((38, 3.4), (38, 12.6), (43.6, 28))]
        half += [W(S([(8, 1.4), (30, 1.4), (30, 9.4), (8, 9.4)]), 1.5, 1.95, 'paint', .12)]+[stud(s*y, 24, 1.75, .7, .3) for y in (12, 30)]
    half += [W(rr(-47, 122.6, 47, 127, .4), 1.5, 2.05, 'frame', .15), W(rr(-36, .1, 36, 1.0, .2), 0, 1.9, 'rubber', .1)]
    return join('shutter', both_x(half))
SHUTTER = [((-2, -39.8, 0), (2, 39.8, 32)), ((-2, -48, 32), (2, 48, 128))]

# ---- CPU complex: V strut of the hexagon tiles ----
def cpu_strut():
    P = []; c = (0, -52.6)
    for s in (-1, 1):
        a, b = Vector((s*1.5, -52.6)), Vector((s*47.4, -26.4)); n = (b-a).normalized(); m = Vector((-n.y, n.x)); L = (b-a).length
        bar = lambda t0, t1, w, y0, y1, k, e=.12: P.append(F([tuple(a+n*t0+m*w), tuple(a+n*t0-m*w), tuple(a+n*t1-m*w), tuple(a+n*t1+m*w)], y0, y1, k, e, 2))
        bar(0, L, 2.2, -.7, .9, 'dark'); bar(2, L-2, 2.7, -.35, .55, 'paint')
        for y0, y1 in ((-1.5, -.6), (.8, 1.7)):
            bar(4.6, L-4.6, 1.5, y0, y1, 'paint', .2); d = y0 if y0 < 0 else y1
            for t in (11, L/2, L-11): bar(t-1.7, t+1.7, 1.95, *((d-.2, d+.5) if d < 0 else (d-.5, d+.2)), 'frame', .1); p = a+n*t; P.append(bolt((p.x, d+(-.2 if d < 0 else .2), p.y), (0, -1 if d < 0 else 1, 0), .6, .25, 'steel', 'socket'))
    for (x, z), q in ((c, [(0, -6), (3.4, -2.4), (3, 1.6), (0, 3.4), (-3, 1.6), (-3.4, -2.4)]), ((47.6, -26.3), [(3.6, -2.2), (2.9, 2.2), (-.2, 3), (-3.6, 1.4), (-2.6, -2.6), (2.4, -3.9)]), ((-47.6, -26.3), [(-2.4, -3.9), (2.6, -2.6), (3.6, 1.4), (.2, 3), (-2.9, 2.2), (-3.6, -2.2)])):
        P += [F([(x+u, z+v) for u, v in q], -1.7, 1.9, 'paint', .4, 4), disc((x, -1.7, z), (0, -1, 0), 1.7, .3, 'frame', .1, 32), disc((x, 1.9, z), (0, 1, 0), 1.7, .3, 'frame', .1, 32), disc((x, -1.95, z), (0, -1, 0), .9, .3, 'steel', .08, 6), disc((x, 2.15, z), (0, 1, 0), .9, .3, 'steel', .08, 6)]
    return join('cpuhex3', P)

# ---- CPU complex: thick sliding leaf with a belt drive, plane y = 0 ----
def cpu_leaf():
    half = [F([(0, -57.8), (86, -57.8), (86, 51.9), (0, 51.9)], 0, -1.6, 'dark', 0)]
    edge = F(rect(50.4, -57.7, 86, 51.9, .4), -1, -2.8, 'paint', 0); cut(edge, *[F(rr(56, z, 80, z+17, 1.4), -2.0, -9, 'dark', 0) for z in (-52, -31.4, -10.8, 9.8, 30.4)]); half.append(bevel(edge, .25, 3, 30))
    for z in (-52, -31.4, -10.8, 9.8, 30.4): half += [F(rr(57, z+1, 79, z+16, 1), -1.8, -2.5, 'frame', .2, 3)]+[bolt((x, -2.5, z+v), (0, -1, 0), .6, .3, 'steel', 'socket') for x in (59, 77) for v in (3, 14)]+[F(rr(62, z+4+k*3, 74, z+5.5+k*3, .5, 2), -2.4, -2.85, 'dark', .1, 1) for k in range(4)]
    # raised body with a ramp to the thin edge
    B = [(0, -57.4), (9, -57.4), (28, -46), (46, -40), (50.4, -33), (48.6, 32), (40, 42), (30, 47.8), (0, 47.8)]; out = lambda k, y: [(x, y, z) for x, z in (inset(B, k) if k else B)]
    body = loft('body', [out(0, -1.2), out(0, -2.9), out(4.6, -7.0)][::-1], 'paint'); half.append(bevel(body, .4, 3, 25))
    I = [(6.4, -50.6), (7.6, -50.6), (26, -39.6), (42, -34), (44, -31), (42.4, 29.8), (36, 38), (28, 41.4), (6.4, 41.4)]; fr = F(I, -6, -8.3, 'frame', 0); cut(fr, F([(8.8, -46.8), (25.2, -37.2), (40.4, -31.8), (41.6, -30), (40, 29), (34.6, 36), (27.4, 39), (8.8, 39)], 0, -20, 'dark', 0)); half.append(bevel(fr, .3, 3, 30)); half.append(F(inset(I, .4), -5, -7.1, 'dark', 0))
    # belt drive: two wheels, belt cover, bearings
    a, b = Vector((15, -1.6+0)), Vector((29.4, -17.8)); n = (b-a).normalized(); m = Vector((-n.y, n.x)); arc = lambda c, r, t0, t1, k=14: [(c.x+r*math.cos(t0+(t1-t0)*i/k), c.y+r*math.sin(t0+(t1-t0)*i/k)) for i in range(k+1)]; th = math.atan2(m.y, m.x)
    pill = lambda ra, rb: arc(a, ra, th, th+math.pi)+arc(b, rb, th+math.pi, th+2*math.pi)
    cov = F(pill(7.4, 8.2), -7, -10.6, 'paint', 0); cut(cov, F(pill(5.4, 5.8), -9.5, -20, 'dark', 0)); half.append(bevel(cov, .4, 4, 30))
    for c, r in ((a, 4.4), (b, 4.9), (a+(b-a)*.5+m*2.2, 1.9), (a+(b-a)*.42-m*3.0, 1.6)): half += [disc((c.x, -9.5, c.y), (0, -1, 0), r, 1.2, 'steel', .2, 48), disc((c.x, -10.6, c.y), (0, -1, 0), r*.62, .35, 'frame', .12, 40), disc((c.x, -10.9, c.y), (0, -1, 0), r*.25, .5, 'dark', .1, 6)]+([bolt((c.x+r*.8*math.cos(t), -10.7, c.y+r*.8*math.sin(t)), (0, -1, 0), .42, .25) for t in round_(6)] if r > 4 else [])
    # turning lock above it, service plate below, arrow
    half += [bevel(ring(6.6, 7.8, 0, 1.2, 'steel', 0, 56), .2, 2) if 0 else disc((24, -7.1, 20.5), (0, -1, 0), 8.0, .9, 'frame', .25, 56), disc((24, -8.0, 20.5), (0, -1, 0), 6.4, .5, 'dark', .1, 48), disc((24, -8.3, 20.5), (0, -1, 0), 3.4, 1.3, 'steel', .25, 32)]+[F([(24+math.cos(t)*u-math.sin(t)*v, 20.5+math.sin(t)*u+math.cos(t)*v) for u, v in ((3.6, -.5), (7.2, -.5), (7.2, .5), (3.6, .5))], -8.3, -9.0, 'steel', .1, 1) for t in round_(4)]+[bolt((24+7.2*math.cos(t), -8.0, 20.5+7.2*math.sin(t)), (0, -1, 0), .45, .3) for t in round_(8, .39)]
    half += [F([(35.6, 18.4), (40, 20.8), (35.6, 23.2)], -7, -7.6, 'accent', .06, 1), F(rect(33.2, 18.4, 34.6, 23.2), -7, -7.6, 'accent', .06, 1)]
    half += [F([(9.4, -40), (24, -40), (30, -34.4), (30, -28.6), (9.4, -28.6)], -7, -8, 'paint', .2), F(rr(11, -36, 14, -31, .4), -7.9, -8.3, 'dark', .1), F(rr(16, -34.4, 27, -33.2, .3), -7.9, -8.25, 'steel', .08, 1), disc((13, -7.6, 36), (0, -1, 0), 1.9, .5, 'steel', .15, 28), disc((20, -7.6, 36), (0, -1, 0), 1.9, .5, 'steel', .15, 28)]+[bolt((x, -8, z), (0, -1, 0), .45, .3, 'steel', 'socket') for x, z in ((28.6, -30), (10.6, -38.6), (22.4, -38.6))]
    half += [tube('hose', [(40.4, -7.6, 34), (40.4, -8.4, 27), (38.6, -8.4, 13), (41.4, -8.4, 6), (41.4, -8.4, -18), (37.6, -7.6, -27)], .75, 'rubber', 1.2, 14, .1)]+[F(rr(x-1.8, z-1, x+1.8, z+1, .3), -7, -9.5, 'frame', .15) for x, z in ((40.2, 27), (41.4, 2), (41.4, -14))]
    half += [F(rr(3, 48.6, 48, 51.2, .5), -1.4, -2.8, 'frame', .15), F(rr(1, -56.4, 4.6, 46.4, .5), -2.4, -8.0, 'rubber', .3, 3)]+[bolt((x, -2.9-(0 if 0 else 1.6), z), (0, -1, 0), .7, .5) for x, z in ()]
    return join('cpuleaf', both(half, 0))
CPU_LEAF = [((0, -10, -58), (86, 10, 52))]

def recycle_flare():
    """glow, and the two tubes with the game's own blinking lamp material"""
    yield ('textures/sfx/flare', (.7, 21, -9.3), (.7, -21, -9.3), (-.7, -21, -9.3), (-.7, 21, -9.3), ((1, 1), (0, 1), (0, 0), (1, 0)))
    n, r = 20, 1.8
    for x in (-6, 6):
        for k in range(n):
            a, b = (2*math.pi*i/n for i in (k, k+1)); u = [.05+.88*abs(1-2*i/n) for i in (k, k+1)]; p, q = ((x+r*math.sin(t), -7-r*math.cos(t)) for t in (a, b))
            yield ('textures/base_light/bulb03', (p[0], 39, p[1]), (p[0], -39, p[1]), (q[0], -39, q[1]), (q[0], 39, q[1]), ((u[0], .99), (u[0], .01), (u[1], .01), (u[1], .99)))

def shutter_stripes(v, P, pc):
    """black and yellow slants on the two foot plates of Delta's shutter"""
    import numpy as np
    x, y, z = P.T; on = (np.abs(x) > 1.8) & (np.abs(y) > 7.9) & (np.abs(y) < 30.1) & (z > 1.2) & (z < 9.6); c = np.where((np.modf((y+z)/7+50)[0] < .5)[:, None], np.array([.012, .012, .012], 'f4'), np.array([.42, .24, .02], 'f4'))
    return np.where(on[:, None], c, pc)

def pegmount():
    return join('peg', [bevel(cyl('rod', (0, 0, 0), Y, .45, 13.4, 24, 'steel'), .12, 2), disc((0, 0, 0), Y, 1.25, .5, 'frame', .12, 32), disc((0, .5, 0), Y, .8, .5, 'steel', .1, 6), bevel(cyl('tip', (0, 12.8, 0), Y, .62, 1.0, 24, 'frame'), .15, 2)]+[bevel(cyl('groove', (0, y, 0), Y, .52, .25, 24, 'steel'), .06, 1) for y in (3, 6, 9)])
