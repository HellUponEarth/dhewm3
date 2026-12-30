# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Things that stand around in workshops and labs: vent hood, clamp, bracket, scanner eye, storage box, lamps, conference table, binder, digging tools, electron microscope."""
from teleporter import *

TO_X = Matrix(((0, 0, 1, 0), (1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 0, 1)))   # z becomes x, x becomes y, y becomes z
OY = Vector((0, 1, 0))

def vent_hood():
    """square duct that ends in a slanting mouth towards +y"""
    S = lambda yb, zb, yt, zt, w, r, n=6: [(x, yb+(yt-yb)*(t+32)/64, zb+(zt-zb)*(t+32)/64) for x, t in rr(-w, -32, w, 32, r, n)]
    o = loft('duct', [S(-33.6, -32, -33.6, 32, 15.8, 6), S(15.6, -32, 9.6, 32, 15.8, 6), S(19.4, -31, 33, 13.4, 15.8, 6)], 'paint'); cut(o, loft('mouth', [S(8, -24.6, 8, 21.4, 11.2, 2), S(18, -25.4, 30, 10, 11.2, 2), S(33, -27, 45, 6, 11.2, 2)], 'dark')); P = [bevel(o, .5, 3, 30)]
    n = Vector((0, 44.4, -13.6)).normalized(); f = Matrix.Translation((0, 26.2, -8.8)) @ Matrix(((-1, 0, 0, 0), (0, .306, n.y, 0), (0, .952, n.z, 0), (0, 0, 0, 1)))   # x to the left, y up along the mouth, z out of it
    e = H(rr(-15.4, -22.4, 15.4, 22.6, 5.4), -.6, 1.2, 'frame', 0); cut(e, H(rr(-11.4, -18, 11.4, 18, 2), -9, 9, 'dark', 0)); I = [bevel(e, .4, 3, 30)]+[bolt((x, y, 1.2), Z, .8, .5) for x in (-13.4, 13.4) for y in (-14, 0, 14)]+[bolt((x, y, 1.2), Z, .8, .5) for x in (-6, 6) for y in (-20.2, 20.4)]
    I += [tube('wire', [(x, -18.4, -1.6), (x, 18.4, -1.6)], .28, 'steel', 1, 8) for x in np.arange(-10, 10.1, 2.5)]+[tube('wire', [(-11.6, y, -1.2), (11.6, y, -1.2)], .28, 'steel', 1, 8) for y in np.arange(-15, 15.1, 5)]; P += moved(I, f)
    for y in (-33.4, -8.2):   # flanges
        g = F(rr(-17, -33.2, 17, 33.2, 6.6), y, y+1.7, 'frame', 0); cut(g, F(rr(-15, -31.2, 15, 31.2, 5.4), y-2 if y > -30 else y+.8, y+4, 'dark', 0)); P.append(bevel(g, .3, 2, 30))
    P += [disc((s*15.6, 4, -4), (s, 0, 0), 9.4, 1.4, 'frame', .4, 48) for s in (-1, 1)]+[disc((s*16.6, 4, -4), (s, 0, 0), 7, 1.1, 'steel', .4, 40) for s in (-1, 1)]+[bolt((s*17, 4+8.2*math.cos(a), -4+8.2*math.sin(a)), (s, 0, 0), .6, .35) for s in (-1, 1) for a in round_(8)]
    P += [bolt((s*17, -7.4, z), (s, 0, 0), .55, .35) for s in (-1, 1) for z in range(-24, 25, 12)]+[W(rr(-29, z, -13, z+2.6, 1.2), s*15.4 if s > 0 else -16.7, 16.7 if s > 0 else -15.4, 'frame', .35) for s in (-1, 1) for z in (-22, -16, -10)]+[B(-9, -30, 31.4, 9, -12, 33, 'frame', .4)]+[bolt((x, y, 33), Z, .55, .35) for x in (-7.4, 7.4) for y in (-28.4, -13.6)]
    return join('boxvent', flat(P))
VENT = [([(-33.6, -32.3), (17.3, -32.3), (33.4, 15), (10.3, 32.3), (-33.6, 32.3)], -16, 16)]

def clamp_shell():
    """quarter pipe along x: outside towards +y +z. It turns inside the trough of the chamber (radius 21), so nothing may stand out further"""
    A = lambda p, a, b, m, e=.25, s=3: moved([arc(p, a, b, m, e, s, 14)], TO_X); K = lambda r: 18.2+(r-18.4)*.66; R = lambda r0, r1, x0, x1: [(K(r0), x0), (K(r1), x0), (K(r1), x1), (K(r0), x1)]; P = A(R(19, 20.3, -57, 57), 0, 90, 'frame')
    for x0, x1 in ((-55.6, -29.6), (-18.6, 18.6), (29.6, 55.6)): P += A(R(20, 21, x0, x1), 4, 86, 'paint', .4)
    for x0, x1 in ((-28.6, -19.6), (19.6, 28.6)): P += A(R(20, 21.4, x0, x1), 0, 90, 'steel', .4)+A(R(21, 22, x0+2, x1-2), 26, 64, 'dark', .4)
    P += A(R(20.6, 21.8, -13, 13), 40, 52, 'dark', .4)+[q for x in (-50, 36) for q in A(R(20.6, 21.6, x, x+14), 12, 20, 'dark', .3)+A(R(20.6, 21.5, x, x+14), 56, 74, 'frame', .3)]+[q for x in range(-10, 11, 5) for q in A(R(21.4, 22.4, x-1.2, x+1.2), 41.6, 50.4, 'frame', .25)]
    P += A(R(18.4, 21.6, -57, -55.4), 0, 90, 'frame', .3)+A(R(18.4, 21.6, 55.4, 57), 0, 90, 'frame', .3)
    P += [bolt((x, 19.9*math.cos(a), 19.9*math.sin(a)), (0, math.cos(a), math.sin(a)), .55, .35, 'steel', 'socket') for x in (-54, -31.2, -17, 17, 31.2, 54) for a in np.radians((9, 81))]+[disc((x, 20.1*math.cos(a), 20.1*math.sin(a)), (0, math.cos(a), math.sin(a)), 1.5, .5, 'steel', .2, 6) for x in (-24.1, 24.1) for a in np.radians((14, 76))]
    return join('clamp', P)
CLAMP = [([(19*math.cos(a), 19*math.sin(a)) for a in np.radians((0, 30, 60, 90))]+[(20.6*math.cos(a), 20.6*math.sin(a)) for a in np.radians((90, 60, 30, 0))], -57, 57)]

