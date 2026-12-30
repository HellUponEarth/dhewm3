# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the fifth batch: mostly Mars City, a shutter, a truss and the computer room. Drawn in game units like base3.py."""
import math
from base import *
from base3 import boxes
from walls import scale

def lean(x0, y0, x1, y1, top, foot, mat='paint', back=-4.0):
    """plate whose face leans: x of the face at the upper and at the lower edge"""
    a, b = p2(x0, y1), p2(x1, y0); bm = bmesh.new(); r0 = [bm.verts.new(v) for v in ((back, a[0], a[1]), (foot, a[0], a[1]), (top, a[0], b[1]), (back, a[0], b[1]))]; r1 = [bm.verts.new((v.co.x, b[0], v.co.z)) for v in r0]
    for k in range(4): bm.faces.new((r0[k], r0[(k+1) % 4], r1[(k+1) % 4], r1[k]))
    bm.faces.new(r0[::-1]); bm.faces.new(r1); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); return obj('lean', bm, mat)
def fold(x0, x1, pts, mat='paint', back=-5.0):
    """sheet bent along level lines: pts are (y, x of the face) from the upper to the lower edge"""
    Z = [p2(x0, y)[1] for y, _ in pts]; ys = p2(x0, 0)[0], p2(x1, 0)[0]; bm = bmesh.new()
    a, b = [[bm.verts.new((x, y, z)) for (_, x), z in zip(pts, Z)]+[bm.verts.new((back, y, Z[-1])), bm.verts.new((back, y, Z[0]))] for y in ys]
    n = len(a)
    for k in range(n): bm.faces.new((a[k], a[(k+1) % n], b[(k+1) % n], b[k]))
    bm.faces.new(a[::-1]); bm.faces.new(b); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); return obj('fold', bm, mat)
def round_beam(x0, x1, y, r, front, mat, back=-5.0, n=6):
    """long half round bar, its foremost line at front"""
    return fold(x0, x1, [(y-r*math.cos(math.pi*k/n), front-r+r*math.sin(math.pi*k/n)) for k in range(n+1)], mat, back)
def capsule(x, y, l, r, a):
    """outline of a rounded slot at an angle, l from one centre to the other"""
    c, s = math.cos(a), math.sin(a); P = [(l/2+r*math.cos(t), r*math.sin(t)) for t in (-math.pi/2, -math.pi/6, math.pi/6, math.pi/2)]; P += [(-u, -v) for u, v in P]
    return [p2(x+u*c-v*s, y+u*s+v*c) for u, v in P][::-1]

# ---- rolling shutter of one piece per slat (gotcgate)
def gotcgate():
    scale(1, 256); q = 256/14; P = [ground(128, 256, 3)]
    for k in range(14):
        o = lean(2.4, k*q+.8, 125.6, k*q+q*.62, -.9, 0, back=-3.4)
        if k % 2 == 0:
            for x in (9, 107): hole(o, R(x, k*q+q*.36, x+12, k*q+q*.36+1.8, .4), 1.4, 'dark', -.3)
        P.append(bevel(o, .25)); P.append(slab(R(2.4, k*q+q*.6, 125.6, (k+1)*q+.8), -3.4, -2.1, 'frame', w=0))
    P += [slab(R(-4, -4, 1.8, 260), -3.4, -.4, 'frame', w=.15), slab(R(126.2, -4, 132, 260), -3.4, -.4, 'frame', w=.15)]
    return done('gotcgate', P, 128, 256)

# ---- truss girder (a_sgirder2)
def sgirder2():
    """open truss: the original picture has holes and casts no shadow. Less than 1 deep, or the engine closes its rim"""
    scale(1, 64); a = -.95; P = []
    for y0, y1, e in ((-4, 7, 5.6), (57.5, 68, 58.9)):
        P += [slab(R(-4, y0, 132, y1, 0), a, -.1, 'paint', w=0), slab(R(-4, min(e, y1 if y0 < 0 else y0), 132, max(e, y1 if y0 < 0 else y0), 0), a-.02, .35, 'paint', w=0)]
    for (x0, y0), (x1, y1) in (((9, 4), (58, 60)), ((119, 4), (70, 60))):
        d = 1 if x1 > x0 else -1; P += [beam((x0, y0), (x1, y1), 11, a+.1, -.35, 'paint', w2=.1), beam((x0, y0), (x1, y1), 4, a+.05, .2, 'paint', w2=.2)]
        P.append(slab([p2(*q) for q in ((x0-6*d, 3), (x0+21*d, 3), (x0+14*d, 15), (x0-1*d, 15))][::-d], a+.03, .1, 'frame', .2, .2)); P.append(slab([p2(*q) for q in ((x1+6*d, 61), (x1-21*d, 61), (x1-14*d, 49), (x1+1*d, 49))][::-d], a+.03, .1, 'frame', .2, .2))
        P += bolts((x0+1*d, x0+7*d, x0+13*d), (10,), .1, .8, .4); P += bolts((x1-1*d, x1-7*d, x1-13*d), (54,), .1, .8, .4)
        rod = [(x0+27*d, 6), (x0+27*d, 11), (x0+31*d, 14), (128 if d > 0 else 64, 14)] if d < 0 else [(x0+27*d, 6), (x0+27*d, 11), (x0+31*d, 14), (64, 14)]
        P.append(tube([rod[0], rod[1], rod[2], (64, 14)], .9, -.4, 'frame', 6, 6))
    return done('sgirder2', P, 128, 64)

