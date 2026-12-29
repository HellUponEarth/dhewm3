# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Machine rooms and labs: folded arm on its pole, vertical pipe with an elbow, alarm light, glass capsule, loading platform, hazard gear cabinet."""
from hazard import *

def slab_x(q, w, m, e=.4, tp=1.2, s=3):
    """casting between x = -w and w with softened sides, outline (y, z)"""
    q = ccw(q); return bevel(loft('slab', [[(x, y, z) for y, z in (inset(q, k) if k else q)] for x, k in ((-w, tp), (-w+tp*.8, 0), (w-tp*.8, 0), (w, tp))], m), e, s, 22)
def hub(y, z, r, w, m='frame'):
    """pivot through a joint, seen from both sides"""
    out = []
    for s in (-1, 1): out += [disc((s*(w-.6), y, z), (s, 0, 0), r, 1.5, m, .3, 48), disc((s*(w+.7), y, z), (s, 0, 0), r*.68, .5, 'steel', .15, 40), disc((s*(w+1.1), y, z), (s, 0, 0), r*.3, .6, 'steel', .15, 6)]+[bolt((s*(w+.9), y+r*.84*math.cos(a), z+r*.84*math.sin(a)), (s, 0, 0), .42, .3) for a in round_(6)]
    return out

# ---- CPU complex: folded arm at the end of a 173 long pole ----
def cpu_arm():
    sec = [(0, -30.4), (4.4, -28.4), (6.4, -23.9), (6.9, 8.6), (-6.9, 8.6), (-6.4, -23.9), (-4.4, -28.4)]; P = []; edges = [-15.7, 18, 52, 88, 124, 157.6]
    for a, b in zip(edges, edges[1:]): P.append(H(ccw(sec), a+.12, b-.12, 'paint', .35, 3))
    P.append(H(ccw([(x*.9, y*.93-.6) for x, y in sec]), -15, 157, 'dark', 0))
    for s in (-1, 1):
        Q = lambda q, x0, x1, m, e=.15, k=2: W(ccw(q), *sorted((s*x0, s*x1)), m, e, k)
        for a, b in zip(edges, edges[1:]):
            P += [Q(rr(-16, a+6, 2, b-6, 2), 6.3, 7.0, 'frame', .2), Q(rr(-14.6, a+7.4, .6, b-7.4, 1.4), 6.6, 7.25, 'paint', .2)]+[bolt((s*6.8, y, z), (s, 0, 0), .6, .4) for y in (-20.6, 5.4) for z in (a+3, b-3)]
        P += [Q(rr(-12, z, -1, z+1.6, .7), 7.1, 7.4, 'dark', .1) for z in (28, 32, 36, 98, 102, 106)]
        P += [bevel(cyl('cable', (s*3.2, 9.4, -30), Z, .9, 187, 12, 'rubber'), .1, 1)]+[H(ccw([(s*1.6, 8.2), (s*4.8, 8.2), (s*4.8, 10.8), (s*1.6, 10.8)]), z, z+2, 'frame', .15) for z in edges[:-1]]
    head = [(-30.4, -15.7), (-30.4, -32), (-27.3, -37.5), (-26.7, -68), (-19.2, -73), (-7.5, -94.3), (3.1, -99.5), (8.6, -96.8), (8.6, -15.7)]; h = slab_x(head, 7.2, 'paint', .3, 1.0)
    for z in (-40, -46, -52, -58): cut(h, W([(-19, z), (-8, z+3), (-8, z+5.2), (-19, z+2.2)], 6.2, 20, 'dark', 0), W([(-19, z), (-8, z+3), (-8, z+5.2), (-19, z+2.2)], -20, -6.2, 'dark', 0))
    P += [h]+hub(-10, -26, 5.2, 7.2)+[bolt((s*7.2, y, z), (s, 0, 0), .7, .4) for s in (-1, 1) for y, z in ((-27, -19), (5, -19), (5, -62), (-23.4, -65), (5, -92), (-10, -86))]
    P += [W(rr(2.6, z, 6.6, z+7, .5), *sorted((s*7.0, s*8.0)), 'frame', .25) for s in (-1, 1) for z in (-84, -74, -48, -38)]
    link = [(-27.2, -70), (-43.3, -97.2), (-43.3, -106.2), (-47.4, -110.7), (-45, -117.5), (-39.6, -118.5), (-30, -124.6), (-25.3, -119.2), (-35.9, -111.5), (-35.9, -99), (-23.0, -78)]
    P += [slab_x(link, 2.6, 'frame', .25, .6)]+hub(-25.8, -74.4, 3.0, 2.8)+hub(-41.4, -112.4, 3.4, 2.6)+[bevel(cyl('ram', (0, -38.4, -103), (0, .56, .83), 1.5, 25, 20, 'steel'), .2, 2), bevel(cyl('sleeve', (0, -30.5, -91.4), (0, .56, .83), 2.3, 13, 24, 'paint'), .3, 2)]
    elbow = [(-16, -92.4), (-5.9, -90), (6, -97), (11.4, -103.5), (17.4, -112), (18.3, -124.8), (10, -127), (-5, -133.4), (-9.4, -122), (-19.8, -110.3), (-20, -100)]; P += [slab_x(elbow, 9.4, 'paint', .4, 1.6)]+hub(-6.4, -104, 7.2, 9.4)+hub(9.4, -118, 3.4, 9.2)
    foot = [(-34, -127.4), (-26.4, -124.6), (-18, -113.8), (-12, -117), (-4.6, -130), (.4, -146), (-3.4, -152.4), (-7.7, -156.7), (-14, -153), (-35, -134.6)]; P += [slab_x(foot, 7.4, 'frame', .4, 1.4)]+hub(-15.4, -126.6, 5, 7.6, 'paint')
    d = Vector((0, -.40, -.917)); at = lambda k: (0, -9.6+d.y*k, -112+d.z*k)   # wrist: turned collars on the axis between elbow and claw
    P += [bevel(cyl('wrist', at(k), d, r, h, 56, m), .3, 3) for k, r, h, m in ((-1, 10.2, 2.2, 'steel'), (1.4, 9.2, 2.0, 'dark'), (3.6, 10.0, 3.4, 'frame'), (7.2, 9.0, 1.2, 'dark'), (8.6, 9.8, 2.2, 'steel'))]
    P += [slab_x([(-34, -129), (-22, -120), (-17, -124), (-30, -133.6)], 8.3, 'paint', .3, .8), slab_x([(-9.6, -131), (-2.6, -134), (-1.4, -145), (-6, -151)], 8.0, 'paint', .3, .8), slab_x([(4, -100.4), (13.4, -110), (15.4, -122), (9.4, -123.4), (6, -112), (-1, -105)], 10.1, 'frame', .3, .8)]
    P += [W(ccw([(-27, -132), (-20, -137.4), (-18.6, -135.6), (-25.6, -130.2)]), *sorted((s*7.2, s*7.9)), 'dark', .15) for s in (-1, 1)]+[tube('hose', [(0, 8.4, -88), (0, 13, -96), (0, 19.4, -108), (0, 18, -118)], 1.2, 'rubber', .6, 14, .25, 1.1)]
    return join('cpuarm', P)
