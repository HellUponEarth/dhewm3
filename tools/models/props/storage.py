# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""File cabinet and shipping crates. The cabinet is modelled facing +x; build.py turns it to face -y."""
from kit import *
X, Z = (1, 0, 0), (0, 0, 1)

def cabinet():
    """22 x 28 x 71, four drawers, front at x = 13.6"""
    P = []; side = lambda x0, x1, z0, z1, r: [(x0, z0), (x1, z0), (x1, z1-r)]+[(x1-r+r*math.cos(a*math.pi/12), z1-r+r*math.sin(a*math.pi/12)) for a in range(1, 6)]+[(x1-r, z1), (x0, z1)]
    def shell(y0, y1, out, mat): return loft('sh', [[(x, y0, z) for x, z in out], [(x, y1, z) for x, z in out]], mat)
    b = shell(-11.1, 11.1, side(-14.4, 11.9, 2.6, 70.5, 4.4), 'paint')
    cut(b, plate('c', rect(-9.9, 4.2, 9.9, 64.6, .5), 9.2, 14, 'dark'))
    for s in (-1, 1): cut(b, *[loft('c', [[(x0, s*11.2, z0), (x1, s*11.2, z0), (x1, s*11.2, z1), (x0, s*11.2, z1)], [(x0+.35, s*10.75, z0+.35), (x1-.35, s*10.75, z0+.35), (x1-.35, s*10.75, z1-.35), (x0+.35, s*10.75, z1-.35)]], 'paint') for x0, x1, z0, z1 in ((-12, 7.4, 7, 32), (-12, 7.4, 36, 61.5))])
    P.append(bevel(b, .28, 3, 25)); P.append(bevel(shell(-10.5, 10.5, side(-13.6, 11.2, 0, 4, .5), 'dark'), .15, 1))
    for y in (-9, 9):
        for x in (-12, 9.6): P.append(bevel(cyl('foot', (x, y, -.4), Z, 1.3, .8, 14, 'rubber'), .12, 1))
    for k in range(4):
        z0 = 4.7+k*15; z1 = z0+14.3; d = plate('dr', rect(-9.6, z0, 9.6, z1, .45), 8, 12.7, 'paint')
        cut(d, plate('c', rect(-8.3, z0+1.2, 8.3, z1-1.2, .7), 12.35, 14, 'paint', -.3)); cut(d, plate('c', rect(-4.6, z0+3.4, 4.6, z0+7.4, .9), 11, 14, 'dark', -.35)); P.append(bevel(d, .2, 3, 30))
        P.append(bevel(loft('hd', [[(x, -4.7, z0+z) for x, z in ((12.2, 6.2), (13.5, 6.0), (13.6, 7.0), (12.3, 7.9))], [(x, 4.7, z0+z) for x, z in ((12.2, 6.2), (13.5, 6.0), (13.6, 7.0), (12.3, 7.9))]], 'steel'), .13, 2))
        t = plate('lab', rect(-3.4, z0+9.2, 3.4, z0+12, .2), 12.3, 12.85, 'steel'); cut(t, plate('c', rect(-2.9, z0+9.65, 2.9, z0+11.6), 12.6, 14, 'steel')); P.append(bevel(t, .07, 1)); P.append(plate('card', rect(-2.8, z0+9.7, 2.8, z0+11.5), 12.5, 12.66, 'lamp'))
        for y in (-8.9, 8.9):
            for z in (z0+.7, z1-.7): P.append(bolt((12.68, y, z), X, .17, .1, kind='sock'))
        if k == 3: P.append(bevel(cyl('lock', (12.3, 6.8, z0+10.6), X, .95, .7, 20), .1, 2)); P.append(plate('slot', rect(6.7, z0+10, 6.9, z0+11.2), 12.9, 13.04, 'rubber'))
        else: P.append(bevel(plate('tab', rect(5.9, z0+10, 7.7, z0+11, .15), 12.3, 12.75, 'accent'), .06, 1))
    for z in (3.6, 66): P.append(bevel(plate('trim', rect(-10.4, z-.35, 10.4, z+.35, .2), 11.4, 12.2, 'steel'), .12, 1))
    for y in (-8, 8):
        for z in (12, 24, 48, 60): P.append(bolt((-14.4, y, z), (-1, 0, 0), .3, .2))
    return join('filecabinet1', P)