# ---- plain steel plate with eight bolts (stelabwafer1)
def wafer():
    scale(1, 64); P = [ground(256, 64, 1.6)]; o = plate('plate', R(.7, .7, 255.3, 63.3, 1), -2, 0, 'paint', .6); hole(o, R(17, 56.6, 32, 60, .5), 1.1, 'dark', 0, .2); P.append(bevel(o, .25))
    for x in (19, 30.4):
        for y in (13.7, 23.7, 34.6, 45.7): P.append(cyl('washer', (-.02, *p2(x, y)), X, 1.9, .28, 10, 'frame', 1.7)); P.append(cyl('bolt', (.2, *p2(x, y)), X, 1.15, .6, 6, 'steel', 1))
    P += bolts((250,), (5, 59), 0, .8, .35); return done('wafer', P, 256, 64)

# ---- square computer room panels with a raised frame (cpupanels1)
def cpupanels1():
    scale(1, 128); W = 512; P = [ground(W, 128, 1.6)]
    for k in range(4):
        x = 128*k; o = plate('panel', R(x+1.4, 1.4, x+126.6, 126.6, 1.5), -2, 0, 'paint', .5); hole(o, R(x+13.5, 13.5, x+114.5, 114.5, 2), .8, 'frame', 0, .5); P.append(bevel(o, .25))
        P.append(slab(R(x+16.5, 16.5, x+111.5, 111.5, 2), -1.4, .1, 'paint', .6, .25)); P += bolts((x+7, x+121), (7, 121), 0, 1.1, .5)
        P += [slab(R(x+a, 49, x+a+3.4, 72, .5), -1.6, .45, 'steel', .2, .16) for a in (2.6, 122)]
    return done('cpupanels1', P, W, 128)

# ---- four leaning plates between pale ledges (minwall11)
def minwall11():
    scale(1, 256); P = [ground(256, 256, 4)]
    a = lean(.6, 6, 255.4, 65.5, -2.2, -.2)
    for x, y in ((14, 38), (30, 38), (46, 38), (22, 50), (38, 50)): hole(a, capsule(x, y, 0.01, 1.7, 0), 2.4, 'dark', -.8)
    hole(a, R(174, 39, 200, 48, .8), 2, 'dark', -.8); b = lean(.6, 70.5, 255.4, 129, -2.2, -.2); hole(b, R(10, 91, 30, 97.5, .6), 2.2, 'dark', -1)
    c = lean(.6, 134.5, 255.4, 193.5, -2.2, -.2)
    for x in (41, 127, 213): hole(c, capsule(x, 167, 14, 3.2, math.radians(43)), 2, 'dark', -.8)
    d = lean(.6, 198.5, 255.4, 236, -2.2, -.6)
    for x in (34, 210): hole(d, R(x, 222, x+12, 234, .8), 1.6, 'dark', -.8)
    P += [bevel(o, .25) for o in (a, b, c, d)]
    P += [slab(R(-4, y0, 260, y1), -4, .7, 'frame', .5, .2) for y0, y1 in ((-4, 5), (66.3, 69.8), (129.8, 133.8), (194.3, 197.8))]
    P += [slab(R(176+8*k, 40.5, 181+8*k, 46.5, .5), -2.8, -.6, 'steel', .2, .14) for k in range(3)]; P += [cyl('ring', (-1.4, *p2(218, 44)), X, 9.4, 1.5, 16, 'paint', 8.6), cyl('ring', (0, *p2(218, 44)), X, 5.4, .8, 12, 'dark', 4.8), cyl('ring', (.5, *p2(218, 44)), X, 2.6, .7, 8, 'steel', 2.1)]
    P += [slab(R(120, 187.5, 137, 192.5, .6), -.8, .35, 'frame', .15, .14)]; P += [slab(R(x+2, 224, x+10, 232, .6), -2.4, -.8, 'frame', .3, .16) for x in (34, 210)]
    P += [slab(R(-4, 236.8, 260, 239), -4, -1.6, 'dark', w=0), slab(R(13, 239.6, 243, 254.6, .6), -4, -.6, 'paint', .2, .2), slab(R(117, 243, 140, 249, .6), -.8, -.25, 'dark', .1, 0)]
    P += [slab(R(x0, 232, x1, 260, 1.2), -4, .5, 'frame', .4, .25) for x0, x1 in ((-4, 12), (244, 260))]; P += [slab(R(x-.8, 244, x+.8, 249), -.7, -.1, 'dark', .1, 0) for x in (30, 95, 161, 222)]
    return done('minwall11', P, 256, 256)

