# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Desk computer and hanging tube light. They face the original's own way."""
from kit import *
X, Z = (1, 0, 0), (0, 0, 1)

def computer():
    """27.6 x 16.8 x 24.4, screen toward -y"""
    P = []; prof = lambda b: [(-7.5, 1.85), (-7.05, .65), (-6.1, .05), (b-1.4, .05), (b-.4, .65), (b, 1.85), (b-.4, 3.05), (b-1.4, 3.7), (-6.1, 3.7), (-7.05, 3.05)]
    for x0, x1, b, m in ((-11.2, -8.9, 2.9, 'frame'), (-8.75, -4.75, 2.9, 'paint'), (-4.6, -3.4, 8.4, 'frame'), (-3.25, 8.75, 8.4, 'paint'), (8.9, 11.2, 8.4, 'frame')):
        o = plate('case', prof(b), x0, x1, m)
        if x1 == 8.75: cut(o, *[loft('c', [[(cx+r*math.cos(a*math.pi/16), cy+r*math.sin(a*math.pi/16), z) for a in range(32)] for z in (3.45, 5)], 'dark') for cx, cy, r in ((1.3, 2.2, 1.35), (4.4, 1.6, 1.35), (2.9, 4.8, 1.35))], loft('c', [[(x, 8, z) for x, z in rect(-2, 1.2, 7.4, 2.7, .2)], [(x, 9, z) for x, z in rect(-2, 1.2, 7.4, 2.7, .2)]], 'dark'))
        P.append(bevel(o, .16, 3, 24))
    P.append(plate('core', [(y*.96+(.2 if y < 0 else -.1), z*.92+.15) for y, z in prof(8.4)], -4.5, 11, 'dark')); P.append(plate('core', [(y*.95, z*.92+.15) for y, z in prof(2.9)], -11, -4.5, 'dark'))
    for cx, cy in ((1.3, 2.2), (4.4, 1.6), (2.9, 4.8)): P.append(bevel(cyl('key', (cx, cy, 3.4), Z, 1.18, .42, 32, 'frame', 1.1), .08, 2))
    P += [bevel(loft('port', [[(x+a, 8.0, z) for a, z in rect(-.55, 1.45, .55, 2.45, .1)], [(x+a, 8.42, z) for a, z in rect(-.55, 1.45, .55, 2.45, .1)]], 'steel'), .04, 1) for x in (-1, .7, 2.4, 6.2)]
    P.append(loft('led', [[(x, y, z) for x, y in rect(7.0, -4.3, 7.5, -3.3, .15)] for z in (3.6, 3.78)], 'lamp')); P.append(bevel(loft('slot', [[(x, -7.6, z) for x, z in rect(-2.6, 1.55, 5.2, 2.05, .1)], [(x, -7.3, z) for x, z in rect(-2.6, 1.55, 5.2, 2.05, .1)]], 'dark'), .04, 1))
    P += [bevel(cyl('foot', (x, y, 0), Z, .7, .3, 20, 'rubber'), .05, 1) for x, y in ((-9.8, -5), (-9.8, 1), (9.8, -5), (9.8, 6))]
    # the display, built flat: x across, y up the glass, z out of it; the game's screen lies at z = 0
    S = Vector((0, 3, 18.6)).normalized(); N = Vector((0, -18.6, 3)).normalized(); M = Matrix.Identity(4); o = Vector((0, -8.4, 5.5))
    for r in range(3): M[r][0], M[r][1], M[r][2], M[r][3] = X[r], S[r], N[r], o[r]
    sq = lambda a, b0, b1, z, c=.4: [(x, y, z) for x, y in rect(-a, b0, a, b1, c)]; D = []
    b = loft('bezel', [sq(13.65, -.65, 19.4, -1.05), sq(13.8, -.8, 19.55, -.85), sq(13.8, -.8, 19.55, -.05), sq(13.6, -.6, 19.35, .12)], 'dark'); cut(b, loft('c', [sq(13.12, -.02, 18.87, -.12, .05), sq(13.12, -.02, 18.87, 1, .05)], 'dark')); D.append(bevel(b, .07, 2, 30))
    b = loft('shell', [sq(10.4, 2.4, 16.3, -2.35, 1.2), sq(10.9, 1.9, 16.8, -2.1, 1.0), sq(13.4, -.4, 19.15, -1.0, .5)], 'paint'); cut(b, *[loft('c', [[(x, y, z) for x, y in rect(-5.2, v, 5.2, v+.55, .2)] for z in (-3, -1.4)], 'dark') for v in (.9, 17.2)], *[loft('c', [[(x, y, z) for x, y in rect(min(s*11.6, s*12.9), 3+k*.95, max(s*11.6, s*12.9), 3.35+k*.95)] for z in (-3, -1.15)], 'dark') for s in (-1, 1) for k in range(14)]); D.append(bevel(b, .12, 2, 24))
    b = loft('plate', [sq(9.4, 3.2, 15.6, -2.75, 1.6), sq(9.6, 3.0, 15.8, -2.55, 1.6), sq(9.6, 3.0, 15.8, -2.2, 1.6)], 'frame'); cut(b, loft('c', [[(x, y, z) for x, y in rect(-3.6, 2, 3.6, 11.8, .3)] for z in (-4, -2.45)], 'dark'), *[loft('c', [[(sx*7.4+u*sx*d-(u*0+w)*.25*sx, (9.4+sy*4.9)+u*d*sy+w*.25*sy, z) for u, w in ((-1, -1), (1, -1), (1, 1), (-1, 1)) for d in (.8,)] for z in (-4, -2.55)], 'dark') for sx in (-1, 1) for sy in (-1, 1)]); D.append(bevel(b, .1, 2, 24))
    hub = lambda y0, y1, r, m: loft('hub', [[(r*math.cos(a*math.pi/20), y, -4.0-r*math.sin(a*math.pi/20)*.9) for a in range(21)]+[(-r, y, -2.4), (r, y, -2.4)] for y in (y0, y1)], m); D += [bevel(hub(7.3, 10.9, 2.9, 'dark'), .16, 2, 30), bevel(hub(10.95, 11.35, 2.6, 'frame'), .1, 1, 30), bevel(hub(6.85, 7.25, 2.6, 'frame'), .1, 1, 30)]
    D += [bolt((x, y, -2.72), (0, 0, -1), .32, .2, kind='sock') for x in (-8.4, 8.4) for y in (4.6, 14.2)]; P += moved(D, M)
    # link, shoulder, arm and foot joint at the left
    a, b = Vector((-.8, -2.6, 13.6)), Vector((-9.2, -1.7, 13.4)); d = (b-a).normalized(); n = d.cross(Vector(Z)).normalized(); u = n.cross(d)
    P.append(bevel(loft('link', [[p+n*x+u*y for x, y in rect(-.8, -.8, .8, .8, .2)] for p in (a, b)], 'frame'), .14, 2)); P.append(bevel(cyl('sh', (-8.7, -1.6, 13.4), (-1, 0, 0), 2.15, 1.5, 40, 'frame'), .16, 2)); P.append(bevel(cyl('shc', (-11.75, -1.6, 13.4), (-1, 0, 0), 1.5, .16, 32, 'steel'), .05, 1))
    side = [(-3.9, 13.0), (-3.6, 14.6), (-2.4, 15.8), (-.8, 16.0), (.9, 15.1), (2.6, 13.4), (7.3, 3.0), (7.8, 1.7), (7.3, .5), (6.2, .15), (5.0, .6), (4.6, 1.7), (1.4, 9.9), (-.4, 11.0), (-2.6, 11.0), (-3.6, 11.8)]
    arm = plate('arm', side, -11.75, -10.0, 'dark'); w = [(.4, 12.0), (1.9, 12.4), (5.6, 4.3), (4.7, 4.0), (1.9, 10.4)]; cut(arm, plate('c', w, -13, -11.45, 'dark')); P.append(bevel(arm, .22, 3, 24)); P.append(bevel(plate('in', inset(w, .3), -11.65, -11.3, 'frame'), .08, 1))
    P.append(hose('cable', [(-9.9, -1.2, 11.2), (-9.5, .8, 8.8), (-9.5, 3.2, 5.6), (-9.3, 4.6, 2.6), (-8.4, 3.2, 1.9), (-8.2, 2.6, 1.9)], .22, 'rubber', 10, 6))
    P.append(bevel(cyl('axle', (-4.4, 6.1, 1.8), (-1, 0, 0), 1.0, 6.0, 28, 'steel'), .08, 1)); P.append(bevel(cyl('ax2', (-9.2, 6.1, 1.8), (-1, 0, 0), 1.6, .9, 32, 'frame'), .12, 2)); P.append(bevel(cyl('ax3', (-4.6, 6.1, 1.8), (-1, 0, 0), 1.6, .8, 32, 'frame'), .12, 2)); P.append(bevel(cyl('cap', (-11.7, 6.1, 1.8), (-1, 0, 0), .95, .2, 28, 'steel'), .06, 1))
    return join('deskcomp', P)

