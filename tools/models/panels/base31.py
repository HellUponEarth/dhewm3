# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Twenty smaller panels, a storage hatch and lamp strips, after the 70/20/10 rule. Drawn like base27.py: F turns the pixels of the
reference sheet into drawing units, x to the right and y down."""
import math
import base27
from base import *
from base5 import fold
from base6 import rivets
from base23 import bumps
from base27 import setup, r_, f_, flip, round_, studs

def cap_(x0, y0, x1, y1): return r_(x0, y0, x1, y1, (y1-y0)*.32)
def frame_(q, inner, x0, x1, mat='frame', t=.2, w=.2, t2=.25):
    """ring of metal around an opening"""
    o = plate('ring', q, x0, x1, mat, t); cut(o, plate('h', inner, x0-1, x1+1, mat, -t2)); return bevel(o, w, 1, 40)
def fins(x0, x1, ys, h, a, b, mat='paint'): return [slab(r_(x0, y, x1, y+h), a, b, mat, .14, .14) for y in ys]

# ---- wall with a hooded louvre, an arch over a bolted lid and a small radiator (bluetex1e2)
def hoodwall():
    setup(8, 128, 512/495); P = [ground(64, 128, 1.6)]; b = plate('b', r_(10, 18, 485, 824, 5), -4, 0, 'paint', .3); cut(b, plate('h', r_(92, 118, 406, 214, 5), -1.8, 1, 'dark', -.1)); P.append(bevel(b, .3, 1, 40))
    P += [frame_(r_(38, 55, 460, 298, 14), r_(70, 84, 430, 244, 18), -.4, 1.1, 'frame', .8, .25), frame_(r_(76, 94, 422, 236, 6), r_(92, 118, 406, 214, 4), -.4, .35, 'paint', .15, .15)]+fins(94, 404, (124, 148, 172, 196), 13, -1.7, -.1)
    arch = [(54, 800), (54, 506), (68, 492), (426, 492), (440, 506), (440, 800), (394, 800), (388, 770), (402, 762), (402, 556), (92, 556), (92, 762), (106, 770), (100, 800)]
    P += [slab(f_(*arch), -.4, 1.0, 'frame', .55, .25), slab(r_(126, 596, 368, 718, 7), -.4, .55, 'paint', .25, .22)]+studs([(x, y) for x in (146, 348) for y in (612, 700)], .7, .22, .53)
    P += [slab(r_(x, y, x+20, y+60, 2), -.4, .4, 'frame', .15, .15) for x in (18, 456) for y in (630, 742)]+[slab(r_(x, 576, x+20, 597, 1), -.4, .35, 'frame', .1, .12) for x in (138, 336)]
    P += [slab(r_(-20, 836, 515, 888, 0), -4, -.7, 'paint', .2, .2), slab(r_(-20, 896, 515, 1010, 0), -4, -.95, 'paint', .2, .2)]
    for m in (0, 1): g = (lambda q: flip(q, 495)) if m else (lambda q: q); P.append(slab(f_(*g([(70, 830), (84, 830), (96, 868), (122, 896), (122, 1010), (106, 1010), (106, 904), (82, 878)])), -1.2, .1, 'frame', .15, .16))
    x = slab(r_(120, 908, 376, 982, 10), -2, .3, 'frame', .3, .25); cut(x, plate('h', r_(162, 930, 334, 966, 2), -.7, 1, 'dark', -.1)); P += [x]+[slab(r_(166+k*13.2, 932, 172+k*13.2, 964), -.75, .2, 'frame', .08, .1) for k in range(13)]
    return done('hoodwall', P, 64, 128)

# ---- pressed hatch of a store, all its ribs stand out of one sheet (stor_door)
def storehatch():
    setup(8, 128, 512/495); W = 495; P = [ground(64, 128, 2.0)]; b = plate('b', r_(-20, -20, 515, 1010), -4, 0, 'paint'); cut(b, plate('h', r_(28, 70, 467, 915, 62), -1.5, 1, 'paint', -.7)); P.append(bevel(b, .35, 1, 40))
    leaf = plate('leaf', r_(64, 104, 431, 878, 34), -4, -.4, 'paint', .35); cut(leaf, plate('h', r_(196, 134, 298, 200, 4), -2.2, 1, 'dark', -.1)); P.append(bevel(leaf, .35, 1, 40))
    P += [frame_(r_(186, 122, 308, 212, 6), r_(200, 138, 294, 196, 3), -.8, -.05, 'frame', .12, .14)]+fins(200, 294, (142, 157, 172, 186), 8, -1.9, -.3)
    P += [frame_(r_(116, 444, 382, 542, 3), r_(130, 458, 368, 528, 3), -.8, .2, 'frame', .15, .18, .15)]+[slab(r_(64, y, 431, y+h), -1.5, -.12, 'paint', .8, .3) for y, h in ((372, 40), (574, 40))]
    P += [slab(cap_(98, y, 398, y+40), -1, .3, 'paint', .55, .3) for y in (632, 688)]+[slab(r_(222, y, 274, y+h, 3), -1, -.08, 'frame', .15, .16) for y, h in ((610, 16), (734, 14), (772, 66))]
    for m in (0, 1):
        g = (lambda q: flip(q, W)) if m else (lambda q: q)
        for q in ([(96, 160), (108, 148), (176, 214), (164, 226)], [(96, 832), (164, 766), (176, 778), (108, 844)]): P.append(slab(f_(*g(q)), -1, .2, 'paint', .3, .22))
        for x0, y0, x1, y1, x in ((8, 424, 44, 576, .55), (72, 446, 90, 538, .1), (4, 286, 22, 366, .3), (4, 606, 22, 690, .3), (6, 26, 60, 46, .3), (130, -20, 170, 26, .3)): P.append(slab(r_(*((W-x1, y0, W-x0, y1) if m else (x0, y0, x1, y1)), 3), -1, x, 'frame', .2, .2))
        P += studs([((W-x) if m else x, y) for x, y in ((26, 470), (26, 530), (40, 80), (40, 915))], .75, .24, -.03)
    P += [slab(f_((180, 238), (320, 238), (320, 288), (250, 340), (180, 288)), -1, -.28, 'frame', .05, .06), slab(r_(342, 296, 410, 346, 1), -1, -.3, 'frame', .04, .05), slab(r_(140, 936, 355, 968, 10), -1, .5, 'frame', .25, .25)]
    return done('storehatch', P, 64, 128)

# ---- locker with a louvre above and an oval heater grille below (a_r2panel, r2panel)
def ventlocker():
    setup(8, 128, 512/495); P = [ground(64, 128, 2.2)]; top = plate('top', f_((18, 14), (477, 14), (477, 330), (458, 348), (458, 364), (37, 364), (37, 348), (18, 330)), -4, 0, 'paint', .3)
    cut(top, plate('h', f_((108, 30), (387, 30), (387, 150), (356, 232), (139, 232), (108, 150)), -.7, 1, 'paint', -1.0)); cut(top, plate('h', r_(176, 40, 322, 132, 3), -2.2, 1, 'dark', -.1)); cut(top, plate('h', r_(404, 44, 442, 112, 3), -.8, 1, 'dark', -.1)); P.append(bevel(top, .3, 1, 40))
    P += [frame_(r_(160, 26, 338, 146, 8), r_(176, 40, 322, 132, 3), -1.4, -.1, 'frame', .2, .18)]+fins(176, 322, (46, 64, 82, 100, 117), 10, -1.9, -.5)+[slab(r_(404, y, 442, y+6), -.7, -.05, 'steel', .1, .1) for y in (52, 66, 80, 94)]+[slab(r_(184, 250, 312, 318, 12), -.5, .3, 'frame', .2, .2)]+studs([(x, y) for x in (200, 296) for y in (264, 304)], .55, .16, .28)
    P += [slab(f_((37, 376), (458, 376), (458, 392), (477, 410), (477, 720), (18, 720), (18, 410), (37, 392)), -4, 0, 'paint', .3, .3)]
    low = plate('low', r_(18, 732, 477, 1010), -4, 0, 'paint', .3); cut(low, plate('h', r_(86, 776, 409, 852, 18), -2.0, 1, 'dark', -.1)); P.append(bevel(low, .3, 1, 40))
    P += [frame_(r_(62, 748, 433, 892, 46), r_(86, 776, 409, 852, 18), -.4, .7, 'frame', .4, .25)]+[slab(r_(92+k*17.6, 777, 100+k*17.6, 851), -1.6, .25, 'frame', .1, .12) for k in range(18)]
    P += [slab(r_(x, 926, x+48, 1010, 3), -.4, .8, 'frame', .3, .25) for x in (32, 415)]+[slab(r_(162, 900, 333, 920, 3), -.4, .5, 'frame', .2, .18), slab(r_(222, 908, 272, 946, 3), -.4, .3, 'frame', .12, .14)]
    P += [slab(f_(*q), -.3, .18, 'steel', .08, .1) for q in ([(40, 700), (54, 684), (60, 690), (46, 706)], [(435, 690), (441, 684), (455, 700), (449, 706)])]
    return done('ventlocker', P+studs([(x, y) for x in (34, 461) for y in (426, 548, 670)]+[(x, 340) for x in (120, 375)], .7, .2, -.03), 64, 128)

# ---- two dark lockers with instrument plates (gotbflat4)
def instrlocker():
    setup(8, 128, 512/490); P = [ground(64, 128, 2.0)]
    for y0, y1 in ((4, 486), (500, 984)):
        b = plate('b', r_(5, y0, 485, y1, 24), -4, 0, 'paint', .6)
        if y0 < 9: cut(b, plate('h', r_(16, 104, 36, 402, 4), -1.2, 1, 'dark', -.15)); cut(b, plate('h', r_(52, 58, 424, 440, 4), -.7, 1, 'paint', -.12))
        else: cut(b, plate('h', r_(430, 578, 472, 668, 3), -1.2, 1, 'dark', -.15)); cut(b, plate('h', r_(12, 584, 92, 668, 3), -.7, 1, 'dark', -.15))
        P.append(bevel(b, .35, 1, 40))
    P += [slab(r_(60, 66, 194, 434, 2), -1, -.35, 'frame', .12, .14), slab(r_(96, 94, 186, 412, 3), -.6, .1, 'frame', .15, .16)]+studs([(x, y) for x in (118, 166) for y in (124, 186, 248, 310, 372)], .7, .2, .08)
    r = plate('r', r_(236, 66, 418, 434, 14), -1, -.05, 'frame', .15); cut(r, plate('h', r_(288, 118, 360, 390, 2), -.6, 1, 'frame', -.12)); P += [bevel(r, .2, 1, 40), slab(r_(376, 118, 386, 390, 2), -.3, .14, 'steel', .08, .1)]+studs([(266, 100), (266, 396)], .9, .2, -.08)
    P += [slab(r_(138, 524, 356, 588, 2), -.4, .3, 'frame', .15, .16), slab(r_(138, 596, 356, 664, 2), -.4, .3, 'frame', .15, .16), frame_(r_(250, 622, 334, 656, 3), r_(262, 632, 322, 648, 1), .1, .65, 'steel', .1, .12, .1), slab(r_(438, 594, 466, 652, 2), -1.3, .25, 'steel', .15, .15)]
    P += [slab(r_(x, 546, x+50, 566, 2), -.3, .2, 'frame', .1, .12) for x in (56, 378)]+[slab(r_(x, 706, x+56, 728, 3), -.3, .3, 'frame', .15, .15) for x in (52, 376)]+[slab(r_(212, 700, 364, 726, 2), -.3, .16, 'frame', .1, .12)]
    q = plate('q', r_(62, 790, 430, 926, 3), -.4, .3, 'frame', .18); cut(q, plate('h', r_(122, 824, 184, 890, 2), -.5, 1, 'dark', -.12)); P += [bevel(q, .2, 1, 40), round_('dial', 338, 862, 3.3, .28, .3, 20, 'steel'), round_('hub', 338, 862, 1.6, .5, .3, 14, 'dark')]+studs([(x, y) for x in (92, 400) for y in (822, 894)], .7, .2, .28)
    return done('instrlocker', P+[slab(r_(8, 732, 482, 740), -.4, -.12, 'dark', 0, 0)], 64, 128)

# ---- shutter of creased planks below a head with two gauges (sopanel2b3)
def plankgate():
    setup(8, 128, 1024/660); F = base27.F; Q = []; P = [ground(128, 128, 2.6)]
    for y0, y1 in ((134, 201), (205, 272), (276, 346), (420, 488), (492, 560)): P.append(fold(8*F, 652*F, [(y0*F, -1.3), ((y0+4)*F, -.9), ((y0+y1)/2*F, .35), ((y1-4)*F, -.9), (y1*F, -1.3)], 'paint', -4)); Q += [(327, (y0+y1)/2)]
    b = plate('b', r_(8, -20, 652, 129), -4, 0, 'paint', .25); [cut(b, plate('h', r_(x, 26, x+76, 128, 2), -1.0, 1, 'dark', -.15)) for x in (14, 570)]; P.append(bevel(b, .3, 1, 40))
    for x in (14, 570): P += [slab(r_(x+20, 42, x+58, 80, 1), -1.4, -.2, 'steel', .12, .14), slab(r_(x+12, 90, x+62, 118, 2), -1.4, -.3, 'frame', .12, .14), slab(f_((x+32, 66), (x+46, 52), (x+50, 56), (x+36, 70)), -.4, .12, 'dark', .02, .03)]
    P += [slab(f_((256, 124), (278, 118), (290, 106), (366, 106), (378, 118), (400, 124)), -1, .75, 'frame', .25, .22)]+[slab(r_(x, 117, x+114, 125), -1, .18, 'frame', .1, .1) for x in (126, 418)]
    P += [slab(r_(8, y0, 652, y1), -4, x, 'paint', .3, .25) for y0, y1, x in ((350, 371, -.4), (388, 415, -.4))]+[slab(r_(-20, 566, 680, 632), -4, -.3, 'accent', .2, .25), slab(r_(-20, 638, 680, 680), -4, -.1, 'frame', .4, .3)]
    P += [frame_(r_(296, 540, 362, 568, 3), r_(306, 547, 352, 561, 1), -1.2, .8, 'frame', .2, .16, .1)]+[slab(r_(x, 588, x+112, 614, 2), -1, .05, 'frame', .15, .16) for x in (128, 418)]
    return done('plankgate', P+[round_('knob', x, y, 2.0, .3, .3, 12) for x, y in Q]+studs([(x, 618) for x in (18, 640)], .9, .25, -.32), 128, 128)

# ---- plastered niche with a rounded green lid and a tray below (doomwall03_03)
def greenniche():
    setup(8, 128, 512/328); b = plate('b', r_(-20, -20, 348, 680), BACK, 0, 'paint'); cut(b, plate('h', r_(18, 22, 311, 436, 40), -3.0, 1, 'accent', -1.6)); cut(b, plate('h', r_(18, 444, 311, 534, 10), -2.0, 1, 'accent', -1.3)); P = [bevel(b, .4, 1, 40)]
    P += [slab(r_(54, 66, 275, 378, 20), -4, -2.2, 'accent', .5, .4), slab(r_(66, 386, 263, 430, 2), -4, -1.3, 'accent', .7, .3)]+[slab(r_(80+k*15.6, 392, 86+k*15.6, 426), -1.4, -1.05, 'dark', .06, .06) for k in range(12)]
    P += [slab(r_(x, 534, x+32, 584, 2), -1, .55, 'frame', .2, .2) for x in (28, 270)]+[slab(r_(-20, 545, 348, 552), -.5, -.12, 'dark', 0, 0), slab(r_(-20, 536, 348, 544), -.5, .2, 'paint', .15, .15)]
    return done('greenniche', P+studs([(x, y) for x in (44, 286) for y in (549, 572)], .7, .2, .53)+studs([(x, y) for x in (10, 318) for y in (120, 330)], .6, .18, -.03), 64, 128)

# ---- five rounded plates one above the other, each with its own fittings (sopanel1b)
def stackplates():
    setup(8, 128, 512/328); P = [ground(64, 128, 2.2)]; B = [plate('b', r_(8, y0, 320, y1, 11), -4, 0, 'paint', .7) for y0, y1 in ((-20, 118), (128, 246), (257, 375), (386, 503), (512, 630))]
    for x in (32, 214):
        for y in (20, 80): cut(B[0], plate('h', cap_(x, y, x+80, y+20), -.9, 1, 'dark', -.2))
    for q in ((134, 142, 194, 154), (134, 164, 194, 192), (134, 206, 194, 232)): cut(B[1], plate('h', r_(*q, 1.5), -.5, 1, 'frame', -.12))
    for b, y in ((B[1], 219), (B[2], 348), (B[4], 606)):
        for x in (30, 254): cut(b, plate('h', cap_(x, y, x+44, y+9), -.6, 1, 'dark', -.12))
    for x in (32, 262): cut(B[4], plate('h', r_(x, 528, x+34, 556, 2), -.5, 1, 'frame', -.12))
    d = cyl('disc', (-.1, *p2(166*base27.F, 316*base27.F)), X, 38*base27.F/8, .65, 26, 'frame', 36*base27.F/8); cut(d, plate('h', r_(157, 276, 175, 304), .1, 2, 'dark')); cut(d, cyl('h', (.1, *p2(166*base27.F, 336*base27.F)), X, 1.7, 2, 12, 'dark')); P += [bevel(b, .3, 1, 40) for b in B]+[d]
    P += [slab(cap_(x, 477, x+44, 487), -.2, .18, 'steel', .1, .1) for x in (30, 254)]+[slab(r_(26, 636, 302, 680), -4, -.8, 'frame', .3, .2)]
    return done('stackplates', P+studs([(x, y) for x in (24, 304) for y in (138, 268, 398, 524)], .55, .18, -.03), 64, 128)

# ---- plain wall with a lit sill at its foot (lfwall3)
def footlamp():
    setup(8, 128, 1024/660); W = 660; P = [ground(128, 128, 2.0)]; b = plate('b', f_((64, -20), (596, -20), (596, 574), (548, 574), (536, 582), (124, 582), (112, 574), (64, 574)), -4, 0, 'paint', .3)
    cut(b, plate('h', f_((302, 30), (358, 30), (358, 42), (338, 68), (322, 68), (302, 42)), -1.0, 1, 'dark', -.2)); cut(b, plate('h', f_((276, 558), (284, 549), (376, 549), (384, 558)), -.8, 1, 'dark', -.1)); P.append(bevel(b, .35, 1, 40))
    for m in (0, 1): g = (lambda q: flip(q, W)) if m else (lambda q: q); P += [slab(f_(*g([(-20, -20), (54, -20), (54, 574), (100, 600), (94, 632), (-20, 632)])), -4, -.5, 'paint', .5, .35)]
    h = plate('h', f_((120, 588), (540, 588), (546, 624), (530, 642), (130, 642), (114, 624)), -4, .5, 'frame', .5); cut(h, plate('h', r_(166, 593, 494, 632, 2), -.6, 1, 'dark', -.2)); P += [bevel(h, .3, 1, 40), slab(r_(172, 598, 488, 627, 2), -1, -.1, 'lamp', .3, .25)]
    P += [slab(r_(166+k*54.6-3, 592, 166+k*54.6+3, 633), -.4, .3, 'frame', .1, .12) for k in range(1, 6)]+[slab(r_(-20, 646, 680, 680), -4, -.7, 'frame', .2, .2)]
    return done('footlamp', P+studs([(x, y) for x in (198, 460) for y in (163, 328, 493)], 1.1, .28, -.03), 128, 128)

# ---- green wall of a washroom with a hatch, pressed ribs and a kick plate (rfwallpanel04)
def washpanel():
    setup(8, 128, 1024/660); P = [ground(128, 128, 2.4, 'frame')]; F = base27.F; b = plate('b', r_(36, -10, 610, 654, 16), -4, 0, 'paint', .4)
    for y in (50, 172): cut(b, plate('h', r_(96, y, 156, y+34, 2), -1.2, 1, 'dark', -.15))
    cut(b, plate('h', r_(402, 366, 542, 430, 3), -1.6, 1, 'dark', -.2)); cut(b, plate('h', r_(327, -20, 331, 680), -.5, 1, 'dark')); cut(b, plate('h', f_((26, 574), (128, 574), (142, 590), (142, 670), (26, 670)), -1.4, 1, 'frame', -.2)); P.append(bevel(b, .3, 1, 40))
    P += [slab(f_((376, 84), (412, 52), (536, 52), (552, 62), (552, 156), (376, 156)), -.4, .45, 'paint', .4, .3)]+[slab(cap_(392, y, 552, y+17), -.4, .4, 'paint', .3, .25) for y in (492, 519, 546, 573, 600)]+[slab(r_(414, 382, 530, 420, 2), -2, -.3, 'frame', .15, .18)]
    P += [slab(r_(x, y, x+22, y+26, 1), -1.6, -.15, 'frame', .1, .12) for y in (54, 176) for x in (101, 128)]+[slab(r_(402, 634, 542, 644, 1), -.3, .2, 'frame', .08, .1), slab(f_((44, 594), (90, 594), (118, 630), (118, 670), (44, 670)), -2, -.5, 'frame', .2, .2)]
    P += [slab(r_(6, y, 24, y+h, 3), -3, -.6, 'frame', .15, .16) for y, h in ((26, 76), (430, 100), (566, 76))]+[slab(r_(620, y0, 650, y1, 2), -4, -.5, 'frame', .2, .2) for y0, y1 in ((-20, 190), (200, 420), (430, 680))]+[slab(r_(600, y, 618, y+50, 4), -1, .3, 'frame', .15, .16) for y in (100, 400)]
    P += [bumps('pips', [(x*F/8, 128-y*F/8, 0) for j, y in enumerate((507, 528, 549)) for x in ((78, 108, 138, 168) if j % 2 == 0 else (93, 123, 153))], .75, .75, -.05, .25, 'paint')]
    return done('washpanel', P+studs([(x, y) for x in (288, 360) for y in (38, 236, 350, 460, 616)]+[(572, y) for y in (236, 350, 460, 616)], .8, .22, -.03), 128, 128)

# ---- toothed sill with a hazard bar (bluetex3j)
def toothsill():
    setup(8, 32, 1024/868); W = 868; P = [ground(128, 32, 3.0)]; f = plate('f', f_((60, -20), (808, -20), (808, 130), (770, 172), (98, 172), (60, 130)), -4, -.2, 'paint', .3)
    cut(f, plate('h', f_((98, -30), (770, -30), (770, 78), (736, 120), (132, 120), (98, 78)), -2.2, 1, 'dark', -.3)); P.append(bevel(f, .3, 1, 40))
    for m in (0, 1):
        g = (lambda q: flip(q, W)) if m else (lambda q: q)
        for x in (124, 182, 240, 296, 344): P.append(slab(f_(*g([(x, -20), (x+42, -20), (x+42, 88), (x+32, 104), (x+10, 104), (x, 88)])), -4, -.35, 'frame', .35, .28))
        P += [slab(f_(*g([(-20, -20), (44, -20), (44, 128), (0, 172), (-20, 172)])), -4, 0, 'paint', .3, .3), slab(f_(*g([(-20, 184), (62, 184), (96, 196), (252, 196), (252, 240), (-20, 240)])), -4, .1, 'frame', .3, .3), slab(f_(*g([(66, 58), (72, 50), (78, 58), (78, 104), (72, 112), (66, 104)])), -1, .2, 'steel', .1, .12)]
        P += [slab(f_(*g([(190, 176), (268, 176), (268, 188), (190, 188)])), -3, .1, 'frame', .1, .12)]
    return done('toothsill', P+[slab(f_((388, -20), (480, -20), (480, 92), (454, 104), (454, 140), (414, 140), (414, 104), (388, 92)), -4, .35, 'frame', .3, .28), slab(r_(414, 46, 452, 58), .2, .48, 'dark', .02, .03), slab(r_(262, 196, 606, 240), -4, -.6, 'paint', .2, .2)]+studs([(x, y) for x in (22, 846) for y in (30, 110)], .7, .2, -.03), 128, 32)

# ---- low wall with a pressed lid and small gear below its edge (bluetex3i)
def lidsill():
    setup(8, 32, 1024/868); P = [ground(128, 32, 2.8, 'frame')]; b = plate('b', r_(-20, -20, 890, 160), -4, 0, 'paint', .5); cut(b, plate('h', r_(37, 44, 264, 125, 10), -1.0, 1, 'paint', -.8)); P.append(bevel(b, .35, 1, 40))
    P += [slab(r_(x, 60, x+14, 110, 2), -1.5, -.4, 'frame', .15, .16) for x in (52, 234)]+[slab(r_(-20, 164, 890, 178), -4, -.9, 'frame', .1, .1), slab(r_(222, 152, 287, 182, 3), -2, .7, 'frame', .2, .22), slab(r_(236, 184, 296, 204, 2), -3, -.2, 'frame', .15, .16), slab(r_(306, 176, 332, 202, 2), -3, -.1, 'frame', .12, .14)]
    P += [slab(r_(30, 184, 176, 194, 1), -3, -.7, 'frame', .1, .12), slab(r_(42, 196, 155, 212, 1), -3, -.5, 'frame', .1, .12), slab(r_(410, 180, 780, 214, 4), -3, -1.1, 'paint', .4, .25), slab(r_(794, 178, 850, 214, 4), -3, -.6, 'frame', .2, .2)]
    return done('lidsill', P+[slab(r_(x, 138, x+10, 148), -.2, .3, 'frame', .06, .08) for x in (335, 454, 654, 773)], 128, 32)

# ---- dark trays with louvres and bright corners, a long and a short one (gotbpanel2, gotbpanel1)
def tray_(name, W, w, short):
    setup(8, 32, 1024/868); P = [ground(w, 32, 2.6)]; b = plate('b', r_(4, 4, W-4, 213, 16), -4, 0, 'frame', .5); cut(b, plate('h', r_(34, 38, W-34, 179, 10), -1.4, 1, 'paint', -1.2)); P.append(bevel(b, .35, 1, 40))
    for m in (0, 1):
        x = 54 if not m else W-118; P += [slab(r_(x, 74+k*13, x+64, 81+k*13), -1.7, -.95, 'frame', .12, .12) for k in range(5)]
        g = (lambda q: flip(q, W)) if m else (lambda q: q)
        P += [slab(f_(*g(q)), -.6, .3, 'frame', .12, .16) for q in ([(18, 60), (18, 32), (30, 20), (104, 20), (104, 32), (36, 32), (30, 38), (30, 60)], [(18, 156), (30, 156), (30, 178), (36, 184), (104, 184), (104, 196), (30, 196), (18, 184)])]
    if not short: P += [slab(r_(332, y, 538, y+11, 1), -.6, .3, 'frame', .12, .14) for y in (21, 185)]+[round_('stud', 294+54*i+(27 if j == 1 else 0), 81+27*j, .75, -1.45, .4, 8, 'frame', .7) for j in range(3) for i in range(5 if j == 1 else 6)]
    return done(name, P, w, 32)
def longtray(): return tray_('longtray', 868, 128, False)
def shorttray(): return tray_('shorttray', 434, 64, True)

# ---- smooth sheet with worn edges, three pegs and a notch at both ends (lfwall10)
def pegsheet():
    setup(8, 32, 1024/868); W = 868; P = [ground(128, 32, 1.4)]
    P.append(slab(f_((8, 8), (860, 8), (860, 62), (852, 72), (852, 146), (860, 156), (860, 206), (8, 206), (8, 156), (16, 146), (16, 72), (8, 62)), -4, 0, 'paint', .5, .4))
    return done('pegsheet', P+[slab(r_(x, 92, x+12, 124, 1), -.3, .4, 'steel', .12, .14) for x in (210, 428, 645)]+studs([(x, y) for x in (30, 838) for y in (24, 190)], .7, .2, -.03), 128, 32)

# ---- ledge with two pads (rustrim)
def padledge():
    setup(16, 8, 512/868); P = [fold(-20, 540, [(-4, -.8), (20*base27.F, -.8), (48*base27.F, 0), (112*base27.F, 0), (230*base27.F, -.35)], 'paint', -3)]
    return done('padledge', P+[slab(r_(x, 62, x+345, 172, 26), -1, .3, 'paint', .3, .2) for x in (44, 480)], 32, 8)

# ---- outer wall of a factory: a head with boxes, slanting ribs, three doors below (outfactory4)
def ribfactory():
    setup(8, 128, 1024/218); P = [ground(128, 128, 2.4)]; F = base27.F; b = plate('b', r_(-9, -9, 226, 78), -4, 0, 'paint', .3); cut(b, plate('h', r_(20, 28, 52, 54, 1), -.7, 1, 'paint', -.3)); cut(b, plate('h', r_(106.5, -9, 108, 90), -.7, 1, 'dark')); P.append(bevel(b, .35, 1, 40))
    P += [slab(r_(*q, 1), -.4, x, m, .2, .22) for q, x, m in (((94, 17, 126, 25), .6, 'frame'), ((94, 60, 126, 68), .6, 'frame'), ((176, 18, 204, 26), .35, 'steel'), ((176, 29, 204, 33), .3, 'steel'), ((24, 17, 57, 23), .25, 'steel'), ((180, 52, 204, 66), .3, 'frame'))]
    P += [slab(f_((x, 134), (x+6, 134), (x+25, 84), (x+19, 84)), -4, -.5, 'frame', .35, .3) for x in range(-20, 225, 14)]+[slab(r_(-9, 80, 226, 83), -4, .1, 'frame', .15, .2), slab(r_(-9, 135, 226, 142), -4, .5, 'steel', .4, .3)]
    P += [slab(r_(x0, 147, x1, 214, 2), -4, 0, 'paint', .35, .35) for x0, x1 in ((4, 55), (59, 109), (113, 214))]+[slab(r_(x, y, x+28, y+2.5), -.3, .25, 'frame', .1, .12) for x in (16, 70) for y in (178, 185, 192)]+[slab(r_(190, 150, 200, 182, 1), -.3, .4, 'steel', .15, .18), slab(r_(188, 190, 206, 206, 1), -.3, .3, 'frame', .15, .18)]
    return done('ribfactory', P+studs([(x, y) for x in (10, 49, 65, 103, 119, 178, 208) for y in (152, 209)]+[(x, y) for x in (8, 98, 116, 210) for y in (6, 72)], .8, .22, -.03), 128, 128)

# ---- plate with six lit slots around a round lamp (snpanel15light)
def slotlamp():
    setup(8, 32, 512/434); b = body(64, 32); L = [(x, y) for x in (42, 256) for y in (28, 89, 150)]; P = []
    for x, y in L: cut(b, plate('h', cap_(x, y, x+136, y+38), -1.4, 1, 'dark', -.3))
    cut(b, cyl('h', (-1.2, *p2(218*base27.F, 107*base27.F)), X, 2.7, 3, 6, 'dark')); P = [bevel(b, .3, 1, 40)]+[slab(cap_(x+7, y+6, x+129, y+32), -2.2, -.5, 'lamp', .35, .25) for x, y in L]+[round_('eye', 218, 107, 2.0, -1.4, .9, 6, 'lamp')]
    return done('slotlamp', P+[slab(r_(x-8, y, x+8, y+26, 5), -.4, .3, 'frame', .15, .18) for x in (32, 215, 402) for y in (12, 180)], 64, 32)

# ---- strip with a sliding cover, with a caged tube or without (a_trimlight, a_trimlight b)
def tube_(name, lamp):
    setup(8, 16, 1024/1000); P = [ground(128, 16, 2.6)]+[slab(r_(-20, y0, 1020, y1), -4, 0, 'frame', .25, .3) for y0, y1 in ((-20, 21), (102, 150))]
    b = plate('b', r_(-20, 30, 361, 95), -4, -.35, 'paint', .15); [cut(b, plate('h', r_(284+k*16, 40, 291+k*16, 84), -1.6, 1, 'dark')) for k in range(4)]; P += [bevel(b, .22, 1, 40), slab(r_(641, 30, 1020, 95), -4, -.35, 'paint', .15, .22)]
    if lamp: P += [hp(62*base27.F, 25*base27.F, 386*base27.F, 616*base27.F, -2.6, 'lamp', 18)]+[slab(r_(x, 32, x+7, 93), -4, .1, 'dark', .1, .12) for x in (436, 560)]+[slab(r_(x, 30, x+22, 95, 2), -4, -.2, 'frame', .2, .2) for x in (364, 616)]+[slab(r_(462, y0, 542, y1, 6), -1, .3, 'steel', .15, .18) for y0, y1 in ((10, 28), (97, 116))]
    else: P += [slab(r_(368, 30, 634, 95), -4, -.7, 'paint', .15, .2)]
    return done(name, P+studs([(x, 62) for x in (20, 262, 668, 980)], .55, .18, -.38), 128, 16)
def tubetrim(): return tube_('tubetrim', True)
def covertrim(): return tube_('covertrim', False)

# ---- long plate with three fields of small slots (a_sopanel2c)
def slotstrip():
    setup(8, 16, 1024/1000); P = [ground(128, 16, 2.0)]; b = plate('b', r_(4, 6, 996, 119, 6), -4, 0, 'paint', .3)
    for x0 in (40, 378, 714):
        for j in range(5):
            for i in range(6): x = x0+i*39+(19 if j % 2 else 0); cut(b, plate('h', r_(x, 27+j*15, x+22, 34+j*15), -1.4, 1, 'dark'))
    P.append(bevel(b, .3, 1, 60)); return done('slotstrip', P+[slab(r_(x, 42, x+18, 82, 2), -.3, .25, 'frame', .12, .14) for x in (12, 970)]+studs([(x, y) for x in (322, 660) for y in (24, 100)], .55, .18, -.03), 128, 16)

# ---- dark sheet with nine long ribs (steribpanel3)
def ninerib():
    setup(8, 128, 1024/400); P = [ground(128, 128, 2.0)]; b = plate('b', r_(12, 12, 388, 388, 8), -4, 0, 'paint', .6); [cut(b, plate('h', r_(192, y, 218, y+22, 1), -.8, 1, 'dark', -.15)) for y in (50, 312)]; P.append(bevel(b, .4, 1, 40))
    P += [slab(cap_(38, y, x, y+11), -.3, .5, 'paint', .4, .25) for y, x in ((38, 362), (75, 362), (150, 362), (187, 362), (225, 362), (300, 362), (337, 362), (112, 362), (262, 362))]+[slab(r_(196, y+4, 214, y+18), -1, -.2, 'steel', .1, .12) for y in (50, 312)]
    P += [slab(r_(*q, 1), -3, .1, 'frame', .2, .2) for q in ((-4, 100, 9, 140), (391, 100, 404, 140), (-4, 255, 9, 295), (391, 255, 404, 295), (90, -4, 130, 9), (270, -4, 310, 9), (90, 391, 130, 404), (270, 391, 310, 404))]
    return done('ninerib', P+studs([(x, y) for x in (24, 376) for y in (24, 200, 376)], .9, .25, -.03), 128, 128)

# ---- scratched yellow bar (a_sfltrim5)
def scratchbar():
    setup(8, 32, 1.0); return done('scratchbar', [fold(-20, 1044, [(-6, -.7), (4, -.5), (22, 0), (234, 0), (252, -.5), (262, -.7)], 'paint', -3)], 128, 32)
