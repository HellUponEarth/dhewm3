# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mars City's large sliding double door and its frame. Modelled facing +x (y across, z up); build.py turns them to face -y and mirrors the back."""
from kit import *
X, Z = (1, 0, 0), (0, 0, 1); H = 119.4

def band(P, y0, y1, z0, z1, slot, side):
    """grey structural band across the leaf with a dark grille; side: +1 grille near y1, -1 near y0"""
    b = plate('band', rect(y0, z0, y1, z1), 5, 10, 'frame'); a = (y1-3-slot, y1-3) if side > 0 else (y0+3, y0+3+slot); zc = (z0+z1)/2; cut(b, plate('c', rect(a[0], zc-3.1, a[1], zc+3.1, .7), 8.4, 11, 'dark', taper=-.3))
    for k in (0, 1): c = (a[0]-6-k*7) if side > 0 else (a[1]+6+k*7); cut(b, plate('c', rect(c-.45, zc-2.4, c+.45, zc+2.4, .2), 9.3, 11, 'dark'))
    P.append(bevel(b, .2, 2, 38)); P += [bevel(plate('lv', rect(a[0]+.5, zc-2.6+k*1.3, a[1]-.5, zc-2.0+k*1.3, .1), 8.2, 9.35, 'steel', .1), .08, 1) for k in range(5)]
    P += [bolt((9.98, y, z), X, .45, .28) for y in (y0+1.4, y1-1.4) for z in (z0+1.5, z1-1.5)]

def planks(P, y0, y1, seams, holes=()):
    """blue armour planks between the bands, one block per plank so that every seam keeps its bevel"""
    e = [y0, *seams, y1]
    for a, b in zip(e, e[1:]):
        o = plate('plank', rect(a+.14, 16.9, b-.14, 102.3), 5, 9.85, 'paint'); hit = [h for h in holes if h[0] < b and h[2] > a]
        if hit: cut(o, *[plate('c', rect(*h, .9), 8.6, 11, 'dark') for h in hit])
        P.append(bevel(o, .24, 2, 38))
        for z in (19.5, 40, 60, 80, 99.6):
            for y in (a+1.3, b-1.3):
                if not any(h[0]-1 < y < h[2]+1 and h[1]-1 < z < h[3]+1 for h in hit): P.append(bolt((9.83, y, z), X, .36, .2, 'paint', 'sock'))
    P.append(plate('gap', rect(y0, 16, y1, 103.2), 5, 8.9, 'dark'))

