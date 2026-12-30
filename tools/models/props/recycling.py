# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Machines of the recycling plant: the big pump, the filling arm with its hose, tanks whole and torn, a rack of glass tubes and a leaning concrete arch."""
from destab import *

def soft(prof, lo=12, hi=52, k=.38):
    """rounds the shallow corners of a profile: the shading breaks at about 30 degrees, and a corner near it comes out creased"""
    q = [Vector((*p, 0)) for p in prof]; out = [prof[0]]
    for a, b, c in zip(q, q[1:], q[2:]):
        u, v = b-a, c-b; t = math.degrees(u.angle(v)) if u.length > 1e-6 and v.length > 1e-6 else 0
        if not lo < t < hi: out.append(tuple(b)[:2]); continue
        d = min(u.length, v.length)*k; e, f = b-u.normalized()*d, b+v.normalized()*d
        out += [tuple(e*(1-w)**2+b*2*w*(1-w)+f*w*w)[:2] for w in (0, .2, .4, .6, .8, 1)]
    return out+[prof[-1]]
def lx(prof, m, c=(0, 0), n=96, e=0):
    """lathe along x: prof = (radius, x), c = (y, z)"""
    return moved([lathe(soft(prof), (0, 0, 0), Z, m, e, n)], T(0, *c) @ R(90, 'Y'))
def rod(a, b, r, m, c=(0, 0), e=.5, n=64): return lx([(.01, a), (r-e, a), (r, a+e), (r, b-e), (r-e, b), (.01, b)], m, c, n)
def crown(x, s, r, k, c=(0, 0), size=1.1, start=0):
    """k bolts on a round face that looks along s*x"""
    return [bolt((x, c[0]+r*math.cos(a), c[1]+r*math.sin(a)), (s, 0, 0), size, size*.7, 'steel', 'hex') for a in (start+2*math.pi*i/k for i in range(k))]
def hose_(pts, r, pitch, n=40, m='rubber', turns=None):
    """corrugated hose: soft rings along a smooth line"""
    q = [Vector(p) for p in smooth(pts, 400)]; L = [0]
    for a, b in zip(q, q[1:]): L.append(L[-1]+(b-a).length)
    k = max(4, int(L[-1]/pitch)); s = np.linspace(0, L[-1], k*6+1); p = [np.interp(s, L, [v[i] for v in q]) for i in range(3)]; C = [Vector((p[0][i], p[1][i], p[2][i])) for i in range(len(s))]
    up = Vector((0, 1, 0)); rings = []
    for i, c in enumerate(C):
        d = (C[min(i+1, len(C)-1)]-C[max(i-1, 0)]).normalized(); u = (up-d*up.dot(d)).normalized(); v = d.cross(u); w = r*(1-.075*(1+math.cos(2*math.pi*i/6)))
        rings.append([tuple(c+u*w*math.cos(a)+v*w*math.sin(a)) for a in (2*math.pi*j/n for j in range(n))])
    return loft('hose', rings, m)

