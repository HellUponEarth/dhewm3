# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Delta Labs: the first teleporter (body, shoulders, arms, console), the wall behind it, a cave floor grate and the reactor's spinning ring."""
from consoles2 import *

ROT_X = Matrix.Rotation(math.pi/2, 4, 'X')   # a ring round z becomes a ring round y, angle 90 is up
def half(objs):
    """what lies on the +x side; the prop mirrors it"""
    R = []
    for o in flat(objs):
        x = [v.co.x for v in o.data.vertices]
        if max(x) <= .02: bpy.data.objects.remove(o); continue
        if min(x) < -.001: cut(o, H(rect(0, -900, 900, 900), -900, 900, 'dark', 0), op='INTERSECT')
        R.append(o)
    return R
def lathe(prof, c, axis, mat, e=.4, n=64, s=3):
    """closed profile (r, h) turned round an axis through c"""
    o = arc(prof, 0, 360, mat, 0, 1, n); bm = bmesh.new(); bm.from_mesh(o.data); bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=.001)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if len(f.verts) > 4], context='FACES_ONLY'); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(o.data); bm.free()
    if e: bevel(o, e, s, 32)
    q = Vector((0, 0, 1)).rotation_difference(Vector(axis).normalized()).to_matrix().to_4x4(); o.data.transform(Matrix.Translation(c) @ q); return o
def screws(pts, axis, r=.9, h=.5): return [bolt(p, axis, r, h, 'steel', 'socket') for p in pts]

def leg():
    """u outward = x, across = y, on the floor at z 0"""
    I = [E2([(-6, 11), (28, 21), (28.6, 24), (15.6, 43.4), (12, 46), (-6, 52)], 25, 'paint', 1.6)]
    I += [E2([(4, 24), (25.4, 27.6), (14.4, 42.6), (4, 46)], 25.7, 'frame', .8), bevel(loft('foot', [[(x, y, z) for x, y in ccw([(-4, -19.5), (33, -19.5), (45.6, -11.7), (45.6, 11.7), (33, 19.5), (-4, 19.5)])] for z in (0, 7)]+[[(x, y, 10) for x, y in ccw([(-4, -17), (32, -17), (43, -10), (43, 10), (32, 17), (-4, 17)])]], 'frame'), .8, 3, 25)]
    I += [E2([(20, 5), (33, 5), (36, 10), (29, 21), (20, 21)], 14.6, 'dark', 1), disc((29, -16.4, 14), Y, 4.4, 32.8, 'steel', .5, 32)]+[tube('ram', [(16, y, 26), (31, y, 10)], 2.2, 'steel', 1, 20) for y in (-9.4, 9.4)]
    n = Vector((22, 0, 13)).normalized(); R = Matrix.Translation((22, 0, 33.6)) @ Vector((0, 0, 1)).rotation_difference(n).to_matrix().to_4x4()   # on the sloping front
    I += moved([H(rr(-7.6, -15, 6.6, 15, 1.4), -.5, 1.1, 'frame', .4, 3), H(rr(-5.8, -13, -.6, 13, .8), .6, 1.6, 'paint', .25), H(rr(1.2, -13, 4.8, -2, .6), .6, 1.4, 'lamp', .15), H(rr(1.2, 2, 4.8, 13, .6), .6, 1.4, 'dark', .15)]+screws([(x, y, 1.1) for x in (-6.8, 5.8) for y in (-14, 14)], Z, .5, .35), R)
    I += [B(1, s*21-3, 45, 8, s*21+3, 48, 'steel', .5) for s in (-1, 1)]+[B(24, s*18-3.4, 17.4, 30.6, s*18+3.4, 21.6, 'accent', .5) for s in (-1, 1)]+screws([(38, y, 8.6) for y in (-9, 9)], Z, 1.1, 1.4)
    return I
def E2(q, w, m, e): return F(ccw(q), -w, w, m, e, 3)

