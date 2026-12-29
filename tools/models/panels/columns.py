# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mars City's Reception and Marine Command: columns, the green ribbed wall, the long wall with its slanted pillars, ceiling
grates and cover plates. Same conventions as walls.py, 8 drawing points to a unit."""
from kit import *
from walls import *
from walls import scale

def screw(px, py, x=0.0, r=.95):
    """rubber plug in a steel washer"""
    c = p2(px, py); return [cyl('washer', (x-.05, *c), X, r*1.35, .16, 14, 'steel', r*1.2), cyl('plug', (x-.05, *c), X, r, .42, 12, 'rubber', r*.72)]
def screws(xs, ys, x=0.0, r=.95): return [o for a in xs for b in ys for o in screw(a, b, x, r)]
def slots(o, x0, y0, x1, y1, cols, rows, d=1.4, x=0.0, gap=.34, mat='dark'):
    """staggered slots, like expanded metal"""
    w, h = (x1-x0)/cols, (y1-y0)/rows
    for j in range(rows):
        s = .25 if j % 2 else -.25
        for i in range(cols):
            a = x0+(i+gap/2+s*.5)*w; hole(o, R(max(a, x0), y0+(j+.2)*h, min(a+w*(1-gap), x1), y0+(j+.72)*h), d, mat, x)

# ---- Reception: square column (skpanel8)
def skpanel8():
    scale(8, 128); b = body(32); P = []
    for x0, x1 in ((28, 54), (202, 228)): hole(b, R(x0, 13, x1, 62, 4), .8, 'dark')
    for x0, x1 in ((14, 43), (213, 242)): hole(b, R(x0, 105, x1, 156, 4), .8, 'dark')
    hole(b, R(18, 224, 238, 664, 10), 1.5, 'frame', taper=.25); hole(b, R(-24, 674, 280, 682), .7, 'dark'); hole(b, R(-24, 740, 280, 748), .7, 'dark')
    hole(b, R(18, 772, 234, 902, 10), .8, 'paint', taper=.3); hole(b, R(42, 812, 216, 882, 6), 3.6, 'dark', taper=.2); hole(b, R(40, 918, 216, 1004, 6), 1.2, 'paint', taper=.4)
    for x in (4, 248): grv(b, x, 8, x+2.5, 664, .35)
    P.append(bevel(b, .2, 1, 28))
    d = plate('door', R(28, 234, 228, 582, 9), -3, -.35, 'paint', .15); hole(d, R(40, 264, 216, 572, 10), .35, 'frame', -.35); P.append(bevel(d, .16, 1, 28))
    e = plate('cover', R(46, 270, 210, 566, 8), -1.4, -.3, 'frame', .2); hole(e, R(82, 276, 174, 400, 5), .9, 'dark', -.3)
    for y in (408, 420, 432): hole(e, R(88, y, 168, y+5, 1), .7, 'dark', -.3)
    P.append(bevel(e, .14, 1, 28)); P.append(slab(R(88, 282, 168, 394, 3), -2, -.85, 'dark', w=.08)); P.append(slab(R(90, 284, 166, 306, 2), -1.2, -.62, 'steel', w=.08))
    P += screws((60, 196), (286, 552), -.3, .8); P += [slab(R(132, 384, 160, 390, 1), -1, -.78, 'steel', w=0)]
    P += [slab(R(30, 590, 226, 654, 5), -2.2, -.55, 'frame', .1, .12), slab(R(40, 597, 128, 610, 2), -.8, -.4, 'paint', w=.05), slab(R(40, 614, 142, 646, 2), -.8, -.4, 'paint', w=.05)]; P += bolts((216,), (600, 644), -.55, .36, .2)
    P += [slab(R(x, 194, x+34, 216, 3), -.3, .4, 'steel', .08, .1) for x in (38, 184)]; P += [slab(R(-24, 690, 22, 732, 3), -.3, .3, 'frame', w=.12), slab(R(234, 690, 280, 732, 3), -.3, .3, 'frame', w=.12), slab(R(160, 698, 226, 724, 3), -.3, .24, 'steel', w=.08)]
    P += [slab(R(168, 703, 192, 719, 1), .1, .32, 'dark', w=0), slab(R(197, 703, 220, 719, 1), .1, .32, 'dark', w=0)]
    P += [vp(x, 9, 806, 888, -2.2, 'steel') for x in (96, 158)]; P += [hp(y, 4, 40, 218, -2.9, 'frame') for y in (832, 862)]
    P += bolts((30, 224), (784, 890), 0, .42, .24); P += [slab(R(x, 916, x+22, 1000, 4), -.4, .35, 'steel', .08, .12) for x in (6, 228)]; P += bolts((128,), (20, 180), 0, .42, .24); P += bolts((64, 192), (934, 988), -1.2, .4, .22)
    P += bolts((11, 245), (240, 440, 650), 0, .4, .22)
    return done('skpanel8', P, 32, 128)

# ---- Marine Command: grey column with the grate, both sides of the Infirmary's door (minwall4)
def minwall4():
    scale(8, 128); b = body(32); P = []; side = lambda y0, y1: [poly((-24, y0-14), (0, y0-14), (19, y0+6), (19, y1-6), (0, y1+14), (-24, y1+14)), poly((280, y0-14), (280, y1+14), (256, y1+14), (237, y1-6), (237, y0+6), (256, y0-14))]
    for y0, y1 in ((150, 612), (850, 946)):
        for r in side(y0, y1): hole(b, r, 2.2, 'dark')
    hole(b, R(-24, 764, 280, 772), 1.3, 'dark'); hole(b, R(24, 52, 232, 396, 6), .8, 'paint', taper=.2); hole(b, R(36, 402, 220, 556, 5), .7, 'dark')
    v = R(62, 594, 194, 714, 5); hole(b, v, .5, 'frame'); slots(b, 68, 602, 188, 708, 6, 10, 2.4, -.5); hole(b, R(36, 838, 220, 918, 6), 1.0, 'frame', taper=.2); hole(b, R(86, 982, 170, 1016, 3), .9, 'dark')
    P.append(bevel(b, .18, 1, 28))
    P += [vp(x, 6, y0-4, y1+4, -1.3, 'steel') for x in (6, 250) for y0, y1 in ((150, 612), (850, 946))]; P += [slab(R(x0, y, x0+22, y+12, 2), -1.9, -.3, 'frame', w=.1) for x0 in (-6, 240) for y in (220, 380, 540, 892)]
    P.append(slab(R(34, 62, 222, 386, 6), -2, -.45, 'paint', .15, .14)); P += bolts((44, 128, 212), (76, 224, 372), -.45, .38, .22)
    P.append(slab(R(41, 407, 215, 551, 4), -1.6, .1, 'frame', .1, .14)); P.append(slab(R(50, 456, 206, 512, 3), 0, .24, 'paint', w=.08)); P.append(slab(R(50, 520, 206, 545, 2), 0, .2, 'paint', w=.06)); P += bolts((56, 200), (484,), .24, .32, .18)
    P += screws((49, 207), (28, 726, 804, 996), 0, .85)
    P.append(slab(R(44, 846, 212, 910, 4), -1.6, -.35, 'paint', .1, .12)); P += bolts((52, 204), (854, 902), -.35, .32, .18)
    l = plate('latch', poly((84, 924), (172, 924), (172, 960), (150, 960), (140, 944), (116, 944), (106, 960), (84, 960)), -.4, .55, 'frame', .08); P.append(bevel(l, .12, 1, 28)); P.append(slab(R(114, 928, 142, 952, 3), -.4, .8, 'steel', .1, .1))
    P.append(slab(R(91, 987, 165, 1011, 2), -1.2, -.25, 'steel', w=.1))
    P += [slab(R(x, y, x+18, y+9, 1), -.4, .16, 'dark', w=0) for x in (6, 232) for y in (14, 790)]
    return done('minwall4', P, 32, 128)

# ---- Marine Command: green ribbed wall (stecolumn1a)
def stecolumn1a():
    scale(8, 128); b = body(32); P = []
    for y0, y1 in ((326, 384), (642, 700)): hole(b, R(60, y0, 196, y1, 4), .45, 'frame'); slots(b, 66, y0+5, 190, y1-5, 6, 4, 2.2, -.45)
    for y0, y1 in ((222, 288), (735, 799)):
        for x0, x1 in ((-24, 39), (217, 280)): hole(b, R(x0, y0, x1, y1, 4), .8, 'dark')
    grv(b, -24, 508, 280, 511.5, .5); hole(b, R(-24, 1012, 280, 1050), .7, 'paint')
    P.append(bevel(b, .16, 1, 28))
    # pressed ribs, half of one at each edge so that they join up along the wall
    bar = lambda x, w, y0, y1, d=.75: loft('rib', [[(d0, p/8, 128-y/8) for p, d0 in ((x-w, -.3), (x-w, .02), (x-w*.55, dd), (x+w*.55, dd), (x+w, .02), (x+w, -.3))] for y, dd in ((y1, .03), (y1-9, d), (y0+9, d), (y0, .03))], 'paint')
    for y0, y1 in ((14, 216), (296, 502), (518, 729), (806, 1004)): P += [bar(x, 11, y0, y1) for x in (0, 256)]
    for y0, y1 in ((14, 318), (392, 502), (518, 634), (708, 940)): P.append(bar(128, 7, y0, y1, .5))
    for y0 in (228, 741): P += [slab(R(x0, y0, x1, y0+54, 3), -1.4, .25, 'frame', .08, .12) for x0, x1 in ((-24, 33), (223, 280))]; P += bolts((24, 232), (y0+10, y0+44), .25, .34, .2)
    P += screws((33, 223), (195, 323, 707, 835), 0, .95); P += bolts((68, 188), (326, 384, 642, 700), 0, .34, .2)
    P += bolts((74, 182), (40, 130, 250, 440, 580, 790, 900), 0, .36, .2)
    return done('stecolumn1a', P, 32, 128)

# ---- Marine Command: the long wall, its edges are the slanted pillars (stewall3b)
def stewall3b():
    scale(8, 128); b = body(128); P = []; h = hole
    h(b, R(68, -24, 956, 541), 1.3, 'paint'); h(b, R(68, 541, 956, 1050), 1.3, 'paint')
    for x0, x1 in ((-24, 17), (1007, 1048)):
        for y0, y1 in ((168, 428), (598, 854)): h(b, R(x0, y0, x1, y1, 3), 1.9, 'dark')
    for x in (39, 985): h(b, R(x-11, 886, x+11, 980, 3), 1.3, 'dark'); grv(b, x-30, 509, x+29, 513, .7)
    P.append(bevel(b, .2, 1, 28))
    for x in (39, 985):
        P += [slab(R(x-18, 474, x+18, 548, 4), -.4, .45, 'paint', .12, .14), slab(R(x-7, 512, x+7, 526, 1), .3, .5, 'dark', w=0), slab(R(x-18, -24, x+18, 28, 4), -.4, .45, 'paint', .12, .14), slab(R(x-9, 890, x+9, 940, 2), -1.6, -.2, 'steel', w=.12), slab(R(x-9, 962, x+9, 976, 2), -1.6, -.3, 'frame', w=.1)]
        P += bolts((x-20, x+20), (80, 300, 440, 580, 720, 870, 1000), 0, .42, .24)
    P += [vp(x, 7, y0+4, y1-4, -.9, 'steel') for x in (4, 1020) for y0, y1 in ((168, 428), (598, 854))]
    # upper plates
    F = -.5
    a = plate('top', R(74, -24, 950, 218), -5, F, 'paint'); h(a, R(478, 10, 550, 30, 3), .9, 'dark', F)
    for x0, x1, y0, y1 in ((122, 152, 44, 70), (902, 872, 44, 70)): cut(a, beam((x0, y0), (x1, y1), 9, F-.8, F+1, 'dark', w2=0))
    grv(a, 511, 34, 514, 218, .3, F); P.append(bevel(a, .14, 1, 28)); P += screws((181, 848), (111,), F, 1.1)
    m = plate('mid', R(74, 223, 950, 506), -5, F+.12, 'paint'); h(m, R(742, 430, 854, 461, 4), 1.4, 'dark', F+.12); h(m, R(106, 434, 156, 452, 7), 1.0, 'dark', F+.12); h(m, R(880, 440, 916, 452, 5), .5, 'dark', F+.12)
    P.append(bevel(m, .16, 1, 28)); P += screws((198,), (443,), F+.12, .8); P.append(hp(446, 4, 746, 850, F-.6, 'steel'))
    for y0 in (228, 474): P.append(slab(R(384, y0, 640, y0+28, 3), -2, F+.36, 'frame', .08, .1)); P += [slab(R(x, y0+9, x+16, y0+19, 1), F+.2, F+.42, 'dark', w=0) for x in (390, 618)]
    P += [slab(R(86, 233, 138, 270, 3), -2, F+.36, 'paint', w=.06), slab(R(900, 233, 942, 270, 3), -2, F+.36, 'paint', w=.06)]
    P += bolts((94, 306, 446, 578, 730, 930), (290, 380), F+.12, .44, .24); P += bolts((250, 400, 620, 770), (150,), F, .44, .24)
    # ledge at the bend, then the pale bumper
    P.append(slab(R(74, 512, 950, 538, 0), -5, -.35, 'frame', .2, .14)); g = plate('ledge', R(74, 545, 950, 604), -5, -.5, 'paint')
    for x0, x1 in ((208, 296), (728, 816)): h(g, R(x0, 588, x1, 600, 2), .9, 'dark', -.5)
    P.append(bevel(g, .12, 1, 28)); P += bolts((130, 400, 624, 894), (566,), -.5, .42, .24)
    P.append(across([(-4, 608), (-.42, 608), (-.08, 616), (.03, 630), (.03, 706), (-.1, 720), (-.42, 730), (-4, 730)], 72, 952, 'paint'))
    P += [slab(R(280, 650, 362, 692, 3), -.5, .2, 'paint', w=.08), slab(R(664, 650, 746, 692, 3), -.5, .2, 'paint', w=.08)]; P += bolts((128, 384, 640, 896), (648, 692), .03, .4, .24)
    P += [bevel(cyl('bump', (-.7, *p2(x, 671)), X, 2.2, .85, 8, 'rubber', 1.7), .1, 1) for x in (80, 944)]
    # striped band with the blue lamp, olive hatch, dark foot
    s = plate('band', R(74, 736, 950, 802), -5, -.45, 'paint'); h(s, R(468, 730, 556, 758, 3), .5, 'dark', -.45); P.append(bevel(s, .12, 1, 28)); P.append(slab(R(473, 734, 551, 753, 2), -1.4, -.2, 'paint', w=.1))
    o = plate('hatch', R(74, 808, 950, 942), -5, -.5, 'paint'); grv(o, 508, 830, 512, 942, .35, -.5)
    for x0, x1 in ((230, 288), (737, 798)): h(o, R(x0, 892, x1, 950, 3), .8, 'dark', -.5)
    P.append(bevel(o, .14, 1, 28)); P += [slab(R(x0, 897, x0+48, 958, 3), -3, -.05, 'steel', .1, .14) for x0 in (235, 743)]; P += screws((256, 770), (859,), -.5, 1.0); P += bolts((110, 340, 430, 590, 690, 910), (832, 925), -.5, .42, .24)
    # quarter turn mark: a raised arc with two arrow heads
    arc = [(512+130*math.sin(t), 990-130*math.cos(t)) for t in [math.radians(-50+10*k) for k in range(11)]]; P += [beam(p, q, 6, -.7, -.34, 'steel', w2=0) for p, q in zip(arc, arc[1:])]
    for p, d in ((arc[0], -1), (arc[-1], 1)): P.append(slab(poly(*[(p[0]+d*x, p[1]+y) for x, y in ((16, 20), (10, -8), (-10, 6))][::d]), -.7, -.34, 'steel', w=0))
    P.append(slab(R(74, 950, 950, 1050), -5, -.6, 'paint', w=.14)); P += [slab(R(x0, 928, x0+46, 1050, 5), -2, .1, 'frame', .15, .16) for x0 in (70, 908)]; P += [slab(R(x0, 958, x0+22, 966, 2), 0, .17, 'dark', w=0) for x0 in (82, 920)]; P += bolts((160, 420, 604, 864), (1000,), -.6, .46, .26)
    return done('stewall3b', P, 128, 128)
def across(prof, x0, x1, mat):
    return loft('across', [[(d, x/8, 128-y/8) for d, y in prof] for x in (x0, x1)], mat)

# ---- ceilings: few triangles, there are many of them
def frame_(w, h, rim, deep=-.45, mat='frame'):
    b = plate('body', rect(-3, -3, w+3, h+3), BACK, 0, mat); hole(b, R(rim, rim, w*8-rim, h*8-rim, 6), -deep, 'paint', taper=.1); return b
def grate2():
    scale(8, 64); b = frame_(64, 64, 14)
    for x0 in (31, 151, 271, 391):
        for k in range(15): hole(b, R(x0, 32+k*31.6-6.5, x0+90, 32+k*31.6+6.5), 2.4, 'dark', -.45)
    P = [b]+[slab(R(x-5, 20, x+5, 492, 0), -1, -.2, 'frame', w=0) for x in (136, 256, 376)]; P += bolts((136, 376), (34, 256, 478), -.2, .55, .28); P += bolts((7, 505), (7, 170, 342, 505), 0, .42, .24)
    return done('grate2', P, 64, 64)
def cover_(name, h):
    scale(8, h); t = h*8; b = plate('body', rect(-3, -3, 67, h+3), BACK, 0, 'frame'); hole(b, R(26, 26, 486, t-26, 5), 1.6, 'dark'); P = [bevel(b, .2, 1, 28)]
    d = plate('lid', R(33, 33, 479, t-33, 16), -4, -.35, 'paint', .1)
    for x, y in ((226, 40), (226, t-54)): hole(d, R(x, y, x+60, y+14, 4), .9, 'dark', -.35)
    for y in ([t//2-30] if h == 64 else [t//4, 3*t//4-60]):
        for x in (40, 458): hole(d, R(x, y, x+14, y+60, 4), .9, 'dark', -.35)
    P.append(bevel(d, .22, 1, 28)); P += [hp(y, 3, 228, 284, -.7, 'steel', 8) for y in (47, t-47)]
    n = 2 if h == 64 else 4
    for k in range(n):
        y = [t*.34, t*.66][k] if n == 2 else [t*.17, t*.38, t*.62, t*.83][k]
        for x in (12, 474): P.append(slab(R(x, y-12, x+26, y+12, 3), -.4, .3, 'steel', .06, .1)); P.append(bolt(x+(7 if x < 99 else 19), y, .3, .42, .22))
    for x in (170, 342):
        for y in (12, t-38): P.append(slab(R(x-12, y, x+12, y+26, 3), -.4, .3, 'steel', .06, .1)); P.append(bolt(x, y+(7 if y < 99 else 19), .3, .42, .22))
    P += [slab(poly((70, 70), (100, 70), (70, 100)), -.6, -.2, 'frame', w=.08), slab(poly((442, 70), (442, 100), (412, 70)), -.6, -.2, 'frame', w=.08), slab(poly((70, t-70), (70, t-100), (100, t-70)), -.6, -.2, 'frame', w=.08), slab(poly((442, t-70), (412, t-70), (442, t-100)), -.6, -.2, 'frame', w=.08)]
    return done(name, P, 64, h)
def cover6(): return cover_('cover6', 64)
def cover7(): return cover_('cover7', 128)
def grate4():
    scale(8, 64); b = plate('body', rect(-3, -3, 67, 67), BACK, 0, 'frame'); hole(b, R(18, 18, 494, 494, 8), .5, 'paint', taper=.1)
    for k in range(11): hole(b, R(44+k*39.6, 34, 60+k*39.6, 478, 0), 2.6, 'dark', -.5)
    P = [b]+[slab(R(20, y-6, 492, y+6), -1.4, -.25, 'frame', w=0) for y in (182, 330)]; P += bolts((72, 256, 440), (182, 330), -.25, .5, .26); P += bolts((9, 503), (9, 256, 503), 0, .42, .24)
    P += [slab(R(170, y, 342, y+12, 3), -.4, .3, 'steel', .06, .1) for y in (3, 497)]
    return done('grate4', P, 64, 64)
def open_grate():
    """see-through floor grate, a real grid of bars in place of a cut-out picture"""
    scale(8, 32); b = plate('grid', rect(-3, -3, 35, 35), -1.4, 0, 'frame')
    for i in range(4):
        for j in range(4): cut(b, plate('h', R(17+64*i, 17+64*j, 47+64*i, 47+64*j, 3), -3, 1, 'frame'))
    P = [b]
    for i in range(5):            # studs where the bars cross, against slipping
        for j in range(5): P.append(cyl('stud', (-.05, *p2(64*i, 64*j)), X, .62, .22, 8, 'steel', .42))
    return done('open_grate', P, 32, 32)
