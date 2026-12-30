# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""New models for props that swing, turn or slide with the game's own animations: lock wheel of the old airlock doors, hanging lamp with two hoods, crane claw,
control box on a cable and two loads on a sling. moving.py puts them on their skeletons, so every part stands where the resting pose has it."""
from reactor import *

def tilt(a): return R(a, 'Y')
def rows(q, x0, x1, m, e=.2, s=2): return Wx(ccw(q), min(x0, x1), max(x0, x1), m, e, s)

# --- airlock: the wheel and four bolts that slide out of the leaf, all of them the same on both faces --------------------------------------------------
def air_gear():
    P = []; c = 79.5; both = lambda f: [q for s in (-1, 1) for q in f(s)]; tube = lambda r0, r1, y0, y1, m, e=.3: lathe([(r0, y0), (r1, y0), (r1, y1), (r0, y1)], (0, 0, c), (0, 1, 0), m, e, 72)
    # hub drum, rim with grip lugs, spokes
    P += [tube(.5, 10.5, -5.6, 5.6, 'frame', .5), tube(11.4, 14, -7.2, 7.2, 'steel', .5), tube(9.5, 12.2, -3.6, 3.6, 'dark', .2)]
    for s in (-1, 1): P += [tube(.5, 7.6, *sorted((s*5, s*7.4)), 'accent', .6), tube(8.1, 9.6, *sorted((s*5, s*6.5)), 'steel', .3), tube(.5, 3.1, *sorted((s*7, s*8.3)), 'steel', .3)]
    for i in range(6):
        M = T(0, 0, c) @ R(i*60+30, 'Y')
        for s in (-1, 1): P += moved([Fy(rr(9, -1.5, 12.6, 1.5, .5), *sorted((s*3, s*6.6)), 'frame', .4, 2), Fy(rr(11.1, -2.2, 14.1, 2.2, .7), *sorted((s*6.6, s*8.2)), 'frame', .35, 2)], M)
    for i in range(3):
        a = math.radians(i*120+90)
        for s in (-1, 1): P.append(bolt((5.3*math.cos(a), s*7.4, c+5.3*math.sin(a)), (0, s, 0), .75, .5, 'steel', 'hex'))
    # bolts: a head outside, a toothed bar towards the wheel
    for side, z in ((0, 53.95), (0, 105.05), (180, 53.95), (180, 105.05)):
        M = R(side, 'Z') @ T(41, 0, z) @ R(-45 if z > 80 else 45, 'Y'); Q = [Fy(rr(-15.6, -3.5, 9, 3.5, .7), -5.2, 5.2, 'steel', .4, 2), Fy([(6, -4.6), (8, -5.3), (15.6, -5.3), (17, -3.9), (17, 3.9), (15.6, 5.3), (8, 5.3), (6, 4.6)], -6.6, 6.6, 'frame', .6, 3)]
        for s in (-1, 1):
            f = lambda d, h: sorted((s*d, s*h)); Q += [Fy(rr(-14.4, -2.3, 3.6, 2.3, .5), *f(5, 5.9), 'frame', .25, 2)]+[Fy([(-13.6+k*2.4, -1.7), (-12.7+k*2.4, -1.7), (-12.2+k*2.4, 1.7), (-13.1+k*2.4, 1.7)], *f(5.7, 6.6), 'steel', .2, 1) for k in range(7)]+[Fy(rr(8.6, -2.9, 14, 2.9, .7), *f(6.4, 7), 'accent', .2, 2)]+[bolt((11.3, s*7, 0), (0, s, 0), 1.0, .35, 'steel', 'socket')]
        P += moved(flat(Q), M)
    return join('airlock_gear', flat(P))

# --- lamp with two hoods; the cable ends at the origin -----------------------------------------------------------------------------------------------------
def hood():
    """x = 0..32 away from the middle, the tube looks down"""
    out = [(-10, -6.2), (-10, -5.2), (-4.7, .3), (4.7, .3), (10, -5.2), (10, -6.2)]; inn = [(9.2, -6.2), (9.2, -5.4), (4.4, -.5), (-4.4, -.5), (-9.2, -5.4), (-9.2, -6.2)]
    P = [rows(out+inn, 0, 32, 'paint', .12, 2)]+[rows([(-9.6, -5.9), (-9.6, -5.2), (-4.6, 0), (4.6, 0), (9.6, -5.2), (9.6, -5.9)], *x, 'paint', .15) for x in ((.1, .7), (31.3, 31.9))]
    P += [rows(rr(-3.4, .1, 3.4, 2.3, .6), 3, 27, 'frame', .3, 3), rows(rr(-2.9, -1.9, 2.9, -.3, .4), 1.5, 30.5, 'frame', .2, 2)]+[rows([(-4.9, .1), (4.9, .1), (4.9, .75), (-4.9, .75)], x, x+1.1, 'steel', .15) for x in (1.8, 29.1)]
    for y in (-1.55, 1.55): P += [bevel(cyl('tube', (3, y, -2.95), (1, 0, 0), .75, 26, 28, 'lamp'), .1, 2)]+[rows(rr(y-1.05, -4, y+1.05, -1.6, .5), *x, 'dark', .2, 2) for x in ((1.6, 3.3), (28.7, 30.4))]
    P += [rows([(s*9.0, -6.7), (s*10.2, -6.7), (s*10.2, -5.9), (s*9.0, -5.9)], 0, 32, 'frame', .15) for s in (-1, 1)]+[bolt((x, y, 2.3), Z, .5, .35, 'steel', 'hex') for x in (5, 25) for y in (-1.9, 1.9)]
    return P+[sweep(smooth([(4.5, 2.8, 1.2), (1, 4.2, 1.8), (-3, 3.4, 2.6), (-8, 1.6, 2.4), (-12, .8, -.4)], 18), .34, 'dark', n=10)]
def swing_hood():
    P = [Hz(rr(-4, -4, 4, 4, .9), -5, -1, 'frame', .4, 3), Hz(rr(-3.2, -3.2, 3.2, 3.2, .7), -5.5, -4.8, 'dark', .2), lathe([(.4, -1.2), (2.3, -1.2), (2.3, -.4), (1.1, .1), (1.0, 1.6), (.4, 1.6)], (0, 0, 0), Z, 'steel', .15, 36)]+[bolt((x, y, -1), Z, .5, .3, 'steel', 'hex') for x in (-3, 3) for y in (-3, 3)]
    for s in (0, 180): P += moved([cyl('arm', (3.6, 0, -3), (1, 0, 0), .8, 12.6, 28, 'steel'), lathe([(.7, 0), (1.4, 0), (1.4, 1.1), (.7, 1.1)], (4, 0, -3), (1, 0, 0), 'frame', .15, 28), rows(rr(-1.8, -4.3, 1.8, -1.7, .6), 14.2, 16.4, 'frame', .3, 2)]+moved(hood(), T(15.4, 0, -4.0) @ tilt(13.5)), R(s, 'Z'))
    return join('swing_hood', flat(P))

# --- claw of the crane that carries canisters: the cable ends at the origin -----------------------------------------------------------------------------
def claw():
    q = lambda r, z, c: [(x, y, z) for x, y in ((-r, -r+c), (-r+c, -r), (r-c, -r), (r, -r+c), (r, r-c), (r-c, r), (-r+c, r), (-r, r-c))]; P = []
    P += [bevel(loft('hood', [q(5.4, -1.6, 1.6), q(12.2, -9.6, 3.6), q(12.6, -12.4, 3.8)], 'paint'), .35, 2, 20), bevel(loft('base', [q(11.6, -11.8, 3.4), q(11.6, -18.2, 3.4), q(9.6, -19.4, 3)], 'frame'), .3, 2, 20), lathe([(1.6, -2.2), (4.4, -2.2), (4.4, .4), (3.4, 1.4), (3.4, 3.2), (2.6, 3.8), (1.6, 3.8)], (0, 0, 0), Z, 'steel', .2, 48)]
    P += [lathe([(.5, -21), (4, -21), (4.8, -20), (4.8, -18.6), (.5, -18.6)], (0, 0, 0), Z, 'dark', .3, 40)]
    for i in range(4):
        M = R(i*90, 'Z'); H = [Fy(rr(9.6, -19, 15.4, -12.8, 1.4), *sorted((s*2.75, s*3.9)), 'frame', .3, 2) for s in (-1, 1)]+[bevel(cyl('pin', (12.5, -4.5, -16), (0, 1, 0), 1.15, 9, 28, 'steel'), .2, 2)]
        H += moved([sweep([(5.6, 0, -4.4), (9.2, 0, -8.6)], 1.15, 'steel', n=20)], T(0, 0, 1.2)); P += moved(H, M)
        # finger: a bent steel arm between two cheeks, with a toothed grip
        f = [(9.4, -14.4), (13.6, -11.2), (15.6, -12.2), (19.6, -19.2), (19.6, -37.6), (13.4, -47.8), (9.2, -48), (9, -46), (12.6, -42), (15.2, -35.8), (15.2, -22), (12.6, -19.4)]
        P += moved([Fy(ccw(f), -2.2, 2.2, 'frame', .45, 3)]+[Fy(ccw([(16, -21), (18.9, -21), (18.9, -36.4), (16, -36.8)]), *sorted((s*2, s*3.2)), 'paint', .35, 2) for s in (-1, 1)]+[Fy(ccw([(9.6, -46.4), (12.8, -42.8), (14.8, -44.2), (13, -47.4), (9.8, -47.6)]), -3.7, 3.7, 'steel', .4, 2)]+[Fy(rr(14.2, -34+k*3.4, 15.6, -32.4+k*3.4, .3), -2, 2, 'dark', .15) for k in range(4)], M)
    return join('crane_claw', flat(P))

# --- control box on a cable ---------------------------------------------------------------------------------------------------------------------------------------
def pendant():
    """box of 4 x 6 x 10, its cable enters at the top; buttons on the +x side"""
    P = [Hz(rr(-2.3, -5.3, 1.1, .3, .6), 6.6, 15.6, 'paint', .3, 3), Hz(rr(-2.45, -5.45, 1.25, .45, .7), 6.5, 7.6, 'frame', .2, 2), Hz(rr(-2.45, -5.45, 1.25, .45, .7), 14.8, 15.9, 'frame', .2, 2), lathe([(.3, 15.6), (1.3, 15.6), (1.3, 16.1), (.8, 16.7), (.72, 18.6), (.3, 18.6)], (-.5, -2.5, 0), Z, 'dark', .1, 28)]
    P += [Wx(rr(-4.7, 8, -.3, 14.4, .4), 1, 1.28, 'frame', .08)]
    for z, m in ((12.7, 'accent'), (9.8, 'dark')): P += [lathe([(.02, 0), (1.15, 0), (1.15, .3), (.95, .42), (.02, .42)], (1.2, -2.5, z), (1, 0, 0), 'steel', .05, 32), lathe([(.02, 0), (.8, 0), (.8, .35), (.6, .5), (.02, .5)], (1.5, -2.5, z), (1, 0, 0), m, .06, 32)]
    return join('pendant', flat(P+[bolt((1.28, y, z), (1, 0, 0), .2, .12, 'steel', 'socket') for y in (-4.3, -.7) for z in (8.5, 13.9)]))

# --- loads on a sling: a steel tray with beams and crates; the hook block hangs at -48..-58 --------------------------------------------------
def beam(L, at, yaw, seed=0):
    """rolled steel beam, 32 wide and 16 high, lying flat"""
    q = [(-15.5, -8), (15.5, -8), (15.5, -5.6), (3, -4.4), (1.7, -3), (1.7, 3), (3, 4.4), (15.5, 5.6), (15.5, 8), (-15.5, 8), (-15.5, 5.6), (-3, 4.4), (-1.7, 3), (-1.7, -3), (-3, -4.4), (-15.5, -5.6)]; P = [Wx(q, -L/2, L/2, 'frame', .35, 2)]; G = np.random.default_rng(seed)
    e = L/2-G.uniform(3, 9); P += [Wx([(s*1.2, -5), (s*14.6, -6), (s*14.6, 6), (s*1.2, 5)][::1 if s > 0 else -1], x-1, x+1, 'steel', .3) for s in (-1, 1) for x in (-e, e, G.uniform(-20, 20))]
    return moved(P, T(*at) @ R(yaw, 'Z'))
def crate(S, at, yaw):
    """steel box with a lid, corner posts and one recessed side panel per face"""
    h = S/2; k = S/32; P = [Hz(rr(-h+.9*k, -h+.9*k, h-.9*k, h-.9*k, .5), -h+.6*k, h-3*k, 'paint', .3), Hz(rr(-h, -h, h, h, 1.6*k), h-4.6*k, h-.2*k, 'paint', .5*k, 3), Hz(rr(-h, -h, h, h, 1.6*k), -h, -h+2.4*k, 'frame', .35*k, 2), Hz(rr(-h+4*k, -h+4*k, h-4*k, h-4*k, 1.5*k), h-.6*k, h+.35*k, 'paint', .3*k, 2)]
    P += [Hz(rr(x-1.7*k, y-1.7*k, x+1.7*k, y+1.7*k, .8*k), -h+1*k, h-4*k, 'frame', .35*k, 2) for x in (-h+1.8*k, h-1.8*k) for y in (-h+1.8*k, h-1.8*k)]
    for i in range(4):
        Q = [Fy(rr(-9.5*k, -h+5.5*k, 9.5*k, h-8.5*k, 1.4*k), -h+.2*k, -h+1.5*k, 'paint', .35*k, 2)]
        if i % 2 == 0: Q += [Fy(rr(x-1.5*k, h-7.6*k, x+1.5*k, h-3*k, .4*k), -h-.45*k, -h+1*k, 'steel', .2*k) for x in (-7*k, 7*k)]
        else: Q += [Fy(rr(-5*k, h-13.5*k, 5*k, h-10.6*k, .6*k), -h-.1*k, -h+1*k, 'dark', .2*k)]
        P += moved(Q, R(i*90, 'Z'))
    return moved(flat(P), T(*at) @ R(yaw, 'Z'))
def tray():
    """tray, hook block, four wire slings with their shackles"""
    P = [Hz(rr(-79, -79, 79, 79, 3), -191.4, -189, 'steel', .3)]+[Hz(rr(-80, s*77-3, 80, s*77+3, .6), -192, -187.6, 'frame', .5, 2) for s in (-1, 1)]+[Hz(rr(s*77-3, -74.2, s*77+3, 74.2, .6), -192, -187.8, 'frame', .5, 2) for s in (-1, 1)]
    P += [Fy(rr(-3.2, -57.4, 3.2, -48.4, 1.2), *y, 'accent', .4, 3) for y in ((-2.2, -.7), (.7, 2.2))]+[bevel(cyl('sheave', (0, -.75, -51.4), (0, 1, 0), 2.5, 1.5, 32, 'steel'), .2, 2), bevel(cyl('pin', (0, -2.7, -55.4), (0, 1, 0), .8, 5.4, 24, 'steel'), .15, 2)]+[lathe([(2.0, -.55), (3.1, -.55), (3.1, .55), (2.0, .55)], (0, 0, -58.2), (1, 0, 0), 'steel', .3, 36)]
    for x in (-1, 1):
        for y in (-1, 1):
            a, b = Vector((x*.9, y*.9, -60.4)), Vector((x*75, y*75, -184)); P.append(sweep([a+(b-a)*t for t in np.linspace(0, 1, 16)], .62, 'steel', n=12)); d = (b-a).normalized()
            P += [lathe([(.4, 0), (1.05, .4), (1.05, 5), (.4, 5.6)], tuple(b-d*8), tuple(d), 'dark', .1, 20), Hz(rr(x*76-3.4, y*76-3.4, x*76+3.4, y*76+3.4, .8), -188, -186.4, 'frame', .3, 2)]
            M = T(x*76, y*76, 0) @ R(math.degrees(math.atan2(y, x)), 'Z'); P += moved([Fy(rr(-2.2, -187, 2.2, -182.6, 1.6), -.6, .6, 'frame', .25, 2), bevel(cyl('pin', (0, -1.9, -184.2), (0, 1, 0), .6, 3.8, 20, 'steel'), .12, 2)], M)
    return P
def load_beams(): return join('load_beams', flat([tray(), beam(320, (0, -24, -179.75), 0, 1), beam(320, (16, 16, -179.75), 0, 2), beam(320, (16, -4, -163.6), -8, 3), crate(56, (1.6, -2.7, -127.8), 47)]))
def load_mixed(): return join('load_mixed', flat([tray(), beam(192, (24, 20, -147.6), -49.4, 1), beam(192, (-16, -10, -163.6), -85, 2), beam(192, (-16, 40, -179.75), 90, 3), beam(192, (31.7, -8, -163.6), -77.5, 4), beam(192, (36, 6, -179.75), 80, 5), crate(31.4, (-61, 47, -173.4), 0), crate(31.4, (-57.4, 4, -173.4), 8), crate(31.4, (-57.4, 2, -142.1), 24), crate(31.4, (-55, -38, -173.4), 14)]))

GEAR = [((-14, -8, 65.5), (14, 8, 93.5))]; HOOD = [((-47, -10, -17), (47, 10, -1))]; CLAW = [((-13, -13, -20), (13, 13, 0))]; BOX = [((-2.4, -5.4, 6.5), (1.2, .4, 16))]; LOAD = [((-80, -80, -192), (80, 80, -188))]
