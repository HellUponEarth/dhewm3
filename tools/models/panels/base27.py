# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Small walls, a lift floor and trims. They follow the 70/20/10 rule. Drawn like base26.py: F turns the pixels of the reference
sheet into drawing units, x to the right and y down."""
import math
from base import *
from base6 import rivets
from base23 import bumps, slot
from walls import scale

F = 1.0
def setup(s, h, f):
    global F
    scale(s, h); F = f
def r_(x0, y0, x1, y1, c=0): return R(x0*F, y0*F, x1*F, y1*F, c*F)
def f_(*pts): return poly(*[(x*F, y*F) for x, y in pts])
def flip(pts, w): return [(w-x, y) for x, y in pts][::-1]
def round_(name, x, y, r, x0, h, n=14, mat='steel', top=.88): return cyl(name, (x0, *p2(x*F, y*F)), X, r, h, n, mat, r*top)
def studs(at, r=.5, h=.16, x=-.02): return rivets([(x_*F, y_*F) for x_, y_ in at], x, r, h, 8)

# ---- hatch in an eight-sided field (lflift)
def liftpad():
    setup(8, 128, 128*8/960); W = 960; b = body(128, 128)
    cut(b, plate('h', f_((222, 45), (738, 45), (912, 212), (912, 812), (812, 912), (148, 912), (48, 812), (48, 212)), -1.3, 1, 'paint', -1.5)); P = [bevel(b, .3, 1, 40)]
    P += [slab(r_(352, -8, 608, 152, 10), -3, -.5, 'frame', .2, .2), slab(r_(388, 22, 572, 168, 4), -2, .12, 'frame', .3, .24)]
    P += [slab(r_(*q, 3), -2, .2, 'frame', .12, .12) for x in (388, 548) for q in ((x, 24, x+26, 66), (x, 120, x+26, 158))]
    P.append(slab(f_((312, 180), (648, 180), (696, 230), (696, 352), (264, 352), (264, 230)), -3, -.75, 'paint', .2, .2))
    side = [(174, 364), (268, 364), (268, 696), (204, 696), (186, 680), (186, 630), (174, 618)]
    for q in (side, flip(side, W)): P.append(slab(f_(*q), -3, -.8, 'paint', .18, .18))
    rim = plate('rim', r_(266, 356, 694, 698, 26), -4, -.3, 'steel', .2); cut(rim, plate('h', r_(290, 376, 670, 678, 12), -1.1, 1, 'dark', -.4)); P.append(bevel(rim, .22, 1, 40))
    P.append(bumps('tread', [(41.5+i*4.56, 41.2+j*4.4, .785 if (i+j) % 2 else -.785) for i in range(11) for j in range(8)], 1.35, .42, -1.1, .16, 'dark'))
    P += [slab(r_(274, 704, 686, 826, 3), -3, -.7, 'paint', .2, .2), slab(r_(274, 838, 686, 968, 3), -3, -.35, 'paint', .2, .2)]
    P += studs([(330+x*75, y) for x in range(5) for y in (862, 922)], .4, .16, -.37)
    for m in (0, 1):
        g = (lambda q: flip(q, W)) if m else (lambda q: q); box_ = lambda x0, y0, x1, y1, a, h, c=3: slab(r_(*((W-x1, y0, W-x0, y1) if m else (x0, y0, x1, y1)), c), a, h, 'frame', .16, .18); u = lambda x: W-x if m else x
        P += [box_(242, 284, 314, 344, -2, .1), box_(196, 876, 276, 938, -2, .1, 12), slab(r_(*((W-262, 890, W-214, 924) if m else (214, 890, 262, 924)), 3), -1, .3, 'frame', .12, .14)]
        for q in ([(96, 256), (178, 180), (206, 212), (128, 288)], [(96, 768), (128, 740), (206, 814), (178, 846)]):
            P.append(slab(f_(*g(q)), -3, -.35, 'frame', .2, .22)); c = [sum(p[i] for p in q)/4 for i in (0, 1)]
            d = 1 if q[0][1] < 500 else -1; h = [(c[0]-34, c[1]+22*d), (c[0]+26, c[1]-36*d), (c[0]+38, c[1]-24*d), (c[0]-22, c[1]+34*d)]; P.append(slab(f_(*g(h if d > 0 else h[::-1])), -1, .05, 'steel', .14, .14))
        for q in ([(168, 284), (214, 238), (214, 284)], [(168, 738), (214, 738), (214, 784)]): P.append(slab(f_(*g([(x-10, y) for x, y in q])), -2, -1.12, 'accent', .04, .05))
        P.append(round_('screw', u(75), 80, 4.8, -.05, .22, 20)); s = [(56, 90), (88, 60), (95, 68), (63, 98)]; P.append(slab(f_(*g(s)), -.1, .24, 'dark', 0, 0))
        P += studs([(u(x), y) for x, y in ((153, 55), (54, 141))], .7, .2)+studs([(u(x), y) for x, y in ((312, 118), (250, 236), (250, 716), (216, 836))], .6, .2, -1.32)
    return done('liftpad', P, 128, 128)

# ---- five long boards with rounded corners, three sockets in the middle one (sopanel1a), the engine bends it at the curved walls
def fiveboards():
    setup(8, 128, 128*8/960); P = [ground(128, 128, 2.4)]; B = []
    for y0, y1 in ((-20, 172), (186, 359), (373, 548), (561, 736), (749, 916)): B.append(plate('b', r_(16, y0, 944, y1, 15), -4, 0, 'paint', .9))
    for x0 in (44, 798):
        for y in (27, 116): cut(B[0], plate('h', r_(x0, y, x0+118, y+34, 9), -.6, 1, 'dark', -.25))
    for b, y in ((B[1], 327), (B[2], 514), (B[3], 701), (B[4], 888)):
        for x0 in (42, 848): cut(b, plate('h', r_(x0, y-6, x0+72, y+6, 6), -.45, 1, 'dark', -.15))
    for x in (180, 480, 780): cut(B[2], cyl('h', (-1.6, *p2(x*F, 458*F)), X, 6.6, 3, 24, 'dark', 7.6))
    P += [bevel(b, .3, 2, 40) for b in B]
    for x in (180, 480, 780):
        P += [round_('ring', x, 458, 6.0, -1.7, .7, 24, 'steel', .9), round_('cap', x, 458, 4.6, -1.1, .55, 20, 'frame', .85)]+studs([(x+22*math.cos(t), 458+22*math.sin(t)) for t in (3.67, 5.76, 1.57)], .75, .22, -.58)
    P += [round_('knob', x, 458, 2.4, -.05, .3, 16) for x in (328, 634)]+[slab(r_(848, 414, 906, 482, 3), -.3, .1, 'accent', .06, .06)]
    P += studs([(480, y) for y in (18, 147, 206, 334, 575, 715)]+[(x, y) for x in (40, 920) for y in (200, 392, 579)], .6, .2, -.03)
    P += [slab(r_(*r, 5), -1, .14, 'steel', .15, .14) for r in ((44, 770, 100, 812), (858, 770, 914, 812))]
    P += [slab(f_((414, 604), (546, 604), (480, 690)), -1, .3, 'paint', .08, .1), slab(r_(474, 616, 486, 640), .1, .42, 'dark', .02, .04)]
    return done('fiveboards', P+[slab(r_(-8, 926, 968, 968), -3, -.9, 'frame', .2, .2)]+[slab(r_(*r, 2), -2, -.3, 'steel', .14, .14) for r in ((34, 928, 100, 956), (446, 928, 516, 954), (862, 928, 928, 956))], 128, 128)

# ---- post with two grooves beside a covered partition (offcubicleframe1)
def partition():
    setup(8, 128, 1.024); P = [plate('back', rect(5, -3, 67, 131), BACK, -.55, 'paint')]
    P += [slab(r_(63, y0, 520, y1), -2, x, 'frame', .22, .18) for y0, y1, x in ((-20, 58, -.1), (568, 686, .1), (942, 1020, -.1))]
    b = plate('post', r_(-20, -20, 60, 1020), BACK, .2, 'frame'); [cut(b, plate('h', r_(x0, 66, x1, 938, 3), -.7, 1, 'dark', -.2)) for x0, x1 in ((9, 25), (36, 52))]
    return done('partition', P+[bevel(b, .2, 1, 40)]+[slab(r_(13, y, 53, y+32, 2), -.2, .4, 'steel', .14, .12) for y in (17, 955)], 64, 128)

# ---- two hatch plates over a broad folded sheet (outfactory12)
def chutewall():
    setup(4, 256, 1.024); P = [ground(64, 256, 1.6)]
    for y0, y1, s in ((33, 271, 57), (281, 526, 497)):
        b = plate('b', r_(12, y0, 234, y1, 2), -3, 0, 'paint', .4); cut(b, plate('h', r_(90, s-9, 158, s+9, 3), -1.1, 1, 'dark', -.3)); P.append(bevel(b, .35, 1, 40))
    P += [slab(r_(x0, y-10, x1, y+10, 2), -2, .35, 'steel', .2, .2) for y in (30, 276, 527) for x0, x1 in ((30, 80), (166, 217))]
    sheet = [(0, 548), (250, 548), (250, 972), (0, 972)]; P.append(slab(r_(2, 540, 248, 976), -3, .9, 'accent', 3.2, .5))
    return done('chutewall', P+[slab(r_(-10, -20, 260, 20), -3, .3, 'frame', .5, .3), slab(r_(-10, 984, 260, 1020), -3, .3, 'frame', .5, .3)], 64, 256)

# ---- narrow post in two parts with a coloured foot (a_sopanel2a)
def footpost():
    setup(8, 128, 1.024); P = [ground(16, 128, 1.8), slab(r_(3, 2, 122, 574), -3, 0, 'paint', 1.5, .3)]; b = plate('b', r_(3, 588, 122, 958), -3, 0, 'paint', 1.3)
    cut(b, plate('h', r_(57, 700, 68, 776, 5), -.7, 1, 'dark', -.15)); P.append(bevel(b, .3, 1, 40))
    P += [slab(r_(x0, y, x1, y+32, 1), -2, -.35, 'steel', .14, .14) for y in (752, 830) for x0, x1 in ((-8, 13), (112, 133))]+studs([(26, 934), (98, 934)], .8, .24, -.03)
    P += [slab(r_(x0, y, x0+18, y+9, 1), -.1, .06, m, .03, .03) for x0 in (31, 78) for y, m in ((621, 'accent'), (647, 'steel'))]
    return done('footpost', P+[slab(r_(17, 968, 108, 994, 4), -2, -.2, 'accent', .3, .2)], 16, 128)

# ---- trim of a door frame: a groove between two bolted strips (stedoorframe2_trim)
def grooveseam():
    setup(8, 128, 1.024); P = [ground(16, 128, 1.1)]+[slab(r_(x0, -20, x1, 1020), -3, 0, 'paint', .28, .2) for x0, x1 in ((-20, 42), (82, 145))]
    return done('grooveseam', P+studs([(x, y) for x in (24, 103) for y in (248, 498, 748)], .7, .22, -.03), 16, 128)

# ---- plain cushion of enamelled steel (a_conpanel7)
def enamelplate():
    setup(8, 32, 1.0); b = plate('b', rect(.3, .3, 63.7, 31.7, .8), -3, 0, 'paint', .55); P = [ground(64, 32, .9), bevel(b, .4, 2, 40)]
    return done('enamelplate', P+studs([(192, 236), (248, 236)], .62, .14, -.03), 64, 32)

# ---- machine cover with a crossed window (encyl7), the engine bends it around tanks
def crosscover():
    setup(8, 128, 128*8/960); W = 960; b = body(128, 128); cut(b, plate('h', r_(238, 208, 722, 416, 3), -2.6, 1, 'dark', -.4)); P = [bevel(b, .3, 1, 40)]
    P += [slab(r_(102, -20, 860, 54, 4), -1, .9, 'paint', .3, .3), slab(f_((-20, 92), (225, 92), (238, 84), (722, 84), (735, 92), (980, 92), (980, 162), (-20, 162)), -1, .5, 'paint', .25, .25), slab(r_(256, 112, 706, 148, 6), .3, .95, 'paint', .16, .18)]
    P += [slab(r_(*r, 3), -1, .55, 'paint', .15, .18) for r in ((232, 178, 372, 200), (384, 178, 582, 200), (594, 178, 728, 200))]
    for m in (0, 1):   # the two beams of the cross
        q = [(238, 208), (300, 208), (722, 380), (722, 416), (662, 416), (238, 244)]; P.append(slab(f_(*(flip(q, W) if m else q)), -2.3, -.35 if m else -.6, 'paint', .15, .2))
    P += [slab(r_(-20, 426, 980, 472), -1, .7, 'paint', .25, .25), slab(r_(390, 432, 585, 466, 4), .5, 1.1, 'paint', .15, .16)]
    left = [(34, 502), (292, 502), (326, 478+24), (326, 640), (328, 772), (60, 772), (34, 748)]; P += [slab(f_(*q), -1, .8, 'paint', .35, .3) for q in (left, flip(left, W))]
    P += [slab(f_((312, 484), (648, 484), (656, 500), (516, 616), (444, 616), (304, 500)), -1, 1.5, 'paint', .4, .3), slab(r_(406, 478, 554, 536, 14), 1, 2.1, 'frame', .25, .22), slab(r_(418, 700, 548, 736, 4), -1, .45, 'frame', .2, .18)]
    P.append(slab(f_((236, 822), (722, 822), (738, 840), (738, 968), (222, 968), (222, 840)), -1, .9, 'paint', .35, .3))
    for m in (0, 1):
        k = lambda x0, y0, x1, y1: (W-x1, y0, W-x0, y1) if m else (x0, y0, x1, y1)
        P += [slab(r_(*k(62, 246, 176, 388), 18), -1, .8, 'paint', .3, .3), slab(r_(*k(98, 252, 138, 286), 6), .6, 1.3, 'steel', .16, .2), slab(r_(*k(78, 430, 156, 466), 3), .5, 1.2, 'frame', .15, .16), slab(r_(*k(16, 16, 44, 120), 3), -1, 1.2, 'steel', .15, .18)]
        cut(P[0], plate('h', r_(*k(42, 838, 212, 936), 4), -1.8, 1, 'dark', -.3)); P += [slab(r_(*k(40, y, 214, y+14)), -2, -.2, 'paint', .14, .16) for y in (856, 884, 912)]
    return done('crosscover', P, 128, 128)
