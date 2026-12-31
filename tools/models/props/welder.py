# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The welding robots and the canister carrier of Alpha Labs 4; the fuel rods of EnPro with their turning door and ejector."""
from science import *
from consoles2 import arc

# --- welding robot: hangs from the ceiling on a mast; pivot, arm, cover and claws are models of their own -------------------------
def weld_main():
    """head in the yz plane: dark motor at -y, orange yoke across it, claws sit on both ends"""
    dark = [(-40, -8), (-27, 2.6), (-18, 3), (2, -19), (4, -31.6), (-4, -32.5), (-24, -32.5), (-40, -24)]; yoke = [(-28, 3.5), (-28, 12), (-24, 15.6), (4, 15.6), (26.7, -8), (38, -8), (40, -9.5), (40, -21.9), (38, -24), (3.9, -24), (-1.5, -20), (-19, 3.5)]
    pin = lambda y: W(rr(y-3.1, -20, y+3.1, -12, .8), -9, 9, 'dark', 0)
    d = loft('motor', [[(x, y, z) for y, z in ccw(q)] for x, q in ((-6.2, inset(ccw(dark), 1.6)), (-4.6, ccw(dark)), (4.6, ccw(dark)), (6.2, inset(ccw(dark), 1.6)))], 'dark'); cut(d, pin(-35)); y_ = W(ccw(yoke), -6, 6, 'paint', 0); cut(y_, pin(35.2)); P = [bevel(d, .4, 3, 25), bevel(y_, .5, 3, 25)]
    S = [W(rr(5, -19.6, 27, -13.4, 2.6), 5.6, 6.4, 'frame', .2), W(rr(7, -18, 25, -15, 1.4), 6.2, 6.9, 'dark', .15), disc((5.6, 2.6, -2.8), OX, 3.6, 1, 'frame', .25, 40), disc((6.4, 2.6, -2.8), OX, 2.4, .7, 'steel', .2, 6), W(rr(-23, 5.6, -3, 12.4, 1.4), 5.7, 6.5, 'paint', .25), W(rr(-21, 7.4, -13, 10.6, .7), 6.3, 7, 'dark', .15)]
    S += [W(rr(-29.6, -19, -7, -6, 2), 5.8, 6.7, 'frame', .3)]+[W(rr(-27.4, z, -17, z+1.3, .5), 6.4, 7.2, 'dark', .15) for z in (-17, -14.6, -12.2, -9.8)]+[W(rr(-14.6, -16, -9, -9, .8), 6.4, 7.2, 'steel', .2)]+[bolt((6.1, y, z), OX, .6, .35, 'steel', 'socket') for y, z in ((-25, 13), (0, 13), (-25.6, 5.8), (10, -21.6), (29.6, -21.6), (29.6, -10.4), (17, -4.4), (3, -20))]+[bolt((6.7, y, z), OX, .5, .3) for y in (-28.4, -8.2) for z in (-17.8, -7.2)]
    S += [W(rr(-14, -30, -4, -26, 1), 5.4, 6.4, 'frame', .25)]
    P += both_x(S)+[F(rr(-3.2, 4.4, 3.2, 13, 1), -28.9, -26, 'dark', .3), F(rr(-2, 5.8, 2, 11.4, .6), -29.5, -28, 'frame', .2), F(rr(-3, -22, 3, -10.4, 1), -41, -39, 'frame', .3), F(rr(-1.2, -19.4, 1.2, -13, .5), -41.6, -40.4, 'steel', .2), H(rr(-3.4, -22, 3.4, -6, 1), 15, 16.3, 'dark', .25)]
    # socket of the mast, back motor, block of the guide rod
    P += [lathe([(3, 14.6), (6.2, 14.6), (6.2, 17), (5.2, 18.4), (5.2, 21), (3, 21)], (0, 0, 0), Z, 'frame', .35, 48)]+[bolt((5*math.cos(a), 5*math.sin(a), 17.6), Z, .5, .7) for a in round_(6, .5)]
    b = loft('back', [[(x*k, y, z) for x, y in rr(-5.4, 5, 5.4, 20.4, 2)] for z, k in ((-1, 1), (13.6, 1), (15.6, .8))], 'dark'); P += [bevel(b, .4, 3, 30), B(-4.4, 17.6, -8.6, 4.4, 28.4, -.6, 'dark', .6), lathe([(1.6, -1), (3.2, -1), (3.2, 1.4), (1.6, 1.4)], (0, 24, 0), Z, 'steel', .25, 32)]+both_x([W(rr(8, 4, 17.6, 12, 1.4), 5.2, 6.1, 'frame', .25), disc((5.8, 11, 8), OX, 2.4, .8, 'steel', .2, 32)])+[F(rr(-3.6, z, 3.6, z+1.2, .5), 20, 21, 'frame', .15) for z in (3, 5.6, 8.2, 10.8)]
    # mast, guide rod, clamp and cables
    P += [disc((0, 0, 15), Z, 3.7, 241, 'frame', .2, 40), disc((0, 24, -1), Z, 1.9, 65.4, 'steel', .2, 32), H(ccw([(-6, -4), (-4, -6), (4, -6), (6, -4), (5, 12), (3.6, 26), (2, 28), (-2, 28), (-3.6, 26), (-5, 12)]), 64, 68, 'paint', .5), lathe([(3.4, 61.6), (5, 61.6), (5, 70.4), (3.4, 70.4)], (0, 0, 0), Z, 'frame', .3, 40)]+[ring(3.4, 4.5, z, z+2.4, 'dark', .25, 40) for z in (100, 140, 180, 220, 252)]
    P += [bolt((x, y, 68), Z, .8, .5) for x, y in ((-4, 8), (4, 8), (0, 21))]+[tube('cable', [(s*2.6, 12, 14), (s*2.8, 9, 22), (s*2.2, 5.4, 34), (s*1.4, 4.4, 60), (s*1.4, 4.4, 254)], .75, 'rubber', 3, 10) for s in (-1, 1)]+[B(-2.6, 3, z, 2.6, 5.5, z+1.4, 'steel', .2) for z in (44, 84, 120, 160, 200, 240)]
    return join('weldmain', flat(P))
WMAIN = [((-6, -40, -24), (6, -2, 8)), ((-6, -28, 2), (6, 20, 15.6)), ((-6, -2, -30), (6, 40, -4)), ((-4, -4, 15), (4, 4, 256)), ((-2, 22, 0), (2, 26, 66))]

def weld_pivot():
    """block at the end of the arm's axle; the shaft runs along +y into the yoke"""
    b = loft('block', [[(x, y, z) for x, z in ccw(q)] for y, q in ((-8, rr(-4, -6, 4, 6, .5)), (2, rr(-4, -6, 4, 6, .5)), (4, rr(-3.4, -4, 3.4, 4, .5)))], 'paint'); P = [bevel(b, .35, 3, 25), disc((0, 3.6, 0), Y, 2.9, 16.4, 'steel', .2, 40)]+[lathe([(2.6, y), (3.2, y), (3.2, y+1), (2.6, y+1)], (0, 0, 0), Y, 'dark', .15, 40) for y in (6, 10, 14)]
    P += [disc((0, -8.7, 0), Y, 3.2, 1, 'dark', .2, 40), disc((0, -9, 0), Y, 1.7, .6, 'steel', .15, 6)]+[disc((0, -3, s*6-.4), Z, 2.8, .8, 'dark', .2, 40) for s in (-1, 1)]+[disc((0, -3, s*6.4-.3), Z, 1.4, .6, 'steel', .12, 6) for s in (-1, 1)]+both_x([W(rr(-5.4, -3.4, -1.4, 3.4, .5), 3.7, 4.4, 'dark', .15), W(rr(-4.6, -2.4, -2.2, 2.4, .3), 4.2, 4.7, 'frame', .1)]+[bolt((4, y, z), OX, .35, .2, 'steel', 'socket') for y in (-7, .8) for z in (-5, 5)])
    return join('weldpivot', flat(P))