def tele_body():
    P = []; ring = lambda r, y0, cy=108.1, n=28: [(0, y0), (r, y0)]+[(r*math.cos(t), cy+r*math.sin(t)) for t in np.linspace(0, math.pi/2, n)]   # half of an outline: straight sides, round front
    full = lambda r, y0, cy: [(r, y0)]+[(r*math.cos(t), cy+r*math.sin(t)) for t in np.linspace(0, math.pi, 57)]+[(-r, y0)]
    slab = lambda rows, m, e, s=3: bevel(loft('slab', [[(x, y, z) for x, y in full(r, y0, cy)] for z, r, y0, cy in rows], m), e, s, 30)
    # step on the floor with the emitter
    ramp = slab([(0, 63.6, 20, 108.1), (1.2, 63.6, 20, 108.1), (4.6, 55.4, 20, 108.1)], 'paint', .5); cut(ramp, disc((0, 104, 2), Z, 33, 9, 'dark', 0, 72)); P += [ramp, slab([(3.4, 49.6, 34, 108.1), (5.3, 49.2, 34, 108.1)], 'frame', .35)]; cut(P[-1], disc((0, 104, 2), Z, 33, 9, 'dark', 0, 72))
    P += [disc((0, 104, .4), Z, 33.4, 1.4, 'dark', 0, 72), lathe([(27.6, 1.6), (33, 1.6), (33, 5.4), (31.6, 6.2), (28.8, 6.2), (27.6, 5)], (0, 104, 0), Z, 'steel', .3), disc((0, 104, 1.6), Z, 7.6, 3.4, 'frame', .6, 40), disc((0, 104, 4.8), Z, 4.8, .8, 'lamp', .2, 32)]
    P += [lathe([(r, 2.4), (r+1.2, 2.4), (r+1.2, 4.6), (r, 4.6)], (0, 104, 0), Z, 'steel', .25, 56, 2) for r in (12.4, 18.2, 23.4)]+polar_at([B(6.6, -.9, 1.8, 28.4, .9, 4.2, 'steel', .3, 2)], (0, 104, 0), range(0, 360, 30))+polar_at([B(17, -4.4, 1.4, 24.6, 4.4, 3.4, 'frame', .5, 2)], (0, 104, 0), range(45, 360, 90))
    P += [H(rr(x, y, x+10, y+3, .5), 5.1, 5.7, m, .12, 1) for x, y, m in ((14, 48, 'lamp'), (28, 48, 'dark'), (14, 55, 'dark'), (28, 55, 'lamp'))]+[bolt((52.4*math.cos(t), 108.1+52.4*math.sin(t), 4.9), Z, 1.1, .6, 'steel', 'socket') for t in np.linspace(.2, math.pi/2-.12, 6)]+screws([(52.3, y, 4.9) for y in (44, 74)], Z, 1.1, .6)
    # pedestal with the door
    base = [(0, 25), (55, 25), (70, 10), (110, -30), (110, -110), (0, -110)]; o = H(ccw([(-x, y) for x, y in base[-2:0:-1]]+base[1:-1]), 0, 80, 'paint', 0); cut(o, F(ccw([(-41, 13), (-41, 66), (-34, 73), (34, 73), (41, 66), (41, 13), (27, 5), (-27, 5)]), 20, 60, 'dark', 0)); P.append(bevel(o, 1.4, 3, 25))
    dr = F(ccw([(-39.6, 14), (-39.6, 65.4), (-33.4, 71.6), (33.4, 71.6), (39.6, 65.4), (39.6, 14), (26.4, 6.6), (-26.4, 6.6)]), 19, 22.4, 'frame', 0); cut(dr, F(ccw([(-30, 34), (-30, 68), (30, 68), (30, 34), (18, 22), (-18, 22)]), 20.8, 60, 'dark', 0), F(rr(-7, 28, 7, 64, 6.9, 10), 10, 60, 'dark', 0)); P += [bevel(dr, .5, 3, 30), F(rr(-8, 27, 8, 65, 7.5, 10), 16, 17.4, 'dark', 0), B(-5, 17, 30, 5, 19.4, 47, 'frame', .8), disc((0, 17.2, 55), Y, 4.6, 2.6, 'steel', .5, 40), disc((0, 19.6, 55), Y, 3.2, .7, 'lamp', .25, 32), B(-1.4, 19, 33, 1.4, 21, 44, 'accent', .4)]
    P += [F(ccw([(27.4, 12), (37, 17.6), (37, 30), (20, 17), (20, 12)]), 22, 23.6, 'paint', .4), F(rr(34, 40, 37.4, 62, 1), 22, 23.6, 'steel', .4)]+[F(rr(12.6, z, 27, z+2.4, .8), 20.4, 21.7, 'dark', .3) for z in (40, 46, 52, 58)]+screws([(43.6+4, 25, z) for z in (8, 40, 74)]+[(30, 22.4, 70), (22, 22.4, 10)], Y, 1.2, .6)
    d = Matrix.Translation((62.5, 17.5, 0)) @ Matrix.Rotation(-math.pi/4, 4, 'Z')   # chamfer beside the door
    P += moved([W(rr(-8, z0, 8, z1, 1.2), 0, 0, 'dark', 0) for z0, z1 in ()]+[B(-8, -.6, 10, 8, 1.2, 34, 'frame', .5), B(-8, -.6, 40, 8, 1.2, 72, 'frame', .5), B(-5, 1, 15, 5, 1.8, 21, 'lamp', .25), B(-5, 1, 50, 5, 2, 66, 'dark', .4)]+screws([(x, 1.2, z) for x in (-6.6, 6.6) for z in (12, 32, 42, 70)], Y, .6, .4), d)
    P += [bevel(loft('roof', [[(x, y, z) for x, y in ccw([(-108, -112), (-108, -31), (-68.6, 8.4), (68.6, 8.4), (108, -31), (108, -112)])] for z in (79,)]+[[(x, y, 96) for x, y in ccw([(-79, -112), (-79, -35), (-68, -24), (68, -24), (79, -35), (79, -112)])]], 'paint'), 1.2, 3, 25)]
    P += moved(leg(), Matrix.Translation((110, -73, 0)))+moved(leg(), Matrix.Translation((92.3, -12.3, 0)) @ Matrix.Rotation(math.pi/4, 4, 'Z'))
    P += [W(rr(-104, 58, -44, 74, 2), 109.4, 111.4, 'frame', .6)]+[W(rr(y, 61, y+3, 71, 1.2), 111, 112.2, 'dark', .3) for y in range(-99, -50, 7)]+moved([B(-24, -.6, 57, 24, 1.4, 74, 'frame', .6)]+[B(x, 1, 61, x+3, 2.1, 70, 'dark', .3) for x in range(-20, 19, 7)], Matrix.Translation((90, -10, 0)) @ Matrix.Rotation(-math.pi/4, 4, 'Z'))
    # neck
    P += [B(-69.4, -111.4, 78, 69.4, 9.6, 180, 'paint', 1.6, 3), B(-46, 6, 100, 46, 11.6, 162, 'dark', .8), B(-55, 6, 80, 55, 20.4, 88, 'frame', 1, 3), B(-36.6, 8, 100, 36.6, 24, 108, 'dark', 1.2, 3), W([(8, 99.4), (25, 100.6), (30.6, 110), (28, 116.4), (8, 118)], -36.4, 36.4, 'frame', 1.0, 3)]
    P += [B(x, 28, 104, x+9, 31.6, 109, 'dark', .5) for x in (4, 18)]+[tube('hose', [(x, 13, 87), (x+1, 21, 91), (x+3, 23, 97), (x+2, 20, 103)], 2.3, 'rubber', 1.2, 14, .3, 1.8) for x in (12, 24)]+[tube('hose', [(52, 9, 87), (56, 17, 96), (57, 17, 108), (55, 13, 122), (52, 14, 131)], 2.6, 'rubber', 1.4, 16, .3, 1.8), tube('hose', [(63, 9, 84), (66.4, 13, 98), (66, 13, 114), (62, 13, 126)], 1.7, 'steel', 1.4, 16)]
    P += [disc((44, 18, 145), OX, 17.2, 18.4, 'frame', 1.2, 48), disc((61.6, 18, 145), OX, 14.6, 5.2, 'paint', 1.4, 48), disc((66.4, 18, 145), OX, 6, 1.2, 'steel', .4, 6)]+[bolt((66.6, 18+10.6*math.cos(t), 145+10.6*math.sin(t)), OX, 1.4, .7, 'steel', 'socket') for t in round_(8, .39)]
    P += [W(rr(-100, 104, -30, 156, 3), 69.2, 71.6, 'frame', .8), W(rr(-92, 112, -62, 148, 2), 71, 72.4, 'dark', .5), W(rr(-54, 112, -38, 130, 1.4), 71, 72.6, 'lamp', .4)]+[W(rr(-90, z, -64, z+3, 1), 72, 73.6, 'frame', .4) for z in range(115, 145, 6)]+screws([(71.6, y, z) for y in (-97, -33) for z in (107, 153)], OX, 1.2, .6)
    # projector head on its arm: a round housing that hangs over the emitter
    P += [slab([(126.3, 44.6, 36, 92.2), (134, 53.4, 30, 92.6), (163.6, 53.6, 30, 92.8), (187.9, 40.4, 26, 92.4)], 'paint', 1.6, 4)]; hd = P[-1]
    for t in (25, 68): cut(hd, *moved([B(44, -6.4, 134.6, 70, 6.4, 150, 'dark', 0)], Matrix.Translation((0, 92.6, 0)) @ Matrix.Rotation(math.radians(t), 4, 'Z')))
    P += [slab([(127.4, 48, 30, 92.4), (185, 39, 30, 92.4)], 'dark', 0)]+polar_at([B(40, -4.6, 137, 51, 4.6, 147.4, 'frame', .8), B(50, -2.8, 139.4, 52, 2.8, 145, 'lamp', .4)], (0, 92.6, 0), (25, 68))+polar_at([B(50, -4, 155, 54.8, 4, 160, 'steel', .7)], (0, 92.6, 0), (4, 46, 88))
    P += [lathe([(28, 186), (33.4, 186), (33.4, 188.4), (32, 190.2), (29.4, 190.2), (28, 189)], (0, 92, 0), Z, 'frame', .35), disc((0, 92, 187), Z, 28.4, 1.8, 'frame', .3, 64)]+polar_at([B(7, -1.6, 188.4, 25, 1.6, 189.8, 'dark', .4)], (0, 92, 0), range(0, 360, 20))+[disc((0, 92, 188), Z, 5.4, 2.4, 'steel', .5, 40)]
    P += [lathe([(24, 122), (41, 123.4), (42.6, 125), (42.6, 129), (24, 129)], (0, 92.4, 0), Z, 'frame', .5), lathe([(23, 124), (26, 121.4), (27.6, 122), (27.6, 128), (23, 128)], (0, 92.4, 0), Z, 'steel', .3), disc((0, 92.4, 125.4), Z, 23.4, 3, 'lamp', .2, 56), disc((0, 92.4, 123.4), Z, 7, 3, 'dark', .6, 32)]
    P += [bevel(loft('arm', [[(x, y, z) for y, z in ((8, 132), (40, 128), (60, 132), (60, 184), (40, 187), (8, 176))] for x in (-44, 44)], 'paint'), 1.4, 3, 25), B(-30, 10, 176, 30, 44, 190, 'frame', 1.6, 3), W([(44, 142), (74, 142), (80, 148), (80, 160), (44, 160)], 40, 54.6, 'frame', .8)]+[W(rr(y, 145, y+3, 157, 1.2), 54, 55.6, 'dark', .4) for y in (50, 56, 62, 68)]+[tube('hose', [(38, 8, 172), (40, 22, 182), (39, 36, 191), (34, 52, 189)], 2.8, 'rubber', 1.4, 18, .35, 2)]
    # hood above it, with a groove along the middle
    pr = [(-112, 164), (9, 164), (12, 169), (26, 190), (38, 205), (-11, 268), (-112, 268)]; en = [(-112, 164), (6, 164), (10, 170), (20, 184), (31.9, 197.4), (-13, 258), (-112, 258)]
    h = loft('hood', [[(x, y, z) for y, z in q] for x, q in ((-70, en), (-54, pr), (54, pr), (70, en))], 'paint'); cut(h, W([(-200, 258), (-15.6, 258), (3.4, 235.5), (60, 235.5), (60, 400), (-200, 400)], -20, 20, 'dark', 0)); P.append(bevel(h, 1.6, 4, 24))
    P += [B(-17, -108, 256, 17, -22, 261, 'dark', 1), tube('pipe', [(8, -108, 262.6), (8, -20, 262.6), (8, -10, 257), (8, 2, 242), (8, 6, 232)], 3, 'steel', 1.8, 20)]+[B(3, y, 259, 13, y+4, 266.4, 'frame', .7) for y in (-96, -66, -36)]
    s = Matrix.Translation((0, 13.5, 236.5)) @ Matrix.Rotation(-math.atan2(63, 49), 4, 'X')   # the sloping front, y up along it
    P += moved([H(rr(28, -34, 50, -14, 2.4), -.6, 1.6, 'frame', .7, 3), H(rr(31, -31, 47, -17, 1.6), 1.2, 2.4, 'dark', .4)]+[H(rr(32.5, y, 45.5, y+2, .8), 2, 3.4, 'frame', .3) for y in (-29.4, -25.6, -21.8)]+[disc((39, 6, -.6), Z, 7.6, 2.4, 'frame', .6, 40), disc((39, 6, 1.4), Z, 4.6, 1.4, 'steel', .4, 6), H(rr(-13, -33, 13, -22, 1.6), -.6, 1.6, 'frame', .5), H(rr(-10, -30.6, 10, -24.4, .8), 1.2, 1.9, 'lamp', .2)]+screws([(x, y, 0) for x in (26, 51.4) for y in (-37, 20)], Z, 1.3, .7), s)
    P += [W([(192, 0)], 0, 0, 'dark', 0) for _ in ()]+[F(rr(34, 176, 52, 188, 2), 17, 22, 'frame', .8)]
    # shoulder pods with the bearing for the arms
    P += [bevel(loft('pod', [[(x, y, z) for x, z in ccw([(66, 170), (122, 170), (122, 234), (66, 260)])] for y in (-112, -27)]+[[(x, -14, z) for x, z in ccw([(66, 174), (112, 174), (112, 230), (66, 252)])]], 'paint'), 1.8, 4, 24), disc((66, -62, 170), OX, 26, 62, 'frame', 1.4, 56), lathe([(9, 0), (22, 0), (22, 1.8), (20.4, 3), (10, 3), (9, 2)], (127.6, -62, 170), OX, 'steel', .4), disc((127, -62, 170), OX, 8, 2.4, 'dark', .5, 6)]+[bolt((130.4, -62+15.6*math.cos(t), 170+15.6*math.sin(t)), OX, 1.7, .9, 'steel', 'socket') for t in round_(8)]
    P += [W(rr(-104, 200, -34, 228, 3), 121, 123.6, 'frame', .8), W(rr(-98, 205, -70, 223, 2), 123, 124.4, 'dark', .5), W(rr(-62, 206, -44, 222, 1.6), 123, 124.4, 'accent', .4)]+[W(rr(-96, z, -72, z+2.4, .8), 124, 125.4, 'frame', .3) for z in (207, 211.6, 216.2, 220.4)]+[F(rr(76, 184, 106, 222, 2.4), -15, -12.4, 'frame', .8), F(rr(80, 206, 102, 218, 1.4), -12.8, -11.4, 'dark', .4)]+[F(rr(80, z, 102, z+2.4, .8), -12.8, -11.2, 'steel', .3) for z in (189, 194, 199)]
    return join('telebody', half(P))
