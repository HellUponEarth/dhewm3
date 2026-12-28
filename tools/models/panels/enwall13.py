# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The column of four blocks (textures/enpro/enwall13*): 40 wide, 160 high, up to 7 deep. Modelled facing +x with its
rim at x = 0, y from 0 to 40, z from 0 to 160, because the engine sets it into the wall (neo/renderer/WallPanels.h)."""
from kit import *
X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1); BACK = -7.0

def bolt(p, axis, r, h, kind='hex'):
    """lighter than kit.bolt: a level shows a few hundred of these panels"""
    return [cyl('washer', p, axis, r*1.4, h*.45, 10, 'steel', r*1.3), cyl('head', p, axis, r, h, 6 if kind == 'hex' else 9, 'steel', r*.86)]
def groove(o, y0, z0, y1, z1, d, mat='dark', x=0.0): return cut(o, plate('g', rect(y0, z0, y1, z1), x-d, x+1, mat))
def bar(name, prof, z0, z1, mat): return loft(name, [[(x, y, z0) for y, x in prof], [(x, y, z1) for y, x in prof]], mat)   # upright, side view as (y, x)

def block(z):
    """one block, z = bottom of its lower slope"""
    P = []; o = rect(9.4, z, 30.6, z+23.7, 4.2)
    b = loft('block', [[(-6.2, y, w) for y, w in o], [(-3.7, y, w) for y, w in o], [(-.55, y, w) for y, w in rect(10.2, z+4.6, 29.8, z+19.8, 1.1)]], 'paint')
    for y in (11, 27.4): cut(b, plate('c', rect(y, z+9.2, y+1.6, z+14.6, .35), -1.75, 1, 'dark', -.1))
    groove(b, 13.8, z+17.2, 26.2, z+17.45, .3, 'paint', -.55); groove(b, 13.8, z+6.9, 26.2, z+7.15, .3, 'paint', -.55)
    for y in (13.65, 26.1): groove(b, y, z+6.9, y+.25, z+17.45, .3, 'paint', -.55)
    P.append(bevel(b, .22, 2, 20))
    for y in (11.8, 28.2): P.append(cyl('grip', (-1.05, y, z+9), Z, .27, 5.8, 8))
    for y in (12.1, 27.9):
        for w in (z+6.3, z+18.1): P.append(bolt((-.55, y, w), X, .38, .2, kind='sock'))
    for y in (15, 25): P.append(bolt((-.55, y, z+8.3), X, .22, .12, kind='sock'))
    return P

def neck(z):
    """bellows between two blocks"""
    P = [bevel(plate('neck', rect(14.2, z-1.5, 25.8, z+9.7, .8), -6.4, -4.0, 'dark'), .2, 2)]
    for k in range(4): w = z+.75+2.1*k; P.append(bevel(plate('rib', rect(13.5, w, 26.5, w+1.25, .5), -6.2, -3.1, 'frame', .25), .22, 1))
    return P

def column(m):
    """left or right upright: a recess with pipes, a cover and two clamps"""
    f = lambda y: 40-y if m else y; prof = lambda p: [(f(y), x) for y, x in (p[::-1] if m else p)]; P = []
    cover = [(1.75, -2.4), (1.75, -1.0), (2.05, -.55), (2.6, -.25), (5.6, -.25), (6.15, -.55), (6.45, -1.0), (6.45, -2.4)]
    c = bar('cover', prof(cover), 52, 115, 'frame')
    for y in (3.0, 4.95): cut(c, plate('g', rect(min(f(y), f(y+.25)), 56, max(f(y), f(y+.25)), 111), -.6, 1, 'frame'))
    for z in (64, 79.8, 95.6): cut(c, plate('g', rect(min(f(1), f(7)), z, max(f(1), f(7)), z+.3), -.55, 1, 'frame'))
    P.append(bevel(c, .1, 1, 25))
    for z in (58, 72, 87.7, 105): P.append(bolt((-.25, f(4.1), z), X, .34, .16, kind='sock'))
    for z0, z1 in ((21.5, 50), (117.5, 156)):
        P.append(cyl('pipe', (-1.35, f(2.75), z0), Z, .95, z1-z0, 14, 'paint')); P.append(cyl('pipe', (-1.35, f(5.1), z0), Z, .95, z1-z0, 14, 'paint')); P.append(cyl('wire', (-1.9, f(3.93), z0), Z, .34, z1-z0, 8, 'rubber'))
    for z in (28, 44.5, 124, 135, 146):
        P.append(bevel(plate('strap', rect(min(f(1.35), f(6.75)), z, max(f(1.35), f(6.75)), z+.9), -2.2, -.3, 'steel'), .12, 1)); P.append(bolt((-.3, f(3.93), z+.45), X, .26, .14))
    for z in (49, 114.3):
        b = plate('clamp', rect(min(f(1.2), f(7.0)), z, max(f(1.2), f(7.0)), z+4.4, .5), -2.4, -.05, 'dark', .3); cut(b, plate('c', rect(min(f(2.4), f(5.8)), z+1.3, max(f(2.4), f(5.8)), z+3.1, .3), -.5, 1, 'dark')); P.append(bevel(b, .16, 1)); P.append(bolt((-.5, f(4.1), z+2.2), X, .5, .28))
    P.append(bevel(plate('tag', rect(min(f(2.7), f(5.2)), 36, max(f(2.7), f(5.2)), 40.4, .25), -1.6, -.2, 'frame'), .1, 2))
    return P

def panel():
    b = plate('body', rect(-3, -3, 43, 163), BACK, 0, 'paint')
    cut(b, loft('c', [[(-6, y, z) for y, z in rect(9.1, 31.4, 30.9, 151, .6)], [(.5, y, z) for y, z in rect(8.3, 30.9, 31.7, 152, .6)]], 'dark'))
    for y0, y1 in ((1.05, 7.15), (32.85, 38.95)): cut(b, plate('c', rect(y0, 21.3, y1, 156.6, .3), -2.3, 1, 'dark'))
    cut(b, plate('c', rect(8.6, 21.9, 31.4, 30, .5), -1.2, 1, 'dark'))                 # bed of the plate below the blocks
    groove(b, .7, 157.6, 39.3, 158.2, .7); groove(b, .7, 19.0, 39.3, 19.7, .9)
    cut(b, plate('c', rect(2.2, 1.0, 37.8, 18.2, .5), -1.1, 1, 'dark'))
    for y in (10.2, 26.8): cut(b, plate('c', rect(y, 153.9, y+3, 154.9, .3), -.8, 1, 'dark'))
    P = [bevel(b, .16, 1, 28)]
    for k in range(4): P += block(126.9-31.9*k)
    for k in range(3): P += neck(118.8-31.9*k)
    P += neck(150.6)[:2]
    for y in (9.9, 30.1): P += [cyl('cable', (-5.3, y, 31.5), Z, .5, 119.5, 12, 'rubber'), cyl('cable', (-5.6, y+(.95 if y < 20 else -.95), 31.5), Z, .36, 119.5, 10, 'steel')]
    P += column(False)+column(True)
    p = plate('plate', rect(9.0, 22.3, 31.0, 29.6, .5), -1.3, -.12, 'frame'); P.append(bevel(p, .16, 2))   # stays flat: Mars City has a lamp here
    for y in (10.2, 29.8):
        for z in (23.7, 28.2): P.append(bolt((-.12, y, z), X, .42, .1))
    p = plate('foot', rect(2.75, 1.5, 37.25, 17.7, .6), -1.3, -.15, 'paint')
    for y in (4.6, 31.4): cut(p, plate('c', rect(y, 13.6, y+4, 14.4, .3), -.8, 1, 'dark'))
    for y0, y1 in ((5, 26.6), (28.4, 35)): cut(p, plate('c', rect(y0, 3.8, y1, 8.6, .3), -.4, 1, 'dark', -.08))
    P.append(bevel(p, .16, 2))
    for y in (4.1, 35.9):
        for z in (2.7, 16.5): P.append(bolt((-.15, y, z), X, .42, .12))
    for k in range(5): P.append(plate('fin', rect(29.1+1.15*k, 4.4, 29.7+1.15*k, 8), -.6, -.16, 'steel', .08))
    o = join('enwall13', P); print('INFO buried', cull_hidden(o, 200, 30, mirrored=False))
    # trim to the exact size, so that the rim meets the walls next to it, and leave the back open
    bm = bmesh.new(); bm.from_mesh(o.data)
    for ax, v, s in ((1, 0, -1), (1, 40, 1), (2, 0, -1), (2, 160, 1)):
        n = Vector([s if i == ax else 0 for i in range(3)]); bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=n*(v*s), plane_no=n, dist=1e-4, clear_outer=True)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.calc_center_median().x < BACK+.01], context='FACES'); bm.to_mesh(o.data); bm.free(); return o
