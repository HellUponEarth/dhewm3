# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Small Mars City props: transport box, jar, keyboard, soda can, foam cup and emergency light. Faces the original's own way."""
from kit import *
X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1)

def turned(name, prof, mat, n=48, at=(0, 0)):
    """solid of revolution around z from (radius, z) points, bottom to top"""
    ring = lambda r, z: [(at[0]+r*math.cos(2*math.pi*i/n), at[1]+r*math.sin(2*math.pi*i/n), z) for i in range(n)]
    return loft(name, [ring(max(r, .01), z) for r, z in prof], mat)

def hull(name, pts, mat):
    bm = bmesh.new(); [bm.verts.new(p) for p in pts]; r = bmesh.ops.convex_hull(bm, input=bm.verts); bmesh.ops.delete(bm, geom=[v for v in r['geom_interior'] if isinstance(v, bmesh.types.BMVert)], context='VERTS'); return obj(name, bm, mat)

def box():
    """34.6 x 51.4 x 34.7, long axis y"""
    P = []; O = [(12.3, 0), (17.3, 4.9), (17.3, 29.5), (12.3, 34.7), (-12.3, 34.7), (-17.3, 29.5), (-17.3, 4.9), (-12.3, 0)]
    def shell(name, y0, y1, d, mat): q = inset(O, d); return loft(name, [[(x, y0, z) for x, z in q], [(x, y1, z) for x, z in q]], mat)
    P.append(shell('core', -23, 23, 1.1, 'dark'))
    belt = shell('belt', -10.7, 10.7, .25, 'paint')
    for s in (-1, 1): cut(belt, plate('c', rect(-9.2, 6.6, 9.2, 28.2, 1.4), s*16.6, s*19, 'paint', -.4))
    cut(belt, loft('c', [[(x, y, 34.0) for x, y in rect(-9.6, -8.6, 9.6, 8.6, 1.2)], [(x, y, 36) for x, y in rect(-10, -9, 10, 9, 1.2)]], 'paint')); P.append(bevel(belt, .22, 3, 24))
    for s in (-1, 1):
        for a in (-1, 1):   # pressed cross on both flanks
            d = Vector((17.2, 20.4*a)).normalized(); n = Vector((-d.y, d.x)); c = Vector((0, 17.4)); L = 12.3
            P.append(bevel(plate('rib', [tuple(c+d*u+n*v) for u, v in ((-L, -.55), (L, -.55), (L+.6, 0), (L, .55), (-L, .55), (-L-.6, 0))], min(s*16.4, s*(17.1+.02*a)), max(s*16.4, s*(17.1+.02*a)), 'paint', .0), .16, 2))
        P.append(bevel(cyl('hub', (s*16.4, 0, 17.4), (s, 0, 0), 1.9, .85, 8, 'frame'), .16, 2)); P += bolt((s*17.25, 0, 17.4), (s, 0, 0), .55, .1, kind='sock')
        for y in (-1, 1): P.append(bevel(plate('stop', [(y*8.9, 15.6), (y*7.3, 16.6), (y*7.3, 18.2), (y*8.9, 19.2)], *sorted((s*16.4, s*17.2)), 'dark'), .12, 1))
        for y in (-7.8, 7.8):
            for z in (8.0, 26.8): P.append(bolt((s*16.6, y, z), (s, 0, 0), .4, .28))
    for t in (-1, 1):   # everything toward both ends
        fr = shell('band', t*11.1, t*13.9, 0, 'frame')
        for s in (-1, 1):
            for z in (10, 17.2, 24.4): cut(fr, plate('c', rect(t*12.5-.5, z-1.8, t*12.5+.5, z+1.8, .3), s*17, s*19, 'dark'))
        P.append(bevel(fr, .2, 2, 24)); g = shell('guard', t*20.4, t*23.3, 0, 'frame'); P.append(bevel(g, .28, 3, 24))
        mid = shell('panel', t*14.3, t*20, .55, 'dark')
        for s in (-1, 1): cut(mid, *[plate('c', rect(min(t*15.1, t*19.2), z, max(t*15.1, t*19.2), z+.7, .2), s*16.3, s*18, 'dark') for z in (7.0, 8.4, 9.8, 23.6, 25, 26.4)])
        P.append(bevel(mid, .16, 2, 24))
        for s in (-1, 1):   # draw latch
            y = t*17.1; b = plate('latch', rect(y-1.9, 12.2, y+1.9, 21.6, .5), *sorted((s*16.4, s*17.15)), 'frame'); cut(b, plate('c', rect(y-1.0, 13.2, y+1.0, 18.2, .3), s*16.95, s*18, 'dark')); P.append(bevel(b, .14, 2))
            P.append(bevel(plate('lever', [(y-.8, 13.5), (y+.8, 13.5), (y+.8, 17.6), (y+.5, 17.9), (y-.5, 17.9), (y-.8, 17.6)], *sorted((s*16.8, s*17.35)), 'steel'), .12, 2)); P.append(cyl('pin', (s*17.05, y-1.25, 18.9), Y, .32, 2.5, 14, 'steel'))
            P.append(plate('led', rect(y-.45, 20, y+.45, 20.7), *sorted((s*17.0, s*17.2)), 'accent')); P += [bolt((s*17.12, y+a*1.4, z), (s, 0, 0), .24, .14, kind='sock') for a in (-1, 1) for z in (12.8, 21.0)]
        # end cap with hatch, diagonal bar and handle
        E = [(10.9, 3.3), (13.9, 6.2), (13.9, 28.2), (10.8, 31.4), (-10.8, 31.4), (-13.9, 28.2), (-13.9, 6.2), (-10.9, 3.3)]; face = lambda d, y: [(x, t*y, z) for x, z in inset(E, d)]
        e = loft('end', [[(x, t*23, z) for x, z in inset(O, .35)], face(0, 25.45)], 'frame'); cut(e, loft('c', [face(1.6, 24.7), face(1.2, 27)], 'dark')); P.append(bevel(e, .22, 2, 20))
        h = loft('hatch', [face(1.95, 24.4), face(2.3, 25.2)], 'dark')
        for c0, c1 in (((-8.6, 9.0), (-2.6, 13)), ((3.4, 22), (8.8, 25.6))): cut(h, loft('c', [[(x, t*24.85, z) for x, z in rect(*c0, *c1, .6)], [(x, t*26, z) for x, z in rect(*c0, *c1, .6)]], 'dark'))
        P.append(bevel(h, .16, 2)); d = Vector((1, -1)).normalized(); n = Vector((1, 1)).normalized(); c = Vector((0, 17.3))
        q = [tuple(c+d*u+n*v) for u, v in ((-13.4, -1.5), (13.4, -1.5), (14.2, -.7), (14.2, .7), (13.4, 1.5), (-13.4, 1.5), (-14.2, .7), (-14.2, -.7))]; bar = loft('bar', [[(x, t*25.0, z) for x, z in q], [(x, t*25.65, z) for x, z in inset(q, .15)]], 'frame'); q2 = inset(q, .75); cut(bar, loft('c', [[(x, t*25.45, z) for x, z in q2], [(x, t*26, z) for x, z in q2]], 'dark')); P.append(bevel(bar, .1, 2))
        for x, z in ((-8.6, 9.0), (-2.6, 13)): pass
        P.append(hose('grip', [(-7.6, t*24.8, 11), (-7.5, t*25.4, 11), (-5.6, t*25.5, 11), (-3.7, t*25.4, 11), (-3.6, t*24.8, 11)], .32, 'rubber', 12, 5))
        for x, z in ((12.1, 7), (12.1, 27.4), (-12.1, 7), (-12.1, 27.4), (-10.1, 29.6), (10.1, 29.6), (10, 5), (-10, 5)): P.append(bolt((x, t*25.45, z), (0, t, 0), .5, .25))
        for s in (-1, 1): P.append(bevel(loft('foot', [[(x, y, 0) for x, y in rect(s*9.5-1.6, t*17.5-3, s*9.5+1.6, t*17.5+3, .5)], [(x, y, 1.6) for x, y in rect(s*9.5-1.6, t*17.5-3, s*9.5+1.6, t*17.5+3, .5)]], 'rubber'), .15, 1))
    lid = loft('lid', [[(x, y, 33.4) for x, y in rect(-7.5, -5, 7.5, 5, 1)], [(x, y, 34.55) for x, y in rect(-7.2, -4.7, 7.2, 4.7, 1)]], 'frame'); cut(lid, loft('c', [[(x, y, 33.9) for x, y in rect(-4.5, -2.6, 4.5, 2.6, .8)], [(x, y, 36) for x, y in rect(-4.8, -2.9, 4.8, 2.9, .8)]], 'dark')); P.append(bevel(lid, .15, 2))
    P.append(hose('grip', [(-3.9, 0, 33.7), (-3.5, 0, 34.3), (0, 0, 34.35), (3.5, 0, 34.3), (3.9, 0, 33.7)], .3, 'rubber', 12, 5)); return join('diamondbox', P)