def polar_at(objs, c, angles):
    out = []; objs = flat(objs)
    for a in angles: out += moved([link(bpy.data.objects.new('p', o.data.copy())) for o in objs], Matrix.Translation(c) @ Matrix.Rotation(math.radians(a), 4, 'Z'))
    for o in objs: bpy.data.objects.remove(o)
    return out
TELEBODY = [((0, 25, 0), (55, 160, 3)), ('column', [(0, -110), (110, -110), (110, -30), (55, 25), (0, 25)], 0, 80), ((0, -110, 80), (70, 10, 258)), ('column', [(0, 40), (45, 40), (53, 92), (38, 130), (0, 146)], 126, 188), ((0, 10, 126), (62, 40, 205)), ((70, -110, 158), (128, -25, 240)), ((110, -98, 0), (150, -48, 44)), ('column', [(74, 6), (110, -30), (138, -2), (102, 34)], 0, 44)]

def tele_arm():
    """hangs on the shoulder at y = 0; its dish looks along -x"""
    body = [(12, 0), (12, 47.5), (-20.2, 95.6), (-20.2, 122.1), (-43.7, 142), (-43.7, 87.4), (-12, 47.5), (-12, 0)]; P = [H([(12, 2), (12, 48.4), (-18, 95), (-18, 104), (-32, 100), (-12, 48.4), (-12, 2)], -16.4, 16.4, 'paint', 1.4, 4)]
    P += [bevel(loft('hub', [[(x, y, z) for y, z in ccw([(a, -b), (a, b), (a+f, c), (d, c), (e, g), (e, -g), (d, -c), (a+f, -c)])] for x, a, b, f, c, d, e, g in ((-46, 87.3, 16.5, 6, 25, 123, 142, 7.4), (-43, 87.3, 16.5, 6, 25, 123, 142, 7.4), (-20.2, 95.6, 13, 3, 16.5, 112.6, 122.1, 7.4), (-17.4, 97.6, 10, 3, 13, 111, 119, 6))], 'frame'), 1.2, 3, 25)]
    P += [H(rr(-9, 4, 9, 40, 2.4), -18, 18, 'frame', .8, 3), H(rr(-7, 8, 7, 22, 1.6), -19, 19, 'paint', .5), disc((0, 31, -19.4), Z, 5.6, 38.8, 'steel', .6, 40), disc((0, 31, -20.2), Z, 3, 40.4, 'dark', .4, 6)]+[B(11, 6, z-4, 13.6, 42, z+4, 'frame', .6) for z in (-9, 9)]+[B(-13.6, 6, -10, -11, 40, 10, 'dark', .8), B(-14.6, 10, -6, -13, 24, 6, 'lamp', .4), B(11, -.2, -17.4, 13.4, 4.4, 17.4, 'steel', .6), B(-13.4, -.2, -17.4, -11, 4.4, 17.4, 'steel', .6), B(-12, -.2, 15.6, 12, 4.4, 17.8, 'steel', .6), B(-12, -.2, -17.8, 12, 4.4, -15.6, 'steel', .6)]
    P += [tube('hose', [(13, 30, s*5), (17, 46, s*5), (9, 66, s*6), (-6, 84, s*6), (-15, 96, s*6)], 2.2, 'rubber', 1.4, 18, .3, 1.8) for s in (-1, 1)]+[tube('ram', [(-2, 44, s*18), (-28, 88, s*20)], 2.4, 'steel', 1, 20) for s in (-1, 1)]+[tube('ram', [(-2, 44, s*18), (-14, 64, s*19)], 3.6, 'dark', 1, 20) for s in (-1, 1)]+[disc((-1.4, 43, s*18-3 if s > 0 else -21), Z, 4.4, 6, 'frame', .6, 24) for s in (-1, 1)]
    P += [disc((-19, 108.6, 0), OX, 9, 4, 'steel', .8, 40), disc((-15.6, 108.6, 0), OX, 5, 1.6, 'dark', .4, 6)]+[bolt((-21, 108.6+12*math.cos(t), 11*math.sin(t)), OX, 1.2, 1.4) for t in (.5, 2.6, 3.7, 5.8)]
    D = [lathe([(20, 28), (55, 21.2), (55, 19.6), (20, 19.6)][::-1], (0, 0, 0), Z, 'paint', .5, 96), lathe([(51.4, 1.6), (53.2, 2.6), (55.1, 7.6), (55.1, 11), (53.6, 12), (53.6, 17), (55.1, 18), (55.1, 20.6), (50, 20.6), (49.6, 1.8)], (0, 0, 0), Z, 'dark', .4, 96), lathe([(49.8, 3), (49.8, 0.2), (47.2, 0), (45.6, 1.6), (33.4, 17.4), (33.4, 20.4), (49, 20.4)], (0, 0, 0), Z, 'frame', .35, 96), disc((0, 0, 17.6), Z, 34, 3, 'dark', 0, 72)]
    D += [lathe([(27, 15.2), (30.8, 15.2), (30.8, 19), (27, 19)], (0, 0, 0), Z, 'steel', .4), lathe([(16, 14.2), (25, 16.2), (25, 19), (16, 19)], (0, 0, 0), Z, 'lamp', .3), disc((0, 0, 10.4), Z, 9.6, 8, 'frame', 1, 48), disc((0, 0, 9), Z, 5.6, 2.4, 'lamp', .5, 36)]
    D += polar_at([bevel(loft('fin', [[(x, y, z) for x, z in ((34, 14.8), (46, -.4), (47.4, .8), (36, 18.4))] for y in (-1.6, 1.6)], 'steel'), .3, 2, 25), B(9, -1.4, 13, 28, 1.4, 16.4, 'steel', .4, 2)], (0, 0, 0), range(0, 360, 30))+polar_at([B(53, -5, 12.4, 56, 5, 16.6, 'steel', .5), B(53, 8, 13, 54.6, 15, 16, 'lamp', .3)], (0, 0, 0), range(0, 360, 45))+polar_at([B(53, -1.6, 12.6, 55.4, 1.6, 16.4, 'accent', .3)], (0, 0, 0), (22, 142, 262))
    D += polar_at([disc((38, 0, 21.6), Z, 6, 4.6, 'frame', .6, 40), disc((38, 0, 25.6), Z, 4, 1.4, 'steel', .4, 6)], (0, 0, 0), (0, 180))+polar_at([bolt((50, 0, 21.6), Z, 1.4, 1.2, 'steel', 'socket')], (0, 0, 0), range(15, 375, 30))+polar_at([B(30, -2, 22, 52, 2, 25, 'dark', .6)], (0, 0, 0), (45, 135, 225, 315))
    D += moved([], Matrix()); P += moved(D, Matrix.Translation((-78.6, 108.1, 0)) @ Vector((0, 0, 1)).rotation_difference(Vector((1, 0, 0))).to_matrix().to_4x4())
    return join('telearm', flat(P))