WPIVOT = [((-4, -8, -6), (4, 4, 6)), ((-2.5, 4, -2.5), (2.5, 20, 2.5))]

ARMF = Matrix(((-math.sqrt(.5), 0, math.sqrt(.5), 0), (0, 1, 0, 0), (-math.sqrt(.5), 0, -math.sqrt(.5), 0), (0, 0, 0, 1)))   # u down the arm, y, w across it
def weld_arm():
    up = [(-7.1, -2.4), (-5.6, -4.24), (9.2, -4.24), (17.2, -2.9), (17.2, 2.9), (9.2, 4.24), (-5.6, 4.24), (-7.1, 2.4)]; lo = [(29, -2.5), (37.5, -4.5), (46.5, -4.5), (48, -3.2), (48, -2.1), (41, -2.1), (41, 2.1), (48, 2.1), (48, 3.2), (46.5, 4.5), (37.5, 4.5), (29, 2.5)]
    b = loft('lower', [[(u, y0+(y1-y0)*min(1, max(0, (u-29)/8.5)), w) for u, w in ccw(lo)] for y0, y1 in ((1.2, 4), (-1.9, .9))], 'paint'); P = [F(ccw(up), -3, 3, 'paint', .4, 3), bevel(b, .3, 3, 25)]
    P += [disc((16, -.3, 0), OX, 1.5, 14.6, 'steel', .1, 32), lathe([(1.2, 16.6), (2.4, 16.6), (2.4, 18.6), (1.2, 18.6)], (0, -.3, 0), OX, 'dark', .15, 32), lathe([(1.2, 27.6), (2, 27.6), (2, 29.4), (1.2, 29.4)], (0, -.3, 0), OX, 'dark', .12, 32)]
    for s in (-1, 1):
        y = lambda a, b: sorted((s*a, s*b)); P += [disc((0, 2.9 if s > 0 else -3.9, 0), Y, 3.5, 1, 'dark', .2, 48), disc((0, 3.7 if s > 0 else -4.3, 0), Y, 1.5, .6, 'steel', .12, 6), F(rr(5.4, -2.6, 15, 2.6, .8), *y(2.9, 3.5), 'frame', .15), F(rr(6.4, -1.7, 11, 1.7, .5), *y(3.3, 3.9), 'dark', .12)]+[F(rr(u, -1.7, u+.7, 1.7, .25), *y(3.3, 3.9), 'dark', .1) for u in (12, 13.2)]+[bolt((u, s*3, w), (0, s, 0), .35, .22, 'steel', 'socket') for u, w in ((-5, 0), (4.6, 3.4), (4.6, -3.4), (15.8, 2.2), (15.8, -2.2))]
        P += [F(rr(38, s*3.3-.7, 46, s*3.3+.7, .4), 3.9, 4.5, 'frame', .12)]+[bolt((u, 4.4, s*3.3), Y, .35, .2, 'steel', 'socket') for u in (39, 45)]
    P += [F(rr(32, -1.6, 39.4, 1.6, .6), 3, 4.5, 'dark', .15), lathe([(.01, -9.9), (.8, -9.9), (.95, -9.2), (2, -4.6), (2.2, -3.6), (2.2, 4), (1.6, 4.6), (.01, 4.6)], (45.25, 0, 0), Y, 'steel', .12, 40), lathe([(2, -3.2), (2.6, -3.2), (2.6, -1.8), (2, -1.8)], (45.25, 0, 0), Y, 'dark', .12, 40), lathe([(.01, 4.4), (1, 4.4), (1, 5), (.01, 5)], (45.25, 0, 0), Y, 'dark', .1, 6)]
    P += [tube('hose', [(12, -.3, 4), (17, -.3, 4.6), (23, -.3, 4.2), (30, -.2, 3.2), (34, .6, 3.6)], .55, 'rubber', 4, 10)]
    return join('weldarm', moved(flat(P), ARMF))
WARM = [('column', [(-36, -4), (7, -4), (7, 4), (-36, 4)], -36, 7)]

def weld_box():
    """C shaped cover: slides over the head from +x, open channel towards -x"""
    q = [(-32, -28.5), (-28.5, -32), (-10.5, -32), (-8, -29.5), (-8, 29.5), (-10.5, 32), (-28.5, 32), (-32, 28.5), (-32, 17), (-22.2, 17), (-15, 9.8), (-15, -9.8), (-22.2, -17), (-32, -17)]
    b = loft('cover', [[(x, y, z) for x, y in ccw(r)] for z, r in ((-32, [(x, y*.96) if abs(y) > 28 else (x, y) for x, y in q]), (-29, q), (29, q), (32, [(x, y*.96) if abs(y) > 28 else (x, y) for x, y in q]))], 'paint'); P = [bevel(b, .7, 3, 25)]
    P += [W(rr(-22, -22, 22, 22, 3), -8.4, -7, 'frame', .4), W(rr(-19, -19, 19, 19, 2), -7.6, -6.4, 'paint', .35)]+[W(rr(-15, z, 15, z+2, .8), -7, -5.8, 'dark', .25) for z in range(-14, 12, 5)]
    P += [q for y in (-23, 23) for z in (-23, 23) for q in moved([W(rr(-4, -4, 4, 4, .9), -8.4, -6.8, 'frame', .3), bolt((-6.8, 0, 0), OX, 1.4, .7)], Matrix.Translation((0, y, z)) @ Matrix.Rotation(math.pi/4, 4, 'X'))]+[W(rr(s*27-1.6, -13, s*27+1.6, 13, 1), -8.4, -7.1, 'dark', .3) for s in (-1, 1)]
    for s in (-1, 1):   # side walls, top and floor
        P += [F(rr(-26.6, -20, -13.4, 20, 1.6), *sorted((s*31.4, s*33)), 'frame', .35), F(rr(-24.6, -17, -15.4, -2, 1), *sorted((s*32.6, s*33.8)), 'dark', .25), F(rr(-24.6, 2, -15.4, 17, 1), *sorted((s*32.6, s*33.8)), 'dark', .25)]+[F(rr(-23.6, z, -16.4, z+1.2, .5), *sorted((s*33.4, s*34.3)), 'frame', .2) for z in (4, 7, 10, 13)]+[B(-32.6, min(s*18.6, s*27), z, -31, max(s*18.6, s*27), z+4, 'steel', .4) for z in (-24, 20)]
        P += [H(rr(-13.2, -24, -10.6, 24, 1), *sorted((s*31.4, s*32.8)), 'frame', .3)]+[H(rr(-29.6, k*24.4-4.4, -17, k*24.4+4.4, 1.4), *sorted((s*31.4, s*32.8)), 'dark', .3) for k in (-1, 1)]
    return join('weldbox', flat(P))
WBOX = [((-32, -32, -32), (-8, -17, 32)), ((-32, 17, -32), (-8, 32, 32)), ((-15, -17, -32), (-8, 17, 32))]