def box_small():
    o = box(); o.data.transform(Matrix.Diagonal((12/17.3, 17.8/25.7, 24/34.7, 1))); return o

def jar():
    """8 x 8 x 12.1"""
    sq = lambda w, z, c: [(x, y, z) for x, y in rect(-w, -w, w, w, c)]
    def ring(w, z, r):   # square with round corners, 6 points each
        out = []
        for k in range(4):
            a0 = k*math.pi/2; cx, cy = (w-r)*(1 if k in (0, 3) else -1), (w-r)*(1 if k in (0, 1) else -1); out += [(cx+r*math.cos(a0+j*math.pi/14), cy+r*math.sin(a0+j*math.pi/14), z) for j in range(8)]
        return out
    b = loft('body', [ring(*q) for q in ((3.4, .18, .9), (3.4, 0, .9), (3.75, .05, 1.1), (3.95, .3, 1.2), (4, .7, 1.25), (4, 1.2, 1.25), (3.93, 1.35, 1.2), (3.93, 7.1, 1.2), (4, 7.25, 1.25), (4, 7.7, 1.25), (3.9, 8.25, 1.3), (3.6, 8.75, 1.4), (3.1, 9.2, 1.6), (2.75, 9.45, 2.0), (2.55, 9.65, 2.5), (2.5, 10.2, 2.45))], 'paint')
    P = [b, turned('ring', [(2.5, 9.72), (2.85, 9.78), (2.85, 9.98), (2.5, 10.05)], 'paint', 56)]; n = 96; prof = [(3.02, 10.08, 0), (3.12, 10.16, 1), (3.12, 11.55, 1), (3.02, 11.75, 0), (2.85, 11.92, 0), (2.6, 12.0, 0), (2.45, 11.92, 0), (.02, 11.92, 0)]
    P.append(loft('cap', [[((r+.055*k*(1 if i % 4 < 2 else -1))*math.cos(2*math.pi*i/n), (r+.055*k*(1 if i % 4 < 2 else -1))*math.sin(2*math.pi*i/n), z) for i in range(n)] for r, z, k in prof], 'frame'))
    P.append(turned('band', [(2.6, 9.98), (3.0, 10.0), (3.0, 10.06), (2.6, 10.1)], 'frame', 56)); return join('plasticjar2', P)