def tube():
    """hanging strip light: 4 x 53 x 4, y -57 to -4, z -77.5 to -73.5, shines down"""
    P = []; c = -75.5; ring = lambda q, y: [(x, y, c+z) for x, z in q]
    house = [(-1.95, -.3), (-1.7, -.75), (1.7, -.75), (1.95, -.3), (1.1, 1.25), (.6, 1.9), (-.6, 1.9), (-1.1, 1.25)]
    for y0, y1 in ((-55.2, -43.2), (-43, -18), (-17.8, -5.8)):
        b = loft('house', [ring(house, y0), ring(house, y1)], 'frame')
        for s in (-1, 1): cut(b, *[loft('c', [[(s*x, y, c+z) for x, z in ((1.25, .2), (2.4, .2), (2.4, .75), (1.25, .75))] for y in (m-.9, m+.9)], 'dark') for m in [y0+2.5+k*2.9 for k in range(int((y1-y0-4)//2.9)+1)]])
        P.append(bevel(b, .1, 2, 24))
    P.append(loft('glass', [ring([(-.85, -1.0), (-1.1, -.8), (1.1, -.8), (.85, -1.0), (.45, -1.5), (0, -1.68), (-.45, -1.5)], y) for y in (-54.6, -6.4)], 'lamp'))
    for s in (-1, 1): P.append(bevel(loft('lip', [ring([(s*1.05, -1.35), (s*1.75, -.95), (s*1.75, -.6), (s*1.05, -.6)], y) for y in (-55, -6)], 'steel'), .06, 1))
    for k in range(7): y = -53+k*7.5; P.append(bevel(loft('cage', [ring([(-1.5, -1.0), (-.6, -1.9), (.6, -1.9), (1.5, -1.0), (1.5, -.8), (-1.5, -.8)], q) for q in (y, y+.3)], 'steel'), .05, 1))
    end = [(-1.98, -.4), (-1.0, -1.7), (1.0, -1.7), (1.98, -.4), (1.98, .1), (1.0, 1.8), (.6, 1.98), (-.6, 1.98), (-1.0, 1.8), (-1.98, .1)]
    for s, y in ((-1, -57), (1, -4)): P.append(bevel(loft('end', [ring(end, y), ring(end, y-s*1.9)], 'dark'), .18, 3, 24)); P += [bolt((x, y-s*.02, c+z), (0, s, 0), .26, .02, kind='sock') for x, z in ((-1.1, 0), (1.1, 0), (0, 1.2), (0, -1.1))]
    for y in (-46, -15): P.append(bevel(loft('clamp', [ring([(-1.2, .9), (1.2, .9), (.8, 1.98), (-.8, 1.98)], y-1), ring([(-1.2, .9), (1.2, .9), (.8, 1.98), (-.8, 1.98)], y+1)], 'steel'), .08, 1))
    return join('swinglight1b', P)