def weld_claw():
    b = H(ccw([(-14, 0), (-8, -2), (2, -2), (2, 2), (-14, 2)]), -4, 4, 'frame', .35, 3); P = [b, F(rr(-7, -2.8, 1, 2.8, .7), -2.5, -1.7, 'steel', .15), F(rr(-6, -1.6, -1.6, 1.6, .5), -2.8, -2.2, 'dark', .1), F(rr(-12, -2.8, 1, 2.8, .7), 1.7, 2.5, 'dark', .15)]+[F(rr(x, -2.2, x+.8, 2.2, .3), 2.2, 2.8, 'frame', .1) for x in range(-11, -3, 2)]+[bolt((-.4, -2.4, z), (0, -1, 0), .4, .25) for z in (-1.8, 1.8)]+[B(-14.3, -.2, z, -11, .5, z+1, 'steel', .15) for z in (-3.2, -1.2, .8, 2.6)]
    return join('weldclaw', flat(P))
def weld_claw2():
    o = weld_claw(); return moved([o], Matrix.Rotation(math.pi, 4, 'X'))[0]
WCLAW = [((-14, -2, -4), (2, 2, 4))]

CELL = Matrix.Translation((0, 0, -91)) @ Matrix.Rotation(-math.pi/2, 4, 'Y') @ Matrix.Diagonal((.5, .6, .6, 1))
def weld_cage():
    """canister carrier: yellow shoe that hangs on a rail along x, rod, cage with the canister"""
    side = [(-24, -1.6), (-14, -6.1), (-14, -16.3), (-9, -21), (9, -21), (14, -16.3), (14, -6.1), (24, -1.6), (24, 19), (22, 21), (-22, 21), (-24, 19)]; b = F(ccw(side), -14, 14, 'paint', 0); cut(b, B(-40, -8, 5, 40, 8, 40, 'dark', 0), disc((-40, 0, -11.4), OX, 4.6, 80, 'dark', 0, 40), F(rr(-5.8, -19, 5.8, 1.6, 1.4), 4.6, 40, 'dark', 0)); P = [bevel(b, .6, 3, 25)]
    for s in (-1, 1): P += [F(rr(-20, 4, 20, 18, 2), *sorted((s*13.6, s*15)), 'frame', .35)]+([F(rr(-17.6, 6, 17.6, 16, 1.4), *sorted((s*14.6, s*15.6)), 'paint', .25)] if s < 0 else [F(rr(x, 6, x+2.2, 16, .9), *sorted((s*14.6, s*15.6)), 'dark', .2) for x in range(-17, 16, 4)])+[bolt((x, s*14, z), (0, s, 0), .8, .5) for x, z in ((-21.6, 1), (21.6, 1), (-11.4, -14.6), (11.4, -14.6))]+[lathe([(4.6, 13.2), (6.6, 13.2), (6.6, 14.9), (4.6, 14.9)], (0, 0, -11.4), (s, 0, 0), 'steel', .25, 40), B(-23, s*8-(.8 if s < 0 else 0), 6, 23, s*8+(.8 if s > 0 else 0), 19, 'steel', .3)]
    P += [F(ccw([(x, -12), (x+2.6, -12), (x+5.6, -6), (x+3, -6)]), -14.8, -13.6, 'accent', .15) for x in (-9.6, -4.8, 0, 4.8)]+[F(rr(-10.6, -13, 11.6, -5, .8), -14.4, -13.5, 'dark', .2)]+[tube('lift', [(0, 9.4, -14), (0, 9.4, -1)], 1.6, 'steel', 1.5, 12)]
    P += [disc((0, 0, -60), Z, 3.2, 50, 'steel', .2, 32), lathe([(2.8, -24.6), (5.4, -24.6), (6.2, -22), (6.2, -20.4), (2.8, -20.4)], (0, 0, 0), Z, 'dark', .3, 40), lathe([(2.8, -59.6), (7.6, -59.6), (7.6, -57), (4.6, -54.6), (4.6, -51.6), (2.8, -51.6)], (0, 0, 0), Z, 'frame', .35, 40)]+[lathe([(3, z), (3.8, z), (3.8, z+1.4), (3, z+1.4)], (0, 0, 0), Z, 'dark', .2, 32) for z in (-46, -38, -30)]
    oc = lambda k: [(x*k, y*k) for x, y in ((-17, -9.8), (-9.8, -17), (9.8, -17), (17, -9.8), (17, 9.8), (9.8, 17), (-9.8, 17), (-17, 9.8))]; hole = lambda z0, z1: disc((0, 0, z0), Z, 10.4, z1-z0, 'dark', 0, 48)
    for z0, z1, top in ((-66.1, -59, 1), (-123, -115.9, 0)): o = H(ccw(oc(1)), z0, z1, 'frame', 0); cut(o, hole(z0-1, z0+5) if top else hole(z1-5, z1+1)); P += [bevel(o, .7, 3, 25), H(ccw(oc(1.02)), (z0+z1)/2-.8, (z0+z1)/2+.8, 'dark', .3), H(ccw(oc(.8)), *((-59.6, -58.2) if top else (-123.8, -122.6)), 'dark', .3)]+[bolt((x*.9, y*.9, -59 if top else -123), Z if top else (0, 0, -1), .8, .5) for x, y in oc(1)]
    for a in range(4): P += moved([moved([W(rr(-2.6, -115.9, 2.6, -66.1, .6), 15.4, 18, 'frame', .35), W(rr(-1.2, -112, 1.2, -70, .6), 17.6, 18.5, 'dark', .2)]+[bolt((18, 0, z), OX, .7, .4) for z in (-68, -114)], Matrix.Rotation(math.pi/4, 4, 'Z'))[i] for i in range(4)], Matrix.Rotation(a*math.pi/2, 4, 'Z'))
    c = moved([mfs_cell()], CELL); return join('weldcage', flat(P)+c)
def weld_glass():
    for m, *q, uv in cell_glass(): yield (m, *[tuple(CELL @ Vector(p)) for p in q], uv)
WCAGE = [((-24, -14, -20), (24, 14, 21)), ((-3, -3, -60), (3, 3, -20)), ((-14, -14, -123), (14, 14, -59))]