TELEARM = [((-13, 0, -17), (13, 50, 17)), ('column', ccw([(12, 47), (-18, 95), (-18, 122), (-44, 142), (-44, 88), (-12, 47)]), -20, 20), ((-78, 69, -39), (-46, 147, 39)), ((-78, 53, -17), (-46, 163, 17)), ((-78, 91, -54), (-46, 125, 54))]

def tele_shoulder():
    P = []; q = [(-33.9, -14), (-11.7, -38.3), (72.1, -38.3), (92.3, -18.8), (92.3, 25.9), (72.1, 45.7), (-33.9, 45.7)]; q2 = [(-25.9, -9), (-6.6, -30.3), (68.8, -30.3), (84.3, -15.4), (84.3, 22.6), (68.8, 37.7), (-25.9, 37.7)]
    b = loft('box', [[(x, y, z) for y, z in ccw(r)] for x, r in ((126, q), (200, q), (212, q2))], 'paint'); cut(b, disc((151, 90, -60), Z, 20.6, 130, 'dark', 0, 48)); P.append(bevel(b, 1.8, 4, 24))
    P += [disc((151, 84, -38.3), Z, 17.6, 84, 'frame', 1.4, 56), disc((151, 84, -40), Z, 12, 87.6, 'steel', .8, 48), disc((151, 84, -41.4), Z, 6, 90.4, 'dark', .5, 6)]+[lathe([(17, z), (19, z), (19, z+5), (17, z+5)], (151, 84, 0), Z, 'steel', .4) for z in (-24, 26)]+[bolt((151+9.2*math.cos(t), 84+9.2*math.sin(t), 47.4), Z, 1.3, .8, 'steel', 'socket') for t in round_(8)]
    P += [bevel(loft('plate', [[(x, y, z) for x, z in ccw([(86, -38.3), (128, -38.3), (128, 45.7), (86, 45.7)])] for y in (57.1, 72.1)]+[[(x, 92.3, z) for x, z in ccw([(106, -18.8), (128, -18.8), (128, 25.9), (106, 25.9)])]], 'paint'), 1.4, 3, 24), F(rr(88, -30, 122, 37, 2.4), 54.6, 58, 'frame', .8)]+[F(rr(92, z, 118, z+4, 1.4), 53.4, 55.4, 'dark', .4) for z in (-24, -16, -8, 12, 20, 28)]
    P += [H(rr(134, -26, 192, 30, 4), 44.6, 47, 'frame', .8), H(rr(140, -20, 186, 0, 2), 46.6, 48, 'dark', .4), H(rr(144, 8, 182, 24, 2), 46.6, 48.4, 'paint', .5)]+[H(rr(142+k*6, -18, 145+k*6, -2, 1), 47.4, 49, 'frame', .3) for k in range(7)]+screws([(x, y, 47) for x in (137, 189) for y in (-23, 27)], Z, 1.4, .8)+[H(rr(134, -4, 192, 60, 4), -40.6, -37, 'frame', .8), H(rr(142, 6, 184, 50, 3), -41.6, -39.6, 'dark', .5)]
    P += [W(rr(-16, -18, 62, 28, 3.6), 211, 213.8, 'frame', .9), W(rr(-9, -11, 25, 21, 2.4), 213, 214.6, 'dark', .5), W(rr(33, -4, 55, 18, 2), 213, 214.8, 'paint', .5)]+[W(rr(-6, z, 22, z+2.6, 1), 214, 215.6, 'frame', .3) for z in (-8, -2.4, 3.2, 8.8, 14.4)]+screws([(213.8, y, z) for y in (-13, 59) for z in (-15, 25)], OX, 1.4, .8)+[disc((212, 72, 3), OX, 7, 2.6, 'steel', .6, 36), disc((214, 72, 3), OX, 3.6, 1.2, 'dark', .3, 6)]
    # socket for the arm, tool side towards -y
    P += [F(rr(140, -12, 188, 34, 4), -36.6, -32, 'frame', 1), F(rr(146, -6, 182, 28, 3), -37.6, -35.4, 'dark', .6)]+[F(rr(172, 76, 198, 0, 0) if 0 else rr(174, -12, 196, 20, 2.4), 91, 94.6, 'frame', .8), F(rr(178, 6, 192, 15, 1.4), 94, 95.4, 'lamp', .3), F(rr(178, -8, 192, 1, 1.4), 94, 95.4, 'dark', .3)]
    P += [W(rr(-20, -8, 44, 30, 3), 123.6, 127, 'frame', .8), W(rr(-14, -2, 8, 24, 2), 122.6, 124.4, 'dark', .4)]+[tube('hose', [(125, 26, z), (113, 34, z+1), (104, 46, z), (103, 58, z)], 2.8, 'rubber', 1.4, 18, .35, 2) for z in (6, 16)]
    return join('teleshoulder', flat(P))