ARM = [('column', [(-6.9, -29), (6.9, -29), (6.9, 8.6), (-6.9, 8.6)], -80, 157.6), ('column', [(-9, -20), (9, -20), (9, 17), (-9, 17)], -132, -80), ('column', [(-7, -46), (7, -46), (7, -1), (-7, -1)], -156, -104)]

# ---- Recycling: pipe out of the floor, elbow, bolted flange ----
def elbow_pipe():
    R, t1 = 50., math.acos(.447); path = [(0., 40.)]+[(R*(1-math.cos(t1*k/28)), 40+R*math.sin(t1*k/28)) for k in range(1, 29)]; n = Vector((math.sin(t1), math.cos(t1))); end = Vector(path[-1])+n*9.4; line = [(0., -72.), (0., -30.), (0., 0.)]+path+[tuple(end)]
    def along(r, a, b, m, sides=72, shift=(0, 0), e=0):   # hose of radius r that follows points a..b of the centre line, moved sideways by shift = (x, outwards from the bend)
        rings = []
        for i in range(a, b):
            p = Vector(line[i]); u, v = Vector(line[max(i-1, 0)]), Vector(line[min(i+1, len(line)-1)]); d = (v-u).normalized(); o = Vector((-d.y, d.x)); rings.append([(shift[0]+r*math.cos(k), p.x+(shift[1]+r*math.sin(k))*o.x, p.y+(shift[1]+r*math.sin(k))*o.y) for k in round_(sides)])
        return loft('pipe', rings, m)
    P = [along(16, 1, len(line), 'paint'), bevel(turned([(16.6, -72), (16.6, -9)], 'accent', 72), .4, 3)]
    P += [cyl('hole', (16.2*math.cos(a), 16.2*math.sin(a), z), (math.cos(a), math.sin(a), 0), 1.35, .55, 14, 'dark') for j, z in enumerate((-46, -41.4, -36.8)) for a in round_(20, (j % 2)*.157)]+[ring(16, 17.6, z, z+2.4, 'frame', .3, 72) for z in (-72, -56, -30, -13)]
    for z in (-8, 32):
        P += [ring(15.8, 20, z, z+8, 'frame', .5, 72)]+[bolt((20*math.cos(a), 20*math.sin(a), z+4), (math.cos(a), math.sin(a), 0), .9, .6) for a in round_(14, .22) if abs(math.sin(a)-1) > .15]+[H(ccw([(s*18, -3.4), (s*24, 0), (s*24, 6), (s*18, 8)]), z+1, z+7, 'frame', .4, 3) for s in (-1, 1)]
    P += [H(rr(-4, 14, 4, 26, 1), -8.6, 4.6, 'frame', .4, 3), bevel(cyl('ram', (0, 19.4, 4), Z, 2.4, 25, 28, 'steel'), .2, 2), bevel(cyl('sleeve', (0, 19.4, 9), Z, 3.2, 9, 28, 'paint'), .3, 2), H(rr(-10, 12, 10, 22, .8), 28, 44, 'paint', .5, 3), F(rr(-8, 30, 8, 42, .8), 21.6, 22.6, 'frame', .2), F(rr(-6, 32, 1, 40, .5), 22.4, 23, 'dark', .1)]+[disc((4.6, 22.4, z), (0, 1, 0), 1.3, .9, 'steel', .2, 24) for z in (33.6, 38.4)]
    P += [along(1.85, 0, len(line)-1, 'steel', 20, (s*21, 2)) for s in (-1, 1)]
    # flange at the end of the elbow, turned into its direction
    M = Matrix.Translation((0, end.x, end.y)) @ Matrix.Rotation(-t1, 4, 'X'); f = [bevel(turned([(15.8, -4), (17.4, -3.4), (17.4, -.6), (20.2, 0), (20.2, 5.6), (18.4, 6.6), (18.4, 11.4), (16.4, 13), (15.4, 13.6), (.01, 14.6)], 'frame', 72), .3, 3, 25), ring(9.6, 11.4, 13.6, 15.2, 'steel', .3, 56), disc((0, 0, 14.2), Z, 3.4, 1.6, 'steel', .4, 6)]
    for a in round_(16): f += [bolt((18.9*math.cos(a), 18.9*math.sin(a), 5.7), Z, .8, .7), moved([W([(17, -3.2), (19.8, -.2), (17, -.2)], -.35, .35, 'frame', .08, 1)], Matrix.Rotation(a, 4, 'Z'))[0]]
    P += moved(f, M); return join('elbowpipe', P)