# --- EnPro fuel rod: glass and burner keep the game's own materials ---------------------------------------------------------------
RODG = [(34.05, -50.5), (39.2, -47), (39.2, -45.5), (35.1, -39.5), (32, -24.5), (32, 75.5), (30.7, 78.5), (17.3, 82.5)]
def fuel_rod():
    P = [lathe([(.01, -87), (20, -87), (24, -84.6), (31.6, -77), (36, -70.4), (36, -67), (.01, -67)], (0, 0, 0), Z, 'dark', .6, 96), lathe([(20, -68.4), (38, -68.4), (39.4, -67), (39.4, -54.4), (38, -53), (20, -53)], (0, 0, 0), Z, 'paint', .3, 128), lathe([(12, -54), (34, -54), (34.4, -52), (33.6, -50.4), (12, -50.4)], (0, 0, 0), Z, 'dark', .4, 96), lathe([(31.6, -51.6), (36.4, -51.6), (36.4, -50.4), (33.4, -49), (31.6, -49)], (0, 0, 0), Z, 'steel', .3, 96)]
    P += [lathe([(.01, -53), (31, -53), (31, -49.4), (27, -48), (.01, -48)], (0, 0, 0), Z, 'frame', .4, 96), lathe([(.01, 81.4), (17.4, 81.4), (17.8, 82), (17.8, 83.4), (15, 85), (.01, 85)], (0, 0, 0), Z, 'frame', .3, 64), lathe([(.01, 84.4), (5, 84.4), (5, 86), (3.6, 87), (.01, 87)], (0, 0, 0), Z, 'steel', .3, 48), lathe([(.01, 77.6), (15.4, 77.6), (16.4, 81.6), (.01, 81.6)], (0, 0, 0), Z, 'dark', .3, 64)]+polar_at([bolt((11.4, 0, 84.6), Z, 1, .6)], (0, 0, 0), range(0, 360, 60))
    P += polar_at([W(rr(-5.4, -66.4, 5.4, -55, 1.2), 38, 39.9, 'frame', .3), W(rr(-3.6, -64.6, 3.6, -56.8, .8), 39.4, 40.4, 'dark', .2)], (0, 0, 0), range(45, 360, 45))+[W(rr(-7.6, -70, 7.6, -56.4, 1.4), 36, 39.7, 'frame', .4), W(rr(-6.4, -69, 6.4, -57.4, 1), 38, 40, 'dark', .1)]+polar_at([W(rr(-1, -65, 1, -57, .5), 38.6, 39.9, 'steel', .2)], (0, 0, 0), [22.5+45*k for k in range(8)])
    P += polar_at([lathe([(.01, 0), (3.4, 0), (3.4, 2), (.01, 2)], (28, 0, -79), (1, 0, -1), 'steel', .3, 32), B(24, -1.4, -86, 35, 1.4, -72, 'frame', .4)], (0, 0, 0), range(0, 360, 60))
    # burner inside: back plate with cooling fins, nozzles, four stay rods up to the cap
    P += [W(rr(-15, -50, 15, 25, 3), -25, -22.4, 'frame', .5), W(rr(-12, -46, 12, 21, 2), -22.8, -21.4, 'dark', .3)]+[W(rr(-14, z, 14, z+2.4, .8), -27.6, -24.4, 'steel', .3) for z in range(-44, 24, 9)]+[lathe([(3, -49), (6, -49), (5, -43), (3.6, -41), (3, -41)], (6*c, 9*s, 0), Z, 'steel', .25, 40) for c, s in ((1, 0), (-1, -1), (-1, 1))]+[disc((13.4*math.cos(a), 13.4*math.sin(a), -49), Z, .8, 128, 'steel', .1, 16) for a in round_(4, math.pi/4)]+[ring(12.4, 14.6, z, z+1.6, 'frame', .25, 48) for z in (36, 60)]
    return join('fuelrod', flat(P))
def rod_shell(hole=None, n=48):
    M = 'models/mapobjects/enpro/enproplasmatubeglass'; p = lambda a, r, z: (r*math.cos(a), r*math.sin(a), z)
    def band(a, b, r0, z0, r1, z1, a1=None, b1=None):
        u0, u1 = a/(2*math.pi)*4, b/(2*math.pi)*4; za, zb = (z0, z0) if a1 is None else (a1, b1); return (M, p(a, r0, za), p(b, r0, zb), p(b, r1, z1), p(a, r1, z1), ((u0, (za+50)/133), (u1, (zb+50)/133), (u1, (z1+50)/133), (u0, (z1+50)/133)))
    for i in range(n):
        a, b = 2*math.pi*i/n, 2*math.pi*(i+1)/n
        for (r0, z0), (r1, z1) in zip(RODG, RODG[1:]):
            H0 = hole(a) if hole and z0 == -24.5 else None; H1 = hole(b) if hole and z0 == -24.5 else None
            if not (H0 and H1): yield band(a, b, r0, z0, r1, z1); continue
            up = band(a, b, r1, 0, r1, z1, H0[1], H1[1]); yield up
            yield (M, p(a, r0, z0), p(b, r0, z0), p(b, r0, H1[0]), p(a, r0, H0[0]), ((a/1.57, .19), (b/1.57, .19), (b/1.57, (H1[0]+50)/133), (a/1.57, (H0[0]+50)/133)))
    yield ('models/mapobjects/enpro/enproplasmatubeburner', (-20.1, -21.2, -47), (-20.1, 21.2, -47), (-20.1, 21.2, 23.5), (-20.1, -21.2, 23.5), ((0, 0), (1, 0), (1, 1), (0, 1)))
    yield ('models/mapobjects/enpro/enporplasmatubelight', (40.2, -5.8, -68.8), (40.2, 5.8, -68.8), (40.2, 5.8, -57.7), (40.2, -5.8, -57.7), ((0, 0), (1, 0), (1, 1), (0, 1)))
def broken_edge(a):
    """lower and upper edge of the hole at the angle a, jagged; None outside of it"""
    d = (math.degrees(a)+180) % 360-180
    if not -76 < d < 83: return None
    lo = np.interp(d, [-75, -67.5, -60, -52.5, -45, -37.5, -30, -22.5, -15, -7.5, 0, 7.5, 15, 22.5, 30, 37.5, 45, 52.5, 60, 67.5, 75, 82.5], [10, 1, -11, -5, -8, -14, -10, -19, -13, -22, -17, -21, -10, -14, -11, 1, -3, 2, -6, 8, 16, 27]); hi = np.interp(d, [-75, -67.5, -60, -52.5, -45, -37.5, -30, -22.5, -15, -7.5, 0, 7.5, 15, 22.5, 30, 37.5, 45, 52.5, 60, 67.5, 75, 82.5], [10, 24, 42, 34, 50, 40, 54, 46, 49, 57, 50, 44, 53, 48, 56, 38, 43, 36, 50, 44, 29, 27]); return float(lo), float(hi)
def rod_glass(): yield from rod_shell()
def rod_glass_broken(): yield from rod_shell(broken_edge)
ROD = [('column', [(39*math.cos(a), 39*math.sin(a)) for a in round_(8, math.pi/8)], -87, -50), ('column', [(32*math.cos(a), 32*math.sin(a)) for a in round_(8, math.pi/8)], -50, 84)]

def rod_door():
    """turning drum round the fuel rod, open towards -y"""
    A0, A1 = -17, 197; P = [arc([(41.4, -87), (49, -87), (49, 84), (41.4, 84)], A0, A1, 'paint', .5), lathe([(.01, -95.7), (48.6, -95.7), (50, -94.4), (50, -88), (48.6, -86.7), (.01, -86.7)], (0, 0, 0), Z, 'frame', .3, 128), lathe([(.01, 83.3), (48.6, 83.3), (50, 84.6), (50, 94.4), (48.6, 95.7), (.01, 95.7)], (0, 0, 0), Z, 'frame', .3, 128)]
    P += [lathe([(r-2, -87.2), (r, -87.2), (r, -85.8), (r-2, -85.8)], (0, 0, 0), Z, 'steel', .25, 96) for r in (14, 25, 36)]+[lathe([(.01, -87), (9, -87), (9, -85.4), (.01, -85.4)], (0, 0, 0), Z, 'dark', .3, 64), lathe([(20, 82), (34, 82), (34, 83.6), (20, 83.6)], (0, 0, 0), Z, 'dark', .3, 96)]
    P += [arc([(48, z0), (50, z0), (50, z1), (48, z1)], A0+1, A1-1, m, .3) for z0, z1, m in ((-84, -80, 'frame'), (76, 80, 'frame'), (-6, -3.6, 'steel'), (5.6, 8, 'steel'))]+[arc([(48.6, -3.4), (49.5, -3.4), (49.5, 5.4), (48.6, 5.4)], A0+1, A1-1, 'dark', .1)]
    for k, a in enumerate(range(-6, 190, 28)):
        q = [W(rr(-9.4, 14, 9.4, 70, 2), 47, 50, 'frame', .4), W(rr(-7, 40, 7, 66, 1.4), 49.4, 50.8, 'paint' if k % 2 else 'dark', .3)]+[W(rr(-6.6, z, 6.6, z+1.6, .6), 49.4, 50.9, 'dark', .2) for z in range(18, 36, 4)]+[W(rr(-9.4, -74, 9.4, -14, 2), 47, 50, 'frame', .4)]+[disc((49.4, y, z), OX, 2, 1, 'steel', .25, 12) for y in (-4.4, 4.4) for z in range(-68, -16, 12)]+[W(rr(-3, 46, 3, 60, 1), 50.2, 51.4, 'steel', .25)]*(k % 3 == 1)
        P += moved(flat(q), Matrix.Rotation(math.radians(a), 4, 'Z'))
    P += [q for a in range(-15, 196, 6) for q in moved([W(ccw([(-1.3, -2.8), (.7, -2.8), (2.5, 4.8), (.5, 4.8)]), 49, 50.1, 'accent', .1)], Matrix.Rotation(math.radians(a), 4, 'Z'))]
    for s in (-1, 1): P += moved([B(39.6, -1.8, -86.4, 50.6, 1.4, 83, 'steel', .5), B(41, -2.6, -80, 44, -1.4, 78, 'rubber', .3)], Matrix.Rotation(math.radians(A0 if s < 0 else A1), 4, 'Z')) if s < 0 else moved([B(39.6, -1.4, -86.4, 50.6, 1.8, 83, 'steel', .5), B(41, 1.4, -80, 44, 2.6, 78, 'rubber', .3)], Matrix.Rotation(math.radians(A1), 4, 'Z'))
    P += [arc([(40, z0), (42, z0), (42, z1), (40, z1)], A0+4, A1-4, 'frame', .4) for z0, z1 in ((-84, -76), (-30, -24), (24, 30), (72, 80))]+[q for a in range(20, 180, 40) for q in moved([W(rr(-7, -70, 7, -36, 2), 39.8, 42, 'dark', .4), W(rr(-7, 36, 7, 66, 2), 39.8, 42, 'dark', .4)], Matrix.Rotation(math.radians(a), 4, 'Z'))]
    return join('roddoor', flat(P))