SHOULDER = [('column', ccw([(126, -34), (200, -34), (212, -26), (212, 84), (200, 92), (170, 92), (158, 102), (144, 102), (126, 72)]), -38, 45), ((86, 56, -38), (128, 90, 45))]

def tele_base():
    """half of a round shaft behind the teleporter, seen from -y; the shell is open towards +y"""
    pol = lambda r, a, z: (r*math.cos(math.radians(a)), r*math.sin(math.radians(a)), z); P = []
    shell = [(96, 0), (96, 254), (94, 257), (66, 287.4), (64.3, 288), (61, 288), (61, 286), (91, 253), (91, 0)]
    w = arc(shell, -92, 0, 'frame', 0, 1, 40); cut(w, F(rr(-15, 99, 15, 183, 8, 8), -120, -50, 'dark', 0)); P.append(bevel(w, .8, 2, 35))
    f = F(rr(-16.4, 97.6, 16.4, 184.4, 9, 8), -99, -65.4, 'dark', 0); cut(f, F(rr(-12.6, 101.4, 12.6, 180.6, 7, 8), -120, -50, 'dark', 0)); P += [bevel(f, .8, 3, 30), F(rr(-19.6, 94.4, 19.6, 187.6, 11, 8), -97.6, -94, 'steel', .6)]; cut(P[-1], F(rr(-14.6, 99.4, 14.6, 182.6, 8, 8), -120, -50, 'dark', 0))
    P += [W(rr(-90, 104+k*14, -72, 112+k*14, 2), 11.4, 13.4, 'frame', .5) for k in range(5)]
    # door skin: raised panels on the round wall
    band = lambda r0, r1, z0, z1, a0, a1, m, e=.6: arc([(r0, z0), (r1, z0), (r1, z1), (r0, z1)], a0, a1, m, e)
    P += [band(94, 98.4, 40, 90, -92, -64, 'paint', 1), band(94, 98.4, 192, 226, -92, -64, 'paint', 1), band(94, 98.4, 92, 190, -77, -60, 'paint', 1), band(97, 99.4, 46, 62, -76, -68, 'frame'), band(97, 99.8, 66, 84, -76, -68, 'dark'), band(94, 100, 0, 9, -92, 0, 'dark', 1), band(94, 98, 11, 36, -92, 0, 'paint', .8), band(94, 99, 230, 236, -92, 0, 'steel', .8), band(94, 98, 239, 252, -92, 0, 'frame', .8)]
    P += [band(97, 98.8, 13, 34, a, a+5, 'accent' if k % 2 else 'dark', .3) for k, a in enumerate(range(-90, -52, 5))]+[bolt(pol(98.4, a, z), pol(1, a, 0), 1.5, .9) for a, z in ((-79, 44), (-79, 86), (-66, 44), (-66, 86), (-79, 196), (-66, 196), (-79, 222), (-66, 222), (-75, 98), (-62, 98), (-75, 141), (-62, 141), (-75, 184), (-62, 184))]
    P += [band(97, 100, z, z+5, -70, -65, 'lamp', .4) for z in (112, 128, 154)]+[band(97, 99.6, 200, 218, -92, -82, 'dark', .5)]+[band(98.6, 101, z, z+2.4, -92, -83, 'steel', .3) for z in (202, 206.6, 211.2, 215)]
    # side and shoulders of the shaft
    for a in (-40, -20): P += [band(94, 99, 40, 226, a+17-3, a+17, 'steel', .7), band(94, 97.6, 44, 100, a, a+12, 'paint'), band(94, 97.6, 106, 160, a, a+12, 'paint'), band(94, 97.6, 166, 222, a, a+12, 'paint')]
    cone = lambda t, d: (95+(65-95)*t+d*.73, 255+(287-255)*t+d*.69)
    for a in range(-90, 0, 15): P += [arc([cone(.12, -1), cone(.12, 2.4), cone(.86, 2.4), cone(.86, -1)], a+1.4, a+13.6, 'paint', .7), arc([cone(.3, 2), cone(.3, 3.4), cone(.66, 3.4), cone(.66, 2)], a+4, a+11, 'dark', .4)]+[bolt((cone(t, 2.4)[0]*math.cos(math.radians(a+b)), cone(t, 2.4)[0]*math.sin(math.radians(a+b)), cone(t, 2.4)[1]), (math.cos(math.radians(a+b)), math.sin(math.radians(a+b)), .9), 1.2, .8) for t, b in ((.18, 2.6), (.18, 12.4), (.8, 2.8), (.8, 12.2))]
    P += [arc([(60.6, 284), (66.6, 284), (66.6, 288.6), (60.6, 288.6)], -92, 0, 'steel', .6)]
    # tall bracket at the side: foot and head stand out, the waist is cut back
    ft = ccw([(35, -86), (53.9, -104.6), (65.2, -104.6), (110.4, -59.3), (90, -38), (60, -70)]); ws = ccw([(58, -66.6), (76.5, -82), (87.8, -82), (110.4, -59.3), (90, -38), (66, -58)])
    L = [((0, ft), (35, ft), (68, ws)), ((68, ws), (156, ws)), ((156, ws), (189, ft), (224, ft))]
    P += [bevel(loft('br', [[(x, y, z) for x, y in q] for z, q in r], 'paint'), 1.6, 3, 22) for r in L]
    k = Matrix.Translation((87.8, -82, 0)) @ Matrix.Rotation(math.pi/4, 4, 'Z')   # its long face at 45 degrees; x along it, -y outward
    P += moved([B(-27, -1.8, z0, 27, 2, z1, 'frame', .8) for z0, z1 in ((6, 30), (194, 218))]+[B(3, -1.8, 74, 27, 2, 108, 'frame', .8), B(3, -1.8, 116, 27, 2, 150, 'frame', .8)]+[B(-20, -3, z0, 8, -1, z1, 'dark', .5) for z0, z1 in ((11, 25), (199, 213))]+[B(12, -3, z0, 22, -1, z1, 'lamp' if z0 == 11 else 'accent', .4) for z0, z1 in ((11, 25), (199, 213))]+[B(6, -2.8, z, 24, -1, z+3, 'dark', .4) for z in (80, 87, 94, 101, 122, 129, 136, 143)]+screws([(x, -1.8, z) for x in (-24.6, 24.6) for z in (8.6, 27.4, 196.6, 215.4)], (0, -1, 0), 1.2, .7), k)
    P += [tube('pipe', [(49+d, -79-d*.4, 40), (55+d, -74-d*.4, 66), (55+d, -74-d*.4, 158), (49+d, -79-d*.4, 184)], 3, 'steel', 1.6, 24) for d in (0, 7)]+[B(46, -86, z, 68, -66, z+5, 'frame', .8) for z in (84, 112, 140)]
    return join('telebase', half(P))