def bracket():
    q = [(-20, 12), (12, -20), (20, -20), (20, 20), (-20, 20)]; o = F(ccw(q), -16, 16, 'paint', 0)
    pocket = [(-11, 14), (10.4, -7.4), (14, -7.4), (14, 14)]
    cut(o, F(ccw(pocket), -20, -13.4, 'dark', 0), F(ccw(pocket), 13.4, 20, 'dark', 0), W(rr(-11, -14, 11, 14, 2), 18.6, 30, 'dark', 0)); P = [bevel(o, .3, 2, 25)]
    for s in (-1, 1):
        y = lambda a, b: sorted((s*a, s*b)); P += [F(rr(1, 2, 11, 11, 1.2), *y(12.8, 14.6), 'frame', .35), F([(-7.4, 13), (-5, 13), (12.8, -5), (12.8, -7)], *y(13, 15.2), 'steel', .35)]+[bolt((a, s*16, b), (0, s, 0), .8, .5) for a, b in ((-16.6, 17), (17, 17), (17, -16.6), (-16.6, 13.4))]+[bolt((a, s*14.6, b), (0, s, 0), .5, .3, 'steel', 'socket') for a in (2.4, 9.6) for b in (3.4, 9.6)]
    P += [W(rr(-8, -10.6, 8, 10.6, 1.4), 18, 19.6, 'frame', .4)]+[W(rr(-6, z, 6, z+1.5, .7), 19.2, 20.2, 'dark', .25) for z in (-7, -3.6, -.2, 3.2, 6.6)]+[bolt((20, y, z), OX, 1.1, .7) for y in (-13.4, 13.4) for z in (-17, 17)]
    d = Matrix.Translation((-4, 0, -4)) @ Matrix.Rotation(math.radians(-135), 4, 'Y')   # sloping face, z out of it
    P += moved([H(rr(-19, -12.6, 19, 12.6, 2), -.8, 1, 'frame', .4), H(rr(-15, -8.8, 15, 8.8, 1.4), .6, 1.7, 'paint', .4)]+[bolt((x, y, 1), Z, .8, .5) for x in (-17, 17) for y in (-10.6, 10.6)], d)
    P += [H(rr(-16, s*8-4, 16, s*8+4, 1.4), 19.4, 20.5, 'frame', .3) for s in (-1, 1)]
    return join('bracket', flat(P))
BRACKET = [((12, -16, -20), (20, 16, 20)), ((-20, -16, 12), (12, 16, 20)), ((-4, -16, -4), (12, 16, 12))]