RODDOOR = [('column', [(50*math.cos(a), 50*math.sin(a)) for a in round_(8, math.pi/8)], -95.7, -86.7), ('column', [(50*math.cos(a), 50*math.sin(a)) for a in round_(8, math.pi/8)], 83.3, 95.7)]+[('column', [(r*math.cos(math.radians(a)), r*math.sin(math.radians(a))) for r, a in ((41, a0), (50, a0), (50, a0+42.8), (41, a0+42.8))], -87, 84) for a0 in (-17, 25.8, 68.6, 111.4, 154.2)]

def ejector():
    """housing behind the drum: walls, roof and floor with a round porch, duct to the back"""
    front = [(x, y) for x, y in [(-56.8, -71), (-51, -76), (-43.7, -80)]+[(-42*math.cos(a), -78-42*math.sin(a)) for a in np.linspace(.1, math.pi-.1, 25)]+[(43.7, -80), (51, -76), (56.8, -71)]]; plan = front+[(56.8, 37.5), (-56.8, 37.5)]; sm = lambda k: [(x*(1-k*.075), -10+(y+10)*(1-k*.17) if y < 0 else y) for x, y in plan]
    P = []
    for s in (-1, 1):
        o = W(ccw([(-70.4, -201.3), (37, -201.3), (37, -8.4), (-70.4, -8.4)]), *sorted((s*37, s*56.3)), 'paint', 0); cut(o, lathe([(.01, -201), (52, -201), (52, -8.7), (.01, -8.7)], (0, -79, 0), Z, 'dark', 0, 96)); P.append(bevel(o, .7, 3, 25))
        S = [W(rr(-34, -196, 30, -14, 3), 56, 58, 'frame', .5), W(rr(-30, -96, 26, -20, 2.4), 57.4, 58.8, 'paint', .4), W(rr(-30, -192, 26, -146, 2.4), 57.4, 58.8, 'paint', .4), W(rr(-30, -140, 26, -102, 2), 57.2, 58.3, 'dark', .3)]+[W(rr(-24, z, 20, z+2.4, 1), 58.4, 59.8, 'dark', .3) for z in (-36, -31, -182, -176, -170)]+[W(rr(-20, -86, -8, -58, 1.6), 58.4, 60, 'frame', .35), W(rr(-16, -80, -12, -64, 1), 59.6, 61.6, 'steel', .4), W(rr(2, -84, 20, -60, 1.6), 58.4, 59.6, 'frame', .3), W(rr(4, -82, 18, -62, 1), 59.2, 60.1, 'dark', .2)]
        S += [W(ccw([(y, -136), (y+6, -136), (y+16, -106), (y+10, -106)]), 58, 59, 'accent', .2) for y in (-28, -14, 0)]+[W(rr(-60, z0, -42, z1, 2), 56, 57.8, 'dark', .4) for z0, z1 in ((-190, -130), (-120, -90), (-80, -20))]+[W(rr(-56, z, -46, z+8, 1.4), 57.4, 58.8, 'frame', .3) for z in (-184, -170, -156, -142, -110, -72, -58, -44, -30)]+[bolt((57.8, y, z), OX, 1.1, .7) for y in (-32, 28) for z in (-194, -99, -143, -16)]
        P += S if s > 0 else moved(flat(S), Matrix.Diagonal((-1, 1, 1, 1)))
        P += [W(ccw([(37, -194.5), (104.7, -194.5), (104.7, -15.5), (37, -15.5)]), *sorted((s*30, s*35)), 'frame', .7), W(rr(46, -186, 97, -24, 4), *sorted((s*34.6, s*36.6)), 'paint', .6)]+[W(rr(52, z, 91, z+3, 1.2), *sorted((s*36, s*37.4)), 'dark', .35) for z in (-176, -168, -160, -44, -36)]+[W(rr(56, -130, 88, -70, 3), *sorted((s*36, s*37.4)), 'frame', .4)]+[bolt((s*36.6, y, z), (s, 0, 0), 1.1, .7) for y in (50, 93) for z in (-182, -28)]
        P += [W(rr(-20, -190, 30, -20, 3), *sorted((s*36, s*38)), 'dark', .5)]+[W(rr(-14, z, 24, z+4, 1.6), *sorted((s*35, s*36.6)), 'frame', .4) for z in range(-176, -30, 22)]
    roof = loft('roof', [[(x, y, z) for x, y in ccw(sm(k))] for k, z in ((0, -8.7), (0, 0), (1, 20.1))], 'paint'); P.append(bevel(roof, 1, 3, 25)); floor = loft('floor', [[(x, y, z) for x, y in ccw(sm(k))] for k, z in ((.4, -212.4), (0, -207.4), (0, -201))], 'frame'); P.append(bevel(floor, .8, 3, 25))
    P += [H(rr(-30, -64, 30, 28, 4), 19.4, 21.6, 'frame', .6), H(rr(-24, -20, 24, 22, 3), 21, 22.8, 'paint', .5)]+[H(rr(-18, y, 18, y+3, 1.2), 22.2, 23.8, 'dark', .35) for y in range(-14, 18, 8)]+[lathe([(6, 21), (15, 21), (15, 23), (12, 24.6), (6, 24.6)], (0, -44, 0), Z, 'steel', .5, 64)]+[bolt((s*26, y, 21.6), Z, 1.2, .7) for s in (-1, 1) for y in (-60, -22, 24)]
    P += [lathe([(r-3, -201.4), (r, -201.4), (r, -199.9), (r-3, -199.9)], (0, -79, 0), Z, m, .3, 96) for r, m in ((14, 'steel'), (26, 'frame'), (38, 'steel'))]+[lathe([(.01, -201.4), (8, -201.4), (8, -200), (.01, -200)], (0, -79, 0), Z, 'dark', .3, 48)]
    P += [B(-37.5, 30, -16.5, 37.5, 37.5, -8, 'frame', .6), B(-37.5, 30, -202, 37.5, 37.5, -193, 'frame', .6), H(rr(-34.6, 36, 34.6, 104.7, 1), -16.4, -13, 'frame', .6), H(rr(-34.6, 36, 34.6, 104.7, 1), -197, -193.4, 'frame', .6)]+[B(-31, y, -194, 31, y+3, -192, 'steel', .4) for y in range(44, 104, 9)]+[F(rr(-20, 2, 20, 15, 3), -101, -92, 'frame', .5), F(rr(-6, 5, 6, 12, 1.6), -102.4, -100, 'lamp', .4)]
    P += [tube('pipe', [(s*31, 34, z) for z in (-190, -100, -18)], 2.2, 'steel', 6, 14) for s in (-1, 1)]
    return join('ejector', flat(P))
