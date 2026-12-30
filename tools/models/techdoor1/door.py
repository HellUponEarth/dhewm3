# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# New tech door (models/mapobjects/doors/techdoor1): frame, door leaf and latch, same size as the original.
# Only the +x side is modelled; finish() mirrors it.
import os, sys; sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from kit import *
X = (1, 0, 0)

def frame():
    P = []
    outer = [(-44, 0), (-44, 34), (-44, 45), (-44, 53), (-44, 64), (-44, 108), (-32, 120), (32, 120), (44, 108), (44, 0)]
    i16 = [(-32, 0), (-32, 30), (-40, 38), (-40, 58), (-32, 66), (-32, 106), (-22, 116), (30, 116), (40, 106), (40, 0)]
    i10 = [(-28, 0), (-28, 32), (-36, 40), (-36, 56), (-28, 64), (-28, 104), (-20, 112), (28, 112), (36, 104), (36, 0)]
    # shell: a horseshoe swept outer face -> front lip -> slope -> throat -> pocket lip
    bm = bmesh.new(); n = 10
    prof = [[(3, y, z) for y, z in outer], [(16, y, z) for y, z in outer], [(16, y, z) for y, z in i16], [(10, y, z) for y, z in i10], [(3, y, z) for y, z in i10]]
    v = [[bm.verts.new(p) for p in r] for r in prof]
    for k in range(5):
        a, b = v[k], v[(k+1) % 5]
        for i in range(n-1): bm.faces.new((a[i], a[i+1], b[i+1], b[i]))
    bm.faces.new([v[k][0] for k in range(5)]); bm.faces.new([v[k][-1] for k in range(5)])
    sh = obj('shell', bm, 'frame')
    C = []
    # panel seams round the lip, slope and throat
    for z in (22.5, 77, 95):  # right jamb
        C.append(plate('c', rect(35, z-.18, 45, z+.18), 9.4, 17)); C.append(plate('c', rect(35.55, z-.18, 37, z+.18), 2, 12))
    for z in (71, 92, 18):  # left throat
        C.append(plate('c', rect(-29, z-.18, -27.45, z+.18), 2, 11)); C.append(plate('c', rect(-32.5, z-.18, -27, z+.18), 9.4, 14.8))
    for y in (-15.5, 23): C.append(plate('c', rect(y-.18, 111, y+.18, 117), 9.4, 17)); C.append(plate('c', rect(y-.18, 111, y+.18, 112.5), 2, 11))
    # long recess in the throat, both jambs
    for z0, z1 in ((74, 90), (24.5, 30), (4, 15.5)): C.append(loft('c', [[(4.6, -27.9, z0), (8.6, -27.9, z0), (8.6, -27.9, z1), (4.6, -27.9, z1)], [(5, -28.9, z0+.4), (8.2, -28.9, z0+.4), (8.2, -28.9, z1-.4), (5, -28.9, z1-.4)]]))
    for z0, z1 in ((26, 60), (64, 74), (80, 92), (4, 19)): C.append(loft('c', [[(4.4, 35.9, z0), (8.4, 35.9, z0), (8.4, 35.9, z1), (4.4, 35.9, z1)], [(4.8, 36.9, z0+.4), (8, 36.9, z0+.4), (8, 36.9, z1-.4), (4.8, 36.9, z1-.4)]]))
    # recesses for the two control panels and the grip on the left jamb
    up = [(-43, 68.5), (-37.5, 68.5), (-33, 74), (-33, 104.5), (-34.5, 106), (-43, 106)]
    lo = [(-43, 1.5), (-33, 1.5), (-33, 27), (-38, 33.5), (-43, 33.5)]
    C += [plate('c', inset(up, 1.0), 14.6, 17, taper=-1.0), plate('c', inset(lo, 1.0), 14.6, 17, taper=-1.0)]
    bevel(sh, .4, 3); cut(sh, *C); bevel(sh, .16, 2, 38)
    P.append(sh)
    # upper control panel: bezel, sub modules, vent, screen, keys
    pn = plate('up', inset(up, .35), 14.4, 15.7, 'dark', .15)
    cut(pn, plate('c', rect(-41.6, 98, -34.6, 103.6, .5), 15.1, 17), plate('c', rect(-40.6, 74.5, -35.6, 86.5, .7), 14.9, 17), plate('c', rect(-41.6, 88.3, -34.6, 96.3, .4), 15.2, 17), plate('c', rect(-41.7, 70, -38.2, 73, .3), 15.3, 17))
    P.append(bevel(pn, .13, 2))
    for i in range(5):  # louvres
        l = plate('lou', rect(-41.1, 98.6+i*.95, -35.1, 99.1+i*.95), 14.9, 15.6, 'steel'); P.append(bevel(l, .08, 1))
    P.append(bevel(plate('scr', rect(-40.2, 75, -36, 80.4, .4), 14.6, 15.15, 'screen'), .08, 1))
    b = plate('keyb', rect(-40.2, 81, -36, 86, .4), 14.6, 15.3, 'steel'); P.append(bevel(b, .1, 2))
    for r in range(3):
        for c in range(3): P.append(bevel(plate('k', rect(-39.6+c*1.1, 81.8+r*1.2, -38.8+c*1.1, 82.65+r*1.2), 15.2, 15.6, 'accent' if (r, c) == (0, 2) else 'rubber'), .07, 1))
    for c in range(3):  # breakers
        P.append(bevel(plate('br', rect(-41.1+c*2.2, 89, -39.4+c*2.2, 95.6, .2), 14.9, 15.55, 'steel'), .1, 1))
        P.append(bevel(plate('bt', rect(-40.7+c*2.2, 91.6 if c != 1 else 92.8, -39.8+c*2.2, 93 if c != 1 else 94.2), 15.4, 16.25, 'accent' if c == 1 else 'rubber', .12), .08, 2))
    P.append(bevel(plate('tag', rect(-41.4, 70.3, -38.5, 72.7, .2), 15, 15.45, 'steel'), .06, 1))
    for p in ((-42.1, 105.1), (-34.6, 105), (-42.1, 69.3), (-33.9, 87.4), (-42.1, 87.4)): P.append(bolt((15.65, *p), X, .33, .22, kind='sock'))
    # lower panel: access hatch with hinges and handle
    pl = plate('lo', inset(lo, .35), 14.4, 15.6, 'dark', .15)
    cut(pl, plate('c', rect(-41.6, 4, -34.4, 18.5, .8), 15, 17), plate('c', [(-41.6, 20.5), (-34.4, 20.5), (-34.4, 26), (-38.3, 31.3), (-41.6, 31.3)], 15.05, 17)); P.append(bevel(pl, .13, 2))
    h = plate('hatch', rect(-41.2, 4.4, -34.8, 18.1, .7), 14.8, 15.75, 'frame', .12); cut(h, plate('c', rect(-39.8, 8.2, -36.2, 13.2, .5), 15.35, 17, taper=-.3)); P.append(bevel(h, .13, 2))
    P.append(bevel(plate('hl', rect(-38.9, 9.6, -37.1, 11.8, .2), 15.2, 15.95, 'steel', .15), .1, 2))
    for y in (-40, -36.6): P.append(bevel(cyl('hinge', (15.65, y-.7, 18.6), (0, 1, 0), .42, 1.4, 12), .06, 1))
    for y, z in ((-40.6, 5.3), (-35.4, 5.3), (-40.6, 16.2), (-35.4, 16.2)): P.append(bolt((15.72, y, z), X, .3, .2, kind='sock'))
    for i in range(6): P.append(bevel(plate('lv', rect(-41.1, 21.2+i*.75, -35, 21.6+i*.75), 14.9, 15.5, 'steel'), .07, 1))
    P.append(bevel(plate('lbl', [(-41, 26.4), (-35.4, 26.4), (-38.5, 30.7), (-41, 30.7)], 14.9, 15.35, 'accent'), .08, 1))
    # grip in the latch bay (y -44..-40, z 38..58) with two pads
    for z in (40, 54.4): P.append(bevel(plate('gp', rect(-43.7, z, -40.6, z+1.8, .3), 15, 17.1, 'steel'), .15, 2))
    P.append(bevel(cyl('grip', (16.75, -42.2, 40.4), (0, 0, 1), .8, 15.4, 16, 'rubber'), .15, 2))
    for i in range(9): P.append(bevel(cyl('ring', (16.75, -42.2, 43+i*1.2), (0, 0, 1), .92, .55, 16, 'rubber'), .12, 1))
    # right jamb: clamps that wrap lip, slope and throat
    def clamp(z, h, big):
        t = .75 if big else .5
        pr = [(16, 43.7), (16+t, 43.5), (16+t, 40-.2), (10.2, 36-t), (8.6 if big else 9.2, 36-t), (8.6 if big else 9.2, 36.6), (10, 36.6), (15.6, 40.4)]
        c = loft('cl', [[(x, y, z) for x, y in pr], [(x, y, z+h) for x, y in pr]], 'frame' if big else 'steel')
        if big:
            d = Vector((6, 4, 0)).normalized(); nr = Vector((-4, 6, 0)).normalized()  # slope direction / into the wall
            m = Vector((13, 38, z+h/2)) - nr*t
            q = [m+d*a+Vector((0, 0, b)) for a, b in ((-2, -1.6), (2, -1.6), (2, 1.6), (-2, 1.6))]
            cut(c, loft('c', [[p-nr*.5 for p in q], [p+nr*.45 for p in q]]))
            P.append(bolt(m+nr*.42, -nr, .8, .55))
        return bevel(c, .16, 2)
    for z, h, b in ((67.6, 6.2, 1), (25.6, 6.2, 1), (82.6, 2.2, 0), (13.6, 2.2, 0), (98, 2.2, 0)): P.append(clamp(z, h, b))
    # pipe run up the right slope, held by the clamps
    P.append(bevel(cyl('pipe', (9.1, 34.95, .3), (0, 0, 1), .6, 98, 14, 'dark'), .05, 1))
    for z in (20, 47, 63, 91): P.append(bevel(cyl('coup', (9.1, 34.95, z), (0, 0, 1), .85, 1.8, 14, 'steel'), .12, 2))
    P.append(hose('ell', [(9.1, 34.95, 98), (9.1, 34.2, 101.6), (9.1, 30, 107), (9.1, 25.8, 111), (9.1, 24, 111)], .6, 'dark', 12, 5))
    # bolts on lip
    for z in (6, 45, 60, 90, 104): P.append(bolt((15.95, 42, z), X, .5, .4))
    for y in (-26, 27): P.append(bolt((15.95, y, 118), X, .5, .4))
    # corner gussets top left/right on the lip
    for s, y0 in ((1, 43.2), (-1, -43.2)):
        g = [(y0, 98 if s > 0 else 107.2), (y0, 107.7), (y0-s*11.4, 119.1), (y0-s*14.5, 119.1), (y0-s*14.5, 117.2 if s > 0 else 116.8), (y0-s*2.2, 105.5 if s > 0 else 107)]
        if s > 0: P.append(bevel(plate('gus', g, 15.8, 16.5, 'frame', .1), .14, 2))
    # header lamp on the slope: housing, cage, tube
    A = Vector((16, 0, 116)); u = Vector((10-16, 0, 112-116)).normalized(); nrm = Vector((u.z, 0, -u.x)); nrm = -nrm if nrm.z > 0 else nrm
    def on(a, y, h): return A + u*a + nrm*h + Vector((0, y, 0))
    def box(n, a0, a1, y0, y1, h0, h1, mat, t=.0): return loft(n, [[on(a0, y0, h0), on(a1, y0, h0), on(a1, y1, h0), on(a0, y1, h0)], [on(a0+t, y0+t, h1), on(a1-t, y0+t, h1), on(a1-t, y1-t, h1), on(a0+t, y1-t, h1)]], mat)
    hs = box('lampbox', .2, 7, -13, 20.6, -.3, 1.5, 'dark', .35); cut(hs, box('c', 1.7, 5.5, -7, 14.6, .2, 3, 'dark')); P.append(bevel(hs, .16, 2))
    P.append(bevel(cyl('tube', on(3.6, -6.6, .95), (0, 1, 0), .8, 20.8, 14, 'lamp'), .1, 1))
    for y in (-11.7, 16.4): P.append(bevel(box('lampcap', .9, 6.3, y, y+2.9, 1.2, 2.1, 'steel', .2), .14, 2))
    for i in range(6): P.append(bevel(box('rib', 1.3, 5.9, -5+i*3.45, -4.6+i*3.45, 1.35, 1.9, 'steel'), .08, 1))
    # conduit from lamp to the left control panel
    P.append(hose('cable', [on(3.5, -12.8, .7), on(3.4, -16.5, .8), (13.2, -23.6, 110.2), (13.3, -29.2, 102), (13.6, -29.6, 96), (13.5, -29.5, 89), (13.1, -30.0, 85.6), (12.6, -31.6, 83.9)], .42, 'rubber', 10, 6))
    for z in (100.5, 93): P.append(bevel(loft('clip', [[(12.4, -28.9, z), (14.9, -30.7, z), (14.5, -29.0, z), (13.3, -28.4, z)], [(12.4, -28.9, z+1), (14.9, -30.7, z+1), (14.5, -29.0, z+1), (13.3, -28.4, z+1)]], 'steel'), .1, 1))
    P.append(bevel(cyl('gland', (12.7, -31.0, 84.3), (.45, .85, .55), .85, 1.5, 12, 'steel'), .12, 2))
    # threshold: tread plate with studs
    sp = loft('sill', [[(-.0, -28, -.5), (10.6, -28, -.5), (10.6, 36, -.5), (0, 36, -.5)], [(0, -28, .12), (10, -28, .12), (10, 36, .12), (0, 36, .12)]], 'dark'); P.append(sp)
    tp = loft('tread', [[(3.4, -24, .0), (9.2, -24, 0), (9.2, 32, 0), (3.4, 32, 0)], [(3.7, -23.7, .4), (8.9, -23.7, .4), (8.9, 31.7, .4), (3.7, 31.7, .4)]], 'steel'); P.append(bevel(tp, .12, 2))
    for i in range(26):
        for r in range(2): P.append(bevel(cyl('stud', (5+r*2.6, -22+i*2.12+r*1.06, .35), (0, 0, 1), .5, .3, 10, 'steel', .36), .06, 1))
    P.append(plate('guide', rect(-28, -.4, 44, .3), 2.9, 3.2, 'steel'))
    # rubber seal where the leaf slides out
    P.append(bevel(loft('seal', [[(3.3, 35.7, 0), (3.3, 36.6, 0), (2.95, 36.6, 0), (2.95, 35.5, 0)], [(3.3, 35.7, 104), (3.3, 36.6, 104), (2.95, 36.6, 104), (2.95, 35.5, 104)]], 'rubber'), .06, 1))
    o = join('techdr1frame', P)
    drop_faces(o, lambda c, m: (c.y < -43.99 and m.y < -.9) or (c.y > 43.99 and m.y > .9) or (c.z > 119.99 and m.z > .9) or (c.z < .001 and m.z < -.5) or (abs(c.y)+c.z > 151.9 and c.x < 15.9 and abs(m.x) < .1 and m.z > .5) or (c.x < .01 and m.x < -.9) or (c.x < 3.01 and m.x < -.9 and max(abs(c.y-4)-32, c.z-104) > 1.2))
    return o

