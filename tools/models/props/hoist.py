# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resurrection of Evil: the lift of the dig, a deck that hangs on two clamps, and the tracked generator car with the mast it climbs. id put both
together from machines of the other levels, so the finished ones serve here too, on the same spots"""
import arena, fixtures, furniture, loader, plant, sliding, welder
from hpm import *

def set_(o, k, R3, t):
    """a finished model at scale k (number or three), turned by the 3 x 3 matrix and moved"""
    k = (k, k, k) if not hasattr(k, '__len__') else k; M = Matrix([[R3[i][j]*k[j] for j in range(3)]+[t[i]] for i in range(3)]+[[0, 0, 0, 1]]); return moved(flat([o]), M)
QUARTER = ((0, 1, 0), (-1, 0, 0), (0, 0, 1)); HALF = ((-1, 0, 0), (0, -1, 0), (0, 0, 1))

# --- deck with clamps and shield --------------------------------------------------------------------------------------------------------------------------
def lift_deck():
    x0, y0, x1, y1 = -48, -54.1, 57.9, 51.8; P = [Hz(rr(x0+1.6, y0+1.6, x1-1.6, y1-1.6, .8), 9.7, 11.95, 'paint', .4, 3), Hz(rr(x0+1.6, y0+1.6, x1-1.6, y1-1.6, .8), 2.4, 4.9, 'frame', .4, 3), Hz(rr(x0+3.4, y0+3.4, x1-3.4, y1-3.4, .4), 4.4, 10, 'dark', 0)]
    # edge profile all round, web plates in the channel, corner shoes
    for z0, z1, m in ((9.4, 12.2, 'paint'), (2.8, 5.2, 'frame')):
        e = Hz(rr(x0, y0, x1, y1, 1), z0, z1, m, 0); cut(e, Hz(rr(x0+4.4, y0+4.4, x1-4.4, y1-4.4, .4), 0, 20, 'dark', 0)); P += [bevel(e, .5, 3, 30)]
    for k in range(8):
        a, b = x0+9+k*12.6, y0+9+k*12.5
        P += [Fy(rr(a, 4.6, a+1.4, 10, .1), y0+1.6, y0+4, 'frame', .15), Fy(rr(a, 4.6, a+1.4, 10, .1), y1-4, y1-1.6, 'frame', .15), Wx(rr(b, 4.6, b+1.4, 10, .1), x0+1.6, x0+4, 'frame', .15)]
    for x in (x0, x1):
        for y in (y0, y1): sx, sy = (1 if x < 0 else -1), (1 if y < 0 else -1); q = [(x-sx*.3, y-sy*.3), (x+sx*9, y-sy*.3), (x-sx*.3, y+sy*9)]; P += [Hz(ccw(q), 3, 12.6, 'frame', .4, 3), bolt((x+sx*2.4, y+sy*2.4, 12.6), Z, .8, .4, 'steel', 'hex')]
    # nine floor plates with open joints, one of them the service hatch
    for i in range(3):
        for j in range(3):
            a, b, w = x0+5.2+i*32, y0+5.2+j*32, 31.2; P += [Hz(rr(a, b, a+w, b+w, .6), 11.8, 12.75, 'paint', .15, 2)]+[bolt((a+u, b+v, 12.7), Z, .55, .15, 'steel', 'socket') for u in (1.8, w-1.8) for v in (1.8, w-1.8)]
            if (i, j) == (1, 1): P += [Hz(rr(a+5, b+5, a+w-5, b+w-5, 1.4, 5), 12.6, 13.05, 'frame', .15, 2), Hz(rr(a+12, b+6.6, a+19, b+8.6, .8, 5), 12.9, 13.25, 'dark', .1)]
            else: P += [Hz(rr(a+5+u*3.2, b+w*.5-6, a+6.2+u*3.2, b+w*.5+6, .5, 4), 12.7, 12.95, 'paint', .1, 2) for u in range(7)] if (i+j) % 2 else []
    return P
def squash(v):
    """height of the tall shield on this lift: its lower end keeps its shape, the plates above are shorter"""
    return float(np.interp(v, (-200, 2, 26, 41, 100, 197, 400), (68-200*.43652, 68.87, 72.4, 79.1, 85.8, 100.6, 100.6+203*.43652)))
def lift():
    s = arena.shield()
    for v in s.data.vertices: x, y, z = v.co; v.co = (74.453-.43652*x, -.43652*y, squash(z))
    c = [repaint(o, paint='frame') for y in (13.191, -13.191) for o in set_(plant.gear_cabinet(), .32913, ((0, -1, 0), (1, 0, 0), (0, 0, 1)), (63.6105, y, -12.6094))]
    # the bracket that ties the deck to the clamps
    P = [Hz(rr(52, -21, 58.6, 21, 1), 3, 9.8, 'steel', .6, 3)]+[bolt((58.4, y, 6.4), X, 1, .6, 'steel', 'hex') for y in (-3.6, 3.6)]
    return join('lift_platform3', flat([s]+c+lift_deck()+P))
def lift_ink(v, p, c):
    """floor in old brown green with a worn yellow rim, the shield in pale grey"""
    x, y, z = p.T; d = z < 13.4; rim = d & (z > 9) & ((x < -43.4) | (x > 53.6) | (y < -49.4) | (y > 47.2)); f = lambda *k: np.array(k, 'f4'); c = np.where(d[:, None], f(.085, .072, .045), c); return np.where(rim[:, None], f(.36, .17, .025), c)
LIFT_S = [((-48, -54.1, 2.4), (57.9, 51.8, 12.9)), ((53, 6.3, -12.6), (72.8, 20, 29.5)), ((53, -20, -12.6), (72.8, -6.3, 29.5)), ((43, -14, 18.4), (72, 14, 120)), ((69, 15.9, 43), (89, 18.3, 67.6)), ((69, -18.3, 43), (89, -15.9, 67.6))]

# --- generator car ----------------------------------------------------------------------------------------------------------------------------------------
def mast():
    side = lambda b, d=0: [(57.9+d, b[0]+d)]+[(x-d, z) for x, z in b[1]]+[(57.9+d, b[2]-d)]
    lo = [(57.9, 1.3), (88.6, 1.3), (89.4, 4), (87, 55), (78.6, 80), (76.8, 102), (75.4, 108), (57.9, 108)]; hi = [(58.6, 100), (75.6, 100), (75.6, 290.8), (70.6, 299.5), (58.6, 299.5)]
    P = [Fy(corners(ccw(lo), 1.4), -7.4, 7.4, 'paint', .9, 3), Fy(corners(ccw(hi), 1), -4.4, 4.4, 'paint', .7, 3)]
    # climbing rail with its rack, side covers, ladder of bolts, cable
    P += [Hz(rr(56.6, -2.6, 59.6, 2.6, .4), 12, 296, 'steel', .3)]+[Hz(rr(56, -1.7, 57.4, 1.7, .3), 16+k*7, 19.4+k*7, 'steel', .2) for k in range(40)]
    for s in (-1, 1):
        f = lambda q, a, b, m, e=.25: Fy(corners(ccw(q), .8), *sorted((s*a, s*b)), m, e, 3)
        P += [f([(62, 10), (82, 10), (80.6, 50), (73.6, 74), (62, 74)], 7, 8.1, 'frame'), f([(62, 118), (72, 118), (72, 196), (62, 196)], 4, 5, 'frame'), f([(62, 204), (72, 204), (72, 284), (62, 284)], 4, 5, 'frame')]
        P += [bolt((x, s*8, z), (0, s, 0), .9, .5, 'steel', 'hex') for x, z in ((64, 12), (80, 12), (64, 72), (78.4, 50))]+[bolt((x, s*4.9, z), (0, s, 0), .7, .4, 'steel', 'hex') for x in (63.4, 70.6) for z in (120, 194, 206, 282)]
        P += [bolt((60, s*7.3, z), (0, s, 0), .8, .5, 'steel', 'hex') for z in (84, 92, 100)]
    P += [sweep(bent([(77, 2.2, 292), (77, 2.2, 112), (80, 2.2, 98), (81, 2.2, 82), (90, 2.2, 56), (96, 2.2, 50)], 5), 1.1, 'rubber', n=14)]+[Wx(rr(.4, z, 4, z+3, .5), 75, 78.8, 'steel', .3) for z in (130, 172, 214, 256)]
    return P
def generator_drum():
    cy, cz = -20.6, 67.4; hx = lambda r, x, y0=0: [(x, y, z) for y, z in corners(ccw([(cy+r*math.cos(t), cz+r*math.sin(t)*.9725*1.0) for t in np.linspace(0, 2*math.pi, 6, endpoint=False)]), 3, 6)]
    d = loft('drum', [hx(25, 117.6), hx(30.3, 122.4), hx(30.3, 216)], 'paint')
    # window on the upper right: coils show inside
    cut(d, moved([Hz(rr(142, -9, 169.4, 9, 1.6, 5), -7, 9, 'dark', 0)], T(0, cy+30.3*.75, cz+30.3*.8423*.5) @ R(-60, 'X'))[0]); P = [bevel(d, .7, 3, 25)]
    fc = lambda parts, a: moved(flat(parts), T(0, cy, cz) @ R(a, 'X') @ T(0, 0, 30.3*.8423))
    P += [lathe([(16, k*4.4), (19, k*4.4), (19, 3+k*4.4), (16, 3+k*4.4)], (142.6, cy, cz), X, 'accent', .4, 48) for k in range(6)]+[lathe([(.01, 0), (16.6, 0), (16.6, 30), (.01, 30)], (141, cy, cz), X, 'dark', .3, 48)]
    fr = Hz(rr(140, -11, 171.4, 11, 2, 5), -1, .9, 'frame', 0); cut(fr, Hz(rr(143, -8, 168.4, 8, 1.4, 5), -9, 9, 'dark', 0)); P += fc([bevel(fr, .25, 2, 30)]+[bolt((x, y, .8), Z, .8, .4, 'steel', 'hex') for x in (141.5, 169.9) for y in (-9, 9)], -60)
    # covers on the other faces, a band at each end, lifting eyes
    P += fc([Hz(rr(140, -11, 176, 11, 2, 5), -.6, .9, 'frame', .3, 3), Hz(rr(184, -9, 204, 9, 2, 5), -.6, .7, 'paint', .3, 3)]+[bolt((x, y, .8), Z, .8, .4, 'steel', 'hex') for x in (142, 174) for y in (-9, 9)], 60)
    P += fc([Hz(rr(140, -9, 160, 9, 2, 5), -.6, .7, 'paint', .3, 3)]+[Hz(rr(170+k*4.4, -8, 172.4+k*4.4, 8, 1.1, 5), -1, .5, 'dark', .1) for k in range(7)], 0)+fc([Hz(rr(136, -10, 204, 10, 2, 5), -.6, .9, 'frame', .3, 3)], 120)
    for a, b in ((124, 129), (208, 214)): P += [bevel(loft('band', [hx(31.3, a), hx(31.3, b)], 'frame'), .4, 3, 25)]
    for x in (132, 204): q = [(x+2.8*math.cos(t), cy, 95.6+2.8*math.sin(t)) for t in np.linspace(0, 2*math.pi, 24, endpoint=False)]; P += [sweep(q, .8, 'steel', closed=True, n=12)]
    P += [Hz(rr(x-4, cy-15, x+4, cy+15, 1), 36.8, 44, 'frame', .5, 3) for x in (134, 204)]
    return P
def hood():
    """round end hood with straight feet, the opening towards the drum, its fan behind a grille at the far end"""
    cy, cz = -20.6, 72.9; q = lambda r, x: [(x, cy-r, 38.1)]+[(x, cy-r*math.cos(t), cz+r*math.sin(t)) for t in np.linspace(0, math.pi, 41)]+[(x, cy+r, 38.1)]
    b = loft('hood', [q(25.5, 214.7), q(28.4, 219.5), q(36, 231.6), q(36, 250.7)], 'paint'); cut(b, lathe([(.01, -9), (22, -9), (22, 9), (.01, 9)], (218, cy, 70.8), X, 'dark', 0, 72), lathe([(.01, 0), (27, 0), (27, 9), (.01, 9)], (246.6, cy, cz), X, 'dark', 0, 72)); P = [bevel(b, .9, 3, 22)]
    P += [lathe([(21, 211), (23.6, 211), (23.6, 216.4), (21, 216.4)], (0, cy, 70.8), X, 'frame', .3, 84), lathe([(26, 249), (29, 249), (29, 251.6), (28, 252.4), (26, 252.4)], (0, cy, cz), X, 'frame', .25, 96), lathe([(.01, 248), (6, 248), (6, 251.6), (5, 252.4), (.01, 252.4)], (0, cy, cz), X, 'frame', .25, 48)]
    P += [Wx([(cy+u*math.cos(k*math.pi/6)-v*math.sin(k*math.pi/6), cz+u*math.sin(k*math.pi/6)+v*math.cos(k*math.pi/6)) for u, v in ((5, -.7), (27, -.7), (27, .7), (5, .7))], 249.6, 251, 'steel', .2) for k in range(12)]+[lathe([(r-.45, 250), (r+.45, 250), (r+.45, 251.3), (r-.45, 251.3)], (0, cy, cz), X, 'steel', .1, 72) for r in (12, 17.4, 22.6)]
    for k in range(7): P += moved([bevel(loft('blade', [[(247.4, -2, 5), (248, 2, 5), (247.6, 2, 5), (247, -2, 5)], [(246.7, -7, 25), (248.7, 6, 25), (248.3, 6, 25), (246.3, -7, 25)]], 'dark'), .05, 1)], T(0, cy, cz) @ R(k*360/7, 'X'))
    P += [Hz(rr(232, cy+s*33-4.4, 251, cy+s*33+4.4, 1), 37, 40, 'frame', .5, 3) for s in (-1, 1)]+[bolt((x, cy+s*36.6, 38.6+0), Z, 1, 1.8, 'steel', 'hex') for x in (235, 248) for s in (-1, 1)]
    P += [Fy(rr(234, 46, 248, 68, 1.4, 5), *sorted((cy+s*35.6, cy+s*36.7)), 'frame', .3, 3) for s in (-1, 1)]
    return P
def desk_():
    """operator's stand: two yellow cheeks, dark body, the housing with the screen that leans back"""
    q = [(9.4, 32.9), (9.4, 56.1), (15.7, 57.8), (17.7, 64), (19.2, 64), (27.8, 60.3), (54.5, 60.3), (56, 59.2), (56, 32.9), (31.2, 32.9), (31.2, 26.4), (17, 26.4)]; P = [Wx(corners(ccw(q), .8, 4), a, a+3.9, 'paint', .5, 3) for a in (105.8, 140.1)]
    P += [Wx(corners(ccw([(9.4, 33), (9.4, 55), (16, 57), (28, 58.4), (54, 58.4), (54, 33)]), .8, 4), 109, 141, 'frame', .4, 3)]+[bolt((x, y, z), (s, 0, 0), .9, .5, 'steel', 'hex') for x, s in ((105.8, -1), (144, 1)) for y, z in ((14, 37), (14, 52), (51, 37), (51, 55.6))]
    b = hull('box', [(112, 36, 45.5), (137.4, 36, 45.5), (112, 46.5, 65), (137.4, 46.5, 65), (112, 50.3, 40), (137.4, 50.3, 40), (112, 59.6, 65.4), (137.4, 59.6, 65.4), (112, 64.6, 48.6), (137.4, 64.6, 48.6)], 'frame'); P += [bevel(b, .8, 3, 25)]+[Hz(rr(116+k*3.6, 48, 118+k*3.6, 57, .8, 4), 64.8, 65.9, 'dark', .1) for k in range(6)]
    return P