TELEBASE = [('column', [(96*math.cos(a), 96*math.sin(a)) for a in np.linspace(-math.pi/2, -math.pi/3.2, 4)]+[(84*math.cos(a), 84*math.sin(a)) for a in np.linspace(-math.pi/3.2, -math.pi/2, 4)], z0, z1) for z0, z1 in ((0, 98), (184, 256))]+[('column', ccw([(10, -96), (52, -84), (46, -72), (10, -84)]), 98, 184), ('column', ccw([(37, -87), (54, -104), (65, -104), (110, -59), (88, -37)]), 0, 32), ('column', ccw([(60, -65), (77, -82), (88, -82), (110, -59), (88, -37)]), 32, 192), ('column', ccw([(37, -87), (54, -104), (65, -104), (110, -59), (88, -37)]), 192, 224), ('column', ccw([(88, -40), (96, -20), (96, 0), (84, 0), (80, -40)]), 0, 256)]

def cave_grate():
    """rusty floor grate, 64 x 64"""
    P = [B(-32, -32, -4, 32, -28.6, 0, 'frame', .35), B(-32, 28.6, -4, 32, 32, 0, 'frame', .35), B(-32, -28.8, -4, -28.6, 28.8, 0, 'frame', .35), B(28.6, -28.8, -4, 32, 28.8, 0, 'frame', .35)]+[B(-29, y-1.2, -3.8, 29, y+1.2, -.15, 'frame', .3) for y in (-9.6, 9.6)]
    P += [B(x-.55, -29, -3.6, x+.55, 29, -.35, 'paint', .15, 2) for x in np.linspace(-26.4, 26.4, 23)]+[tube('rod', [(-29, y, -1.6), (29, y, -1.6)], .55, 'steel', 1, 12) for y in (-24, -19.2, -14.4, -4.8, 0, 4.8, 14.4, 19.2, 24)]
    P += [bolt((x, y, 0), Z, .9, .35) for x in (-30.3, 0, 30.3) for y in (-30.3, 30.3)]+[bolt((x, 0, 0), Z, .9, .35) for x in (-30.3, 30.3)]
    return join('grate', P)
