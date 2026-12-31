# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mars City door, its frames and their screens. Modelled facing +x (y across, z up); build.py turns them to face -y and mirrors the back."""
from kit import *
X = (1, 0, 0)

def leaf():
    """64 x 112 door leaf, half thickness 1.9, seen from the handle side at y > 0"""
    P = []; T = 1.55
    b = plate('body', rect(-32, 0, 32, 112), 0, T, 'frame'); C = []
    # big recessed panel with the cut corner, lower triangle panel, the diagonal brace stays proud
    big = [(-26, 35), (-26, 91), (-23, 94.5), (13.5, 94.5), (18.6, 88.5), (18.6, 59.5), (-6, 35)]
    tri = [(-2.2, 7.6), (18.6, 7.6), (18.6, 29.6), (16, 30)]
    C += [plate('c', big, .55, 3, taper=-.5), plate('c', tri, .6, 3, taper=-.4)]
    C += [plate('c', rect(-32.5, z-.16, 32.5, z+.16), T-.35, 3) for z in (98.6, 102.6)]
    C += [plate('c', rect(24.4-.16, 1, 24.4+.16, 98), T-.35, 3), plate('c', rect(-32.5, 3.8, 24, 4.1), T-.35, 3)]
    C += [plate('c', rect(-27.4, 3.0+3, -16.4, 9.4+3, .8), .7, 3, taper=-.2), plate('c', rect(25.6, 76.5, 30.4, 81.5, .3), .9, 3), plate('c', rect(25.6, 27, 30.2, 46.5, .4), .75, 3, taper=-.15)]
    cut(b, *C); P.append(bevel(b, .17, 2, 38))
    # painted insert with stamped window shape
    pn = plate('ins', inset(big, .9), .35, 1.1, 'paint', .1)
    win = [(-4.5, 56.5), (-4.5, 84.5), (-3, 86), (13, 86), (14.6, 84), (14.6, 62.6), (8.4, 56.5)]
    cut(pn, plate('c', win, .8, 3, 'paint', taper=-.45)); P.append(bevel(pn, .22, 3))
    P.append(bevel(plate('win', inset(win, 1.1), .6, 1.0, 'paint', .15), .18, 2))
    for z in (64, 71, 78): P.append(bevel(plate('rib', rect(-1.8, z-.9, 11.4, z+.9, .5), .9, 1.35, 'frame', .18), .13, 2))
    # raised rib round the insert, two half pipes
    for a, h in (((-23.6, 38, -22.2, 90), .55), ((-22, 90.3, 12, 91.6), .55)): P.append(bevel(plate('rb', rect(*a, .3), 1.0, 1.0+h, 'paint', .2), .15, 2))
    # emblem disc
    P.append(bevel(cyl('disc', (1.0, -12.6, 48.4), X, 5.6, .5, 40, 'steel'), .14, 2)); P.append(bevel(cyl('disc2', (1.4, -12.6, 48.4), X, 4.7, .22, 40, 'dark'), .06, 1))
    for a in (90, 210, 330): P.append(moved([bevel(plate('ch', [(-3.1, -1.5), (0, .9), (3.1, -1.5), (3.1, .1), (0, 2.6), (-3.1, .1)], 0, .2, 'steel'), .05, 1)], Matrix.Translation((1.55, -12.6, 48.4)) @ Matrix.Rotation(math.radians(a-90), 4, 'X') @ Matrix.Translation((0, 0, 1.1)))[0])
    P.append(bevel(plate('tp', inset(tri, .8), .4, 1.05, 'paint', .1), .2, 2))
    P.append(bevel(plate('tv', [(9.6, 14.2), (14.6, 14.2), (12.1, 17.4)], .9, 1.35, 'steel', .1), .08, 1))
    # brace: long pressed bead and bolts
    d = Vector((0, 24.6, 24.5)).normalized(); n = Vector((0, -d.z, d.y))
    for o, w in ((0, .55), (-3.4, .3)):
        a, c = Vector((0, -5.5, 25.6))+n*o, Vector((0, 20.6, 51.6))+n*o
        P.append(bevel(loft('bead', [[p+n*s+Vector((h, 0, 0)) for p, s, h in ((a, -w, T-.2), (c, -w, T-.2), (c, w, T-.2), (a, w, T-.2))], [p+n*s*.5+Vector((h, 0, 0)) for p, s, h in ((a+d*.4, -w, T+.32), (c-d*.4, -w, T+.32), (c-d*.4, w, T+.32), (a+d*.4, w, T+.32))]], 'frame'), .1, 2))
    # latch housing, lever and lock on the closing edge
    k = plate('lk', [(20.5, 42.6), (23.6, 46.4), (31.4, 46.4), (31.4, 32.6), (23.6, 32.6), (20.5, 36)], T-.2, 2.0+.15, 'dark', .15); cut(k, plate('c', rect(23.2, 35, 29.6, 44, .5), 1.75, 3)); P.append(bevel(k, .14, 2))
    P.append(bevel(plate('lever', rect(24.6, 36, 26.4, 43, .4), 1.7, 2.2, 'steel', .15), .14, 2)); P.append(bevel(plate('led', rect(27.4, 40.4, 28.8, 42.8, .2), 1.7, 2.0, 'accent'), .07, 1)); P.append(bolt((1.85, 28.1, 37), X, .5, .3))
    # small tag, louvre in the kick slot
    P.append(bevel(plate('tag', rect(-29.6, 20.6, -21, 23.6, .3), T-.1, T+.22, 'steel'), .07, 1)); P.append(bevel(plate('tg2', rect(-29.2, 21, -27.4, 23.2, .1), T, T+.3, 'accent'), .05, 1))
    for i in range(5): P.append(bevel(plate('lv', rect(-26.8, 6.6+i*1.1, -17, 7.2+i*1.1), .8, 1.45, 'steel'), .08, 1))
    P.append(bevel(plate('up', rect(26, 77, 30, 81, .2), .8, 1.35, 'dark'), .1, 1))
    for y in (-29.6, -10, 10, 29.6):
        for z in (100.6, 107.6): P.append(bolt((T-.02, y, z), X, .42, .26))
    for z in (12, 30, 60, 74, 92): P.append(bolt((T-.02, -29.4, z), X, .42, .26))
    for z in (8, 20, 54, 66, 90): P.append(bolt((T-.02, 28.6, z), X, .42, .26))
    for y in (-27, 0, 27): P.append(bevel(plate('rl', rect(y-3, 103.8, y+3, 105.4, .4), T-.1, T+.28, 'steel'), .1, 1))
    P.append(bevel(plate('edge', rect(31.2, 0, 32, 112), 0, 1.9, 'rubber'), .15, 2)); P.append(bevel(plate('ds', rect(-32, 0, 32, 2.6), 0, 1.75, 'steel'), .12, 1))
    o = join('mcitydoor', P); drop_faces(o, lambda c, m: c.x < .01 and m.x < -.9); return o