def keyboard():
    """25.8 x 12.8 x 3.4, typist at -y"""
    P = []; H = 13.2; tilt = Matrix.Translation((0, -6.7, .5)) @ Matrix.Rotation(math.atan2(2.75, 12.1), 4, 'X')   # on the deck: u 0 to 25.8 left to right, v 0 to 12.4 front to back
    side = [(-7, .25), (-6.75, 0), (5.5, 0), (5.8, .3), (5.45, 3.15), (5.1, 3.35), (4.6, 3.3), (-6.85, .62)]
    b = plate('case', side, -12.9, 12.9, 'paint'); wells = []
    pit = lambda u0, v0, u1, v1, d=.22: moved([loft('c', [[(x, y, -d) for x, y in rect(u0-12.9, v0, u1-12.9, v1, .12)], [(x, y, 1) for x, y in rect(u0-12.9-.04, v0-.04, u1-12.9+.04, v1+.04, .12)]], 'dark')], tilt)[0]
    M0, V0 = .85, 2.75   # main block: 15 units of 1.06 by 5 rows of .84
    for a in ((M0-.12, V0-.1, M0+15.9+.12, V0+4.2+.1), (17.35, V0+2.42, 20.25, V0+4.3), (17.35, V0-.1, 20.25, V0+1.8), (20.6, V0-.1, 24.9, V0+4.3), (M0-.12, 7.45, 16.9, 8.4), (17.35, 7.45, 20.25, 8.4), (20.6, 7.45, 24.9, 8.4)): cut(b, pit(*a))
    cut(b, pit(5.0, .55, 20.6, 1.5, .1), pit(.7, 9.0, 7.7, 10.7, .12)); cut(b, *[pit(9+k*.55, 9.6, 9.3+k*.55, 11.2, .3) for k in range(20)])
    cut(b, loft('c', [[(x, 5.2, z) for x, z in rect(-3, .8, 3, 2.2, .2)], [(x, 7, z) for x, z in rect(-3, .8, 3, 2.2, .2)]], 'dark')); P.append(bevel(b, .12, 3, 24))
    def key(u, v, w, d, mat, h=.42):
        g = .045; o = lambda k, z: [(x, y, z) for x, y in rect(u-12.9+g+k, v+g+k, u+w-12.9-g-k, v+d-g-k, .05+k*.3)]
        return moved([loft('key', [o(0, -.2), o(0, .1), o(.07, h-.05), o(.13, h), o(.22, h-.035)], mat)], tilt)[0]
    rows = [[1.25]*3+[6.25]+[1.25]*4, [2.25]+[1]*10+[2.75], [1.75]+[1]*11+[2.25], [1.5]+[1]*12+[1.5], [1]*13+[2]]; keys = []
    for r, row in enumerate(rows):
        u = 0
        for w in row: keys.append(key(M0+u*1.06, V0+r*.84, w*1.06, .84, 'dark' if w == 1 or w > 5 else 'rubber')); u += w
    for i, u0 in ((0, .85), (1, 2.6), (2, 7.2), (3, 11.8)): keys += [key(u0+k*1.06, 7.5, 1.06, .84, 'rubber' if i % 2 == 0 else 'dark', .36) for k in range(1 if i == 0 else 4)]
    for c in range(3):
        keys += [key(17.4+c*.93, V0+2.5+r*.87, .93, .87, 'rubber') for r in range(2)]+[key(17.4+c*.93, V0, .93, .84, 'rubber'), key(17.4+c*.93, 7.5, .93, .84, 'rubber', .36)]
    keys.append(key(18.33, V0+.84, .93, .84, 'rubber'))
    keys += [key(20.65+c*1.05, V0+r*.84, 1.05*(2 if (c, r) == (0, 0) else 1), .84*(2 if c == 3 and r in (0, 2) else 1), 'dark' if c < 3 and r < 4 else 'rubber') for c in range(4) for r in range(5) if (c, r) not in ((1, 0), (3, 1), (3, 3))]
    P += keys; P += moved([bevel(loft('badge', [[(x-12.9, y, -.2) for x, y in rect(.85, 9.15, 7.55, 10.55, .15)], [(x-12.9, y, .06) for x, y in rect(.85, 9.15, 7.55, 10.55, .15)]], 'frame'), .05, 1), cyl('knob', (23-12.9, 10.2, -.1), Z, .85, .55, 36, 'rubber', .75)]+[loft('led', [[(x-12.9, y, -.1) for x, y in rect(20.8+k*1.4, 8.8, 21.4+k*1.4, 9.0)], [(x-12.9, y, .05) for x, y in rect(20.8+k*1.4, 8.8, 21.4+k*1.4, 9.0)]], 'lamp') for k in range(3)], tilt)
    P += [bevel(cyl('foot', (x, y, -.0), Z, .6, .3, 20, 'rubber'), .05, 1) for x in (-11, 11) for y in (-5, 4.4)]; return join('mkeyboard', P)

