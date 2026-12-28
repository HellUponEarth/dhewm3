# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Steel structure of Mars City's hangar: girders, the upright support, the posts on the pillars, edge strips, stair treads.

Girders and supports follow walls.py: rim at x = 0, the web lies deep behind it, so that the flat picture becomes a real
I-section. A full stiffener stands where one copy of the picture meets the next and closes the recess there.
Treads lie: x is up, y runs along the step, z from its front edge to its back (WallPanels.h, keyword "step")."""
from kit import *
from walls import *
import random
W_, D_ = 2.0, -4.6                     # drawing points to a unit, depth of the web

def across(prof, x0, x1, h, mat, w=0):
    """profile of (depth, drawing y) drawn along the beam"""
    o = loft('across', [[(d, x/W_, h-y/W_) for d, y in prof] for x in (x0, x1)], mat); return bevel(o, w, 1) if w else o
def flange(h, y0, sgn, wide, L):
    """rim at y0, wide drawing points thick, with a rolled fillet towards the web"""
    y = lambda k: y0+sgn*k
    return across([(-9, y(-8)), (0, y(-8)), (0, y(wide*.62)), (-.12, y(wide*.7)), (-.5, y(wide*.76)), (-2.9, y(wide*.86)), (-3.8, y(wide)), (-4.3, y(wide*1.22)), (D_-.02, y(wide*1.6)), (-9, y(wide*1.6))], -12, L+12, h, 'frame')
def weld(pts, x, r=.16):
    """bead along drawing points, a little uneven like a weld by hand"""
    rnd = random.Random(len(pts)+int(pts[0][0]*7)); P = []
    for a, b in zip(pts, pts[1:]):
        n = max(1, int(math.dist(a, b)/9)); P += [(a[0]+(b[0]-a[0])*k/n, a[1]+(b[1]-a[1])*k/n) for k in range(n)]
    P.append(pts[-1]); return loft('weld', [[(x+r*(.8+.35*rnd.random())*math.cos(t), px/W_+(r*math.sin(t) if abs(P[-1][1]-P[0][1]) > abs(P[-1][0]-P[0][0]) else 0), H0-py/W_+(0 if abs(P[-1][1]-P[0][1]) > abs(P[-1][0]-P[0][0]) else r*math.sin(t))) for t in (0, 1.05, 2.09, 3.14, 4.19, 5.24)] for px, py in P], 'steel')
def rib(px, y0, y1, h, half, front=-.3, clip=5):
    """stiffener from flange to flange, corners cut free of the fillets"""
    prof = [(-9, y0), (front-.9, y0), (front, y0+clip*.4), (front, y1-clip*.4), (front-.9, y1), (-9, y1)]
    return across(prof, px-half, px+half, h, 'paint', .12)

def girder4():
    global H0
    scale(W_, 32); h = H0 = 32; L = 256; P = [flange(h, 0, 1, 9, L), flange(h, 64, -1, 9, L), slab(R(-12, -8, L+12, 72), -9, D_, 'paint', w=0)]
    for px in (0, L):
        P += [rib(px, 6, 58, h, 1.5), slab(poly((px-15, 24), (px-9, 17), (px+9, 17), (px+15, 24), (px+15, 40), (px+9, 47), (px-9, 47), (px-15, 40)), -6, D_+.55, 'paint', .1, .1)]
        P += [weld([(px+s*2, 14), (px+s*2, 50)], D_+.6) for s in (-1, 1)]; P += [bolt(px+s*11, y, D_+.55, .42, .3) for s in (-1, 1) for y in (24, 40)]
    P.append(slab(poly((43, 32), (52, 16.5), (199, 16.5), (208, 32), (199, 47.5), (52, 47.5)), -6, D_+.5, 'paint', .15, .14)); P.append(slab(poly((57, 32), (63, 21), (188, 21), (194, 32), (188, 43), (63, 43)), -6, D_+.62, 'paint', 0, .06))
    P += bolts((57, 90, 126, 162, 194), (18.9, 45.1), D_+.5, .34, .24); P += [bolt(x, 32, D_+.5, .4, .28) for x in (50, 201)]
    for a in (72, 176): P += [slab(R(a, 25, a+10, 39, 1), D_+.3, D_+.95, 'frame', w=.08)]
    # short gussets hold the flanges between the stiffeners
    for px in (30, 222): P += [across([(-6, 8), (-.7, 7), (-1.0, 10), (D_+.1, 21), (-6, 21)], px-1, px+1, h, 'paint'), across([(-6, 56), (-.7, 57), (-1.0, 54), (D_+.1, 43), (-6, 43)], px-1, px+1, h, 'paint')]
    for px in (18, 64, 110, 146, 192, 238): P += [bolt(px, y, 0, .5, .32) for y in (3, 61)]
    o = done('girder4', P, 128, 32)
    return o

def support5():
    global H0
    scale(W_, 64); h = H0 = 64; L = 256; P = [flange(h, 0, 1, 11, L), flange(h, 128, -1, 11, L), slab(R(-12, -8, L+12, 136), -9, D_, 'paint', w=0)]
    for px in (0, L):
        P += [rib(px, 7, 121, h, 1.7), slab(poly((px-30, 42), (px-20, 32), (px+20, 32), (px+30, 42), (px+30, 86), (px+20, 96), (px-20, 96), (px-30, 86)), -6, D_+.6, 'paint', .12, .14)]
        P += [weld([(px+s*2.4, 16), (px+s*2.4, 112)], D_+.65) for s in (-1, 1)]; P += [bolt(px+s*22, y, D_+.6, .5, .34) for s in (-1, 1) for y in (42, 86)]
    # cover plate with the hatch and the punched field
    c = plate('cover', R(64, 26, 192, 102, 3), -6, D_+1.1, 'frame', .12); hole(c, R(74, 36, 112, 92, 2), .55, 'dark', D_+1.1)
    for i in range(7):
        for j in range(6): cut(c, cyl('h', (-7, *p2(126+i*9.2, 38.5+j*10.2)), X, 1.25, 8, 8, 'dark'))
    P.append(bevel(c, .1, 1, 40)); P.append(slab(R(76, 38, 110, 90, 1.5), -6, D_+.95, 'paint', .06, .1)); P += [slab(R(84, y, 102, y+5, 1), -5, D_+1.35, 'steel', w=.08) for y in (46, 77)]
    P += bolts((68.5, 187.5), (31, 48, 64, 80, 97), D_+1.1, .42, .28); P += bolts((118,), (31, 97), D_+1.1, .42, .28)
    # angle irons along the web and ties between them
    for y in (20, 108): P += [across([(-6, y-3), (D_+1.6, y-3), (D_+1.6, y-1.8), (D_+.5, y-1.2), (D_+.5, y+3), (-6, y+3)], -12, L+12, h, 'paint')]; P += [bolt(px, y+1, D_+.5, .36, .24) for px in (44, 128, 212)]
    for px in (46, 210): P += [slab(R(px-5, 26, px+5, 102), -6, D_+.45, 'paint', w=.08), rib(px, 8, 24, h, 1, -1.6), rib(px, 104, 120, h, 1, -1.6)]
    for px in (18, 64, 110, 146, 192, 238): P += [bolt(px, y, 0, .55, .36) for y in (3.4, 124.6)]
    return done('support5', P, 128, 64)

def post20():
    scale(W_, 128); H = 128; P = []
    b = body(32); hole(b, R(7, 14, 58, 250, 3), 1.7, 'dark')
    for y in (4, 252): grv(b, -8, y-1, 72, y+1, .4)
    for x in (3.2, 61.2): grv(b, x-.6, 14, x+.6, 250, .4)
    P.append(bevel(b, .16, 1, 28))
    d = plate('door', R(9, 16, 56, 122, 3), -4, -.35, 'paint', .15); hole(d, R(20, 22, 46, 41, 3), 1.4, 'dark', -.35); hole(d, R(12, 73, 53, 103, 5), .7, 'frame', -.35); P.append(bevel(d, .16, 1, 28))
    P += [slab(R(23, 25, 43, 30, 1), -2, -.3, 'steel', w=.1), slab(R(14.5, 75.5, 50.5, 100.5, 4), -1.6, -.7, 'frame', w=.1), slab(poly((28, 88), (37.5, 82), (37.5, 94)), -1.2, -.42, 'accent', w=.05)]
    P += [slab(R(x, 79, x+4, 97, 1), -1.2, -.4, 'steel', w=.08) for x in (17, 44)]
    for y in (110, 114, 118): P.append(slab(R(13, y-1.1, 52, y+1.1, .8), -1, -.1, 'paint', w=.07))
    b = plate('box', R(9, 128, 56, 218, 4), -4, .1, 'paint', .2); hole(b, R(19, 137, 45, 160, 2), .8, 'dark', .1); hole(b, R(44, 164, 52, 184, 1.5), 1.6, 'dark', .1); hole(b, R(13, 186, 41, 206, 2), .5, 'paint', .1); P.append(bevel(b, .18, 1, 28))
    P += [slab(R(21, 139, 43, 158, 1.5), -1.4, -.1, 'accent', w=.1), slab(R(46, 168, 50, 180, 1), -2, .0, 'steel', w=.1)]+[slab(R(15, y-1.2, 39, y+1.2, .8), -1, .0, 'paint', w=.06) for y in (190, 196, 202)]
    P += bolts((12, 53), (132, 162, 214), .1, .42, .26); P += bolts((12.5, 52.5), (20, 68, 119), -.35, .4, .24)
    P += [bevel(hp(124.7, 2.4, 6, 59, -.6, 'steel', 14), .08, 1)]+[slab(R(x, 121, x+5, 128.5, 1), -2, .3, 'frame', w=.1) for x in (13, 47)]
    P += [slab(R(10, y0, 55, y0+13, 2), -4, -.4, 'paint', .1, .12) for y0 in (222, 236)]; P += bolts((15, 50), (228.5, 242.5), -.4, .36, .22)
    P += bolts((3.2, 61.2), (9, 247), 0, .36, .24); P += [slab(R(x, y, x+4.6, y+12, 1), -1, .3, 'steel', w=.08) for x in (.9, 58.8) for y in (60, 146, 196)]
    return done('post20', P, 32, 128)

def edge3():
    """edge strip: two halves of four units, either may stand alone"""
    global H0
    scale(W_, 8); h = H0 = 8; L = 256; P = []
    for y in (0, 8):
        P.append(across([(-.9, y-(8 if y == 0 else 0)), (0, y-(8 if y == 0 else 0)), (0, y+1.5), (-.38, y+2.2), (-.38, y+5.8), (0, y+6.5), (0, y+(8 if y == 0 else 16)), (-.9, y+(8 if y == 0 else 16))], -12, L+12, h, 'paint', .05))
        P += [cyl('rivet', (-.4, *p2(x, y+4)), X, .5, .3, 9, 'steel', .32) for x in range(8, 256, 16)]
        for x in (0, 128, 256): P.append(slab(R(x-7, y+1.9, x+7, y+6.1), -1, -.16, 'frame', w=.06))
        P += [cyl('rivet', (-.18, *p2(x+k, y+4)), X, .42, .26, 6, 'steel', .4) for x in (0, 128, 256) for k in (-4.4, 4.4)]
    return done('edge3', P, 128, 8)

def tread(w, d):
    """one step: folded plate with raised lozenges, serrated nosing, end plates and the angles it is bolted to"""
    P = []; r = lambda y0, z0, y1, z1, c=0: rect(y0, z0, y1, z1, c)
    b = plate('pan', r(-.05, .1, w+.05, d), -.42, 0.0, 'paint'); P.append(bevel(b, .08, 1, 28))
    # nosing: rolled front lip, three teeth on top, worn bright
    prof = [(-2.3, -.2), (-.35, -.2), (-.02, -.06), (.14, .15), (.16, .5), (.02, .62), (.16, .74), (.16, 1.04), (.02, 1.16), (.16, 1.28), (.16, 1.58), (0, 1.72), (-.3, 1.72), (-.3, .25), (-2.3, .25)]
    P.append(loft('nose', [[(x, y, z) for x, z in prof] for y in (-.05, w+.05)], 'steel'))
    P.append(loft('lip', [[(x, y, z) for x, z in ((-2.42, -.22), (-2.12, -.32), (-2.12, .1), (-2.42, .1))] for y in (-.05, w+.05)], 'frame'))
    e = 5.2                            # end plates carry the bolts, the lozenges lie between them
    for m in (0, 1):
        f = (lambda y: w-y) if m else (lambda y: y); q = lambda y0, z0, y1, z1, c=0: r(min(f(y0), f(y1)), z0, max(f(y0), f(y1)), z1, c)
        P.append(bevel(plate('end', q(.5, 2.3, e-.7, d-.5, .7), -.2, .26, 'frame'), .08, 1)); P += [cyl('bolt', (.24, f(2.4), z), X, .52, .26, 6, 'steel', .44) for z in (3.6, d-1.9)]
        P.append(bevel(plate('mark', q(1.5, d*.5-.75+.3, 3.3, d*.5+.75+.3, .2), .2, .36, 'accent'), .05, 1))
        P.append(plate('cheek', q(-.05, .1, .3, d), -2.1, -.05, 'frame'))
        P.append(loft('angle', [[(-2.2, f(.3), 1.2), (-.3, f(.3), 1.2), (-.3, f(2.6), 1.2), (-.7, f(2.6), 1.2), (-.7, f(.7), 1.2), (-2.2, f(.7), 1.2)], [(-2.2, f(.3), d-.8), (-.3, f(.3), d-.8), (-.3, f(2.6), d-.8), (-.7, f(2.6), d-.8), (-.7, f(.7), d-.8), (-2.2, f(.7), d-.8)]], 'frame'))
    P.append(bevel(plate('rim', r(e-.25, 2.2, w-e+.25, d-.45, .4), -.2, .1, 'paint'), .06, 1)); cut(P[-1], plate('g', r(e+.25, 2.7, w-e-.25, d-.95, .2), .03, 1, 'paint'))
    n, step = 0, 1.62; rows = int((d-.95-2.7-.5)/step); z0 = 2.7+((d-.95-2.7)-(rows-1)*step)/2 if rows > 1 else (d+1.75)/2; cols = int((w-2*e-1.0)/step); y0 = w/2-(cols-1)*step/2
    for j in range(rows):
        for i in range(cols):
            a = math.pi/4*(1 if (i+j) % 2 else -1); u, v = Vector((0, math.cos(a), math.sin(a))), Vector((0, -math.sin(a), math.cos(a))); c = Vector((.02, y0+i*step, z0+j*step))
            low = [c+u*.72, c+u*.3+v*.2, c-u*.3+v*.2, c-u*.72, c-u*.3-v*.2, c+u*.3-v*.2]; top = [c+(p-c)*.62+Vector((.17, 0, 0)) for p in low]; P.append(loft('loz', [low, top], 'steel'))
    return P
def step_(name, w, d):
    global H0
    o = join(name, tread(w, d)); print('INFO buried', cull_hidden(o, 60, 14, mirrored=False)); return o
def step56(): return step_('step56', 56, 12)
def step76(): return step_('step76', 76, 12)
def step64(): return step_('step64', 64, 16)
def step96(): return step_('step96', 96, 16)
def step128(): return step_('step128', 128, 16)