# --- big pump ---------------------------------------------------------------------------------------------------------------------------------
WIN = (-39.2, 27.3)
def pump_arm():
    P = [lx([(.01, -90), (22.6, -90), (24, -88.6), (24, -73.6), (23, -72), (18, -66.4), (16.4, -65), (16.4, -40), (15, -38.4), (.01, -38.4)], 'paint', n=128), lx([(.01, 26.4), (15, 26.4), (16.4, 28), (16.4, 40), (15.8, 43), (12.6, 68), (12.6, 72), (.01, 72)], 'paint', n=128)]
    P += [lx([(24, -83.4), (24.8, -83), (24.8, -79), (24, -78.6)], 'frame', n=128), *crown(-90, -1, 18.4, 8, size=1.7), rod(-91.4, -88, 11, 'frame'), rod(-92.2, -90, 4.6, 'steel')]
    # window: a dark core with a spiral that carries the liquid, four ribs across the corners
    P += [rod(-39, 27.4, 5.2, 'dark', e=.1), sweep([(x, 8.4*math.cos(x*.42), 8.4*math.sin(x*.42)) for x in np.linspace(-38, 26.6, 260)], 1.5, 'steel', n=12)]
    P += [o for k in range(4) for o in moved([bevel(loft('rib', [[(x, y, z) for y, z in ((-3.4, 14.6), (3.4, 14.6), (3.4, 17.6), (-3.4, 17.6))] for x in (-44, 32)], 'paint'), .6, 3, 25), bolt((-41.6, 0, 17.5), Z, 1.1, .8, 'steel', 'hex'), bolt((29.6, 0, 17.5), Z, 1.1, .8, 'steel', 'hex')], R(45+90*k, 'X'))]
    P += [lx([(15.4, x-1.4), (17, x-1), (17, x+1), (15.4, x+1.4)], 'frame', n=128) for x in (-40.6, 28.8)]
    # link that carries the upper motor
    st = [(13*math.cos(a), 40+13*math.sin(a)) for a in np.linspace(0, math.pi, 25)]+[(13*math.cos(a), -1+13*math.sin(a)) for a in np.linspace(math.pi, 2*math.pi, 25)]
    P += [Wx(st, 70, 88, 'paint', 1.4, 3), Wx(rr(-8, 9, 8, 30, 3), 87.6, 89, 'frame', .5, 3), rod(87, 90, 9.4, 'frame', (0, -1)), rod(89, 91, 4, 'steel', (0, -1), .3)]+crown(90, 1, 7, 6, (0, -1), .9)
    P += [lx([(.01, 31), (11, 31), (15.4, 36.6), (16, 38), (16, 56), (15.4, 58), (11.6, 63.4), (11.6, 71), (.01, 71)], 'paint', (0, 40), 112), lx([(15.8, 45), (16.8, 45.4), (16.8, 48.6), (15.8, 49)], 'frame', (0, 40), 112), rod(29.8, 32, 7, 'frame', (0, 40)), rod(87, 96, 11.6, 'frame', (0, 40), .9, 96), rod(95, 97, 5, 'steel', (0, 40), .4)]+crown(96, 1, 8.6, 6, (0, 40), 1)
    # small motor on the side with its bent pipe
    side = [lathe([(.01, 12), (10.6, 12), (12.8, 14.6), (12.8, 27), (11.4, 30.4), (10, 31), (.01, 31)], (0, 0, 0), Z, 'paint', 0, 96), disc((0, 0, 30.6), Z, 7.4, 1.4, 'frame', .4, 64)]+turned([bolt((9.6, 0, 30.6), Z, .9, .7, 'steel', 'hex')], 0)+turned([bolt((9.6, 0, 30.6), Z, .9, .7, 'steel', 'hex')], 120)+turned([bolt((9.6, 0, 30.6), Z, .9, .7, 'steel', 'hex')], 240)
    P += moved(flat(side), T(79, 0, 40) @ R(-90, 'X'))
    P += [sweep(smooth([(79, 22.6, 32), (79, 22.6, 16), (77.4, 22.6, 6), (72, 22.4, 0), (64, 22, -2), (56, 20.6, -2), (50.6, 17, -2), (48, 11, -2)], 70), 3.8, 'accent', n=36)]+[bevel(cyl('collar', (79, 22.6, 23.6), Z, 5, 3.4, 48, 'frame'), .5, 2), bevel(cyl('collar', (60, 21.7, -2), X, 5, 3, 48, 'frame'), .5, 2)]
    P += [Fy(rr(-60, -5, -47, 5, 1.4), -17, -15, 'frame', .4, 3)]
    return join('pumparm', flat(P))
def pump_glass(): yield from glass_tube('textures/sfx/chiglass1blue', (0, 0), 0, 15.5, *WIN, 24)
PUMPARM = [((-90, -21, -21), (-68, 21, 21)), ((-68, -14, -14), (72, 14, 14)), ((70, -13, -14), (88, 13, 53)), ((31, -13, 27), (96, 13, 53)), ((66, 12, 27), (92, 31, 53))]
def pump_nozzle():
    P = [lx([(.01, -48), (7, -48), (8, -47), (8, -8), (.01, -8)], 'steel'), lx([(.01, -9), (9.2, -9), (10, -8), (12, -.6), (12, 7), (11, 8), (6.4, 8), (6, 6.6), (.01, 6.6)], 'paint', n=112), lx([(11.8, 1.2), (12.4, 1.6), (12.4, 4.4), (11.8, 4.8)], 'frame', n=112), lx([(7.8, -14), (9, -13.4), (9, -9.6), (8, -8.8)], 'frame', n=96)]
    P += [rod(6, 7.6, 3, 'dark', e=.2)]+crown(7.7, 1, 8.8, 6, size=.8)+[lx([(7.8, x), (8.35, x+.3), (8.35, x+1.3), (7.8, x+1.6)], 'dark') for x in (-45, -42)]+[Fy(rr(-1.4, -3, 5, 3, .8), -12.7, -10, 'accent', .2)]
    return join('pumpnozzle', flat(P))
