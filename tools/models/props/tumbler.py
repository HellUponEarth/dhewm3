# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resurrection of Evil: the four parts of the yellow tumbler machine in Erebus 4 (fork on a mast, arm, foot, gate) and the two flag room
emblems of the capture the flag levels, a gear with a bolt and a gear with a hammer."""
from berg import *

def pocket(o, poly, make, face, d, mat='dark'):
    """sink a panel into plate o: cut the outline and set a dark sheet on the floor. make = Wx or Fy, face = plane, d = direction into the plate"""
    a, b = sorted((face-d*2, face+d*1.1)); cut(o, make(ccw(poly), a, b, mat, 0)); a, b = sorted((face+d*.75, face+d*1.8)); return make(ccw(inset(ccw(poly), .25)), a, b, mat, .12)
def screws(pts, axis, r=.62): return [bolt(p, axis, r, .4, 'steel', 'hex') for p in pts]
def ram(x, y, z0, z1, r=1.9):
    """hydraulic ram: barrel above, bright rod below, gland and clevis"""
    m = z0+(z1-z0)*.46; return [lathe([(.05, m), (r-.25, m), (r, m+.4), (r, z1), (.05, z1)], (x, y, 0), Z, 'dark', .12, 28), lathe([(.05, z0+2), (r*.62, z0+2), (r*.62, m+1), (.05, m+1)], (x, y, 0), Z, 'steel', 0, 24),
        lathe([(.05, m-1.6), (r*.9, m-1.6), (r*1.18, m-1.1), (r*1.18, m+1.1), (r*.9, m+1.5), (.05, m+1.5)], (x, y, 0), Z, 'frame', .15, 28), lathe([(.05, z0), (r*.95, z0), (r*1.05, z0+.4), (r*1.05, z0+3.4), (r*.7, z0+4), (.05, z0+4)], (x, y, 0), Z, 'frame', .15, 28)]

def fork():
    """head with two cheeks that hold the drum, on a square mast between two rams"""
    P = []; tr = Fy(ccw([(-13.6, 102.2), (-7.9, 96.4), (7.9, 96.4), (13.6, 102.2), (13.6, 104), (-13.6, 104)]), -23.6, 23.6, 'paint', .5, 3)
    kg = Wx(ccw([(-22.5, 97.5), (-12, 92), (-12, 88), (12, 88), (12, 92), (22.5, 97.5)]), -8, 8, 'paint', .6, 3); P += [tr, kg]
    cheek = ccw([(-24, 102), (-24, 119), (-23, 120), (-16, 120), (-8, 112), (-8, 108), (8, 108), (8, 112), (16, 120), (23, 120), (24, 119), (24, 102)])
    for s in (-1, 1):
        o = Wx(cheek, *span(s, 8, 14), 'paint', 0)
        for t in (-1, 1): P += [pocket(o, [(t*10.6, 106), (t*21.6, 106), (t*21.6, 116.8), (t*17.6, 116.8), (t*10.6, 109.8)], Wx, 14*s, -s), pocket(o, [(t*11, 106.6), (t*21, 106.6), (t*21, 116), (t*17.8, 116)], Wx, 8*s, s, 'steel')]
        P.append(bevel(o, .45, 3, 30)); P += [Wx(rr(-6, 98.6, 6, 101, .8), *span(s, 11, 12.4), 'dark', .3)]
        # bearing pads the drum runs on, lifting eye, bolt rows along the joint
        P += [Wx(ccw([(t*8.4, 110.6), (t*16.6, 118.8), (t*17.4, 118), (t*9.2, 109.8)]), *span(s, 8.6, 13.4), 'steel', .2) for t in (-1, 1)]
        P += [lathe([(1.7, 0), (3, 0), (3, 1.3), (1.7, 1.3)], (13.6*s, 0, 104.6), (s, 0, 0), 'steel', .25, 28)]
        P += screws([(14*s, t*y, 103.6) for t in (-1, 1) for y in (8, 13, 18, 22)], (s, 0, 0), .55)
        P += [Wx(rr(-9, 89.6, 9, 91.4, .7), *span(s, 7.6, 8.35), 'dark', .2)]+screws([(8*s, t*10.6, 90.4) for t in (-1, 1)], (s, 0, 0), .5)
    # mast: four corner posts, sunk faces, slider plates and the foot collar
    m = Hz(rr(-4, -4, 4, 4, .7, 4), 0, 89, 'paint', 0)
    for s in (-1, 1):
        for z0, z1 in ((6, 44), (48, 84)): P.append(pocket(m, rr(-2.3, z0, 2.3, z1, .8, 4), Fy, 4*s, -s, 'dark'))
        cut(m, Wx(rr(-1.1, 5, 1.1, 85, .5, 3), *span(s, 3.1, 6), 'dark', 0)); P.append(Wx(rr(-.95, 5.2, .95, 84.8, .4, 3), *span(s, 2.9, 3.35), 'steel', .1))
    P += [bevel(m, .22, 2, 30), Hz(rr(-5.2, -5.2, 5.2, 5.2, 1.2, 5), 0, 3.4, 'frame', .5, 3), Hz(rr(-5.4, -5.4, 5.4, 5.4, 1.2, 5), 83, 88.6, 'frame', .5, 3), Hz(rr(-4.6, -4.6, 4.6, 4.6, .9, 5), 45, 47, 'frame', .3)]
    P += [q for b in (-1, 1) for q in screws([(a*3.6, b*5.4, 85.8) for a in (-1, 1)], (0, b, 0), .5)]
    for s in (-1, 1): P += ram(0, 16*s, 3.8, 95.6)+[Hz(rr(-3, 16*s-3, 3, 16*s+3, .8, 4), 93, 96.8, 'frame', .35)]
    # one hose, on one side only
    P.append(sweep(smooth([(1.6, -16, 47.5), (4.6, -14.5, 52), (6.2, -8, 62), (5.2, -5.6, 74), (5, -6, 84), (6.4, -8, 90), (7, -10, 94), (6, -12, 97)], 6), .55, 'rubber', n=12)); return join('tumbler_1', flat(P))

def arm():
    """closed housing on two cranked legs"""
    def sec(x, zb, zs, zt, w=34.6): return [(x, -w, zb), (x, w, zb), (x, w, zs), (x, 25.9-(34.6-w), zt), (x, -25.9+(34.6-w), zt), (x, -w, zs)]
    o = loft('arm', [sec(3.8, 40, 52, 60), sec(7.8, 36, 52, 60), sec(23.8, 36, 52, 60), sec(27.8, 40, 46.5, 52.4)], 'paint'); P = []
    P += [pocket(o, rr(-28, 41.4, 28, 49.4, 1.2, 4), Wx, 27.8, -1), pocket(o, rr(10, 43, 21, 53, 1.2, 4), Fy, 34.6, -1), pocket(o, rr(10, 43, 21, 53, 1.2, 4), Fy, -34.6, 1)]; P.append(bevel(o, .7, 3, 30))
    # long service panel in front: one louvred half, a handle, two latches
    P += [Wx(rr(-24+k*3, 43, -22.4+k*3, 47.8, .4, 3), 26.8, 27.5, 'steel', .15) for k in range(8)]+[sweep(bent([(27, 6, 45.4), (28.6, 6, 45.4), (28.6, 16, 45.4), (27, 16, 45.4)], .8, 5), .4, 'steel', n=12)]
    P += [Wx(rr(y-1.4, 42.6, y+1.4, 48.2, .6, 4), 26.8, 27.9, 'frame', .2) for y in (-26, 26)]
    # back: sunk frustum plate, two turning bosses
    P += [loft('bk', [[(3.9, y*21.6/17.3, 52+(z-52)*2) for y, z in ((-17.3, 48), (-17.3, 56), (17.3, 56), (17.3, 48))], [(-.2, y, z) for y, z in ((-17.3, 48), (-17.3, 56), (17.3, 56), (17.3, 48))]], 'paint')]
    cut(P[-1], Wx(rr(-15.4, 49.2, 15.4, 54.8, .8, 4), -2, .8, 'dark', 0)); P[-1] = bevel(P[-1], .4, 3, 30); P.append(Wx(rr(-15.2, 49.4, 15.2, 54.6, .7, 4), .6, 1.6, 'dark', .15))
    for s in (-1, 1):
        P += [lathe([(.05, 0), (3.1, 0), (3.1, 1.2), (2.6, 1.7), (1.5, 1.7), (1.5, 1), (.05, 1)], (4, s*28.2, 45), (-1, 0, 0), 'steel', .2, 32)]
        q = ccw([(-4.2, 2), (-4.2, 22), (4.6, 39.7), (15.8, 38), (15.8, 30), (3.8, 18), (3.8, 2), (1.8, 0), (-2.2, 0)]); leg = Fy(q, *span(s, 28, 32), 'dark', 0); P.append(pocket(leg, rr(-2.4, 5, 2, 15, .8, 4), Fy, 32*s, -s, 'steel')); P.append(bevel(leg, .5, 3, 30))
        P += [Fy(ccw([(-4.6, 17), (-4.6, 21.6), (3.9, 38.6), (5.3, 37.9), (-3.2, 20.9), (-3.2, 17)]), *span(s, 28.7, 31.3), 'steel', .25), Hz(rr(4.4, s*30-3.4, 17.6, s*30+3.4, .8, 4), 34.4, 36.5, 'frame', .35)]
        P += screws([(x, 32*s, z) for x, z in ((1, 25), (4, 31), (8, 29), (8, 33.6))], (0, s, 0), .7)+[lathe([(.05, 0), (1.5, 0), (1.5, .8), (.05, .8)], (-.2, 32*s, 19), (0, s, 0), 'steel', .2, 24)]
        P += screws([(7.4, s*y, 60) for y in (10, 24)], Z, .7)
    P += [Hz(rr(8, -22, 22, 14, 1.4, 4), 59.6, 60.7, 'paint', .4, 3)]+screws([(x, y, 60.7) for x in (9.6, 20.4) for y in (-20, -4, 12)], Z, .5); return join('tumbler_2', flat(P))

def foot():
    """two grooved guide blocks"""
    P = []
    for s in (-1, 1):
        q = [(-8, 28), (-8, 20), (-4, 20), (0, 24), (4, 20), (8, 20), (8, 28)]; o = Hz(ccw([(x, s*y) for x, y in q]), 0, 24, 'paint', 0)
        P.append(pocket(o, rr(-5.6, 4, 5.6, 20, 1, 4), Fy, 28*s, -s)); P.append(bevel(o, .5, 3, 30))
        for t in (-1, 1): P += [bevel(loft('wear', [[(t*x, s*y, z) for x, y in ((3.7, 19.9), (4.2, 20.2), (.55, 23.85), (.1, 23.6))] for z in (1, 23)], 'steel'), .08, 2, 30)]
        P += [Fy(rr(-4.6, z, 4.6, z+1.3, .5, 3), *span(s, 26.8, 27.8), 'steel', .18) for z in (6.4, 9.6, 12.8, 16)]
        P += screws([(t*6.8, 28*s, z) for t in (-1, 1) for z in (2.3, 21.7)], (0, s, 0), .6)+[Hz(ccw([(x, s*y) for x, y in ((-8.7, 28.6), (-8.7, 26), (8.7, 26), (8.7, 28.6))]), .0, 1.6, 'frame', .3)]
    return join('tumbler_3', flat(P))

def gate():
    """two posts full of adjusting holes and a hexagonal beam"""
    P = []; h = ccw([(-12, 92), (-12, 100), (-8, 104), (8, 104), (12, 100), (12, 92), (8, 88), (-8, 88)]); b = Fy(h, -18.6, 18.6, 'paint', 0)
    for s in (-1, 1): P.append(pocket(b, rr(-13.4, 93.2, 13.4, 98.8, 1, 4), Wx, 12*s, -s, 'dark'))
    P.append(bevel(b, .6, 3, 30)); g = [(x*1.05, 96+(z-96)*1.08) for x, z in h]; P += [Fy(g, *span(s, 14.6, 17.4), 'frame', .4, 3) for s in (-1, 1)]
    P += [Wx(rr(-12+k*2.6, 93.8, -10.6+k*2.6, 98.2, .4, 3), 10.9, 11.6, 'steel', .15) for k in range(4)]+[sweep(bent([(11, 3, 96), (12.8, 3, 96), (12.8, 10, 96), (11, 10, 96)], .7, 5), .35, 'steel', n=12)]
    for s in (-1, 1):
        o = Wx(ccw([(s*18, 0), (s*20, 0), (s*24, 8), (s*24, 112), (s*18, 112)]), -4, 4, 'paint', 0)
        zs = [12+10*k for k in range(8)]
        for t in (-1, 1): cut(o, Wx(rr(min(s*19.4, s*22.6), 9, max(s*19.4, s*22.6), 86, .8, 4), *span(t, 3.2, 6), 'dark', 0)); P.append(Wx(rr(min(s*19.5, s*22.5), 9.2, max(s*19.5, s*22.5), 85.8, .7, 4), *span(t, 2.6, 3.45), 'dark', .1)); P += [lathe([(.45, 0), (1.05, 0), (1.05, .35), (.45, .35)], (t*3.35, s*21, z), (t, 0, 0), 'steel', .1, 18) for z in zs]
        P.append(pocket(o, rr(-1.6, 40, 1.6, 74, .8, 4), Fy, 24*s, -s)); P.append(bevel(o, .45, 3, 30))
        P += [Hz(rr(-4.7, min(s*17.4, s*24.6), 4.7, max(s*17.4, s*24.6), .8, 4), 108.4, 112.4, 'frame', .4, 3)]+screws([(t*2.4, 24.6*s, 110.4) for t in (-1, 1)], (0, s, 0), .55)
    return join('tumbler_4', flat(P))

def gear():
    """ring with eight teeth, a raised inner rim and a paint field between two edges"""
    q = []
    for k in range(8):
        a = math.pi/4*k; q += [(r*math.cos(a+t), r*math.sin(a+t)) for r, t in ((30.6, -.218), (36.4, -.147), (36.4, .147), (30.6, .218))]
        q += [pol(30.6, a+t) for t in np.linspace(.29, .495, 4)]
    o = Fy(ccw(q), -3.4, 0, 'paint', 0); hole = Fy([pol(20.2, a) for a in np.linspace(0, 2*math.pi, 97)[:-1]], -9, 5, 'paint', 0); cut(o, hole); P = [bevel(o, .7, 3, 25)]
    P += [lathe([(19.9, 0), (22.4, 0), (22.4, 3.7), (21.8, 4.3), (20.7, 4.3), (19.9, 3.5)], (0, 0, 0), (0, -1, 0), 'frame', .25, 96), lathe([(28.2, 3), (29.2, 3), (29.2, 3.9), (28.2, 3.9)], (0, 0, 0), (0, -1, 0), 'paint', .3, 96)]
    P += [lathe([(.05, 3), (1.25, 3), (1.25, 4), (.9, 4.3), (.05, 4.3)], (25.3*math.cos(a), 0, 25.3*math.sin(a)), (0, -1, 0), 'steel', .12, 20) for a in np.arange(8)*math.pi/4+math.pi/8]
    return P
def spline(q, n=4):
    """soft line through open points"""
    q = [Vector(p) for p in q]; q = [2*q[0]-q[1]]+q+[2*q[-1]-q[-2]]; out = []
    for a, b, c, d in zip(q, q[1:], q[2:], q[3:]): out += [tuple(.5*(2*b+(c-a)*t+(2*a-5*b+4*c-d)*t*t+(3*b-a-3*c+d)*t**3)) for t in np.arange(n)/n]
    return out+[tuple(q[-2])]
def raised(q, mat, y0=-3.1, y1=-6.6, e=.9, w=1.5):
    """forged shape on the gear: slanted edge all round, flat face"""
    q = ccw(q); a = inset(q, e*.25); b = inset(q, w); return bevel(loft('forged', [[(x, y0, z) for x, z in q], [(x, y1+1.5, z) for x, z in q], [(x, y1, z) for x, z in b]], mat), .22, 2, 22)
BOLT = ([(-17.2, -32.2), (-14.9, -22.8), (-12.7, -16.8), (-9.6, -12.1), (-5.3, -9.9), (.5, -8.8), (7.9, -8.3), (14.3, -4.7), (17.6, -.3), (19.1, 4.2), (20.2, 9.1), (20.5, 16.2), (20.1, 24.3), (19.2, 29.9)], [(16.4, 31.1), (15.8, 23.7), (14.8, 18.2), (13.6, 14.7), (11.6, 12.1), (8.3, 9.1), (4.3, 7.4), (-1, 7.4), (-7.8, 7.1), (-13.2, 4.6), (-17, .4), (-19.4, -5.4), (-20.7, -12.2), (-20.9, -19.8), (-20.4, -26.9), (-19.6, -31.3)])
def bolt3d(): return join('bolt_3d', flat([gear(), raised(spline(BOLT[0])+spline(BOLT[1]), 'steel')]))
def hammer3d():
    head = spline([(-17.6, 10.9), (-15, 11), (-11.2, 14.4), (-7.4, 14.6), (-5.2, 14.6), (-1, 15.2)])+[(-.8, 18.4), (1.4, 20.2), (3.6, 19.6), (6.4, 17.4), (8.9, 19.6)]+spline([(6.3, 23.9), (3.6, 27.2), (-.2, 29.5), (-5.3, 30.6), (-10, 29.4), (-13.6, 26.8)])+[(-17.6, 26), (-20.6, 24.2), (-23, 22), (-22.8, 21.1), (-20.4, 16)]
    shaft = [(-9.4, 20), (-6.6, 13), (-2.3, 1.3), (1.7, -14.4), (3.6, -25.4)]+[(4.2, -30.4), (6.3, -30.8), (11.5, -28.6), (15.2, -26.5), (16.2, -24.5), (15.6, -22)]+[(9.4, -8), (3.6, 4), (-.6, 14), (-2.2, 20)]
    P = [gear(), raised(head, 'steel', y1=-7.4, w=.9), raised(shaft, 'frame', y1=-6.1, w=1.3)]
    # grip rings and the pin through the head
    d = Vector((-5.4, 14.6)).normalized()
    P += [bevel(loft('grip', [[(x, y, z) for x, z in ccw([(a[0], a[1]), (b[0], b[1]), (b[0]+d.x*1.1, b[1]+d.y*1.1), (a[0]+d.x*1.1, a[1]+d.y*1.1)])] for y in (-3.3, -6.6)], 'rubber'), .25, 2, 30) for a, b in (((2.0, -15.5), (12.0, -13.3)), ((1.5, -13), (10.9, -10.9)), ((.9, -10.5), (9.8, -8.5)))]
    P += [lathe([(.05, 6.6), (1.5, 6.6), (1.5, 7.9), (1.1, 8.2), (.05, 8.2)], (-3.6, 0, 20), (0, -1, 0), 'frame', .15, 24)]; return join('hammer_3d', flat(P))

S1 = [((-14, -24, 96), (14, 24, 120)), ((-4, -4, 0), (4, 4, 96)), ((-2, -18, 4), (2, -14, 96)), ((-2, 14, 4), (2, 18, 96))]
S2 = [((0, -34.6, 36), (27.8, 34.6, 60))]+[('slab', [(-4.2, 0), (3.8, 0), (3.8, 18), (15.8, 30), (15.8, 37), (4.6, 37), (-4.2, 22)], a, b) for a, b in ((-32, -28), (28, 32))]
S3 = [((-8, -28, 0), (8, -20, 24)), ((-8, 20, 0), (8, 28, 24))]
S4 = [((-12, -18, 88), (12, 18, 104)), ((-4, -24, 0), (4, -18, 112)), ((-4, 18, 0), (4, 24, 112))]