def jamb(P, y0, y1, side, gui):
    """one post from y0 to y1; the opening lies at y0 for side 1 and at y1 for side -1"""
    o, i = (y1, y0) if side > 0 else (y0, y1); w = abs(o-i); at = lambda t: i+side*t   # t: distance from the opening
    R = lambda t0, z0, t1, z1, c=0: rect(*sorted((at(t0), at(t1)))[:1], z0, sorted((at(t0), at(t1)))[1], z1, c)
    # post of separate panels over a dark core; one beveled block with grooves cut in would lose its bevels where grooves cross
    wide = w > 20; m = 75.7 if wide else 78.4
    P.append(loft('core', [[(0, at(.3), z), (5.5, at(.3), z), (5.5, at(w-3.2), z), (3.6, at(w-.4), z), (0, at(w-.4), z)] for z in (0, 128)], 'dark'))
    recess = {0: [R(2.2, 4, w-5, 34, 1.4) if wide else R(2, 5, w-4.4, 34, 1)], 2: [R(5.4, 57.4, 23.8, 74.6, 1.6) if wide else R(2, 57, w-4.4, 77, 1)], 3: [R(3.4, 77.3, w-6, 104, 1.8) if wide else R(1.9, 80.2, w-3.9, 90.2, .6)]}
    slots = {0: ((8, 9), (24, 11)), 1: ((43, 7),), 2: ((60, 13),), 3: ((84, 14),)}
    for k, (z0, z1) in enumerate(((0, 39), (39.35, 53.2), (53.55, m), (m+.35, 107.2), (107.55, 128))):
        b = plate('pn', R(0, z0, w-3.35, z1), 0, 6)
        for poly in recess.get(k, ()): cut(b, plate('c', poly, 5.3, 7, taper=-.25))
        for z, h in slots.get(k, ()): cut(b, loft('c', [[(1.6, at(-.1), z), (4.6, at(-.1), z), (4.6, at(-.1), z+h), (1.6, at(-.1), z+h)], [(1.9, at(.8), z+.3), (4.3, at(.8), z+.3), (4.3, at(.8), z+h-.3), (1.9, at(.8), z+h-.3)]]))
        P.append(bevel(b, .2, 2, 38)); P.append(bevel(loft('st', [[(0, at(w-3.05), z), (6, at(w-3.05), z), (4, at(w), z), (0, at(w), z)] for z in (z0, z1)], 'frame'), .16, 2))
    if w > 20:
        # lower hatch in blue paint with pull slot, hazard tab and warning light
        h = plate('h', R(2.9, 4.7, w-5.7, 33.3, 1.1), 5.0, 5.85, 'paint', .15); cut(h, plate('c', R(4.6, 27.6, w-7.4, 30, .5), 5.45, 7, 'dark', taper=-.15), plate('c', R(4.4, 7, 8.6, 22, 1), 5.4, 7, 'dark', taper=-.2)); P.append(bevel(h, .17, 2))
        P.append(bevel(plate('hz', R(10.6, 7.2, w-7.4, 11, .3), 5.7, 6.0, 'accent'), .07, 1)); P.append(bevel(cyl('hd', (5.75, at(6.5), 9), (0, 0, 1), .5, 11, 12, 'steel'), .1, 1))
        # upper pressed cover with vents
        u = plate('u', R(4.1, 77.7, w-6.7, 103.3, 1.4), 5.1, 5.9, 'paint', .15); cut(u, *[plate('c', R(7, 97-k*2.1, w-12, 98-k*2.1, .3), 5.4, 7, 'dark') for k in range(4)], plate('c', R(6.6, 80, w-9, 87.4, .8), 5.6, 7, taper=-.2)); P.append(bevel(u, .17, 2))
        P.append(bevel(plate('u2', R(7.6, 81, w-10, 86.4, .5), 5.4, 5.85, 'steel', .1), .1, 1))
        # screen housing round the panel the game draws (z 60..72.2, 39.8..53.3 across)
        f = plate('scr', rect(37.7, 57.9, 55.5, 74.3, 1.4), 5.2, 6.9, 'dark', .5); cut(f, plate('c', rect(39.7, 59.9, 53.4, 72.3, .2), 6.35, 8, 'dark')); P.append(bevel(f, .18, 2))
        for y, z in ((38.6, 58.8), (54.6, 58.8), (38.6, 73.4), (54.6, 73.4)): P.append(bolt((6.72, y, z), X, .26, .16, kind='sock'))
        P.append(hose('cb', [(5.4, 46.6, 74.2), (6.2, 46.6, 76.2), (6.35, 47.4, 80), (6.2, 48.9, 92), (6.2, 49.2, 104), (5.6, 49.2, 107)], .42, 'rubber', 10, 6)); P.append(bevel(plate('cl', rect(48, 95, 50.2, 96.4, .2), 5.7, 6.75, 'steel'), .1, 1))
        for t in (3, 11, 19, 25): P.append(bolt((5.96, at(t), 46.2), X, .5, .32))
        for k in range(2): P.append(bevel(plate('pl', R(5+k*11, 41, 13+k*11, 43.8, .4), 5.8, 6.25, 'steel', .12), .1, 1))
    else:
        l = plate('l', R(2.6, 5.7, w-5, 33.3, .8), 5.0, 5.85, 'paint', .15); cut(l, *[plate('c', R(4, 9+k*2, w-6.4, 10+k*2, .3), 5.4, 7, 'dark') for k in range(5)]); P.append(bevel(l, .15, 2))
        m = plate('m', R(2.6, 57.7, w-5, 76.3, .8), 4.95, 5.8, 'dark', .15); cut(m, plate('c', R(3.8, 60, w-6.2, 68, .4), 5.4, 7)); P.append(bevel(m, .15, 2))
        for k in range(3): P.append(bevel(plate('sw', R(4.2, 60.6+k*2.4, w-6.6, 62.2+k*2.4, .2), 5.2, 5.72, 'steel' if k else 'accent', .1), .09, 1))
        # lamp housing for the lock light the game switches between red and green (z 81.6..88.6)
        P.append(bevel(plate('ll', R(2.2, 80.5, w-4.2, 89.9, .5), 5.2, 5.95, 'dark', .1), .1, 1)); P.append(bevel(cyl('pp', (5.7, at(w-2.4), .4), (0, 0, 1), .5, 106, 10, 'dark'), .05, 1))
        for z in (18, 48, 70, 98): P.append(bevel(plate('pc', R(w-3.4, z, w-1.2, z+1.6, .2), 4.6, 6.4, 'steel'), .12, 1))
        for z in (46.2, 41.6, 94, 103): P.append(bolt((5.96, at(4), z), X, .45, .3))
    P.append(bevel(plate('seal', rect(at(0)-.25, 0, at(0)+.25, 112), 1.95, 2.35, 'rubber'), .08, 1))

