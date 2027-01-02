# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The last floors, grates and trims, and a pipe with rings, after the 70/20/10 rule. Drawn like base27.py: F turns the pixels of the
reference sheet into drawing units, x to the right and y down. Nothing on a floor stands higher than a quarter of a unit."""
import math
import base27, walls
from base import *
from base6 import rivets
from base23 import bumps
from base25 import belt, pipe
from base27 import setup, r_, f_, round_, studs
from base31 import cap_
from walls import scale

def u(px): return px*base27.F/walls.S
def bar(a, b, w, x0, x1, mat='frame', w2=.08):
    F = base27.F; return beam((a[0]*F, a[1]*F), (b[0]*F, b[1]*F), w*F, x0, x1, mat, w2)

# ---- plate with a welded mesh in a frame (cavtrfloor2dust, cavtrfloor1dust)
def meshplate():
    setup(8, 64, 512/640); b = body(64, 64); cut(b, plate('h', r_(36, 36, 612, 602, 4), -1.0, 1, 'paint', -.15)); P = [bevel(b, .3, 1, 40), slab(r_(46, 46, 602, 592, 3), -3, -.18, 'paint', .12, .14)]
    x0, y0, x1, y1 = 52, 52, 596, 586; step = 45
    for k in range(-14, 28):
        for s in (1, -1):   # each wire is cut to the square
            c = k*step+10; pts = []
            for x, y in ((x0, None), (x1, None), (None, y0), (None, y1)):
                if x is None: x = 319+s*(y-319-c)
                else: y = 319+c+s*(x-319)
                if x0-.1 <= x <= x1+.1 and y0-.1 <= y <= y1+.1 and all(abs(x-q[0])+abs(y-q[1]) > 2 for q in pts): pts.append((x, y))
            if len(pts) == 2 and math.dist(*pts) > 24: P.append(bar(pts[0], pts[1], 8, -.3, .06 if s > 0 else .0, 'paint', 0))
    P += [slab(r_(x-14, y-9, x+14, y+9, 2), -2, .02, 'frame', .1, .1) for x in (216, 416) for y in (30, 608)]+[slab(r_(x-9, y-14, x+9, y+14, 2), -2, .02, 'frame', .1, .1) for x in (30, 618) for y in (216, 420)]
    return done('meshplate', P+studs([(x, y) for x in (14, 626) for y in (14, 626)], .7, .18, -.03), 64, 64)

# ---- door frame with a long bead and slanting ribs (doortrim)
def ribframe():
    setup(32, 32, 1024/640); P = [ground(16, 32, .6, 'frame'), slab(r_(-20, -20, 40, 660), -2, -.35, 'frame', .1, .1), slab(r_(66, -20, 258, 660), -3, 0, 'paint', .16, .14)]
    P += [slab(f_((-20, 90), (30, 90), (52, 60), (52, 90), (46, 130), (46, 520), (52, 560), (30, 530), (-20, 530)), -1, -.2, 'frame', .08, .08), slab(r_(262, 160, 312, 500, 4), -1, -.3, 'paint', .08, .08)]
    P += [slab(r_(92, 36, 140, 602, 20), -.2, .32, 'paint', .28, .2), slab(r_(103, 98, 122, 190, 8), .1, .46, 'frame', .07, .06)]
    for k in range(-1, 8): a, b = (180, 38+92*k), (252, 112+92*k); P += [bar(a, b, 30, -.2, .24, 'paint', .12), round_('end', a[0], a[1], u(15), -.2, .44, 12, 'paint', .7)]
    return done('ribframe', P+[slab(r_(x, y, x+10, y+70), -1, .1, 'frame', .06, .06) for x, y in ((60, 230), (253, 240))], 16, 32)

# ---- narrow plate with two lids and a long tray (stehallpanel)
def hallplate():
    setup(8, 128, 1024/640); P = [ground(32, 128, .9, 'frame')]; b = plate('b', r_(24, 22, 136, 612, 3), -4, 0, 'paint', .3)
    cut(b, plate('h', r_(38, 160, 122, 478, 16), -.9, 1, 'frame', -.4))
    for y0, y1 in ((38, 140), (500, 600)): cut(b, plate('h', r_(44, y0, 116, y1, 2), -.5, 1, 'dark', -.06)); P.append(slab(r_(48, y0+4, 112, y1-4, 2), -.7, .06, 'paint', .14, .14))
    P += [bevel(b, .22, 1, 40), slab(r_(50, 174, 110, 464, 10), -2, -.55, 'frame', .2, .2)]+[slab(f_((66, y-6*s), (94, y-6*s), (88, y+4*s), (72, y+4*s)), -.1, .16, 'frame', .06, .06) for y, s in ((48, 1), (590, -1))]
    P += [slab(r_(x, y, x+7, y+36, 1), -1, .1, 'frame', .08, .08) for x in (28, 125) for y in (48, 202, 402, 552)]+[slab(r_(x, y, x+30, y+16), -2, -.3, 'frame', .15, .15) for x in (65,) for y in (-8, 632)]
    return done('hallplate', P+studs([(x, y) for x in (11, 149) for y in (10, 630)], .5, .16, -.93), 32, 128)

# ---- two boards of lit louvres between bent rails (floorpgrate)
def louvrewall():
    setup(8, 102, 1.0); g = lambda pts: poly(*[(x*896/998, y*816/498) for x, y in pts]); q = lambda x0, y0, x1, y1: g([(x0, y0), (x1, y0), (x1, y1), (x0, y1)]); P = [ground(112, 102, 1.8, 'frame')]
    long = lambda x0, y0, x1, y1, r, m=3: g([(cx+r*math.cos(t+k*math.pi/2/m), cy+r*.68*math.sin(t+k*math.pi/2/m)) for cx, cy, t in ((x0+r, y0+r*.68, math.pi), (x1-r, y0+r*.68, 1.5*math.pi), (x1-r, y1-r*.68, 0), (x0+r, y1-r*.68, .5*math.pi)) for k in range(m+1)])   # rounded in game units, the drawing is squeezed
    for x0, x1, c0, c1, t in ((162, 448, 195, 410, 0), (549, 838, 590, 806, 1)):
        b = plate('b', q(x0, -20, x1, 520), -4, 0, 'paint', .4)
        for k in range(8):
            y = 12+62.2*k; l0, l1 = c0+(50 if not t else 34), c1-(34 if not t else 50)
            cut(b, plate('h', long(c0, y, c1, y+37, 17), -1.5, 1, 'frame', -.9))
            P += [plate('lamp', long(l0, y+9, l1, y+28, 11, 2), -1.6, -.55, 'lamp', .45), slab(q(c0+5, y+12, l0-9, y+25), -1.6, -.95, 'dark', .3, .2)]
            for i in range(8): z = l0+(l1-l0)*(i+.5)/8; P.append(slab(q(z-2.2, y+6, z+2.2, y+31), -1.6, -.38, 'frame', .12, 0))   # guard bars
        P.append(bevel(b, .3, 1, 40))
        P += [slab(q(x-3.5, y0, x+3.5, y1), -.3, .28, 'frame', .12, .12) for x in ((x1-12) if not t else (x0+12),) for y0, y1 in ((62, 122), (374, 436))]
    P += [slab(q(x0, -20, x1, 520), -3, .45, 'frame', .25, .22) for x0, x1 in ((453, 468), (529, 544))]+[slab(q(472, y0, 525, y1), -3, -.7, 'paint', .2, .18) for y0, y1 in ((-20, 156), (161, 520))]
    P += studs([(498*896/998, y*816/498) for y in (40, 262, 458)], .7, .2, -.72)
    for m in (0, 1):
        f = (lambda x: 998-x) if m else (lambda x: x); s = (lambda pts: [(998-x, y) for x, y in pts][::-1]) if m else (lambda pts: pts)
        P += [tube([(f(x)*896/998, y*816/498) for x, y in ((d, -30), (d, 96), (d+48, 168), (d+48, 330), (d, 402), (d, 530))], r, h, 'steel' if r < 9 else 'paint', 8, 20, 3) for d, r, h in ((42, 14, -.4), (17, 7, -1.0))]
        P += [slab(g(s([(66, -20), (112, -20), (112, 520), (108, 520), (108, 140), (66, 86)])), -3, -.9, 'paint', .25, .2), slab(g(s([(120, -20), (156, -20), (156, 520), (120, 520)])), -3, -.5, 'frame', .25, .2), slab(g(s([(126, 160), (150, 160), (150, 350), (126, 350)])), -.7, -.2, 'paint', .2, .2)]
        P += [slab(g(s([(76, y), (106, y), (106, y+16), (76, y+16)])), -2, .75, 'frame', .3, .25) for y in (196, 288)]+[slab(g(s([(28, y), (56, y), (56, y+12), (28, y+12)])), -2, .75, 'frame', .3, .25) for y in (44, 442)]
        P += [slab(g(s([(-20, 180), (44, 180), (44, 322), (-20, 322)])), -3, -.8, 'paint', .3, .25)]
        P += studs([(f(x)*896/998, y*816/498) for x, y in ((138, 60), (138, 440), (24, 200), (24, 300))], .55, .18, -.5)
    return done('louvrewall', P, 112, 102)

# ---- dished plate in a frame of eight bars (sflpanel3)
def eightbars():
    setup(8, 64, 512/640); P = [ground(64, 64, 1.3, 'frame'), slab(r_(38, 38, 602, 602, 3), -4, 0, 'paint', .35, .3)]; T = lambda q: [(y, x) for x, y in q][::-1]
    for s in (0, 1):
        f = (lambda q: f_(*T(q))) if s else (lambda q: f_(*q))
        for y0, y1 in ((3, 30), (610, 637)): P.append(slab(f([(162, y0), (478, y0), (478, y1), (162, y1)]), -4, -.35, 'paint', .15, .15))
        for x0, x1 in ((66, 146), (494, 574)):
            for y0, y1 in ((-9, 13), (627, 649)): P.append(slab(f([(x0, y0), (x1, y0), (x1, y1), (x0, y1)]), -4, .0, 'frame', .15, .16))
    P += [slab(f_(*q), -4, -.6, 'paint', .15, .15) for q in ([(8, 8), (154, 8), (154, 30), (30, 30), (30, 154), (8, 154)], [(486, 8), (632, 8), (632, 154), (610, 154), (610, 30), (486, 30)], [(8, 486), (30, 486), (30, 610), (154, 610), (154, 632), (8, 632)], [(610, 486), (632, 486), (632, 632), (486, 632), (486, 610), (610, 610)])]
    return done('eightbars', P, 64, 64)

# ---- field of hatches with a tread, a smooth lane between them (bluetex1c_ed)
def hatchlane():
    setup(8, 128, 1024/640); P = [ground(128, 128, .8, 'frame')]
    P += [slab(r_(188, y0, 408, y1, 6), -4, 0, 'paint', .2, .2) for y0, y1 in ((-20, 82), (88, 130), (136, 466), (472, 502), (508, 660))]+[slab(r_(414, y0, 430, y1), -3, -.2, 'frame', .12, .12) for y0, y1 in ((-20, 340), (344, 660))]
    big = [(-200, 134), (146, 134), (160, 148), (160, 450), (146, 464), (-200, 464)]; pads = []
    for m in (0, 1):
        s = (lambda q: [(640-x-18, y) for x, y in q][::-1]) if m else (lambda q: q)
        for q in (big, [(-200, -30), (184, -30), (184, 78), (166, 94), (-200, 94)], [(-200, 510), (166, 510), (184, 526), (184, 670), (-200, 670)]): P.append(slab(f_(*s(q)), -4, 0, 'paint', .3, .3))
        P += [slab(f_(*s([(166, y0), (184, y0), (184, y1), (166, y1)])), -3, -.25, 'frame', .12, .12) for y0, y1 in ((102, 220), (226, 320), (380, 440), (446, 502))]
        P += [slab(f_(*s([(-200, y0), (x, y0), (x-14, y1), (-200, y1)])), -3, -.3, 'frame', .12, .12) for x, y0, y1 in ((150, 102, 126), (150, 472, 502))]
        P.append(bumps('tread', [(u((640-18-x) if m else x), 128-u(y), (.785 if (i+j) % 2 else -.785)) for i, x in enumerate(range(10, 138, 18)) for j, y in enumerate(list(range(12, 74, 18))+list(range(158, 446, 18))+list(range(532, 640, 18)))], .72, .24, -.02, .14, 'paint'))
    P += [slab(r_(318, y0, 350, y1, 2), -.4, .16, 'frame', .12, .12) for y0, y1 in ((154, 240), (246, 284), (290, 330))]+[slab(r_(x, y, x+8, y+22, 1), -.3, .14, 'frame', .08, .08) for x, y in ((246, 170), (246, 404), (352, 404))]
    return done('hatchlane', P, 128, 128)

# ---- two strips from the edge of the reactor's lids (reactorfloor2a, reactorfloor2b)
def clipstrip():
    setup(16, 64, 256/160); P = [ground(16, 64, .7, 'frame'), slab(r_(-20, -20, 60, 660), -3, 0, 'paint', .2, .18), slab(r_(72, 24, 200, 224, 14), -3, -.4, 'frame', .15, .14), slab(r_(72, 412, 200, 616, 14), -3, -.4, 'frame', .15, .14)]
    P += [slab(r_(62, y, 110, y+26, 2), -2, .04, 'frame', .14, .12) for y in (238, 368)]+[slab(r_(x-6, y, x+6, y+w), -.3, .14, 'frame', .06, .06) for x, y, w in ((24, 280, 78), (20, 100, 14), (20, 520, 14))]
    k = plate('k', r_(120, 272, 200, 368, 3), -3, .02, 'frame', .25); cut(k, plate('h', r_(136, 286, 200, 354, 2), -.6, 1, 'dark', -.1)); P += [bevel(k, .12, 1, 40), slab(r_(143, 292, 158, 348, 1), -2, -.1, 'paint', .08, .08)]
    return done('clipstrip', P+studs([(30, y) for y in (40, 600)], .45, .16, -.03), 16, 64)
def bulgestrip():
    setup(16, 64, 256/160); P = [ground(16, 64, .7, 'frame'), slab(f_((-20, -20), (62, -20), (62, 78), (120, 162), (120, 476), (62, 560), (62, 660), (-20, 660)), -3, 0, 'paint', .24, .2), slab(f_((18, 204), (38, 204), (52, 218), (52, 416), (38, 430), (18, 430)), -.3, .18, 'paint', .14, .14)]
    for y in (18, 530): k = plate('k', r_(120, y, 200, y+86, 3), -3, .02, 'frame', .22); cut(k, plate('h', r_(134, y+13, 200, y+73, 2), -.6, 1, 'dark', -.1)); P += [bevel(k, .12, 1, 40), slab(r_(141, y+18, 158, y+68, 1), -2, -.1, 'paint', .08, .08)]
    return done('bulgestrip', P+[slab(r_(16, y, 40, y+5), -.2, .12, 'frame', .04, .04) for y in (168, 182, 446, 460)]+studs([(28, y) for y in (40, 600)], .45, .16, -.03), 16, 64)

# ---- front of a step: two fields of small slots, a dial between them, a hazard strip (a_stairs)
def slotstep():
    setup(8, 16, 1024/1000); P = [ground(128, 16, .9, 'frame')]; b = plate('b', f_((112, 4), (888, 4), (908, 20), (908, 104), (892, 121), (108, 121), (92, 104), (92, 20)), -4, 0, 'paint', .22)
    for x0 in (216, 550):
        for j in range(5):
            for i in range(8): x = x0+i*29+(14 if j % 2 else 0); cut(b, plate('h', r_(x, 24+j*11, x+17, 30+j*11), -.8, 1, 'dark'))
    cut(b, cyl('h', (-.5, *p2(498*base27.F, 48*base27.F)), X, u(42), 3, 24, 'dark')); cut(b, plate('h', r_(128, 92, 872, 118), -.35, 1, 'frame', -.08)); P.append(bevel(b, .18, 1, 60))
    k = cyl('dial', (-.9, *p2(498*base27.F, 48*base27.F)), X, u(38), .95, 24, 'frame', u(36)); cut(k, plate('h', r_(488, 4, 508, 30), -.5, 1, 'dark')); P += [k, slab(r_(136, 96, 864, 114), -1, -.12, 'paint', .06, .06)]
    return done('slotstep', P+[slab(r_(x, 30, x+20, 96, 2), -2, -.05, 'frame', .16, .16) for x in (68, 912)]+[slab(r_(x, y, x+26, y+7, 1), -.2, .14, 'frame', .05, .05) for x in (140, 834) for y in (14, 78)], 128, 16)

# ---- grate whose slots change direction along the diagonal (sflgrate2diag)
def diaggrate():
    setup(8, 64, 512/330); b = body(64, 64)
    for k in range(13):
        c = 16+20.6*k
        for a, e in ((48, 78), (97, 153), (175, 230), (248, 306)):   # across on the right of the diagonal, upright on its left
            s = max(a, c+34)
            if e-s > 12 and c < 290: cut(b, plate('h', r_(s, c, e, c+8, 1.5), -2.2, 1, 'dark', -.1))
        for a, e in ((48, 78), (97, 166), (178, 232), (250, 308)):
            s = max(a, c+34)
            if e-s > 12 and c < 290: cut(b, plate('h', r_(c, s, c+8, e, 1.5), -2.2, 1, 'dark', -.1))
    P = [bevel(b, .16, 1, 60), bar((-8, -8), (338, 338), 9, -.4, .18, 'paint', .1)]
    return done('diaggrate', P+studs([(x, y) for x in (318,) for y in (12, 240)]+[(12, 318)], .6, .16, -.03), 64, 64)

# ---- tread with a chevron field, two grips and a label (sofloor2)
def chevronstep():
    setup(8, 16, 512/1000); b = body(64, 16)
    cut(b, plate('h', f_((136, 42), (192, 42), (208, 56), (346, 56), (364, 40), (642, 40), (660, 56), (800, 56), (816, 42), (874, 42), (874, 200), (656, 200), (656, 176), (620, 142), (392, 142), (354, 176), (354, 200), (136, 200)), -.5, 1, 'paint', -.2))
    for x0, x1 in ((206, 344), (662, 800)): cut(b, plate('h', cap_(x0, 13, x1, 40), -1.2, 1, 'dark', -.12))
    P = [bevel(b, .2, 1, 40), slab(r_(448, 180, 556, 214, 3), -.4, .14, 'frame', .08, .08)]+[slab(r_(x, 72, x+44, 172, 3), -1, .12, 'frame', .1, .12) for x in (-22, 976)]
    return done('chevronstep', P+studs([(x, y) for x in (52, 948) for y in (54, 198)], .7, .18, -.03), 64, 16)

# ---- raised treads all over (diamond05), and an oblong tile (ghotile2)
def diamondplate():
    scale(16, 32); return done('diamondplate', [body(32, 32), bumps('tread', [(2*i+1, 2*j+1, .785 if (i+j) % 2 else -.785) for i in range(16) for j in range(16)], .95, .3, -.02, .2, 'paint')], 32, 32)
def longtile():
    scale(8, 64); return done('longtile', [ground(32, 64, .7), slab(R(2, 2, 254, 510, 3), -3, 0, 'paint', .25, .28)], 32, 64)

# ---- lift floor with a long loading hatch (sab_shieldfloor)
def liftdeck():
    setup(4, 256, 1024/640); P = [ground(256, 256, 1.4, 'paint')]
    b = plate('b', f_((18, 6), (250, 6), (266, 22), (400, 22), (416, 6), (628, 6), (636, 16), (636, 238), (620, 256), (620, 360), (636, 380), (636, 622), (620, 634), (380, 634), (336, 612), (302, 604), (36, 338), (24, 290), (8, 250), (8, 18)), -4, 0, 'paint', .5)
    on = lambda t, n: (322+(t+n)*.7071, 322+(t-n)*.7071)   # a place along the hatch's length and across it
    side = lambda r, t: [on(-104, r), on(-88, r), on(-70, r-18), on(70, r-18), on(88, r), on(104, r)]
    end = lambda r, c: [on(c+r*math.cos(math.radians(a)), r*math.sin(math.radians(a))) for a in (82.5-7.5*i for i in range(23))]
    loop = lambda r, c: side(r, c)+end(r, c)+[(644-x, 644-y) for x, y in side(r, c)+end(r, c)]
    oval, inner = loop(126, 104), loop(94, 88)
    hub = [(500+c*78, 146+s*78) for c, s in ((math.cos(math.radians(a)), math.sin(math.radians(a))) for a in range(180, 421, 20))]+[(460, 258), (436, 258), (386, 206)]
    scaled = lambda q, k, cx=322.5, cy=322.5: [(cx+(x-cx)*k, cy+(y-cy)*k) for x, y in q]; order = lambda q: q if area(q) > 0 else q[::-1]
    cut(b, plate('h', f_(*order(scaled(oval, 1.04, 322, 322))), -1.0, 1, 'frame', -.15)); cut(b, plate('h', f_(*order(scaled(hub, 1.05, 470, 170))), -1.0, 1, 'frame', -.15)); P.append(bevel(b, .35, 1, 40))
    o = plate('ring', f_(*order(oval)), -3, .16, 'paint', .4); cut(o, plate('h', f_(*order(inner)), -5, 1, 'dark', -.3)); P += [bevel(o, .3, 1, 40), slab(f_(*order(scaled(inner, 1.04, 322, 322))), -4, -1.05, 'paint', .3, 0)]
    P += [slab(f_(*order(hub)), -3, -.1, 'frame', .4, .35), round_('hub', 484, 158, u(44), -.4, .5, 28, 'paint', .92), round_('axle', 484, 158, u(20), -.2, .42, 20, 'dark', .9), bar((480, 164), (432, 212), 18, -.2, .22, 'steel', .2), slab(f_((432, 180), (466, 214), (432, 246), (398, 212)), -.3, .06, 'paint', .2, .2)]
    P += [round_('pin', x, y, u(15), -.3, .5, 20, 'paint', .8) for x, y in ((142, 142), (372, 132), (508, 268), (162, 370), (272, 478), (498, 498))]+[round_('eye', 335, 86, u(24), -.3, .42, 22, 'frame', .92), slab(r_(394, 572, 484, 598, 4), -.4, .16, 'frame', .2, .2), slab(r_(398, 576, 456, 594, 3), -.2, .24, 'steel', .15, .15), slab(f_((196, 392), (214, 392), (252, 430), (252, 446), (234, 446), (196, 408)), -.4, .18, 'frame', .2, .2)]
    return done('liftdeck', P+studs([(x, y) for x, y in ((44, 48), (548, 56), (586, 56), (70, 334), (596, 598), (308, 570), (316, 188), (186, 316), (452, 324), (326, 452))], 1.3, .22, -.03), 256, 256)
def area(q): return sum(a[0]*b[1]-b[0]*a[1] for a, b in zip(q, q[1:]+q[:1]))

# ---- pipe with rings, a perforated collar and a toothed one (reactorpipe2)
def ringpipe():
    scale(2, 256); W = 32; P = [plate('pipe', rect(-2, -2, W+2, 260), BACK, 0, 'paint')]; y = lambda p: p*.8
    P += [belt([(1.0, -8), (1.0, y(24)), (.5, y(28))], 'frame', W, .16), belt([(.9, y(36)), (1.4, y(39)), (1.4, y(53)), (.9, y(56))], 'frame', W, .18), belt([(1.0, y(60)), (1.0, y(86))], 'frame', W, .12)]
    P += [belt([(1.4, y(88)), (1.4, y(97)), (.8, y(100)), (.8, y(116)), (1.4, y(119)), (1.4, y(131)), (.4, y(136))], 'frame', W, .16), belt([(.35, y(553)), (1.0, y(558)), (1.0, y(566)), (.8, y(570)), (.8, y(700))], 'frame', W, .16)]
    P += [bumps('holes', [((4+8*k+(4 if j else 0)), 256-y(66+14*j)/2, 0) for k in range(4) for j in range(2)], 1.4, 1.4, .98, .3, 'steel'), bumps('teeth', [(1+2*k, 256-y(108)/2, 1.571) for k in range(16)], 2.6, .55, .78, .5, 'frame')]
    return done('ringpipe', P+rivets([(32, y(12)), (32, y(582)), (32, y(612))], .98, .6, .2, 8), 32, 256)