def can():
    """3.8 x 3.8 x 6.6"""
    P = [turned('body', [(1.42, .52), (1.62, .3), (1.8, .52), (1.88, .8), (1.88, 5.62), (1.84, 5.82), (1.62, 6.22), (1.58, 6.3), (1.5, 6.3)], 'paint', 64)]
    P.append(turned('base', [(.02, .42), (.8, .34), (1.2, .1), (1.32, .0), (1.44, .02), (1.52, .14), (1.66, .36), (1.6, .5)], 'steel', 64))
    P.append(turned('lid', [(1.45, 6.2), (1.6, 6.28), (1.67, 6.36), (1.68, 6.5), (1.62, 6.58), (1.54, 6.58), (1.5, 6.5), (1.46, 6.26), (1.4, 6.22), (1.34, 6.3), (.02, 6.31)], 'steel', 64))
    tab = loft('tab', [[(x, y, 6.36) for x, y in rect(-.36, -.35, .36, 1.05, .22)], [(x, y, 6.43) for x, y in rect(-.36, -.35, .36, 1.05, .22)]], 'steel'); cut(tab, loft('c', [[(x, y, 6) for x, y in rect(-.2, .45, .2, .88, .12)], [(x, y, 7) for x, y in rect(-.2, .45, .2, .88, .12)]], 'steel')); P.append(bevel(tab, .02, 1))
    P.append(bevel(cyl('rivet', (0, 0, 6.3), Z, .16, .17, 16, 'steel'), .03, 1)); P.append(loft('mouth', [[(.52*math.cos(a*math.pi/12), -.75+.4*math.sin(a*math.pi/12), z) for a in range(24)] for z in (6.28, 6.325)], 'steel')); return join('cola1', P)

