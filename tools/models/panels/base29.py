# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Pipes, the alien room and other pieces that are mostly curved in the levels, so the engine bends them ("bend"). They follow the
70/20/10 rule. The pipes are drawn like base25.py and half as wide, the others like base27.py: F turns the pixels of the reference sheet
into drawing units, x to the right and y down."""
import math
import base27
from base import *
from base6 import rivets
from base23 import bumps
from base25 import belt, pipe
from base27 import setup, r_, f_, flip, round_, studs
from walls import scale, tube

# ---- old outdoor pipe, a broad collar with three steps (outerpipe)
def pipeouter():
    scale(2, 128); P = pipe(32)+[belt([(1.3, -8), (1.3, 6), (.9, 7.6), (.9, 21), (.35, 23)], w=32, edge=.18), belt([(.35, 196), (.9, 198.5), (.9, 210), (1.25, 211.5), (1.25, 226), (.7, 227.5), (.7, 231), (1.3, 233), (1.3, 264)], w=32, edge=.18)]
    return done('pipeouter', P+[cyl('rivet', (z-.02, *p2(x, y)), X, .62, .26, 7, 'steel', .42) for x in (8, 24, 40, 56) for y, z in ((14.5, .9), (204, .9))], 32, 128)

# ---- painted pipe with a plain sleeve (mcitypipe1, mcitypipe2)
def pipesleeve():
    scale(2, 128); P = pipe(32)+[belt([(1.1, -8), (1.1, .8), (.3, 2.6)], w=32, edge=.2), belt([(.3, 217.5), (1.1, 220), (1.1, 251), (1.45, 252.4), (1.45, 264)], w=32, edge=.2)]
    return done('pipesleeve', P+[cyl('rivet', (1.08, *p2(x, 236)), X, .7, .28, 8, 'steel', .5) for x in (16, 48)], 32, 128)

# ---- water pipe with a striped collar and a studded grip (bpipe)
def pipegrip():
    scale(2, 128); P = pipe(32)+[belt([(1.0, -8), (1.0, 4), (1.4, 5.5), (1.4, 20.5), (.85, 22), (.85, 40), (.3, 42.5)], 'paint', w=32, edge=.18), belt([(.3, 232.5), (1.0, 235), (1.0, 264)], w=32, edge=.18)]
    P += [slab(R(x-3, 27, x+3, 36, 1), .4, 1.25, 'steel', .14, .1) for x in (16, 48)]
    return done('pipegrip', P+[bumps('grip', [((3+k*6.4+(3.2 if j % 2 else 0))/2, 128-(240+j*5)/2, 0) for j in range(3) for k in range(10)], .85, .85, .98, .42, 'frame')], 32, 128)

# ---- pipe in a woven sleeve: every strand is a rib of its own (tecpipebraid2, 3, 4)
def pipebraid():
    scale(2, 128); P = pipe(32); top = belt([(1.0, -8), (1.0, 8.6), (1.7, 11), (1.7, 22), (1.15, 23.5), (1.15, 36), (.8, 38), (.8, 42), (.35, 43.5)], w=32, edge=.16)
    for x in (16, 48): cut(top, plate('h', R(x-3, 19, x+3, 26.5), .8, 3, 'dark'))
    P += [top, belt([(.35, 246), (.8, 248), (1.0, 250), (1.0, 264)], w=32, edge=.16)]
    P.append(bumps('teeth', [((2+k*4)/2, 128-(y)/2, 1.25) for k in range(16) for y in (2.4, 6.6)], .8, .42, .98, .4, 'frame'))
    P.append(bumps('weave', [((k*8+(4 if j % 2 else 0))/2, 128-(46.5+j*5.27)/2, 2.05) for j in range(38) for k in range(9)], 2.5, .78, -.02, .42, 'paint'))
    return done('pipebraid', P, 32, 128)

# ---- rusty lattice with pipes behind it (girders2pipesb)
def pipelattice():
    setup(4, 256, 512/473); b = body(128, 256); P = []
    for x0, x1 in ((22, 212), (259, 449)):
        for y0, y1, d in ((146, 211, 1.5), (254, 321, 1.5), (366, 842, 3.6)): cut(b, plate('h', r_(x0, y0, x1, y1, 2), -d, 1, 'paint', -.35))
    P += [bevel(b, .35, 1, 40)]
    H = lambda y, r, x0, x1, x, m='accent': hp(y*base27.F, r*base27.F, x0*base27.F, x1*base27.F, x, m, 16)
    for x0, x1 in ((14, 220), (251, 457)): P += [H(384, 14, x0, x1, -2.0), H(654, 14, x0, x1, -2.2), H(680, 9, x0, x1, -2.4), H(815, 19, x0, x1, -3.0)]
    P += [H(747, 21, 14, 220, -3.2, 'steel'), H(747, 21, 251, 457, -3.2, 'steel'), H(746, 28.5, 14, 122, -3.6), H(746, 28.5, 351, 457, -3.6), H(746, 31, 120, 130, -3.6, 'frame'), H(746, 31, 343, 353, -3.6, 'frame')]
    P += [H(680, 11.5, 30, 54, -2.4, 'frame'), H(680, 11.5, 408, 432, -2.4, 'frame'), H(384, 16.5, 150, 162, -2.0, 'frame'), H(654, 16.5, 300, 312, -2.2, 'frame')]
    P += [slab(r_(-20, y0, 500, y1), -1, .45, 'paint', .3, .3) for y0, y1 in ((-20, 6), (332, 350), (852, 868))]
    return done('pipelattice', P+rivets([(x*base27.F, y*base27.F) for x in (11, 236, 462) for y in (32, 178, 288, 470, 600, 746, 900)], -.02, .85, .3, 8, 'paint'), 128, 256)

# ---- machine cover with a lid and two blinds (encyl10)
def twinblind():
    setup(8, 64, 1024/896); W = 896; P = [ground(128, 64, 1.7), slab(r_(-20, 108, 920, 392), -3, -.5, 'frame', .2, .2)]; b = P[1]
    for x0, x1 in ((66, 364), (534, 832)): cut(b, plate('h', r_(x0, 174, x1, 364, 3), -2.8, 1, 'dark', -.3))
    for x0, x1 in ((48, 382), (516, 850)):
        rim = plate('rim', r_(x0, 158, x1, 384, 10), -2, .1, 'frame', .25); cut(rim, plate('h', r_(x0+19, 175, x1-19, 364, 2), -5, 1, 'frame', -.2)); P.append(bevel(rim, .25, 1, 40))
        P += [plate('slat', r_(x0+16, y, x1-16, y+31), -2.6, -1.0, 'frame', .9) for y in (174, 212, 250, 288, 326)]
    lid = f_((-20, -20), (920, -20), (920, 108), (690, 108), (678, 98), (232, 98), (220, 108), (-20, 108)); P.append(slab(lid, -2, .5, 'paint', .4, .3)); P += [slab(r_(106, -20, 794, 62, 6), .3, 1.1, 'paint', .35, .25), slab(r_(406, 72, 492, 80), .3, .75, 'frame', .1, .1)]
    P += [slab(r_(-20, 388, 398, 470), -2, 0, 'paint', .3, .25), slab(r_(502, 388, 920, 470), -2, 0, 'paint', .3, .25)]
    P += [slab(r_(404, 118, 496, 396), -2, .1, 'frame', .25, .2), slab(r_(418, 124, 484, 160, 6), 0, .75, 'frame', .2, .2), slab(r_(436, 132, 466, 146), .6, 1.05, 'steel', .1, .1), slab(r_(408, 182, 492, 200), 0, .7, 'frame', .14, .16), slab(r_(418, 212, 482, 378, 4), 0, .55, 'frame', .3, .25), slab(r_(404, 402, 496, 470), -2, -.15, 'frame', .2, .2)]
    for x in (28, 846): P.append(slab(r_(x, 30, x+23, 138, 3), -.5, 1.6, 'steel', .2, .2))
    P += [slab(r_(x, 416, x+23, 470, 3), -.5, .8, 'steel', .15, .2) for x in (28, 846)]
    return done('twinblind', P+studs([(140, 40), (760, 40), (448, 40)], .75, .25, 1.07)+studs([(x, y) for x in (24, 874) for y in (170, 372)], .6, .2, -.53), 128, 64)

# ---- the alien room's wall: sheets that overlap, posts and a foot rail with five guides (xiantex3)
def sheetbay():
    setup(4, 256, 1024/960); W = 960; P = [ground(256, 256, 3.4), plate('low', r_(46, 340, 914, 905), BACK, -2.2, 'paint'), slab(r_(44, -20, 916, 356), -4, -1.35, 'paint', 0, .3)]
    P += [slab(r_(x-7, 366, x+7, 890), -2.4, -1.75, 'frame', .3, .16) for x in (166, 480, 794)]+[slab(r_(x-6, -20, x+6, 346), -1.6, -.95, 'frame', .3, .16) for x in (184, 352, 520, 690, 846)]
    for m in (0, 1):
        g = (lambda q: flip(q, W)) if m else (lambda q: q); u = lambda x: W-x if m else x; v = lambda x0, x1: (W-x1, W-x0) if m else (x0, x1)
        a, b = v(-20, 40); P.append(slab(r_(a, -20, b, 800), -4, -.6, 'frame', .35, .3))
        P += [cyl('rail', (-.6, u(x)*base27.F/4, 256-800*base27.F/4), Z, 1.5, 230, 12, 'steel') for x in (12, 28)]
        P.append(slab(f_(*g([(-20, 780), (36, 780), (54, 800), (54, 862), (70, 905), (70, 980), (-20, 980)])), -4, .5, 'frame', .5, .4)); a, b = v(4, 38); P += [slab(r_(a, y, b, y+8), .3, 1.2, 'steel', .2, .2) for y in (786, 800)]+[round_('knob', u(22), y, 3.0, .4, 1.0, 16) for y in (824, 846)]
    P += [slab(r_(-20, 905, 980, 980), -4, .2, 'frame', .4, .35), slab(r_(222, 912, 738, 936, 3), 0, .9, 'steel', .4, .3), slab(r_(78, 914, 206, 944, 4), 0, .6, 'paint', .4, .3), slab(r_(754, 914, 882, 944, 4), 0, .6, 'paint', .4, .3)]
    P += [round_('hub', 480, 930, 9.4, -.5, 2.9, 24, 'frame', .8)]+[slab(r_(458, 918, 502, 942, 11), 2, 2.75, 'accent', .3, .2)]
    for x, y0, r in ((96, 748, 13), (864, 748, 13), (280, 826, 8), (680, 826, 8), (480, 804, 10)):   # a guide pin on a stepped foot
        P += [cyl('pin', (-.6, x*base27.F/4, 256-896*base27.F/4), Z, r*base27.F/4, (896-y0)*base27.F/4, 14, 'steel'), slab(r_(x-r*2.6, 884, x+r*2.6, 908), -3, .9, 'frame', .5, .3), slab(r_(x-r*1.7, 868, x+r*1.7, 886), -3, .8, 'frame', .4, .3), slab(r_(x-r*1.25, 846, x+r*1.25, 854), -3, 1.0+r*.2, 'frame', .3, .2)]
        P.append(cyl('tip', (-.6, x*base27.F/4, 256-(y0+.1)*base27.F/4), Z, r*base27.F/4, r*base27.F/4*.7, 14, 'steel', r*base27.F/4*.45))
    return done('sheetbay', P+studs([(x, y) for x in (76, 268, 436, 604, 768) for y in (40, 334)], .95, .3, -1.38), 256, 256)

# ---- the alien room's plain plate with grips on its sides (xiantex2)
def gripplate():
    setup(8, 128, 1024/495); W = 495; P = [ground(128, 128, 2.2), slab(f_((6, -20), (489, -20), (489, 38), (455, 50), (455, 182), (489, 194), (489, 515), (6, 515), (6, 194), (40, 182), (40, 50), (6, 38)), -4, 0, 'paint', .4, .35)]
    for m in (0, 1):
        v = lambda x0, x1: (W-x1, W-x0) if m else (x0, x1)
        a, b = v(-20, 24); P.append(slab(r_(a, 56, b, 176, 4), -3, -.7, 'frame', .3, .3))
        for y in (216, 418): a, b = v(12, 31); P.append(slab(r_(a, y, b, y+56, 3), -.5, .75, 'frame', .25, .2)); a, b = v(15, 25); P.append(slab(r_(a, y+52, b, y+69, 2), -.5, .45, 'steel', .15, .15))
    return done('gripplate', P+studs([(x, y) for x in (62, 433) for y in (24, 208, 398, 480)], .7, .22, -.03), 128, 128)

# ---- the alien room's floor and ceiling: four valves over a lattice, a round pipe frame (xiantex1); three times as wide as high
def valvebay():
    setup(4, 128, 1.0); K = 1024/960; g = lambda x, y: (x*K*1.5, y*K/2); Q = lambda x0, y0, x1, y1, c=0: r_(*g(x0, y0), *g(x1, y1), c); f2 = lambda *p: f_(*[g(*q) for q in p]); W = 960
    P = [ground(384, 128, 2.6, 'frame'), slab(Q(-20, -20, 980, 34), -4, .3, 'frame', .4, .3), slab(Q(-20, 930, 980, 980), -4, .3, 'frame', .4, .3)]
    for x0, x1 in ((106, 466), (494, 850)):
        for y0, y1 in ((52, 216), (264, 458), (508, 690), (742, 842)): P.append(slab(Q(x0, y0, x1, y1, 3), -4, -1.2, 'paint', .8, .35))
    P += [slab(Q(118, 858, 842, 900), -4, -.4, 'paint', .4, .3)]
    for m in (0, 1):
        s = (lambda x: W-x) if m else (lambda x: x); v = lambda x0, x1: (W-x1, W-x0) if m else (x0, x1)
        P.append(tube([g(s(150), 160), g(s(88), 160), g(s(88), 800), g(s(150), 800)], 11, -.6, 'steel', 14, 26, 5)); P.append(tube([g(s(106), 34), g(s(24), 60), g(s(24), 880), g(s(106), 926)], 10, -.4, 'frame', 12, 34, 5))
        a, b = v(-20, 44); P.append(slab(Q(a, -20, b, 980), -4, -1.6, 'frame', .3, .3))
        for y in (266, 656): a, b = v(56, 80); P.append(slab(Q(a, y-14, b, y+44, 3), -2, 1.5, 'frame', .3, .3)); a, b = v(62, 77); P.append(slab(Q(a, y, b, y+30), 1.2, 1.9, 'accent', .15, .12))
        for y in (440, 560): a, b = v(12, 36); P.append(slab(Q(a, y-10, b, y+10), -1, 2.6, 'steel', .2, .2))
    for x in (214, 391, 569, 747):   # the valve: stem, round body with a lit window, two screws, tapered foot
        P += [slab(f2((x-5.9, 304), (x+5.9, 304), (x+9.2, 420), (x-9.2, 420)), -3, .9, 'frame', .6, .3), slab(Q(x-7.9, 346, x+7.9, 372), -2, 1.5, 'steel', .3, .2), slab(f2((x-9.9, 540), (x+9.9, 540), (x+5.3, 672), (x-5.3, 672)), -3, .9, 'frame', .6, .3), slab(Q(x-7.3, 612, x+7.3, 632), -2, 1.5, 'steel', .3, .2)]
        ell = lambda a, b, n=20: [(x+a*math.cos(2*math.pi*k/n), 482+b*math.sin(2*math.pi*k/n)) for k in range(n)]
        d = plate('dome', f2(*ell(29, 78)), -3, 2.2, 'frame', 3.0); cut(d, plate('h', f2(*ell(17, 36)), 1.5, 4, 'dark', -.2)); P += [d, slab(Q(x-12.5, 470, x+12.5, 494, 2), 1, 1.95, 'lamp', .2, .12), slab(Q(x-1.3, 452, x+1.3, 512), 1.2, 2.3, 'steel', .08, .08)]
        P += [cyl('screw', (-.8, g(x+e, 574)[0]/4, 128-g(x+e, 574)[1]/4), X, 2.1, 1.9, 14, 'steel', 1.7) for e in (-19, 19)]
    return done('valvebay', P, 384, 128)

# ---- grey half column, one with a small socket near its foot (mcityc18a, mcityc18d)
def slimpost():
    setup(8, 128, 128/118); b = plate('b', r_(3, -20, 115, 964), BACK, 0, 'paint', .5); P = [ground(16, 128, 1.6)]; cut(b, plate('h', r_(19, 888, 97, 930, 2), -1.0, 1, 'dark', -.2)); [cut(b, cyl('h', (-.8, *p2(x*base27.F, 872*base27.F)), X, .28, 2, 8, 'dark')) for x in (26, 92)]; P.append(bevel(b, .4, 2, 40))
    return done('slimpost', P, 16, 128)

# ---- computer wall: a machine set between two long lamps' slots, a lit bar in its foot (cpuwall2)
def corewall():
    setup(8, 128, 1024/650); W = 650; P = [ground(128, 128, 3.0)]
    for m in (0, 1):
        g = (lambda q: flip(q, W)) if m else (lambda q: q); S_ = lambda q, x0, x1, mat='paint', t=.3, w=.3: slab(f_(*g(q)), x0, x1, mat, t, w)
        P += [S_([(-20, -20), (30, -20), (50, 10), (50, 430), (70, 440), (74, 540), (104, 566), (104, 690), (-20, 690)], -4, -.4), S_([(-20, 440), (34, 440), (40, 580), (74, 612), (74, 690), (-20, 690)], -1, .5, 'frame')]
        wing = plate('wing', f_(*g([(104, 150), (116, 126), (142, 126), (164, 170), (164, 60), (222, 60), (222, 500), (170, 534), (150, 548), (112, 540), (106, 480), (94, 466), (94, 220), (104, 200)])), -4, -.6, 'paint', .5)
        cut(wing, plate('h', f_(*g([(146, 246), (156, 232), (170, 232), (180, 246), (180, 446), (170, 466), (156, 466), (146, 446)])), -2.4, 1, 'dark', -.25)); P.append(bevel(wing, .4, 1, 40))
        rim = plate('rim', f_(*g([(140, 238), (154, 218), (172, 218), (186, 238), (186, 454), (172, 476), (154, 476), (140, 454)])), -1.5, .35, 'steel', .25); cut(rim, plate('h', f_(*g([(154, 246), (160, 236), (166, 236), (172, 246), (172, 448), (166, 460), (160, 460), (154, 448)])), -4, 1, 'steel', -.15)); P.append(bevel(rim, .25, 1, 40))
        P += [S_([(154, y), (172, y), (172, y+18), (154, y+18)], -.8, .7, 'frame', .2, .2) for y in (194, 482)]
        for k in range(4): P.append(S_([(180, 68+k*26), (190, 68+k*26), (218, 94+k*26), (218, 106+k*26)], -.7, -.45, 'accent', .05, .05))
        P.append(S_([(222, 32), (276, 32), (276, 232), (300, 270), (300, 520), (222, 500)], -4, .5, 'paint', .5, .4)); P.append(S_([(232, 32), (246, 32), (246, 250), (272, 290), (272, 470), (258, 470), (232, 300)], 0, 1.3, 'frame', .3, .3))
    P += [vp(325*base27.F, 35*base27.F, 18*base27.F, 128*base27.F, -.6, 'frame', 20), vp(325*base27.F, 24*base27.F, 100*base27.F, 180*base27.F, -1.8, 'dark', 14)]
    P += [slab(f_((285, 262), (300, 178), (350, 178), (365, 262), (374, 330), (366, 440), (340, 458), (310, 458), (284, 440), (276, 330)), -4, 1.3, 'paint', 1.0, .5)]
    v = plate('visor', f_((276, 296), (292, 190), (304, 178), (346, 178), (358, 190), (374, 296), (362, 296), (350, 240), (300, 240), (288, 296)), 0, 2.3, 'steel', .35); P += [bevel(v, .3, 1, 40), slab(f_((300, 250), (350, 250), (360, 326), (290, 326)), 1, 1.6, 'dark', .3, .2)]
    P += [slab(f_((282, 340), (368, 340), (366, 392), (350, 402), (300, 402), (284, 392)), 1, 2.1, 'frame', .5, .35), slab(f_((288, 412), (362, 412), (354, 448), (296, 448)), 1, 1.8, 'frame', .4, .3)]
    P.append(slab(f_((222, 484), (276, 516), (325, 524), (374, 516), (428, 484), (478, 540), (452, 566), (198, 566), (172, 540)), -4, .1, 'paint', .5, .4))
    foot = plate('foot', f_((60, 574), (200, 574), (218, 548), (432, 548), (450, 574), (590, 574), (590, 600), (446, 604), (430, 622), (220, 622), (204, 604), (60, 600)), -4, .9, 'paint', .4); cut(foot, plate('h', r_(230, 557, 420, 593, 17), -.6, 2, 'dark', -.2)); P += [bevel(foot, .35, 1, 40), slab(r_(238, 564, 412, 586, 10), -1, .5, 'lamp', .3, .2)]
    return done('corewall', P+[slab(r_(60, 612, 590, 690), -4, -.2, 'frame', .3, .3)]+studs([(x, y) for x in (22, 628) for y in (60, 240, 410)], .7, .22, -.43), 128, 128)