def left():
    """leaf with the screen: y -56.3 to -10.6 full depth, then a tongue to 1.8"""
    P = []; SCR, LCK, TAG = (-29.6, 58.7, -11.9, 75.3), (-21.6, 43.9, -13.1, 51.2), (-22.6, 19.6, -12.2, 41.8)
    planks(P, -56.3, -11.4, (-46.4, -35.6, -30.6), (SCR, LCK, TAG)); band(P, -56.3, -11.4, 0, 16.4, 29, -1); band(P, -56.3, -11.4, 102.9, H, 29, -1)
    for y, z0, z1 in ((-51.5, 84, 95), (-51.5, 22, 32)): P.append(bevel(plate('slit', rect(y-.5, z0, y+.5, z1, .3), 9.6, 10.0, 'dark'), .08, 1))
    P.append(bevel(plate('tri', [(-29.8, 99.5), (-29.8, 89.8), (-20.6, 98.3), (-20.6, 99.5)], 9.6, 10.05, 'frame', .15), .14, 2)); P.append(bevel(plate('tri2', [(-28.8, 98.5), (-28.8, 92), (-21.9, 98.5)], 9.9, 10.15, 'dark', .1), .06, 1))
    for q, inner in ((SCR, (-27.55, 60.75, -13.75, 73.35)), (LCK, (-19.65, 45.95, -15.05, 49.35))):   # housings round the panels that the game draws
        f = plate('house', rect(q[0]+.25, q[1]+.25, q[2]-.25, q[3]-.25, .8), 8.5, 10.65, 'frame', .35); cut(f, plate('c', rect(*inner, .1), 9.9, 12, 'dark')); P.append(bevel(f, .16, 2))
        P += [bolt((10.6, y, z), X, .26, .14, kind='sock') for y in (q[0]+1.05, q[2]-1.05) for z in (q[1]+1.05, q[3]-1.05)]
    P += [bevel(plate('tab', rect(y-1.1, 75.9, y+1.1, 77.1, .2), 9.7, 10.2, 'steel', .1), .08, 1) for y in (-27.4, -14)]+[bevel(plate('tab', rect(y-.9, 51.8, y+.9, 52.7, .2), 9.7, 10.15, 'steel', .1), .07, 1) for y in (-20, -14.6)]
    f = plate('box', rect(-22.3, 19.9, -12.5, 41.5, .7), 8.5, 10.3, 'frame', .25); cut(f, plate('c', rect(-20.9, 25.2, -13.9, 36.2, .3), 9.9, 11, 'dark'), *[plate('c', rect(-20.3, z, -14.5, z+2.3, .3), 9.8, 11, 'dark') for z in (21.4, 37.7)]); P.append(bevel(f, .15, 2))
    P.append(bevel(plate('sign', rect(-20.6, 25.5, -14.2, 35.9, .2), 9.8, 10.1, 'lamp'), .05, 1)); P.append(bevel(plate('head', rect(-20.3, 33.3, -14.5, 35.6, .1), 10.0, 10.16, 'accent'), .03, 1)); P.append(cyl('ring', (10.05, -17.4, 30.3), X, 2.2, .12, 32, 'accent')); P.append(cyl('ring2', (10.1, -17.4, 30.3), X, 1.7, .12, 32, 'lamp')); P.append(plate('bar', [(-19.0, 31.4), (-18.5, 31.9), (-15.8, 29.2), (-16.3, 28.7)], 10.08, 10.25, 'accent'))
    P += [bevel(plate('arrow', [(-18.8, z+.8), (-17, z+.8), (-17, z+.3), (-15.8, z+1.15), (-17, z+2), (-17, z+1.5), (-18.8, z+1.5)], 9.7, 10.05, 'steel'), .04, 1) for z in (21.4, 37.7)]
    # slanted closing edge and the tongue, in separate castings
    for z0, z1 in ((0, 16.4), (16.8, 60), (60.4, 102.5), (102.9, H)):
        s = loft('slant', [[(4, -11.3, z), (10, -11.3, z), (10, -10.6, z), (6, -7.0, z), (4, -7.0, z)] for z in (z0, z1)], 'frame'); m = (z0+z1)/2; h = (z1-z0)*.34
        cut(s, loft('c', [[(8.2+1.2, -9.4+1.2, z), (8.2-1.2+.5, -9.4-1.2+.5+3, z), (12, -4, z), (12, -8.2, z)] for z in (m-h, m+h)], 'dark')); P.append(bevel(s, .16, 2, 30))
    for z0, z1, d in ((0, 15.9, 0), (16.3, 24, 0), (24.4, 56, .7), (56.4, 64, 0), (64.4, 98, .7), (98.4, 104, 0), (104.4, H, 0)):
        t = plate('tongue', rect(-7.4, z0, 1.75, z1), 2, 6, 'frame')
        if d: cut(t, plate('c', rect(-5.6, z0+2, -.2, z1-2, .6), 5.2, 7, 'dark', taper=-.2)); P.append(bevel(plate('rail', rect(-4.3, z0+3.4, -1.5, z1-3.4, .4), 5.0, 5.75, 'steel', .15), .12, 2))
        else: cut(t, plate('c', rect(-5, (z0+z1)/2-1.2, -.8, (z0+z1)/2+1.2, .3), 5.4, 7, 'dark')); P += [bolt((5.97, y, z), X, .34, .2, kind='sock') for y in (-6.3, .6) for z in (z0+1.3, z1-1.3)]
        P.append(bevel(t, .18, 2, 38))
    P.append(plate('core', rect(-7.6, .2, 1.3, H-.2), 0, 5, 'dark')); edges(P, -56.3, -1); e = bevel(plate('nose', rect(1.1, 0, 1.8, H), 0, 4.6, 'rubber'), .15, 2, 30); P.append(e)
    o = join('mcitydoor2l', P); drop_faces(o, lambda c, m: c.x < .01 and m.x < -.9); return o