ELBOW = [('column', [(20*math.cos(a), 20*math.sin(a)) for a in round_(8, .39)], -72, 56), ((-19, -4, 56), (19, 34, 84)), ((-19, 20, 72), (19, 54, 106))]

# ---- alarm light under a ceiling ----
def alarm_light():
    P = [bevel(turned([(5.2, 0), (5.2, -1.2), (4.7, -2.0), (4.7, -4.6), (4.2, -5.2), (4.2, -6.4), (3.7, -6.9), (3.2, -6.9)][::-1], 'paint', 64), .15, 3, 25)]+[ring(4.6, 4.95, z, z+.4, 'frame', .08, 64) for z in (-2.6, -3.5, -4.4)]
    P += [loft('glass', [[(r*math.cos(a), r*math.sin(a), z) for a in round_(64)] for r, z in ((.01, -14.0), (.8, -13.92), (1.6, -13.6), (2.3, -13.0), (2.75, -12.2), (2.95, -11.3), (2.95, -6.8))], 'lamp')]+[ring(2.9, 3.05, z, z+.22, 'lamp', .05, 64) for z in (-10.8, -9.9, -9, -8.1)]
    for a in round_(4):   # arm, cage wire and screws
        arm = [bevel(loft('arm', [[(x, w, z) for w, z in ((-1.0*k, 0), (1.0*k, 0), (1.0*k, d*.35), (.55*k, d), (-.55*k, d), (-1.0*k, d*.35))] for x, d, k in ((3.6, -5.9, 1), (5.4, -5.4, 1), (7.4, -2.4, 1), (11.2, -.55, .95))], 'paint'), .1, 2, 25), bolt((10.2, 0, -.7), (.18, 0, -1), .32, .22), H(rr(5.6, -.45, 8.4, .45, .3), -4.6, -.2, 'frame', .08)]
        wire = [Vector((r, 0, z)) for r, z in ((3.45, -6.8), (3.45, -11.4), (3.2, -12.6), (2.5, -13.6), (1.4, -14.3), (.1, -14.5))]; arm += [tube('wire', wire, .13, 'steel', .25, 10)]; P += moved(arm, Matrix.Rotation(a, 4, 'Z'))
    P += [ring(3.32, 3.58, z, z+.24, 'steel', .05, 64) for z in (-11.2, -8.6)]
    return join('alarm', P)