EJECT = [((-56.8, -71, -207), (-37, 37.5, 0)), ((37, -71, -207), (56.8, 37.5, 0)), ((-50, -108, -8.7), (50, 37.5, 20)), ((-50, -108, -212.4), (50, 37.5, -201)), ((-35, 37.5, -194.5), (-30, 104.7, -15.5)), ((30, 37.5, -194.5), (35, 104.7, -15.5)), ((-35, 37.5, -16), (35, 104.7, -13)), ((-35, 37.5, -197), (35, 104.7, -193.5))]

# --- burst steam pipes ----------------------------------------------------------------------------------------------------------

def burst_pipe(p0, d, L, r, at, side, mat='paint', size=(9, 62), out=4.2, seed=1):
    """straight pipe from p0 along d; torn open round the length 'at' towards the direction side, edges bent outwards"""
    d = Vector(d).normalized(); u = Vector(side); u = (u-d*u.dot(d)).normalized(); v = d.cross(u); rng = np.random.default_rng(seed); nj = 48; jag = rng.uniform(.78, 1.22, 14)
    ls = sorted(set(np.round(np.concatenate([np.linspace(0, L, max(4, int(L/8))), np.linspace(max(0, at-size[0]*2.4), min(L, at+size[0]*2.4), 56)]), 3))); bm = bmesh.new(); G = []; E = {}
    for i, l in enumerate(ls):
        row = []
        for j in range(nj):
            a = 360*j/nj; a = a-360 if a > 180 else a; x, y = (l-at)/size[0], a/size[1]; k = math.hypot(x, y); t = (math.atan2(y, x)/(2*math.pi)+1) % 1*14; e = jag[int(t) % 14]*(1-t % 1)+jag[(int(t)+1) % 14]*(t % 1); k /= e; E[i, j] = k
            # petals: the closer to the edge, the farther out; dents a little farther away
            o = out*max(0, 1-max(0, k-1)/.75)**2*(.6+.4*math.sin(t*2.6)) - .5*math.exp(-((k-2.1)/.5)**2); R = r+o; w = math.radians(a)*(1+.12*max(0, 1.6-k)*(k > 1)); row.append(bm.verts.new(Vector(p0)+d*l+u*(R*math.cos(w))+v*(R*math.sin(w))))
        G.append(row)
    for i in range(len(ls)-1):
        for j in range(nj):
            q = [(i, j), (i, (j+1) % nj), (i+1, (j+1) % nj), (i+1, j)]
            if min(E[c] for c in q) >= 1: bm.faces.new([G[a][b] for a, b in q])
    bmesh.ops.delete(bm, geom=[x for x in bm.verts if not x.link_faces], context='VERTS'); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); f = max(bm.faces, key=lambda f: -abs((f.calc_center_median()-Vector(p0)).dot(d)-L*.05)); c = f.calc_center_median()-Vector(p0); c -= d*c.dot(d)
    if f.normal.dot(c) < 0: bmesh.ops.reverse_faces(bm, faces=bm.faces)
    o = obj('burst', bm, mat); m = o.modifiers.new('s', 'SOLIDIFY'); m.thickness = .55; m.offset = -1; apply(o)
    for p in o.data.polygons: p.use_smooth = True
    return o
def collar(p, d, r, w=3.2, m='frame', n=8):
    d = Vector(d).normalized(); a = d.orthogonal().normalized(); b = d.cross(a); q = Vector(p); return [lathe([(r-.6, -w), (r+1.5, -w), (r+1.5, -.25), (r-.6, -.25)], q, d, m, .25, 48), lathe([(r-.6, .25), (r+1.5, .25), (r+1.5, w), (r-.6, w)], q, d, m, .25, 48), lathe([(r-.6, -.5), (r+1.1, -.5), (r+1.1, .5), (r-.6, .5)], q, d, 'dark', .1, 48)]+[lathe([(r-.4, s*w-.7), (r+.35, s*w-.7), (r+.35, s*w+.7), (r-.4, s*w+.7)], q, d, 'steel', .2, 48) for s in (-1, 1)]
def burst_a():
    """straight pipe along x, split near its end"""
    P = [burst_pipe((-64, 0, 0), (1, 0, 0), 128, 5.6, 110, (0, -1, -.1), size=(11, 58), out=3, seed=4)]+[q for x in (-46, -8) for q in collar((x, 0, 0), OX, 5.6)]+[lathe([(5.2, x), (6.1, x), (6.1, x+5), (5.2, x+5)], (0, 0, 0), OX, 'frame', .3, 48) for x in (-64, 59)]+[lathe([(5.2, -34), (6, -34), (6, -20), (5.2, -20)], (0, 0, 0), OX, 'dark', .25, 48)]+[lathe([(5.8, x), (6.4, x), (6.4, x+1), (5.8, x+1)], (0, 0, 0), OX, 'steel', .2, 48) for x in (-32, -27.5, -23)]
    return join('bursta', flat(P))
PBURSTA = [([(6*math.cos(a), 6*math.sin(a)) for a in round_(8, math.pi/8)], -64, 64)]
def burst_b():
    """three pipes that come up from the wall side by side; the two behind are torn"""
    P = []
    for i, (x, y, z) in enumerate(((0, 0, 58), (-12, 8, 72), (-24, 16, 86))):
        r = 5.6 if i == 0 else 5.4; R = 13; P += [bent('bend', [(-58, y, z), (x, y, z), (x, y, z+R+3)], r, R, 'paint')]; m = 'frame'
        P += [disc((x, y, z+R+2), Z, r, 192-z-R-2, 'paint', 0, 48)] if i == 0 else [burst_pipe((x, y, z+R+2), Z, 192-z-R-2, r, 112-z-R-2, (-.5, -1, 0) if i == 1 else (.8, -1, 0), size=(9, 66), out=2.6, seed=6+i)]
        P += collar((x, y, 178-i*6), Z, r, 2.8)+collar((x, y, z+R+3.4), Z, r, 2.2)+collar((x-R-4, y, z), OX, r, 2.2)+[lathe([(r-.4, 150-i*5), (r+.4, 150-i*5), (r+.4, 164-i*5), (r-.4, 164-i*5)], (x, y, 0), Z, 'dark', .25, 48), lathe([(r-.4, 187.6), (r+.5, 187.6), (r+.5, 192), (r-.4, 192)], (x, y, 0), Z, m, .3, 48)]
    P += [B(-31, 21.4, 140, 7, 23, 143, 'steel', .4)]+[B(x-1.4, y+4, 140, x+1.4, 22, 143, 'steel', .4) for x, y in ((0, 0), (-12, 8), (-24, 16))]
    return join('burstb', flat(P))
PBURSTB = [((x-5, y-5, z), (x+5, y+5, 192)) for x, y, z in ((0, 0, 58), (-12, 8, 72), (-24, 16, 86))]+[((-58, y-5, z-5), (x, y+5, z+5)) for x, y, z in ((0, 0, 58), (-12, 8, 72), (-24, 16, 86))]

