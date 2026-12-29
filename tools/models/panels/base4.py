# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the fourth batch: Mars City, Alpha Labs and the factory walls outside. Drawn in game units like base3.py."""
from base import *
from base3 import boxes
from walls import scale

# ---- plates on both sides of a rail, bare, with slots or with ribs (lfwall27b, lfwall27a, lfwall26)
def railed(name, size, slots=(), ribs=(), clips=(), rail=(56, 72)):
    """slots, ribs: x0, y0, x1, y1 in a 128 unit picture; size: units the picture covers"""
    k = size/128; q = lambda *r: [v*k for v in r]; scale(1, size); a, b = rail; P = [ground(size, size, 2.2)]
    for x0, x1 in ((.7, a), (b, 127.3)):
        for y0, y1 in ((.7, 61.6), (64, 125.6)):
            o = plate('plate', R(*q(x0, y0, x1, y1), 1.2), -2.6, 0, 'paint', .5)
            bevel(o, .2)   # before the slots: their own slope does for an edge, sixty rounded ones would triple the triangles
            for r in slots:
                if x0 < r[0] < x1 and y0 < r[1] < y1: hole(o, R(*q(*r), 1.7*k), 1.1, 'dark', 0, .35)
            P.append(o)
            P += [slab(R(*q(*r), .5), -.2, .42, 'paint', .35, 0) for r in ribs if x0 < r[0] < x1 and y0 < r[1] < y1]
    P += [slab(R(*q(x-w/2, y, x+w/2, y+h), .6), -2.4, -.35, 'frame', .15, .15) for x, w, y, h in clips]
    m = (a+b)/2*k; w = (b-a)*k/2; o = plate('rail', R(m-w+.4, -4, m+w-.4, size+4), -2.6, -1.5, 'frame'); P.append(o)
    P += [slab(R(m-w*.62, -4, m-w*.34, size+4), -1.6, -.5, 'frame', .25, .14), slab(R(m+w*.34, -4, m+w*.62, size+4), -1.6, -.5, 'frame', .25, .14), slab(R(m-w*.16, -4, m+w*.16, size+4), -1.6, -.9, 'dark', .1, 0)]
    P += [slab(R(m-w*.75, y*k-2, m+w*.75, y*k+2, .5), -1.4, -.2, 'steel', .15, .14) for y in (31, 62.8, 94)]
    return done(name, P, size, size)
CL = [(x, 13, y, 4) for x in (11.5, 45.5, 83.5, 115.5) for y in (60.6, 124.6)]
def lfwall27b(): return railed('lfwall27b', 128, clips=CL)
def lfwall27a(): return railed('lfwall27a', 128, [(x-6, y-2.2, x+6, y+2.2) for x in (11, 29.5, 46.2, 82, 100, 117.4) for y in (9, 20, 31, 42, 53, 73, 84, 95, 106, 117)], clips=CL)
def lfwall26(): return railed('lfwall26', 256, ribs=[(a, y, b, y+2.2) for a, b in ((4, 18.5), (20.5, 36), (38, 53), (75, 89.5), (91.5, 107), (109, 124)) for y in [4.6+4*n for n in range(14)]+[68+4*n for n in range(14)]], clips=[(x, 3, y, 5.6) for x in (12, 46, 82, 116.5) for y in (60, 124)])

# ---- tall Mars City wall with a stepped post (mcityc13)
def mcityc13():
    scale(1, 256); W = 64; P = [ground(W, 256, 2.6)]
    for y0, y1 in ((.6, 127), (128.6, 255.4)):
        o = plate('slab', R(.5, y0, 44, y1, .8), -3, 0, 'paint', .25)
        for a, b in ((4, 18), (110, 124), (132, 146), (238, 252)):
            if y0 < a < y1: hole(o, R(38, a, 42, b, .5), 1.4, 'dark', 0, .2)
        if y0 < 10: hole(o, R(7.6, 61, 14.6, 117, .8), 1.8, 'dark', 0, .15)
        P.append(bevel(o, .25))
    P += [slab(R(8.2, 63+4.45*k, 14, 65.6+4.45*k), -1.7, -.25, 'frame', .5, 0) for k in range(12)]
    P.append(slab(R(18.5, 109, 35, 120, .8), -.1, .3, 'frame', .1, .14)); P += bolts((20, 33.5), (114.5,), .3, .45, .2); P += bolts((4, 34), (4, 123, 133, 251), 0, .8, .3)
    P += [slab(R(45.4, -4, 49, 260), -2.8, -1.1, 'frame', .2, .2), slab(R(50, -4, 68, 260), -2.8, .55, 'paint', .8, .3), slab(R(56, -4, 68, 260), .4, 1.3, 'paint', .5, .25)]
    P += [slab(R(52, y-5, 68, y+5, .6), .5, 1.7, 'frame', .2, .18) for y in (20, 128, 236)]
    return done('mcityc13', P, W, 256)