KLAXON = [((-11.4, -1, -2), (11.4, 1, 0)), ((-1, -11.4, -2), (1, 11.4, 0)), ((-4.6, -4.6, -14), (4.6, 4.6, 0))]

# ---- glass capsule lying along x, -11.6..22 ----
def capsule():
    P = []
    for s, x0 in ((-1, -2.6), (1, 13.0)):   # both ends: profile (radius, distance outwards)
        prof = [(7.75, 0), (8.45, 0), (8.45, .5), (8.8, .7), (8.8, 1.7), (8.45, 1.9), (8.45, 2.3), (8.8, 2.5), (8.8, 3.6), (8.6, 3.8), (8.6, 5.8), (8.0, 6.7), (6.4, 8.8), (5.6, 9.0), (.01, 9.0)]; o = turned(prof[:11]+[(.01, 5.8)], 'frame', 72); cap = turned([(.01, 5.7), (8.5, 5.7)]+prof[11:], 'paint', 72); inner = turned([(7.75, -1), (7.75, 4.4), (.01, 5.0)], 'dark', 72); cut(o, inner)
        end = [bevel(o, .1, 2, 30), bevel(cap, .1, 2, 30), ring(8.45, 8.78, 4.4, 5.2, 'frame', .08, 72), disc((0, 0, 8.9), Z, 2.4, .8, 'frame', .25, 40), disc((0, 0, 9.6), Z, 1.1, .3, 'steel', .08, 6), ring(2.7, 3.5, 8.9, 9.4, 'steel', .12, 48)]+[q for a in round_(8) for q in (disc((4.7*math.cos(a), 4.7*math.sin(a), 8.9), Z, .85, .45, 'frame', .12, 24), disc((4.7*math.cos(a), 4.7*math.sin(a), 9.3), Z, .4, .2, 'steel', .05, 6))]
        end += [H(ccw([(8.5*math.cos(a+d)*k, 8.5*math.sin(a+d)*k) for k, d in ((.98, -.06), (1.05, -.06), (1.05, .06), (.98, .06))]), .3, 3.7, 'steel', .06, 1) for a in round_(4, .785)]
        P += moved(end, Matrix.Translation((x0, 0, 0)) @ Matrix(((0, 0, s, 0), (0, 1, 0, 0), (1, 0, 0, 0), (0, 0, 0, 1))))
    P += [cyl('rod', (-2.8, 8.45*math.cos(a), 8.45*math.sin(a)), OX, .2, 16.0, 12, 'steel') for a in round_(4, .785)]
    P += [F(rr(15.6, 1.0, 19.0, 3.6, .3), -8.3, -8.95, 'frame', .1), F(rr(15.9, 1.3, 18.7, 3.3, .2), -8.9, -9.0, 'dark', .03, 1), F(rr(16.1, 1.6, 17.2, 3.0, .1), -8.95, -9.06, 'accent', .02, 1)]
    return join('capsule', P)
def capsule_glass():
    n = 32
    for i in range(n):
        a, b = 2*math.pi*i/n, 2*math.pi*(i+1)/n; p = lambda t, x: (x, 8.2*math.cos(t), 8.2*math.sin(t)); yield ('textures/sfx/chiglass1bluex', p(a, -2.6), p(b, -2.6), p(b, 13), p(a, 13), ((i/n*3, 0), ((i+1)/n*3, 0), ((i+1)/n*3, 1), (i/n*3, 1)))