# --- claw machine of Old Communications ("snail"): body with an open front that three curved shells close ---------------------------
def shell(tab, a0, a1, extra):
    """curved cover: tab = half profile (x, radius) round the x axis; angles in degrees from -y upwards"""
    pr = smooth([(-x, r, 0) for x, r in tab[::-1]][:-1]+[(x, r, 0) for x, r in tab], 40); n = len(pr)-1
    def at(u, a, k=0):
        t = u*n; i = min(int(t), n-1); p = Vector(pr[i]).lerp(Vector(pr[i+1]), t-i); T = (Vector(pr[min(i+1, n)])-Vector(pr[i])).normalized(); N = Vector((-T.y, T.x, 0)); p = p+N*k; c, s = math.cos(math.radians(a)), math.sin(math.radians(a)); return Vector((p.x, -p.y*c, p.y*s)), Vector((N.x, -N.y*c, N.y*s)), T, c, s
    def slab(u0, u1, b0, b1, k0, k1, m, e, nu=40, nv=14):
        bm = bmesh.new(); L = [[[bm.verts.new(at(u0+(u1-u0)*i/nu, b0+(b1-b0)*j/nv, k)[0]) for j in range(nv+1)] for i in range(nu+1)] for k in (k0, k1)]
        for l in L:
            for i in range(nu):
                for j in range(nv): bm.faces.new((l[i][j], l[i+1][j], l[i+1][j+1], l[i][j+1]))
        for i in range(nu):
            for j in (0, nv): bm.faces.new((L[0][i][j], L[0][i+1][j], L[1][i+1][j], L[1][i][j]))
        for j in range(nv):
            for i in (0, nu): bm.faces.new((L[0][i][j], L[0][i][j+1], L[1][i][j+1], L[1][i][j]))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces); return bevel(obj('slab', bm, m), e, 2, 40)
    def on(u, a, objs):   # parts modelled facing +x (y along the width, z up the angle)
        p, N, T, c, s = at(u, a); U = Vector((T.x, -T.y*c, T.y*s)).normalized(); V = N.cross(U); return moved(flat(objs), Matrix.Translation(p) @ Matrix(((N.x, U.x, V.x, 0), (N.y, U.y, V.y, 0), (N.z, U.z, V.z, 0), (0, 0, 0, 1))))
    d = a1-a0; P = [slab(0, 1, a0, a1, -3, 0, 'paint', .5)]+[slab(.02, .98, a, a+d*.07, -.4, .9, 'frame', .3, 40, 2) for a in (a0+d*.03, a1-d*.1)]+[slab(u, u+.035, a0+d*.02, a1-d*.02, -.4, 1.1, 'frame', .3, 2, 14) for u in (.012, .953, .3, .665)]+[slab(.1, .9, a, a+d*.1, -4.4, -2.6, 'dark', .4, 30, 2) for a in (a0+d*.2, a0+d*.5, a0+d*.75)]
    P += [q for u in (.03, .18, .32, .5, .68, .82, .97) for a in (a0+d*.065, a1-d*.065) for q in on(u, a, [bolt((.9, 0, 0), OX, 1, .6)])]
    return join('shell', flat(P+extra(on, slab, a0, d)))
def port(r=9): return [disc((-1, 0, 0), OX, r, 2.4, 'frame', .5, 48), disc((1, 0, 0), OX, r*.62, 1.2, 'dark', .3, 48), disc((1.6, 0, 0), OX, r*.3, 1.4, 'steel', .3, 6)]+[bolt((1.4, r*.8*math.cos(a), r*.8*math.sin(a)), OX, .8, .5) for a in round_(6)]
def vent(w=9, h=6): return [W(rr(-w, -h, w, h, 1.4), -1, 1.1, 'frame', .35)]+[W(rr(-w+1.6, z, w-1.6, z+1.3, .5), .7, 1.8, 'dark', .2) for z in np.arange(-h+1.4, h-2, 2.6)]
def shell1(): return shell([(0, 110.6), (28.5, 105.4), (53.7, 90.8), (64.9, 67)], 0, -45, lambda on, slab, a, d: on(.5, a+d*.28, vent(14, 5))+on(.2, a+d*.55, port(5))+on(.8, a+d*.55, port(5))+[slab(.36, .64, a+d*.5, a+d*.84, -.4, 1, 'paint', .4, 14, 6)]+on(.5, a+d*.67, [W(rr(-9, -2, 9, 2, .8), .6, 1.8, 'dark', .3)]))
def shell2(): return shell([(0, 112.1), (29.5, 106.7), (55.8, 91.3), (67.6, 66.8)], 0, 45, lambda on, slab, a, d: on(.5, a+d*.32, port(10))+[slab(.37, .63, a+d*.6, a+d*.86, -.4, 1, 'paint', .4, 14, 6)]+[q for u in (.2, .8) for q in on(u, a+d*.5, vent(6, 9))])
def shell3(): return shell([(0, 115.5), (30.9, 109.8), (58.8, 93.4), (71.2, 67.9)], 45, 90, lambda on, slab, a, d: [q for u in (.22, .78) for q in on(u, a+d*.5, port(9.4))]+on(.5, a+d*.5, vent(13, 9)))
SH1 = [((-50, -108, -30), (50, -86, 0)), ((-50, -96, -72), (50, -66, -30))]
SH2 = [((-50, -108, 0), (50, -86, 30)), ((-50, -96, 30), (50, -66, 72))]
SH3 = [((-50, -76, 72), (50, -30, 96)), ((-50, -40, 90), (50, 0, 110))]