NOZZLE = [((-48, -7, -7), (-9, 7, 7)), ((-9, -10.4, -10.4), (8, 10.4, 10.4))]
def pump_spinner():
    P = [lathe([(.01, -16), (31, -16), (34, -14.4), (36.8, -8), (37.5, 0), (36.8, 8), (34, 14.4), (31, 16), (24, 16), (23, 14.6), (.01, 14.6)], (0, 0, 0), Z, 'paint', 0, 144), ring(36.4, 38.2, -1.6, 1.6, 'frame', .4, 144)]
    P += [rod(-40, 40, 12, 'steel', e=.8), *crown(40, 1, 8.8, 6, size=1), *crown(-40, -1, 8.8, 6, size=1), rod(39, 41, 5, 'dark', e=.3), rod(-41, -39, 5, 'dark', e=.3)]+[lx([(11.8, a), (13.4, a+.3), (13.4, a+1.7), (11.8, a+2)], 'frame') for a in (36.4, -38.4)]
    P += [disc((0, 0, 14.4), Z, 11, 1.8, 'frame', .5, 80), disc((0, 0, 16), Z, 4.6, 1.2, 'steel', .4, 6)]+[o for k in range(8) for o in turned([bolt((27.6, 0, 15.8), Z, 1.3, 1, 'steel', 'hex')], 45*k)]
    P += turned([Hz(rr(14, -4, 21, 4, 1.4), 14, 15.4, 'accent', .3, 3)], 62)+[disc((0, 0, -15.8), (0, 0, -1), 14, 1.4, 'frame', .5, 80)]
    return join('pumpspinner', flat(P))
SPINNER = [('column', [(37*math.cos(a), 37*math.sin(a)) for a in np.linspace(0, 2*math.pi, 12, endpoint=False)], -16, 16), ((-40, -11, -11), (40, 11, 11))]
def pump_tumbler():
    P = [lx([(.01, -56), (9, -56), (10, -55), (10, -36), (9.3, -35.4), (9.3, 27.4), (10, 28), (10, 55), (9, 56), (.01, 56)], 'steel'), lx([(9.2, -7), (10, -6.4), (10, 5.4), (9.2, 6)], 'frame')]
    P += crown(56, 1, 6.4, 4, size=.9)+crown(-56, -1, 6.4, 4, size=.9)+[rod(s*56-.8, s*56+.8, 2.6, 'dark', e=.2) for s in (1, -1)]+[lx([(9.9, x), (10.3, x+.2), (10.3, x+1), (9.9, x+1.2)], 'dark') for x in (-50, -47.4, 48)]
    return join('pumptumbler', flat(P))
TUMBLER = [((-56, -9, -9), (56, 9, 9))]

# --- filling arm --------------------------------------------------------------------------------------------------------------------------------
def gripper():
    """jaws round a hose at (-25, 0), a ram and its square foot, along x"""
    P = []
    for s in (1, -1):
        q = [(x, s*y) for x, y in ((-34.4, 5), (-28.4, 8.7), (-22.4, 8.7), (-16.6, 5.4), (-16.6, 4), (-21, 3.6), (-22.6, 4.4), (-27.6, 4.4), (-30, 2.4), (-33, 2))]
        P += [Hz(q[::s], -5.8, 5.4, 'paint', .6, 3), Fy(rr(-28, -3.6, -22.6, 3.2, .8), min(s*8.4, s*9.1), max(s*8.4, s*9.1), 'frame', .25)]+[bolt((-25.3, s*9, z), (0, s, 0), .8, .6, 'steel', 'hex') for z in (-2.2, 1.8)]
    P += [Hz(rr(-18.6, -4.6, -14.6, 4.6, 1), -4.4, 4, 'frame', .5, 3), rod(-16, -5, 2.2, 'steel', e=.2, n=40), lx([(.01, -8), (2.8, -8), (4, -6), (4, 11.6), (3.4, 12.4), (.01, 12.4)], 'paint', n=64), rod(-4.6, -3, 4.4, 'frame', e=.3), rod(8, 9.6, 4.4, 'frame', e=.3), Wx(rr(-2.8, -3, 2.8, 2.4, .7), 11, 29.2, 'frame', .5, 3)]
    return P+[Hz(rr(20, -1.8, 27, 1.8, .6), 2.2, 2.9, 'dark', .2)]
def tip(p, d, k=1):
    """nozzle at p that points along d"""
    d = Vector(d).normalized(); M = Matrix.Translation(Vector(p)) @ Vector((0, 0, 1)).rotation_difference(d).to_matrix().to_4x4()
    return moved([lathe([(.01, -1), (3.9, -1), (3.9, 1), (2.4, 2.4), (1.5, 2.8), (1.3, 7.6), (.9, 7.8), (.8, 6.4), (.01, 6.4)], (0, 0, 0), Z, 'steel', 0, 48), ring(3.6, 4.2, -.8, .4, 'accent', .15, 48)], M)