# ---- narrow strip of recessed plates beside a post (lfwall14g4)
def lfwall14g4():
    scale(1, 256); P = [ground(32, 256, 2.6)]
    for y0, y1, f in ((.5, 76, -1), (77.5, 109, -1), (115, 150, -.5), (151.5, 214, -1), (220, 255.5, -.5)): P.append(slab(R(.4, y0, 8.8, y1, .6), -2.8, f, 'frame', .3, .18))
    P += [slab(R(-3, 109.8, 9.6, 114.2, .5), -2.6, .1, 'steel', .3, .16), slab(R(-3, 214.8, 9.6, 219.2, .5), -2.6, .1, 'steel', .3, .16)]
    o = plate('post', R(10.6, -4, 31.4, 260), -3, .7, 'paint', .5)
    for y in (8, 127, 245): hole(o, R(22.5, y-6, 28.5, y+6, 1.4), 1.5, 'dark', .7, .3)
    P.append(bevel(o, .3)); P += [cyl('bolt', (-.4, *p2(25.5, y)), X, 1.5, .7, 8, 'steel', 1.1) for y in (8, 127, 245)]
    P.append(slab(R(13, -4, 16, 260), .5, 1.1, 'paint', .4, .14)); P += bolts((14.5,), (30, 92, 160, 222), 1.1, .7, .3)
    return done('lfwall14g4', P, 32, 256)

# ---- riveted ribs around hexagonal locks (enwall22)
def enwall22():
    import math
    scale(1, 256); W = 128; P = [ground(W, 256, 2.4)]; hexa = lambda x, y, r: [p2(x+r*math.cos(math.pi/3*k+math.pi/6), y+r*math.sin(math.pi/3*k+math.pi/6)) for k in range(6)][::-1]
    P.append(plate('back', R(-4, -4, W+4, 260), -2.6, -1.7, 'paint'))
    ribs = ((8, 36, 0), (47, 75, 0), (93, 118, .3), (121, 131, -.5), (134, 159, .3), (174, 202, 0), (211, 239, 0)); locks = ((111, 22, 5.2), (103, 126, 12), (111, 225, 5.2))
    for y0, y1, f in ribs:
        o = plate('rib', R(8, y0, 121 if y1-y0 > 20 else 91, y1), -2, f, 'paint', .8)
        for y in (y0+5, y1-5):
            if y1-y0 > 20 and not 90 < y < 160: hole(o, R(54, y-.9, 74, y+.9, .4), .8, 'dark', f)
        for x, y, r in locks:
            if y0-r < y < y1+r: hole(o, hexa(x, y, r+1.6), 1.3, 'dark', f)
        P.append(bevel(o, .28))
        if y1-y0 > 20: P += [cyl('rivet', (f-.02, *p2(12, y)), X, 1.1, .45, 8, 'steel', .7) for y in (y0+5, y1-5)]
        if y1-y0 > 20: P += [slab(R(a, y0+1, a+3.4, y1-1, .5), -2, f+.35, 'frame', .15, .16) for a in (2, 122.6)]
    for x, y, r in locks: P.append(slab(hexa(x, y, r), -1.9, .75 if r > 9 else .5, 'frame', .5, .25)); P.append(cyl('hub', (.4, *p2(x, y)), X, r*.42, .75 if r > 9 else .4, 10, 'steel', r*.34))
    P += [slab(R(102, y-3.4, 117, y+3.4, 2.6), -1.8, -.9, 'frame', .2, .2) for y in (83.5, 166.5)]; P += [slab(R(54, y-.9, 74, y+.9, .4), -1.8, -1.2, 'dark', .1, 0) for y in (41.5, 206.5)]
    return done('enwall22', P, W, 256)