LEAF = [(-28.6, 0), (-28.6, 32.5), (-19.1, 40.5), (-19.1, 56), (-28.6, 64), (-28.6, 112), (44, 112), (44, 0)]
def leaf():
    P = []
    b = bevel(plate('body', LEAF, 0, 2.05, 'frame'), .3, 2)
    pan = [(-23, 9.5), (-23, 31), (-12.2, 38.6), (-12.2, 58.4), (-23, 66.5), (-23, 101), (-17, 107), (24.6, 107), (30.6, 101), (30.6, 11), (25, 5.4), (-19, 5.4)]
    C = [plate('c', pan, 1.0, 3, taper=-.55)]
    for z in (28, 84): C.append(plate('c', rect(33.5, z-.18, 45, z+.18), 1.65, 3))
    C += [plate('c', [(-29, 33.6), (-19.9, 41.2), (-19.9, 41.7), (-29, 34.1)], 1.7, 3), plate('c', [(-29, 63.0), (-19.9, 55.4), (-19.9, 54.9), (-29, 62.5)], 1.7, 3)]
    C += [plate('c', rect(33, 3.4, 43, 9.4, .7), 1.2, 3, taper=-.3), plate('c', rect(33, 101, 43, 108.6, .7), 1.2, 3, taper=-.3)]
    cut(b, *C); P.append(bevel(b, .18, 2, 38))
    # painted panel, in the tray with a shadow gap; split in three
    def part(z0, z1):
        p = plate('pan', inset(pan, .45), .8, 2.45, 'paint', .0)
        return cut(p, plate('i', rect(-40, z0, 60, z1), 0, 5), op='INTERSECT')
    p1, p2, p3 = part(0, 35.6), part(35.95, 61.05), part(61.4, 120)
    cut(p1, plate('c', rect(-6, 21.5, 17, 31, 1.2), 1.7, 3, 'paint', taper=-.35), plate('c', rect(-1.4, 4, 12.6, 18, 0), 1.5, 3, 'paint'))
    cut(p2, plate('c', rect(-11, 41.6, -8.8, 55.4, .6), 1.3, 3, 'paint', taper=-.2), plate('c', rect(-5, 43.6, 26.6, 53.4, 1.5), 2.0, 3, 'paint', taper=-.25))
    cut(p3, plate('c', rect(-9.6, 69.4, 20.1, 86.6, 1.2), 1.5, 3, 'paint', taper=-.3), plate('c', rect(-1.4, 94, 12.6, 110, 0), 1.5, 3, 'paint'))
    P += [bevel(p, .2, 2) for p in (p1, p2, p3)]
    # raised armour plate with stamped ribs
    r = plate('arm', rect(-8.6, 70.4, 19.1, 85.6, 1.0), 1.3, 2.55, 'paint', .15)
    cut(r, *[plate('c', rect(-6+i*6, 73, -2.2+i*6, 83, .5), 1.9, 3, 'dark', taper=-.25) for i in range(4)]); P.append(bevel(r, .16, 2))
    r = plate('arm2', rect(-5.2, 22.3, 16.2, 30.2, .8), 1.4, 2.45, 'paint', .12); cut(r, *[plate('c', rect(-3.6+i*3.1, 24, -2+i*3.1, 28.5, .4), 1.8, 3, 'dark') for i in range(6)]); P.append(bevel(r, .13, 2))
    # lock blocks top and bottom
    for z0, z1, s in ((95, 109.6, 1), (4.2, 17, -1)):
        k = plate('lock', rect(-.6, z0, 11.8, z1, .6), 1.2, 2.35, 'dark', .12)
        zc = z0+3 if s > 0 else z1-3
        cut(k, plate('c', rect(1.4, zc-1.6, 9.8, zc+1.6, .5), 1.8, 3)); P.append(bevel(k, .14, 2))
        P.append(bevel(plate('lt', rect(2, zc-1.1, 9.2, zc+1.1, .3), 1.6, 2.5, 'steel', .15), .12, 2))
        zb = (z1-3.4) if s > 0 else z0+3.4
        P.append(bevel(cyl('pin', (1.95, 1.2, zb), (0, 1, 0), .75, 8.8, 14, 'steel'), .12, 2))
        for y in (.6, 9.4): P.append(bevel(plate('ear', rect(y, zb-1.2, y+1.2, zb+1.2, .3), 1.4, 2.72, 'dark'), .12, 2))
        for y in (.4, 10.8): P.append(bolt((2.3, y, zc), X, .32, .2, kind='sock'))
    # bolts over the middle band
    for y in (-2, 8.5, 19, 24.6):
        for z in (40, 57): P.append(bolt((2.4, y, z), X, .55, .3))
    # grab slot insert, corner ribs, edge cleats
    P.append(bevel(plate('slot', rect(-10.6, 42.2, -9.2, 54.8, .4), 1.1, 1.75, 'rubber'), .1, 1))
    for y, z, a in ((-17.4, 97, -45), (25, 97, 45), (-17.4, 14.6, 45), (25, 14.6, -45)):
        M = Matrix.Translation((0, y, z)) @ Matrix.Rotation(math.radians(a), 4, 'X')
        P += moved([bevel(plate('rib', rect(-3, -.55, 3, .55, .3), 2.2, 2.75, 'paint', .2), .12, 2)], M)
    for z in (92, 20): 
        for y in (-21.7, 28.0): P.append(bevel(plate('cleat', rect(y, z-5, y+1.3, z+5, .3), 1.9, 2.7, 'steel', .15), .1, 2))
    # exposed edge strip and rails at the sliding side
    for z0, z1 in ((31, 81), (12, 25), (87, 98.5)): P.append(bevel(plate('st', rect(34.4, z0, 41.8, z1, .8), 1.8, 2.4, 'frame', .15), .15, 2))
    for z in (.9, 109.9): P.append(bevel(plate('rail', rect(12, z, 44, z+1.3), 1.8, 2.7, 'steel'), .12, 2))
    for z in (5, 7.6, 103.4, 106): P.append(bevel(plate('hz', rect(34, z-.4, 42, z+.4), 1.2, 1.9, 'steel'), .1, 1))
    # chevron pointing at the latch
    P.append(bevel(plate('chev', [(-16.6, 48.3), (-14.2, 45.6), (-14.2, 47.3), (-13.2, 47.3), (-13.2, 49.3), (-14.2, 49.3), (-14.2, 51)], 1.9, 2.4, 'steel', .08), .08, 1))
    # leading edge: rubber gasket all along the latch side
    e = [(-28.75, .6), (-28.75, 32.6), (-19.25, 40.6), (-19.25, 55.9), (-28.75, 63.9), (-28.75, 111.4)]
    P.append(loft('gas', [[(0, y-.05, z) for y, z in (p, q)] + [(.9, y, z) for y, z in (q, p)] for p, q in ()] or [[(0, -28.85, .5), (1, -28.7, .5), (1, -28.3, .5), (0, -28.3, .5)], [(0, -28.85, 32.4), (1, -28.7, 32.4), (1, -28.3, 32.4), (0, -28.3, 32.4)]], 'rubber'))
    P.append(loft('gas', [[(0, -28.85, 64.2), (1, -28.7, 64.2), (1, -28.3, 64.2), (0, -28.3, 64.2)], [(0, -28.85, 111.5), (1, -28.7, 111.5), (1, -28.3, 111.5), (0, -28.3, 111.5)]], 'rubber'))
    o = join('techdr1rt', P); drop_faces(o, lambda c, m: c.x < .01 and m.x < -.9); return o

