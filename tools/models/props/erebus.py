# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""New models for the dig sites of Resurrection of Evil: field case and the power cells it carries, lab screen, a door leaf with a window, the two rollers of the ore
crusher, hanging tank, hose elbow of the gondola and a small wall lamp"""
from phobos import *
from silo import wrap

# --- field case: x = away from the lid, the well has room for two cells lying side by side ----------------------------------------------------------------
def field_case():
    base = rr(-18.7, -21.5, 19.6, 21.5, 1.6); body = Hz(base, .6, 12.1, 'paint', 0)
    cut(body, loft('well', [[(x*k+c, y*k2, z) for x, y in rr(-14.7, -18.8, 14.7, 18.8, 1.4)] for z, k, k2, c in ((2.3, .857, .888, .1), (12.1, 1, 1, .65), (14, 1.03, 1.02, .65))], 'dark'), Hz(rr(15.6, -5.3, 24, 5.3, .8), 8.8, 14, 'dark', 0))
    P = [bevel(body, .7, 4, 30)]
    # lining of the well with two shallow cradles, rubber lip, steel corner shoes
    lin_ = loft('lining', [[(x*k+.1, y*k2, z) for x, y in rr(-14.7, -18.8, 14.7, 18.8, 1.4)] for z, k, k2 in ((2.2, .855, .886), (2.75, .86, .888))], 'rubber'); cut(lin_, *[lathe([(.01, -16.9), (6.6, -16.9), (6.6, 16.9), (.01, 16.9)], (x, 0, 9), (0, 1, 0), 'rubber', 0, 64) for x in (-6.3, 6.5)]); P.append(lin_)
    lip = [Vector((x, y, 12.15)) for x, y in rr(-15.2, -19.9, 15.4, 19.9, 1.6)]; P.append(sweep([*lip, lip[0]], .32, 'rubber', n=12))
    for x, sx in ((-18.7, -1), (19.6, 1)):
        for s in (-1, 1):
            c = [(x-sx*5, s*21.1), (x-sx*5, s*21.95), (x-sx*1.2, s*21.95), (x+sx*.4, s*20.4), (x+sx*.4, s*16.6), (x-sx*.5, s*16.6), (x-sx*.5, s*20), (x-sx*1.6, s*21.1)]
            P += [Hz(c, .4, 3.8, 'frame', .25, 3), Hz(c, 9, 11.7, 'frame', .25, 3)]
    for y in (-14, 14): P += [Hz(rr(-14, y-2.2, 14.6, y+2.2, .8), .1, .9, 'rubber', .3, 2)]
    # front: latch plate in its recess, folding handle, two catches
    P += [Wx(rr(-4.6, 9.0, 4.6, 11.6, .6), 15.4, 16.3, 'frame', .2, 2), Wx(rr(-2.7, 8.9, 2.7, 12.6, .7), 16, 17.2, 'steel', .35, 3), Wx(rr(-1.5, 9.6, 1.5, 11, .5), 17, 17.5, 'dark', .15, 2)]
    P += [sweep(smooth([(19.4, -5.6, 5.6), (20.6, -5.6, 5.4), (20.9, -4.9, 4.4), (20.9, 0, 4.2), (20.9, 4.9, 4.4), (20.6, 5.6, 5.4), (19.4, 5.6, 5.6)], 30), .55, 'rubber', n=14)]+[Wx(rr(s*5.6-1.1, 4.4, s*5.6+1.1, 6.9, .4), 19.4, 20.2, 'steel', .25, 2) for s in (-1, 1)]
    for s in (-1, 1): P += [Wx(rr(s*13-2, 6.4, s*13+2, 11.9, .5), 19.4, 20.1, 'frame', .25, 2), Wx(rr(s*13-1.3, 7.4, s*13+1.3, 12.4, .5), 19.9, 20.6, 'steel', .3, 3)]
    # long pressings on the short sides, seam of the two half shells, hinge
    P += [Fy(rr(-10, 5, 11, 8.4, 1.6), *sorted((s*21.3, s*22)), 'paint', .5, 4) for s in (-1, 1)]+[Fy(rr(-5.4, 9.6, -1.4, 11, .3), 21.4, 21.62, 'steel', .05, 1)]
    for s in (-1, 1):
        P += [bevel(cyl('pin', (-17.6, s*11-5.8, 14), (0, 1, 0), 1.25, 11.6, 32, 'steel'), .2, 2), Hz(rr(-18.9, s*11-5.6, -15.6, s*11+5.6, .4), 11.9, 13.6, 'frame', .25, 2)]+[ring_(s*11+d) for d in (-2.9, 0, 2.9)]
    # lid: u up along the lid, w towards the user, turned back by 22 degrees
    M = Matrix(((.927, 0, -.374, -20.1), (0, 1, 0, 0), (.374, 0, .927, 13.6), (0, 0, 0, 1))); W_ = lambda q, w0, w1, m, e=.25, s=2: Wx(q, w0, w1, m, e, s)
    lid = W_(rr(-21.7, 0, 21.7, 36.9, 2), 0, 4.3, 'paint', 0); cut(lid, loft('pocket', [[(w, y, u) for y, u in rr(-a, u0, a, u1, 1)] for w, a, u0, u1 in ((1.7, 15.2, 4.4, 32.4), (4.4, 17.3, 2.1, 33.7), (6, 18, 1.4, 34.4))], 'dark'))
    # inside of the lid: the maker's triangle between two rows of warning bars, all of them thin raised plates on a loose panel
    L = [bevel(lid, .7, 4, 30), W_(rr(-14.6, 5, 14.6, 31.8, 1), 1.5, 2.15, 'paint', .3, 3)]+[bolt((2.1, y, u), (1, 0, 0), .4, .15, 'steel', 'socket') for y in (-13.4, 13.4) for u in (6.2, 30.6)]
    tri = lambda k: [(k*a, 18.2+k*b) for a, b in ((-7.4, -4.4), (-6.2, -6.2), (6.2, -6.2), (7.4, -4.4), (1.5, 6), (-1.5, 6))]
    t = W_(tri(1), 2, 2.32, 'accent', 0); cut(t, W_(tri(.78), 0, 9, 'dark', 0)); L += [bevel(t, .06, 1), W_(ccw([(1.7*math.cos(a), 17.2+1.7*math.sin(a)) for a in np.linspace(0, 2*math.pi, 36, endpoint=False)]), 2, 2.32, 'accent', .06, 1)]
    for s in (-1, 1): L += [W_([(s*11.4-1.4, u), (s*11.4+1.4, u+2.4), (s*11.4+1.4, u+4.6), (s*11.4-1.4, u+2.2)], 2, 2.3, 'accent', .06, 1) for u in (8.4, 13.2, 18, 22.8)]
    L += [W_(rr(-15.6, 16.4, 15.6, 20.4, 1.9), -.55, .5, 'paint', .4, 4)]+[W_(rr(s*9-6, a, s*9+6, a+7, 1.4), -.4, .5, 'paint', .35, 3) for s in (-1, 1) for a in (5, 25)]
    for y in (-19.8, 19.8): L += [W_(rr(y-1.5, 30, y+1.5, 36.2, .6), -.6, .4, 'frame', .25, 2), W_(rr(y-1.5, 1.6, y+1.5, 6, .6), -.6, .4, 'frame', .25, 2)]
    L += [Hz(rr(4.0, -2.2, 5.0, 2.2, .3), 33.9, 36.2, 'steel', .2, 2)]
    # gas strut that holds it open, on one side only
    P += moved(flat(L), M)+[bevel(cyl('strut', (-14.6, 20.4, 12.4), Vector((-9.6, 0, 16.5)), .42, 11.2, 20, 'dark'), .1, 1), bevel(cyl('rod', (-14.6, 20.4, 12.4), Vector((-9.6, 0, 16.5)), .22, 18.6, 16, 'steel'), .05, 1), bevel(cyl('eye', (-14.6, 19.9, 12.3), (0, 1, 0), .7, 1, 24, 'frame'), .1, 1), bevel(cyl('eye', (-23.8, 19.9, 28.3), (0, 1, 0), .7, 1, 24, 'frame'), .1, 1)]
    return join('field_case', flat(P))
def ring_(y): return bevel(cyl('knuckle', (-17.6, y-.22, 14), (0, 1, 0), 1.42, .44, 32, 'dark'), .08, 1)
CASE_ = [((-18.7, -21.6, .4), (19.8, 21.6, 2.4)), ((-18.7, -21.6, 2.4), (-13, 21.6, 12.2)), ((14, -21.6, 2.4), (19.8, 21.6, 12.2)), ((-13, -21.6, 2.4), (14, -17.4, 12.2)), ((-13, 17.4, 2.4), (14, 21.6, 12.2)), ('slab', [(-19.3, 12.3), (-15.3, 13.7), (-29.5, 49.6), (-33.5, 48.1)], -22, 22)]

# --- power cell -------------------------------------------------------------------------------------------------------------------------------------------
def power_cell():
    P = [lathe(soft([(.01, -9.4), (5.7, -9.4), (5.7, 9.4), (.01, 9.4)]), (0, 0, 0), Z, 'frame', .15, 96)]; W_ = lambda q, h0, h1, m, e=.12, s=2: Hz(q, h0, h1, m, e, s)
    for s in (-1, 1):
        cap = [(.01, s*8.6), (5.5, s*8.6), (5.5, s*9), (6.15, s*9.2), (6.2, s*9.6), (6.2, s*14), (6.0, s*14.5), (5.1, s*15.9), (4.8, s*16.2), (4.1, s*16.2), (3.95, s*15.75), (2.7, s*15.75), (2.55, s*16.05), (1.6, s*16.05), (1.45, s*15.7), (.01, s*15.7)]
        P += [lathe(soft(cap if s > 0 else cap[::-1]), (0, 0, 0), Z, 'paint', .08, 96), lathe([(5.4, s*8.2), (6.0, s*8.2), (6.0, s*8.75), (5.4, s*8.75)], (0, 0, 0), Z, 'rubber', .15, 96), lathe([(.01, s*15.5), (1.1, s*15.5), (1.1, s*16.15), (.01, s*16.15)], (0, 0, 0), Z, 'steel', .12, 48)]
    # everything on the round skin is laid out flat first: x runs round the cell (17.9 to half a turn), y up
    F_ = []; h = 17.9
    for k in (0, 1):
        x = k*h-9+4.6; plate_ = W_(rr(x-2.9, -6.7, x+2.9, 6.7, .7), -.3, .34, 'dark', 0); cut(plate_, W_(rr(x-2.2, -6, x+2.2, 6, .5), .12, 3, 'dark', 0)); F_.append(bevel(plate_, .12, 3, 30))
        for z in (-3.9, 0, 3.9): F_ += [W_([(x+a*.77-b*.64, z+a*.64+b*.77) for a, b in rr(-1.9, -.5, 1.9, .5, .49)], 0, .36, 'lamp', .14, 3)]
        x = k*h-9+14
        fr = W_(rr(x-3.3, -6, x+3.3, 6, .3), -.1, .09, 'accent', 0); cut(fr, W_(rr(x-2.9, -5.6, x+2.9, 5.6, .2), -3, 3, 'accent', 0)); F_ += [fr]+[W_([(x+a, 3.2), (x+a+1, 3.2), (x+a+2.2, 5), (x+a+1.2, 5)], -.1, .09, 'accent', 0) for a in (-2.6, -.2)]   # stencilled frame
        for s in (-1, 1):   # clip over the joint between cap and body
            F_ += [W_(rr(x-1.05, min(s*8, s*10.8), x+1.05, max(s*8, s*10.8), .35), .2, .95, 'steel', .2, 3)]; loop = W_(rr(x-1.6, min(s*6.3, s*8.7), x+1.6, max(s*6.3, s*8.7), .7), .05, .62, 'steel', 0); cut(loop, W_(rr(x-.95, min(s*6.95, s*8.1), x+.95, max(s*6.95, s*8.1), .4), -2, 3, 'steel', 0)); F_.append(bevel(loop, .15, 3, 30))
            F_ += [W_(rr(x-7.4-.8, s*10.2-.35, x-7.4+.8, s*10.2+.35, .2), .4, .75, 'dark', .1), W_(rr(x+3-.8, s*10.2-.35, x+3+.8, s*10.2+.35, .2), .4, .75, 'dark', .1)]
    P += wrap(moved(flat(F_), T(0, 20, 0)), [(5.7, -20), (5.7, 20)], 5.7, step=8)
    return join('power_cell', flat(P))
CELL = [('column', [(6.2*math.cos(math.pi*k/4+.39), 6.2*math.sin(math.pi*k/4+.39)) for k in range(8)], -16.2, 16.2)]

# --- lab screen: 20 x 20, picture of the game at y = -1.7 -------------------------------------------------------------------------------------------------
def lab_screen():
    b = Fy(rr(-9.5, -9.4, 9.5, 9.4, .8), -1.3, 1.7, 'frame', 0); cut(b, Fy(rr(-8.3, -8.6, 8.3, 8.6, .3), -5, -.7, 'dark', 0), *[Fy(rr(-6.6+k*1.5, -5.6, -5.8+k*1.5, 5.6, .39), 1.2, 4, 'dark', 0) for k in range(5)]); P = [bevel(b, .3, 3, 30), Fy(rr(-8.4, -8.7, 8.4, 8.7, .3), -1.62, -.5, 'screen', .05, 1)]
    for sx in (-1, 1):
        for sz in (-1, 1):
            c = Fy([(sx*x, sz*z) for x, z in ((8.25, 10.1), (9.3, 10.1), (9.9, 9.4), (9.9, 6), (9.3, 5.4), (8.3, 5.4))], -1.7, 1.7, 'paint', 0); P += [bevel(c, .3, 3, 30), Fy(rr(min(sx*6.9, sx*8.6), min(sz*8.72, sz*10), max(sx*6.9, sx*8.6), max(sz*8.72, sz*10), .3), -1.6, 1.6, 'paint', .2, 2)]
            P += [bolt((sx*9.15, -1.65, sz*8.9), (0, -1, 0), .32, .12, 'steel', 'socket')]
    P += [Fy(rr(x-1.1, 8.75, x+1.1, 9.9, .25), -1.85, .6, 'dark', .2, 2) for x in (-4.4, 4.4)]+[Fy(rr(x-.75, 9.05, x+.75, 9.55, .15), -1.95, -1.8, 'accent', .03, 1) for x in (-4.4, 4.4)]
    P += [bevel(cyl('knob', (6.1-k*1.1, -1.35, -9.0), (0, -1, 0), .27, .35, 20, 'dark'), .06, 1) for k in range(3)]+[bevel(cyl('led', (-6.2, -1.35, -9.0), (0, -1, 0), .16, .2, 14, 'lamp'), .04, 1), Fy(rr(-3.2, -3.2, 3.2, 3.2, .6), 1.4, 1.72, 'paint', .15, 2)]
    return join('ex_gen_monitor_frame', flat(P))
LAB_GUI = [('textures/common/entitygui', (-8.2, -1.7, -8.5), (8.2, -1.7, -8.5), (8.2, -1.7, 8.5), (-8.2, -1.7, 8.5), (0, 0), (1, 0), (1, 1), (0, 1))]

# --- door leaf with a window, lock tongue on the left; both faces ------------------------------------------------------------------------------------------
EDGE = [(-28.6, .2), (44, .2), (44, 111.9), (-28.6, 111.9), (-28.6, 64.1), (-19.2, 56.1), (-19.2, 40.4), (-28.6, 32.8)]
PANE = [(-13.5, 16.4), (21.8, 16.4), (21.8, 93.4), (-14.4, 93.4), (-14.4, 68.2), (-5.9, 60.4), (-5.9, 31.4), (-13.5, 26.1)]
def lab_door():
    d = Wx(EDGE, -1.45, 1.45, 'paint', 0); cut(d, Wx(PANE, -9, 9, 'dark', 0)); P = [bevel(d, .45, 3, 25)]; rim_ = [(-19.6, 14), (-15.6, 9.6), (25.6, 9.6), (28.8, 13), (28.8, 95), (24.8, 99.4), (-15, 99.4), (-19.8, 95), (-19.8, 66.2), (-11.3, 58.4), (-11.3, 34), (-19.6, 28)]
    for s in (-1, 1):
        x = lambda a, b: sorted((s*a, s*b)); k = Wx(rim_, *x(1.2, 1.95), 'frame', 0); cut(k, Wx(inset(ccw(PANE), -1.4), -9, 9, 'dark', 0)); P.append(bevel(k, .3, 3, 30)); g = Wx(inset(ccw(PANE), -1.7), *x(.6, 1.7), 'rubber', 0); cut(g, Wx(inset(ccw(PANE), .15), -9, 9, 'rubber', 0)); P.append(bevel(g, .2, 2, 30))
        # three clamps that hold the window, bolt housing beside them, lamp slot over the window
        P += [Wx([(24.6, z-2), (32.6, z-1.2), (32.6, z+1.8), (24.6, z+2.6)], *x(1.3, 2.3), 'steel', .3, 3) for z in (27.4, 55, 81)]
        P += [Wx(rr(35.6, 25.4, 40.4, 84, 1.8), *x(1.2, 1.7), 'dark', .3, 2), Wx(rr(36, 36.4, 40, 73, .8), *x(1.4, 2.25), 'dark', .4, 4)]+[Wx(rr(36.2, a, 39.8, b, 1.3), *x(1.4, 2.15), 'steel', .4, 4) for a, b in ((26, 36), (73.6, 83.4))]+[Wx(rr(35.7, z, 40.3, z+1.3, .3), *x(1.5, 2.3), 'steel', .2, 2) for z in (43.6, 60)]
        P += [Wx(rr(1.2, 101.4, 10.8, 104.8, .8), *x(1.2, 1.75), 'frame', .2, 2), Wx(rr(2, 102.1, 10, 104.1, .5), *x(1.5, 1.9), 'lamp', .12, 2)]
        P += [Wx(rr(-17.4, 45.4, -14.4, 51.6, .4), *x(1.2, 1.9), 'accent', .2, 2), Wx(rr(-16.7, 47.4, -15.1, 49.8, .4), *x(1.7, 2.15), 'dark', .2, 2), Wx(rr(5.4, 3.4, 11, 7.6, .4), *x(1.3, 1.8), 'dark', .2, 2)]
        P += [bolt((s*1.42, y, z), (s, 0, 0), .5, .2, 'steel', 'socket') for y, z in ((33.6, 92.6), (40.2, 92.6), (33.6, 98.6), (40.2, 98.6), (33.6, 11), (40.2, 11), (33.6, 17), (40.2, 17))]
        P += [Wx([(y, z), (y+2.6, z), (y+4, z+1.4), (y+1.4, z+1.4)], *x(1.9, 1.99), 'accent', .02, 1) for z in (12, 95.8) for y in (-12, -4, 4, 12, 19.6)]
    P += [Wx(rr(-20.2, 42.2, -18.6, 54.4, .5), -1.0, 1.0, 'steel', .25, 2)]
    return join('techdoor_window3', flat(P))
LAB_DOOR = [((-2, 22, 0), (2, 44, 112)), ((-2, -28.6, 0), (2, 22, 16)), ((-2, -28.6, 93), (2, 22, 112)), ((-2, -28.6, 64), (2, -14, 93)), ((-2, -19, 32), (2, -6, 64)), ((-2, -28.6, 16), (2, -13.5, 32))]

# --- ore crusher: wheel with eight picks and the grooved roller that they run in --------------------------------------------------------------------------------
def wheel(prof, m, e=.8, n=128): return lathe(soft(prof), (0, 0, 0), (0, 1, 0), m, e, n)
def crusher_wheel():
    P = [wheel([(21, -13), (24.4, -14.5), (25.3, -14.5), (28, -14.5), (29, -14.3), (33.2, -13.5), (34.2, -13.3), (36, -8.3), (36, 8.3), (34.2, 13.3), (33.2, 13.5), (29, 14.3), (28, 14.5), (25.3, 14.5), (24.4, 14.5), (21, 13)], 'paint', .5)]+[wheel([(33, s*9.6), (36.1, s*9.6), (35.4, s*11.8), (33, s*11.8)], 'accent', .3) for s in (-1, 1)]; P += [wheel([(20.4, -11.6), (22.6, -11.6), (22.6, 11.6), (20.4, 11.6)], 'steel', .5)]; rnd = random.Random(5)
    for i in range(8):
        M = R(-(i*45+17.5), 'Y'); Q = []; box = lambda pts, y0, y1, m, e=.4, s=3: Fy(pts, y0, y1, m, e, s)
        # holder welded to the rim, hooked pick with a hard metal tip; every tip is worn a little differently
        w = rnd.uniform(-.8, .5); Q += [box([(33.6, -8.6), (37.4, -7.6), (39.6, 1.6), (38.6, 4.8), (33.6, 7.6)], -7.6, 7.6, 'frame', .8)]
        Q += [bevel(loft('pick', [[(35, -6, -5.4), (35, 6, -5.4), (35, 5.4, 5.6), (35, -5.4, 5.6)], [(40, -4.9, -2.6), (40, 4.9, -2.6), (40, 4.4, 4.6), (40, -4.4, 4.6)], [(43.2+w*.4, -3.8, .6), (43.2+w*.4, 3.4, .6), (45.6+w, 3.2, 3.9), (45.6+w, -3.8, 3.9)]], 'steel'), .5, 3, 25)]
        Q += [bolt((36.4, s*7.4, -1), (0, s, 0), 1.5, .9, 'steel', 'hex') for s in (-1, 1)]
        P += moved(flat(Q), M)
    # side faces: a groove, four inspection covers and grease nipples
    for s in (-1, 1):
        P += [wheel([(29.6, s*13.2), (30.7, s*13.2), (30.7, s*14.35), (29.6, s*14.35)], 'dark', .15)]
        for i in range(4): P += moved([bolt((26.3, s*14.4, dz), (0, s, 0), 1, .8, 'steel', 'hex') for dz in (-2.4, 2.4)], R(i*90+31, 'Y'))
    return join('grinder_1', flat(P))
def crusher_roller():
    P = [wheel([(21, -13), (24.7, -14.9), (25.6, -14.9), (31.2, -14.9), (32.4, -14.4), (33, -13.4), (32.2, -9), (31.7, -5.2), (30.4, -3.9), (27.6, -1), (27.6, 1), (30.4, 3.9), (31.7, 5.2), (32.2, 9), (33, 13.4), (32.4, 14.4), (31.2, 14.9), (25.6, 14.9), (24.7, 14.9), (21, 13)], 'paint', .5), wheel([(20.4, -11.6), (22.6, -11.6), (22.6, 11.6), (20.4, 11.6)], 'steel', .5), wheel([(27, -1.4), (28.1, -1.4), (28.1, 1.4), (27, 1.4)], 'steel', .3)]+[wheel([(31, s*12.7), (33.35, s*12.7), (33.3, s*14), (31, s*14)], 'accent', .3) for s in (-1, 1)]
    for s in (-1, 1):
        for i in range(24): P += moved([bevel(loft('rib', [[(31, s*6.4, -1.1), (31, s*12.6, -1.1), (31, s*12.6, 1.1), (31, s*6.4, 1.1)][::s], [(33.2, s*7, -.6), (33.6, s*12, -.6), (33.6, s*12, .6), (33.2, s*7, .6)][::s]], 'steel'), .3, 2, 25)], R(i*15+(7.5 if s > 0 else 0), 'Y'))
        for i in range(3): P += moved([bolt((27, s*14.8, dz), (0, s, 0), 1, .8, 'steel', 'hex') for dz in (-4.4, 0, 4.4)], R(i*120+20, 'Y'))
    return join('grinder_2', flat(P))
def drum(r): return [('slab', [(r*math.cos(a), r*math.sin(a)) for a in np.linspace(0, 2*np.pi, 12, endpoint=False)], -14.5, 14.5)]
WHEEL, ROLLER = drum(40), drum(33)

# --- tank under a ceiling: x = 0, y = -6 is its axis, two pipes come down beside it and enter through a saddle at the back ----------------------------------------
def hung_tank():
    P = []; at = lambda parts: moved(flat(parts), T(0, -6, 0)); dome_ = [(40*math.cos(a), -136-24*math.sin(a)) for a in np.linspace(0, math.pi/2-.02, 14)]
    P += at([lathe([(.01, -160)]+dome_[::-1]+[(40, 160), (.01, 160)], (0, 0, 0), Z, 'paint', 0, 160)])
    # hoops where the shell plates meet, a drain at the bottom, a ladder of three weld seams down one side
    for z in (118, 20, -82): P += at([lathe([(39.4, z-3.4), (41.1, z-3.4), (41.1, z+3.4), (39.4, z+3.4)], (0, 0, 0), Z, 'frame', .5, 160)])
    P += at([lathe([(39, -137.6), (40.7, -137.6), (41, -136), (40.7, -134.4), (39, -134.4)], (0, 0, 0), Z, 'paint', .3, 160), lathe([(.01, -163.4), (4.6, -163.4), (4.6, -161.4), (7.4, -161.4), (7.4, -159.4), (3, -157), (.01, -157)], (0, 0, 0), Z, 'steel', .3, 48)])
    F_ = []
    for z, a in ((118, 0), (20, 0), (-82, 0)): F_ += [Hz(rr(a-3.4, z-5, a+3.4, z+5, .8), .4, 3.2, 'frame', .5, 3), bolt((a, z-2.5, 3), Z, 1.1, .8, 'steel', 'hex'), bolt((a, z+2.5, 3), Z, 1.1, .8, 'steel', 'hex')]
    F_ += [Hz(rr(-41, 23, -40.4, 115, .29), -.2, .34, 'paint', .12, 2), Hz(rr(30, -79, 30.6, 17, .29), -.2, .34, 'paint', .12, 2), Hz(rr(-62, -132, -61.4, -85, .29), -.2, .34, 'paint', .12, 2)]
    # inspection cover with its bolts and a plate, on the side towards the room
    F_ += [Hz(ccw([(18+11*math.cos(t), -26+11*math.sin(t)) for t in np.linspace(0, 2*math.pi, 72, endpoint=False)]), -.3, 1.6, 'frame', .4, 3), Hz(ccw([(18+8.6*math.cos(t), -26+8.6*math.sin(t)) for t in np.linspace(0, 2*math.pi, 72, endpoint=False)]), 1.2, 2.9, 'paint', .6, 4)]+[bolt((18+9.8*math.cos(t), -26+9.8*math.sin(t), 1.5), Z, .75, .6, 'steel', 'hex') for t in np.linspace(.2, 2*math.pi+.2, 10, endpoint=False)]+[Hz(rr(11, -8, 24, -1.6, .6), -.2, .5, 'steel', .12, 1)]
    P += at(moved(wrap(moved(flat(F_), T(0, 140, 0)), [(40, -140), (40, 160)], 40, step=4), R(-62, 'Z')))
    # saddle at the back with two flanges
    for z0, z1, c in ((-124, -77, -100), (-75, -28, -52)):
        o = loft('saddle', [[(x, y, z) for x, z in rr(-a, z0+d, a, z1-d, 3)] for y, a, d in ((26, 25, -1), (30.8, 23, 0), (35, 15, 7))], 'frame'); P.append(bevel(o, .8, 3, 30))
        P += [lathe([(.01, 33), (11.4, 33), (11.4, 41), (14, 41), (14, 43.6), (10.4, 43.6), (10.4, 46), (.01, 46)], (0, 0, c), (0, 1, 0), 'frame', .4, 72)]+[bolt((12.4*math.cos(t), 43.5, c+12.4*math.sin(t)), (0, 1, 0), .8, .7, 'steel', 'hex') for t in np.linspace(.3, 2*math.pi+.3, 8, endpoint=False)]
    # the two pipes, their collars and the brackets that carry them
    A = smooth([(-47, -3, 160), (-47, -3, 60), (-47, -3, -60), (-47, -2.4, -74), (-46.6, 1.6, -86), (-46.2, 9, -92.4), (-45.2, 20, -93.6), (-41, 29.6, -93.8), (-33, 34.6, -93.9), (-22, 35.4, -94)], 72); B = smooth([(-47, 11, 160), (-47, 11, 80), (-47, 11, -22), (-46.8, 11.8, -34), (-46.6, 15, -41.4), (-46, 21, -45.4), (-42.6, 29.6, -46), (-34, 34.8, -46), (-22, 35.4, -46)], 72)
    P += [sweep(q, 2.9, 'dark', n=32) for q in (A, B)]
    for y in (-3, 11): P += [lathe([(2.6, z-1.6), (3.9, z-1.6), (3.9, z+1.6), (2.6, z+1.6)], (-47, y, 0), Z, 'steel', .35, 40) for z in (140, 52, 47.6, -30 if y > 0 else -56)]
    for z in (96, -8): P += [Hz(rr(-48.6, -7.4, -44.8, 15.4, 1), z-2, z+2, 'frame', .5, 3), Hz(rr(-46, -4, -37, 11, .8), z-1.4, z+1.4, 'frame', .4, 2)]+[bolt((-48.5, y, z), (-1, 0, 0), .8, .6, 'steel', 'hex') for y in (-6, 4, 14)]
    P += [lathe([(2.6, 0), (4.2, 0), (4.2, 2.6), (2.6, 2.6)], (-24.4, 35.3, c), (-1, 0, 0), 'steel', .35, 40) for c in (-94, -46)]
    return join('ceilingtank', flat(P))
TANK = [('column', [(40*math.cos(a), -6+40*math.sin(a)) for a in np.linspace(0, 2*np.pi, 10, endpoint=False)], -148, 160), ('column', [(24*math.cos(a), -6+24*math.sin(a)) for a in np.linspace(0, 2*np.pi, 8, endpoint=False)], -160, -148), ((-50.4, -6, -76), (-44, 14, 160)), ((-26, 28, -124), (26, 46, -28))]

# --- hose elbow on the gondola and the small wall lamp --------------------------------------------------------------------------------------------------------
def hose():
    q = smooth([(18.2, 0, 142.7), (21.6, 0, 142.75), (24.1, 0, 141.9), (29.3, 0, 136.4), (32.4, 0, 131.2), (34, 0, 127), (34.1, 0, 124.6), (32.8, 0, 123.4), (30, 0, 123.4)], 64); P = [sweep(q, 1.05, 'rubber', n=20)]
    P += [bevel(cyl('ferrule', c, Vector(d), r, h, 32, m), .12, 2) for c, d, r, h, m in (((18.2, 0, 142.7), (1, 0, 0), 1.5, 3.1, 'steel'), ((30, 0, 123.4), (1, 0, 0), 1.4, 1.9, 'steel'))]+[bevel(cyl('nut', (18.9, 0, 142.7), (1, 0, 0), 1.75, 1.2, 6, 'frame'), .15, 2)]
    for k in (.3, .42, .54, .66): i = int(k*len(q)); d = (q[i+1]-q[i]).normalized(); P.append(bevel(cyl('sleeve', q[i], d, 1.3, .55, 28, 'frame'), .1, 2))
    return join('gon_pipe_1', flat(P))
HOSE = [((18.2, -1.5, 121.9), (35.3, 1.5, 144.2))]
def wall_lamp():
    prof = [(4, 24), (-4, 24), (-4, 8), (-3.4, 7.4), (3.4, .6), (4, 0)]; b = Wx(prof, -31.4, 31.4, 'paint', 0); cut(b, Fy(rr(-26.6, 11.2, 26.6, 21.6, 1.6), -9, -3.3, 'dark', 0)); P = [bevel(b, .35, 3, 25), Fy(rr(-25.6, 12.2, 25.6, 20.6, 1.2), -3.75, -3, 'paint', .4, 3)]
    P += [Wx([(4.2, 24.2), (-4.3, 24.2), (-4.3, 7.8), (4.2, -.2)], *sorted((s*30.2, s*32)), 'frame', .4, 3) for s in (-1, 1)]
    # frame of the lens along the slanted underside
    n = Vector((0, -.7071, -.7071)); M = Matrix(((1, 0, 0, 0), (0, .7071, -.7071, 0), (0, -.7071, -.7071, 4), (0, 0, 0, 1)))
    L = Hz(rr(-30.6, -5.5, 30.6, 5.5, .8), -.4, .42, 'frame', 0); cut(L, Hz(rr(-28.4, -4.1, 28.4, 4.1, .6), -3, 3, 'frame', 0)); P += moved([bevel(L, .15, 2, 30)], M)
    P += [bolt((x, -4, 22.8), (0, -1, 0), .45, .2, 'steel', 'socket') for x in (-28.4, 28.4)]+[bolt((x, -4, 9.6), (0, -1, 0), .45, .2, 'steel', 'socket') for x in (-28.4, 28.4)]+[Fy(rr(17.6, 13.8, 22.6, 16, .3), -3.95, -3.6, 'steel', .06, 1), bevel(cyl('gland', (-22, 1, 23.6), Z, 1.3, 1.7, 28, 'dark'), .2, 2)]
    P += [Fy([(x, 14), (x+.9, 14), (x+2.3, 18.8), (x+1.4, 18.8)], -3.95, -3.5, 'dark', .1, 1) for x in (-23, -20.6, -18.2, -15.8)]+[Wx(rr(-2.6, 13, 2.6, 19, .6), -32.4, -31.6, 'frame', .3, 2), bevel(cyl('plug', (-32.2, 0, 16), (-1, 0, 0), 1.5, 1.1, 24, 'dark'), .2, 2)]
    return join('small_wall_fixture1', flat(P))
def lamp_glass():
    f = lambda x, t: (x, 4-8*t-.12, 8*t-.12)
    return [('textures/base_light/striplight3_break', f(-29, .06), f(29, .06), f(29, .94), f(-29, .94), (.047, .06), (.953, .06), (.953, .94), (.047, .94)), ('textures/sfx/flare_cv', (-15.2, .5, .6), (15.2, .5, .6), (15.2, -3.3, 4.3), (-15.2, -3.3, 4.3), (0, 0), (1, 0), (1, 1), (0, 1))]
LAMP_ = [((-32, -4, 8), (32, 4, 24)), ((-32, 0, 3.6), (32, 4, 8))]