def frame(gui=True):
    P = []; jamb(P, 32, 64, 1, True) if gui else jamb(P, 32, 48, 1, False); jamb(P, -48, -32, -1, False)
    # header with the lit sign box (x 116..124.5 high)
    hd = plate('hd', rect(-32, 112, 32, 128), 0, 6, 'frame'); C = [plate('c', rect(-15.6, 114.4, 15, 126.1, .8), 5.0, 7, taper=-.2)]
    for s in (-1, 1): C += [plate('c', rect(*sorted((s*18.4, s*29.6))[:1], 115, sorted((s*18.4, s*29.6))[1], 125.4, 1), 5.4, 7, taper=-.2)]
    C += [plate('c', rect(-20, 111, 20, 112.7), 2.8, 5, taper=0)]; cut(hd, *C); P.append(bevel(hd, .2, 2, 38))
    f = plate('lf', rect(-15, 115, 14.4, 125.5, .6), 4.8, 6.35, 'dark', .3); cut(f, plate('c', rect(-13.9, 116.1, 13.3, 124.4, .3), 5.2, 8, 'dark')); P.append(bevel(f, .16, 2))
    for z in (118.2, 122.3): P.append(bevel(cyl('tube', (5.5, -13.5, z), (0, 1, 0), 1.25, 26.4, 16, 'lamp'), .1, 1))
    for k in range(6): P.append(bevel(plate('bar', rect(-11.9+k*4.5, 115.8, -11.3+k*4.5, 124.7), 5.9, 6.4, 'steel'), .07, 1))
    for s in (-1, 1):
        a, b = sorted((s*19.1, s*28.9)); v = plate('v', rect(a, 115.7, b, 124.7, .6), 5.0, 5.8, 'paint', .1); cut(v, *[plate('c', rect(a+1.4, 117.2+k*1.6, b-1.4, 117.9+k*1.6), 5.3, 7, 'dark') for k in range(4)]); P.append(bevel(v, .13, 2))
        for z in (114, 126.6): P.append(bolt((5.96, s*24, z), X, .42, .28))
    o = join('mcitydoorframegui' if gui else 'mcitydoorframe', P); hi = 63.99 if gui else 47.99
    drop_faces(o, lambda c, m: c.x < .01 and m.x < -.9 or c.y > hi and m.y > .9 or c.y < -47.99 and m.y < -.9 or c.z > 127.99 and m.z > .9 or c.z < .01 and m.z < -.9 or abs(abs(c.y)-32) < .02 and c.z > 112.05 and abs(m.y) > .9); return o