def cup():
    """3.2 x 3.2 x 3.7 with coffee"""
    w = [(.02, .1), (.8, .1), (.86, .0), (.98, .0), (1.02, .06)]+[q for k in range(5) for q in ((1.05+k*.1, .3+k*.6), (1.075+k*.1, .32+k*.6), (1.09+k*.1, .42+k*.6), (1.075+k*.1, .46+k*.6))]
    w += [(1.5, 3.3), (1.52, 3.42), (1.6, 3.5), (1.62, 3.6), (1.56, 3.69), (1.48, 3.69), (1.43, 3.6), (1.36, 3.0), (.9, .2), (.02, .2)]
    return join('foamcup', [turned('cup', w, 'lamp', 56), turned('coffee', [(1.3, 3.0), (1.36, 3.08), (1.39, 3.1), (.02, 3.08)], 'screen', 56)])

def light():
    """38 x 10.4 x 12, on a wall at y = 0, shines to -y"""
    P = []; back = [(-5.6, -4.8), (5.6, -4.8), (7.6, -2), (7.6, 4), (5.6, 6), (-5.6, 6), (-7.6, 4), (-7.6, -2)]
    V = [(x, 0, z) for x, z in back]+[(s*a, b, c) for s in (-1, 1) for a, b, c in ((7.6, -4.8, -2), (7.6, -4.8, 4), (5.6, -2.8, 6), (5.6, -2.8, -4.8), (3.6, -7, -4.8), (3.6, -8, 6), (3.6, -10, -2), (3.6, -10, 4))]
    b = hull('body', V, 'dark'); front = lambda poly, y0, y1: loft('c', [[(x, y0, z) for x, z in poly], [(x, y1, z) for x, z in poly]], 'dark')
    cut(b, front(rect(-3.0, 1.0, 3.0, 3.4, .3), -9.6, -12), *[front(rect(-2.8, -1.7+k*.6, .4, -1.4+k*.6, .1), -9.5, -12) for k in range(3)], front(rect(1.1, -1.7, 2.8, -.2, .2), -9.75, -12))
    for s in (-1, 1): cut(b, *[plate('c', rect(-3.9+k*1.0, -1.4, -3.4+k*1.0, 3.4, .2), s*7.2, s*9, 'dark') for k in range(3)])
    cut(b, plate('c', rect(-11, 5.0, .5, 5.2), -9, 9, 'dark')); P.append(bevel(b, .22, 3, 20))
    P.append(bevel(front(rect(-2.75, 1.2, 2.75, 3.2, .25), -9.4, -9.85), .1, 2)); P[-1].data.polygons.foreach_set('material_index', [MATS.index('frame')]*len(P[-1].data.polygons))
    P += [cyl('led', (1.55+k*.8, -9.6, -.95), (0, -1, 0), .22, .32, 14, 'accent') for k in range(2)]; P += [bolt((x, -9.95, z), (0, -1, 0), .3, .16, kind='sock') for x in (-3.25, 3.25) for z in (-1.6, 3.7)]
    P.append(bevel(loft('plate', [[(x, y, z) for x, z in inset(back, -.12)] for y in (0, -.6)], 'frame'), .12, 2)); P.append(cyl('rod', (-13.8, -3.1, 0), X, .62, 27.6, 20, 'steel'))
    for s in (-1, 1): P.append(bevel(cyl('collar', (s*7.4, -3.1, 0), (s, 0, 0), 1.25, .9, 24, 'frame'), .12, 2)); P.append(bevel(cyl('nut', (s*8.3, -3.1, 0), (s, 0, 0), .95, .6, 6, 'steel'), .08, 1))
    for A, B, C in (((10, -5.5, -5.9), (19.2, -2.8, -5.0), (10, -8.6, 3.2)), ((-18.7, -3.7, -5.3), (-9.2, -4.9, -5.7), (-18.7, -6.8, 3.8))):
        A, B, C = Vector(A), Vector(B), Vector(C); u = (B-A).normalized(); n = u.cross((C-A).normalized()).normalized(); w = n.cross(u) if n.cross(u).dot(C-A) > 0 else -n.cross(u); n = n if n.y < 0 else -n; o = A+(B-A)/2+(C-A)/2; M = Matrix.Identity(4)
        for r in range(3): M[r][0], M[r][1], M[r][2], M[r][3] = u[r], w[r], n[r], o[r]   # local: x across, y up, z out of the lamp
        sq = lambda k, z, c=1.0: [(x, y, z) for x, y in rect(-k, -k, k, k, c)]; Q = []
        h = loft('shell', [sq(2.3, -4.6, .7), sq(2.6, -4.3, .8), sq(4.2, -1.7), sq(4.7, -1.2), sq(4.7, .1)], 'frame'); cut(h, loft('c', [sq(3.4, -.9), sq(4.05, 1)], 'steel')); Q.append(bevel(h, .16, 2, 20))
        for k in range(4): Q.append(bevel(loft('fin', [sq(3.0+.32*k, -3.95+.55*k, .9), sq(3.0+.32*k, -3.75+.55*k, .9)], 'dark'), .05, 1))
        e = loft('rim', [sq(4.8, -.25), sq(4.8, .35), sq(4.6, .5)], 'dark'); cut(e, loft('c', [sq(3.85, -1), sq(3.85, 1)], 'dark')); Q.append(bevel(e, .1, 2))
        lens = [loft('lens', [sq(3.9, -.35), sq(3.9, -.02), sq(3.5, .12)], 'lamp')]+[loft('flute', [[(x, y, .05) for x, y in rect(-3.3, -3.2+k*.8, 3.3, -2.7+k*.8, .1)], [(x, y, .24) for x, y in rect(-3.1, -3.05+k*.8, 3.1, -2.85+k*.8, .05)]], 'lamp') for k in range(8)]; Q += lens
        for a, c in ((1, 1), (1, -1), (-1, 1), (-1, -1)): Q.append(bolt((a*4.3, c*4.3-(.0), .42), Z, .24, .14, kind='sock'))
        P += moved(Q, M)
    return join('emerlight1', P)