def arm_bottom():
    P = gripper()+[hose_([(22, 0, 0), (17, 0, 4), (9.6, 0, 9.6), (3, 0, 15.6), (-5, 0, 19.4), (-14, 0, 19.6), (-21, 0, 15.6), (-24.6, 0, 9), (-25, 0, 1), (-25.2, 0, -9)], 3.6, 1.5), *tip((-25.2, 0, -9.6), (.06, 0, -1))]
    P += moved([ring(3.2, 4.4, -1, 1, 'steel', .3, 48)], T(18.6, 0, 2.6) @ R(-52, 'Y'))
    return join('rec1arm_bottom', flat(P))
ARMB = [((-34.6, -8.6, -6), (-16.6, 8.6, 5.4)), ((-16.6, -4, -4), (29, 4, 4)), ((-28, -3.5, 5), (10, 3.5, 23))]
def forearm():
    P = [Fy([(-4, 34), (-2.6, 50), (2, 50.5), (10.8, 49.5), (11.4, 48.6), (11.4, 34), (10.4, 31), (11.8, 27.6), (9.4, -35), (.4, -35), (-3.8, -10), (-6, 30)], -5.2, 5.2, 'paint', .9, 3), Fy(rr(-3.8, 34, 12.8, 50.4, 1.6), -7.9, 7.9, 'paint', .9, 3), Fy(rr(-1.9, -50.5, 11, -37, 1.8), -6.8, 6.8, 'paint', .9, 3), Fy(rr(-.4, -37.6, 10, -34, .6), -6, 6, 'frame', .5, 3)]
    P += [Fy([(-12.8, 31), (-11, 39.4), (-6, 40.6), (-4, 34), (-2, -9.8), (-10, -7.6)], -3.2, 3.2, 'frame', .8, 3), Fy([(1, 22), (7.6, 22), (6.8, -20), (2.4, -20), (.6, -6)], -6, 6, 'frame', .5, 3)]
    P += [Fy(rr(2.6, z, 6.6, z+1.4, .4), s*6.0-.5, s*6.0+.5, 'dark', .2) for s in (1, -1) for z in ((14, 16.6, 19) if s < 0 else (-16,))]+hexes(((-1.6, 36.4), (10.6, 36.4), (-1.6, 48.2), (10.6, 48.2)), 7.9, .8, .6)+hexes(((4.6, -43.6),), 6.8, 2.2, 1)
    P += [disc((4.4, 0, 50.2), Z, 4.2, 1.2, 'dark', .3, 48), sweep(smooth([(-8, -3, 36), (-6, -7, 38), (-2.6, -8.6, 35), (-3.4, -6, 26), (-7, -3.6, 18)], 40), .8, 'rubber', n=14)]
    return P
def arm_top(): return join('rec1arm_top', flat(forearm()))
ARMT = [((-4, -8, 34), (12.8, 8, 50.6)), ((-12, -5, -10), (11.6, 5, 34)), ((-1, -6, -50.6), (11, 6, -10))]
def shoulder():
    P = [hull_z([(1, 7.8, 7.2), (4.4, 10.3, 9.3), (19, 10.3, 9.3), (21.7, 8, 9)], 'paint'), lathe([(.01, -21.6), (3.9, -21.6), (4.2, -21.2), (4.2, 0), (.01, 0)], (0, 0, 0), Z, 'steel', 0, 56), lathe([(.01, -1.6), (5.4, -1.6), (6.6, .2), (6.6, 2), (.01, 2)], (0, 0, 0), Z, 'frame', 0, 56)]
    P += [Fy(rr(-6.4, 6.6, 6.4, 17.4, 1.6), s*9.3-.7, s*9.3+.7, 'frame', .4, 3) for s in (1, -1)]+[sd((0, s*9.8, 12), s, 3.4, 1, 'steel', .3, 6) for s in (1, -1)]+[Wx(rr(-5, 8, 5, 10.4, .8), 9.8, 11, 'accent', .25)]
    return P
def hull_z(secs, m): return bevel(loft('block', [[(x, y, z) for x, y in rr(-w, -d, w, d, 1.6)] for z, w, d in secs], m), .7, 3, 25)
def arm_pivot(): return join('rec1arm_pivot', flat(shoulder()))
ARMP = [((-10.4, -9.3, 1), (10.4, 9.3, 21.7)), ((-4, -4, -21.7), (4, 4, 1))]
def arm_hose():
    P = moved(flat(forearm()), T(50.1, -66.1, 96))+moved(flat(shoulder()), T(55, -66.1, 167.6))+moved(flat(gripper()), T(29.4, -66.1, 52.6))
    P += [hose_([(-44, -66.1, 189), (-44, -66.1, 130), (-44, -66.1, 76), (-41.6, -66.1, 52), (-34, -66.1, 34), (-21, -66.1, 26.6), (-8, -66.1, 32), (.6, -66.1, 45), (4.4, -66.1, 56), (6, -66.1, 63.6)], 4.4, 1.9), *moved(tip((0, 0, 0), (.26, 0, 1)), T(6.2, -66.1, 64.4))]
    P += [moved([ring(4, 5.8, -1.6, 1.6, 'steel', .4, 48)], T(-44, -66.1, z))[0] for z in (184, 118)]
    return join('rec1arm_hose', flat(P))