def snail_body():
    st = lambda r, x, y1=176, n=30: [(x, -r*math.cos(a), r*math.sin(a)) for a in np.linspace(-math.pi/2, math.pi/2, n+1)]+[(x, y1, r), (x, y1, -r)]
    S = [bevel(loft('hull', [st(r, x) for x, r in ((56, 75.9), (66, 75.9), (72, 74.6), (76.4, 71.6), (79.4, 66), (81.6, 58), (83.4, 48))], 'paint'), .4, 2, 40), bevel(loft('door', [st(r, x, 171) for x, r in ((80, 50), (85, 49), (86.6, 45), (87.6, 38))], 'frame'), .4, 2, 40), bevel(loft('rim', [st(r, x, 174) for x, r in ((82.4, 55), (84.4, 54.4), (84.4, 51), (82.4, 50.4))], 'dark'), .3, 2, 40)]
    S += [W(rr(4, 6, 60, 32, 3), 87, 88.8, 'paint', .5), W(rr(4, -32, 60, -6, 3), 87, 88.8, 'paint', .5), W(rr(72, -32, 160, -4, 4), 87, 88.6, 'dark', .5), W(rr(72, 4, 160, 32, 4), 87, 88.6, 'dark', .5)]+[W(rr(y, z0+4, y+5, z0+24, 2), 88.2, 89.6, 'frame', .4) for z0 in (-32, 4) for y in range(78, 154, 10)]+[W(rr(-30, -14, -6, 14, 4), 87, 89, 'dark', .5), disc((88.4, -18, 0), OX, 7, 1.8, 'steel', .4, 40), disc((89.8, -18, 0), OX, 3, 1.4, 'dark', .3, 6)]
    S += [bolt((88.4, y, z), OX, 1.2, .8) for y in (8, 56) for z in (-28, -10, 10, 28)]+[q for a in np.radians(range(-80, 81, 20)) for q in moved([bolt((82.6, -58, 0), OX, 1.6, 1.4)], Matrix.Rotation(-a, 4, 'X'))]+[bolt((82.6, y, z), OX, 1.6, 1.4) for y in range(14, 170, 26) for z in (-58, 58)]
    S += [W(rr(y, 60, y+22, 72, 2), 74, 80.6, 'frame', .6) for y in (20, 70, 120)]+[W(rr(y, -72, y+22, -60, 2), 74, 80.6, 'frame', .6) for y in (20, 70, 120)]
    P = both_x(S)
    ho = smooth([(-67.5, 74, 0), (-65.6, 90, 0), (-55, 104.6, 0), (-33.3, 117, 0), (0, 123.4, 0), (33.3, 117, 0), (55, 104.6, 0), (65.6, 90, 0), (67.5, 74, 0)], 48); O = [(p[0], p[1]) for p in ho]; I = [(x*.92, z-6.5) for x, z in O[::-1]]
    P += [F(ccw(O+I), 0, 118, 'frame', 1), F(ccw([(x*1.02, z+1.4) for x, z in O]+[(x*.985, z-2) for x, z in O[::-1]]), 6, 14, 'dark', .6), F(ccw([(x*1.02, z+1.4) for x, z in O]+[(x*.985, z-2) for x, z in O[::-1]]), 100, 108, 'dark', .6), F(ccw([(x*.95, max(z-3, 60)) for x, z in O]+[(58, 58), (-58, 58)]), 104, 116, 'dark', .8)]
    P += [moved([H(rr(-15, 26, 15, 92, 4), -1, 1.8, 'paint', .6)]+[H(rr(-10, y, 10, y+4, 1.6), 1.2, 3, 'dark', .4) for y in range(34, 84, 10)], Matrix.Translation((s*48, 0, 111.4 if s else 123)) @ Matrix.Rotation(s*math.radians(33), 4, 'Y')) for s in (-1, 0, 1)]
    P += [B(-60, 22, -76, 60, 176, 76, 'frame', 1), B(-46, 172, -60, 46, 178, 60, 'dark', 1), H(rr(-40, 124, 40, 168, 4), 75, 78, 'dark', .8)]+[H(rr(-34, y, 34, y+4, 1.6), 77, 80, 'frame', .5) for y in range(130, 164, 8)]
    # floor step and round bumper
    ar = lambda x1, y0, y1, n=20: [(x1*math.sin(t), y1+(y0-y1)*math.cos(t)) for t in np.linspace(-math.pi/2, math.pi/2, n+1)]
    P += [H(ccw(ar(61.1, -75.2, -46)+[(61.1, 24), (-61.1, 24)]), -76, -58, 'paint', 1.4), H(ccw(ar(62, -76.2, -46)+[(62, -40), (-62, -40)]), -70, -64, 'dark', .6), H(ccw(ar(55, -68.6, -46)+[(55, 24), (-55, 24)]), -59, -47, 'dark', 1)]+[H(rr(x-7, -60, x+7, -14, 2), -47.6, -45, 'frame', .6) for x in (-36, -12, 12, 36)]+[H(rr(x-5, y, x+5, y+3, 1), -45.4, -44, 'dark', .3) for x in (-36, -12, 12, 36) for y in range(-54, -18, 8)]
    # sloping back wall, left claw socket stands up, right one is sunk
    P += [W(ccw([(-9, -47), (30, -47), (30, 26), (13, 26)]), -57, 57, 'frame', .8)]
    sock = lathe([(.01, -34), (20, -34), (24, -30), (25.4, -6), (26.4, -3), (26.4, 0), (24.6, 1.6), (19.4, 1.6), (18.6, 0), (18.6, -14), (.01, -14)], (-32, -1.4, 13.2), (0, -.5, .866), 'frame', .5, 96); P += [sock, lathe([(19.6, 1), (24.4, 1), (24, 2.4), (20, 2.4)], (-32, -1.4, 13.2), (0, -.5, .866), 'accent', .3, 96), lathe([(.01, -14.6), (10, -14.6), (8, -9), (.01, -8)], (-32, -1.4, 13.2), (0, -.5, .866), 'steel', .6, 64)]
    ax = (0, -.92, .39); P += [lathe([(18, -3), (26.4, -3), (26.4, 2), (24.6, 3.6), (19.4, 3.6), (18, 2)], (31, -2.5, 3), ax, 'frame', .5, 96), lathe([(19.8, 3), (24.2, 3), (23.8, 4.4), (20.2, 4.4)], (31, -2.5, 3), ax, 'accent', .3, 96), lathe([(.01, -3), (18.6, -3), (18.6, .6), (.01, .6)], (31, -2.5, 3), ax, 'dark', .4, 96), lathe([(.01, 0), (7, 0), (5.6, 4), (.01, 5)], (31, -2.5, 3), ax, 'steel', .5, 64)]
    # striped apron and instrument cluster below the hood
    P += [W(ccw([(12, 24), (30, 24), (30, 60), (18, 60)]), -58, 58, 'dark', .8)]; up = Vector((0, 6, 36)).normalized(); fr = Matrix(((1, 0, 0, 0), (0, up.y, -up.z, 11.6), (0, up.z, up.y, 26), (0, 0, 0, 1)))
    P += moved([H(ccw([(x, 0), (x+11, 0), (x+11+s*22, 32), (x+s*22, 32)] if s > 0 else [(x, 0), (x+11, 0), (x+11-22, 32), (x-22, 32)]), -.4, 1.2, 'accent', .4) for s, xs in ((-1, (-14, -33)), (1, (3, 22))) for x in xs], fr)
    P += [W(rr(13, 57, 40, 104, 3), -56, 56, 'frame', 1), W(ccw([(7, 60), (40, 58), (40, 110), (18, 110), (9, 100), (7, 90)]), -27, 27, 'dark', 1.2), W(ccw([(4.6, 57), (16, 57), (16, 66), (7, 68)]), -29, 29, 'steel', .6)]+[F(rr(-22, 71, 22, 92, 3), 5.4, 8.4, 'frame', .6)]+[q for s in (-1, 1) for q in (lathe([(5, -1), (8.4, -1), (8.4, 2.6), (5, 2.6)], (s*10.4, 6, 81.4), (0, -1, 0), 'steel', .4, 48), lathe([(.01, -1), (5.4, -1), (5.4, .6), (.01, 2)], (s*10.4, 6, 81.4), (0, -1, 0), 'lamp', .3, 40))]
    P += both_x([lathe([(.01, 30), (11, 30), (13, 31.6), (13, 34), (11.6, 35), (11.6, 48), (13, 49), (13, 51), (11, 52.6), (.01, 52.6)], (0, 17, 80), OX, 'frame', .4, 64), lathe([(12.4, 38), (13.4, 38), (13.4, 40), (12.4, 40)], (0, 17, 80), OX, 'steel', .25, 64), lathe([(12.4, 43), (13.4, 43), (13.4, 45), (12.4, 45)], (0, 17, 80), OX, 'steel', .25, 64), tube('hose', [(40, 14, 68), (44, 6, 56), (48, 4, 40), (52, 10, 26)], 2, 'rubber', 8, 12), tube('hose', [(35, 14, 68), (37, 5, 54), (41, 3, 38), (46, 9, 24)], 1.6, 'rubber', 8, 12)])
    return join('snailbody', flat(P))
SNAIL = [((58, -56, -50), (87, 176, 50)), ((58, -20, -76), (80, 176, 76)), ((-87, -56, -50), (-58, 176, 50)), ((-80, -20, -76), (-58, 176, 76)), ((-60, 14, -76), (60, 176, 76)), ((-60, -66, -76), (60, 14, -47)), ((-66, 0, 74), (-54, 118, 100)), ((54, 0, 74), (66, 118, 100)), ((-46, 0, 108), (46, 118, 121)), ((-58, 14, 57), (58, 116, 108))]
