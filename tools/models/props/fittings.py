# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Desk console with a monitor, standing Recycling screen, girder and pipe of the crane hall, office cubicles, big chain, biohazard cage,
server drawers, cave arch, laboratory fridge, ring binder, horn."""
from works import *
from kit import *
from office import slab, frame_at
import consoles as C
import numpy as np
from skin import fbm

UV4 = ((0, 0), (1, 0), (1, 1), (0, 1)); GUI = 'textures/common/entitygui'

# ---- Communications: console 5 with a monitor on an arm instead of its big panel ----
MON = [(-28.1, -6, 54), (-4, .5, 54), (-4.8, 3.5, 71.7), (-28.9, -3, 71.7)]
def console6():
    R = C.straight(C.CUTOUT); w = C.straight(((-32, -12), (32, -12))); d, l, m = [C.face(*w, p) for p in ('desk', 'low', 'main')]; P = C.shell(R, w); at = lambda x, y, z=.3: T_((x, y, z))
    P += C.lay(m, 14, 11.2, [slab('panel', rr(-16.4, -8.8, 16.4, 8.8, 2), -.3, .5, 'paint', .2, 3)]+C.corners(33, 17.6, .5, .36)+moved(C.readout(12, 9, 17, 8), at(-7, 2.4, .45))+moved(C.keys(12, 5, 7, 3, 5), at(8, 4.6, .45))+moved(C.toggles(12, 3, 6), at(8, -.6, .45))+moved(C.faders(28, 4.4, 12), at(0, -5.6, .45)))
    P += C.lay(m, -19, 11.2, [slab('panel', rr(-10.6, -8.8, 10.6, 8.8, 1.4), -.3, .4, 'frame', .2, 3)]+C.corners(21.4, 17.6, .4, .36)+[slab('rib', rr(-8+i*2.4, -6, -6.6+i*2.4, 6, .5, 3), .3, .7, 'dark', .1, 2) for i in range(7)])
    P += C.lay(l, -20, 4.4, C.faders(17, 5.6, 9))+C.lay(l, 0, 4.4, C.keys(18, 5.2, 11, 3, 22, .3))+C.lay(l, 20, 4.4, C.toggles(17, 5.6, 8))+C.lay(d, 2, 4.2, C.keys(27, 6.4, 15, 4, 32))+C.lay(d, -23.4, 3.9, C.knobs(13, 6.2, 4, 2))+C.lay(d, 24.4, 3.9, C.keys(12.4, 6.2, 5, 4, 41, .3))
    # light plates on the sides and on the back, held by their corners
    for s in (-1, 1): P += [W(ccw([(4, 8), (20, 8), (20, 25), (4, 25)]), *sorted((s*31.8, s*32.5)), 'frame', .2), W(rr(6, 34, 21, 40, .8), *sorted((s*31.8, s*32.4)), 'frame', .15)]+[bolt((s*32.5, y, z), (s, 0, 0), .5, .3) for y, z in ((5.2, 9.2), (18.8, 9.2), (18.8, 23.8), (5.2, 23.8))]+[W(ccw([(6+k*2.6, 10.4), (7.6+k*2.6, 10.4), (9.6+k*2.6, 14.4), (8+k*2.6, 14.4)]), *sorted((s*32.4, s*32.62)), 'accent', .04, 1) for k in range(4)]
    P += [F(rr(-9, 21, 9, 37, 1), 23.8, 24.6, 'frame', .2), F(rr(-6, 24, 6, 34, .6), 24.5, 24.9, 'steel', .12)]+[F(rr(x-7, 5, x+7, 14, .6), 23.8, 24.4, 'dark', .15) for x in (-22, 22)]+[F(rr(x-6, 6+k*1.8, x+6, 7+k*1.8, .3), 24.3, 24.9, 'frame', .08, 1) for x in (-22, 22) for k in range(4)]
    for sx in (-1, 1):
        for sz in (-1, 1): P += [F(ccw([(sx*13, 29+sz*11), (sx*8.6, 29+sz*11), (sx*8.6, 29+sz*10), (sx*12, 29+sz*10), (sx*12, 29+sz*6.6), (sx*13, 29+sz*6.6)]), 23.8, 24.5, 'steel', .08, 1)]
    # monitor
    bl, br, tr, tl = map(Vector, MON); M = frame_at((bl+br+tr+tl)/4, br-bl, tl-bl); f = slab('housing', rr(-15.4, -11.6, 15.4, 11.6, 1.4), -4.4, 1.4, 'paint', 0); cut(f, slab('c', rr(-12.6, -9.1, 12.6, 9.1, .7), -.9, 4, 'dark', 0))
    S = [bevel(f, .35, 3, 30), slab('glass', rr(-12.7, -9.2, 12.7, 9.2, .7), -1.2, -.45, 'screen', .04, 1), slab('back', rr(-11, -8.4, 11, 8.4, 1.6), -7.4, -4.2, 'frame', .7, 3), slab('brow', rr(-15.6, 10.4, 15.6, 12, .5), -4.8, 3.2, 'frame', .2)]+[slab('rib', rr(-8.4, -5+k*2, 8.4, -4+k*2, .3), -7.8, -7.2, 'dark', .1, 1) for k in range(6)]+[slab('key', rr(5+k*2, -11, 6.3+k*2, -10.1, .2), 1.3, 1.7, 'steel', .06, 1) for k in range(4)]+[bolt((x, y, 1.4), Z, .4, .25) for x in (-14, 14) for y in (-10.4, 9.4)]
    P += moved(S, M); a = M @ Vector((0, -3, -7)); P += [disc((-17, 19, 55.6), Z, 3.6, 1.6, 'frame', .4), tube('arm', [(-17, 19, 56.6), (-17, 19, 59), (-16.8, 15, 60.4), tuple(a)], 1.25, 'steel', .6, 24), disc(tuple(a+(a-(M @ Vector((0, -3, -6)))).normalized()*1.2), M.to_3x3() @ Vector(Z), 2.4, 1.6, 'frame', .3), tube('cable', [(-20, 20, 56), (-21, 18, 60), tuple(M @ Vector((-4, -5, -7.6)))], .45, 'rubber', .6, 12)]
    return join('modconsole6', flat(P))
def console6_gui(): yield (GUI, *MON, UV4)

# ---- Recycling: screen in a standing hull that bulges out on both sides ----
RS, RN = Vector((0, 7.9, 18.7)).normalized(), Vector((0, -18.7, 7.9)).normalized()   # up the screen and out of it
def lean(q, d0, d1, m, e=.2, k=2): o = loft('t', [[tuple(Vector((x, -15.1, 56.8))+RS*h+RN*d) for x, h in ccw(q)] for d in (d0, d1)], m); return bevel(o, e, k, 30) if e else o
def rec_screen():
    half = [(13.6, 0), (14.2, 5), (22.2, 8.2), (24.2, 10.8), (24.2, 63), (15.2, 77), (10.6, 83.3)]; P = [F(ccw(half+[(-x, z) for x, z in half[::-1]]), 5, 22.2, 'paint', .7, 3)]
    cheek = [(19, 9.2), (3, 9.2), (-2.2, 14.6), (-2.6, 29.6), (-16.6, 33), (-16.6, 50.4), (-2.6, 53.8), (7.4, 62.4), (19, 65.6)]; bulge = [(6, 26), (-12.2, 26.4), (-20.8, 30.4), (-21.6, 40.5), (-20.8, 53.4), (-12.2, 57.6), (6, 61)]
    S = [W(ccw(cheek), 18.4, 24.2, 'paint', .6, 3), W(ccw(bulge), 14.2, 20.4, 'paint', .7, 4), W(ccw(inset(ccw(cheek), 2.6)), 23.9, 24.6, 'frame', .2), W(rr(-19.6, 33, -14, 50.4, .8), 13.6, 14.6, 'dark', .2)]
    S += [bolt((24.6, y, z), OX, .7, .4) for y, z in ((16, 13), (4.4, 13), (.6, 17), (16, 61), (-13.4, 36.4), (-13.4, 47), (9, 59.6))]+[W(rr(-9, z, 14, z+1.4, .5), 24.4, 25.1, 'paint', .2) for z in (36, 40.4, 44.8)]+[F(rr(15.4, z, 19.2, z+2, .5), -22.2, -20.6, 'steel', .2) for z in (36, 43)]
    S += [tube('grip', [(17.3, -21, 36.9), (17.3, -23.2, 37.4), (17.3, -23.2, 43.6), (17.3, -21, 44.1)], .55, 'steel', .5, 14), W(ccw([(10, 78), (22, 82), (22, 68), (12, 68)]), 10.4, 11.4, 'frame', .2)]
    S += [W(ccw([(9+math.cos(a)*r, 19+math.sin(a)*r) for a, r in [(t+j*.075, 4.6) for j in range(6)]+[(t+j*.075, 3.6) for j in range(5, -1, -1)]]), 24.5, 24.68, 'accent', 0, 1) for t in [k*math.pi/4+.1 for k in range(8)]]
    P += both_x(S)
    # the middle: foot, chest with a keypad, screen, sloping top
    mid = [(21, 0), (-10.6, 0), (-10.8, 7), (-15, 11.8), (-16.4, 16), (-16.6, 40.6), (-14.4, 53.4)]+[tuple((Vector((0, -15.1, 56.8))+RS*h+RN*.7)[1:]) for h in (-1.4, 21.4)]+[(-1.4, 78.6), (9.8, 83.3), (21, 83.3)]
    b = W(ccw(mid), -11.9, 11.9, 'frame', 0); cut(b, lean(rr(-10.4, -.4, 10.4, 20.7, .8), -.9, 6, 'dark', 0), F(rr(-8.6, 19, 8.6, 48, 1), -30, -15.6, 'dark', 0), F(rr(-7, 2, 7, 5.6, .6), -30, -9.6, 'dark', 0)); P += [bevel(b, .4, 3, 30), lean(rr(-10.5, -.5, 10.5, 20.8, .8), -1.1, -.4, 'screen', .04, 1)]
    P += [F(rr(-8, 38, 8, 47.4, .7), -16.4, -15.4, 'paint', .2), F(rr(-8, 19.6, 8, 36.6, .7), -16.2, -15.4, 'paint', .2)]+[F(rr(-6.6, 21.4+k*2.5, 6.6, 22.8+k*2.5, .5), -16.9, -16, 'dark', .2) for k in range(6)]+[F(rr(-6.4+k*2.7, 39.6+j*2.4, -4.4+k*2.7, 41.3+j*2.4, .3), -17, -16.2, 'lamp' if (k*3+j) % 7 == 2 else 'steel', .15) for k in range(5) for j in range(3)]
    P += [bolt((x, -16.4, z), (0, -1, 0), .45, .3) for x in (-7.2, 7.2) for z in (20.4, 35.8, 38.8, 46.6)]+[bolt(tuple(Vector((x, -15.1, 56.8))+RS*h+RN*.7), RN, .4, .3) for x in (-11.2, 11.2) for h in (.4, 10, 20)]+[F(rr(-9, z, 9, z+1.2, .4), 22, 22.6, 'dark', .1, 1) for z in range(20, 60, 4)]
    return join('recconpanel1', flat(P))
def rec_gui(): yield (GUI, *[(x, y, z) for x, y, z in ((-10.1, -15.1, 56.8), (10.1, -15.1, 56.8), (10.1, -7.2, 75.5), (-10.1, -7.2, 75.5))], UV4)
RECSCREEN = [('slab', [(-24.2, 8), (24.2, 8), (24.2, 63), (10.6, 83.3), (-10.6, 83.3), (-24.2, 63)], -2, 22.2), ((-13.6, -11, 0), (13.6, 22, 8)), ((-20.4, -21.6, 28), (20.4, -2, 57))]

# ---- Communications: box beam that carries the crane hall's walkway ----
SUP = [((-72, 0), (-72, 116)), ((-70, 143.5), (-14.5, 199)), ((12, 200), (95.9, 200))]
def box_beam(a, b, hw=10, hd=8):
    """one straight length in the y, z plane with sunk panels and end collars"""
    a, b = Vector((0, *a)), Vector((0, *b)); L = (b-a).length; q = [(-hw, -hd+2), (-hw+2, -hd), (hw-2, -hd), (hw, -hd+2), (hw, hd-2), (hw-2, hd), (-hw+2, hd), (-hw, hd-2)]; o = H(q, 0, L, 'paint', 0); n = max(1, round((L-10)/34)); c, S = (L-10)/n, []
    for i in range(n):
        z0, z1 = 5+c*i+2.4, 5+c*(i+1)-2.4
        for s in (-1, 1): cut(o, W(rr(-hd+3.4, z0, hd-3.4, z1, 1), *sorted((s*(hw-.9), s*(hw+2))), 'dark', 0), F(rr(-hw+4, z0, hw-4, z1, 1), *sorted((s*(hd-.9), s*(hd+2))), 'dark', 0)); S += [W(rr(-1.6, z0+3, 1.6, z1-3, .8), *sorted((s*(hw-1.1), s*(hw-.2))), 'frame', .25), F(rr(-3.6, z0+3, 3.6, z0+7, .6), *sorted((s*(hd-1.1), s*(hd-.3))), 'frame', .2)]+[F(rr(-3.4, z1-4-k*1.8, 3.4, z1-3-k*1.8, .3), *sorted((s*(hd-1.1), s*(hd-.3))), 'dark', .1, 1) for k in range(5)]
        if i: S += [H([(x*1.05, y*1.06) for x, y in q], 5+c*i-1.3, 5+c*i+1.3, 'frame', .25)]
    for z in (0, L-5):
        S += [H([(x*1.09, y*1.11) for x, y in q], z, z+5, 'frame', .4, 3)]
        for s in (-1, 1): S += [bolt((s*hw*1.09, y, z+2.5), (s, 0, 0), .8, .5) for y in (-4, 0, 4)]+[bolt((x, s*hd*1.11, z+2.5), (0, s, 0), .8, .5) for x in (-6, -2, 2, 6)]
    d = (b-a).normalized(); M = Matrix(((1, 0, 0, 0), (0, d.z, d.y, a.y), (0, -d.y, d.z, a.z), (0, 0, 0, 1))); return moved(flat([bevel(o, .35, 3, 30)]+S), M)
def com_support():
    P = []
    for a, b in SUP: P += box_beam(a, b)
    for (_, a), (b, _) in zip(SUP, SUP[1:]):   # elbows: a bend of the same section, a pin through it and a cable round the outside
        a, b = Vector(a), Vector(b); da = Vector((0, 1)) if a.x < -71 else Vector((1, 1)).normalized(); db = Vector((1, 1)).normalized() if a.x < -71 else Vector((1, 0)); t = [i/14 for i in range(15)]; k = (b-a).length*.38; R = []
        for u in t:
            p = a*(1-u)**3+(a+da*k)*3*u*(1-u)**2+(b-db*k)*3*u*u*(1-u)+b*u**3; g = ((da*(1-u)+db*u)).normalized(); n = Vector((g.y, -g.x)); R.append([(x, p.x+n.x*v, p.y+n.y*v) for x, v in ((-8.4, -5), (-7, -6.8), (7, -6.8), (8.4, -5), (8.4, 5), (7, 6.8), (-7, 6.8), (-8.4, 5))])
        P += [bevel(loft('bend', R, 'frame'), .3, 2, 40)]; c = a*.125+(a+da*k)*.375+(b-db*k)*.375+b*.125; P += [disc((s*8.2, c.x, c.y), (s, 0, 0), 4.6, 1.6, 'paint', .4) for s in (-1, 1)]+[bolt((s*9.8, c.x, c.y), (s, 0, 0), 2.2, 1.2) for s in (-1, 1)]+[bolt((s*9.8, c.x+3.4*math.cos(q), c.y+3.4*math.sin(q)), (s, 0, 0), .5, .3) for s in (-1, 1) for q in round_(6)]
    for x in (-5.5, 5.5): P.append(tube('cable', [(x, -62.6, 100), (x, -61.6, 122), (x, -54, 140), (x, -20, 176), (x, -2, 188), (x, 24, 190.6)], .9, 'rubber', 1.2, 14))
    P += [H(rr(-13, -85, 13, -59, 2), 0, 2.6, 'frame', .5, 3)]+[bolt((x, y, 2.6), Z, 1.2, .9) for x in (-11, 11) for y in (-83, -72, -61)]
    return join('com_support', flat(P))
SUPPORT = [((-10, -80, 0), (10, -64, 118)), ([(-82, 116), (-64, 116), (-8, 193), (-20, 206)], -10, 10), ((-10, -14, 192), (10, 95.9, 208))]

# ---- Communications: bent hose of the crane, held by clamps ----
TWIST = [(0, 0, 0), (1.4, 4.6, 24), (3.5, 8.5, 48), (7.4, 11, 72), (12, 12, 96), (16.6, 11, 120), (20.5, 8.5, 144), (23, 4.6, 168), (24, 0, 192)]
def com_twist():
    P = [tube('hose', TWIST, 1.75, 'paint', .8, 28, .16, 1.6)]; q = [Vector(p) for p in TWIST]
    for i, a in enumerate(q):
        d = (q[min(i+1, 8)]-q[max(i-1, 0)]).normalized(); end = i in (0, 8); h = 5 if end else 3.2; o = a+d*(0 if i == 0 else -h if i == 8 else -h/2); P += [bevel(cyl('clamp', tuple(o), d, 2.35, h, 40, 'frame'), .3, 3)]
        if not end: s = d.cross(X).normalized(); c = o+d*h/2; P += [disc(tuple(c+s*2.0), s, .75, 1.0, 'steel', .15, 6), bevel(cyl('rim', tuple(o+d*(h/2-.35)), d, 2.6, .7, 40, 'steel'), .12, 2)]
        else: P += [bevel(cyl('nut', tuple(o+d*(1.4 if i == 0 else 1.6)), d, 2.75, 2, 6, 'steel'), .2, 2)]
    return join('com_twist', flat(P))
TWISTBOX = [((-2, -2, 0), (8, 13, 72)), ((5, 8, 72), (19, 14, 120)), ((15, -2, 120), (26, 13, 192))]

# ---- office cubicle: two walls, a corner desk and a cupboard; hand turns it round for the mirrored one ----
def cubicle(side=1):
    walls = [([(-44.2, 35.7), (38.2, 35.7), (38.2, 38), (-44.2, 38)], 'y'), ([(36.1, -44), (38.2, -44), (38.2, 35.7), (36.1, 35.7)], 'x')]; P = []
    P += [H([(-44, 36), (38, 36), (38, 37.8), (-44, 37.8)], 2, 82.4, 'paint', .15), H([(36.3, -43.8), (38, -43.8), (38, 36), (36.3, 36)], 2, 82.4, 'paint', .15)]
    P += [H([(-44.2, 35.4), (38.4, 35.4), (38.4, 38.3), (-44.2, 38.3)], z, z+h, 'frame', .3, 3) for z, h in ((0, 2.4), (82, 2))]+[H([(35.8, -44), (38.5, -44), (38.5, 38.3), (35.8, 38.3)], z, z+h, 'frame', .3, 3) for z, h in ((0, 2.4), (82, 2))]+[H(rr(35.4, 35.2, 39, 38.8, .8), 0, 84, 'frame', .3), H(rr(-44.6, 35.3, -42.8, 38.4, .5), 0, 84, 'frame', .25), H(rr(35.7, -44.4, 38.6, -42.6, .5), 0, 84, 'frame', .25)]
    # outside: two trims, a sunk panel, a vent and corner studs, on both walls. mk draws in the wall's own plane: u along it, z up
    def out(mk, u0, u1, nrm):
        c = (u0+u1)/2; Q = [mk(rr(u0+2, z, u1-2, z+1.1, .3), -.2, .5, 'steel', .15) for z in (57.4, 60.2)]+[mk(rr(u0+7, 42.6, u1-7, 53.6, 1), -.2, .5, 'frame', .2), mk(rr(u0+8.2, 43.8, u1-8.2, 52.4, .6), .3, .8, 'accent', .15), mk(rr(c-7, 74.6, c+7, 78.6, .8), -.2, .5, 'frame', .2)]+[mk(rr(c-6, 75.2+k*.95, c+6, 75.7+k*.95, .15), .4, .8, 'dark', .08, 1) for k in range(3)]
        Q += [mk(ccw([(c-3.4, 64.6), (c+3.4, 64.6), (c, 68.6)]), -.2, .45, 'steel', .1), mk(rr(u0+3, 5, u1-3, 38, 1), -.2, .35, 'paint', .2)]+[bolt(nrm(u, z), nrm(0, 0, 1), .8, .45, 'steel', 'socket') for u in (u0+3.4, u1-3.4) for z in (4.4, 40.2, 79.6)]
        return Q
    P += out(lambda q, a, b, m, e=.2, k=2: F(ccw(q), 37.8+a, 37.8+b, m, e, k), -44, 38, lambda u, z, n=0: (0, 1, 0) if n else (u, 38.05, z))+out(lambda q, a, b, m, e=.2, k=2: W(ccw(q), 38+a, 38+b, m, e, k), -44, 38, lambda u, z, n=0: (1, 0, 0) if n else (38.25, u, z))
    # inside: soft pinboards
    P += [F(rr(-42, 37.4, 34, 59, .8), 35.2, 36.2, 'rubber', .3), W(rr(-42, 37.4, 34, 80, .8), 35.5, 36.4, 'rubber', .3)]+[F(rr(-42, 4, 34, 32, .8), 35.5, 36.2, 'paint', .2), W(rr(-42, 4, 34, 32, .8), 35.7, 36.4, 'paint', .2)]
    top = [(-44, 35.6), (-44, 11.6), (-42.6, 10.2), (-14.9, 10.2), (-13.4, 9.6), (9.2, -13), (9.8, -14.4), (9.8, -42.6), (11.2, -44), (36, -44), (36, 35.6)]; P += [H(ccw(top), 34, 35.6, 'frame', .35, 3), H(ccw(inset(ccw(top), .9)), 33.2, 34.2, 'dark', .1)]
    P += [disc((x, y, 35.3), Z, 2, .6, 'dark', .15) for x, y in ((-36, 31), (31, -38), (30, 30))]
    P += [W(ccw([(16.6, 33.4), (35.8, 33.4), (35.8, 0), (24.4, 0), (24.4, 27)]), -42.3, -39.6, 'paint', .3), W(ccw([(26.6, 24), (33.8, 24), (33.8, 4), (26.6, 4)]), -39.8, -39.2, 'frame', .15), W(ccw([(26.6, 24), (33.8, 24), (33.8, 4), (26.6, 4)]), -42.7, -42.1, 'frame', .15)]
    P += [F(ccw([(17.4, 33.4), (36.2, 33.4), (36.2, 0), (25.2, 0), (25.2, 27)]), -42.8, -40.1, 'paint', .3), F(rr(27, 4, 34.4, 24, .5), -43.2, -42.6, 'frame', .15), F(rr(27, 4, 34.4, 24, .5), -40.3, -39.7, 'frame', .15)]
    # drawers under the desk's corner, cupboard with a lamp below
    P += [F(rr(12.4, 2, 24.6, 33, .6), -40, -16, 'paint', .3)]+[F(rr(13, z, 24, z+h, .5), -41, -39.8, 'frame', .25) for z, h in ((3, 14), (18, 7), (26, 6.4))]+[F(rr(16, z, 21, z+1, .4), -41.8, -40.8, 'steel', .2) for z in (12.4, 21.4, 29.4)]
    cup = [(20.4, 60.4), (35.4, 60.4), (35.4, 82.2), (21.6, 82.2), (19.2, 79.6), (19.2, 62)]; P += [W(ccw(cup), -44, 36, 'paint', .4, 3)]+[F(rr(x0, 62.4, x1, 80, .8), 18.5, 19.8, 'frame', .3) for x0, x1 in ((-42.8, -17.6), (-16.6, 8.6), (9.6, 34.8))]+[F(rr(x-3, 63.8, x+3, 65, .5), 17.6, 18.8, 'steel', .25) for x in (-30.2, -4, 22.2)]
    P += [W(ccw([(24, 60.6), (31, 60.6), (30.2, 58.8), (24.8, 58.8)]), -24.4, 21.1, 'frame', .2), W(rr(25, 58.5, 30, 59.2, .25), -23.6, 20.3, 'lamp', .1)]
    P = flat(P)
    if side < 0: P = moved(P, Matrix.Scale(-1, 4, X))
    return join('cube1', P)
def cube1(): return cubicle(1)
def cube1_flip(): return cubicle(-1)
CUBE = [((-44.2, 35.7, 0), (38.2, 38, 84)), ((36.1, -44, 0), (38.2, 35.7, 84)), ((-44.2, 10.2, 33.8), (36.1, 35.7, 35.6)), ((9.8, -44, 33.8), (36.1, 10.2, 35.6)), ([(-14.1, 10.2), (9.8, -14), (9.8, 10.2)], 33.8, 35.6), ((-44.2, 19.2, 60.4), (36.1, 35.7, 84)), ((12.4, -41, 0), (36.1, -16, 33.8)), ((-42.3, 24.7, 0), (-39.5, 35.7, 33.8))]
CUBE = [('column', *q) if isinstance(q[0], list) else q for q in CUBE]
CUBE_FLIP = [('column', [(-x, y) for x, y in q[1]][::-1], q[2], q[3]) if q[0] == 'column' else ((-q[1][0], *q[0][1:]), (-q[0][0], *q[1][1:])) for q in CUBE]

# ---- Hell: great chain, worn and pitted; the last link is broken open ----
LINKS = [((23.7, 64.7, -54.3), (.315, .871, -.376), (.93, -.362, -.059)), ((14.7, 41.1, -45.3), (.339, .891, -.302), (-.095, -.286, -.953)), ((4.1, 12.4, -33.5), (.313, .845, -.434), (.939, -.343, .009)), ((-6.4, -16.2, -19.4), (.318, .833, -.452), (-.148, -.428, -.892)),
         ((-16, -42.3, -.9), (.267, .72, -.641), (.94, -.341, .008)), ((-24.1, -64.1, 22.4), (.229, .593, -.772), (-.258, -.727, -.636)), ((-30.2, -80.5, 50.6), (.122, .329, -.937), (.941, -.338, .004))]
def chain():
    P = []
    for i, (c, a, n) in enumerate(LINKS):
        a, n = Vector(a).normalized(), Vector(n).normalized(); b = n.cross(a); c = Vector(c); hl, hw, r = 25.6, 11.5, 3.4; s, m = hl-hw, 88; R, w = [], 20; half = i == 0
        ring_ = [(s*sgn, sgn, t) for sgn in (1, -1) for t in [j/m*2*math.pi for j in range(m//2+1)]]; path = []
        for x0, sgn, _ in ring_[:1]+ring_[m//2+1:m//2+2]:
            for j in range(33): t = -math.pi/2+math.pi*j/32; path.append((x0+sgn*(hw-r)*math.cos(t), sgn*(hw-r)*math.sin(t), sgn*math.cos(t), sgn*math.sin(t)))
            for j in range(1, 14): path.append((x0-sgn*2*s*j/14, sgn*(hw-r), 0, sgn))
        if half: path = path[8:]+path[:3]
        for j, (u, v, ou, ov) in enumerate(path):
            sec = []
            for q in range(w):
                t = 2*math.pi*q/w; k = r*(1+.07*math.sin(3*t+j*.21+i)+.05*math.sin(j*.63+i*2.1)*math.cos(t*2)); o, z = k*math.cos(t), k*math.sin(t)*.97; sec.append(tuple(c+a*(u+ou*o)+b*(v+ov*o)+n*z))
            R.append(sec)
        P.append(loft('link', R if half else R+R[:1], 'paint'))
    return join('chainlinks', P)
CHAIN = [(tuple(a-9 for a in c), tuple(a+9 for a in c)) for c, _, _ in LINKS]

# ---- Delta: cage for something infectious, window in front ----
def bio_cage():
    oct_ = lambda a, c=8.2, s=0: [(-a+c, -a), (a-c, -a), (a, -a+c), (a, a-c), (a-c, a), (-a+c, a), (-a, a-c), (-a, -a+c)]; P = []
    core = F(ccw(oct_(31, 8)), 2, 62, 'accent', 0); cut(core, F(ccw(oct_(27.4, 6)), -4, 60.4, 'dark', 0)); P += [bevel(core, .4, 3, 30)]
    for y0, y1 in ((-1.4, 10), (54, 63.6)):
        o = F(ccw(oct_(32, 8.6)), y0, y1, 'paint', 0); cut(o, F(rr(-22.6, -23.6, 22.6, 22.6, 4.2, 8), y0-3, y1+3, 'dark', 0) if y0 < 0 else F(rr(-9, -9, 9, 9, 8.9, 24), 61.4, 80, 'dark', 0), *([] if y0 < 0 else [F(ccw(oct_(27.4, 6)), 40, 60.4, 'dark', 0)])); P += [bevel(o, .7, 4, 30)]
    P += [F(ccw(oct_(27.2, 6)), 60.2, 60.7, 'dark', 0)]
    f = F(rr(-24.6, -25.6, 24.6, 24.6, 5, 8), -2.0, -.6, 'rubber', 0); cut(f, F(rr(-22.0, -23.0, 22.0, 22.0, 4, 8), -4, 2, 'dark', 0)); P += [bevel(f, .3, 3, 30)]+[bolt((x, -1.4, z), (0, -1, 0), .8, .5) for x in (-27.8, 27.8) for z in (-15, 0, 15)]
    P += [F(rr(-11, s*28.2-1.7, 11, s*28.2+1.7, .8), -2.1, -1, 'frame', .3) for s in (-1, 1)]+[F(rr(-10+k*3.4, s*28.2-1, -7.6+k*3.4, s*28.2+1, .4), -2.5, -1.9, 'dark', .15) for s in (-1, 1) for k in range(6)]
    # hub on the back, four ribs
    P += moved([bevel(turned([(13.6, 0), (13.6, 1.2), (12, 2.4), (8.6, 2.4), (8, 1.2), (5.6, 1.2), (5, 2.6), (2, 3.2), (.01, 3.2)], 'frame', 72), .2, 2, 25)]+[bolt((10.4*math.cos(a), 10.4*math.sin(a), 2.4), Z, .8, .6) for a in round_(8, .2)], Matrix(((1, 0, 0, 0), (0, 0, 1, 61.6), (0, -1, 0, 0), (0, 0, 0, 1))))
    P += [F([(math.cos(a)*u-math.sin(a)*v, math.sin(a)*u+math.cos(a)*v) for u, v in ((17, -4.4), (26, -6), (26, 6), (17, 4.4))], 63, 64.3, 'frame', .4) for a in [k*math.pi/2 for k in range(4)]]
    S = []
    b = W(rr(15.4, -15.4, 48.6, 15.4, 1.2), 30.6, 31.7, 'accent', 0); cut(b, W(rr(16.8, -14, 47.2, 14, .8), 31.3, 40, 'accent', 0)); S += [bevel(b, .15, 2, 30)]
    # the sign: three open rings round a small one
    for t in (math.pi/2, math.pi*7/6, math.pi*11/6):
        cy, cz = 32+4.1*math.cos(t), -4.6+4.1*math.sin(t); arc_ = [t+.62+(2*math.pi-1.24)*j/36 for j in range(37)]; S += [W(ccw([(cy+4.6*math.cos(q), cz+4.6*math.sin(q)) for q in arc_]+[(cy+.95*math.cos(t)+3.55*math.cos(q), cz+.95*math.sin(t)+3.55*math.sin(q)) for q in arc_[::-1]]), 31.25, 31.6, 'rubber', 0)]
    S += [ring_x(32, -4.6, 2.5, 3.2, 31.3, 31.7, 'rubber', .05)]
    for y in (13, 50): S += [W(rr(y-3.6, 24.4, y+3.6, 27.6, .8), 30.6, 32, 'frame', .25), W(rr(y-2.6, 25.1, y+2.6, 26.9, .5), 31.8, 32.3, 'dark', .12)]
    S += [W(rr(11, z-.8, 53, z+.8, .4), 30.7, 31.8, 'frame', .25) for z in (-21, 21)]+[bolt((31.8, y, z), OX, .6, .4) for y in (16.2, 47.8) for z in (-21, 21)]
    P += both_x(S)
    for s in (-1, 1): P += [H(rr(x-3.6, 11.4, x+3.6, 14.6, .8), *sorted((s*30.6, s*32)), 'frame', .25) for x in (-16, 16)]+[H(rr(-20, 28, 20, 30, .5), *sorted((s*30.7, s*31.8)), 'frame', .25), H(rr(-7, 34, 7, 50, 1), *sorted((s*30.7, s*31.6)), 'accent', .25)]
    return join('puzzcage', flat(P))
def cage_glass():
    for m, y in (('textures/sfx/puzzglass', -.2), ('textures/sfx/vppuzzglass', 4.2)): yield (m, (-22.5, y, -23.5), (22.5, y, -23.5), (22.5, y, 22.5), (-22.5, y, 22.5), UV4)
CAGE = [('slab', [(-23.8, -32), (23.8, -32), (32, -23.8), (32, 23.8), (23.8, 32), (-23.8, 32), (-32, 23.8), (-32, -23.8)], -1.5, 64)]

# ---- CPU complex: three server drawers, circuit boards hanging out behind ----
def drawers():
    P = []; rnd = np.random.default_rng(4)
    for k, z in enumerate((18.2, 34.7, 51.2)):
        b = W(rr(-30.2, z, 12.8, z+10.2, .5), -.3, 23.6, 'paint', 0); cut(b, *[W(rr(y, z+2, y+w, z+8.2, .8), *q, 'dark', 0) for y, w in ((-28, 9), (-17.6, 14), (-2.2, 12.6)) for q in ((-3, .3), (23, 27))], F(rr(2, z+1.6, 21.3, z+8.6, .6), -35, -29.4, 'dark', 0)); P += [bevel(b, .3, 3, 30)]
        for x, s in ((-.1, -1), (23.4, 1)):
            for y, w in ((-28, 9), (-17.6, 14), (-2.2, 12.6)): P += [W(rr(y+1, z+2.8+j*1.5, y+w-1, z+3.6+j*1.5, .3), *sorted((x-s*.1, x+s*.2)), 'frame', .08, 1) for j in range(3 if w != 14 else 1)]
            P += [W(rr(-15.8, z+5, -11.8, z+7, .3), *sorted((x-s*.1, x+s*.35)), 'accent', .08, 1), W(rr(-10.8, z+5, -5.6, z+7, .3), *sorted((x-s*.1, x+s*.25)), 'steel', .08, 1)]+[bolt((x+s*.2, y, z+h), (s, 0, 0), .4, .25) for y in (-29.2, 11.8) for h in (1, 9.2)]
        P += [F(rr(2.6+i*4.6, z+2.4, 6.4+i*4.6, z+7.8, .3), -30, -29.2, 'frame', .15) for i in range(4)]+[disc((4.5+i*4.6, -30.2, z+6.6), (0, -1, 0), .3, .3, 'lamp', .05, 12) for i in range(4)]+[F(rr(3.4+i*4.6, z+3, 5.6+i*4.6, z+4, .3), -30.8, -29.9, 'steel', .12) for i in range(4)]
        P += [H(rr(3, -24+j*4, 20.4, -22+j*4, .4), z+10, z+10.5, 'dark', .1, 1) for j in range(8)]+[F(rr(2, z+1.4, 21.4, z+8.8, .5), 12.6, 13.2, 'dark', .1)]
    for x0, x1, a, b in ((-.6, 19.5, (26.4, 6.6), (16.4, 29)), (-.6, 20.2, (26.7, 36.6), (14.8, 59))):   # boards: u across, v up along the tilt
        a, b = Vector((0, *a)), Vector((0, *b)); M = frame_at((x1, a.y, a.z), (-1, 0, 0), b-a); L = (b-a).length; w = x1-x0; S = [slab('board', rr(0, 0, w, L, .5), -.35, 0, 'accent', .05, 1)]; S += [slab('board', rr(.6, L-1, w-.6, L+1, .2), -.5, .2, 'steel', .08, 1)]
        for u, v, p, q, h, m in ((1.2, 2, 6.4, 6.4, 1.1, 'dark'), (9, 1.6, 9, 2, 1.5, 'frame'), (9, 4.6, 9, 2, 1.5, 'frame'), (1.6, 10, 4, 10, .9, 'steel'), (7, 9, 5, 5, .7, 'dark'), (13.4, 9, 4.4, 9.4, 1.2, 'dark'), (7, 15.4, 5, 5.6, 1.0, 'frame')): S += [slab('chip', rr(u, v, u+p, v+q, .25), -.05, h, m, .12)]
        S += [slab('fin', rect(1.8+i*.62, 10.3, 2.1+i*.62, 19.7), .8, 2.3, 'steel', .03, 1) for i in range(6)]+[slab('pin', rect(9.4+i*.72, 1.8+3*j, 9.8+i*.72, 3.4+3*j), 1.4, 1.7, 'steel', .02, 1) for i in range(12) for j in range(2)]
        for _ in range(26):
            u, v = rnd.uniform(1, w-1.6), rnd.uniform(1, L-2); S += [bevel(cyl('cap', (u, v, -.05), Z, .34, rnd.uniform(.6, 1.3), 14, 'steel'), .06, 1)] if rnd.random() < .5 else [slab('part', rect(u, v, u+.9, v+.4), -.05, .35, 'dark', .04, 1)]
        P += moved(flat(S), M)
        for i in range(3): p = M @ Vector((4+i*5, L-.2, .4)); P.append(tube('wire', [tuple(p), (p.x, p.y-1, p.z+2.4), (p.x-.4, 14.4, p.z+.6), (p.x-.6, 12.9, p.z-1.6)], .32, 'rubber', .5, 10))
    return join('mazepiece', flat(P))
DRAWERS = [((-.3, -30.4, z), (23.6, 12.8, z+10.2)) for z in (18.2, 34.7, 51.2)]+[([(26.4, 6.6), (27.2, 7), (17.2, 29.4), (16.4, 29)], -.6, 19.5), ([(26.7, 36.6), (27.5, 37), (15.6, 59.4), (14.8, 59)], -.6, 20.2)]

# ---- Caverns: riveted arch, two frames of plate with a tie between them ----
AO = [(0, 128.5), (15, 127.6), (29, 124.5), (41, 119.4), (52, 112.5), (62, 103), (69.7, 92), (79, 79), (88, 65)]; AI = [(0, 114), (12, 113.4), (23.4, 111), (33.4, 107.2), (42.2, 102), (50, 95.4), (56.4, 87), (61.6, 76.6), (65.9, 65)]
def cave_arch():
    P = []; half = AO+[(138.3, -128)]; inn = AI+[(107.1, -96), (107.6, -105.5), (104.2, -114), (97, -121.5), (86.2, -128)]
    plate = lambda o, i, y0, y1, m, e: F(ccw(o+i[::-1]+[(-x, z) for x, z in i[1:]]+[(-x, z) for x, z in o[1:]][::-1]), y0, y1, m, e, 3)
    for s in (-1, 1):
        P += [plate(half, inn, *sorted((s*13.4, s*15.2)), 'paint', .35)]
        for q, w, y in ((half, 2.2, 1), (AI+[(106.8, -96)], 2.2, -1)):   # angle iron along both edges
            for (a, b), (c, d) in zip(q, q[1:]):
                n = Vector((d-b, 0, a-c)); n = n.normalized()*(-y); L = math.hypot(c-a, d-b)
                for k in (-1, 1): e = (Vector((c-a, 0, d-b))/L)*.6; P.append(F(ccw([(k*(a-e.x), b-e.z), (k*(c+e.x), d+e.z), (k*(c+e.x-n.x*w), d+e.z-n.z*w), (k*(a-e.x-n.x*w), b-e.z-n.z*w)]), *sorted((s*14.9, s*16.1)), 'frame', .25))
                if L > 40 or y > 0:
                    m = max(1, int(L/11)); P += [bolt((k*(a+(c-a)*(j+.5)/m-n.x*5), s*15.2, b+(d-b)*(j+.5)/m-n.z*5), (0, s, 0), 1.0, .6) for j in range(m) for k in (-1, 1)]
        P += [F(ccw([(-88, -32), (-86, -22), (-83, -17.6), (-72, -16), (72, -16), (83, -17.6), (86, -22), (88, -32), (93, -32), (83.4, 1), (-83.4, 1), (-93, -32)]), *sorted((s*6.6, s*8)), 'paint', .3)]
        P += [F(ccw([(k*66, -16), (k*88, -30), (k*98, -24), (k*86, 6), (k*66, 6)]), *sorted((s*15, s*16.2)), 'frame', .35) for k in (-1, 1)]+[bolt((k*x, s*16.2, z), (0, s, 0), 1.2, .7) for k in (-1, 1) for x, z in ((70, -12), (70, 2), (78, 2), (80, -16), (90, -22), (84, -4))]
        P += [F(rr(-15, -18, 15, 8, 2), *sorted((s*7.8, s*9)), 'frame', .35), F(rr(-14, 106, 14, 122, 2), *sorted((s*15, s*16.2)), 'frame', .35)]+[bolt((x, s*9, z), (0, s, 0), 1.2, .7) for x in (-12, 12) for z in (-15, -5, 5)]+[bolt((x, s*16.2, z), (0, s, 0), 1.2, .7) for x in (-11, -3.6, 3.6, 11) for z in (109, 119)]
    # web between the frames, tie beam, post
    for k in (-1, 1): P.append(F(ccw([(k*x, z) for x, z in ([(x-1.6, z) for x, z in half[1:]][::-1]+[(x, z) for x, z in half[1:]])]), -14.4, 14.4, 'paint', .2))
    P += [F([(-6, 125), (0, 126.8), (16, 125.8), (16, 127.3), (0, 128.4), (-16, 127.3), (-16, 125.8)], -14.4, 14.4, 'paint', .15)]
    P += [F(rr(-78, -15.8, 78, -14, .3), -7.4, 7.4, 'paint', .2), F(rr(-82, -1.4, 82, .2, .3), -7.4, 7.4, 'paint', .2), H(rr(-7.6, -7.4, 7.6, 7.4, .5), -1, 114.6, 'paint', .4)]+[H(rr(-8.4, -8.2, 8.4, 8.2, .6), z, z+3, 'frame', .35) for z in (0, 38, 76, 110)]+[F(rr(x-.7, -15, x+.7, 0, .2), *sorted((s*6.6, s*8.9)), 'frame', .2) for x in (-56, -36, 36, 56) for s in (-1, 1)]
    P += [F(ccw([(s*78, -128), (s*98, -128), (s*108, -117), (s*108, -98), (s*103, -98), (s*103, -116), (s*95, -124.6), (s*78, -124.6)]), -13.5, 13.5, 'steel', .4) for s in (-1, 1)]
    return join('cav_archplain', flat(P))
ARCH = [('slab', [(k*x, z) for x, z in q], -16, 16) for k in (-1, 1) for q in ([(0, 114), (23.4, 111), (29, 124.5), (0, 128.5)], [(23.4, 111), (56.4, 87), (69.7, 92), (29, 124.5)], [(56.4, 87), (65.9, 65), (88, 65), (69.7, 92)], [(65.9, 65), (86.2, -128), (138.3, -128), (88, 65)])]+[((-80, -8, -16), (80, 8, 0)), ((-8, -8, 0), (8, 8, 114))]

# ---- laboratory fridge with a bowed glass door ----
FB = [(-15, -17.3), (-11, -20.6), (.9, -22.3), (12.9, -20.6), (18.2, -16.9)]; FU = (0, .16, .48, .8, 1)
def bowed(x, o=0): return -23.4+7.2*((x-.9)/23.2)**2+o
def front(x0, x1, z0, z1, d0, d1, m, e=.2, n=20):
    """plate that follows the bow of the door, d0 to d1 in front of it"""
    xs = [x0+(x1-x0)*i/n for i in range(n+1)]; return bevel(loft('bow', [[(x, bowed(x, -d0), z) for x in xs]+[(x, bowed(x, -d1), z) for x in xs[::-1]] for z in (z0, z1)], m), e, 2, 35)
def fridge():
    b = H(rr(-21.6, -8.2, 23.6, 26.1, .9), 0, 86.4, 'paint', 0); cut(b, H(rr(-17, -20, 19, 21, .8), 4.6, 72, 'dark', 0)); P = [bevel(b, .4, 3, 30)]
    P += [front(-21.9, 23.7, .2, 4.6, -7, 0, 'frame', .5), front(-22.4, 24.2, 80, 86.6, -9, 2.4, 'paint', .8), front(-21.9, 23.7, 72.2, 79.8, -7, .2, 'paint', .4), front(-8, 9.8, 74, 77.8, .1, .7, 'frame', .2)]+[front(-20+k*7, -14.4+k*7, 1.4, 3.4, -.1, .5, 'dark', .15, 6) for k in range(6)]
    # door: posts, rails, dark seal round the glass, hinges and handle
    P += [front(-21.8, -15.4, 4.8, 72, -5, .3, 'paint', .4, 6), front(18.6, 23.6, 4.8, 72, -5, .3, 'paint', .4, 6), front(-15.6, 18.8, 4.8, 6.4, -2, .5, 'rubber', .25), front(-15.6, 18.8, 69.8, 72, -2, .5, 'rubber', .25), front(-16.6, -14.4, 5, 71.8, -2, .6, 'rubber', .2, 4), front(17.6, 19.4, 5, 71.8, -2, .6, 'rubber', .2, 4)]
    P += [H(ccw([(-21.6, -8), (-21.8, -15), (-18, -17), (-18, -8)]), 4.8, 80, 'paint', .4), H(ccw([(23.6, -8), (23.8, -15), (20, -17), (20, -8)]), 4.8, 80, 'paint', .4)]
    for z in (4.6, 70): P += [bevel(cyl('hinge', (-22.4, -14.4, z), Z, 1.5, 6.4, 32, 'steel'), .3, 2), W(rr(-14, z+.8, -4, z+5.4, .8), -22.6, -21.4, 'steel', .2)]+[bolt((-22.6, y, z+3.1), (-1, 0, 0), .5, .3) for y in (-6, -10)]
    P += [tube('handle', [(21.2, -17.4, 26.6), (21.2, -20.6, 27.4), (21.2, -20.6, 34.2), (21.2, -17.4, 35)], .75, 'steel', .5, 18), front(19.6, 22.8, 25.4, 36.2, .2, .7, 'frame', .2, 4)]
    # shelves with things on them, seen through the frosted glass
    P += [F(rr(-17, z, 19, z+.5, .2), -15, 20, 'steel', .1) for z in (20, 36, 52)]
    for i, (x, y, z, r, h, m) in enumerate(((-9, 2, 20.5, 2.6, 8, 'frame'), (-2, 6, 20.5, 2.2, 10, 'accent'), (6, 1, 20.5, 3.2, 6, 'steel'), (12, 6, 20.5, 2.4, 9, 'frame'), (-10, 4, 36.5, 3, 7, 'accent'), (-1, 0, 36.5, 2.2, 9, 'frame'), (9, 3, 36.5, 3.4, 8, 'steel'), (-7, 2, 52.5, 2.4, 10, 'frame'), (3, 4, 52.5, 3, 7, 'accent'), (12, 1, 52.5, 2.2, 8, 'frame'), (-6, 0, 4.8, 4, 9, 'steel'), (8, 2, 4.8, 4.4, 10, 'frame'))): P += [bevel(turned([(r, 0), (r, h*.74), (r*.45, h*.88), (r*.45, h), (.01, h)], m, 28), .15, 2, 30)]; P[-1].location = (x, y, z)
    P += [W(rr(-4, z, 20, z+1.2, .3), *sorted((s*1+x, x)), 'paint', .1) for x, s in ((-16.9, 1), (18.9, -1)) for z in (19, 35, 51)]+[W(rr(2, 10+k*4, 20, 11.4+k*4, .5), 23.4, 24, 'dark', .15) for k in range(4)]+[W(rr(-5, 34, 22, 70, 1), *q, 'paint', .2) for q in ((-22, -21.4), (23.4, 24))]
    return join('fridge1', flat(P))
def fridge_glass():
    for (a, b), (c, d), u, v in zip(FB, FB[1:], FU, FU[1:]): yield ('textures/sfx/fridgeglass1', (a, b, 5.1), (c, d, 5.1), (c, d, 70.8), (a, b, 70.8), ((u, 0), (v, 0), (v, 1), (u, 1)))
FRIDGE = [('column', [(-21.6, 26.1), (-21.9, -9), (-11, -21.6), (12.9, -21.6), (23.8, -9), (23.6, 26.1)], 0, 86.6)]

# ---- open ring binder; its pages are leaves that lie in two loose heaps ----
def binder():
    P = [H(rr(*q, .5), .2, .62, 'paint', .12, 2) for q in ((-14.6, -7.5, -2.5, 7.5), (2.5, -7.5, 14.6, 7.5))]+[H(rr(-2.6, -7.5, 2.6, 7.5, .3), .2, .5, 'paint', .08), H(rr(-1.2, -5.6, .9, 5.6, .3), .45, .9, 'steel', .12)]
    rnd = np.random.default_rng(8)
    for s, x1, top in ((-1, 11.6, (1.95, .55)), (1, 11.2, (2.05, .5))):
        n = 11
        for i in range(n):
            u = i/(n-1); jx, jy, r = rnd.uniform(-.16, .16), rnd.uniform(-.12, .12), rnd.uniform(-.008, .008); sec = []
            for k in range(25): t = k/24; x = .7+(x1-.7)*t; z = .66+(.10+(top[0]-.1)*math.exp(-((t-.16)/.42)**2)*(1-.25*t)+top[1]*.5*(1-t))*u; sec.append((x+jx*t, z))
            for q in ([[(s*x, y+jy+x*r, z) for x, z in sec]+[(s*x, y+jy+x*r, z-.075) for x, z in sec[::-1]] for y in (-6.9, 6.9)],): P.append(loft('leaf', q, 'frame'))
    P += [tube('ring', [(1.25*math.cos(a)-.1, y, 1.0+1.75*math.sin(a)*1.35) for a in [math.pi*j/16 for j in range(17)]], .13, 'steel', .4, 10) for y in (-4.6, 0, 4.6)]+[H(rr(-.9, s*5.4-.35, .7, s*5.4+.35, .15), .8, 1.3, 'steel', .1) for s in (-1, 1)]
    P += [H(rr(s*11.5-.7, y, s*11.5+.7, y+1.7, .2), .62+.13*i, .74+.13*i, 'accent', .03, 1) for s in (1,) for i, y in enumerate((-6.2, -3.6, -1, 1.6, 4.2))]
    return join('binder1', flat(P))
def page_print(v, P, pc):
    """typed lines, two headings and a photograph on the open pages"""
    x, y, z = P.T; u = np.abs(x); page = (z > .95) & (u > 1.9) & (u < 10.6) & (np.abs(y) < 6.2); right = x > 0
    row = np.floor((6.2-y)/.42); line = np.modf((6.2-y)/.42)[0]; word = np.modf(np.abs(np.sin(np.floor((u+row*7.31)*3.4)*12.9898+row*78.233)*43758.5453))[0]; end = 10.4-4.2*np.modf(np.abs(np.sin(row*39.346)*24634.63))[0]*(np.mod(row, 7) == 5)
    text = page & (line > .30) & (line < .66) & (word > .2) & (u < end) & (np.mod(row, 7) != 6) & (np.modf(u*7.3+row*.37)[0] > .22); head = page & (np.mod(row, 14) == 0)
    photo = right & (u > 2.4) & (u < 6.4) & (y < -1.2) & (y > -4.6); text &= ~(right & (u < 6.9) & (y < -.8) & (y > -5.0)); shade = (.05+.16*np.abs(np.sin(u*1.7+np.sin(y*2.1)*1.3)*np.cos(y*1.9)))[:, None]*np.array([1, .86, .66], 'f4')
    pc = np.where((text | (head & page & (line > .1) & (line < .8) & (u < 7)))[:, None], np.array([.045, .045, .05], 'f4'), pc); return np.where((photo & (z > .9))[:, None], shade, pc)

# ---- Hell: horn that hangs from the ceiling, curved and grooved ----
def horn(tip=(-14.2, 0, -48.1), r0=9.0, seed=1):
    S = [(0, 0, 0, .96), (0, 0, -4, 1.0), (.1, 0, -9.2, .79), (-.7, 0, -20.1, .585), (-3.9, 0, -32.4, .355), (-7.4, 0, -39.4, .19), (-10.8, 0, -44.4, .085), (-14.2, 0, -48.1, .012)]; n, w = 150, 72; R = []; T = [i/(n-1)*7 for i in range(n)]; f = tip[2]/-48.1
    get = lambda t, k: (lambda i, u: .5*((2*S[i][k])+(-S[max(i-1, 0)][k]+S[min(i+1, 7)][k])*u+(2*S[max(i-1, 0)][k]-5*S[i][k]+4*S[min(i+1, 7)][k]-S[min(i+2, 7)][k])*u*u+(-S[max(i-1, 0)][k]+3*S[i][k]-3*S[min(i+1, 7)][k]+S[min(i+2, 7)][k])*u**3))(min(int(t), 6), t-min(int(t), 6))
    for t in T:
        x, z, r = get(t, 0)*tip[0]/-14.2, get(t, 2)*f, max(get(t, 3), .008)*r0; d = min(1, max(0, (t-1)/.8)); sec = []
        for j in range(w):
            a = 2*math.pi*j/w; groove = .055*math.sin(a*9+.5*math.sin(z*.13+seed))*d*(1-t/9)+.05*math.sin(-z*.95+.8*math.sin(a+seed))*d*(1-t/7.5)+.035*math.sin(a*4+z*.21+seed); lump = .09*(1-d)*math.sin(a*5+seed*2+z*.7); k = r*(1+groove+lump); sec.append((x+k*math.cos(a), k*math.sin(a), z))
        R.append(sec)
    return join('spike', [loft('horn', R, 'paint')])
def spike(): return horn()
SPIKE = [((-7, -7, -20), (7, 7, 0)), ((-9, -3.4, -40), (0, 3.4, -20)), ((-14.2, -1, -48), (-6, 1, -40))]