ARMH = [((44, -76, 168), (66, -56, 189)), ((40, -72, 45), (62, -60, 168)), ((-6, -75, 46), (13, -57, 58)), ((13, -70, 48), (46, -62, 57)), ((-48, -70, 24), (-38, -62, 189)), ((-38, -70, 24), (2, -62, 46))]

# --- rack of three glass tubes --------------------------------------------------------------------------------------------------------------------
BC = (-76.6, -26.7); B3 = [(BC[0]+13.4*math.cos(a), BC[1]+13.4*math.sin(a)) for a in (math.radians(90+120*k) for k in range(3))]
def tube_rack():
    P = [rod(-55, -47, 24.4, 'paint', BC, 1, 128), rod(66, 74, 24.4, 'paint', BC, 1, 128), rod(-48, -32, 16.8, 'frame', BC, .6, 96), rod(51, 67, 16.8, 'frame', BC, .6, 96), rod(-40, 60, 5.4, 'steel', BC, .3, 48)]
    P += [o for c in B3 for o in (rod(-46, -31.4, 8.6, 'steel', c, .5), rod(50.4, 65, 8.6, 'steel', c, .5), sweep([(x, c[0]+4.4*math.cos(x*.3+c[0]), c[1]+4.4*math.sin(x*.3+c[0])) for x in np.linspace(-33, 52, 120)], .7, 'dark', n=10))]
    P += [o for k in range(3) for o in moved([Wx(rr(-6.4, 20, 6.4, 31, 1.6), 66.2, 73.8, 'paint', 1, 3), bolt((73.7, 0, 26.8), OX, 1.7, 1.2, 'steel', 'hex'), Wx(rr(-3.4, -16.4, 3.4, -13.4, .8), -47.6, 66.4, 'paint', .5, 3)], T(0, *BC) @ R(120*k, 'X'))]
    # the bars sit between the tubes, not over them
    P += crown(74, 1, 19.4, 6, BC, 1.3, .5)+crown(-55, -1, 19.4, 6, BC, 1.3, .5)+[rod(-56.6, -54, 9, 'frame', BC, .5), rod(73, 75.4, 9, 'frame', BC, .5), rod(75, 76.4, 3.4, 'dark', BC, .3, 32)]
    return join('rec1bpipe', flat(P))
def rack_glass():
    for c in B3: yield from glass_tube('textures/glass/glass1', c, 0, 7.8, -33, 52, 20)
RACK = [((-55, -97, -47), (-47, -56, -6)), ((66, -100, -50), (74, -53, 4)), ((-47, -92, -40), (66, -61, -8))]