GRATE = [((-32, -32, -4), (32, 32, 0))]

def spinner():
    """three claws round y"""
    band = lambda r0, r1, z0, z1, a0, a1, m, e=1.0: arc([(r0, z0), (r1, z0), (r1, z1), (r0, z1)], a0, a1, m, e, 3)
    at = lambda I, a: polar(I, a); both = lambda I: I+[q for q in mirror_z(I)]; P = []
    P += [band(244, 252, -62, 62, 170, 259, 'paint', 1.6), band(232, 246, -52, 52, 173, 256, 'dark', 0), band(251, 255.4, -14, 14, 172, 257, 'frame', 1.2)]+[band(251, 256.6, -60, 60, a, a+3, 'frame', 1) for a in (173, 201, 229, 254)]+[band(251, 254, s*38-14, s*38+14, a, a+10, 'frame', .8) for s in (-1, 1) for a in (180, 189+18, 236)]
    P += both([band(226, 250, 54, 66, 171, 258, 'frame', 1.6), band(212, 230, 40, 50, 186, 244, 'steel', 1.2)])+[bolt(tuple(Vector((256.4*math.cos(math.radians(a)), 256.4*math.sin(math.radians(a)), z))), (math.cos(math.radians(a)), math.sin(math.radians(a)), 0), 2.4, 1.6) for a in (174.5, 202.5, 230.5, 255.5) for z in (-48, -24, 24, 48)]
    # heavy pole shoes at both ends
    P += [bevel(loft('shoe', [[(r*math.cos(a), r*math.sin(a), z) for r, z in ccw([(180, -34), (188, -50), (240, -54), (240, 54), (188, 50), (180, 34)])] for a in np.radians(np.linspace(233, 257, 9))], 'paint'), 2.4, 4, 24), bevel(loft('shoe', [[(r*math.cos(a), r*math.sin(a), z) for r, z in ccw([(170, -38), (180, -52), (240, -54), (240, 54), (180, 52), (170, 38)])] for a in np.radians(np.linspace(172, 187, 7))], 'paint'), 2.4, 4, 24)]
    P += [band(177, 184, -30, 30, a, a+4, 'steel', 1) for a in (235, 241, 247, 252)]+[band(166, 174, -32, 32, a, a+3, 'steel', 1) for a in (173.4, 178, 182.6)]+both([band(196, 230, 50, 57, 236, 254, 'frame', 1), band(200, 212, 56, 59, 238, 246, 'dark', .8), band(216, 226, 56, 59, 238, 252, 'lamp', .8), band(190, 232, 50, 57, 174, 185, 'frame', 1)])
    # coil blocks, hoses and a nozzle that points inwards in the middle
    P += at([disc((158, 0, 0), OX, 21, 30, 'frame', 1.6, 56), lathe([(13, 0), (24, 0), (26, 3), (26, 12), (23, 15), (13, 15)], (143.6, 0, 0), OX, 'steel', .7), disc((153, 0, 0), OX, 13.4, 6, 'dark', 0, 40), disc((149, 0, 0), OX, 5, 5, 'lamp', 1, 32), disc((184, 0, 0), OX, 34, 52, 'dark', 2, 64)]+[lathe([(33, 0), (37, 0), (37, 5), (33, 5)], (190+k*10, 0, 0), OX, 'steel', .8) for k in range(4)], 209)
    P += both(at([B(168, -15, 40, 234, 15, 72, 'paint', 2.6, 4), B(176, -17, 48, 226, 17, 64, 'frame', 1.6), B(163, -9, 46, 171, 9, 66, 'steel', 1.4)]+[B(180+k*9, -10, 71, 185+k*9, 10, 76, 'dark', 1) for k in range(5)], 214))
    P += [bevel(loft('coil', [[(r*math.cos(a), r*math.sin(a), z) for r, z in ccw([(164, -42), (174, -56), (238, -58), (238, 58), (174, 56), (164, 42)])] for a in np.radians(np.linspace(a0, a1, 5))], 'frame'), 2.2, 4, 24) for a0, a1 in ((190, 199), (222, 229))]+[band(160, 240, -61, 61, a, a+1.4, 'steel', .8) for a in (191.5, 194.5, 197, 223.5, 226)]
    pt = lambda r, a, z: (r*math.cos(math.radians(a)), r*math.sin(math.radians(a)), z)
    P += both([tube('hose', [pt(200, 186, 46), pt(188, 190, 64), pt(184, 198, 68), pt(190, 206, 60)], 5, 'rubber', 1.4, 24, .8, 4), tube('hose', [pt(214, 187, 50), pt(206, 192, 68), pt(206, 200, 70), pt(214, 207, 60)], 4, 'rubber', 1.4, 24, .7, 3.4), tube('hose', [pt(196, 220, 60), pt(186, 225, 68), pt(186, 231, 64), pt(196, 236, 48)], 5, 'rubber', 1.4, 24, .8, 4), tube('pipe', [pt(222, 188, 50), pt(222, 196, 68), pt(224, 212, 77), pt(222, 226, 68), pt(222, 234, 52)], 4, 'steel', 1.4, 24)])
    seg = join('seg', flat(P)); P = polar_at([seg], (0, 0, 0), (0, 120, 240)); return join('spinner', moved(P, ROT_X))
def mirror_z(objs):
    new = []
    for o in flat(objs): m = link(bpy.data.objects.new('m', o.data.copy())); m.data.transform(Matrix.Diagonal((1, 1, -1, 1))); m.data.flip_normals(); new.append(m)
    return new
SPINNER = [('slab', ccw([(r*math.cos(b), r*math.sin(b)) for r, b in ((170, math.radians(a)), (252, math.radians(a)), (252, math.radians(a+22.5)), (170, math.radians(a+22.5)))]), -60, 60) for k in range(3) for a in np.arange(170, 259, 22.5)+k*120]