U_ = Vector((0, -3.92, 13.62)).normalized(); N_ = Vector((0, U_.z, -U_.y)); C_ = Vector((124.71, 66.62, 57.75))
def body():
    M3 = [[-1, -0, 0], [0, -N_.y, U_.y], [0, -N_.z, U_.z]]; r = math.sqrt(.5)
    P = set_(loader.deck(), (.5959, .5840, .59), ((0, 1, 0), (-1, 0, 0), (0, 0, 1)), (179.915, 0, .26))+set_(fixtures.belt_machine(), .5461, QUARTER, (101.3836, -29.1586, 33.0728))
    P += set_(sliding.claw(), .264, ((r, r, 0), (0, 0, 1), (r, -r, 0)), (153.0691, 48.7871, 46.887))+set_(welder.snail_body(), .1008, HALF, (153.0854, 49.5609, 45.685))+set_(furniture.flat_monitor(), (.336, .336, .39), M3, C_-N_*1.38)
    # dark glass behind the game's picture, bracket between screen and housing, shaft from the belt machine to the drum
    f = lambda w, h, n: [tuple(C_+Vector((x, 0, 0))+U_*z+N_*n) for x, z in ((-w, -h), (w, -h), (w, h), (-w, h))]
    P += [hull('glass', f(8, 6.9, -.7)+f(8, 6.9, .02), 'screen'), hull('bracket', f(6, 5, -2.2)+f(7.4, 6.4, -9), 'frame'), lathe([(.01, 100), (2.4, 100), (2.4, 119), (.01, 119)], (0, -31, 59), X, 'steel', .2, 32)]
    return join('lift_platform3_body', flat(P+mast()+generator_drum()+hood()+desk_()))
def body_gui():
    o = C_+N_*.12; a, b = Vector((8.05, 0, 0)), U_*6.95; yield ('textures/common/entitygui', tuple(o+a-b), tuple(o-a-b), tuple(o-a+b), tuple(o+a+b), ((0, 0), (1, 0), (1, 1), (0, 1)))
BODY_S = [((91, -57.2, .3), (268.7, 57.2, 38)), ('column', [(72.5, -33.4), (91, -57.2), (91, 57.2), (72.5, 33.4)], 6, 34), ('column', [(268.7, -57.2), (287.4, -33.4), (287.4, 33.4), (268.7, 57.2)], 6, 34), ((57.9, -7.4, 1.3), (84, 7.4, 108)), ((57.9, -4.4, 108), (76.5, 4.4, 299.5)),
    ((79, -45, 33), (118, -14, 80)), ((118, -46, 38), (214.7, 5, 97)), ((214.7, -56.6, 38), (250.7, 15.4, 90)), ((214.7, -46, 90), (250.7, 5, 108)), ((105.8, 9.4, 33), (144, 66, 62)), ((144, 32, 38), (162, 57, 58))]
