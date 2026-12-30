# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Robots of the machine room, the yellow crane of Delta, the big teleporter with its dishes, the glass telepad, an air tank and a folding desk."""
from hardware import *
def bothy(f):
    """f(s) for both sides, s = 1 or -1"""
    return [o for s in (1, -1) for o in flat([f(s)])]
def sd(c, s, r, h, m, e=.2, n=32): return disc(c, (0, s, 0), r, h, m, e, n)   # round plate that looks along +y or -y
def slab(q, y, m, e=.4, s=2): return Fy(q, -y, y, m, e, s)
def ball(c, r, m, flats=()):
    a = np.linspace(-math.pi/2, math.pi/2, 25); return lathe([(max(.01, r*math.cos(t)), r*math.sin(t)) for t in a], c, Z, m, 0, 48)
def hexes(pts, y, r=.8, h=.6): return [bolt((x, s*y, z), (0, s, 0), r, h, 'steel', 'hex') for s in (1, -1) for x, z in pts]

# --- robots of the machine room -----------------------------------------------------------------------------------------------------------
def upper_arm():
    """first arm of the claw: ball joint, sleeve, body with a ram on the back, elbow with a fin"""
    P = [ball((0, 0, 0), 11.9, 'steel'), lathe([(.01, -9), (7.3, -9), (7.3, -7), (9.4, -7), (9.4, -5.6), (8.4, -4), (.01, -4)], (0, 0, 0), Z, 'dark', .5, 48)]
    P += [slab([(-13.8, -20.9), (14.9, -20.9), (14.9, -9.4), (13.4, -7.9), (-12.4, -7.9), (-13.8, -9.4)], 7.4, 'frame', .8, 3), slab(rr(-9, -18.6, 10, -10, 1.6), 8, 'paint', .4), slab(rr(-6.6, -16.8, 1, -12, .8), 8.5, 'accent', .2), slab(rr(3, -16.8, 7.6, -12, .8), 8.5, 'dark', .2)]
    P += [slab([(-12.6, -20), (5.4, -20), (5.4, -66), (11, -70), (14.4, -72), (14.4, -83), (12.6, -86), (12.6, -94), (5, -97), (-19.4, -97), (-19.2, -80), (-19, -39), (-13.2, -30)], 4.9, 'paint', .8, 3), slab([(-11, -28), (3.4, -28), (3.4, -64), (0, -68), (-16, -68), (-16, -42), (-11, -33)], 5.9, 'frame', .5, 3)]
    P += [slab(rr(-12, -57, 0, -38, 2), 6.6, 'paint', .5, 3), slab(rr(-10, -55, -2, -40, 1.2), 7, 'dark', .3)]+[slab(rr(-9, z, -3, z+2, .6), 7.5, 'steel', .2) for z in (-53.6, -50, -46.4, -42.8)]
    P += [slab([(-9, -72), (10.6, -72), (10.6, -88), (4, -92), (-9, -92)], 6, 'frame', .5, 3), slab(rr(-6, -87, -1, -75, .8), 6.6, 'accent', .25), slab(rr(1, -87, 8, -75, .8), 6.6, 'dark', .25), slab(rr(-15.6, -86, -11, -74, .8), 5.6, 'dark', .3)]
    P += [bevel(cyl('ram', (9, 0, -72), Z, 2.4, 54, 28, 'steel'), .2, 1), bevel(cyl('ram', (9, 0, -72), Z, 3.3, 26, 28, 'dark'), .4, 2), bevel(cyl('ram', (9, 0, -25), Z, 3.3, 6, 28, 'frame'), .4, 2)]
    P += [bevel(cyl('elbow', (-6, -6, -102), Y, 11.8, 12, 56, 'steel'), .8, 2), *bothy(lambda s: [sd((-6, s*5.9, -102), s, 9, 1.4, 'frame', .4, 48), sd((-6, s*7.2, -102), s, 5.4, 1, 'steel', .3, 40), sd((-6, s*8, -102), s, 2.2, .7, 'dark', .15, 6)]), slab([(-19.2, -84), (-25.6, -90), (-28.2, -98), (-23.6, -101), (-22.4, -108), (-17, -106), (-16, -92)], 3.7, 'paint', .6, 3)]
    P += [q for s in (1, -1) for q in (sweep(smooth([(-13, s*5.4, -96), (-3, s*7.4, -89.6), (6, s*7, -91), (12.6, s*4, -97), (6, s*5, -104)], 30), 1.2, 'rubber', n=14), sweep(smooth([(-12, s*6.6, -22), (-15.6, s*5.8, -30), (-17.4, s*5.4, -44), (-17, s*5.4, -72)], 30), .9, 'rubber', n=12))]
    return join('machineclaw1', flat(P+hexes(((-11.6, -18.8), (12.6, -18.8), (12.6, -10), (-11.6, -10)), 7.4)+hexes(((-14.4, -44), (-14.4, -65), (1.6, -30), (1.6, -61), (-7.4, -73.4), (-7.4, -90.6), (9, -73.4)), 5.9)))