LATCH = [(-44, 32.5), (-28.6, 32.5), (-19.1, 40.5), (-19.1, 56), (-28.6, 64), (-44, 64)]
def latch():
    P = []
    b = plate('body', LATCH, 0, 1.9, 'dark')
    hx = [(-41, 38.5), (-37, 35), (-29.6, 35), (-21.6, 41.7), (-21.6, 54.8), (-29.6, 61.5), (-37, 61.5), (-41, 58)]
    cut(b, plate('c', hx, .9, 3, taper=-.6)); P.append(bevel(b, .2, 2))
    r = plate('rot', inset(hx, 1.4), .7, 2.1, 'frame', .25)
    cut(r, plate('c', [(-24.2, 43.3), (-24.2, 53.2), (-31, 48.3)], 1.6, 3), cyl('c', (1.4, -35, 48.3), X, 3.6, 2, 32), plate('c', rect(-32, 37.6, -28.4, 39.4, .4), 1.6, 3), plate('c', rect(-32, 57.1, -28.4, 58.9, .4), 1.6, 3)); P.append(bevel(r, .16, 2))
    P.append(bevel(plate('arr', inset([(-24.2, 43.3), (-24.2, 53.2), (-31, 48.3)], .35), 1.4, 2.0, 'steel'), .1, 2))
    for rr, h, m in ((3.1, 2.15, 'dark'), (2.2, 2.45, 'steel'), (.9, 2.7, 'dark')):
        P.append(bevel(cyl('hub', (1.2, -35, 48.3), X, rr, h-1.2, 28, m), .12, 2))
    for i in range(6):
        a = math.radians(30+60*i); P.append(bolt((2.1, -35+2.65*math.cos(a), 48.3+2.65*math.sin(a)), X, .25, .15, kind='sock'))
    for z in (43.5, 53.1): P += [bevel(cyl('ram', (1.95, -33, z), (0, 1, 0), .5, 7.4, 12, 'steel'), .06, 1), bevel(cyl('ramb', (1.95, -32, z), (0, 1, 0), .72, 3.6, 12, 'dark'), .12, 2)]
    for y, z in ((-38.4, 38.6), (-38.4, 58), (-29.8, 36.9), (-29.8, 59.6), (-23.4, 42.6), (-23.4, 53.9)): P.append(bolt((2.0, y, z), X, .42, .28))
    o = join('techdr1lft', P); drop_faces(o, lambda c, m: c.x < .01 and m.x < -.9); return o
def build():
    reset(); return [frame(), leaf(), latch()]