# ---- factory wall outside: leaning plates, a riveted beam and long louvres (outfactory11)
def outfactory11():
    scale(1, 256); W = 256; P = [ground(W, 256, 3.6)]
    P += boxes([(0, 0, 32, 25, -.6, 'frame', 0, .3), (224, 0, 256, 25, -.6, 'frame', 0, .3), (33.5, 0, 222.5, 25, -1.6, 'frame'), (42, 10, 213, 23, -.5, 'paint', 2, .5), (0, 219, 256, 256, -1.8, 'paint', 0, .3), (0, 154, 256, 160, -.6, 'frame', 0, .4)], -4, W, 256)
    for x0, x1 in ((-4, 84.3), (85.7, 170.3), (171.7, 260)):   # leaning plates, the lower edge comes forward
        a, b = p2(x0, 95), p2(x1, 26.5); bm = bmesh.new(); r0 = [bm.verts.new((x, y, z)) for x, y, z in ((-4, a[0], a[1]), (-.3, a[0], a[1]), (-2.4, a[0], b[1]), (-4, a[0], b[1]))]; r1 = [bm.verts.new((v.co.x, b[0], v.co.z)) for v in r0]
        for k in range(4): bm.faces.new((r0[k], r0[(k+1) % 4], r1[(k+1) % 4], r1[k]))
        bm.faces.new(r0[::-1]); bm.faces.new(r1); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); P.append(bevel(obj('lean', bm, 'paint'), .25))
    for x in (6, 228): P.append(slab(R(x, 33, x+22, 45, 1.2), -2.6, -.9, 'frame', .3, .2)); P.append(slab(R(x+4, 36.5, x+18, 41.5, .8), -1, -.4, 'steel', .2, .16))
    P.append(slab(R(118, 31, 138, 44, 1), -2.6, -1.2, 'frame', .2, .2))
    P.append(slab(R(-4, 97, 260, 152), -4, 0, 'paint', .8, .35))
    for x in (64, 192): P.append(slab(R(x-4.5, 98.5, x+4.5, 150.5, 1.5), -.2, 1.9, 'paint', 1.8, .3))
    P += [cyl('rivet', (-.02, *p2(x, y)), X, 1.7, .8, 8, 'steel', 1.1) for x in (34, 45, 83, 94, 162, 173, 211, 222) for y in (109, 119.5, 130, 141)]
    P += [slab(R(x, 151, x+18, 157, 1), -1, .4, 'frame', .3, .18) for x in (31, 79, 159, 207)]
    for x0, x1 in ((4, 122), (134, 252)): P += [slab(R(x0, y, x1, y+7.6, .8), -3.8, -.7, 'paint', 1.2, .22) for y in (164, 175, 186, 197, 208)]
    P += [slab(R(124, 160, 132, 218, .8), -3.8, -.2, 'frame', .4, .2), slab(R(-4, 160, 2.4, 218), -3.8, -.2, 'frame', .4, .2), slab(R(253.6, 160, 260, 218), -3.8, -.2, 'frame', .4, .2)]
    P += [slab(R(96, y, 118, y+9, .8), -1, -.2, 'frame', .3, .16) for y in (185.4, 196.4)]; P += bolts((8, 14, 20, 242, 248), (6,), -.6, .9, .4); P += bolts((11, 17, 239, 245), (12,), -.6, .9, .4)
    return done('outfactory11', P, W, 256)

# ---- factory wall outside: tall ribbed plates under a dark hood (outfactory15)
def outfactory15():
    scale(1, 256); W = 256; P = [ground(W, 256, 2.6)]
    P += boxes([(0, 0, 256, 43, -.7, 'frame', 0, .2), (0, 44.5, 256, 56, -.1, 'frame', 0, .6), (0, 57.5, 256, 62, .5, 'frame', 0, .4), (0, 207, 256, 256, -.5, 'paint', 0, .3)], -3, W, 256)
    P += [slab(R(x-6, y-1.6, x+6, y+1.6, .5), -1, -.2, 'steel', .15, .12) for x in (64, 128, 192) for y in (6, 38)]
    for x in (0, 64, 128, 192):   # each plate carries a raised field between two folds
        o = plate('field', R(x+.6, 63.4, x+63.4, 205.6), -3, -.5, 'paint')
        for a in (8, 20.5, 43, 55.5): hole(o, R(x+a-.8, 116, x+a+.8, 136, .4), 1, 'dark', -.5)
        P.append(bevel(o, .22)); P.append(slab(R(x+13.5, 66, x+50, 202, 2), -.6, .45, 'paint', .9, .3)); P.append(slab(R(x+16, 64, x+47, 68, .8), -.6, .85, 'frame', .3, .2)); P += bolts((x+17.5, x+46), (197,), .45, .9, .4)
    P += [slab(R(x-1, 232, x+1, 240, .4), -.6, 0, 'dark', .1, 0) for x in (20, 88, 166, 236)]; P += [slab(R(a, 208, b, 256), -2, .2, 'frame', .4, .25) for a, b in ((-4, 14), (242, 260))]
    return done('outfactory15', P, W, 256)
