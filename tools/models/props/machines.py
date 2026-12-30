# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Computer rack. Modelled facing +x; build.py turns it to face -y."""
from kit import *
X, Z = (1, 0, 0), (0, 0, 1)

def rack():
    """38 x 27 x 94.4; the three gui screens of the original sit at y -8.6 to -3.7 (and -0.9), z 24.3 to 42.4"""
    P = []; F = 17.6
    body = plate('body', rect(-13.1, 2.4, 13.1, 92.6, .5), -18.6, F, 'paint'); cut(body, plate('c', rect(-11.3, 5.0, 11.3, 90.2, .6), 4, 20, 'dark'))
    for s in (-1, 1):   # side panels: large plate, louvres, a hinge line
        def side(poly, d0, d1, mat, tp=0.0): q = inset(poly, tp) if tp else poly; return loft('s', [[(x, s*d0, z) for x, z in poly], [(x, s*d1, z) for x, z in q]], mat)
        cut(body, side(rect(-15.6, 6, 13.6, 88.6, 1.2), 12.75, 14, 'paint'))
        a = side(rect(-15, 48, 13, 88, 1.6), 12.5, 13.35, 'frame', .25); cut(a, side(rect(-12.4, 52, 10.4, 84, 1.0), 13.05, 14, 'frame'))
        P.append(bevel(a, .16, 2)); b = side(rect(-15, 6.6, 13, 47, 1.6), 12.5, 13.35, 'paint', .25)
        for k in range(9): cut(b, side(rect(-11, 11+k*2.6, 9, 12.3+k*2.6, .5), 12.9, 14, 'dark'))
        P.append(bevel(b, .16, 2))
        for x in (-13.6, 11.6):
            for z in (8.2, 45.4, 49.6, 86.4): P.append(bolt((x, s*13.35, z), (0, s, 0), .42, .3))
        for z in (58, 78): P.append(bevel(side(rect(-9.5, z-1.0, -4, z+1.0, .4), 13, 13.45, 'steel'), .12, 2))
    P.append(bevel(body, .3, 3, 30))
    P.append(bevel(loft('base', [[(x, y, 0) for x, y in rect(-18.2, -12.6, 17.8, 12.6, 1)], [(x, y, 2.8) for x, y in rect(-18.2, -12.6, 17.8, 12.6, 1)]], 'dark'), .2, 2))
    t = loft('cap', [[(x, y, z) for x, y in rect(-19+i, -13.5+i, 19-i, 13.5-i, 1.2)] for z, i in ((91.6, 0), (93.3, 0), (94.4, 1.1))], 'dark'); P.append(bevel(t, .2, 2))
    for y in (-12.2, 12.2):   # front posts
        q = plate('post', rect(y-1.25, 3.2, y+1.25, 91.4, .35), 15.5, 18.7, 'frame')
        for z in (13, 47.5, 68): cut(q, plate('c', rect(y-.45, z, y+.45, z+9, .3), 18.35, 20, 'dark'))
        P.append(bevel(q, .2, 2)); P += [bolt((18.7, y, z), X, .45, .32) for z in (5.4, 26, 44.6, 62, 88.6)]
    def unit(z0, z1, mat, x=17.7, y=10.7): return plate('unit', rect(-y, z0+.12, y, z1-.12, .3), 6, x, mat)
    # bottom: perforated intake
    u = unit(5.2, 22.6, 'paint', 18.1); cut(u, plate('c', rect(-8.8, 7, 8.8, 20.6, .8), 17.3, 19, 'dark', -.4)); cut(u, *[plate('h', [(-7.2+j*1.6+.42*math.cos(a*math.pi/3), 8.6+i*1.5+(j%2)*.75+.42*math.sin(a*math.pi/3)) for a in range(6)], 16.6, 18, 'rubber') for i in range(7) for j in range(10)]); P.append(bevel(u, .12, 1, 40))
    # three modules with a screen on the left and keys on the right
    for z0, z1, y1, s0, s1 in ((23.0, 30.3, -.9, 24.3, 28.8), (31.2, 37.4, -3.7, 32.9, 35.8), (37.9, 44.0, -3.7, 39.5, 42.4)):
        lo = -8.6 if y1 < -1 else -8.2; u = unit(z0, z1, 'dark', 18.2); cut(u, plate('c', rect(lo-.05, s0-.05, y1+.05, s1+.05), 17.9, 19, 'rubber')); P.append(bevel(u, .14, 2))
        fr = plate('bezel', rect(lo-.55, s0-.55, y1+.55, s1+.55, .3), 17.9, 18.62, 'steel'); cut(fr, plate('c', rect(lo-.02, s0-.02, y1+.02, s1+.02), 17, 19, 'rubber')); P.append(bevel(fr, .1, 2)); P.append(plate('glass', rect(lo-.1, s0-.1, y1+.1, s1+.1), 17.8, 18.25, 'rubber'))
        for k in range(3): P.append(bevel(plate('key', rect(1.6+k*1.5, s0+.2, 2.7+k*1.5, s0+1.3, .12), 18, 18.5, 'steel' if k else 'accent'), .08, 2))
        for k in range(4): P.append(plate('slit', rect(1.6, s0+1.9+k*.62, 6.0, s0+2.2+k*.62), 18.0, 18.24, 'rubber'))
        P.append(bevel(loft('hd', [[(18.1, 7.4, z0+1.2), (19.0, 7.4, z0+1.2), (19.0, 8.3, z0+1.2), (18.1, 8.3, z0+1.2)], [(18.1, 7.4, z1-1.2), (19.0, 7.4, z1-1.2), (19.0, 8.3, z1-1.2), (18.1, 8.3, z1-1.2)]], 'steel'), .15, 2)); P += [bolt((18.2, y, z), X, .22, .14, kind='sock') for y in (-10, 10) for z in (z0+.9, z1-.9)]
    # thin servers
    for k in range(6):
        z0 = 44.6+k*2.35; u = unit(z0, z0+2.35, 'frame', 17.8+.25*(k % 2)); cut(u, plate('c', rect(-6.5, z0+.65, 3.5, z0+1.55, .2), 17.3, 19, 'dark')); P.append(bevel(u, .1, 1)); f = 17.8+.25*(k % 2)
        P += [plate('led', rect(5+i*.9, z0+.95, 5.45+i*.9, z0+1.35), f-.1, f+.06, 'lamp' if (i*7+k*3) % 4 else 'accent') for i in range(4)]
        for y in (-9.4, 9.4): P.append(bevel(plate('ear', rect(y-.6, z0+.4, y+.6, z0+1.95, .2), f-.1, f+.55, 'steel'), .1, 2))
    # eight drives behind levers, cable duct between them
    for k in range(4):
        z0 = 59.4+k*5.6
        for s in (-1, 1):
            c = s*6.2; d = plate('drive', rect(c-4.3, z0+.12, c+4.3, z0+5.3, .5), 6, 17.9, 'frame', .2); cut(d, plate('c', rect(c-3.3, z0+.95, c+1.2, z0+2.9, .25), 17.5, 19, 'dark')); P.append(bevel(d, .16, 2))
            P.append(bevel(loft('lever', [[(x, c+2.0, z) for x, z in ((17.7, z0+.9), (18.5, z0+.9), (18.9, z0+4.2), (17.7, z0+4.5))], [(x, c+3.5, z) for x, z in ((17.7, z0+.9), (18.5, z0+.9), (18.9, z0+4.2), (17.7, z0+4.5))]], 'steel'), .14, 2))
            P.append(bevel(plate('label', rect(c-3.2, z0+3.5, c+.4, z0+4.6, .15), 17.6, 18.0, 'paint'), .06, 1)); P.append(plate('led', rect(c+.8, z0+3.8, c+1.25, z0+4.25), 17.6, 18.02, 'lamp'))
    P.append(hose('cable', [(15.5, -.6, 58), (16.8, -.3, 64), (16.2, .4, 71), (16.9, -.2, 77), (15.5, .2, 83)], .45)); P.append(hose('cable', [(15, .7, 58), (16.2, .8, 66), (16.8, -.5, 73), (15.8, .7, 83)], .32, 'accent'))
    u = unit(82.4, 90, 'paint', 18.1)
    for k in range(5): cut(u, plate('c', rect(-8.5, 83.7+k*1.1, 1.5, 84.2+k*1.1, .15), 17.4, 19, 'dark'))
    P.append(bevel(u, .14, 2)); P.append(bevel(plate('name', rect(3.3, 84.3, 9, 87.9, .3), 18, 18.45, 'dark'), .1, 2))
    for y in (-5, 0, 5): P.append(hose('trunk', [(-15, y, 93.6), (-16, y, 94), (-18.4, y, 91), (-18.3, y, 80), (-18.1, y, 70)], .55))
    return join('comrack2', P)