def octagon(w, c, z): return [(w, -w+c, z), (w, w-c, z), (w-c, w, z), (-w+c, w, z), (-w, w-c, z), (-w, -w+c, z), (-w+c, -w, z), (w-c, -w, z)]

def container(z0, z1, low):
    """box part of a crate from z0 to z1, and the details of one side turned four times"""
    P = []; h = z1-z0; W = 31.2; b = loft('bx', [octagon(W-2.2, 8.4, z0), octagon(W, 8.6, z0+2.4), octagon(W, 8.6, z1-5.4), octagon(W-5.2, 8.4, z1)], 'paint'); C, D = [], []
    turn = lambda objs, k: moved(objs, Matrix.Rotation(k*math.pi/2, 4, 'Z'))
    mid = z0+h*.36
    for k in range(4):
        C += turn([plate('c', rect(-19.6, mid+1.4, 19.6, z1-8, 2), W-.75, W+3, 'paint', -.4), plate('c', rect(-19.6, z0+5, 19.6, mid-1.4, 1.6), W-.75, W+3, 'paint', -.4), plate('c', rect(-23.5, mid-.22, 23.5, mid+.22), W-.4, W+3, 'dark')], k)
        # one side: latch, hinges, stamped ribs, vents, edge protectors
        s = [bevel(plate('la', rect(-6, z0+3.4, 6, z0+7.2, .8), W-.6, W+.75, 'dark', .3), .2, 2), bevel(plate('lh', rect(-3.6, z0+4.3, 3.6, z0+5.7, .4), W+.5, W+1.08, 'steel', .15), .15, 2), bevel(plate('la', rect(-4.6, mid-2.4, 4.6, mid+2.4, .7), W-.6, W+.7, 'dark', .25), .2, 2), bevel(cyl('pin', (W+.35, -3.4, mid), (0, 1, 0), .62, 6.8, 14), .12, 1)]
        for y in (-14.6, 14.6): s += [bevel(plate('hg', rect(y-2.6, mid-1.5, y+2.6, mid+1.5, .4), W-.5, W+.45, 'steel', .15), .13, 1)]+[bolt((W+.42, y+q, mid), X, .36, .25) for q in (-1.6, 1.6)]
        for i in range(6): s.append(bevel(plate('v', rect(8.6+i*1.7, z0+7.8, 9.5+i*1.7, mid-3.6, .3), W-1.1, W-.38, 'dark'), .1, 1))
        s.append(bevel(plate('sg', rect(-18, z0+7.6, -11, z0+10.6, .4), W-1.1, W-.45, 'accent'), .08, 1))
        for y in (-21.2, 21.2):
            for z in (z0+4.2, mid-3, mid+3, z1-7.4): s.append(bolt((W-.03, y, z), X, .42, .3))
        s.append(bevel(plate('lip', rect(-20, z1-6.8, 20, z1-5.9, .3), W-.4, W+.35, 'steel', .1), .12, 1)); D += turn(s, k)
        # corner post: armoured edge with a lifting slot
        q = []
        for a, c in ((z0+3, mid-1.4), (mid+1.4, z1-6.6)):
            p = plate('cp', rect(-4.6, a, 4.6, c, .9), 0, 1.25, 'dark', .35); cut(p, plate('c', rect(-1.5, a+2.6, 1.5, c-2.6, .7), .7, 3, 'steel', -.2)); q.append(bevel(p, .22, 2)); q += [bolt((1.23, y, z), X, .45, .3) for y in (-3.1, 3.1) for z in (a+1.5, c-1.5)]
        r = (W+W-8.6)/math.sqrt(2); moved(q, Matrix.Rotation(k*math.pi/2+math.pi/4, 4, 'Z') @ Matrix.Translation((r-.35, 0, 0))); D += q
    C.append(loft('c', [octagon(W-8.2, 7.4, z1-.7), octagon(W-7.6, 7.4, z1+2)], 'dark')); cut(b, *C); P.append(bevel(b, .24, 2, 30)); P += D
    lid = loft('lid', [octagon(W-9.4, 7, z1-1), octagon(W-9.8, 7, z1-.12)], 'dark'); cut(lid, *[loft('c', [[(x-4, y-1.1, z), (x+4, y-1.1, z), (x+4, y+1.1, z), (x-4, y+1.1, z)] for z in (z1-.65, z1+1)], 'steel') for x in (0,) for y in (-15, 15)], *[loft('c', [[(x-.5, -10, z), (x+.5, -10, z), (x+.5, 10, z), (x-.5, 10, z)] for z in (z1-.5, z1+1)], 'dark') for x in (-14, -9, -4, 1, 6, 11)]); P.append(bevel(lid, .15, 1, 30))
    return P