# --- tanks -----------------------------------------------------------------------------------------------------------------------------------------
def torn_tank():
    """box tank 64 wide that something tore open at the bottom of the front"""
    b = bevel(loft('tank', [[(x, y, z) for x, y in rr(-w, -w, w, w, 5)] for z, w in ((-48, 32), (44, 32), (47, 30.6), (48, 28))], 'paint'), .6, 3, 30)
    hole = [(-15, -60), (-13.4, -36), (-8.6, -29), (-12, -18), (-8, -6), (-4, 4), (-2, 15), (1, 23), (3, 14), (7, 3), (6, -6), (10, -17), (8, -24), (12.6, -34), (13, -60)]
    cut(b, Fy(hole, -50, -20, 'dark', 0)); inner = Hz(rr(-29.6, -29.6, 29.6, 29.6, 3), -60, 45, 'dark', 0); cut(b, inner); P = [b]
    P += [sheet([(-32, -8), (-35, -14), (-41, -24), (-46, -36), (-49, -47)], [-21, -20, -20, -20, -19], [-8, -9, -11, -13, -15], thick=1.1, bow=1, seed=3, ragged=2.6, dent=.8, mat='paint'), sheet([(-32, -6), (-36, -14), (-41, -24), (-45, -36), (-47, -46)], [6, 8, 10, 12, 13], [21, 20, 20, 19, 17], thick=1.1, bow=1.2, seed=5, ragged=2.6, dent=.8, mat='paint')]
    P += [sheet([(-32, 24), (-35, 16), (-39.5, 7), (-42, 0)], [-8, -9, -10, -9], [0, -1.6, -3.6, -6], thick=1.1, bow=.6, seed=7, ragged=2, dent=.6, mat='paint', along=4), sheet([(-32, 24), (-35, 15), (-38, 5), (-43, -4), (-51, -9)], [1, 2.6, 5, 7, 9], [9, 11, 13, 13.6, 13], thick=1.1, bow=.8, seed=9, ragged=2.4, dent=.7, mat='paint')]
    P += [Fy(rr(-24, 32, 24, 42, 2), 31, 33, 'frame', .5, 3), Fy(rr(-22, -36, 22, 20, 3), 31, 32.8, 'frame', .5, 3), Wx(rr(-20, -34, 20, 34, 3), 31, 32.8, 'frame', .5, 3), Hz(rr(-14, -10, 14, 18, 3), 47, 49.4, 'frame', .6, 3), disc((0, 4, 49), Z, 8, 1.6, 'steel', .5, 56)]
    P += [bolt((x, 32.8, z), OY, 1.1, .8, 'steel', 'hex') for x in (-19, 19) for z in (-33, 17)]+[bolt((32.8, y, z), OX, 1.1, .8, 'steel', 'hex') for y in (-17, 17) for z in (-31, 31)]
    P += [sweep([(x, y, -45.4) for x, y in ((-15, -32.4), (-27, -32.4), (-31, -31), (-32.4, -27), (-32.4, 27), (-31, 31), (-27, 32.4), (27, 32.4), (31, 31), (32.4, 27), (32.4, -27), (31, -31), (27, -32.4), (14, -32.4))], 1, 'steel', n=12)]
    return join('rec1stank', flat(P))
OX, OY = Vector((1, 0, 0)), Vector((0, 1, 0))
TORN = [((-32, 28, -48), (32, 32, 48)), ((-32, -32, -48), (-28, 28, 48)), ((28, -32, -48), (32, 28, 48)), ((-28, -32, 24), (28, 28, 48))]
def big_tank():
    """tank 128 across with three deep dents, a ladder on its left side"""
    n = 180; dents = [(-math.pi/2, 26, 21, .52, 60), (-2.62, 40, 11, .34, 40), (-.55, 24, 10, .34, 52), (.4, -20, 5, .5, 40)]
    def radius(a, z, r):
        d = sum(D*max(0, 1-math.sqrt((((a-t+math.pi) % (2*math.pi)-math.pi)/w)**2+((z-h)/s)**2))**1.25 for t, h, D, w, s in dents); return r-d
    zs = [(-128, 61), (-126, 63.4), (-74, 63.4), (-73, 62.2), (-70, 62.2), (-69, 63.4)]+[(z, 63.4) for z in np.linspace(-62, 104, 60)]+[(110, 63.4), (111, 62.2), (114, 62.2), (115, 63.4), (126, 63.4), (128.6, 62.4)]
    ring_ = lambda z, r: [(radius(a, z, r)*math.cos(a), radius(a, z, r)*math.sin(a), z) for a in (2*math.pi*i/n for i in range(n))]
    low = [q for q in zs if q[0] <= -72]; top = [q for q in zs if q[0] >= -71]
    P = [loft('foot', [ring_(*q) for q in low], 'frame'), loft('tank', [ring_(*q) for q in top], 'paint')]
    P += [lathe(soft([(.01, 152.4), (10, 152.2), (26, 149.6), (42, 144), (54, 137), (61.6, 129.4), (62, 127.6), (.01, 127.6)]), (0, 0, 0), Z, 'paint', 0, n), ring(61, 65, 125.4, 129.4, 'frame', .7, n), ring(62, 65.6, -128, -122, 'steel', .7, n), disc((0, 0, 151), Z, 13, 3.4, 'frame', .7, 72), disc((0, 0, 154), Z, 5, 2, 'steel', .5, 6)]
    # upright seams and a hatch away from the dents, valves low down
    for a in (18, 108, 198): P += turned([Wx(rr(-2, -68, 2, 109, .6), 62.6, 64.4, 'frame', .4, 3)], a) if a != 198 else []
    P += turned([Wx(rr(-14, -116, 14, -82, 4), 61.6, 65.2, 'paint', .9, 3), Wx(rr(-9, -111, 9, -87, 2.4), 64.8, 66, 'dark', .5, 3)]+[bolt((65.2, y, z), OX, 1.4, 1, 'steel', 'hex') for y in (-11.6, 11.6) for z in (-113.4, -84.6)], 62)
    P += turned([bevel(cyl('stub', (60, 0, -98), X, 6, 9, 56, 'steel'), .8, 3), bevel(cyl('cap', (68, 0, -98), X, 8, 3, 56, 'frame'), .7, 3)], -40)
    # ladder
    for y in (-19, 15): P += [sweep([(-70.6, y, -128), (-70.6, y, 132), (-69, y, 135), (-62, y, 136)], 1.5, 'steel', n=20)]+[bevel(cyl('stay', (-71, y, z), X, 1.2, 12, 20, 'steel'), .2, 1) for z in (-104, -20, 60, 116)]
    P += [bevel(cyl('rung', (-70.6, -19, z), Y, 1.05, 34, 20, 'steel'), .15, 1) for z in np.arange(-118, 128, 12.3)]
    return join('rec1tank', flat(P))