# ---- layered wall of bent plates, a grip, a round beam and two rods in a deep slot (minwall8)
def minwall8():
    scale(1, 256); P = [ground(256, 256, 4.8)]
    P.append(fold(16, 240, [(.4, -2.6), (3, -1.2), (20, -.6), (50, -2.2)])); P += [slab(R(x0, -4, x1, 14, .8), -5, -.2, 'frame', .3, .3) for x0, x1 in ((-4, 14.6), (241.4, 260))]
    P += [slab(R(x, y, x+10, y+9.5, .8), -4.9, -.6, 'frame', .5, .3) for x in (3, 243) for y in (17, 28, 39)]
    a = fold(.8, 255.2, [(51.4, -1.4), (54, .9), (78, .5), (107, -1.6)]); hole(a, R(166, 54.5, 237, 75.5, 2), 1.8, 'dark', .5); hole(a, R(152, 54.5, 161, 72.5, .8), 2.2, 'dark', .5); hole(a, R(119, 99.5, 137, 103.5, .5), 2, 'dark', -1)
    P.append(fold(4, 252, [(109, -3.4), (111.5, -1.0), (117, -.8), (120, -3.0), (135, -3.0), (138, -.8), (143.6, -1.0), (146.4, -3.4)]))
    b = fold(.8, 255.2, [(148.4, -2.6), (151, -1.2), (176, -.6), (181, 1.0), (202, .7), (204.6, -1.6)])
    for r in ((26, 184, 47, 190), (208, 184, 229, 190)): hole(b, R(*r, .5), 2.6, 'dark', .9)
    hole(b, R(119, 153, 137, 156.6, .5), 2, 'dark', -1.1)
    P += [bevel(a, .4), bevel(b, .4), slab(R(169, 57, 234, 73, 1.6), -1.8, .5, 'paint', .5, .35), slab(R(20, 57, 127, 75, .8), .1, .95, 'frame', .15, .16)]; P += [slab(R(153.5, y, 159.5, y+6.5, .5), -2.0, .9, 'steel', .5, .3) for y in (56, 64.5)]
    o = plate('grip', R(96, 117.6, 160, 137.4, 4), -3.2, .4, 'frame', .8); hole(o, R(101, 121.6, 155, 133.4, 3), 3.4, 'dark', .4, .4); P.append(bevel(o, .5)); P.append(round_beam(101, 155, 127.5, 3.2, -.5, 'steel', -3.2)); P += [slab(R(x, 121, x+4, 134), -2.8, -.1, 'frame', .3, .3) for x in (116, 136)]
    o = plate('latch', R(120, 180, 138, 206, 2.4), .2, 2.0, 'frame', .5); hole(o, R(122.8, 183.4, 135.2, 191.6, .8), 1.4, 'dark', 2.0); hole(o, R(122.8, 194, 135.2, 202.4, .8), 1.4, 'dark', 2.0); P += [bevel(o, .3), slab(R(124, 185.6, 134, 189, .4), .5, 1.7, 'steel', .3, .2), slab(R(124, 196.6, 134, 200, .4), .5, 1.7, 'steel', .3, .2)]
    P += [round_beam(0, 256, 214.6, 8.4, 1.0, 'frame', n=8), round_beam(-1, 194, 231.6, 4.6, -.3, 'steel'), round_beam(-1, 194, 246.6, 4.6, -.3, 'steel')]
    P += [slab(R(x0, y0, x1, y1, 1.2), -4.9, f, 'frame', .9, .35) for x0, y0, x1, y1, f in ((-4, 224, 9, 260, .7), (18, 225.4, 34, 237.8, .5), (18, 240.4, 34, 252.8, .5), (122, 224, 135, 260, .8))]
    o = plate('box', R(194, 224.4, 260, 260, 0), -5, 1.0, 'paint', .9); P.append(bevel(o, .45)); P += [beam(p, q, 2.6, .8, 1.7, 'frame', w2=.3) for p, q in (((205, 229), (216, 236)), ((216, 236), (236, 236)), ((236, 236), (247, 229)), ((205, 253), (216, 246)), ((216, 246), (236, 246)), ((236, 246), (247, 253)))]
    return done('minwall8', P, 256, 256)

