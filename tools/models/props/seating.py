# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mars City's waiting room set: seat, arm rest, small table and corner table. All stand on the floor at z = 0 and share the
cross beam at z 13.8 to 17.8, so any row of them lines up like the original set."""
from kit import *
X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1)

def extrude_y(name, poly, y0, y1, mat): return loft(name, [[(x, y0, z) for x, z in poly], [(x, y1, z) for x, z in poly]], mat)
def flat(name, poly, z0, z1, mat, taper=0.0):
    """(x,y) outline between two heights"""
    top = inset(poly, taper) if taper else poly
    return loft(name, [[(x, y, z0) for x, y in poly], [(x, y, z1) for x, y in top]], mat)

def roll(a, b, high, x0, x1, n=9):
    """one padded roll between two points of the side view (y,z), bulging to the left of a -> b"""
    a, b = Vector(a), Vector(b); d = b-a; up = Vector((-d.y, d.x)).normalized(); P = [a-up*.5, b-up*.5]
    P += [b-d*(i/n)+up*high*math.sin(math.pi*i/n)**.55 if 0 < i < n else (b if i == 0 else a) for i in range(n+1)]
    return bevel(plate('roll', [tuple(p) for p in P], x0, x1, 'rubber'), .55, 4, 40)

def leg(cx, cy, along, top, w=2.0):
    """T foot under a post: legs run both ways along x or y"""
    out = []; swap = along == 'x'
    def put(objs): return moved(objs, Matrix.Translation((cx, cy, 0)) @ (Matrix.Rotation(-math.pi/2, 4, 'Z') if swap else Matrix.Identity(4)))
    for s in (-1, 1):
        prof = [(1.2, 3.7), (9.3, .35), (12, .35), (12, 1.05), (9.5, 1.15), (2.0, 5.1), (1.2, 5.1)]
        l = plate('leg', [(y*s, z) for y, z in prof], -w+.25, w-.25, 'dark')
        cut(l, plate('c', [(y*s, z) for y, z in ((3.1, 3.75), (8.7, 1.35), (8.9, 1.0), (3.1, 3.45))], w-.45, w+1, 'dark'), plate('c', [(y*s, z) for y, z in ((3.1, 3.75), (8.7, 1.35), (8.9, 1.0), (3.1, 3.45))], -w-1, -w+.45, 'dark'))
        out.append(bevel(l, .16, 2)); out.append(bevel(cyl('foot', (0, 10.7*s, 0), Z, 1.35, .5, 20, 'rubber'), .1, 1)); out += bolt((0, 10.7*s, 1.06), Z, .5, .3, kind='sock')
    post = flat('post', rect(-w+.1, -1.9, w-.1, 1.9, .5), 3.6, top, 'dark')
    for s in (-1, 1): cut(post, plate('c', rect(-.9, 6.2, .9, top-1.4, .3), s*(w-.35), s*(w+1), 'dark'))
    out.append(bevel(post, .18, 2)); out.append(bevel(flat('collar', rect(-w-.05, -2, w+.05, 2, .55), 4.9, 5.7, 'steel'), .12, 2))
    out.append(bevel(flat('collar', rect(-w-.05, -2, w+.05, 2, .55), top-.9, top, 'steel'), .12, 2))
    return put(out)

def beam(x0, x1, y=0.0, ends=(True, True)):
    """hollow section that carries the seats, along x"""
    b = extrude_beam(x0+(.5 if ends[0] else 0), x1-(.5 if ends[1] else 0), y); out = [b]
    for on, x, s in ((ends[0], x0, 1), (ends[1], x1, -1)):
        if on: out.append(bevel(plate('cap', [(y+a, b_) for a, b_ in rect(-2, 13.8, 2, 17.75, .35)], min(x, x+s*.7), max(x, x+s*.7), 'rubber'), .15, 2)); out += bolt((x, y, 15.8), (-s, 0, 0), .45, .25, kind='sock')
    return out
def extrude_beam(x0, x1, y):
    b = plate('beam', [(y+a, c) for a, c in rect(-1.9, 13.9, 1.9, 17.7, .35)], x0, x1, 'dark')
    for s in (-1, 1): cut(b, loft('c', [[(x, y+s*1.6, z) for x, z in rect(x0+1.4, 15.1, x1-1.4, 16.5, .4)], [(x, y+s*3, z) for x, z in rect(x0+1.4, 15.1, x1-1.4, 16.5, .4)]], 'dark'))
    return bevel(b, .15, 2)

def seat():
    """32 x 32.5 x 35, sitter looks to -y"""
    P = beam(-17, 15); c = -1
    shell = [(-16, 18.3), (-15.2, 17.8), (6.3, 17.8), (7.3, 18.4), (15.1, 39.8), (16.5, 47.6), (16.1, 48.7), (14.7, 48.8), (12.9, 40.8), (4.4, 20.1), (-15.2, 20.1), (-16, 19.6)]
    b = plate('shell', shell, -15.6, 13.6, 'paint')
    for k in range(5):   # slots in the back rest, seen from behind
        t = .22+k*.075; y, z = 6.3+(15.1-6.3)*t, 17.8+(39.8-17.8)*t; d = Vector((8.8, 22)).normalized(); q = Vector((d.y, -d.x)); m = [Vector((y, z))+d*a+q*b_ for a, b_ in ((-.45, -.5), (.45, -.5), (.45, 1.5), (-.45, 1.5))]
        cut(b, plate('c', [tuple(p) for p in m], -9, 7, 'dark'))
    P.append(bevel(b, .3, 3, 24))
    out = inset(shell, -.22)
    for x0, x1 in ((-16, -15), (13, 14)): P.append(bevel(plate('rail', out, x0, x1, 'frame'), .16, 2, 24))
    # tuck and roll padding: three rolls on the pan, four on the back, one head roll
    x0, x1 = -14.5, 12.5
    for a, b_ in ((-15.1, -9.1), (-9.0, -3.0), (-2.9, 3.0)): P.append(roll((a, 20.05), (b_, 20.05), .95, x0, x1))
    A, B = Vector((4.75, 21.3)), Vector((12.75, 40.3))
    for k in range(4): P.append(roll(tuple(A+(B-A)*(k/4+.004)), tuple(A+(B-A)*((k+1)/4-.004)), 1.0, x0, x1))
    P.append(roll((13.1, 41.3), (14.5, 48.2), 1.05, x0, x1))
    for x in (-11, 9):   # brackets that clamp the shell on the beam
        P.append(bevel(plate('clamp', [(-3.6, 17.9), (-2.1, 17.0), (-2.1, 14.4), (2.1, 14.4), (2.1, 17.0), (3.6, 17.9)], x-1.1, x+1.1, 'steel'), .14, 2)); P += [bolt((x, s*2.1, 15.8), (0, s, 0), .4, .3) for s in (-1, 1)]
    for x in (-13, 11):
        for y, z, n in ((8.45, 23.2, 1), (14.0, 37.2, 1)): P.append(bolt((x, y+.1, z), (0, .93, -.37), .42, .25, kind='sock'))
    return join('modseat', P)

def arm():
    """4 x 24 x 28"""
    P = leg(0, 0, 'y', 25.2); h = plate('holder', [(-11.2, 26.2), (-10.4, 25.3), (10.4, 25.3), (11.2, 26.2), (11.2, 26.6), (-11.2, 26.6)], -1.7, 1.7, 'frame'); P.append(bevel(h, .15, 2))
    P.append(bevel(flat('pad', rect(-2, -12, 2, 12, .9), 26.5, 28, 'rubber', .18), .5, 4)); P += [bolt((0, y, 25.35), (0, 0, -1), .4, .25, kind='sock') for y in (-8, 8)]
    P.append(bevel(plate('clamp', rect(-2.05, 13.7, 2.05, 17.9, .5), -2.02, 2.02, 'steel'), .15, 2)); return join('modarm', P)

def top(outline, name='top'):
    """table top: laminate sheet in a dark rubber edge"""
    P = [bevel(flat(name, outline, 17.9, 19.9, 'rubber'), .35, 3, 30), bevel(flat('sheet', inset(outline, .8), 19.5, 20.1, 'paint'), .1, 2, 30)]
    P.append(bevel(flat('under', inset(outline, 1.6), 17.55, 18.2, 'dark'), .12, 1, 30)); return P

def table():
    """16 x 30 x 20"""
    P = leg(0, 0, 'y', 14.4)+beam(-8, 8)+top(rect(-7.1, -15, 7.1, 15, 1.0)); return join('modtable', P)

def corner():
    """47 x 47 x 20, an L that turns a row of seats by a right angle"""
    P = leg(-15, 0, 'y', 14.4)+leg(9, -24, 'x', 14.4)+beam(-23, 10.9, 0, (True, False)); P += moved(beam(-32, -2, 0, (True, False)), Matrix.Translation((9, 0, 0)) @ Matrix.Rotation(math.pi/2, 4, 'Z'))
    o = [(-5.2, -31), (23.2, -31), (24, -30.2), (24, 14.2), (23.2, 15), (-21.3, 15), (-22.1, 14.2), (-22.1, -14.2), (-21.3, -15), (-8, -15), (-6, -17), (-6, -30.2)]
    return join('modcorner', P+top(o))