BIGT = [('column', [(63*math.cos(a), 63*math.sin(a)) for a in np.linspace(0, 2*math.pi, 12, endpoint=False)], -128, 60), ('column', [(60*math.cos(a), 60*math.sin(a)) for a in np.linspace(0, 2*math.pi, 12, endpoint=False)], 60, 146)]
def spin_tank():
    n = 160; P = [lx([(.01, -128), (70, -128), (73, -125), (73, -17), (70.4, -9), (69, -8), (69, 8), (70.4, 9), (73, 17), (73, 134), (70, 142), (62, 153), (48, 160), (30, 163), (.01, 163.6)], 'paint', n=n), lx([(.01, -168.6), (42, -168.6), (48.6, -163), (49.6, -160), (49.6, -127), (.01, -127)], 'frame', n=128)]
    P += [lx([(72, x), (74.6, x+.8), (74.6, x+5.2), (72, x+6)], 'frame', n=n) for x in (-104, 28)]+[lx([(49, -150), (51.4, -149), (51.4, -143), (49, -142)], 'steel', n=128), rod(-171, -167, 20, 'steel', e=.8), rod(161, 166, 13, 'frame', e=.8), rod(165, 168, 5, 'steel', e=.5, n=6)]+crown(-168.6, -1, 34, 8, size=2.2)
    # the waist: a turning collar with a row of yellow plates
    P += [o for k in range(24) if k % 2 for o in moved([Hz(rr(-5.4, -8, 5.4, 8, .6), 68.2, 69.9, 'accent', .2)], R(15*k, 'X'))]
    P += [o for a in (150, 200) for o in moved([Hz(rr(44, -18, 92, 18, 5), 71, 73.2, 'paint', .8, 3), Hz(rr(52, -11, 84, 11, 3), 72.6, 74.2, 'frame', .6, 3)], R(a, 'X'))][:2]
    # two arms with claws, rusty brown like the frame that takes them
    for x in (-70, 84.6):
        P += [Wx([(-62, 2), (-122, 1.4), (-126, -4), (-126, -46), (-122, -52), (-62, -60), (-40, -56), (-40, 0)], x-12, x+12, 'frame', 1.6, 3), Wx([(-80, -10), (-114, -10), (-114, -42), (-80, -46)], x-13, x+13, 'paint', .9, 3)]
        P += [Wx([(-120, -1), (-124, 1.6), (-131, 6), (-149, -10), (-142, -18), (-132, -9), (-126, -8)], x-13, x+13, 'steel', 1.2, 3), Wx([(-120, -51), (-126, -45), (-132, -44), (-142, -34), (-149, -42), (-131, -60), (-124, -53.6)], x-13, x+13, 'steel', 1.2, 3)]
        P += [bolt((x+s*13, y, z), (s, 0, 0), 2, 1.4, 'steel', 'hex') for s in (1, -1) for y, z in ((-85, -15), (-109, -15), (-109, -38), (-85, -40))]
    return join('spintank', flat(P))