# ---- long riveted plate under a cable rail (mcityc10)
def mcityc10():
    scale(1, 128); W = 256; P = [ground(W, 128, 3.2)]
    P += boxes([(0, 0, 256, 7.5, -1.6, 'frame', 0, .4), (0, 25.5, 256, 30, -.9, 'frame', 0, .4), (106, 11.5, 123, 23, -.8, 'paint', 1), (170, 12, 181, 23, -.8, 'frame', 1), (17, 8, 5.5+24, 12, -1, 'frame')], -3.4, W, 128)
    P += [cyl('cable', (-2.0, -3, p2(0, y)[1]), Y, r, W+6, 8, m) for y, r, m in ((10.4, 1.3, 'steel'), (15, 1.6, 'frame'), (19.4, 1.3, 'steel'), (23, 1.0, 'frame'))]
    P += [slab(R(x0, -4, x1, 28.5, .8), -3.4, .3, 'frame', .3, .22) for x0, x1 in ((-4, 4.8), (123.4, 132.6), (251.2, 260))]
    P.append(slab(R(-4, 31.4, 260, 94.8), -3.4, 0, 'paint', .4, .25)); P += [cyl('rivet', (-.02, *p2(x, y)), X, 1.25, .6, 8, 'steel', .8) for x, y in ((3, 34), (68, 34), (188, 34), (252, 34), (3, 49), (77, 50), (111, 50), (149, 50), (182, 49), (217, 49), (230, 49), (3, 67), (77, 67), (111, 67), (130, 67), (149, 67), (182, 67), (217, 67), (230, 67), (130, 76), (3, 90), (252, 90))]
    P += [slab(R(116.5, 32.8, 140, 38.4, .5), -.1, .3, 'frame', .1, .12), slab(R(115, 88.6, 142, 92, .4), -.1, .25, 'frame', .1, .1)]
    o = plate('foot', R(-4, 96, 260, 118.6), -3.4, -.9, 'paint'); hole(o, R(38.5, 112, 61.5, 116.6, .5), 1.4, 'dark', -.9); hole(o, R(130.5, 98.6, 136, 103, .4), 1.6, 'dark', -.9); P.append(bevel(o, .2)); P += [slab(R(x, y, x+2.6, y+2.6, .3), -1.6, -.4, 'steel', .1, .12) for x in (118.4, 122.6) for y in (98.8, 103.4)]
    P += [slab(R(130, 108.6, 141, 118, .6), -1.6, -.2, 'frame', .2, .18), slab(R(201, 97, 229.5, 117, 1.6), -1.6, 0, 'frame', .3, .22), slab(R(204, 100.4, 214, 115.4, .8), -.2, .4, 'accent', .15, .16)]
    o = plate('rail', R(-4, 119.8, 260, 132), -3.4, .2, 'frame', .3)
    for x0, x1 in ((19, 45), (115, 141), (211, 237)): hole(o, R(x0, 123.4, x1, 126.2, .4), 1.6, 'dark', .2)
    P.append(bevel(o, .2)); P += bolts((5, 123-12, 145, 251), (124.6,), .2, .8, .35); return done('mcityc10', P, W, 128)