def tele_console():
    """operator's stand; its screen faces +y and leans back"""
    c = -1.4; P = []; X = lambda I: moved(I, Matrix.Translation((c, 0, 0)))
    I = [H(ccw([(-17.4, 0), (-17.4, 19.6), (-14.8, 21.6), (14.8, 21.6), (17.4, 19.6), (17.4, 0)]), 0, 39, 'paint', .6, 3), B(-8, 15, 0, 8, 27, 9, 'frame', .6, 3), W([(20, 8.6), (26.5, 10), (25.6, 15), (28.6, 27.4), (33.6, 31.4), (33, 36), (20, 38)], -8, 8, 'frame', .6)]
    I += [H(ccw([(-22, -.6), (-22, 20.2), (-10.6, 30.6), (-8.6, 31.8), (8.6, 31.8), (10.6, 30.6), (22, 20.2), (22, -.6)]), 12.5, 22.5, 'paint', .9, 4), H(ccw([(-22.6, 1), (-22.6, 20.6), (-10.8, 31.2), (10.8, 31.2), (22.6, 20.6), (22.6, 1)]), 16, 19, 'dark', .4)]+[B(-5, 31, 14.4, 5, 32.6, 20.6, 'frame', .5), disc((0, 32.2, 17.5), Y, 2, .8, 'steel', .2, 6)]
    I += [W(rr(3, 1.4, 17, 10, .8), 17, 18.2, 'frame', .3), W(rr(5, 24.6, 17, 36, .8), 17, 18.2, 'frame', .3)]+[W(rr(5.6, z, 14.6, z+1, .4), 18, 18.6, 'dark', .1) for z in (3, 5.2, 7.4, 26.6, 28.8, 31, 33.2)]; I += both_xq(I[-9:])
    # head: tilted box
    h = [(-.5, 38), (22, 31), (36.6, 50.4), (39.6, 53.2), (39.4, 55), (33.4, 76.6), (31, 77.2), (26, 73), (14, 69), (-.5, 41)]
    o = W(h, -17.6, 17.6, 'paint', 0); t = Matrix(((-1, 0, 0, 0), (0, -.2834, .959, 37.4), (0, .959, .2834, 65.45), (0, 0, 0, 1)))   # x to the viewer's right, y up the glass, z out of it
    cut(o, *moved([H(rr(-11.2, -10.8, 11.2, 10.8, .5), -.5, 9, 'dark', 0)], t)); I.append(bevel(o, .8, 3, 25)); I += moved([H(rr(-11.6, -11.2, 11.6, 11.2, .4), -1.2, -.35, 'screen', 0)]+[H(q, .3, 1.5, 'dark', .3) for q in (rr(-13.4, -12.2, -11.3, 12.4, .5), rr(11.3, -12.2, 13.4, 12.4, .5), rr(-13.4, 10.9, 13.4, 12.6, .5), rr(-13.4, -12.6, 13.4, -10.9, .5))]+[bolt((x, y, 1.5), Z, .45, .25, 'steel', 'socket') for x in (-12.4, 12.4) for y in (-11.7, 11.7)], t)
    I += [B(-15, 33, 41.5, 15, 34.8, 47, 'dark', .4) if 0 else W([(27, 41.6), (32.6, 45.2), (34.6, 49.4), (28, 49)], -15, 15, 'frame', .4), disc((0, 27.6, 38.4), (0, 1, -.6), 3.2, 2.4, 'dark', .3, 32), disc((0, 28.6, 37.8), (0, 1, -.6), 1.8, 1.8, 'lamp', .2, 24), W([(6, 56), (12, 52), (30, 70), (26, 75.6), (13, 71.4)], -8.4, 8.4, 'frame', .8)]+[W([(8+k*4.4, 61+k*3.0), (9.6+k*4.4, 59.6+k*3.0), (12+k*4.4, 63+k*2.6), (10.4+k*4.4, 65+k*2.6)], -6.6, 6.6, 'dark', .3) for k in range(3)]
    P += X(I)
    # round drum on one side, boxed unit on the other
    P += [disc((16, 26.3, 57.8), OX, 6.4, 3, 'dark', .4, 40), disc((18.2, 26.3, 57.8), OX, 9.9, 14.6, 'paint', .9, 56), disc((32.6, 26.3, 57.8), OX, 8, 2, 'frame', .5, 48), disc((34.4, 26.3, 57.8), OX, 3, .8, 'steel', .2, 6)]+[lathe([(9.6, 0), (10.4, 0), (10.4, 1.8), (9.6, 1.8)], (x, 26.3, 57.8), OX, 'dark', .15, 56, 2) for x in (21, 28.6)]+[bolt((34.5, 26.3+5.6*math.cos(q), 57.8+5.6*math.sin(q)), OX, .6, .35, 'steel', 'socket') for q in round_(6)]
    P += [disc((-20.6, 26.4, 57.8), OX, 6.2, 5, 'dark', .4, 40), W([(16, 56.1), (30.2, 47.8), (33, 48.6), (38.4, 57.6), (37.6, 60.4), (23.2, 69), (21, 68)], -37, -19.6, 'paint', .8, 3), W([(18.6, 56.8), (30.4, 50), (32, 50.6), (36, 57.6), (35.2, 59.4), (23.6, 66.4), (22.2, 65.6)], -38.8, -36, 'frame', .6)]
    P += [bolt((-38.8, y, z), (-1, 0, 0), .6, .35, 'steel', 'socket') for y, z in ((20.8, 57.2), (31, 51.8), (34.2, 58.2), (24, 64.4))]+[W([(25, 57), (29, 54.7), (31, 58), (27, 60.4)], -39.6, -38, 'lamp', .3)]
    P += [tube('hose', [(-24, 24, 50), (-23, 18, 44), (-20.4, 15, 36), (-19, 13, 28)], 1.2, 'rubber', 1.2, 16, .16, 1), tube('hose', [(22, 24, 49), (21, 17, 43), (18.4, 14, 35), (16.6, 12, 28)], 1.2, 'rubber', 1.2, 16, .16, 1)]
    return join('telegui', flat(P))
def both_xq(objs):
    new = []
    for o in flat(objs): m = link(bpy.data.objects.new('m', o.data.copy())); m.data.transform(Matrix.Diagonal((-1, 1, 1, 1))); m.data.flip_normals(); new.append(m)
    return new
def console_quads(): yield ('textures/common/entitygui', (9.6, 40.45, 55.3), (-12.4, 40.45, 55.3), (-12.4, 34.45, 75.6), (9.6, 34.45, 75.6))
CONSOLE = [((-19, 0, 0), (16.2, 22, 40)), ((-23.4, 0, 12.5), (20.6, 28, 22.5)), ([(0, 38), (36, 50), (39, 54), (33, 77), (14, 69)], -19, 16.2), ((18, 17, 48), (34, 36, 67)), ((-38.8, 18, 49), (-19, 36, 67))]