CAPSULE = [((-11.6, -6.4, -6.4), (22, 6.4, 6.4)), ((-8.4, -8.6, -3.6), (18.8, 8.6, 3.6)), ((-8.4, -3.6, -8.6), (18.8, 3.6, 8.6))]

# ---- loading platform: cart with a flat steel deck on castors, a yellow hoop at each end. The top stays at z = 13.4, where the levels put things down ----
def platform():
    P = [H(rect(-45.6, -25.6, 45.6, 25.6), 9.4, 12.6, 'dark', .1)]
    for x0, x1 in ((-37, -13), (-12.4, 12.4), (13, 37)):   # deck plates with raised treads
        P += [H(rr(x0+.15, -17.2, x1-.15, 17.2, .6), 11.6, 13.1, 'paint', .2, 3)]+[bolt((x, y, 13.1), Z, .6, .25, 'steel', 'socket') for x in (x0+1.8, x1-1.8) for y in (-15.4, 0, 15.4)]
        n = 6; P += [H(ccw([(x+u*c-v*d, y+u*d+v*c) for u, v in ((-1.5, -.3), (1.5, -.3), (1.5, .3), (-1.5, .3))]), 13.0, 13.4, 'paint', .12, 1) for i in range(n) for j in range(8) for x, y in ((x0+3.6+i*(x1-x0-7.2)/(n-1), -13.2+j*3.77),) for c, d in (((.707, .707) if (i+j) % 2 else (.707, -.707)),)]
    for s in (-1, 1):
        o = H(ccw([(-37, s*17.6), (37, s*17.6), (37, s*25.4), (-37, s*25.4)]), 11.0, 13.4, 'paint', 0); cut(o, H(ccw([(-33, s*19.4), (33, s*19.4), (33, s*23.4), (-33, s*23.4)]), 12.6, 20, 'dark', 0)); P += [bevel(o, .25, 3, 30), H(ccw([(-32.6, s*19.7), (32.6, s*19.7), (32.6, s*23.1), (-32.6, s*23.1)]), 12.2, 13.0, 'rubber', .15)]
        P += [H(ccw([(s*37.4, -25.4), (s*45.6, -25.4), (s*45.6, 25.4), (s*37.4, 25.4)]), 11.0, 13.3, 'paint', .25, 3)]+[bolt((s*41.4, y, 13.3), Z, .7, .3) for y in (-12, 0, 12)]
        # rim: channel with a rubber buffer and stake pockets
        P += [F(rr(-45, 6.4, 45, 13.2, .6), *sorted((s*25.2, s*27)), 'paint', .3, 3), F(rr(-40, 8.6, 40, 11.2, .8), *sorted((s*26.8, s*28)), 'rubber', .35, 3), W(rr(-25, 6.4, 25, 13.2, .6), *sorted((s*45.2, s*46.8)), 'paint', .3, 3), W(rr(-20, 8.6, 20, 11.2, .8), *sorted((s*46.6, s*47.8)), 'rubber', .35, 3)]
        P += [F(rr(x-2, 6.0, x+2, 13.0, .5), *sorted((s*26.8, s*27.7)), 'frame', .2) for x in (-42.4, 42.4)]+[bolt((x, s*27.7, z), (0, s, 0), .5, .3) for x in (-42.4, 42.4) for z in (7.4, 11.8)]
        P += [H(rect(-44, s*16-2, 44, s*16+2), 6.4, 9.6, 'frame', .3), H(rect(s*30-2, -24, s*30+2, 24), 6.6, 9.6, 'frame', .3)]
        for t in (-1, 1):   # castor: plate, turntable, fork, wheel with a rubber tyre
            x, y = s*40.8, t*21.4; P += [H(rr(x-4, y-3.6, x+4, y+3.6, .6), 6.0, 7.0, 'steel', .15), bevel(cyl('ring', (x, y, 5.0), Z, 2.8, 1.2, 32, 'steel'), .2, 2)]+[F(ccw([(x-2.6, 5.4), (x+2.6, 5.4), (x+1.2, 1.6), (x-1.2, 1.6)]), y+k*1.35-.2, y+k*1.35+.2, 'frame', .08) for k in (-1, 1)]
            P += [bevel(cyl('tyre', (x, y-1.0, 2.35), Y, 3.1, 2.0, 40, 'rubber'), .35, 3), bevel(cyl('hub', (x, y-1.12, 2.35), Y, 1.9, 2.24, 32, 'steel'), .12, 2), cyl('axle', (x, y-1.9, 2.35), Y, .5, 3.8, 12, 'steel')]
            P += [bevel(cyl('cuff', (s*46., t*24.8, 13.0), Z, 1.5, 2.2, 28, 'frame'), .2, 2)]
        x = s*46.; hoop = [(x, -24.8, 13), (x, -24.8, 24), (x, -24.8, 36), (x, -24.8, 42.6), (x, -24.0, 45.2), (x, -21.6, 46.2), (x, -12, 46.2), (x, 0, 46.2), (x, 12, 46.2), (x, 21.6, 46.2), (x, 24.0, 45.2), (x, 24.8, 42.6), (x, 24.8, 36), (x, 24.8, 24), (x, 24.8, 13)]
        P += [tube('hoop', hoop, .85, 'paint', 1.0, 20), bevel(cyl('grip', (x, -10, 46.2), Y, 1.15, 20, 24, 'rubber'), .15, 2)]
    return join('platform', P)