# ---- tall two-tone wall with a warning stripe and a ledge (mcityc1)
def mcityc1():
    scale(1, 256); P = [ground(256, 256, 3)]
    P += boxes([(0, 0, 256, 95, 0, 'paint', 0, .3), (0, 96.4, 256, 151, -.5, 'paint', 0, .3), (0, 162.6, 256, 238.6, -.1, 'paint', 0, .3), (0, 240, 256, 256, -1.4, 'frame', 0, .3)], -3.2, 256, 256); P.append(slab(R(-4, 152.4, 260, 161.4), -3.2, 1.4, 'frame', .9, .3))
    P += [cyl('rivet', (f-.02, *p2(x, y)), X, 1.3, .55, 8, 'steel', .9) for f, ys in ((0, (59, 78)), (-.1, (199, 222))) for y in ys for x in (22, 77, 111, 145, 182, 225)]
    P += [slab(R(x0, 242, x1, 260, .8), -3, -.2, 'frame', .3, .22) for x0, x1 in ((-4, 13), (243, 260))]; P += [slab(R(117, 248, 140, 252.6, .5), -1.6, -.9, 'dark', .1, 0)]; P += bolts((32, 95, 160, 224), (248,), -1.4, .9, .4)
    P += [slab(R(108, 38, 148, 50, .8), -.1, .3, 'frame', .1, .14), slab(R(108, 210, 148, 220, .8), -.2, .25, 'paint', .1, .14)]
    return done('mcityc1', P, 256, 256)

# ---- wall with a pale band over a dark apron and a row of vents (stewall2a)
def stewall2a():
    scale(1, 256); P = [ground(256, 256, 3)]
    a = plate('top', R(-4, -4, 260, 62), -3.2, -.3, 'paint', .2); hole(a, R(204, 11, 210.6, 32, .6), 1.6, 'dark', -.3); hole(a, R(216, 11, 240, 32, 1), 1, 'dark', -.3); hole(a, capsule(26, 22, 0.01, 4.4, 0), 1.4, 'dark', -.3); hole(a, R(36, 17, 39.6, 26, .5), 1.4, 'dark', -.3)
    b = plate('band', R(-4, 63.4, 260, 126), -3.2, .1, 'paint', .3)
    for r in ((17, 114, 44, 119), (212, 114, 239, 119)): hole(b, R(*r, .6), 1.6, 'dark', .1)
    c = lean(-4, 127.6, 260, 229.6, -1.6, -.4, 'paint', -3.2)
    for x in (30, 226): hole(c, R(x-2.4, 144, x+2.4, 156, 1.4), 1.8, 'dark', -1)
    hole(c, R(41, 217, 63, 223.4, .6), 1.6, 'dark', -.5); P += [bevel(o, .25) for o in (a, b, c)]
    P += [slab(R(219, 14, 237, 29, .8), -1.1, -.1, 'frame', .2, .16), cyl('knob', (-1.6, *p2(26, 22)), X, 2.6, 1.6, 10, 'steel', 2.1), slab(R(118, 121, 139, 131, 1), -.6, .8, 'frame', .2, .2)]
    P += [cyl('hub', (-1.4, *p2(128, 150)), X, 6.4, 1.1, 14, 'frame', 5.6), slab(R(116, 148.4, 140, 151.6, .5), -1.4, .3, 'frame', .2, .16)]; P += bolts((30, 226), (191,), -1, 1.3, .7)
    P.append(slab(R(-4, 230.6, 260, 238.6), -3.2, -2, 'dark', w=0)); P += [slab(R(14.6+6.35*k, 231.4, 18.2+6.35*k, 237.8), -2.4, -.6, 'frame', .2, 0) for k in range(36)]
    P += [slab(R(12, 239.8, 244, 260), -3.2, -.7, 'frame', .2, .2)]+[slab(R(x0, 231, x1, 260, 1), -3.2, .2, 'frame', .3, .25) for x0, x1 in ((-4, 11), (245, 260))]
    return done('stewall2a', P, 256, 256)

# ---- tall plain plate over a short one (minwall3d)
def minwall3d():
    scale(1, 256); P = [ground(128, 256, 2)]; notch = lambda y0, y1, a, b: [p2(*q) for q in ((1, y0), (127, y0), (127, a), (122.4, a+5), (122.4, b-5), (127, b), (127, y1), (1, y1), (1, b), (5.6, b-5), (5.6, a+5), (1, a))][::-1]
    for y0, y1, a, b, ys in ((1, 189.4, 31, 160, (10, 180)), (191.4, 255, 206, 241, (200, 247))): P.append(bevel(plate('plate', notch(y0, y1, a, b), -2.4, 0, 'paint', .4), .3)); P += [cyl('bolt', (-.02, *p2(x, y)), X, 1.7, .55, 8, 'steel', 1.3) for x in (12.5, 115.5) for y in ys]
    P += [slab(R(x0, 60, x1, 131, .5), -2.4, -.7, 'frame', .2, .2) for x0, x1 in ((-3, 4.4), (123.6, 131))]; return done('minwall3d', P, 128, 256)