def eye_lid():
    """domed lid with a slot, built from rings round the slot: a boolean cut would leave creases in the dome"""
    n = 160; slot = [(math.cos(a), math.sin(a)) for a in round_(n)]; hole = [((7.3 if c > 0 else -7.3)*min(1, abs(c)*3)+1.1*c, -.8+1.2*max(-1, min(1, s*1.4))) for c, s in slot]; dome = lambda x, z: 22.5-.0205*(x*x+z*z)
    rows = [[(x, 20.2, z) for x, z in hole]]+[[(x+(9.85*c-x)*t, dome(x+(9.85*c-x)*t, z+(9.85*s-z)*t), z+(9.85*s-z)*t) for (x, z), (c, s) in zip(hole, slot)] for t in (0, .03, .15, .3, .5, .7, .88, 1)]+[[(9.85*c, 19.6, 9.85*s) for c, s in slot]]
    bm = bmesh.new(); V = [[bm.verts.new(p) for p in r] for r in rows]
    for a, b in zip(V, V[1:]):
        for i in range(n): bm.faces.new((a[i], a[i-1], b[i-1], b[i]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    if sum(f.normal.y for f in bm.faces) < 0: bmesh.ops.reverse_faces(bm, faces=bm.faces)
    return obj('lid', bm, 'paint')
def scanner_eye():
    """looks along +y"""
    b = lathe([(0, 0), (15.4, 0), (15.8, .5), (15.8, 14), (15.2, 15), (12.4, 18.6), (11.4, 19.6), (0, 20.4)][1:-1]+[(0.01, 20.2), (0.01, 0)], (0, 0, 0), OY, 'paint', .3, 80); P = [b]
    P += [lathe([(r0, h0), (r1, h0), (r1, h1), (r0, h1)], (0, 0, 0), OY, m, .25, 80) for r0, r1, h0, h1, m in ((15, 16.2, 1, 3, 'frame'), (15, 16.1, 5.6, 6.4, 'dark'), (15, 16.1, 12.6, 13.6, 'frame'))]+[lathe([(10.2, 19), (12, 18.4), (11.9, 19.8), (10.6, 20.8), (10.2, 20.6)], (0, 0, 0), OY, 'frame', .15, 80)]
    P += [eye_lid(), F(rr(-8.6, -2.2, 8.6, .6, 1.3), 19, 20.6, 'screen', 0), F(ccw([(-2.6, 5), (2.6, 5), (0, 2)]), 21, 22.5, 'accent', .12, 2)]
    P += [disc((x, 20.2, -1), OY, .8, .9, 'lamp', .2, 24) for x in (-5, 0, 5)]+[bolt((8.2*math.cos(a), 20.9, 8.2*math.sin(a)), (.2*math.cos(a), 1, .2*math.sin(a)), .36, .3, 'steel', 'socket') for a in np.radians((60, 120, 225, 315))]+[bolt((15.8*math.cos(a), 9.6, 15.8*math.sin(a)), (math.cos(a), 0, math.sin(a)), .55, .35, 'steel', 'socket') for a in round_(8, .39)]
    P += [moved([B(15.2, 7.6, -2.6, 16.2, 11.6, 2.6, 'dark', .3)], Matrix.Rotation(a, 4, 'Y')) for a in round_(4)]
    return join('eye', flat(P))
EYE = [([(0, -16), (15, -16), (22, -6), (22, 6), (15, 16), (0, 16)], -7, 7), ((-16, 0, -7), (-7, 15, 7)), ((7, 0, -7), (16, 15, 7)), ((-12, 0, -12), (12, 15, 12))]

def storage_box():
    """hangs from a hook at z 0"""
    oc = lambda w, c: ccw([(s*a, t*b) for s, t, a, b in ((1, -1, w, c), (1, 1, w, c), (1, 1, c, w), (-1, 1, c, w), (-1, 1, w, c), (-1, -1, w, c), (-1, -1, c, w), (1, -1, c, w))]); L = lambda rows, m, e: bevel(loft('b', [[(x, y, z) for x, y in oc(w, c)] for z, w, c in rows], m), e, 3, 25)
    P = [L([(-126.9, 24, 16), (-119.6, 31.4, 19.6), (-114, 31.4, 19.6)], 'dark', .9), L([(-115, 30.4, 19), (-51, 30.4, 19)], 'paint', .8), L([(-114.6, 31.6, 19.8), (-110.6, 31.6, 19.8)], 'steel', .5), L([(-55.4, 31.8, 20), (-49.6, 31.8, 20)], 'steel', .6), L([(-50, 31, 19.6), (-44, 31, 19.6), (-34, 26.4, 17.4)], 'frame', .9), L([(-34.6, 22, 14), (-32.4, 21.4, 13.6)], 'dark', .5)]
    for k in range(4):   # four sides and corners
        R = Matrix.Rotation(k*math.pi/2, 4, 'Z'); C = Matrix.Rotation(k*math.pi/2+math.pi/4, 4, 'Z'); w = (31+19.6)/math.sqrt(2)
        P += moved([W(rr(y-3, z-2.4, y+3, z+2.4, .8), 30, 31.4, 'dark', .3) for y in (-14.6, 14.6) for z in (-60, -106)]+[bolt((30.4, y, z), OX, .9, .5, 'steel', 'socket') for y in (-8.6, 8.6) for z in (-59.6, -106.4)]+[B(29.8, s*18.4-.8, -110, 31.2, s*18.4+.8, -56, 'frame', .3) for s in (-1, 1)]+[B(31, -7, -122, 32.4, 7, -117, 'steel', .5)]+[B(30.6, -9, -48.6, 32, 9, -45, 'dark', .4)], R)
        P += moved([B(w-1.8, -5, -108, w-.4, 5, -58, 'paint', .5), B(w-.8, -3.4, -64, w+.6, 3.4, -60, 'dark', .4), B(w-.8, -3.4, -106, w+.6, 3.4, -102, 'dark', .4), tube('bar', [(w-.6, 0, -74), (w+1.6, 0, -76), (w+1.6, 0, -90), (w-.6, 0, -92)], .8, 'steel', 1, 14)], C)
    # bail: two bolted legs, an arch and the crossbar
    arch = [(-33.4, -51), (-33.4, -33.6), (-27, -22.6), (-15, -11.8), (-5, -10.6), (-5, -1), (5, -1), (5, -10.6), (15, -11.8), (27, -22.6), (33.4, -33.6), (33.4, -51), (28.4, -51), (28.4, -34.6), (24, -26.6), (12, -17), (-12, -17), (-24, -26.6), (-28.4, -34.6), (-28.4, -51)]
    b = W(ccw(arch), -5.6, 5.6, 'lamp', 0); P += [bevel(b, .7, 3, 25)]+[W(ccw([(s*17, -14.6), (s*26.4, -23.4), (s*24.6, -25), (s*15.6, -16.4)]), -6.2, 6.2, 'dark', .3) for s in (-1, 1)]+[F(rr(-3, -42, 3, -35.6, .8), *sorted((s*32.6, s*34.2)), 'dark', .3) for s in (-1, 1)]+[bolt((x, s*33.4, z), (0, s, 0), .9, .6) for s in (-1, 1) for x in (-3.4, 3.4) for z in (-48.4, -44.6)]
    P += [disc((-12, 0, 0), OX, 3.9, 24, 'dark', .5, 40)]+[lathe([(3.6, x), (4.3, x), (4.3, x+1.4), (3.6, x+1.4)], (0, 0, 0), OX, 'steel', .2, 40) for x in (-10.4, 9)]+[disc((x, 0, 0), OX, 2, 25.2/2, 'steel', .3, 6) for x in (-12.6, 0)]
    return join('storage', flat(P))
STORAGE = [('column', [(-32, -20), (-20, -32), (20, -32), (32, -20), (32, 20), (20, 32), (-20, 32), (-32, 20)], -120, -44), ('column', [(-25, -17), (-17, -25), (17, -25), (25, -17), (25, 17), (17, 25), (-17, 25), (-25, 17)], -127.9, -120), ('column', [(-27, -18), (-18, -27), (18, -27), (27, -18), (27, 18), (18, 27), (-18, 27), (-27, 18)], -44, -33), ((-6, -32, -44), (6, 32, -12)), ((-12, -4, -12), (12, 4, 4))]

def jug_lamp():
    P = [lathe([(15.6, .4), (19, .2), (22.6, 4.4), (23.2, 6), (23.2, 34.4), (22.4, 37), (8, 43.8), (8, 41), (20, 34), (20, 5), (15.6, 3)], (0, 0, 0), Z, 'paint', .4, 72), lathe([(7.2, 42), (7.4, 49.4), (6.6, 50.2), (1, 50.2), (1, 42)], (0, 0, 0), Z, 'frame', .35, 48), lathe([(13.4, -.6), (16.4, -.6), (16.4, 1.4), (13.4, 1.4)], (0, 0, 0), Z, 'steel', .3, 72)]
    P += [lathe([(0.01, -1.8), (6, -1.5), (13.8, .2), (13.8, 1), (0.01, 1)], (0, 0, 0), Z, 'lamp', 0, 64), tube('cable', [(0, 0, 49), (0, 0, 177.9)], .95, 'rubber', 1, 12), lathe([(1, 49), (3, 49), (2.2, 55), (1, 57)], (0, 0, 0), Z, 'rubber', .2, 32)]
    P += [lathe([(22.8, z), (24, z), (24, z+1.7), (22.8, z+1.7)], (0, 0, 0), Z, 'frame', .3, 72) for z in (6.4, 33)]+polar_at([B(22.6, -.7, 7, 23.9, .7, 34, 'frame', .3), bolt((23.9, 0, 7.2), OX, .5, .3, 'steel', 'socket'), bolt((23.9, 0, 33.9), OX, .5, .3, 'steel', 'socket')], (0, 0, 0), range(0, 360, 45))+polar_at([B(22.4, -5, 19+k*3, 23.7, 5, 20.4+k*3, 'dark', .3) for k in range(4)], (0, 0, 0), (22.5, 112.5, 202.5, 292.5))
    P += polar_at([moved([B(10, -1.2, -.4, 20, 1.2, .8, 'frame', .3)], Matrix.Rotation(math.radians(25), 4, 'Y') @ Matrix.Translation((1.8, 0, 0)))[0]], (0, 0, 38.4+4.2), range(0, 360, 60))+polar_at([tube('guard', [(16, 0, .2), (12, 0, -1.4), (5, 0, -2.6), (0, 0, -2.7)], .3, 'steel', 1.2, 14)], (0, 0, 0), range(0, 360, 60))
    return join('juglamp', flat(P))
JUG = [('column', [(23*math.cos(a), 23*math.sin(a)) for a in round_(10)], 0, 37), ('column', [(8*math.cos(a), 8*math.sin(a)) for a in round_(8)], 37, 50)]
def jug_flare(): yield ('textures/sfx/flare_cv', (-1.1, 1.1, -3.4), (1.1, 1.1, -3.4), (1.1, -1.1, -3.4), (-1.1, -1.1, -3.4))

def conference_table():
    q = [(-67, -29), (-65, -31), (-30.5, -31), (-24.8, -25.2), (-7, -7.5), (67, -7.5), (67, 29), (65, 31), (-65, 31)]; o = H(ccw(q), 36.0, 37.4, 'frame', 0); P = [bevel(o, .3, 3, 25)]
    P += [H(ccw([(-61.6, -27), (-32, -27), (-9, -4), (3, -4), (3, 27), (-61.6, 27)]), 37, 38, 'paint', .28, 3), H(ccw([(4.2, -4), (62.6, -4), (62.6, 27), (4.2, 27)]), 37, 38, 'paint', .28, 3)]
    P += [H(ccw([(-52, -21), (-33.6, -21), (-19, -6.4), (-52, -6.4)]), 37.8, 38.12, 'screen', .1, 2), H(rr(-60.8, 9.4, 2.2, 10.6, .4), 37.9, 38.1, 'accent', .05, 1), H(rr(5, 9.4, 61.8, 10.6, .4), 37.9, 38.1, 'accent', .05, 1)]
    for x, y in ((-9.6, 0), (47, 12.6)): P += [H(rr(x, y, x+11, y+7, 1.6), 37.8, 38.35, 'dark', .18), H(rr(x+1, y+1, x+10, y+6, 1), 38.2, 38.6, 'steel', .18), H(rr(x+3.4, y+2, x+7.6, y+2.6, .2), 38.5, 38.7, 'dark', .05, 1)]
    P += [H(rr(x, y, x+2.6, y+2.6, .4), 37.8, 38.25, 'steel', .12, 2) for x in (-.6, 5.2) for y in (-1.6, 22.4)]+[bolt((x, y, 38), Z, .42, .16, 'steel', 'socket') for x, y in ((-59.6, -25), (-59.6, 25), (-33, -25), (1, 25), (-9, -2.4), (6.2, 25), (60.6, 25), (60.6, -2), (-30, 25), (33, 25))]
    # lower wing of frosted glass with ribs, on a metal edge
    wing = [(-23.2, -26.8), (-19, -31), (65, -31), (67, -29), (67, -9), (-5.5, -9)]; e = H(ccw(wing), 36.2, 37.2, 'steel', 0); cut(e, H(ccw([(-20, -26.6), (-17.6, -28.8), (64.2, -28.8), (64.8, -28), (64.8, -11.2), (-4.6, -11.2)]), 30, 40, 'dark', 0)); P += [bevel(e, .2, 3, 25), H(ccw([(-20.6, -26.6), (-17.8, -29.4), (64.6, -29.4), (65.4, -28.6), (65.4, -10.6), (-4.8, -10.6)]), 36.45, 37.0, 'lamp', .1, 2)]
    P += [H(rr(x, y, x+7.4, y+.8, .4), 36.9, 37.35, 'frame', .12, 2) for k in range(7) for x, y in ((-3+k*9.2, -15.4), (-6+k*9.2, -19), (-9+k*9.2, -22.6), (-12+k*9.2, -26.2))]
    P += [B(-66, -10.4, 35.6, 66, -7.2, 37.0, 'frame', .3)]+[B(x, -30, 34.8, x+3, 29.4, 36.2, 'frame', .4) for x in (-40, 38)]+[B(-58, y, 34.6, 58, y+2.4, 36.2, 'frame', .4) for y in (-3.6, 16)]
    # cantilever leg
    P += [H(rr(-22, -2.9*3, 10, 2.9*3, 2.4), 0, 1.4, 'frame', .4), F(ccw([(-20, .8), (9.6, .8), (9.6, 5.6), (-12.6, 5.6)]), -2.9, 2.9, 'paint', .5), F(ccw([(-10.6, 5), (-5.4, 5), (12.8, 28.8), (4.8, 28.8)]), -2.1, 2.1, 'frame', .5), F(ccw([(-9.4, 5), (-8, 5), (9.4, 28.8), (7.6, 28.8)]), -2.5, 2.5, 'steel', .2), F(ccw([(-11, 35.6), (-11, 29), (12.2, 29), (19.4, 35.6)]), -4.4, 4.4, 'paint', .5), F(ccw([(4.6, 22), (6, 22.5), (6, 29.4), (4.4, 29.4)]), -1.9, 1.9, 'dark', .3)]
    P += [disc((3, s*2.9-(.6 if s < 0 else 0), 3.2), Y, 1.6, .6, 'steel', .15, 32) for s in (-1, 1)]+[bolt((x, y, 1.4), Z, .6, .35) for x in (-19.8, 7.8) for y in (-6.8, 6.8)]+[W(rr(-3.4, 30.4, 3.4, 34, .6), -11.6, -10.8, 'dark', .2)]+[tube('cable', [(-9, 2.6, 30), (-6, 3, 24), (-2, 3, 17), (-7, 3, 10), (-13, 2.6, 5)], .35, 'rubber', 1.2, 14)]
    return join('conftable', flat(P))
TABLE = [('column', ccw([(-67, -31), (-30.5, -31), (-5.5, -7.5), (-5.5, 31), (-67, 31)]), 36, 38), ((-5.5, -7.5, 36), (67, 31, 38)), ('column', ccw([(-23, -27), (-19, -31), (67, -31), (67, -7.5), (-5.5, -7.5)]), 36, 37.4), ((-22, -8, 0), (10, 8, 5.6)), ((-8, -2.4, 5.6), (10, 2.4, 29)), ((-11.5, -4.5, 28.5), (17, 4.5, 36))]

def binder():
    """open ring binder that hangs half over an edge"""
    def slab(top, bot, w, mat, e=.03): return bevel(loft('pages', [[(x, y, z) for x, z in list(top)+list(bot)[::-1]] for y in (-w, w)], mat), e, 1, 30)
    S = lambda pts, n=14: [tuple(Vector(p)[i] for i in (0, 2)) for p in smooth([(x, 0, z) for x, z in pts], n)]
    P = [B(-14.6, -7.5, .2, -2.9, 7.5, .42, 'paint', .06, 2), B(-3.1, -7.5, .16, 2.6, 7.5, .4, 'paint', .06, 2), F(ccw([(2.4, .4), (2.75, .38), (6.86, -10), (6.55, -10.1)]), -7.5, 7.5, 'paint', .05, 2)]
    for k in range(6):   # loose stacks, slightly fanned, so that the edges read as paper
        d = k*.008; j = (.06, -.04, .09, 0, -.07, .03)[k]; a, b = k/6, (k+.86)/6
        t = lambda f: S([(-11.65+j, .5+.8*f), (-8, .52+.93*f), (-4.6, .55+1.15*f), (-2.4, .58+1.6*f), (-.95, .6+1.9*f)]); P.append(slab(t(b), t(a), 6.98-abs(j)*.6, 'lamp'))
        u = lambda f: S([(.4, .62+2.08*f), (2.2, .62+1.96*f), (3.2+1.0*f, .5+2.0*f), (4.0+1.65*f, -.6+1.5*f), (4.65+1.65*f, -1.9+1.3*f), (4.6+1.5*f+j*.3, -4+.6*f)]); P.append(slab(u(b), u(a), 6.98-abs(j)*.6, 'lamp'))
    P += [bent('ring', [(-1.35, y, .5), (-1.35, y, 2.6), (-.9, y, 3.35), (.6, y, 3.35), (1.0, y, 2.6), (1.0, y, .5)], .14, .5, 'steel', 12, 5) for y in (-4.95, 5.2)]+[B(-1.0, -6.4, .38, .6, 6.4, .62, 'steel', .1, 2)]+[B(-.6, y-.5, .5, .2, y+.5, .8, 'steel', .1, 2) for y in (-6, 6)]
    P += [moved([B(-.5, y, -.02, .55, y+1.5, .03, m, .01, 1)], Matrix.Translation((5.2, 0, -4.2)) @ Matrix.Rotation(math.radians(68), 4, 'Y'))[0] for y, m in ((-5.5, 'accent'), (-2.1, 'frame'), (3.1, 'accent'))]+[moved([B(-.5, .8, -.02, .55, 2.3, .03, 'frame', .01, 1)], Matrix.Translation((-11.9, 0, .95)))[0]]
    return join('binder', flat(P))
def binder_print(v, P, pc):
    """typed pages: the flat one with two photographs, the bent one with headings"""
    x, y, z = P.T; flat_ = (x < -1.7) & (x > -11.7) & (z > 1.18+np.clip((x+11.6)/7*.45, 0, .45)-.12) & (np.abs(y) < 7); bent_ = (x > .8) & (np.abs(y) < 7) & (z > -3.6)
    n = np.modf(np.abs(np.sin(np.floor(x*7)*12.9898+np.floor(y*3.4)*78.233)*43758.5453))[0]
    row = np.floor((6.2-y)/.24); l = np.modf((6.2-y)/.24)[0]; w = np.modf(np.abs(np.sin(np.floor((x+20+row*3.31)*4)*12.9898+row*78.233)*43758.5453))[0]; ch = np.modf(np.abs(x+20)*12.7+row*.37)[0]
    t1 = flat_ & (row >= 1) & (y > -5.6) & (l > .3) & (l < .7) & (w > .18) & (ch > .25) & (x > -10.6) & (x < -2.6) & ~np.isin(row, (6, 14, 15, 24)); ph = flat_ & (((x > -10.4) & (x < -7.6) & (y < .4) & (y > -5.2)) | ((x > -7.4) & (x < -5) & (y < -1.4) & (y > -5.2))); t1 &= ~(flat_ & (x < -4.7) & (y < .7))
    s = np.where(x < 3.2, x, 3.2+np.hypot(x-3.2, z-2.4)*1.1); r2 = np.floor(s/.24); l2 = np.modf(s/.24)[0]; w2 = np.modf(np.abs(np.sin(np.floor((y+20+r2*2.17)*4)*12.9898+r2*37.719)*43758.5453))[0]; t2 = bent_ & (l2 > .3) & (l2 < .7) & (w2 > .2) & (np.abs(y) < 5.9) & (np.modf(np.abs(y+20)*12.7+r2*.37)[0] > .25) & ~np.isin(r2, (7, 8, 15, 21, 22)) & (y < 5.9-3.5*np.modf(np.abs(np.sin(r2*39.3)*24634.6))[0])
    pc = np.where((t1 | t2)[:, None], np.array([.07, .07, .075], 'f4'), pc); return np.where(ph[:, None], (.05+.25*np.abs(np.sin(x*3.1+np.sin(y*2.7)*1.4)*np.cos(y*3.3+np.sin(x*4))))[:, None]*np.array([1, .95, .8], 'f4'), pc)
def smooth(p, n):
    """points along a rounded line through p"""
    p = [Vector(a) for a in p]; q = [2*p[0]-p[1]]+p+[2*p[-1]-p[-2]]; out = []
    for i in range(1, len(q)-2):
        for k in range(max(1, n//(len(p)-1))):
            t = k/max(1, n//(len(p)-1)); a, b, c, d = q[i-1:i+3]; out.append(.5*((2*b)+(-a+c)*t+(2*a-5*b+4*c-d)*t*t+(-a+3*b-3*c+d)*t**3))
    return out+[p[-1]]
BINDER = [((-14.6, -7.5, 0), (2.8, 7.5, 2.6)), ((2.8, -7.5, -10), (6.9, 7.5, 2.2))]

def shovel():
    """stands on its tip; the blade is hollow towards -y"""
    def f(u, v):   # u across, v from the tip up
        w = 7.0*min(1, (v*1.55)**.55) if v > 0 else 0; x = u*w; y = -1.5-2.0*math.sin(min(1, v*1.3)*math.pi/2)*abs(u)**1.7*.75+v*1.5-.9*math.sin(v*math.pi)*(1-abs(u)); return (x, y, .1+18.6*v+(1-abs(u))*0)
    P = [solid_sheet(f, 28, 36, .16, 'frame')]+[tube('step', [(s*2.0, .35, 18.6), (s*4.6, -.6, 18.75), (s*6.9, -2.0, 18.7)], .42, 'frame', 1, 12) for s in (-1, 1)]
    P += [bevel(loft('socket', [[(r*math.cos(a), y+r*.9*math.sin(a), z) for a in round_(20)] for z, y, r in ((9.4, -1.6, .35), (13, -.8, .85), (17, -.1, 1.2), (22, 0, 1.25), (27.4, 0, 1.3), (27.8, 0, 1.12))], 'frame'), .08, 2, 40), tube('shaft', [(0, 0, 27), (0, 0, 52.6)], 1.1, 'paint', 1, 24), lathe([(1.0, 51.8), (1.32, 51.8), (1.32, 57.4), (1.1, 58.4), (1.0, 58.4)], (0, 0, 0), Z, 'frame', .08, 28)]+[bolt((0, s*1.28, z), (0, s, 0), .34, .16) for s in (-1, 1) for z in (24.8, 53.6, 56.2)]
    P += [bevel(loft('yoke', [[(x, y, z) for x, y in rr(-a, -.95, a, .95, .5, 4)] for z, a in ((57.4, 1.2), (58.6, 2.1), (59.5, 2.5))], 'dark'), .15, 2, 30)]+[bevel(loft('fork', [[(s*x0, -.75, z), (s*x1, -.75, z), (s*x1, .75, z), (s*x0, .75, z)] for z, x0, x1 in ((58.8, 1.5, 2.4), (66.8, 2.25, 3.0), (68, 2.3, 3.0))], 'dark'), .22, 3, 25) for s in (-1, 1)]+[disc((-3.3, 0, 67), OX, 1.0, 6.6, 'paint', .25, 28), disc((-3.5, 0, 67), OX, .4, 7, 'steel', .1, 6)]
    return join('shovel', flat(P))
def solid_sheet(f, nu, nv, t, mat):
    """surface f(u -1..1, v 0..1) with the thickness 2 t across y"""
    bm = bmesh.new(); G = [[[bm.verts.new(tuple(Vector(f(i/nu*2-1, j/nv*.98+.02))+Vector((0, s*t, 0)))) for j in range(nv+1)] for i in range(nu+1)] for s in (-1, 1)]; q = lambda g, i, j: (g[i][j], g[i+1][j], g[i+1][j+1], g[i][j+1])
    for i in range(nu):
        for j in range(nv): bm.faces.new(q(G[0], i, j)); bm.faces.new(q(G[1], i, j)[::-1])
    rim = [(i, 0) for i in range(nu)]+[(nu, j) for j in range(nv)]+[(i, nv) for i in range(nu, 0, -1)]+[(0, j) for j in range(nv, 0, -1)]
    for (a, b), (c, d) in zip(rim, rim[1:]+rim[:1]): bm.faces.new((G[0][a][b], G[1][a][b], G[1][c][d], G[0][c][d]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces); return obj('sheet', bm, mat)
SHOVEL = [([(-3.3, 4), (-1.5, 0), (1, 13), (.6, 19), (-3, 19)], -6.5, 6.5), ((-1.2, -1.2, 18), (1.2, 1.2, 59)), ((-3.5, -1.2, 59), (3.5, 1.2, 68))]

def pickaxe():
    o = lambda a, b, n=20: [(a*math.copysign(abs(math.cos(t))**.75, math.cos(t)), b*math.copysign(abs(math.sin(t))**.75, math.sin(t))) for t in round_(n)]
    P = [bevel(loft('haft', [[(x, y, z) for x, y in o(a, b)] for z, a, b in ((0, 1.35, .75), (.5, 1.62, .95), (1.5, 1.6, .95), (3, 1.3, .88), (14, 1.12, .86), (26, 1.15, .9), (29, 1.75, 1.15), (31.6, 1.95, 1.2), (36.9, 2.2, 1.25), (37.3, 2.0, 1.1))], 'paint'), .08, 2, 40)]
    e = bevel(loft('eye', [[(x, y, z) for x, y in o(a, b, 24)] for z, a, b in ((31.9, 2.5, 1.75), (32.3, 2.65, 1.95), (35.4, 2.65, 1.95), (35.8, 2.5, 1.75))], 'frame'), .1, 2, 40); P.append(e)
    arm = lambda s, rows: bevel(loft('arm', [[(s*x, y, z) for y, z in rr(-w, z0, w, z1, min(w, (z1-z0)/2)*.45, 3)] for x, w, z0, z1 in rows], 'frame'), .06, 2, 35)
    P += [arm(-1, [(1.9, 1.45, 32.4, 35.3), (4.6, 1.3, 32.7, 35.0), (7.8, 1.6, 33.0, 34.5), (11.4, 1.95, 32.6, 33.5), (14.4, 2.1, 31.95, 32.3)]), arm(1, [(1.9, 1.45, 32.4, 35.3), (4.6, 1.15, 32.8, 35.0), (7.6, .95, 33.1, 34.7), (11.4, .65, 32.7, 33.7), (14.8, .12, 32.2, 32.45)])]
    P += [B(-.16, -1.1, 36.6, .16, 1.1, 37.5, 'steel', .05, 1), bolt((-.0, 1.93, 33.9), Y, .35, .16), bolt((0, -1.93, 33.9), (0, -1, 0), .35, .16)]
    return join('pickaxe', flat(P))
PICK = [((-1.7, -1, 0), (1.7, 1, 32)), ((-2.6, -2, 32), (2.6, 2, 37.3)), ((-14.5, -1.6, 32), (-2.6, 1.6, 35)), ((2.6, -1, 32), (14.8, 1, 35))]

def track_lamp():
    """spot in a yoke, points down; its hose goes up to the rail"""
    c = (0, 2, 0); P = [lathe([(6.2, -18.9), (7.7, -18.9), (7.9, -18.3), (7.9, -16), (7.4, -15.6), (7.4, -5), (7.9, -4.6), (7.9, -2.8), (6.2, -1.1), (2.4, -.2), (2.4, -4), (6.2, -5)], c, Z, 'paint', .15, 64), lathe([(5.4, -19.1), (7.2, -19.1), (7.2, -17.8), (5.4, -17.8)], c, Z, 'steel', .15, 64), disc((0, 2, -18.9), Z, 5.9, .5, 'dark', 0, 48)]
    P += [lathe([(7.2, z), (8.1, z), (8.1, z+.5), (7.2, z+.5)], c, Z, 'frame', .12, 64) for z in (-8.6, -7.4, -6.2)]+[lathe([(.8, -.8), (2.1, -.8), (2.1, 2.6), (1.7, 3.2), (.8, 3.2)], c, Z, 'frame', .15, 32), lathe([(.8, 2.8), (1.3, 2.8), (1.1, 4.6), (.8, 4.8)], c, Z, 'dark', .1, 24)]
    P += [bent('yoke', [(-8.7, 2.5, -11), (-8.7, -4.6, -11), (-4, -9.4, -11), (4, -9.4, -11), (8.7, -4.6, -11), (8.7, 2.5, -11)], .62, 1.4, 'steel', 14, 5)]+[disc((s*7.2 if s > 0 else -10, 2, -11), OX, 1.35, 2.8, 'frame', .25, 6) for s in (-1, 1)]+[disc((s*9.6 if s > 0 else -10.6, 2, -11), OX, .8, 1, 'steel', .15, 20) for s in (-1, 1)]
    P += [tube('hose', [(0, 2, 4), (1.2, 2.6, 6.4), (2.2, 2.6, 9), (2.4, 1.4, 11.8), (2, -.8, 14.6), (1, -3.6, 16.8), (0, -6, 18)], .78, 'rubber', 1.2, 22, .1, .7), disc((0, -5.6, 18), (-.35, -.9, .4), 1.05, 1, 'steel', .2, 20)]+[bolt((7.4*math.cos(a), 2+7.4*math.sin(a), -12.6), (math.cos(a), math.sin(a), 0), .4, .25, 'steel', 'socket') for a in round_(6)]+polar_at([B(7.2, -.5, -15.4, 7.8, .5, -9, 'frame', .15)], c, range(30, 390, 60))
    return join('tracklight', flat(P))
TRACK = [('column', [(8*math.cos(a), 2+8*math.sin(a)) for a in round_(10)], -19, -1), ((-10, -10, -12), (10, 2, -10)), ((-2, -7, -1), (3.5, 4, 19))]
def track_dark(): yield ('textures/base_light/sterlightdecal_off', (-4.6, 6.6, -19.2), (4.6, 6.6, -19.2), (4.6, -2.6, -19.2), (-4.6, -2.6, -19.2))
def track_quads():
    yield ('textures/base_light/sterlightdecal', (-4.6, 6.6, -19.2), (4.6, 6.6, -19.2), (4.6, -2.6, -19.2), (-4.6, -2.6, -19.2))
    yield ('textures/sfx/flare', (-.5, 2.5, -19.6), (.5, 2.5, -19.6), (.5, 1.5, -19.6), (-.5, 1.5, -19.6))

def microscope():
    """electron microscope; the operator stands at -y"""
    q = [(-17.2, 29.8), (-17.2, 19.6), (-10.6, 12.6), (-10.6, 0), (-9.8, -4), (-7.5, -7.5), (-4, -9.8), (4, -9.8), (7.5, -7.5), (9.8, -4), (10.6, 0), (10.6, 29.8)]; sh = lambda d: [(x*(1-d/16)-(.2*d if x < -11 else 0), y-(d*.8 if y > 25 else -d*.2)) for x, y in q]
    P = [bevel(loft('foot', [[(x, y, z) for x, y in ccw(sh(d))] for z, d in ((0, 0), (8, 0), (11.2, 2.2))], 'frame'), .5, 3, 22), bevel(loft('sole', [[(x*1.02, y*1.01, z) for x, y in ccw(q)] for z in (.6, 2)], 'dark'), .3, 2, 22)]
    s = W(ccw([(-9, 1.6), (-10.6, 1.6), (-15.8, 8.6), (-13.6, 12.2), (-9.4, 13.6), (-7, 11)]), -4.2, 4.2, 'paint', 0); P.append(bevel(s, .4, 3, 25)); n = Vector((0, -.86, .51)); t = Matrix.Translation((0, -14.75, 10.4)) @ Matrix(((1, 0, 0, 0), (0, .51, -.86, 0), (0, .86, .51, 0), (0, 0, 0, 1)))
    P += moved([H(rr(-3.4, -1.5, 3.4, 1.5, .3), -.4, .5, 'dark', .12), H(rr(-3, -1.15, 3, 1.15, .15), .3, .6, 'screen', 0)], t)
    # column
    R = lambda rows, m, e=.25: lathe(rows, (0, 0, 0), Z, m, e, 56); P += [R([(0.01, 11), (6.2, 11), (6.2, 28), (0.01, 28)], 'dark'), R([(0.01, 28.2), (6.6, 28.2), (7.5, 29), (7.5, 56.8), (6.5, 58.2), (0.01, 58.2)], 'paint'), R([(0.01, 57.6), (6.3, 57.6), (6.3, 70.2), (5.4, 71.6), (0.01, 71.6)], 'steel'), R([(7.2, 48.6), (7.75, 48.6), (7.75, 51), (7.2, 51)], 'accent', .15), R([(7.2, 28.6), (7.7, 28.6), (7.7, 39), (7.2, 39)], 'frame', .15), R([(7.2, 53.6), (7.8, 53.6), (7.8, 55), (7.2, 55)], 'frame', .15), R([(6, 60), (6.6, 60), (6.6, 61), (6, 61)], 'dark', .1), R([(6, 67.6), (6.6, 67.6), (6.6, 68.4), (6, 68.4)], 'dark', .1), R([(6, 12), (6.9, 12), (6.9, 13.4), (6, 13.4)], 'steel', .2), R([(6, 25.6), (6.9, 25.6), (6.9, 27.2), (6, 27.2)], 'steel', .2)]
    P += [bolt((7.5*math.cos(a), 7.5*math.sin(a), z), (math.cos(a), math.sin(a), 0), .42, .3, 'steel', 'socket') for a in round_(6, .5) for z in (30.6, 45.4)]+[disc((0, -7.2, 45), (0, -1, 0), 1, 1.1, 'dark', .2, 24), disc((0, -8, 45), (0, -1, 0), .6, .6, 'lamp', .1, 20)]+polar_at([B(7.4, -.35, 40, 8.0, .35, 47.6, 'frame', .12, 2)], (0, 0, 0), range(15, 375, 30))+[tube('coil', [(4, 5, 70.8), (4.6, 8, 69), (5, 9.6, 62), (4, 10.6, 50), (3, 12, 38)], .6, 'rubber', 1.2, 18, .08, .5)]
    # stage
    st = ccw([(-8.4, 4), (-8.4, -3.1), (-5.9, -8.2), (5.9, -8.2), (8.4, -3.1), (8.4, 4)]); P += [H(st, 16.2, 23.2, 'paint', .4), W([(16, 16.4), (16, 23), (4, 23), (4, 16.4)], -8, 8, 'paint', .3), F(rr(1.4, 18, 4.8, 21.6, .3), -8.8, -7.8, 'dark', .2)]+[disc((-3.4, -8, z), (0, -1, 0), .55, .7, 'steel', .15, 20) for z in (18.4, 20.8)]+[H(rr(-7.8, -2.4, 7.8, 3, .8), 22.8, 23.7, 'steel', .2)]
    # housing with the big adjusting wheels
    h = [(16.8, 11), (29.6, 11), (29.6, 38), (28, 38.6), (15, 38.6), (6.6, 36), (4.4, 31), (4.6, 26), (8, 23), (16.4, 21)]; o = W(ccw(h), -8.2, 8.2, 'paint', 0); cut(o, F(rr(-3.4, 16, 3.4, 30, .5), 29, 40, 'dark', 0), F(rr(-4.4, 33, 4.4, 35.2, .3), 29.2, 40, 'dark', 0)); P += [bevel(o, .4, 3, 25), H(ccw([(-6, 14), (6, 14), (6, 27), (-6, 27)]), 38.3, 39.1, 'frame', .25)]+[H(rr(-4.8, y, 4.8, y+1, .4), 39, 39.5, 'dark', .15, 2) for y in (16, 18.4, 20.8, 23.2)]+[F(rr(-3, z, 3, z+.8, .3), 28.8, 29.5, 'frame', .15) for z in (17.4, 19.4, 21.4, 23.4, 25.4, 27.4)]
    for s in (-1, 1): P += [disc((s*8 if s > 0 else -9.8, 9.2, 30.6), OX, 4.9, 1.8, 'frame', .4, 48), disc((s*9.4 if s > 0 else -10.6, 9.2, 30.6), OX, 3.2, 1.2, 'steel', .3, 40), disc((s*10.4 if s > 0 else -11, 9.2, 30.6), OX, 1.2, .6, 'dark', .15, 6)]+[W(ccw([(17.6, 13), (28, 13), (28, 25), (24, 25), (17.6, 17)]), *sorted((s*8, s*8.7)), 'frame', .25)]+[bolt((s*8.2, y, z), (s, 0, 0), .5, .3, 'steel', 'socket') for y, z in ((27.8, 35.8), (18, 35.6), (27.8, 27.6))]
    P += [bolt((x, 29.6, z), Y, .45, .3, 'steel', 'socket') for x in (-6.6, 6.6) for z in (13, 36)]
    # side arm with the detector on the left
    P += [H(ccw([(-17.4, 21.8), (-15.7, 24.9), (-10.6, 18), (-8, 18), (-8, 25.6), (-14.6, 26), (-10.6, -1.3), (-12.3, -3.4), (-15.7, -3.4), (-17.4, -1.3)][:2]+[(-10.6, 17.8), (-10.6, -1.3), (-12.3, -3.4), (-15.7, -3.4), (-17.4, -1.3)]), 30, 35.9, 'dark', .5), B(-14.6, 20.2, 16.4, -8, 26.4, 37.6, 'frame', .5), B(-16.2, 1.4, 35.4, -11.8, 17, 36.6, 'frame', .3), lathe([(0.01, 13.9), (2.6, 13.9), (3.9, 15.4), (3.9, 27.6), (2.9, 30.4), (0.01, 30.4)], (-14.05, -.1, 0), Z, 'dark', .25, 40), lathe([(3.6, 18.6), (4.15, 18.6), (4.15, 23.4), (3.6, 23.4)], (-14.05, -.1, 0), Z, 'lamp', .15, 40), disc((-14.05, -.1, 11.4), Z, 1.4, 2.8, 'steel', .2, 24)]
    # eyepiece on the right
    P += [F(ccw([(6.4, 32), (11.6, 32), (11.6, 33.4), (9.4, 35), (6.4, 35)]), -3, 1.4, 'paint', .3), F(ccw([(9.4, 23.6), (18.2, 23.6), (18.2, 25.8), (11.6, 25.8), (11.6, 32.6), (9.4, 32.6)]), -2.1, .3, 'frame', .3), lathe([(0.01, 25.6), (3.8, 25.6), (3.8, 42), (3, 43.1), (0.01, 43.1)], (16.6, -.9, 0), Z, 'frame', .25, 40), lathe([(3.4, 39), (4.1, 39), (4.1, 40.4), (3.4, 40.4)], (16.6, -.9, 0), Z, 'rubber', .2, 40), disc((16.6, -.9, 42.9), Z, 2.2, .6, 'dark', .15, 32)]+[lathe([(3.5, z), (4, z), (4, z+.7), (3.5, z+.7)], (16.6, -.9, 0), Z, 'steel', .1, 40) for z in (28, 30, 32)]
    return join('microscope', flat(P))
SCOPE = [('column', ccw([(-17, 30), (-17, 20), (-10, -4), (-4, -10), (4, -10), (10, -4), (11, 30)]), 0, 11), ((-4.2, -15, 2), (4.2, -9, 13)), ('column', [(7.5*math.cos(a), 7.5*math.sin(a)) for a in round_(10)], 11, 71.8), ((-8.4, 4, 16), (8.4, 30, 39)), ((-18, -4, 14), (-10, 26, 38)), ((9, -5, 23), (20.4, 3, 43)), ((-8.4, -8, 16), (8.4, 4, 23))]
def wood_grain(z0, z1):
    """long fibres, darker rings and dirt from hands, on the handle between z0 and z1"""
    def f(v, P, pc):
        x, y, z = P.T; on = (z > z0) & (z < z1); a = np.arctan2(y, x); g = np.zeros_like(x)
        for k, (n, w, h) in enumerate(((9, .11, .5), (23, .23, .3), (47, .4, .2))): g += h*np.sin(a*n+np.sin(z*w+k)*2.2+np.sin(z*w*2.7+a*2+k)*1.1)
        s = np.clip(1+.32*g, .45, 1.5)*(1-.35*np.clip(np.sin(z*.21+1)*np.sin(z*.13+a), 0, 1)); return np.where(on[:, None], pc*s[:, None]*np.array([1, .97, .9], 'f4'), pc)
    return f