PLATFORM = [((-47, -27.6, 0), (47, 27.6, 13.4)), ((-47, -25.8, 13.4), (-45, 25.8, 47)), ((45, -25.8, 13.4), (47, 25.8, 47))]

# ---- hazard gear cabinet: C-shaped side casings, two orange doors and a control panel between them, front at +y ----
def gear_cabinet():
    out = [(-28, 48.3), (-4.2, 3.1), (-.8, .2), (14, .2), (22, 9.1), (22, 34), (4, 54), (4, 74), (22, 94), (22, 118.9), (14, 127.8), (-.8, 127.8), (-4.2, 124.9), (-28, 79.7)]; q = ccw(out); P = []
    core = loft('core', [[(x, y, z) for y, z in (inset(q, k) if k else q)] for x, k in ((-20.8, 3.6), (-17.0, 0), (17.0, 0), (20.8, 3.6))], 'paint')
    for z in (30, 98): cut(core, loft('g', [[(x, y, z+d) for x, y in ((-30, -40), (30, -40), (30, 40), (-30, 40))] for d in (0, .5)], 'dark'))
    for s in (-1, 1):
        Q = lambda p, x0, x1, m, e=.2, k=2: W(ccw(p), *sorted((s*x0, s*x1)), m, e, k)
        band_ = [(-20.4, 50), (-1, 9.4), (11.4, 9.4), (14.4, 13), (14.4, 30.6), (-3.4, 51.6), (-3.4, 76.4), (14.4, 97.4), (14.4, 115), (11.4, 118.6), (-1, 118.6), (-20.4, 78)]; cut(core, Q(band_, 20.2, 40, 'dark', 0)); P += [Q(inset(ccw(band_), .7), 19.6, 20.7, 'frame', .25, 3)]
        for z in (17, 111): P += [disc((s*20.4, 6, z), (s, 0, 0), 4.6, .7, 'paint', .2, 48), W(rr(3.4, z-.6, 8.6, z+.6, .4), *sorted((s*21, s*21.3)), 'dark', .06, 1)]
        P += [Q([(-12.6+k*1.6, 58+k*5.2), (-7, 60.4+k*5.2), (-7, 62+k*5.2), (-12.6+k*1.6, 59.6+k*5.2)], 20.5, 21.0, 'dark', .1) for k in range(3)]+[bolt((s*20.5, y, z), (s, 0, 0), .7, .4) for y, z in ((-17, 51.6), (-17, 76.4), (0, 12), (11.6, 14), (11.6, 29), (0, 116), (11.6, 114), (11.6, 99), (-6, 54), (-6, 74))]
        P += [Q([(-1.6, 24), (.6, 24), (.6, 42), (-1.6, 42)], 20.5, 20.9, 'accent', .08, 1)]
        # brace beside the control panel
        br = [(3, 53), (21.6, 34.6), (25.0, 38.4), (25.0, 89.6), (21.6, 93.4), (3, 75)]; o = Q(br, 13.7, 17.4, 'frame', 0); cut(o, Q([(8.6, 52.6), (20.6, 41.2), (20.6, 61), (8.6, 61)], 5, 30, 'dark', 0), Q([(8.6, 67), (20.6, 67), (20.6, 86.8), (8.6, 75.4)], 5, 30, 'dark', 0)); P.append(bevel(o, .3, 3, 25)); P += [Q(rr(11, 62, 21, 66, .5), 17.2, 17.9, 'steel', .15)]
    P.append(bevel(core, .35, 3, 22)); P.append(W([(-1, 40), (21, 40), (21, 88), (-1, 88)], -13.8, 13.8, 'dark', 0))
    # doors: orange, chamfered, latch in the middle, two windows, hinges
    face = lambda p, y0, y1, m, e=.2, k=2, tp=0: bevel(loft('f', [[(x, y, z) for x, z in (inset(p, tp) if tp and y == y1 else p)] for y in (y0, y1)], m), e, k, 30) if e else loft('f', [[(x, y, z) for x, z in p] for y in (y0, y1)], m)
    for up in (0, 1):
        g = (lambda z: 128-z) if up else (lambda z: z); R = lambda x0, z0, x1, z1, r=.6: rr(x0, min(g(z0), g(z1)), x1, max(g(z0), g(z1)), r); prof = ccw([(21, 9.6), (26.4, 9.6), (32, 16.4), (32, 27.6), (24.4, 38.4), (21, 38.4)]) if not up else ccw([(y, 128-z) for y, z in [(21, 9.6), (26.4, 9.6), (32, 16.4), (32, 27.6), (24.4, 38.4), (21, 38.4)]]); d = W(prof, -13.4, 13.4, 'accent', 0)
        for s in (-1, 1): cut(d, face(R(s*8.2-3, 18.6, s*8.2+3, 25.4), 31.0, 40, 'dark', 0)); P.append(face(R(s*8.2-2.6, 19, s*8.2+2.6, 25), 30.4, 31.3, 'rubber', .1))
        P += [bevel(d, .45, 3, 22), face(R(-3.2, 17.4, 3.2, 26.6), 31.8, 32.7, 'frame', .2), face(R(-1.7, 19, 1.7, 25), 32.5, 33.3, 'steel', .2)]+[bolt((x, 32, g(z)), (0, 1, 0), .5, .3) for x in (-12, 12) for z in (17.6, 26.4)]+[face(R(s*9-2.4, 14.0, s*9+2.4, 15.2, .3), 28, 31.0, 'steel', .15) for s in (-1, 1)]
        P += [face(R(-14.4, 6.8, 14.4, 9.4), 19, 25.6, 'frame', .3), face(R(-14.4, 38.2, 14.4, 40), 19, 24.6, 'frame', .25)]
    # control panel: keypad with twelve keys, dark display, vent, print
    pn = face(rr(-13.2, 40.4, 13.2, 87.6, .8), 20.6, 25.0, 'lamp', 0); cut(pn, face(rr(-8.4, 64.6, 8.4, 84, .8), 23.8, 40, 'dark', 0), face(rr(-8.8, 43.6, 8.8, 58, .8), 23.6, 40, 'dark', 0)); P += [bevel(pn, .35, 3, 30), face(rr(-8.0, 65, 8.0, 83.6, .6), 23.4, 24.1, 'dark', .1), face(rr(-8.4, 44, 8.4, 57.6, .6), 23.2, 24.0, 'screen', .08, 1)]
    P += [face(rr(x-1.5, z-1.4, x+1.5, z+1.4, .4), 24, 24.9, 'frame', .15) for x in (-5, 0, 5) for z in (68, 72.2, 76.4, 80.6)]+[bolt((x, 25, z), (0, 1, 0), .55, .35, 'steel', 'socket') for x in (-11.4, 11.4) for z in (42.4, 61.4, 85.6)]
    # plate on the wall side
    P += [face(rr(-9, 56, 9, 72, 1.2), -27, -28.5, 'frame', .25, 3)]+[bolt((x, -28.4, z), (0, -1, 0), .7, .4) for x in (-7.4, 7.4) for z in (57.6, 70.4)]
    return join('gearcab', P)
GEAR = [((-17, -4, .5), (17, 22, 40)), ((-17, -4, 88), (17, 22, 127.5)), ('column', [(-19, -26), (19, -26), (19, 4), (-19, 4)], 48, 80), ((-19, -14, 25), (19, 4, 103)), ((-13.4, 4, 40), (13.4, 25, 88)), ((-13.4, 22, 10), (13.4, 32, 38)), ((-13.4, 22, 90), (13.4, 32, 118))]
