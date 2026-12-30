# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the sixth batch: the caves' columns, girders and vents, the big crate, the slab ceiling, the tram's door and
more Mars City and base walls. Most are drawn at half size: scale(.5, height) makes one drawing unit two game units."""
import math
from base import *
from base3 import boxes
from base5 import fold, round_beam, capsule, lean
from walls import scale

def frame(P, x0, y0, x1, y1, w, back, front, mat='frame', bev=.3):
    """four bars around an opening"""
    P += [slab(R(*r), back, front, mat, .3, bev) for r in ((x0, y0, x1, y0+w), (x0, y1-w, x1, y1), (x0, y0+w, x0+w, y1-w), (x1-w, y0+w, x1, y1-w))]
def rivets(at, x, r, h, n=8, mat='steel'): return [cyl('rivet', (x-.02, *p2(*q)), X, r, h, n, mat, r*.72) for q in at]

# ---- upright girder: two flanges, a sunken web with a channel, clamps every 30 units (cavfgirder1)
def cavfgirder1():
    scale(.5, 256); P = [ground(32, 256, 4.2), slab(R(4.4, -2, 11.6, 130), -4.4, -3.0, 'paint', 0, .1)]
    P += [slab(R(x0, -2, x1, 130), -4.4, 0, 'paint', .35, .3) for x0, x1 in ((.15, 4.6), (11.4, 15.85))]; P += [slab(R(x0, -2, x1, 130), -.2, .5, 'frame', .15, .14) for x0, x1 in ((.4, 1.5), (14.5, 15.6))]
    for y in (31, 63, 92): P += [slab(R(x0, y-1.6, x1, y+1.6, .3), -.3, .75, 'frame', .2, .16) for x0, x1 in ((1.7, 4.2), (11.8, 14.3))]; P += [slab(R(4.4, y-1.1, 11.6, y+1.1), -3.6, -1.5, 'frame', .3, .2)]; P += rivets(((8, y),), -1.5, 1, .55)
    P += [slab(R(5.4, y0, 10.6, y1, .6), -3.4, -.9, 'frame', .4, .25) for y0, y1 in ((-2, 3.6), (123.6, 130))]; P += rivets(((8, 9), (8, 47), (8, 78), (8, 119)), -3, .9, .5)
    return done('cavfgirder1', P, 32, 256)

# ---- heavy frame with four sunken plates (cavwafpanel1)
def cavwafpanel1():
    scale(.5, 256); P = [ground(128, 256, 3.4)]
    o = plate('frame', R(-2, -2, 66, 94.6), -3.6, 0, 'paint'); q = plate('frame', R(-2, 95.6, 66, 126.6), -3.6, 0, 'paint'); foot = slab(R(-2, 127.4, 66, 131), -3.6, 0, 'paint', w=.2)
    for a, y0, y1 in ((o, 2.8, 28.6), (o, 34.6, 60.4), (o, 66.4, 92.2), (q, 98.4, 124.6)):
        hole(a, R(3.4, y0, 60.6, y1, 1.6), 2.5, 'dark', 0, 1.0); P.append(slab(R(4.8, y0+1.2, 59.2, y1-1.2, 1), -3, -1.75, 'frame', .7, .3)); P += rivets([(x, y) for x in (7.4, 56.6) for y in (y0+3.6, y1-3.6)], -1.75, 1.05, .5)
    P += [bevel(o, .35), bevel(q, .35), foot, slab(R(26, 93.4, 38, 96.8, .4), -.6, .7, 'frame', .25, .2)]; return done('cavwafpanel1', P, 128, 256)

# ---- square column with a long hatch, a clamp and a studded foot (cavwarcol1)
def cavwarcol1():
    scale(.5, 256); P = [ground(64, 256, 3)]; o = plate('body', R(.5, -2, 31.5, 124), -3.2, 0, 'paint', .5); hole(o, R(4, 7, 27.6, 122, .4), .9, 'dark', 0, .1); P.append(bevel(o, .5))
    d = plate('hatch', R(4.6, 7.7, 27, 121.4, .5), -1.2, -.15, 'paint', .25)
    for y in (19.6, 31.6, 43.6): hole(d, R(10.4, y-1.1, 21.6, y+1.1, 1), .7, 'dark', -.15, .15)
    hole(d, R(5, 108, 26.6, 120.8, 2.4), .5, 'frame', -.15, .4); P.append(bevel(d, .25)); P += rivets([(x, y) for x in (8, 24) for y in (12,)], -.15, 1.6, .55, 10)
    P += rivets([(x+(1.8 if k % 2 else 0), y) for k, y in enumerate((111.4, 114.6, 117.8)) for x in ((7.6, 11.8, 16, 20.2) if k % 2 else (7.6, 11.8, 16, 20.2, 24.4))], -.65, .85, .4, 6)
    P += [slab(R(x0, 60, x1, 67.4, .8), -1, 1.1, 'frame', .4, .3) for x0, x1 in ((3, 9), (22.6, 28.6))]; P.append(slab(R(8.6, 62.2, 23, 65), -.9, .55, 'frame', .2, .2)); P += [slab(R(x-1.3, y0, x+1.3, y1, .4), -.8, .5, 'frame', .25, .2) for x in (7.9, 23.9) for y0, y1 in ((53.2, 58.6), (69.2, 74.6))]
    P += rivets([(x, y) for x in (12.8, 18.8) for y in (60, 67.6)], -.15, .9, .45); P.append(slab(R(-2, 124.8, 34, 131), -3.2, -.3, 'frame', w=.2)); return done('cavwarcol1', P, 64, 256)

# ---- vent wall: a tall and a short louvre plate (cavwall2)
def cavwall2():
    scale(.5, 256); P = [ground(128, 256, 4)]
    for y0, y1, a, b, ys, clip in ((.5, 93.6, 7, 88, [11.8+8*k for k in range(10)], 44), (95.4, 127.5, 99, 124.6, (106.6, 114.6), 111.6)):
        o = plate('body', R(.5, y0, 63.5, y1), -4.2, 0, 'paint', .9); hole(o, R(7, a, 57, b, .3), .8, 'dark', 0, .2); hole(o, R(10.6, ys[0]-3, 53, ys[-1]+3, .5), 3.6, 'dark', 0); P.append(bevel(o, .4))
        frame(P, 7.4, a+.5, 56.6, b-.5, 2.6, -1.4, -.1, 'paint', .25)
        P += [lean(10, y-3.1, 53.6, y+2.1, -2.9, -.35, 'frame', -3.9) for y in ys]; P += [slab(R(x-.9, clip-4.6, x+.9, clip+4.6, .3), -.3, .8, 'frame', .2, .2) for x in (4, 60)]
    return done('cavwall2', P, 128, 256)

# ---- crate: label side, vent side, lid and coffered foot, one in each quarter (a_sopbox1)
def sopbox1():
    scale(.5, 256); P = [ground(256, 256, 3)]
    for x0, inner in ((0, 0), (64, 1)):   # the two upright sides
        P += [slab(R(x0+a, b, x0+c, d), -3.2, f, 'paint', .2, .3) for a, b, c, d, f in ((.4, .4, 63.6, 2.8, .2), (.4, 61.2, 63.6, 63.6, .2))]
        for a in (1.2, 51.2): P += [fold(x0+a, x0+a+11, [(8.2, 0), (55.6, 0)], back=-3.2), slab(R(x0+a+2.2, 8.4, x0+a+8.8, 55.4), -.4, .55, 'paint', 1.0, .3), slab(R(x0+a-.6, 2.4, x0+a+11.2, 8), -3.2, .45, 'frame', .2, .3), slab(R(x0+a-.6, 55.8, x0+a+11.2, 61.4), -3.2, .45, 'frame', .2, .3)]
        o = plate('side', R(x0+12.6, 3, x0+50.8, 61), -3, -.9, 'paint')
        if not inner:
            for x in (14.6, 25.8, 37.2, 48.6): hole(o, R(x0+x-.7, 36.4, x0+x+.7, 41.8, .3), 1.6, 'dark', -.9)
            for x in (16.2, 46.8): hole(o, R(x0+x-1, 5, x0+x+1, 9, .3), 1.6, 'dark', -.9)
            hole(o, R(x0+27.2, 5.8, x0+37, 9.8, .6), 1.6, 'dark', -.9); frame(P, x0+25.6, 4.4, x0+38.6, 11.2, 1.3, -1.2, -.1, 'frame', .2)
            P += [slab(R(x0+15.8, 11.8, x0+48, 28.2, .3), -1.2, -.35, 'frame', .2, .2), slab(R(x0+17, 13, x0+46.8, 27, .2), -.6, -.15, 'paint', .1, .14), slab(R(x0+23.4, 52, x0+41.6, 58.6, .2), -1.2, -.7, 'paint', .1, .1)]
        else:
            for k, y in enumerate((16.8, 22.6, 28.4, 34, 39.6)):
                for x in ((14.8, 26, 37.4, 48.6) if k % 2 == 0 else (20.4, 31.8, 43)): hole(o, R(x0+x-.7, y-2.6, x0+x+.7, y+2.6, .3), 1.6, 'dark', -.9)
            P += [slab(R(x0+12.6, 3, x0+50.8, 12), -1.6, -.25, 'paint', .3, .25)]; P += [slab(R(x0+a, 9.4, x0+a+11, 11, .3), -.6, .15, 'frame', .12, .14) for a in (14, 38.6)]
        P.append(bevel(o, .2))
    o = plate('lid', R(.6, 64.8, 62.4, 127.2, .6), -3.2, 0, 'paint', .4); hole(o, R(10.6, 74.4, 52.8, 117, .4), .8, 'dark', 0, .4)
    for r in ((26, 66, 37.8, 68.4), (26, 121.6, 37.8, 124), (2.2, 89.4, 4.4, 101), (58.6, 89.4, 60.8, 101)): hole(o, R(*r, .3), 1.8, 'dark', 0)
    P.append(bevel(o, .35)); P += [slab(R(12.2, 76, 51.2, 115.4, .4), -1.2, -.1, 'paint', .4, .3), slab(R(16.4, 105, 24.4, 110, .2), -.3, .02, 'paint', .06, 0)]; P += rivets([(x, y) for x in (6.6, 57) for y in (69.6, 120.6)], 0, 3.2, .8, 12, 'frame'); P += rivets([(x, y) for x in (14.4, 49) for y in (78.4, 113)], -.1, .8, .35, 6)
    P += [slab(R(64.8, 64.8, 127.6, 67, 0), -3.2, .1, 'paint', .2, .3), slab(R(64.8, 124.6, 127.6, 127.4), -3.2, .1, 'paint', .2, .3), slab(R(64.8, 66.8, 67, 124.8), -3.2, .1, 'paint', .2, .3), slab(R(125.4, 66.8, 127.6, 124.8), -3.2, .1, 'paint', .2, .3)]
    P += [slab(R(94.6, 66.6, 97.4, 125), -3.2, -.2, 'paint', .3, .3), slab(R(66.6, 94, 126, 96.6), -3.2, -.1, 'paint', .3, .3)]; P += [slab(R(x, y, x+22, y+22.6), -3.2, -.7, 'paint', 1.6, .3) for x in (69.8, 100) for y in (69.6, 99.4)]
    return done('sopbox1', P, 256, 256)

# ---- four waffled slabs held by clips (lfwall22)
def lfwall22():
    scale(.5, 256); P = [ground(256, 256, 3.6)]
    P += [slab(R(-2, 61.8, 130, 66.2), -3.8, -1.6, 'frame', .2, .2)]; P += [slab(R(61.8, a, 66.2, b), -3.8, -1.6, 'frame', .2, .2) for a, b in ((-2, 61.4), (66.6, 130))]
    P += [slab(R(-2, a, 130, b), -3.8, -1.2, 'frame', .2, .2) for a, b in ((-2, 1.6), (126.4, 130))]+[slab(R(a, 2, b, 126), -3.8, -1.2, 'frame', .2, .2) for a, b in ((-2, 1.6), (126.4, 130))]
    P += [slab(R(a, 62.6, b, 65.4, .3), -1.8, -.8, 'frame', .2, .2) for a, b in ((22.4, 41.4), (86.4, 105.4))]+[slab(R(62.6, a, 65.4, b, .3), -1.8, -.8, 'frame', .2, .2) for a, b in ((22.4, 41.4), (86.4, 105.4))]; P += rivets(((64, 64),), -1.6, 1.8, .7, 10)
    for x0 in (0, 64):
        for y0 in (0, 64):
            P.append(slab(R(x0+3.4, y0+3.4, x0+60.6, y0+60.6, .6), -3.8, -.5, 'paint', .4, .4))
            P += [slab(R(x0+11.6+8.5*i, y0+11.6+8.5*j, x0+18+8.5*i, y0+18+8.5*j), -.7, .15, 'paint', .35, 0) for i in range(5) for j in range(5)]
            for a in (17.6, 46.4):
                P += [slab(R(x0+a-2.7, y0+y1, x0+a+2.7, y0+y2, 1), -2.4, .8, 'frame', .5, .35) for y1, y2 in ((.4, 8.6), (55.4, 63.6))]; P += [slab(R(x0+x1, y0+a-2.7, x0+x2, y0+a+2.7, 1), -2.4, .8, 'frame', .5, .35) for x1, x2 in ((.4, 9.2), (54.8, 63.6))]
    return done('lfwall22', P, 256, 256)

# ---- the tram's door: stepped plates, a hatch, a deep shaft and two rails (tramwaydoor)
def tramwaydoor():
    scale(.25, 512); P = [ground(256, 512, 5.4)]
    # the body lies at -2 so that the plates can stand out; the shaft is what it leaves open
    P += [pl(q, -2, 3.2, 'frame', .5, .3) for q in ([(13, -2), (45, -2), (45, 130), (43.2, 130), (43.2, 50), (41, 54.6), (28, 54.6), (24.6, 58), (24.6, 76), (32, 76), (37.4, 76.4), (37.4, 130), (-2, 130), (-2, 32)], )]
    P.append(pl([(-2, -2), (11, -2), (-2, 27)], -.6, 4.4, 'paint', .4, .4)); P.append(slab(R(45.6, -2, 66, 130), -5.2, -1.6, 'frame', .3, .4))
    P.append(pl([(27.4, -2), (43.6, -2), (43.6, 49.6), (39.6, 54), (31.6, 54), (27.4, 49.6)], -1.0, 1.6, 'frame', .7, .7))
    gap = [(17.6, 10.2), (23.4, 10.2), (23.4, 55.2), (4.4, 55.2), (3.6, 54.4), (3.6, 33.4)], box(3.8, 56.2, 21.4, 79.4, 1), [(4.2, 80), (21.4, 80), (25.8, 84.4), (31.2, 84.4), (31.2, 113.4), (4.2, 113.4)]
    P += [pl(q, -1.85, .6, 'rubber', 0) for q in gap]; P.append(pl([(29, 43.4), (42, 43.4), (42, 49.2), (39, 52.6), (32.2, 52.6), (29, 49.2)], -.6, 3.6, 'paint', .15)); P += [beam((x0, 50), (x1, 55), 1.4, -2.2, -.7, 'frame', w2=.3) for x0, x1 in ((24.4, 28.2),)]
    P.append(pl([(18, 11), (22.6, 11), (22.6, 54.6), (5, 54.6), (4.4, 54), (4.4, 34)], .5, 2.4, 'paint', .8, .9)); P.append(pl(box(4.6, 57, 20.6, 78.6, .8), .5, 2.4, 'paint', .8, .9)); P.append(pl([(5, 80.8), (21, 80.8), (25.4, 85.2), (30.4, 85.2), (30.4, 112.6), (5, 112.6)], .5, 2.4, 'paint', .8, .9))
    P += [slab(R(5.4, y0, 13.8, y1, 1.6), -.2, 1.9, 'paint', .8, .5) for y0, y1 in ((39.4, 49.6), (84.8, 94.8), (102.6, 112))]; P += [slab(R(14.2, y0, 20.6, y1, .2), -.2, .95, 'rubber', .2, .2) for y0, y1 in ((42, 46.2), (87.2, 91.6), (104.8, 109.2))]
    P += [slab(R(9.2, y-.7, 11.8, y+.7, .3), 1.7, 2.1, 'dark', .15, 0) for y in (42.2, 47, 87.2, 92.4, 105, 109.8)]; P.append(beam((19.6, 103.6), (27, 97), 1.4, 0, 1.4, 'paint', w2=.3))
    o = plate('hatch', R(30.2, 11, 41.2, 41, 1.2), -2.4, .7, 'paint', .8); hole(o, R(32.2, 16, 39.2, 27, 2.4), 1.6, 'dark', .7, .4); hole(o, R(32.2, 30.4, 39.2, 37.6, 1), 1.6, 'dark', .7, .4); P.append(bevel(o, .5)); P += [slab(R(33.2, 17, 38.2, 26.2, 1.8), -1.6, -.4, 'frame', .4, .3), slab(R(33.4, 31.4, 38, 36.6, .6), -1.6, 0, 'frame', .4, .3), slab(R(30.8, 27.8, 40.6, 29.4), .1, 1.2, 'frame', .2, .25)]
    P.append(slab(R(34.6, 47.4, 37, 52.4, 1), -1.4, .1, 'paint', .5, .3)); P += [slab(R(x0, 3.2, x1, 6.6, .8), -2.2, -.3, 'paint', .5, .3) for x0, x1 in ((21, 26), (29, 33.6), (39, 44.4))]
    for x in (49.8, 58.6): P += [slab(R(x-1.4, y0, x+1.4, y1, .3), -2, .6, 'paint', .6, .4) for y0, y1 in ((8.2, 60), (70, 121.6))]
    o = slab(R(47, 61, 62.8, 69, 1), -2, 1.9, 'paint', .8, .5); P.append(o); P += rivets([(x, y) for x in (49, 51.6, 57.6, 60.2) for y in (63.6, 66.6)], 1.9, 1.3, .7); P += [slab(R(x-1.8, y, x+1.8, y+2.4, .3), -1.8, 1.2, 'frame', .3, .25) for x in (49.8, 58.6) for y in (58.2, 69.4)]
    P += rivets([(54.2, y) for y in (12, 26, 39.6, 53, 75, 88.6, 102.4, 116)], -1.6, 1.7, .7); P += rivets([(x, y) for x, y in ((8, 59.6), (17.6, 59.6), (8, 76.4), (17.6, 76.4), (16.6, 37), (17.6, 48), (28.6, 90), (28.6, 108), (16.6, 97.8))], .5, 1.2, .6)
    P += [slab(R(20.8, y, 23, y+4), -2.2, .4, 'frame', .3, .25) for y in (58.6, 73)]; P.append(slab(R(27.6, 120, 32, 123.6, 1), -2.2, -.7, 'paint', .4, .3)); P.append(beam((24.6, 79.6), (33.4, 83.6), 4, -2.4, -.9, 'frame', w2=.4))
    # pipes at the bottom of the shaft
    P += [cyl('pipe', (-5.0, p2(x, 0)[0], -4), Z, r, 520, 10, m) for x, r, m in ((39.8, 2.7, 'paint'), (42.4, 1.7, 'steel'))]; return done('tramwaydoor', P, 256, 512)

# ---- plate beside a sunken strip of clips, over a ribbed sill (skpanel17a)
def skpanel17a():
    scale(.5, 256); P = [ground(256, 256, 3.6)]
    P += [slab(R(-2, -2, 1.4, 130), -3.8, 0, 'frame', w=.3), slab(R(8, -2, 9.6, 130), -3.8, .2, 'frame', w=.3)]; P += [slab(R(2, 6.6+12.6*k, 7.4, 12+12.6*k, .3), -3.8, -1.1, 'frame', .5, .3) for k in range(8)]; P.append(slab(R(2, 105, 7.4, 120, .3), -3.8, -.6, 'steel', .5, .3))
    a = plate('left', R(10.4, 3.4, 21, 76), -3.8, -.4, 'paint', .2); b = plate('mid', poly((21.8, 3.4), (84, 3.4), (84, 47), (81.4, 70), (21.8, 70)), -3.8, 0, 'paint', .4); c = plate('right', poly((85, 3.4), (130, 3.4), (130, 70), (82.4, 70), (85, 47)), -3.8, -.5, 'paint', .4)
    hole(c, R(108, 4.8, 126.6, 9, .3), 1.5, 'dark', -.5, .2); d = plate('low', R(10.4, 77.2, 130, 105.6), -3.8, -.2, 'paint', .4); hole(d, R(108, 101.2, 126.6, 105, .3), 1.5, 'dark', -.2, .2); hole(d, R(79.4, 94, 86, 98.4), 1.2, 'dark', -.2)
    P += [bevel(q, .35) for q in (a, b, c, d)]; P += [slab(R(79.4+1.9*k, 94.2, 80.5+1.9*k, 98.2), -1.2, -.2, 'frame', .1, 0) for k in range(4)]; P.append(lean(21.8, 70.6, 130, 76.8, -.4, -1.4, 'paint', -3.8)); P.append(slab(R(-2, -2, 130, 2.6), -3.8, .3, 'frame', w=.3))
    for x in (25.4, 79.8):
        for y in (50.6, 66): P.append(slab(R(x-2.2, y-2.2, x+2.2, y+2.2, .2), -.2, .35, 'steel', .1, .12)); P += [slab(R(x+u-.7, y+v-.7, x+u+.7, y+v+.7), .2, .8, 'dark', .1, 0) for u in (-1, 1) for v in (-1, 1)]
    P += [round_beam(10.4, 130, y, 2.4, .5, 'frame', -3.8, 6) for y in (107.8, 111, 114.2, 117.2)]; P.append(fold(10.4, 130, [(119, -.6), (121, .2), (126.6, .2), (130, -.4)], 'paint', -3.8)); return done('skpanel17a', P, 256, 256)

# ---- column with a louvred foot (stecolumn2), and Mars City's with grilles, plates and a striped band
def column(name, label):
    scale(.5, 256); P = [ground(64, 256, 3)]; q = [(.5, -2), (31.5, -2), (31.5, 28), (27.6, 28), (27.6, 35), (31.5, 35), (31.5, 92.4), (27.6, 92.4), (27.6, 98.4), (4.4, 98.4), (4.4, 92.4), (.5, 92.4), (.5, 35), (4.4, 35), (4.4, 28), (.5, 28)]
    o = plate('body', poly(*q), -3.2, 0, 'paint', .4)
    if label:
        hole(o, R(-1, 48.8, 33, 79), 1.3, 'paint', 0, .2)
        for y0 in (41.6, 80.8): hole(o, R(8, y0, 24, y0+6.2, .3), 1.4, 'dark', 0, .1)
        P += [slab(R(8.4, y0+.4+1.55*k, 23.6, y0+1.15+1.55*k), -1.8, -.35, 'frame', .1, 0) for y0 in (41.6, 80.8) for k in range(4)]+[slab(R(x, y0+.2, x+.8, y0+6), -1.8, -.25, 'frame', .1, 0) for y0 in (41.6, 80.8) for x in (11.6, 15.6, 19.6)]
        P += [slab(R(8, 36, 24, 40.4, .3), -.2, .5, 'frame', .15, .16), slab(R(8, 94, 24, 98.2, .3), -.2, .5, 'frame', .15, .16), slab(R(3, 73.8, 29.6, 78.4, .4), -1.5, -.7, 'paint', .15, .16)]; P += rivets([(x, y) for x in (9.2, 22.8) for y in (95, 97.2)], .5, .7, .3, 6, 'dark')
    P.append(bevel(o, .35)); P += [slab(R(x0, y0, x1, y1), -3.2, -.6, 'frame', .3, .25) for x0, x1 in ((-1, 4), (28, 33)) for y0, y1 in ((28.6, 34.4), (93, 98))]; P += rivets([(x, y) for x in (4, 28) for y in (24, 40, 88)], 0, 1.7, .6, 10)
    P += [slab(R(x0, 99.4, x1, 130), -3.2, -.4, 'frame' if label else 'paint', .3, .3) for x0, x1 in ((.5, 4.2), (27.8, 31.5))]; P += [slab(R(x0, 109, x1, 118.4, .4), -1.4, .9, 'frame', .4, .3) for x0, x1 in ((1.8, 6.4), (25.6, 30.2))]
    o = plate('vent', R(5, 99.6, 27, 126.6, 1.4), -2.4, .1, 'frame', .5); hole(o, R(9.6, 102.6, 22.4, 123.4, .4), 2.2, 'dark', .1, .2); P.append(bevel(o, .3)); P += [lean(9.4, 102.7+2.6*k, 22.6, 104.5+2.6*k, -1.3, .3, 'frame', -2.3) for k in range(8)]; return done(name, P, 64, 256)
def stecolumn2(): return column('stecolumn2', False)
def stecolumn2m(): return column('stecolumn2m', True)

# ---- riveted plate beside a pale edge (mcityc18c)
def mcityc18c():
    scale(.5, 128); P = [ground(64, 128, 2.2)]; o = plate('plate', R(.3, -1, 25.6, 65), -2.4, 0, 'paint', 0); 
    for y in (-.5, 30.8, 63.4): hole(o, R(23.9, y-3.4, 24.9, y+3.4, .2), 1.2, 'dark', 0)
    P += [bevel(o, .3), slab(R(28.2, -1, 32.6, 65), -2.4, .5, 'frame', .3, .35), slab(R(26, -1, 28, 65), -2.4, -1.4, 'dark', w=0)]; P += rivets([(1.6, 2.6+7.68*k) for k in range(8)], 0, .9, .4, 6)
    P += [slab(R(8.4, 28.6, 20.6, 30.4, .2), -.2, .2, 'frame', .08, .08), slab(R(8.4, 60, 20.6, 61.8, .2), -.2, .2, 'frame', .08, .08)]; return done('mcityc18c', P, 64, 128)

# ---- plain rolled beam with drilled bolts (a_bluetex3k2)
def bluetex():
    scale(1, 64); P = [ground(128, 64, 3)]; P.append(fold(-2, 130, [(6.6, -2.2), (8.2, -.7), (54.6, -.7), (56.4, -2.2)], 'paint', -3.2)); P += [fold(-2, 130, q, 'paint', -3.2) for q in ([(-2, .4), (3.4, .4), (5, -.6), (5.6, -3)], [(57.4, -3), (58.2, -.6), (59.8, .4), (66, .4)])]
    for x in (12, 53.5, 96): P += [cyl('washer', (-.72, *p2(x, 13)), X, 2.6, .35, 12, 'frame', 2.4), cyl('nut', (-.4, *p2(x, 13)), X, 1.6, .95, 6, 'steel', 1.4)]
    P += rivets([(x, 50) for x in (12, 53.5, 96)], -.7, 1.4, .6); return done('bluetex', P, 128, 64)