ARM1 = [((-13.8, -7.4, -21), (14.9, 7.4, -7.9)), ((-19.4, -6, -97), (14.4, 6, -20)), ((-28, -6.5, -114), (6, 6.5, -88)), ((-8.5, -8.5, -8), (8.5, 8.5, 11.8))]
def claw_body(h):
    """the claw's body on a ball joint: louvred column of height h between two pairs of wings"""
    P = [ball((0, 0, 0), 10.5, 'steel'), bevel(cyl('neck', (6.6, 0, 0), X, 6.8, 9, 40, 'dark'), .8, 2)]
    c = lambda d, z0, z1: [(13.4+(z0+17)*.03+d, z0), (24, z0-2.6), (33+d*0, z0+1), (36.2-d, 24), (36.2-d, z1-9), (33.6, z1), (18, z1+1.4), (15.4+d, z1-3)]
    P += [slab(c(0, -14.6, h), 8.4, 'paint', 1.2, 3), slab([(16.6, -8), (33, -8), (33, h-8), (30, h-4), (20, h-4), (16.6, h-8)], 9.2, 'frame', .5, 3), Wx(rr(-5.6, 8, 5.6, h-6, 1.8), 35, 37.2, 'frame', .5, 3), Wx(rr(-1.6, 10, 1.6, h-8, .8), 37, 38, 'steel', .3)]
    n = int((h-22)//4.4); P += [q for k in range(n) for q in (Wx(rr(-5, h-12-k*4.4, -2.4, h-10-k*4.4, .6), 37, 37.9, 'dark', .2), Wx(rr(2.4, h-12-k*4.4, 5, h-10-k*4.4, .6), 37, 37.9, 'dark', .2), slab(rr(19, h-13-k*4.4, 30.6, h-11-k*4.4, .7), 9.9, 'dark', .25))]
    P += [Hz(rr(20, -5, 32, 5, 1.4), h-1, h+1, 'dark', .3)]
    # wings: a pair of upright plates, then a pair of lugs that carry the fingers
    P += bothy(lambda s: [Fy([(21, -9), (36.6, -9), (36.6, 18), (28, 29.4), (21, 29.4)], s*9, s*14, 'paint', .8, 3), Fy([(23.4, -6), (34.4, -6), (34.4, 16.6), (27, 26.6), (23.4, 26.6)], s*13.8, s*14.8, 'frame', .35), Fy(rr(25, 6, 32, 9, .8), s*14.6, s*15.4, 'dark', .2), Fy(rr(25, 11, 31, 14, .8), s*14.6, s*15.4, 'dark', .2), Fy([(25, -4), (32, -4), (32, 3), (25, 3)], s*14.6, s*15.2, 'accent', .2), Fy([(28, -8.7), (41, -8.4), (46.2, -7.6), (46.2, 5.6), (41, 6.2), (28, 7.6)], s*17, s*25, 'paint', 1, 3), Fy([(24, -8.4), (37, -8.2), (37, 6.6), (24, 7.2)], s*13, s*18, 'frame', .6),
        sd((40, s*24.9, -1.2), s, 4.6, 1.2, 'steel', .3, 36), sd((40, s*26, -1.2), s, 2, .8, 'dark', .15, 6), sweep(smooth([(24, s*9.6, h-10), (22, s*14, h-16), (24, s*17.6, 20), (30, s*20, 7)], 30), 1.1, 'rubber', n=14)])
    return P+hexes(((18.6, -5.6), (31, -5.6), (18.6, h-10), (31, h-10)), 9.2)
def claw_tall(): return join('machineclaw3', flat(claw_body(58.8)))
def claw_short(): return join('machineclaw3a', flat(claw_body(30.4)))
CLAWB = lambda h: [((-8, -8, -8), (12, 8, 8)), ((13, -8.4, -17), (37, 8.4, h)), ((21, -14, -9), (37, 14, 29)), ((28, -26, -8.7), (46, 26, 7.5))]
CLAWT, CLAWS = CLAWB(60), CLAWB(31.6)
def wheel():
    """64 across, 22 high: drum with four sleeves for the claws' balls"""
    b = lathe([(.01, -9.6), (9, -9.6), (14, -11.2), (26, -9.6), (30.4, -8.7), (31.8, -7), (31.8, 7), (30.4, 8.7), (26, 9.6), (14, 11.2), (9, 9.6), (.01, 9.6)], (0, 0, 0), Z, 'paint', 0, 72); H4 = [(17.9*math.cos(a), 17.9*math.sin(a)) for a in round_(4)]; cut(b, *[cyl('hole', (x, y, -20), Z, 8.6, 40, 48, 'dark') for x, y in H4]); P = [bevel(b, .3, 2, 30)]
    P += [moved([ring(7.9, 9.4, z0, z1, m, .4, 48)], T(x, y, 0)) for x, y in H4 for z0, z1, m in ((-12.4, 12.4, 'steel'),)]+[moved([ring(9.2, 11, z-1.2, z+1.2, 'frame', .3, 48)], T(x, y, 0)) for x, y in H4 for z in (-10.9, 10.9)]
    P += [ring(31, 32.6, z-1, z+1, 'frame', .3, 72) for z in (-5.6, 5.6)]+[o for k in range(8) for o in turned([Wx(rr(-5, -3.4, 5, 3.4, 1), 31, 32.5, 'dark' if k % 2 else 'frame', .35), bolt((32.4, -3.6, 0), OX, .7, .5, 'steel', 'hex'), bolt((32.4, 3.6, 0), OX, .7, .5, 'steel', 'hex')], 22.5+45*k)]
    P += [o for s in (1, -1) for o in (disc((0, 0, s*9.4), (0, 0, s), 6.6, 1.4, 'steel', .4, 40), disc((0, 0, s*10.7), (0, 0, s), 3, .9, 'dark', .2, 6))]+[o for s in (1, -1) for k in range(4) for o in turned([Hz(rr(-3.4, 19.6, 3.4, 27.4, 1.2), s*8.8, s*11, 'frame', .4), Hz(rr(-2, 21.4, 2, 25.6, .8), s*10.8, s*11.5, 'dark', .15)], 45+90*k)]
    return join('machineclaw4', flat(P))
WHEEL = [('column', [(31.8*math.cos(a), 31.8*math.sin(a)) for a in round_(12)], -9, 9)]
def knuckle():
    """cross head with a ball joint on top"""
    P = [ball((0, 0, 0), 10.4, 'steel'), lathe([(.01, -13), (12, -13), (12, -10.6), (8.6, -8), (.01, -8)], (0, 0, 0), Z, 'dark', .5, 48), slab([(-29.8, -30), (-28, -32), (28, -32), (29.8, -30), (28.7, -13), (27.4, -11.4), (-27.4, -11.4), (-28.7, -13)], 4.7, 'paint', .9, 3), slab([(-16.6, -31.4), (16.6, -31.4), (16.6, -13), (14, -11.6), (-14, -11.6), (-16.6, -13)], 6.6, 'paint', .8, 3), slab([(-12.4, -31), (12.4, -31), (12.4, -12.4), (-12.4, -12.4)], 8.4, 'frame', .8, 3)]
    P += [slab([(-7.6, -13.6), (7.6, -13.6), (8.4, -20), (0, -27.4), (-8.4, -20)], 11.4, 'paint', .9, 3), slab(rr(-7.6, -30.6, 7.6, -28.4, .7), 9.2, 'dark', .25)]+bothy(lambda s: [sd((0, s*11.2, -18), s, 3.6, 1, 'steel', .3, 32), sd((0, s*12, -18), s, 1.6, .5, 'dark', .1, 6)])
    P += [slab(rr(x-1.3, -17.6, x+1.3, -13.8, .5), 5.3, 'steel', .2) for x in (-26, -20.6, 20.6, 26)]+[slab(rr(x-2.6, -29, x+2.6, -23, .8), 5.3, 'dark', .25) for x in (-24, 24)]+[Hz(rr(x-4, -3, x+4, 3, 1), -12, -10.7, 'dark', .3) for x in (-22, 22)]+[Wx(rr(-3, -28, 3, -16, 1), s*28.4, s*30.2, 'steel', .3) for s in (1, -1)]
    return join('machineclaw5a', flat(P+hexes(((-10.8, -14), (10.8, -14), (-10.8, -29.4), (10.8, -29.4)), 8.4)))
KNUCK = [((-29.8, -5, -32), (29.8, 5, -11.4)), ((-16.6, -11, -32), (16.6, 11, -11.4)), ((-8, -8, -12), (8, 8, 10.5))]
def head_case():
    """rounded cabinet with two deep sockets that look along -x"""
    e = lambda c, k: math.copysign(abs(c)**(2/2.6), c)*k; E_ = [(e(math.cos(a), 68), e(math.sin(a), 37.3)) for a in round_(96, .5)]; rg = lambda x, ky, kz: [(x, y*ky, z*kz) for y, z in ccw(E_)]
    b = loft('case', [rg(-47.4, .84, .72), rg(-44, .93, .88), rg(-36, .985, .98), rg(14.6, 1.0, 1.0), rg(18.6, .9, .82)], 'paint'); cut(b, *[cyl('socket', (-60, y, 0), X, 10.4, 44, 48, 'dark') for y in (-32, 32)]); P = [bevel(b, .5, 2, 25)]
    P += [o for y in (-32, 32) for o in (disc((-18, y, 0), (-1, 0, 0), 10.6, 1.2, 'dark', .2, 48), disc((-19, y, 0), (-1, 0, 0), 6, 1.4, 'steel', .4, 40), disc((-20.3, y, 0), (-1, 0, 0), 2.4, .8, 'dark', .15, 6), ring_x2(-42, y, 9.4, 10.7, 13, 'steel'), ring_x2(-46.6, y, 9.8, 13.6, 3, 'frame'))]
    band = lambda x0, x1, k, m, e=.6: bevel(loft('band', [rg(x0, k-.012, k-.012), rg(x0+.6, k, k), rg(x1-.6, k, k), rg(x1, k-.012, k-.012)], m), e*.5, 2, 30); P += [band(-24, -14, 1.02, 'frame'), band(-10, -2, 1.012, 'dark')]
    for s in (1, -1): P += [Hz(rr(-34, y-9, -27, y+9, 1.4), s*32, s*38.4, 'accent' if y else 'frame', .4) for y in (-22, 0, 22)]+[Hz(rr(2, -24, 13, 24, 2), s*34, s*38.4, 'frame', .4)]+[Hz(rr(4, -21+k*7, 11, -17+k*7, 1), s*38, s*39.2, 'dark', .25) for k in range(7)]+[bolt((-19, y, s*37.8), (0, 0, s), 1.2, .9, 'steel', 'hex') for y in (-26, -9, 9, 26)]
    for s in (1, -1): P += [disc((4, s*63, 0), (0, s, 0), 9, 6, 'frame', .6, 48)]+[disc((4, s*68.8, 0), (0, s, 0), 6, 1.2, 'steel', .4, 40), disc((4, s*69.8, 0), (0, s, 0), 2.4, .8, 'dark', .15, 6), Fy(rr(-34, -10, -28, 10, 1.4), s*64, s*67.4, 'dark', .4)]
    P += [Wx(rr(-46, -12, 46, 12, 11, 8), 17, 19.8, 'frame', .7, 3), Wx(rr(-38, -5, 38, 5, 4.6, 8), 19.4, 20.8, 'dark', .4)]
    return join('mac_britacase', flat(P))
def ring_x2(x, y, r0, r1, w, m): return moved([ring(r0, r1, -w/2, w/2, m, .4, 48)], T(x, y, 0) @ R(90, 'Y'))
HCASE = [([(-60, -20), (-32, -37), (32, -37), (60, -20), (60, 20), (32, 37), (-32, 37), (-60, 20)], -46, 18.8), ((-46, -67, -10), (18.8, 67, 10))]
def housing():
    """190 x 128 x 210 shell, open at the top and at +x, with a sloped nose; the game's lamps sit in its lower edge"""
    Q = [(-95.4, 105), (-95.4, 9), (-85.4, -23), (-70.4, -85.6), (-37.6, -100.4), (96.6, -11.6), (96.6, 105)]; b = Fy(Q, -61.6, 61.6, 'paint', 0); cut(b, Fy([(-90, 130), (-90, 9.8), (-80, -20), (-66, -81), (-38, -93.6), (120, 9), (120, 130)], -57, 57, 'dark', 0)); P = [bevel(b, .9, 3, 20)]
    u = Vector((134.2, 0, 88.8)).normalized(); M4 = Matrix(((u.x, 0, u.z, -37.6), (0, 1, 0, 0), (u.z, 0, -u.x, -100.4), (0, 0, 0, 1)))   # x along the slope, z out of it
    if M4.determinant() < 0: M4 = M4 @ Matrix.Diagonal((1, -1, 1, 1))
    Q2 = [Hz([(6, -49), (150, -49), (158, -41), (158, 41), (150, 49), (6, 49)], -1, 4.6, 'frame', 1.2, 3), Hz(rr(14, -40, 62, 40, 5), 4, 6.4, 'paint', .9, 3), Hz(rr(70, -40, 148, 40, 5), 4, 6.4, 'paint', .9, 3)]+[Hz(rr(76+k*11, -32, 81+k*11, 32, 2.4), 6, 7.8, 'dark', .5) for k in range(7)]+[Hz(rr(20, -30+k*22, 56, -14+k*22, 3), 6, 8, 'steel' if k == 1 else 'dark', .6) for k in range(3)]+[bolt((x, s*45, 4.4), Z, 1.7, 1.2, 'steel', 'hex') for x in (10, 42, 66, 110, 146) for s in (1, -1)]
    P += moved(flat(Q2), M4)
    for s in (1, -1):   # sides: ribs, bolts, a hatch
        P += [Fy([(-74, -72), (-38, -88), (92, -3), (92, 6), (-40, -77), (-66, -66)], s*61, s*63.6, 'frame', .8, 3), Fy(rr(-88, 92, 94, 102, 2), s*61, s*63.6, 'frame', .8, 3), Fy(rr(-50, -30, 0, 60, 6), s*61, s*63.2, 'paint', .9, 3), Fy(rr(-44, -24, -6, 54, 4), s*63, s*63.9, 'frame', .4), Fy(rr(-15, 8, -9, 24, 2), s*63.6, s*65.4, 'steel', .5)]+[Fy(rr(16+k*12, 28, 22+k*12, 80, 2.6), s*61, s*62.8, 'dark', .5) for k in range(6)]
        P += [bolt((x, s*61.4, z), (0, s, 0), 1.8, 1.3, 'steel', 'hex') for x, z in ((-78, 80), (-78, 40), (-78, 0), (-68, -52), (-60, 80), (4, 80), (8, 14), (86, 14), (86, 86), (40, 14), (-54, -62))]
    P += [Wx(rr(-50+k*34, 22, -26+k*34, 94, 4), -97.4, -94, 'frame', .8, 3) for k in range(3)]+[Wx(rr(-44+k*34, 28+j*13, -32+k*34, 36+j*13, 2), -98.4, -96.6, 'dark', .4) for k in range(3) for j in range(5)]
    return join('mac_thing', flat(P))
def housing_lamps():
    for s in (1, -1):
        for a in (((-53.2, 24.2, -105), (-51.9, 34.3, -103), (-61.3, 34.5, -98.8), (-62.6, 24.5, -100.8)), ((-83.9, 30.9, -78.8), (-88.1, 31.1, -69.8), (-89.2, 21.3, -70.1), (-85, 21, -79.1))):
            n = np.cross(np.subtract(a[1], a[0]), np.subtract(a[2], a[0])); q = [(x, s*y, z) for x, y, z in a]; w = [(1, 0), (0, 0), (0, 1), (1, 1)]
            if (n[2] > 0) == (s > 0): q, w = q[::-1], w[::-1]
            yield ('textures/sfx/mac_glow', *q, w)
HOUSE = [((-95.4, -61.6, -20), (-89, 61.6, 105)), ((-95.4, 56, -20), (96.6, 61.6, 105)), ((-95.4, -61.6, -20), (96.6, -56, 105)), ([(-61.6, -100), (61.6, -100), (61.6, -76), (-61.6, -76)], -70, 0), ([(-61.6, -60), (61.6, -60), (61.6, -40), (-61.6, -40)], 0, 40)]
def rail_car():
    P = [Hz(rr(-9.4, -11.6, 9.4, 11.6, 1), -7.4, -4, 'dark', .4), bevel(loft('car', [[(x, y, z) for x, y in ccw(rr(-w, -d, w, d, 1.2))] for z, w, d in ((-4.8, 11, 11.8), (-2.8, 16.9, 11.8), (4, 17, 11.9), (7.8, 17, 13.8), (15.8, 17, 13.8))], 'paint'), .5, 3, 25)]
    P += bothy(lambda s: [Fy(rr(-12, 8.6, 12, 14.6, 1), s*13.6, s*14.4, 'frame', .25)]+[Fy(rr(-9.6, 9.4+k*1.7, 9.6, 10.3+k*1.7, .4), s*14.2, s*14.7, 'dark', .12) for k in range(3)]+[Fy([(-9, -5), (9, -5), (7, -.6), (3.6, 1.8), (-3.6, 1.8), (-7, -.6)], s*11.6, s*12.5, 'frame', .3), sd((0, s*12.3, -2), s, 2.2, .8, 'steel', .2, 28), sd((13.2, s*11.6, 1.4), s, .9, .7, 'lamp', .08, 16)]+[bolt((x, s*13.8, z), (0, s, 0), .55, .4, 'steel', 'hex') for x in (-14.8, 14.8) for z in (9.4, 13.8)])
    P += [o for s in (1, -1) for o in (Wx(rr(-10, 8.4, 10, 14.4, 1), s*16.7, s*17.4, 'frame', .25), *[Wx(rr(-8, 9.3+k*1.7, 8, 10.2+k*1.7, .4), s*17.2, s*17.7, 'dark', .12) for k in range(3)], Wx(rr(-9, -1.4, 9, 3, .8), s*16.8, s*17.3, 'dark', .2))]
    P += [Hz(rr(-14, -11, 14, 11, 1.2), 15.6, 16.2, 'frame', .2)]+[Hz(rr(-11, -8+k*5, 11, -5+k*5, 1.2), 16, 16.6, 'dark', .2) for k in range(4)]+[bolt((x, y, 16), Z, .6, .4, 'steel', 'hex') for x in (-12.6, 12.6) for y in (-9.6, 9.6)]
    return join('railpiece', flat(P))
RCAR = [((-17, -12, -3), (17, 12, 8)), ((-17, -14, 7), (17, 14, 16)), ((-10, -12, -7.4), (10, 12, -3))]

# --- the crane of Delta: yellow plate work, joints of bare steel, black hoses ------------------------------------------------------------
def xz(p): return [(x, z) for x, z in p]
def crane_mast():
    """0: channel that rides on the mast, motor block with a counterweight arm"""
    cy = .6; O = [(8.2, 144), (8.5, 47.7), (3.7, 44.6), (1.9, 38.2), (-14.4, 24.9), (-20.9, 24.9), (-24, 45.7), (-26.4, 53.4), (-26.5, 88.9), (-22, 95), (-21.6, 105.8), (-13.4, 143.4), (-12, 144)]; b = Fy(O, cy-26, cy+26, 'paint', 0); cut(b, Fy([(30, 137), (-8, 137), (-14.2, 107), (-17.4, 88), (-17.4, 46), (-14.6, 10), (30, 10)], cy-13.4, cy+13.4, 'dark', 0)); P = [bevel(b, .7, 3, 25)]
    for s in (1, -1):
        y = lambda d: cy+s*(26+d); P += [Fy([(6.6, 112), (6.6, 141), (-10.6, 141), (-16, 115)], y(-.5), y(.7), 'frame', .4, 3), Fy([(-4, 116), (-4, 137), (-9, 137), (-12.4, 119)], y(.4), y(1.2), 'dark', .2), Fy(rr(-1.6, 117, 4, 137, 1), y(.4), y(1.4), 'paint', .3), Fy(rr(-24, 57, 6, 82, 1.6), y(-.5), y(.7), 'frame', .4, 3), Fy(rr(-21, 60, 3, 79, 1.2), y(.4), y(1.3), 'paint', .35)]
        P += moved([Fy(rr(-10, -1.4, 10, 1.4, .8), y(1.1), y(2.1), 'steel', .25)], T(-9, 0, 69.5) @ R(38, 'Y'))+moved([Fy(rr(-10, -1.4, 10, 1.4, .8), y(1), y(2.5), 'steel', .25)], T(-9, 0, 69.5) @ R(-38, 'Y'))
        P += [Fy(rr(-27.4, z, 8.9, z+3, .8), y(-1), y(1.8), 'frame', .4) for z in (52.6, 84.6)]+[Fy([(-18, 34), (-1, 34), (1, 40), (1, 48), (-21, 48)], y(-.5), y(.8), 'accent', .4), sweep(smooth([(4, y(1.6), 110), (-6, y(3.4), 108), (-14, y(3), 98), (-24, y(1.6), 92), (-27.4, y(-4), 86), (-27.4, y(-6), 60)], 40), 1.3, 'rubber', n=14)]
        P += [disc((-7, y(-1), 99), (0, s, 0), 8, 5, 'steel', .6, 44), disc((-7, y(3.9), 99), (0, s, 0), 5.6, 2.2, 'accent', .5, 40), disc((-7, y(6), 99), (0, s, 0), 2.4, 1, 'dark', .2, 6)]+[bolt((-7+6.8*math.cos(a), y(3.9), 99+6.8*math.sin(a)), (0, s, 0), .7, .5, 'steel', 'hex') for a in round_(8)]
        P += [bolt((x, y(z0), z), (0, s, 0), .9, .7, 'steel', 'hex') for x, z, z0 in ((-22, 59.4, .6), (4, 59.4, .6), (4, 80, .6), (-22, 80, .6), (4.6, 114.6, .6), (4.6, 139, .6), (-9, 139, .6), (-14, 37, .7), (-3, 45, .7))]
        # shoulder motor beside the arm
        P += [bevel(cyl('motor', (-29, cy+s*6, 98.4), (0, s, 0), 7.4, 13, 44, 'steel'), .8, 2), disc((-29, cy+s*18.8, 98.4), (0, s, 0), 5, 1.6, 'dark', .4, 36), disc((-29, cy+s*20.2, 98.4), (0, s, 0), 2, .8, 'steel', .15, 6)]
    A = lambda pts, y0, m, e=.6: Fy(pts, cy-y0, cy+y0, m, e, 3)
    P += [A([(-13, 141), (-19.6, 107.6), (-41, 110.4), (-60.8, 113.8), (-62, 118), (-58.6, 138), (-53.8, 148), (-34.4, 144.8), (-26, 142.6)], 13, 'paint', .8), A([(-28.6, 122), (-37.4, 126), (-34.6, 144.8), (-53.8, 148.4), (-58.8, 138), (-61.6, 116), (-41, 111), (-29, 109)], 19, 'paint', .9), A([(-32, 128), (-37.4, 129), (-39.4, 118), (-56, 119), (-53, 140), (-36, 140)], 19.8, 'frame', .4), A([(-61, 114), (-73, 121), (-91, 123.9), (-92.4, 125.8), (-89.4, 138.8), (-87.4, 139.4), (-60, 133)], 7.4, 'dark', .9), A([(-76, 122.6), (-90, 125.6), (-87.6, 137.2), (-73.6, 133.6)], 8.2, 'paint', .6), A([(-15, 138), (-20.6, 112), (-24.6, 112.8), (-19.4, 139)], 21.6, 'frame', .7)]
    P += [A(rr(-54.6, 122, -45, 137, 1.2), 20.6, 'paint', .4)]+[A(rr(-53.2, 123.6+k*4.4, -46.4, 126+k*4.4, .8), 21.1, 'dark', .2) for k in range(3)]+[A([(-64, 117), (-67.6, 118.6), (-65.4, 133), (-61.4, 132)], 10.6, 'steel', .5)]
    P += [Wx(rr(cy-11, 60, cy+11, 82, 1.6), -27.6, -26, 'frame', .4)]+[Wx(rr(cy-9, 62.4+k*4.6, cy+9, 65+k*4.6, .9), -28.3, -27.2, 'dark', .25) for k in range(4)]
    return join('axiscrane0', flat(P))
MAST = [((-26, -25.4, 40), (-17, 26.6, 138)), ((-26, 14, 40), (8.4, 26.6, 144)), ((-26, -25.4, 40), (8.4, -12.8, 144)), ((-26, -25.4, 137), (8.2, 26.6, 144)), ((-61, -18.4, 110), (-20, 19.6, 146)), ((-92, -7, 122), (-61, 8, 138))]
def crane_elbow():
    """1: saddle with two discs"""
    s1 = [(-6.4, 106.2), (-5, 101.6), (-2.6, 88.7), (15, 88.7), (26, 86), (38, 86.6), (44, 105.4), (27, 104.8), (7, 108.4)]; P = [Fy([(-6, 106), (-5, 102), (7, 103.4), (37.8, 103.9), (38.2, 105.4), (27.4, 104.8), (7, 108.4)], -13, 12.6, 'paint', .5, 3)]
    P += bothy(lambda s: [Fy(s1, s*8.4-.15, s*13.7-.15, 'paint', .7, 3), Fy([(-2, 99), (.6, 91), (12, 91), (12, 101)], s*13.4-.15, s*14.3-.15, 'frame', .3), Fy([(1, 97), (2.4, 93), (10, 93), (10, 98)], s*14-.15, s*14.7-.15, 'dark', .2), disc((28, s*13-.15, 93), (0, s, 0), 10.4, 4.4, 'steel', .8, 48), disc((28, s*17.2-.15, 93), (0, s, 0), 8, 1.7, 'frame', .5, 44), disc((28, s*18.8-.15, 93), (0, s, 0), 4, 1, 'steel', .25, 6), *[bolt((28+9*math.cos(a), s*17.3-.15, 93+9*math.sin(a)), (0, s, 0), .7, .5, 'steel', 'hex') for a in round_(6, .5)], Fy([(36, 100), (42.4, 100), (41, 95), (38, 95)], s*13.4-.15, s*14.2-.15, 'accent', .25)])
    P += [Fy([(1, 106.6), (7, 107.6), (24, 104.4), (18, 104)], -6, 6, 'frame', .4)]+[sweep(smooth([(-6, y, 102), (4, y*1.1, 100.4), (14, y, 101), (24, y*.9, 101.6)], 24), 1, 'rubber', n=12) for y in (-5, 5)]
    return join('axiscrane1', flat(P))
CELB = [((-6, -13.8, 102), (44, 13.6, 107)), ((-5, 8.2, 88), (44, 13.6, 105)), ((-5, -13.8, 88), (44, -8.4, 105)), ((18, -20, 83), (38, -8, 100)), ((18, 8, 83), (38, 19.7, 100))]
def crane_fore():
    """2: slim arm with a striped head"""
    P = [slab([(-7.4, -69.3), (10.8, -69.3), (10.8, -6), (-7.4, -6)], 5, 'paint', .6, 3), slab([(-7.3, -11), (10.9, -11), (10.9, -6.2), (14.4, -1.4), (14.4, 3.9), (11, 5.2), (11, 7.3), (3, 6.4), (-2.7, 7.8), (-3.8, 5.6), (-7.3, 5)], 5.9, 'paint', .6, 3)]
    P += [slab(rr(x0, -68.6, x1, -11, .6), 6.2, 'frame', .4) for x0, x1 in ((-7.2, -4.8), (8.4, 10.6))]+[slab(rr(-4, z-1, 8, z+1, .6), 5.8, 'frame', .3) for z in (-16, -30, -42)]+[slab(rr(-2.6, -27.4, 6.4, -18.6, 1), 5.7, 'paint', .3), slab(rr(-3, -40, 1.4, -33, .6), 5.6, 'dark', .2), slab(rr(2.6, -40, 7, -33, .6), 5.6, 'accent', .2)]
    P += bothy(lambda s: [sd((2, s*4.8, -58), s, 6.4, 2.2, 'steel', .5, 40), sd((2, s*6.9, -58), s, 4.6, 1.3, 'frame', .35, 36), sd((2, s*8.1, -58), s, 2, .6, 'dark', .12, 6), sweep(smooth([(-3, s*5.6, -12), (-6, s*7, -18), (-5.4, s*6.8, -30), (-5.8, s*6.8, -46), (-3, s*6, -51)], 30), .8, 'rubber', n=12)]+[bolt((2+5.5*math.cos(a), s*6.9, -58+5.5*math.sin(a)), (0, s, 0), .5, .35, 'steel', 'hex') for a in round_(6)])
    P += [Wx(rr(-3.6, z, 3.6, z+18, 1), -8.1, -7.2, 'frame', .3) for z in (-66, -44)]+[Wx(rr(-3.6, z, 3.6, z+24, 1), 10.6, 11.6, 'dark', .3) for z in (-64, -36)]+[Wx(rr(-3.8, -1, 3.8, 3.4, .8), 14, 14.9, 'steel', .2)]
    return join('axiscrane2', flat(P+hexes(((-5.4, -4), (-5.4, 3), (12, -2.6), (12, 2.4)), 5.9, .6, .45)))
def fore_stripes(v, P, pc):
    x, y, z = P.T; on = (z > -10.6) & (np.modf((x+z+np.abs(y)*.5)/4.4+20)[0] < .5); pc = pc.copy(); pc[on] = (.02, .019, .015); return pc
CFORE = [((-7.4, -6, -69.3), (10.8, 6, 7)), ((-4, -8.4, -65), (8, 8.4, -52))]
def crane_wrist():
    """3: two cheek plates with bearing discs, open between them"""
    q = [(11.2, 10.2), (.4, .2), (0, -1.4), (4.4, -7.5), (-.6, -13.8), (3.2, -15.3), (7.3, -16.8), (12.3, -16.2), (20.1, -8.4), (25.2, -12), (28, -4.7), (25.7, 3.2), (19.4, 9)]; cy = .3
    P = bothy(lambda s: [Fy(q, cy+s*4.8, cy+s*8.6, 'paint', .7, 3), Fy(inset(ccw(q), 1.8), cy+s*8.4, cy+s*9.4, 'frame', .35), disc((14, cy+s*9.2, -1), (0, s, 0), 7, 2, 'steel', .5, 44), disc((14, cy+s*11.1, -1), (0, s, 0), 5.2, 1.2, 'frame', .35, 40), disc((14, cy+s*12.2, -1), (0, s, 0), 2.2, .7, 'dark', .15, 6)]+[bolt((14+6.1*math.cos(a), cy+s*11.1, -1+6.1*math.sin(a)), (0, s, 0), .5, .4, 'steel', 'hex') for a in round_(8)]+[bolt((x, cy+s*9.3, z), (0, s, 0), .55, .4, 'steel', 'hex') for x, z in ((4, -13.4), (23.4, -7), (23.6, 1.6))])
    return join('axiscrane3', flat(P))
CWR = [((3, 5.1, -15), (25.5, 11.7, 9)), ((3, -11.1, -15), (25.5, -4.5, 9))]
def crane_boom():
    """4: channel beam with a hub at one end and a dark tongue at the other"""
    P = [Fy(rr(-48.2, -8.9, -4, 8.9, .5), -1.6, 1.7, 'frame', .3)]
    for s in (1, -1): zz = lambda a, b: (min(s*a, s*b), max(s*a, s*b)); P += [Hz([(-48.3, -5.6), (-26, -5.6), (-20, -8.7), (-7, -8.8), (-7, 8.9), (-20, 8.8), (-26, 5.7), (-48.3, 5.7)], *zz(7.4, 9), 'paint', .4, 3), Hz([(-46, -3.6), (-28, -3.6), (-28, 3.7), (-46, 3.7)], *zz(8.8, 9.6), 'frame', .25), Hz([(-24, -4.6), (-19, -6.6), (-10, -6.6), (-10, 6.7), (-19, 6.7), (-24, 4.7)], *zz(8.8, 9.5), 'accent', .25)]+[bolt((x, y, s*8.9), (0, 0, s), .55, .4, 'steel', 'hex') for x in (-46.8, -26.8) for y in (-4.6, 4.7)]
    P += bothy(lambda s: [Fy(rr(x, -7.6, x+1.8, 7.6, .3), s*1.4, s*5, 'paint', .3) for x in (-48, -37, -26)]+[Fy(rr(-35.4, -4.4, -27.6, 4.4, .8), s*1.5, s*2.8, 'dark', .25), sweep(smooth([(-46, s*3.4, 4.6), (-34, s*4, 5.6), (-22, s*4, 3.6), (-9, s*4.4, 4)], 30), .9, 'rubber', n=12), bevel(cyl('ram', (-46, s*3.4, -3.6), X, 1.2, 36, 20, 'steel'), .15, 1), bevel(cyl('ram', (-32, s*3.4, -3.6), X, 1.9, 18, 24, 'dark'), .3, 1), disc((-1.6, s*4.4, .2), (0, s, 0), 6.6, 1.6, 'steel', .4, 40), disc((-1.6, s*5.9, .2), (0, s, 0), 3.2, .7, 'frame', .2, 32)]+[bolt((-1.6+5*math.cos(a), s*5.9, .2+5*math.sin(a)), (0, s, 0), .55, .4, 'steel', 'hex') for a in round_(6)])
    P += [bevel(cyl('hub', (-1.6, -4.6, .2), Y, 8.8, 9.2, 48, 'steel'), .6, 2), Wx([(-4.6, -5), (-2.4, -.5), (2.5, -.5), (4.8, -5), (2.5, -9.7), (-2.4, -9.7)], -60.3, -47, 'dark', .5, 2), Wx([(-3.2, -5), (-1.6, -1.6), (1.7, -1.6), (3.4, -5), (1.7, -8.6), (-1.6, -8.6)], -60.9, -60, 'steel', .2)]
    return join('axiscrane4', flat(P))
CBOOM = [((-48.3, -5.6, -9), (-26, 5.7, 9)), ((-26, -8.8, -9), (-6, 8.9, 9)), ((-9, -5.7, -8.7), (6.4, 5.9, 9)), ((-60.3, -4.6, -9.7), (-48, 4.8, -.4))]
def crane_finger():
    """5 to 8: flat grip finger"""
    b = slab([(4, -4.4), (9, -4.2), (15, -4.9), (33.5, -5), (33.5, 4.9), (15, 4.8), (9, 4.1), (4, 4.3)], 1.1, 'paint', 0)
    P = [bevel(b, .2, 2, 30), slab(rr(0, -5.3, 5.3, 5, .4), 2.35, 'paint', .35, 3), slab(rr(.8, -3.6, 4.4, 3.4, .5), 2.75, 'frame', .15), slab([(8.6, -2.8), (15.4, -3.7), (32.2, -3.7), (32.2, 3.6), (15.4, 3.6), (8.6, 2.8)], 1.35, 'dark', .1)]+[slab(rr(16.6+k*2.9, -3, 18+k*2.9, 2.9, .4), 1.7, 'rubber', .12) for k in range(5)]
    P += [Wx(rr(-.9, -4, .9, 4, .3), 33.2, 33.7, 'steel', .1)]+hexes(((10.8, 0), (13.6, 0)), 1.35, .45, .3)+hexes(((2.6, 2.2), (2.6, -2.4)), 2.7, .5, .3)
    return join('axiscrane5', flat(P))
CFING = [((0, -2.4, -5.3), (5.3, 2.3, 5)), ((5, -1.1, -5), (33.5, 1.1, 5))]
def crane_base():
    """9: yoke on a round foot"""
    P = [lathe([(.01, -.3), (14.6, -.3), (15.2, .6), (15.2, 15), (.01, 15)], (1, .1, 0), Z, 'frame', .3, 56), lathe([(.01, 14.4), (17.2, 14.4), (18.2, 15.4), (18.2, 21), (17.2, 22.2), (.01, 22.2)], (1, .1, 0), Z, 'dark', .4, 56), ring(14.6, 15.8, 7, 8.6, 'dark', .3, 56), Hz(rr(-23.2, -15.6, 22.4, 15.7, 1), 22, 30.4, 'paint', .7, 3)]
    P += [o for a in range(0, 360, 30) for o in moved([bolt((18.2, 0, 18.2), OX, 1.7, 1, 'steel', 'hex'), Wx(rr(-1.6, 1.6, 1.6, 12.8, .6), 14, 16.4, 'steel' if a % 60 else 'dark', .3)], T(1, .1, 0) @ R(a, 'Z'))]
    P += bothy(lambda s: [Fy(rr(-23, 30, 22.2, 57.4, 1), s*9.9, s*15.2, 'paint', .7, 3)]+[Fy(rr(x0, 28.4, x1, 52.6, .8), s*14.8, s*16.1, 'frame', .4) for x0, x1 in ((-23, -18.6), (17.8, 22.2))]+[Fy(rr(-23, z, 22.2, z+3.6, .8), s*14.8, s*16.2, 'frame', .4) for z in (24.6, 52.8)]+[o for a in (28, -28) for o in moved([Fy(rr(-19, -1.6, 19, 1.6, .8), s*15, s*16.4, 'steel', .35)], T(-.4, 0, 40.6) @ R(a, 'Y'))]+[sd((-.4, s*16, 40.6), s, 4, .9, 'steel', .25, 32), Fy(rr(-6, 47.2, 5.4, 51.4, .5), s*15, s*15.7, 'accent', .15)]+[bolt((x, s*16.1, z), (0, s, 0), .8, .6, 'steel', 'hex') for x in (-20.8, 20) for z in (26.4, 40.6, 54.6)])
    return join('axiscrane9', flat(P))
CBASE = [((-14, -13.7, 0), (16, 13.9, 15)), ((-23.4, -15.8, 15), (22.6, 15.8, 30.5)), ((-23.4, 10, 30), (22.6, 15.8, 57.4)), ((-23.4, -15.8, 30), (22.6, -10, 57.4))]

# --- telepad: round floor and ceiling with a glass wall at the back ------------------------------------------------------------------------
GLOWW, CHI = 'textures/base_wall/lfwall2glow', 'textures/sfx/chiglass1blue'
def drum(z0, z1, side):
    """outer wall of the telepad between z0 and z1, with panels all round"""
    l = lambda p, m, e=.4: lathe(p, (0, 0, 0), Z, m, e, 96); h = z1-z0; P = [l([(75, z0+1), (78.2, z0+1), (78.2, z1-1), (75, z1-1)], 'paint')]+[l([(74.4, a), (79.8, a), (80, a+.4), (80, b-.4), (79.8, b), (74.4, b)], 'frame') for a, b in ((z0, z0+3.6), (z1-3.6, z1), *(((z0+h*.42, z0+h*.42+3), (z0+h*.62, z0+h*.62+3)) if h > 40 else ()))]
    for k in range(24):
        a = 15*k+7.5; P += polar([Wx(rr(-8.4, z0+5, 8.4, z0+h*(.42 if h > 40 else 1)-(2 if h > 40 else 5), 1.2), 77.4, 79.1, 'paint' if k % 3 else 'frame', .3)]+([Wx(rr(-8.4, z0+h*.62+5, 8.4, z1-5, 1.2), 77.4, 79.1, 'paint' if k % 3 != 1 else 'frame', .3)] if h > 40 else []), a)
        P += polar([Wx(rr(-1, z0+h*.4 if h > 40 else z0+11, 1, z0+h*.4+7 if h > 40 else z0+21, .5), 78.6, 79.7, 'dark', .2)], a+7.5)+polar([bolt((78.9, y, z), OX, .5, .35, 'steel', 'socket') for y in (-7, 7) for z in (z0+6.4, z1-6.4)], a)
        if k % 4 == 0: P += polar([Wx(rr(-5, z0+8, 5, z0+14, .8), 78.6, 79.6, 'dark', .2)]+[Wx(rr(-3.8+j*2.6, z0+9.4, -2+j*2.6, z0+12.6, .3), 79.4, 79.9, 'steel' if j else 'accent', .1) for j in range(3)], a)
    return P
def pad():
    l = lambda p, m, e=.4, n=96: lathe(p, (0, 0, 0), Z, m, e, n); P = drum(-32, 0, 1)+drum(128, 200, 1)
    # floor and ceiling: plate, rings, emitters
    P += [l([(.01, -6), (75, -6), (75, -1.4), (.01, -1.4)], 'dark', .2), l([(72, -4), (74.6, -4), (74.6, .1), (72, .1)], 'frame', .3), l([(43, -3), (46, -3), (46, -.4), (43, -.4)], 'steel', .3), l([(.01, -3), (13, -3), (13, -.2), (11.4, .2), (.01, .2)], 'steel', .4, 48), l([(.01, 0), (8, 0), (8, .5), (.01, .5)], 'dark', .15, 48)]
    P += [l([(.01, 137), (75, 137), (75, 134), (.01, 134)][::-1], 'dark', .2), l([(72, 127.9), (74.6, 127.9), (74.6, 136), (72, 136)], 'frame', .3), l([(43, 133), (46, 133), (46, 136), (43, 136)], 'steel', .3), l([(.01, 132.4), (13, 132.4), (14, 133.4), (14, 137), (.01, 137)], 'steel', .4, 48)]
    for k in range(12): P += polar([Hz([(16, -2.6), (42, -8.4), (42, 8.4), (16, 2.6)], -2, -.5, 'paint' if k % 2 else 'frame', .3), Hz(rr(48, -8, 70, 8, 1.6), -2, -.4, 'paint' if k % 3 else 'frame', .35), Hz(rr(48, -8, 70, 8, 1.6), 133, 134.6, 'paint', .35)], 30*k+15)+polar([bolt((59+x, y, -.5), Z, .6, .4, 'steel', 'socket') for x in (-9, 9) for y in (-6.4, 6.4)], 30*k+15)
    for a in range(30, 360, 120): P += polar([disc((59, 0, -1), Z, 6, 1.4, 'steel', .3, 40), disc((59, 0, .3), Z, 4.4, .4, 'lamp', .1, 40), disc((59, 0, 134.6), (0, 0, -1), 7, 1.6, 'steel', .3, 40), disc((59, 0, 133.1), (0, 0, -1), 5, .5, 'lamp', .1, 40)], a)
    P += [l([(.01, 196), (76, 196), (76, 198), (.01, 198)], 'dark', .2)]
    # posts and rails of the glass wall
    P += [Hz(rect(s*74-1.1, -1.1, s*74+1.1, 1.1), 0, 128, 'steel', .25) for s in (1, -1)]+[arc([(73.4, z0), (75.2, z0), (75.2, z1), (73.4, z1)], -180, 0, 'steel', .2, 2, 60) for z0, z1 in ((-.4, 1.8), (126.4, 128.4))]+[polar([Wx(rr(-1, .6, 1, 127.6, .3), 73.5, 75, 'frame', .15)], -90)]
    return join('telepad', flat(P))
def pad_glass():
    yield from ((m, *q, tuple((-u*.35, v*.5) for u, v in w)) for m, *q, w in glass_tube(CHI, (0, 0), 2, 74, 1, 127, 24, (-180, 0)))
    for k in range(48):   # the game's glow ring at the inner edge of floor and ceiling
        a, b = [math.radians(7.5*i) for i in (k, k+1)]; p = lambda r, t, z: (r*math.cos(t), r*math.sin(t), z); v = [i/2*.25 % 1 for i in (k, k+1)]; v[1] = v[0]+.125
        yield (GLOWW, p(72, a, 127.7), p(72, b, 127.7), p(74.4, b, 127.7), p(74.4, a, 127.7), ((.25, v[0]), (.25, v[1]), (.01, v[1]), (.01, v[0]))); yield (GLOWW, p(72, a, .3), p(74.4, a, .3), p(74.4, b, .3), p(72, b, .3), ((.25, v[0]), (.01, v[0]), (.01, v[1]), (.25, v[1])))
PAD = [('column', [(80*math.cos(a), 80*math.sin(a)) for a in round_(16)], z0, z1) for z0, z1 in ((-32, 0), (128, 200))]+[('column', ccw([(r*math.cos(a), r*math.sin(a)) for a, r in ((t0, 73), (t0, 75), (t1, 75), (t1, 73))]), 0, 128) for k in range(12) for t0, t1 in [(math.pi+k*math.pi/12, math.pi+(k+1)*math.pi/12)]]
def pad_door():
    """a quarter of the round glass door, from -x to +y"""
    P = [Hz(rect(x-1.2, y-1.2, x+1.2, y+1.2), 0, 128, 'steel', .25) for x, y in ((-76, 0), (-1.2, 76))]+[arc([(75, z0), (77, z0), (77, z1), (75, z1)], 91.5, 178.5, 'steel', .2, 2, 40) for z0, z1 in ((0, 2.4), (62.4, 64.2), (125.6, 128))]+polar([Wx(rr(-2, 48, 2, 78, .8), 75, 78.2, 'frame', .35), Wx(rr(-.9, 52, .9, 74, .6), 77.8, 79.6, 'dark', .3)], 97)+[bolt((76.4*math.cos(a), 76.4*math.sin(a), z), (math.cos(a), math.sin(a), 0), .4, 1, 'steel', 'socket') for a in np.radians((105, 120, 135, 150, 165)) for z in (1.2, 126.8)]
    return join('telepadindoor', flat(P))
def pad_door_glass(): yield from ((m, *q, tuple((-u*.35, v*.5) for u, v in w)) for m, *q, w in glass_tube(CHI, (0, 0), 2, 76, 2, 126, 14, (91, 179)))
PADDOOR = [('column', ccw([(r*math.cos(a), r*math.sin(a)) for a, r in ((t0, 75), (t0, 77), (t1, 77), (t1, 75))]), 0, 128) for k in range(6) for t0, t1 in [(math.pi/2+k*math.pi/12, math.pi/2+(k+1)*math.pi/12)]]

# --- the big teleporter ------------------------------------------------------------------------------------------------------------------
DA, DC = Vector((-.56, -.69, -.46)).normalized(), Vector((202.3, 251.5, 188))
def dish_frame():
    u = DA.cross(Vector((0, 0, 1))).normalized(); v = DA.cross(u); m = Matrix((u, v, DA)).transposed().to_4x4(); m.translation = DC; return m
def tele_dishes():
    """one of the two dishes with its arm to the wall; the other one is its mirror image"""
    l = lambda p, m, e=.8, n=80: lathe(p, (0, 0, 0), Z, m, e, n)
    Q = [l([(.01, -33), (59, -33), (93.4, -21), (93.8, -18), (93.8, 8), (92.4, 11), (82, 27.8), (79, 27.8), (78, 24), (57, -3), (.01, -3)], 'paint'), l([(80, 24), (84, 25), (84.6, 28.4), (82, 30), (78.4, 29.4)], 'steel', .6), l([(92, -14), (95.4, -13), (95.4, -9), (92, -8)], 'frame', .8), l([(92, 0), (95.4, 1), (95.4, 5), (92, 6)], 'frame', .8), l([(.01, -3.4), (54, -3.4), (54, -1), (.01, -1)], 'dark', .5), l([(33, -2), (38, -2), (38, 1), (33, 1)], 'steel', .5), l([(.01, -2), (14, -2), (14, 3), (11, 6), (.01, 6)], 'steel', .8, 48), l([(.01, 5), (6, 5), (6, 12), (3, 16), (.01, 17)], 'accent', .6, 40)]
    for k in range(16): Q += polar([Wx(rr(-13, -7, 13, -1.4, 1.4), 92.6, 95, 'dark' if k % 4 == 0 else 'paint', .4)]+([Wx(rr(-9+j*6, -5.8, -6+j*6, -2.6, .6), 94.6, 95.8, 'accent' if j == 0 else 'steel', .25) for j in range(4)] if k % 4 == 0 else [Wx(rr(-9, -5.4, 9, -3, 1), 94.6, 95.6, 'frame', .3)]), 22.5*k)
    for k in range(12):
        Q += polar([bevel(loft('blade', [[(r-1.4*dz, y, z+1.4*dr) for y in (-6*w, 6*w)]+[(r+1.2*dz, y, z-1.2*dr) for y in (6*w, -6*w)] for r, z, w in ((59, 0, .7), (76, 21.6, 1))for dr, dz in [(.62, .78)]], 'frame'), .5, 2)], 30*k)+polar([Hz(rr(40, -5, 52, 5, 1.6), -1.4, .6, 'paint' if k % 3 else 'steel', .5)], 30*k+15)
        Q += [bolt((89*math.cos(a), 89*math.sin(a), 14.6), (math.cos(a)*.8, math.sin(a)*.8, .6), 1.5, 1.2, 'steel', 'hex') for a in (math.radians(30*k),)]
    # hub behind the dish
    Q += [l([(.01, -50), (38, -50), (44, -46), (50, -34), (50, -31), (.01, -31)], 'frame', 1.2, 48), l([(48, -38), (54, -38), (54, -33), (48, -33)], 'steel', .8, 48)]+[bolt((51*math.cos(a), 51*math.sin(a), -37.6), (0, 0, -1), 1.8, 1.4, 'steel', 'hex') for a in round_(12)]
    P = moved(flat(Q), dish_frame())
    # arm: two lengths of box beam, collars, hoses
    S = [[(203, 292, 240), (222, 306, 178), (266, 288, 198), (244, 280, 248)], [(165.4, 373.8, 237.3), (188.5, 387.7, 188.5), (211.3, 415.6, 207.2), (188.2, 401.7, 256)], [(107.9, 428.6, 225.9), (130.9, 442.5, 177), (153.7, 470.4, 195.7), (130.7, 456.4, 244.6)]]
    def sect(i, t, k):
        q = [Vector(a).lerp(Vector(b), t) for a, b in zip(S[i], S[i+1])]; c = sum(q, Vector())/4; return [c+(p-c)*k for p in q]
    def tube4(a, b, m, e): return bevel(loft('arm', [[tuple(p) for p in r] for r in (a, b)], m), e, 3, 20)
    P += [tube4(sect(0, -.1, .96), sect(0, 1, .96), 'paint', 2.4), tube4(sect(1, 0, .96), sect(1, 1, .96), 'paint', 2.4)]+[tube4(sect(i, t, k), sect(i, t+w, k), m, 1) for i, t, w, k, m in ((0, .06, .1, 1.05, 'frame'), (0, .4, .06, 1.03, 'steel'), (0, .88, .12, 1.07, 'frame'), (1, .0, .13, 1.07, 'frame'), (1, .46, .07, 1.03, 'steel'), (1, .86, .14, 1.08, 'frame'))]
    for i, (a, b) in ((0, (.5, .84)), (1, (.18, .42)), (1, (.56, .82))):   # plates on the four sides of the beam
        for j in range(4):
            q = [sect(i, t, .96)[(j+d) % 4] for t in (a, b) for d in (0, 1)]; c = sum(q, Vector())/4; o = sum(sect(i, (a+b)/2, 1), Vector())/4; n = (q[1]-q[0]).cross(q[2]-q[0]).normalized(); n = n if n.dot(c-o) > 0 else -n
            f = [c+(p-c)*.8 for p in (q[0], q[1], q[3], q[2])]; P += [bevel(loft('plate', [[tuple(p+n*d) for p in f] for d in (-1, 1.4)], 'frame' if (i+j) % 2 else 'dark'), .5, 2)]+[bolt(tuple(c+(p-c)*.88+n*1.3), tuple(n), 1.3, 1, 'steel', 'hex') for p in f]
    L = [sect(0, t, 1.12)[3] for t in (.0, .3, .6, 1)]+[sect(1, t, 1.12)[3] for t in (.3, .6, 1)]; P += [sweep(smooth([tuple(p+Vector((0, 0, d))) for p in L], 50), 2.4, 'rubber', n=16) for d in (-9, -15)]
    return join('teleporterxl_arms', flat(P))
TARMS = [c for s in (1, -1) for c in (((min(s*130, s*275), 178, 118), (max(s*130, s*275), 325, 258)), ((min(s*165, s*262), 290, 170), (max(s*165, s*262), 416, 256)), ((min(s*108, s*211), 374, 177), (max(s*108, s*211), 470, 256)))]
def tele_floor():
    """two plates of the teleporter's floor: a round-nosed one and a straight one"""
    nose = [(-96, 466.4), (96, 466.4), (96, 317)]+[(96*math.cos(a), 317-96*math.sin(a)) for a in np.linspace(.05, math.pi-.05, 40)]+[(-96, 317)]; nose = ccw(nose); back = ccw(rect(-96, 468.3, 96, 610.4)); up = lambda q, d, z: [(x, y, z) for x, y in inset(q, d)]
    P = []
    for q, m in ((nose, 'paint'), (back, 'paint')): P += [bevel(loft('slab', [up(q, 1, -14), up(q, 0, -12.4), up(q, 0, 3.6)], 'frame'), .3, 2, 25), bevel(loft('rim', [up(q, .8, 3), up(q, 0, 4.2), up(q, 0, 17.6), up(q, 13, 28.6), up(q, 15, 28.6)], 'accent'), .8, 3, 25), bevel(loft('top', [up(q, 13.6, 25), up(q, 13.6, 28.8), up(q, 14.6, 29.8)], 'dark'), .2, 2, 25)]
    l = lambda p, m, e=.4: lathe(p, (0, 322, 0), Z, m, e, 72)
    P += [l([(48, 29), (56, 29), (56, 31.4), (54.6, 32), (49.4, 32), (48, 31.4)], 'steel', .4), l([(.01, 28), (47, 28), (47, 30.8), (.01, 30.8)], 'paint', .3), l([(26, 30), (30, 30), (30, 31.6), (26, 31.6)], 'frame', .3), l([(.01, 30), (10, 30), (10, 32), (.01, 32)], 'steel', .4)]+[o for k in range(12) for o in moved([Hz(rr(33, -5, 44, 5, 1.4), 30, 31.5, 'frame' if k % 3 else 'dark', .35), bolt((52, 0, 31.8), Z, 1.2, .8, 'steel', 'hex')], T(0, 322, 0) @ R(30*k, 'Z'))]
    P += [Hz([(-52, 396), (-30, 396), (-18, 406), (18, 406), (30, 396), (52, 396), (52, 448), (-52, 448)], 29, 31, 'paint', .5, 3), Hz(rr(-40, 414, 40, 440, 3), 30.6, 31.8, 'dark', .4)]+[Hz(rr(-36+k*10.4, 417, -30+k*10.4, 437, 1.6), 31.4, 32.4, 'steel', .3) for k in range(7)]+[Hz(rr(s*70-6, 380, s*70+6, 456, 3), 29, 31, 'frame', .5) for s in (1, -1)]
    P += [Hz(rr(-74, 488, 74, 594, 5), 29, 30.8, 'paint', .5, 3)]+[Hz(rr(-64+k*33, 496, -37+k*33, 586, 3), 30.4, 31.8, 'dark' if k % 2 else 'frame', .4, 3) for k in range(4)]+[Hz(rr(-60+k*33, 502+j*12, -41+k*33, 508+j*12, 2), 31.4, 32.6, 'steel', .3) for k in (1, 3) for j in range(7)]
    P += [Fy(rr(-60+k*30, 6, -40+k*30, 15.6, 1.4), 609, 611.6, 'dark', .4) for k in range(5)]+[Wx(rr(y, 5.6, y+26, 15.4, 1.6), s*95, s*97, 'frame', .4) for s in (1, -1) for y in (334, 372, 410, 482, 520, 558)]+[Wx(rr(y+4, 8, y+22, 13, 1.2), s*96.6, s*97.8, 'dark', .3) for s in (1, -1) for y in (334, 410, 520)]
    P += [o for a in (-130, -110, -90, -70, -50) for o in moved([Wx(rr(-9, 5, 9, 15.6, 1.4), 95, 97.2, 'steel' if a in (-110, -70) else 'frame', .4)], T(0, 317, 0) @ R(a, 'Z'))]
    return join('teleporterxl_bot', flat(P))
TFLOOR = [('column', ccw([(-96, 466.4), (96, 466.4), (96, 317), (83, 272), (56, 239), (0, 221), (-56, 239), (-83, 272), (-96, 317)]), -14, 29), ((-96, 468.3, -14), (96, 610.4, 29))]
def tele_top():
    """half of it, x > 0. 873 long: a tapered beam on a rounded head, a gate behind it, two clamp arms that reach forward"""
    full = lambda y, q: [(x, y, z) for x, z in q]+[(-x, y, z) for x, z in q[::-1]]; body = lambda secs, m, e: bevel(loft('beam', [full(y, q) for y, q in secs], m), e, 3, 18)
    BEAM = [(-243, [(18, 332), (32, 340), (34, 358), (34, 375), (26, 383)]), (-100, [(25.7, 311), (40, 320.5), (43.7, 358), (45.8, 375), (34.8, 383.6)]), (30, [(30, 289), (46.6, 296), (50, 345), (53, 373), (41.6, 383.7)]), (92, [(32, 262), (50, 272), (54, 345), (57, 373), (43.5, 383.7)]), (150, [(32, 296), (46, 304), (56, 345), (61, 373), (48, 384)]), (236, [(36, 300), (50, 310), (64, 345), (70, 380), (56, 396)])]
    P = [body(BEAM, 'accent', 2)]; at_ = lambda y: [tuple(np.array(a)*(1-t)+np.array(b)*t for a, b in zip(q0, q1)) for (y0, q0), (y1, q1) in zip(BEAM, BEAM[1:]) if y0 <= y <= y1 for t in [(y-y0)/(y1-y0)]][0]
    P += [bevel(loft('hoop', [full(y+d, [((x)*k+ox, (z-352)*k+352) for x, z in at_(y)]) for d, k, ox in ((-w, 1.0, 0), (-w+1, 1.07, .6), (w-1, 1.07, .6), (w, 1.0, 0))], m), .5, 2, 25) for y, w, m in ((-236, 6, 'steel'), (-190, 3, 'frame'), (-60, 3, 'frame'), (60, 5, 'steel'), (170, 6, 'frame'))]
    for y0, y1, m in ((-178, -72, 'frame'), (-46, 44, 'frame'), (76, 152, 'dark')):   # panels along the side of the beam
        a, b = at_(y0), at_(y1); f = lambda q, t, o: (q[1][0]*(1-t)+q[3][0]*t+o, q[1][1]*(1-t)+q[3][1]*t); g = lambda q, o: [f(q, .3, o), f(q, .82, o)]
        P += [bevel(loft('panel', [[(x, y, z) for y, q, i in ((y0, a, 0), (y1, b, 0), (y1, b, 1), (y0, a, 1)) for x, z in [g(q, o)[i]]] for o in (-1, 2.4)], m), .7, 2, 25)]
    P += [Hz(rr(-2, y, 22, y+26, 4), 382.6, 386, 'frame', .8, 3) for y in (-170, -130, -20, 16)]+[Hz(rr(-2, y+5, 16, y+9, 1.6), 385.6, 387, 'dark', .4) for y in (-170, -130, -20, 16)]+[sweep(smooth([(16, -238, 332), (18, -150, 318), (20, -40, 303), (22, 40, 284), (22, 96, 254), (30, 160, 280), (36, 226, 292)], 60), 5, 'rubber', n=18)]
    HEAD = [(222, [(38, 236), (78, 256), (88, 310), (80, 360), (60, 392)]), (238, [(56, 224), (92, 256), (106, 322), (96, 372), (72, 402)]), (300, [(74, 224), (112, 258), (122, 326), (114, 376), (86, 409)]), (400, [(94, 224), (138, 256), (137, 318), (124, 371), (91, 409)]), (480, [(94, 224), (138, 256), (137, 318), (122, 371), (91, 409)])]
    P += [body(HEAD, 'accent', 3), body([(396, [(96, 226), (141, 257), (140, 318), (127, 372), (93, 411)]), (398, [(96, 224), (143, 256), (142, 319), (128, 374), (94, 413)]), (414, [(96, 224), (143, 256), (142, 319), (128, 374), (94, 413)]), (416, [(96, 226), (141, 257), (140, 318), (127, 372), (93, 411)])], 'frame', 1), Hz([(-2, 278), (40, 282), (54, 300), (54, 330), (40, 342), (-2, 346)], 405, 415, 'frame', 2, 3), Hz([(-2, 290), (34, 293), (42, 304), (42, 324), (34, 334), (-2, 336)], 414, 417, 'dark', 1)]
    # eye on the side of the head, with its dark bay
    e = lambda x, y, z, r, h, m, n=56, c=1: disc((x, y, z), OX, r, h, m, c, n)
    P += [Wx([(236, 262), (300, 254), (356, 262), (372, 300), (352, 346), (300, 362), (246, 350), (226, 304)], 88, 132, 'frame', 3, 3), e(131, 298, 308, 38, 5, 'steel'), e(135.6, 298, 308, 31, 3, 'dark'), e(138, 298, 308, 24, 5, 'steel'), e(142.6, 298, 308, 17, 2, 'frame'), e(144.2, 298, 308, 11, 2.4, 'dark'), e(146.2, 298, 308, 6, 1.6, 'steel', 6)]+[bolt((135.8, 298+34.6*math.cos(a), 308+34.6*math.sin(a)), OX, 2, 1.5, 'steel', 'hex') for a in round_(12)]+[o for k in range(6) for o in moved([Wx(rr(-3, 19, 3, 29, 1), 138, 141.6, 'frame', .6)], T(0, 298, 308) @ R(60*k+30, 'X'))]
    # shoulder with the clamp arm's joint
    P += [Fy([(98, 226), (100, 180), (118, 148.4), (139, 148), (159, 159.6), (159, 232), (139, 245), (120, 248)], 328, 545, 'accent', 3, 3), e(158, 436, 196, 44, 5, 'frame'), e(162.6, 436, 196, 37, 3, 'accent'), e(165, 436, 196, 25, 5, 'steel'), e(169.6, 436, 196, 17, 1.6, 'dark'), e(171, 436, 196, 7, 1.6, 'steel', 6)]+[bolt((162.8, 436+40.4*math.cos(a), 196+40.4*math.sin(a)), OX, 2.2, 1.6, 'steel', 'hex') for a in round_(14)]+[Wx(rr(346, 176, 380, 222, 5), 159, 162, 'frame', 1), Wx(rr(350, 182, 376, 186, 1.6), 161.4, 163, 'dark', .4), Wx(rr(350, 192, 376, 196, 1.6), 161.4, 163, 'dark', .4), Wx(rr(350, 202, 376, 206, 1.6), 161.4, 163, 'dark', .4), Wx(rr(350, 212, 376, 216, 1.6), 161.4, 163, 'dark', .4)]
    ARM = [(255, 15), (267, 1), (336, 1), (437.6, 85), (443, 111), (476, 138), (492, 186), (470, 232), (404, 232), (392, 180), (404, 130), (398, 106), (366, 77), (345, 81), (316, 58), (267, 58), (255, 43)]
    P += [Wx(ARM, 102, 138, 'accent', 3, 3), Wx([(262, 18), (270, 8), (332, 8), (352, 24), (338, 50), (318, 50), (270, 50), (262, 40)], 99, 141, 'frame', 2, 3), Wx([(356, 32), (430, 92), (420, 104), (372, 66), (352, 64), (344, 58)], 99.4, 140.6, 'frame', 1.6, 3), Wx([(412, 118), (440, 122), (464, 146), (470, 190), (412, 190), (414, 140)], 99.4, 140.6, 'frame', 1.6, 3), Wx(rr(274, 16, 322, 42, 6), 97.6, 142.4, 'dark', 1), Hz(rr(104, 262, 136, 334, 5), -.2, 4, 'rubber', .8)]
    P += [Wx(rr(280+k*10, 20, 285+k*10, 38, 1.6), 141, 143.8, 'steel', .5) for k in range(4)]+[e(140, 392, 80, 9, 3, 'steel', 40, .8), e(142.6, 392, 80, 4, 1.4, 'dark', 6, .3), e(140, 440, 160, 13, 3, 'steel', 44, .8), e(142.6, 440, 160, 6, 1.6, 'dark', 6, .4), sweep(smooth([(144, 300, 46), (149, 340, 74), (150, 390, 108), (152, 410, 150), (150, 404, 180)], 40), 3.6, 'rubber', n=16), sweep([(103, 330, 66), (100, 396, 120)], 4.4, 'steel', n=20), sweep([(101.6, 363, 93), (100, 396, 120)], 6.6, 'dark', n=20)]
    # gate at the back
    G = [(96, 2), (126, 0), (126, 37), (116, 37), (116, 174), (160, 174), (160, 217), (169, 229), (169, 305), (160.4, 316.4), (144, 317), (136.6, 362), (122.6, 362), (107.4, 399), (91.4, 409), (-2, 409), (-2, 224), (64, 224), (80, 219.6), (91.8, 208), (96, 192)]; P += [Fy(G, 470, 628, 'accent', 2, 3), Fy([(-2, 0), (118, 0), (118, 226), (-2, 226)], 610, 629.6, 'dark', 1), Fy([(94, 0), (128, 0), (128, 172), (163, 172), (163, 218), (172, 230), (172, 304), (163, 318.6), (146, 319), (139, 364), (124, 365), (109, 401), (92.4, 411.6), (-2, 411.6), (-2, 402), (90, 402), (102, 393), (118, 354), (132, 354), (139, 311), (158, 310), (163, 303), (163, 232), (154, 220), (154, 180), (110, 180), (110, 44), (94, 44)], 462, 474, 'frame', 1.6, 3)]
    P += [Fy([(-2, 224.4), (64, 224.4), (81, 219.8), (92.4, 208), (96.4, 192), (96.4, 4), (92, 4), (92, 191), (88.6, 205), (78, 215.8), (63, 219.8), (-2, 219.8)], 476, 606, 'steel', .8)]+[Wx(rr(486+k*24, 20, 502+k*24, 180, 4), 90.6, 93, 'dark', .8) for k in range(5)]+[Wx(rr(490+k*24, 30, 498+k*24, 170, 3), 89.8, 91.6, 'lamp', .3) for k in (1, 3)]
    P += [Fy(rr(-2, 20+k*48, 80, 58+k*48, 5), 607, 612, 'frame', 1, 3) for k in range(4)]+[Fy(rr(6+j*18, 27+k*48, 18+j*18, 51+k*48, 2), 605.6, 608.6, 'dark', .5) for k in range(4) for j in range(4)]
    P += [e(166, 570, 267, 40, 7, 'frame'), e(172.4, 570, 267, 33, 4, 'accent'), e(175.8, 570, 267, 22, 4, 'steel'), e(179.4, 570, 267, 9, 2, 'dark', 6)]+[bolt((172.6, 570+36.4*math.cos(a), 267+36.4*math.sin(a)), OX, 2.2, 1.6, 'steel', 'hex') for a in round_(12)]+[Wx(rr(486, 236, 516, 298, 5), 168, 171, 'frame', 1)]+[Wx(rr(490, 242+k*11, 512, 247+k*11, 2), 170.4, 172, 'dark', .5) for k in range(5)]+[Wx(rr(486, 60, 612, 160, 8), 115, 118.6, 'frame', 1.2, 3), Wx(rr(500, 72, 540, 148, 5), 118, 120, 'dark', .8), Wx(rr(552, 72, 600, 148, 5), 118, 120, 'paint', .8)]+[Wx(rr(556+k*11, 80, 562+k*11, 140, 2), 119.6, 121, 'dark', .5) for k in range(4)]+[Hz(rr(-2, 500+k*40, 60, 522+k*40, 5), 408, 412, 'frame', 1) for k in range(3)]
    return halfx(join('teleporterxl_top', flat(P)))
TTOP = [((-50, -243, 310), (50, 236, 384)), ((-125, 222, 224), (125, 480, 409)), ((-169, 470, 224), (169, 630, 409))]+[c for s in (1, -1) for c in (((min(s*96, s*160), 328, 174), (max(s*96, s*160), 630, 245)), ((min(s*96, s*126), 470, 0), (max(s*96, s*126), 630, 174)), ((min(s*102, s*138), 255, 0), (max(s*102, s*138), 345, 58)), ((min(s*102, s*138), 392, 85), (max(s*102, s*138), 480, 200)), ('column', ccw([(s*102, 330), (s*138, 330), (s*138, 440), (s*102, 440)]), 40, 85))]+[((-118, 610, 0), (118, 630, 224))]

# --- small ones ------------------------------------------------------------------------------------------------------------------------
def air_tank():
    """74 high: orange bottle with a valve, a gauge, and a breathing mask on its hose"""
    l = lambda p, m, e=.1, n=48, c=(0, 0, 0): lathe(p, c, Z, m, e, n); neck = [(8.3*math.cos(t)**.8, 53+11*math.sin(t)) for t in np.linspace(0, 1.12, 14)]
    P = [l([(.01, .8), (4, .8), (6.4, 0), (7.4, 0), (8.3, 1.2), (8.3, 53)]+neck+[(3.4, 63.4), (.01, 63.4)], 'paint', 0), l([(8.2, 1.6), (8.7, 1.8), (8.7, 5.6), (8.2, 5.8)], 'rubber', .1), l([(8.2, 44), (8.5, 44.1), (8.5, 47.4), (8.2, 47.5)], 'frame', .05), l([(8.2, 14), (8.5, 14.1), (8.5, 15.4), (8.2, 15.5)], 'frame', .05), l([(.01, 62.6), (3.7, 62.6), (3.7, 64.6), (2.4, 65.8), (.01, 65.8)], 'steel', .15), l([(.01, 65), (1.5, 65), (1.5, 71.2), (.6, 71.6), (.6, 72.4), (.01, 72.4)], 'steel', .12, 32)]
    P += [bevel(cyl('cross', (0, -3.6, 68), Y, 1.15, 7.2, 24, 'steel'), .15, 1), bevel(cyl('nut', (0, -3.6, 68), Y, 1.7, 1.6, 6, 'steel'), .15, 1), bevel(cyl('nut', (0, 2, 68), Y, 1.7, 1.6, 6, 'steel'), .15, 1), bevel(cyl('stem', (0, -10, 68), Y, .55, 7, 16, 'steel'), .05, 1), lathe([(.01, -.5), (2.1, -.5), (2.1, .5), (1.8, .7), (.01, .7)], (0, -11.6, 68), Vector((0, -1, .0)), 'dark', .1, 32), lathe([(.01, 0), (1.7, 0), (1.7, .25), (.01, .25)], (0, -12.25, 68), Vector((0, -1, 0)), 'lamp', .05, 32), Fy(rr(-.15, 68, .15, 69.2, .1), -12.62, -12.45, 'rubber', 0)]
    P += [l([(.01, 72.3), (1.4, 72.3), (2.5, 72.7), (2.5, 73.3), (1.4, 73.9), (.01, 73.9)], 'accent', .15, 32)]+[bolt((2.4*math.cos(a), 2.4*math.sin(a), 72.6), Z, .35, .7, 'accent') for a in round_(8)]
    H = Matrix(((1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1))); m = T(6.6, -7, 61) @ R(-38, 'Z') @ R(118, 'X')
    P += moved([bevel(loft('mask', [[(x*k, y*k-o, z) for x, y in rr(-2.5, -3.2, 2.5, 3.2, 2.2, 8)] for z, k, o in ((0, 1.0, 0), (1.4, .96, 0), (2.8, .72, .3), (3.4, .4, .4))], 'rubber'), .1, 1, 40), bevel(cyl('valve', (0, -.6, 3), Z, 1.2, 1.4, 28, 'dark'), .15, 1), bevel(cyl('valve', (0, 1.4, 2.4), Vector((0, .7, .7)), .7, 1.6, 20, 'steel'), .1, 1)], m)
    P += [sweep(smooth([(1.4, 0, 69.4), (5, -1.6, 71.6), (8, -4.6, 70), (9.8, -7.4, 65), (8.6, -8.6, 61.6)], 30), .5, 'rubber', n=12), sweep(smooth([(4.6, -8.6, 62.4), (1, -9, 58.6), (-3.4, -7.8, 60), (-1.4, -3, 64.8), (2.6, -.6, 64.8)], 40), .28, 'frame', n=8)]
    return join('airtank', flat(P))
ATANK = [('column', ccw([(8.3*math.cos(a), 8.3*math.sin(a)) for a in round_(8)]), 0, 60), ((-3, -9, 60), (9, 4, 74))]
def folding_desk():
    """133 wide angular table on two raked legs"""
    top = [(-66.5, -13), (-46.7, -13), (-28.3, -31.3), (28.3, -31.3), (46.7, -13), (66.5, -13), (15.6, 37.9), (-15.6, 37.9)]; P = [Hz(top, 33.8, 35.3, 'frame', .3, 3), Hz(inset(top, 1.3), 35, 35.6, 'dark', .1), Hz([(-52, -10), (-45, -10), (-26, -28.6), (26, -28.6), (45, -10), (52, -10), (12.6, 31), (-12.6, 31)], 35.2, 35.8, 'paint', .15)]
    P += [Hz(rr(-17, -20, 17, -2, 1), 35.7, 36, 'dark', .1), Hz(rr(-9, 14, 9, 21, 1.6), 35.6, 36.2, 'steel', .15), Hz(rr(-7.4, 15.4, 7.4, 19.6, 1.2), 36, 36.4, 'dark', .1)]+[bolt((x, y, 35.6), Z, .6, .3, 'steel', 'socket') for x, y in ((-58, -10.6), (58, -10.6), (-13.6, 34.6), (13.6, 34.6), (-28, -29.4), (28, -29.4))]
    P += [Hz([(-24, -26), (24, -26), (24, 26), (10, 32), (-10, 32), (-24, 26)], 32.4, 34, 'frame', .4), Fy(rr(-20, 30.6, 20, 33, .6), -28, -27, 'dark', .2)]
    for s in (1, -1):
        P += [Wx([(-17.2, 2), (-2.2, 2), (14.6, 22), (15, 28), (15, 33.6), (4, 33.6), (4, 28)], s*29.1, s*31.2, 'paint', .35, 3), Wx([(-12.6, 4.6), (-4.4, 4.6), (10, 21.8), (10.4, 26), (5.6, 26)], s*31, s*31.7, 'frame', .2), Hz(rr(s*30.1-2.6, -20, s*30.1+2.6, 20, 1), 0, 2, 'paint', .5, 3), Hz(rr(s*30.1-3.2, 1, s*30.1+3.2, 9, .8), 31.6, 33.8, 'steel', .3)]+[Hz(rr(s*30.1-3, y-3, s*30.1+3, y+3, 1), 0, 2.4, 'rubber', .4) for y in (-17.4, 17.4)]+[bolt((s*31.6, y, z), (s, 0, 0), .7, .5, 'steel', 'hex') for y, z in ((7, 23.6), (-8.6, 6.2), (6.4, 31), (12.4, 31))]
    P += [bevel(cyl('bar', (-29.6, 13.1, 25.2), X, 1.7, 59.2, 28, 'steel'), .1, 1)]+[bevel(cyl('bar', (s*28.4-.8, 13.1, 25.2), X, 2.4, 1.6, 28, 'frame'), .2, 1) for s in (1, -1)]+[sweep(smooth([(10, 25, 32.4), (12, 18, 28.6), (20, 14.6, 28), (27, 12.6, 30)], 24), .5, 'rubber', n=10)]
    return join('gendesk3', flat(P))
FDESK = [('column', ccw([(-66.5, -13), (-46.7, -13), (-28.3, -31.3), (28.3, -31.3), (46.7, -13), (66.5, -13), (15.6, 37.9), (-15.6, 37.9)]), 33.8, 35.8), ([(-17.2, 0), (-2.2, 0), (15, 28), (15, 33.8), (4, 33.8), (4, 28)], 28, 32), ([(-17.2, 0), (-2.2, 0), (15, 28), (15, 33.8), (4, 33.8), (4, 28)], -32, -28)]