def crate(low=True):
    """low: the tall one stands on a base with openings for a fork lift"""
    if not low: o = join('shipping_crates2', container(.1, 63.6, False)); return o
    P = container(21.4, 84.6, True); W = 29.4; T = lambda objs, k: moved(objs, Matrix.Rotation(k*math.pi/2, 4, 'Z'))
    b = loft('ba', [octagon(W-2.2, 9, -.1), octagon(W, 9.2, 2), octagon(W, 9.2, 10), octagon(W-1.6, 8.6, 11.2)], 'paint'); C = []
    for k in range(4): C += T([plate('c', rect(-17, 2.6, 17, 8.6, 1), W-.6, W+2, 'paint', -.3)]+[plate('c', rect(-13.4+i*2.2, 3.6+j*1.6, -12.2+i*2.2, 4.4+j*1.6, .2), W-1.5, W+2, 'dark') for i in range(4) for j in range(3)], k)
    cut(b, *C); P.append(bevel(b, .22, 2, 30)); P.append(bevel(loft('neck', [octagon(24.6, 7, 10.8), octagon(24.6, 7, 21.8)], 'dark'), .3, 2))
    for k in range(4):
        s = [bevel(plate('la', rect(-3, 3.2, 3, 8, .6), W-1, W+.55, 'dark', .25), .18, 2), bevel(plate('lb', rect(-1.8, 4.2, 1.8, 6, .3), W+.3, W+.9, 'steel', .1), .1, 1)]
        for y in (-19.6, 19.6): s += [bevel(plate('po', rect(y-3, 10.4, y+3, 22.2, .8), 23, 28.4, 'frame', .3), .25, 2), bevel(plate('pi', rect(y-1.6, 12.4, y+1.6, 20.2, .5), 28, 28.9, 'steel', .15), .15, 1)]+[bolt((28.35, y+q, z), X, .42, .3) for q in (-2.2, 2.2) for z in (11.8, 20.8)]
        fr = plate('ch', rect(-16.4, 12, 16.4, 20.6, .8), 23.6, 26.4, 'frame', .2); cut(fr, plate('c', rect(-15.4, 13, 15.4, 19.6, .6), 24.9, 28, 'dark', -.2)); s.append(bevel(fr, .18, 2)); s += [bevel(plate('sl', rect(-14.6, 13.9+i*1.8, 14.6, 14.7+i*1.8, .2), 24.7, 25.5, 'steel'), .1, 1) for i in range(3)]
        for y in (-22, 22): s.append(bolt((W-.03, y*.86, 6), X, .5, .35))
        P += T(s, k)
        P += moved([bevel(plate('cn', rect(-4.4, 1.4, 4.4, 9.8, .8), 0, 1.1, 'dark', .3), .2, 2)]+[bolt((1.08, y, 5.6), X, .5, .35) for y in (-2.8, 2.8)], Matrix.Rotation(k*math.pi/2+math.pi/4, 4, 'Z') @ Matrix.Translation(((2*W-9.2)/math.sqrt(2)-.35, 0, 0)))
    return join('shipping_crates', P)