def edges(P, y, s):
    """outer end of a leaf, s = the way it faces"""
    P.append(plate('back', rect(min(y, y-s*8), .3, max(y, y-s*8), H-.3), 0, 9, 'dark')); a = lambda d0, d1: (min(y-s*d0, y-s*d1), max(y-s*d0, y-s*d1))
    for z0, z1 in ((0, 16.4), (16.8, 58), (58.4, 102.5), (102.9, H)):
        q = a(0, 3); b = plate('end', rect(q[0], z0, q[1], z1), 0, 6.6, 'frame'); cut(b, plate('c', rect(*(a(-.5, .6)[0], (z0+z1)/2-(z1-z0)*.3, a(-.5, .6)[1], (z0+z1)/2+(z1-z0)*.3)), -1, 4.4, 'dark')); P.append(bevel(b, .18, 2, 38))
    P.append(plate('fill', rect(*(a(0, 6)[0], 0, a(0, 6)[1], H)), 6.6, 8.6, 'frame'))

def right():
    """plain leaf: y -0.4 to 56.3, with a pocket for the other leaf's tongue"""
    P = []; planks(P, 13.6, 56.3, (24.4, 34.6, 45.4)); band(P, 13.6, 56.3, 0, 16.4, 29, 1); band(P, 13.6, 56.3, 102.9, H, 29, 1)
    for y, z0, z1 in ((50.9, 84, 95), (50.9, 22, 32)): P.append(bevel(plate('slit', rect(y-.5, z0, y+.5, z1, .3), 9.6, 10.0, 'dark'), .08, 1))
    P.append(bevel(plate('hatch', rect(17.4, 76, 22.2, 84, .7), 9.7, 10.15, 'paint', .12), .12, 2)); P.append(bevel(plate('pull', rect(18.6, 78, 21, 79.4, .3), 10, 10.35, 'steel', .1), .08, 1))
    for z0, z1 in ((0, 16.4), (16.8, 102.5), (102.9, H)):   # upright post at the closing edge
        b = loft('post', [[(7, -2.6, z), (10, -.4, z), (10, 13.2, z), (5, 13.2, z), (5, 2.7, z), (7, 2.7, z)] for z in (z0, z1)], 'frame'); m = (z0+z1)/2; h = (z1-z0)/2
        if h > 20: cut(b, plate('c', rect(4.6, m-h+3, 9.4, m+h-3, .8), 9.1, 11, 'dark', taper=-.25)); P.append(bevel(plate('strip', rect(5.5, m-h+4.4, 8.5, m+h-4.4, .5), 8.9, 9.85, 'frame', .2), .16, 2)); P += [bolt((9.83, 7, m+k*(h-8)), X, .6, .3) for k in (-1, -.33, .33, 1)]
        else: cut(b, plate('c', rect(9.4, m-1.4, 11, m+1.4, .3), 9.3, 11, 'dark')); P += [bolt((9.98, y, m+k*(h-1.6)), X, .45, .28) for y in (1.4, 11.7) for k in (-1, 1)]
        P.append(bevel(b, .2, 2, 38))
    P.append(plate('pocket', rect(2.65, .2, 9, H-.2), 0, 7.5, 'dark')); P += [bevel(plate('seal', rect(2.4, z0, 3.2, z1), 0, 5.6, 'rubber'), .1, 1) for z0, z1 in ((.4, 58), (58.6, H-.4))]
    edges(P, 56.3, 1); o = join('mcitydoor2r', P); drop_faces(o, lambda c, m: c.x < .01 and m.x < -.9); return o