SPINT = [((-128, -53, -53), (150, 53, 53)), ((-128, -70, -28), (150, 70, 28)), ((-128, -28, -70), (150, 28, 70)), ((-168, -45, -45), (-128, 45, 45))]+[((x-13, -149, -60), (x+13, -60, 6)) for x in (-70, 85)]
def whistle_tip():
    """capsule 48 across with a quarter cut out of its middle"""
    b = lathe([(.01, -32), (18.6, -32), (20, -31), (24, -23), (24, 23), (20, 31), (18.6, 32), (.01, 32)], (0, 0, 0), Z, 'paint', 0, 128); cut(b, lathe([(.01, -16), (16.9, -16), (16.9, 16), (.01, 16)], (0, 0, 0), Z, 'dark', 0, 96), Hz([(0, 0), (-40, 0), (-40, -40), (0, -40)], -16, 16, 'dark', 0)); P = [bevel(b, .5, 2, 30)]
    P += [ring(23.4, 25, z-1.6, z+1.6, 'frame', .4, 128) for z in (-20.6, 20.6)]+[disc((0, 0, s*31.6), (0, 0, s), 12, 1.6, 'frame', .5, 64) for s in (1, -1)]+[disc((0, 0, s*33), (0, 0, s), 4.4, 1.4, 'steel', .4, 6) for s in (1, -1)]
    P += [bevel(cyl('core', (0, 0, -16.6), Z, 5, 33.2, 48, 'steel'), .2, 1)]+[ring(4.6, 14, z-.5, z+.5, 'steel', .2, 72) for z in (-10, -5, 0, 5, 10)]
    P += turned([Wx(rr(-7, -11, 7, 11, 1.8), 22.6, 24.8, 'frame', .6, 3)]+[bolt((24.6, y, z), OX, 1, .7, 'steel', 'hex') for y in (-5, 5) for z in (-9, 9)], 50)+turned([Wx(rr(-3.6, -3.4, 3.6, 3.4, 3.2), 22.8, 24.7, 'dark', .4, 3)], 0)
    P += turned([Wx([(-4+k*4.4, -4), (-1.6+k*4.4, -4), (1.6+k*4.4, 4), (-.8+k*4.4, 4)], 23, 24.4, 'accent', .15) for k in (-1, 0, 1)], 105)
    return join('whistletip', flat(P))
WHISTLE = [((-17, -17, -32), (17, 17, -16)), ((-17, -17, 16), (17, 17, 32)), ((0, -20, -16), (22, 20, 16)), ((-22, 0, -16), (0, 20, 16))]

# --- leaning arch -------------------------------------------------------------------------------------------------------------------------------------
ARCH = [(-113, -110), (-79, 9), (-70, 31), (-59, 51), (-46, 67), (-32, 81), (-1, 100), (33, 112), (79, 118)]; ARCH_ = [(-79, -110), (-49, 9), (-41, 31), (-30, 51), (-17, 67), (-2, 81), (14, 91), (33, 99), (54, 104), (79, 106)]
def lower_arch():
    """two legs and a vault; the opening is 96 wide with a round head"""
    f = smooth([(0, *p) for p in ARCH], 60); b = smooth([(0, *p) for p in ARCH_], 60)
    side = [(p[1], p[2]) for p in f]+[(p[1], p[2]) for p in b[::-1]]; body = Wx(side, -68, 68, 'paint', 0)
    head = [(-48, -150)]+[(-48*math.cos(a), 0+48*math.sin(a)) for a in np.linspace(0, math.pi, 41)]+[(48, -150)]; cut(body, Fy(head, -200, 100, 'paint', 0)); 
    # a corner knocked off one leg, a cable pipe up the other
    chip = [(x, y, z) for x, y, z in ((60, -112, -40), (76, -112, -30), (76, -80, -46), (58, -96, -12), (76, -104, 6), (76, -70, -14))]; me = bpy.data.meshes.new('chip'); bm = bmesh.new(); [bm.verts.new(v) for v in chip]; bmesh.ops.convex_hull(bm, input=bm.verts); bm.to_mesh(me); bm.free(); me.materials.append(body.data.materials[0]); c = bpy.data.objects.new('chip', me); bpy.context.collection.objects.link(c); cut(body, c)
    P = [bevel(body, 2, 3, 30), sweep(smooth([(-59, *p) for p in [(-114.4, -110)]+[(y-1.6, z+.6) for y, z in ARCH[1:]]], 80), 2, 'frame', n=20)]
    # steel shoe on each leg and a steel edge round the opening
    k = lambda z: (-113+(z+110)*34/119, -79+(z+110)*30/119)
    for s in (1, -1):
        P += [loft('shoe', [[(x, y, z) for x, y in ((min(s*46.4, s*69.6), k(z)[0]-1.6), (max(s*46.4, s*69.6), k(z)[0]-1.6), (max(s*46.4, s*69.6), k(z)[1]+1.6), (min(s*46.4, s*69.6), k(z)[1]+1.6))] for z in (-110, -84)], 'steel')]
        P += [bolt((s*x, k(z)[0]-1.6, z), (0, -1, .28), 1.9, 1.4, 'steel', 'hex') for x in (51, 65) for z in (-103, -91)]
    return join('recyclowerarch', flat(P))
ARCHS = [((min(s*48, s*68), -113, -110), (max(s*48, s*68), -70, -50)) for s in (1, -1)]+[((min(s*48, s*68), -96, -50), (max(s*48, s*68), -50, 20)) for s in (1, -1)]+[((-68, -66, 48), (68, -20, 80)), ((-68, -30, 80), (68, 79, 118))]