def frame():
    """128 x 128 portal, 36 deep: posts from 56 to 64, a pocket for the leaves and the lit header"""
    P = []
    for s in (-1, 1):
        w = lambda a, z0, b, z1, c=0: rect(min(s*a, s*b), z0, max(s*a, s*b), z1, c); ring = lambda q, z: [(x, s*y, z) for x, y in (q if s > 0 else q[::-1])]
        for k, (z0, z1) in enumerate(((0, 24), (24.35, 47), (47.35, 84), (84.35, 118.8))):
            b = loft('post', [ring([(10.1, 56), (18, 56), (16, 63.9), (10.1, 63.9)], z) for z in (z0, z1)], 'paint')
            if k == 0: cut(b, plate('c', w(57.8, 4, 61.6, 20, 1.2), 16.4, 20, 'dark'))
            if k == 2: cut(b, *[plate('c', w(57.6, z, 61.8, z+1.1, .3), 16.7, 20, 'dark') for z in (54, 62, 70, 78)])
            if k == 1: cut(b, loft('c', [[(x, s*y, z) for x, y in ((12.9, 55), (15.5, 55), (15.5, 56.5), (12.9, 56.5))] for z in (31.5, 40.2)], 'dark'))
            else: cut(b, loft('c', [[(x, s*y, z) for x, y in ((12, 55), (16.2, 55), (16.2, 56.55), (12, 56.55))] for z in ((z0+z1)/2-(z1-z0)*.3, (z0+z1)/2+(z1-z0)*.3)], 'dark'))
            P.append(bevel(b, .2, 2, 34))
        P.append(bevel(plate('grip', w(58.3, 5, 61.1, 19, .9), 15.8, 16.95, 'steel', .2), .14, 2))
        for z in (28, 50.5, 87.5, 115.4): P += [bolt((17.55, s*57.3, z), X, .5, .32), bolt((13.8, s*56.05, z), (0, -s, 0), .45, .28)]
        P.append(bevel(plate('mark', [(s*58, 29), (s*61.4, 29), (s*59.7, 32)][::s], 16.6, 17.3, 'accent'), .06, 1)); P.append(bevel(loft('strip', [ring([(16.6, 60.4), (17.35, 60.2), (16.7, 62.8), (15.9, 62.8)], z) for z in (88, 112)], 'steel'), .1, 1))
        # pocket wall with junction panel, pipes and stencil plates
        for z0, z1 in ((0, 40), (40.35, 76), (76.35, 118.8)): P.append(bevel(loft('wall', [ring([(-1, 63.25), (9.2, 63.25), (9.2, 64), (-1, 64)], z) for z in (z0, z1)], 'paint'), .12, 2, 34))
        P.append(bevel(loft('jam', [ring([(8.9, 56.3), (10.4, 56.3), (10.4, 63.9), (7.9, 63.9), (7.9, 63.2)], z) for z in (.2, 118.7)], 'frame'), .15, 1, 30))
    for z0, a in ((118.85, 56),):   # header
        P.append(loft('core', [[(0, y, z) for y in (-63.8, 63.8)]+[(17, y, z) for y in (56, -56)] for z in (119.4, 127.9)], 'dark'))
        for y0, y1 in ((-55.95, -40.2), (-39.85, -28.2), (28.2, 39.85), (40.2, 55.95)):
            b = plate('hd', rect(y0, 119, y1, 128), 12, 18, 'frame' if abs(y0+y1) < 80 else 'paint'); m = (y0+y1)/2; cut(b, plate('c', rect(m-3.6, 121.6, m+3.6, 125.4, .5), 17.2, 19, 'dark')); P.append(bevel(b, .2, 2, 38)); P.append(bevel(plate('in', rect(m-2.8, 122.4, m+2.8, 124.6, .4), 17, 17.85, 'steel', .12), .1, 1)); P += [bolt((17.98, y, z), X, .4, .25) for y in (y0+1.2, y1-1.2) for z in (120.4, 126.6)]
        h = plate('sign', rect(-27.85, 119, 27.85, 128, .3), 12, 18.95, 'frame', .3); cut(h, plate('c', rect(-24.75, 121.55, 24.15, 126.95, .1), 18, 20, 'dark')); P.append(bevel(h, .18, 2)); P += [bolt((18.85, y, z), X, .3, .18, kind='sock') for y in (-26.3, 26.3) for z in (120.6, 126.4)]
        for s in (-1, 1): P.append(bevel(loft('corner', [[(x, s*y, z) for x, y in ((0, 56.05), (18, 56.05), (16, 64), (0, 64))][::s] for z in (119, 128)], 'paint'), .2, 2, 34))
        for y0, y1 in ((-55.9, -19), (-18.6, 18.6), (19, 55.9)):   # underside
            b = loft('soffit', [[(10.2, y, z) for y in (y0, y1)]+[(17.9, y, z) for y in (y1, y0)] for z in (119, 119.8)], 'frame'); cut(b, loft('c', [[(12.6, y, z) for y in (y0+4, y1-4)]+[(15.4, y, z) for y in (y1-4, y0+4)] for z in (118, 119.35)], 'dark')); P.append(bevel(b, .15, 1, 34))
            P.append(bevel(loft('track', [[(0, y, z) for y in (y0, y1)]+[(9.9, y, z) for y in (y1, y0)] for z in (119, 119.6)], 'dark'), .1, 1, 34))
        P.append(bevel(loft('guide', [[(.6, y, z) for y in (-56, 56)]+[(2.2, y, z) for y in (56, -56)] for z in (118.95, 119.5)], 'steel'), .1, 1))
    o = join('mcdoor2frame', P); drop_faces(o, lambda c, m: c.x < .01 and m.x < -.9); return o
