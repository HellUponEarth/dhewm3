# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resurrection of Evil: the coupling machine on the wall with its three turbines, and the three pieces of its arm that end in a plug head"""
from annex import *
from digs import hull

oct8 = lambda y0, z0, y1, z1, n: [(y0+n, z0), (y1-n, z0), (y1, z0+n), (y1, z1-n), (y1-n, z1), (y0+n, z1), (y0, z1-n), (y0, z0+n)]
def drum(c, ax, r, h0, h1, m='paint', bands=()):
    """round housing with rolled ends and raised bands"""
    q = [(.01, h0), (r-1.6, h0), (r-.5, h0+.5), (r, h0+1.6), (r, h1-1.6), (r-.5, h1-.5), (r-1.6, h1), (.01, h1)]; P = [lathe(q, c, ax, m, .15, 72)]
    return P+[lathe([(r-1, a), (r+.55, a), (r+.75, a+.3), (r+.75, b-.3), (r+.55, b), (r-1, b)], c, ax, k, .1, 72) for a, b, k in bands]
def dial(c, ax, r, d=.0):
    """end cap: flange with bolts, a sunken disc with twelve cooling slots and the slotted lock in the middle"""
    V = Vector(ax); q = V.to_track_quat('Z', 'Y').to_matrix().to_4x4(); q.translation = Vector(c); f = Hz([(r*.8*math.cos(t), r*.8*math.sin(t)) for t in np.linspace(0, 2*math.pi, 72, endpoint=False)], -.6, 1.0, 'frame', 0)
    cut(f, *flat([moved([Hz(rr(r*.42, -r*.032, r*.7, r*.032, r*.03, 4), .1, 3, 'dark', 0)], R(a*30, 'Z')) for a in range(12)]))
    P = [lathe([(r*.78, -.6), (r-.5, -.6), (r, 0), (r, 1.2), (r-.7, 2.2), (r*.82, 2.2), (r*.78, 1.6)], (0, 0, 0), Z, 'paint', .12, 72), f, lathe([(.01, .6), (r*.27, .6), (r*.27, 1.9), (r*.2, 2.4), (.01, 2.4)], (0, 0, 0), Z, 'steel', .12, 48)]
    P += [moved([Hz(rr(-r*.17, -.35, r*.17, .35, .2), 2.2, 2.55, 'dark', 0)], R(25, 'Z'))[0]]+[bolt((r*.9*math.cos(a), r*.9*math.sin(a), 2.1), Z, .9, .5, 'steel', 'hex') for a in np.linspace(.2, .2+2*math.pi, 9)[:-1]]
    return moved(P, q)
def tag(q, y, m='accent'):   # orange cover in a wall that looks along -y: two slots, a hole, its screws
    x0, z0, x1, z1 = q; p = Fy(rr(x0, z0, x1, z1, 1, 4), y-.9, y+.5, m, 0); w, h = x1-x0, z1-z0
    cut(p, *[Fy(rr(x0+w*k-1.5, z1-h*.38, x0+w*k+1.5, z1+2, 1.2, 4), y-3, y+3, 'dark', 0) for k in (.16, .84)], Fy([(x0+w*.52+1.9*math.cos(t), z0+h*.2+1.9*math.sin(t)) for t in np.linspace(0, 2*math.pi, 24, endpoint=False)], y-3, y+3, 'dark', 0))
    return [bevel(p, .2, 2, 30)]+[bolt((x, y-.9, z), (0, -1, 0), .7, .35, 'steel', 'socket') for x in (x0+1.7, x1-1.7) for z in (z0+1.7,)]

# --- first arm: two drums at a right angle to the flat arm between them ----------------------------------------------------------------------------------
def arm1():
    a, b = (.1, 0, 0), (119.1, 0, 0); P = drum(a, Y, 24.9, -28, 29.8, 'paint', [(17, 21, 'frame'), (23, 25, 'frame')])+dial((.1, -28.6, 0), (0, -1, 0), 20.2)
    P += drum(b, Y, 21.8, -30, 128.5, 'paint', [(33, 37, 'frame'), (40, 42, 'frame'), (118, 124, 'frame')])+dial((119.1, -29.8, 0), (0, -1, 0), 20.6)+[lathe([(8, 127), (17, 127), (17, 130), (15.6, 131), (9.4, 131), (8, 130)], b, Y, 'steel', .3, 60)]
    # arm: flat box that narrows towards the thin drum, cheeks that slope up to both drums, ribs on its two broad sides
    ring_ = lambda x, h: [(x, y, z) for y, z in rr(-8, -h, 28, h, 2, 5)]; P += [bevel(loft('arm', [ring_(0, 24.9), ring_(119, 21.8)], 'paint'), .4, 3, 30)]
    for x0, x1, h0, h1 in ((20, 34, 13, 17), (99, 86, 13, 17)): P += [bevel(hull('cheek', [(x0, -24, -h0), (x0, -24, h0), (x0, -6, -h1-3), (x0, -6, h1+3), (x0+(x1-x0)*.25, -24, h0-1), (x0+(x1-x0)*.25, -24, 1-h0), (x1, -7, -h1), (x1, -7, h1)], 'paint'), .8, 3, 25)]
    P += [Fy(rr(37, -17, 83, 17, 1.5, 5), -8.9, -7, 'frame', .3, 3)]+tag((40, -9, 80, 9), -8.8)
    P += [bolt((x, -8.8, z), (0, -1, 0), .9, .5, 'steel', 'hex') for x in (38.6, 81.4) for z in (-14, 14)]
    for s in (-1, 1):
        for y in (3, 8, 13, 18): P += [bevel(loft('rib', [[(x, y+u, s*(h+w)) for u, w in ((-1, -1), (1, -1), (.6, .9), (-.6, .9))][::s] for x, h in ((27, 24.2), (95, 22.4))], 'paint'), .2, 2, 30)]
        P += [bolt((x, y, s*(24.9-3.1*x/119)), (0, 0, s), 1.1, .6, 'steel', 'hex') for x in (33, 88) for y in (-4.6, 24.4)]
    # cover of the joint above, which the level holds a hand's width over the drum
    P += dial((.1, 128.6, 0), Y, 28)+[lathe([(.01, 126.4), (22, 126.4), (24, 127.6), (24, 128.6), (.01, 128.6)], a, Y, 'frame', .3, 72)]
    # hydraulic line along the bottom of the arm
    P += [sweep(bent([(22, 29, -10), (30, 29.6, -10), (92, 29.6, -8), (100, 28, -8)], 4), 1.1, 'rubber', n=16), sweep(bent([(22, 29, -14), (30, 29.6, -14), (92, 29.6, -12), (100, 28, -12)], 4), 1.1, 'rubber', n=16)]+[Fy(rr(x, -16.5, x+3, -6.5, .5), 27.5, 31, 'steel', .3) for x in (42, 74)]
    return join('hpm_arm1', flat(P))
ARM1_S = [('slab', [(.1+24.9*math.cos(t), 24.9*math.sin(t)) for t in np.linspace(0, 2*math.pi, 12, endpoint=False)], -31, 29.8), ('slab', [(119.1+21.8*math.cos(t), 21.8*math.sin(t)) for t in np.linspace(0, 2*math.pi, 12, endpoint=False)], -32, 128.5),
    ((20, -9, -23), (100, 28, 23)), ('slab', [(.1+28*math.cos(t), 28*math.sin(t)) for t in np.linspace(0, 2*math.pi, 12, endpoint=False)], 126.4, 130.8)]

# --- third arm: the plug head -----------------------------------------------------------------------------------------------------------------------------
def head():
    q = [(13.5, -56), (54.9, -56), (78.9, -34), (78.9, 16), (74, 20), (18, 20), (13.5, 16)]; C = lambda d: corners(ccw([(x+(d if x < 40 else -d), y+(d if y < 0 else -d)) for x, y in q]), 1.4)
    b = loft('head', [[(x, y, z) for x, y in C(d)] for z, d in ((-13.9, 3.2), (-9.8, .1), (10.1, .1), (14.2, 3.2))], 'paint'); cut(b, Wx(rr(-31, -7.2, 13, 7.5, 1, 4), 75.2, 90, 'dark', 0)); P = [bevel(b, .35, 3, 25)]
    # socket with two rows of contacts, each in its own collar
    P += [Wx(rr(-31, -7.2, 13, 7.5, 1, 4), 74.6, 75.4, 'dark', 0)]+[lathe([(.01, 0), (2.5, 0), (2.5, .7), (1.75, 1), (1.7, 3.9), (1.2, 4.4), (.01, 4.4)], (75.3, y, z), X, 'steel', .1, 36) for y in (-25, -17, -9, -1, 7) for z in (-3.6, 3.4)]
    # stub of the joint with three rings and its flange
    P += drum((0, 0, -.6), X, 11.8, -16.1, 14, 'paint', [(-11, -9.6, 'frame'), (-8, -6.6, 'frame'), (-5, -3.6, 'frame')])+[lathe([(6, 9.5), (14, 9.5), (14.6, 10.1), (14.6, 14), (6, 14)], (0, 0, -.6), X, 'frame', .3, 72)]+[bolt((9.6, 13*math.cos(a), -.6+13*math.sin(a)), (-1, 0, 0), .8, .5, 'steel', 'hex') for a in np.linspace(0, 2*math.pi, 11)[:-1]]
    # small housing at the corner with two feed plugs
    P += [Hz(rr(14.9, -62, 21, -54, .8, 4), -9, 8.7, 'frame', .3, 3)]+[lathe([(.01, 0), (2.9, 0), (2.9, 1.6), (1.4, 3), (1.1, 5), (.01, 5)], (15, -59, z), (-1, 0, 0), 'steel', .12, 32) for z in (-6.6, 6.3)]+[hull('web', [(20.5, -58, -7), (20.5, -58, 6.8), (30, -55, -6), (30, -55, 6), (20.5, -55, -7), (20.5, -55, 6.8)], 'frame')]
    # cover with the warning stripes on top, ribbed cooling side, bottom plate
    P += [Hz(corners(ccw([(20, -47), (50, -47), (69, -29), (69, 12), (20, 12)]), 1.2), 13.6, 14.7, 'paint', .2, 2)]+[bolt((x, y, 14.6), Z, .7, .4, 'steel', 'socket') for x, y in ((22, -45), (49, -45), (67, -28), (67, 10), (22, 10))]
    P += [Fy(rr(24, z, 70, z+2, .7, 4), 19, 21.6, 'paint', .35, 3) for z in (-8, -4.4, -.8, 2.8, 6.4)]+[Hz(corners(ccw([(22, -44), (48, -44), (66, -27), (66, 8), (22, 8)]), 1.4), -14.6, -13.4, 'frame', .3, 3)]
    # five prongs on the slanted corner
    for x, y, z in ((58.2, -51.5, -4.1), (58.2, -51.5, 3.9), (64.7, -45.5, -.1), (71.2, -39.5, -4.1), (71.2, -39.5, 3.9)):
        P += [Wx([(y+u, z+v) for u, v in rr(-1.5, -3.4, 1.5, 3.4, 1, 4)], x-5, x+4, 'frame', .3, 3), Wx([(y+u, z+v) for u, v in rr(-.55, -2.3, .55, 2.3, .4, 4)], x, x+12, 'steel', .2, 3)]
    return join('hpm_arm3', flat(P))
def head_ink(v, p, c):
    """orange cover with black diagonals and a plain field for the sign in the middle"""
    x, y, z = p.T; o = (z > 14.25) & (x > 19) & (x < 70) & (y < 12.5) & (y > -47.5); m = (x > 34) & (x < 56) & (y > -26) & (y < -8); c = np.where(o[:, None], np.array((.42, .11, .018), 'f4'), c)
    return np.where((o & ~m & (np.modf((x+y)/6+40)[0] < .42))[:, None], np.array((.02, .02, .018), 'f4'), c)
HEAD_S = [('column', [(13.5, -56), (54.9, -56), (78.9, -34), (78.9, 16), (74, 20), (13.5, 20)], -13.9, 14.2), ([(11.8*math.cos(t), -.6+11.8*math.sin(t)) for t in np.linspace(0, 2*math.pi, 10, endpoint=False)], -16.1, 14), ((58, -53, -7.6), (83, -38, 7.4))]

# --- second arm: upright post with the yellow ribbed belt, foot with the plug sockets ---------------------------------------------------------------------
def shaped(rows, r, m, e=.5):
    """post of boxes with round corners: rows of (z, x0, y0, x1, y1)"""
    return bevel(loft('post', [[(x, y, z) for x, y in rr(x0, y0, x1, y1, r, 5)] for z, x0, y0, x1, y1 in rows], m), e, 3, 22)
def arm2():
    c = (.1, 0, -.1); P = [shaped([(-213.1, -16, -23.8, 16, 24.2), (-185.4, -16, -55.8, 41, 24.2), (-153.4, -16, -55.8, 41, 24.2), (-109.1, -16, -23.9, 16, 24.2), (-37.2, -16, -23.9, 16, 24.2), (-8, -22.6, -23.9, 22.6, 24.2)], 1.6, 'paint')]
    # drum at the top: open bearing towards the next arm, a grille with three spokes at its back
    P += [lathe([(19.4, -32.4), (21.6, -32.4), (24.9, -29.4), (24.9, 26.6), (22.4, 31), (19.4, 32)], c, Y, 'paint', .4, 84), lathe([(.01, -24), (19.6, -24), (19.6, -22), (.01, -22)], c, Y, 'dark', .1, 60), lathe([(17.6, -31.6), (19.8, -31.6), (19.8, -22), (17.6, -22)], c, Y, 'steel', .2, 84), lathe([(.01, -28), (5, -28), (5, -23), (.01, -23)], c, Y, 'steel', .3, 48)]
    P += [lathe([(8, -22), (15, -22), (15, -25), (14, -26), (9, -26), (8, -25)], c, Y, 'frame', .2, 60)]+[bolt((.1+11.5*math.cos(a), -26, -.1+11.5*math.sin(a)), (0, -1, 0), 1.1, .7, 'steel', 'hex') for a in np.linspace(0, 2*math.pi, 9)[:-1]]
    g = Fy([(.1+19.6*math.cos(t), -.1+19.6*math.sin(t)) for t in np.linspace(0, 2*math.pi, 72, endpoint=False)], 28, 29, 'dark', 0); P += [g, lathe([(.01, 28), (5.4, 28), (5.4, 31.4), (4.4, 32.4), (.01, 32.4)], c, Y, 'frame', .2, 48)]
    for a in (90, 210, 330): P += moved([bevel(hull('spoke', [(3, -2.4, 29), (3, 2.4, 29), (20, -3.8, 29), (20, 3.8, 29), (3, -1.8, 32), (3, 1.8, 32), (20, -3, 31.6), (20, 3, 31.6)], 'frame'), .3, 2, 25)], T(*c) @ R(-90, 'X') @ R(a, 'Z'))
    for x in np.arange(-17, 17.5, 2.8): h = math.sqrt(18.8**2-x*x); P += [Fy(rr(x-.35+.1, -h, x+.35+.1, h, .2), 28.8, 29.9, 'steel', 0)]
    # the belt: eight ribs that run up the front, over the drum and down the back
    path = [(16, -112), (16, -37.2), (21.6, -12.5)]+[(.1+25*math.cos(t), -.1+25*math.sin(t)) for t in np.linspace(-.3, math.pi+.3, 40)]+[(-21.4, -12.5), (-16, -37.2), (-16, -122)]
    P += [sweep([(x, y, z) for x, z in path], .95, 'accent', n=10) for y in np.linspace(-13.3, 13.3, 8)]+[Wx(rr(-17, z-2.6, 17, z+2.6, 1), *sorted((s*15.4, s*17.4)), 'frame', .4, 3) for s, z in ((1, -112), (-1, -122))]
    P += [bolt((s*17.4, y, z), (s, 0, 0), 1, .5, 'steel', 'hex') for s, z in ((1, -112), (-1, -122)) for y in (-14.6, 14.6)]
    # shallow covers on the sides, on the slope and round the foot
    P += [Fy(rr(-11, -98, 11, -52, 2, 5), -24.7, -23, 'frame', .3, 3)]+[bolt((x, -24.6, z), (0, -1, 0), .9, .4, 'steel', 'socket') for x in (-9, 9) for z in (-96, -54)]
    n = Vector((0, -44.3, 31.9)).normalized(); u = Vector((0, 31.9, 44.3)).normalized(); P += [bevel(hull('slope', [tuple(Vector((x, -23.9, -109.1))+u*-k+n*h) for x, k in ((-12, 8), (13, 8), (-12, 46), (24, 46)) for h in (-1, .9)], 'frame'), .3, 3, 25)]
    # motor on the shoulder: hexagon plate, neck, finned body
    d = Vector((37.5, 0, 21.2)).normalized(); o = Vector((26, -7.9, -134)); hx = Hz([(16.5*math.cos(t), 16.5*math.sin(t)) for t in np.linspace(0, 2*math.pi, 6, endpoint=False)], 1, 5.4, 'frame', .5, 3); q = d.to_track_quat('Z', 'Y').to_matrix().to_4x4(); q.translation = o; P += moved([hx], q)
    P += [lathe([(.01, 0), (13.6, 0), (13.6, 6.4), (12.6, 7.4), (9.6, 7.8), (8.7, 9.6), (8.7, 13), (10.4, 14.6), (12, 15), (12, 45.6), (10.6, 47.4), (.01, 47.4)], o, d, 'paint', .2, 72)]+[lathe([(11.4, 18+k*2.6), (12.9, 18+k*2.6), (12.9, 19.1+k*2.6), (11.4, 19.1+k*2.6)], o, d, 'frame', .1, 72) for k in range(9)]+[lathe([(6, 47), (8.6, 47), (8.6, 48.4), (6, 48.4)], o, d, 'steel', .2, 60)]
    # foot: the slab that carries the sockets, a cut corner beside the big socket
    b = Hz(corners(ccw([(-16, -135.9), (95, -135.9), (97, -133.9), (97, -96.9), (95, -94.9), (57.7, -94.9), (41, -55), (-16, -55)]), 1.2), -185.4, -153.4, 'paint', 0); cut(b, hull('low', [(60, -112, -150), (110, -112, -150), (60, -60, -150), (110, -60, -150), (58, -108, -159.9), (110, -108, -159.9), (58, -60, -159.9), (110, -60, -159.9)], 'dark'))
    P += [bevel(b, .6, 3, 25)]+[Wx(rr(-126, -181, -64, -158, 1.5, 4), -16.8, -15.4, 'frame', .3, 3), Fy(rr(-8, -181, 74, -158, 1.5, 4), -136.7, -135.4, 'frame', .3, 3)]+[bolt((-16.8, y, z), (-1, 0, 0), 1, .5, 'steel', 'hex') for y in (-123.4, -66.6) for z in (-178.4, -160.6)]
    # two level tubes behind a frame on top
    fr = Hz(rr(-6, -90, 38, -72, 1.4, 4), -154, -152.4, 'frame', 0); cut(fr, *[Hz(rr(-3.6, y, 35.6, y+5.6, 1, 4), -160, -150, 'dark', 0) for y in (-88, -79.6)]); P += [bevel(fr, .25, 2, 30)]+[sweep([(-3.4, y, -153), (35.4, y, -153)], 1.9, 'lamp', n=20) for y in (-85.2, -76.8)]+[Hz(rr(12, -89.4, 17, -72.6, .6), -153, -150.6, 'steel', .3)]
    # big socket with a yellow collar, twin pipes, flat socket, clamp on the corner
    s = (45, -79.9, -172.1); P += [lathe([(8.6, 6), (8.6, 52), (10.2, 52), (10.8, 51.2), (10.8, 47), (10, 46), (10, 24), (11.6, 22.4), (12.3, 21), (12.3, 0), (.01, 0), (.01, 6)], s, X, 'paint', .15, 72), lathe([(11.8, 9), (12.8, 9), (12.8, 17), (11.8, 17)], s, X, 'accent', .2, 72)]+[lathe([(9.6, 27+k*3), (10.8, 27+k*3), (10.8, 28.4+k*3), (9.6, 28.4+k*3)], s, X, 'frame', .15, 72) for k in range(6)]+[disc((50, -79.9, -172.1), X, 8.8, 2, 'dark', .1, 48)]
    P += [lathe([(3, 0), (3, 31), (4.2, 31), (4.6, 30), (4.6, 0)], (94.8, y, -164.1), X, 'steel', .15, 36) for y in (-126.9, -111.9)]+[disc((94.4, y, -164.1), X, 3.4, 2, 'dark', .05, 24) for y in (-126.9, -111.9)]+[Wx(rr(-134, -170.6, -105, -157.6, 2, 5), 94, 98.6, 'frame', .4, 3)]
    f = Wx(rr(-130.4, -182.2, -107.4, -176, 2.4, 6), 96, 125.5, 'steel', 0); cut(f, Wx(rr(-128.6, -180.6, -109.2, -177.6, 1.2, 5), 100, 130, 'dark', 0)); P += [bevel(f, .25, 2, 30), Wx(rr(-133, -184, -105, -174.2, 3, 6), 94, 98.4, 'frame', .4, 3)]
    P += [Fy(rr(88.9, -183.4, 95, -159.6, 1, 4), -141.9, -134, 'frame', .4, 3), hull('clamp', [(80.5, -136.4, -180), (80.5, -136.4, -163), (90, -140.8, -182), (90, -140.8, -161), (90, -135, -182), (90, -135, -161)], 'frame')]+[lathe([(.01, 0), (2.2, 0), (2.2, 5), (1.6, 6), (.01, 6)], (95, -138.9, z), X, 'steel', .15, 24) for z in (-165.1, -178.1)]
    # yellow hand rails at the back with their feet, two plates with lamps, two lamps higher up
    for w in ([(-8, 24, -93), (-8, 33.6, -93), (-8, 40, -100), (-8, 40, -126), (0, 32.2, -133), (37, 32.2, -133), (46, 28, -133), (48, 22, -133), (46, 15.6, -133), (38, 12.2, -133), (27, 12.2, -133)], [(7, 24, -93), (7, 33.6, -93), (7, 40, -100), (7, 40, -118), (15, 32.2, -125), (32, 32.2, -125), (41, 28, -125), (43, 22, -125), (41, 15.6, -125), (33, 12.2, -125), (22, 12.2, -125)]): P += [sweep(bent(w, 5, 6), 2.6, 'accent', n=20), disc((w[0][0], 23.8, -93), Y, 4.6, 1.6, 'frame', .3, 36), disc((w[-1][0]-1, 12.2, w[-1][2]), X, 4.4, 1.8, 'frame', .3, 36)]
    for x in (0, 24): P += [Fy(oct8(x-4.6, -194, x+4.6, -145.2, 2.4), 23.4, 25.6, 'frame', .3, 3), Fy(oct8(x-7, -180, x+7, -159, 2), 23.6, 29.6, 'frame', .5, 3)]+[lathe([(.01, 0), (2.4, 0), (2.4, .7), (1.5, 1.5), (.01, 1.8)], (x, h, z), Y, 'lamp', .05, 32) for z, h in ((-187, 25.4), (-152, 25.4), (-169.6, 29.4))]
    for x in (-7, 7): P += [lathe([(2.9, 0), (4.6, 0), (4.6, 1), (3.8, 1.8), (2.9, 1.4)], (x, 24, -62), Y, 'steel', .15, 40), lathe([(.01, 0), (3, 0), (3, .9), (1.6, 1.9), (.01, 2.2)], (x, 24, -62), Y, 'lamp', .05, 40)]
    # three hoses below the foot
    for x, y, z, y1 in ((-7, -111.8, -205, -23.4), (1, -103.9, -199.2, -15.6), (9, -111.8, -205, -23.4)): P += [sweep(bent([(x, y, -184), (x, y, z), (x, y1, z)], 13, 10), 3.6, 'rubber', n=20), disc((x, y, -186.6), Z, 5, 2.4, 'steel', .4, 36), disc((x, y1-7, z), Y, 4.8, 3, 'steel', .4, 36)]
    P += [Hz(rr(-12, -74, 14, -68, 1), -211, -184, 'frame', .5, 3)]
    return join('hpm_arm2', flat(P))
def arm2_ink(v, p, c):
    """black and yellow diagonals: the back of the foot of the post, and the edge of the slab in the front"""
    x, y, z = p.T; yel, blk = (np.array(q, 'f4') for q in ((.42, .2, .03), (.02, .02, .018)))
    a = (x < -15.4) & (z < -128) & (z > -210) & (y > -20) & (y < 21); b = (z > -153.9) & (y < -117) & (y > -132) & (x > -12) & (x < 84); t = np.where(a, y+z, x+y)
    return np.where((a | b)[:, None], np.where((np.modf(t/8.4+60)[0] < .46)[:, None], yel, blk), c)
ARM2_S = [('slab', [(.1+25*math.cos(t), 25*math.sin(t)) for t in np.linspace(0, 2*math.pi, 12, endpoint=False)], -32.4, 32), ((-16, -24, -153.4), (16, 24.2, -8)), ((-16, -55.8, -190), (41, 24.2, -153.4)), ((-16, -23.8, -213.1), (16, 24.2, -190)), ((-16, -136, -185.4), (97, -55.8, -153.4)), ((97, -134, -184), (126, -69, -160)), ((22, -22, -146), (72, 6, -100))]

# --- the machine on the wall ------------------------------------------------------------------------------------------------------------------------------
def foot(y0, y1, big=False):
    """one of the three rounded feet, drawn from the side (x, z)"""
    if big: q = [(40, 2), (54, -18), (61.3, -27), (62, -39), (65, -50), (72, -63), (84, -71), (99, -72), (114, -68), (125, -60), (133, -48), (136, -32), (136, -13), (131, 0), (122, 11), (110, 18), (88, 26), (74, 36), (64, 47), (40, 47)]
    else: q = [(40, -12), (48, -16), (54.7, -16.8), (61.9, -27.8), (67.2, -40), (73.2, -51.9), (82, -60.6), (96, -64), (112.8, -60), (123.9, -48.9), (128, -32), (124.6, -14.7), (114, -3.8), (96, 0), (82.6, 3.5), (70.7, 14.1), (64, 32), (40, 32)]
    return Fy(corners(ccw(q), 5 if big else 4, 5), y0, y1, 'paint', 1.2, 3)
def turbine(z):
    c = (0, 120, z); r = lambda q, m, e=.15: lathe(q, c, X, m, e, 72)
    P = [r([(4, 35), (12.6, 35), (12.6, 39.2), (11.8, 40), (4, 40)], 'frame'), r([(4, 39), (9.4, 40), (8.5, 42.9), (8.5, 47), (4, 47)], 'steel')]
    P += [r([(.01, 46), (9.8, 46.6), (12, 48.4), (12.6, 50.4), (12.6, 74.4), (11.8, 76.4), (9.7, 78), (8.4, 78), (8, 77), (.01, 77)], 'paint'), r([(11.6, 54), (13.1, 54), (13.1, 57), (11.6, 57)], 'frame'), r([(11.6, 68), (13.1, 68), (13.1, 69.6), (11.6, 69.6)], 'frame')]
    P += [bolt((40, 120+10.6*math.cos(a), z+10.6*math.sin(a)), X, 1.1, .7, 'steel', 'hex') for a in np.linspace(.2, .2+2*math.pi, 9)[:-1]]+[Wx([(120+u, z+v) for u, v in rr(-5.4, k-.5, 5.4, k+.5, .4, 4)], 76.6, 77.7, 'dark', 0) for k in (-3, 0, 3)]
    return P
def machine():
    # wall plate and the dark keel behind it
    P = [Wx(rr(-96, -2, 96, 256, 2, 4), -4, 0, 'paint', .5, 3), Hz(ccw([(-96, -32), (-96, 64), (-16, 96), (0, 96), (0, -96), (-16, -96)]), -4, 0, 'dark', .4), bevel(loft('keel', [[(-65, -32, -16), (48, -32, -16), (48, 64, -16), (-65, 64, -16)], [(-94, -32, -3), (48, -32, -3), (48, 64, -3), (-94, 64, -3)]], 'frame'), .5, 2, 25)]
    P += [bolt((0, y, z), X, 1.7, 1, 'steel', 'hex') for y in (-90, 90) for z in (14, 66, 190, 246)]+[bolt((0, y, z), X, 1.7, 1, 'steel', 'hex') for y in (-30, 34) for z in (248,)]
    # housing with the sloping front, a hollow on its right where cables leave
    h = Fy(corners(ccw([(-1, -2), (62, -2), (64, 0), (64, 62.9), (32, 112.9), (32, 126), (0, 128), (-1, 128)]), 1.4), -32, 64, 'paint', 0); cut(h, Wx(rr(33, 14, 80, 47, 3, 5), 24, 90, 'dark', 0), Wx(rr(55, 56, 90, 96, 3, 5), 24, 90, 'dark', 0))
    P += [bevel(h, .9, 3, 25), Hz(rr(-2, -33.4, 34, 65.4, 1.6, 5), 121.4, 126.4, 'frame', .7, 3)]
    # round drive on the slope
    P += [lathe([(.01, 20), (24, 20), (24, 41), (22.4, 43), (22.4, 58), (21, 62), (18.6, 64), (.01, 64)], (0, 32, 88), X, 'paint', .3, 96), lathe([(22, 46), (23.4, 46), (23.4, 49.6), (22, 49.6)], (0, 32, 88), X, 'frame', .2, 96)]+dial((64, 32, 88), X, 18.6)
    # orange cover on the slope, two lamps below, ribbed insulators on the side
    n = Vector((50, 0, 32)).normalized(); M = Matrix((Vector((0, 1, 0)), n, Vector((-32, 0, 50)).normalized())).transposed().to_4x4(); M.translation = Vector((48, -12, 87.9)); g = tag((-13, -16, 10, 17), 0); P += moved(moved(g, R(180, 'Z')), M)
    for y in (-22, -10): P += [lathe([(3, 63), (5, 63), (5, 64.8), (4, 65.8), (3, 65)], (0, y, 44), X, 'steel', .2, 40), lathe([(.01, 63), (3.2, 63), (3.2, 64.4), (1.8, 65.6), (.01, 66)], (0, y, 44), X, 'lamp', .05, 40)]
    for x in (18, 46):
        P += [Fy(rr(x-6, 14, x+6, 68, 1.6, 5), -33, -31, 'frame', .3, 3), lathe([(.01, 16), (1.8, 16), (1.8, 66), (.01, 66)], (x, -36.4, 0), Z, 'steel', .1, 28)]+[lathe([(1, a), (3.4, a), (4.3, a+2), (4.3, a+4), (3.4, a+6), (1, a+6)], (x, -36.4, 0), Z, 'accent', .3, 44) for a in (20, 28.6, 37.2, 45.8, 54.4)]+[Fy(rr(x-2.6, z, x+2.6, z+3.4, .6), -38.6, -32, 'steel', .3) for z in (15.4, 63)]
    # shell behind, with ribs, and the pipe that comes out of the wall
    q = [(-1, -23), (9, -23), (15.8, -7.5), (21.1, 10.2), (23.2, 32), (21.1, 53.8), (15.8, 71.5), (9, 87), (-1, 87)]; P += [Hz(corners(ccw(q), 3, 6), 125.6, 187, 'paint', 1, 3), Hz(corners(ccw([(x+(1.4 if x > 0 else 0), y+(-1.4 if y < 10 else 1.4 if y > 60 else 0)) for x, y in q]), 3, 6), 179, 183.4, 'frame', .6, 3)]
    P += [lathe([(.01, 158), (9.6, 158), (10.4, 160), (15.6, 171), (16.2, 173), (16.2, 187), (15, 189), (.01, 189)], (14, 8, 0), Z, 'paint', .3, 72), sweep(bent([(14, 8, 186), (14, 8, 208), (-3, 8, 218)], 13, 12), 11.6, 'paint', n=48), lathe([(8, 0), (14.6, 0), (14.6, 3.4), (13, 4.4), (8, 4.4)], (14, 8, 188.6), Z, 'frame', .3, 72), lathe([(9, 0), (16.4, 0), (16.4, 2), (15, 3), (9, 3)], (-.4, 8, 216.4), X, 'frame', .3, 72)]
    P += [bolt((14+13*math.cos(a), 8+13*math.sin(a), 192.8), Z, 1.1, .7, 'steel', 'hex') for a in np.linspace(0, 2*math.pi, 11)[:-1]]
    # three gauge tubes and the grab rail
    for y, z1 in ((0, 170), (6, 168), (12.3, 171)): P += [sweep([(26, y, 125.6), (26, y, z1-1)], 1.35, 'steel', n=20)]+[lathe([(.01, a), (2.3, a), (2.3, b), (.01, b)], (26, y, 0), Z, m, .2, 28) for a, b, m in ((126, 130, 'frame'), (z1-8, z1-1, 'lamp'), (z1-1.4, z1, 'frame'))]
    P += [Wx(rr(-3, z, 15.4, z+2.6, .6), 20, 28.2, 'frame', .3) for z in (134, 156)]+[sweep(bent([(27.4, 12, 146), (27.4, 52, 146), (27.4, 52, 125.6)], 8, 9), 1.9, 'dark', n=20), disc((27.4, 52, 125.8), Z, 4, 1.6, 'frame', .3, 32)]
    # hoses out of the hollow
    for y, x, z, z1 in ((40, 45, 38, 5), (47, 50, 42, 5), (54, 47, 43, 5)): P += [sweep(bent([(23, y, z), (x+8, y, z), (x+8, y, z1)], 9, 9), 2.4, 'paint', n=20), disc((23.6, y, z), X, 4, 2.6, 'steel', .3, 32), lathe([(2, 0), (3.4, 0), (3.4, 4), (2, 4)], (x+8, y, 14), Z, 'steel', .2, 28)]
    # shield: octagon that rises to the raised bed of the turbines
    o = lambda x, y0, z0, y1, z1, n: [(x, y, z) for y, z in corners(ccw(oct8(y0, z0, y1, z1, n)), 3, 5)]; P += [bevel(loft('shield', [o(-1, 56, 24, 168, 200, 35), o(3, 56, 24, 168, 200, 35), o(16, 63.7, 31.7, 160.3, 192.3, 31), o(17.4, 66, 34, 158, 190, 30)], 'paint'), .8, 3, 20)]
    P += [bevel(loft('bed', [o(12, 78, 46, 146, 178, 22), o(17, 78, 46, 146, 178, 22), o(20, 80, 48, 144, 176, 20), o(30, 80, 48, 144, 176, 20), o(32.4, 82.4, 50.4, 141.6, 173.6, 19)], 'paint'), .5, 3, 20)]
    for z in (72, 112, 152): P += [Wx(corners(ccw(oct8(104, z-16, 136, z+16, 8.4)), 1.2), 31, 36, 'frame', .5, 3)]+turbine(z)
    P += [bolt((17, y, z), X, 1.8, 1.1, 'steel', 'hex') for y, z in ((104, 38), (128, 38), (153, 62), (153, 112), (153, 162), (128, 185), (104, 185))]+[bolt((32, y, z), X, 1.2, .7, 'steel', 'hex') for y in (88, 139) for z in (70, 92, 132, 154)]
    # drive box and the frame that ties the housing to the turbines
    t = lambda q, a=31.4, b=36.4: Wx(corners(ccw(q), 1, 4), a, b, 'frame', .4, 3); P += [t([(60, 69.5), (108, 69.5), (108, 75), (98, 75), (90, 84.5), (60, 84.5)], 24), t([(84, 80), (91, 80), (91, 114), (106, 109), (106, 114.6), (98, 119), (102, 125), (102, 148), (108, 149.4), (108, 154.4), (98.6, 154.4), (96.4, 148), (96.4, 124), (84, 115)])]+[bolt((36.4, y, z), X, 1.2, .7, 'steel', 'hex') for y, z in ((70, 77), (82, 77), (87.5, 106), (99, 140))]
    P += [Wx(rr(54, 52.6, 72, 68, 2, 5), 20, 40, 'paint', .6, 3)]
    # pale pipes in the lower corner of the shield
    for k in range(3): P += [sweep(bent([(18.6, 62-k*1.0, 52+k*7), (18.6, 72+k*5, 52+k*7-18), (18.6, 104+k*7, 34+k*5.2)], 6, 7), 1.7, 'paint', n=18)]
    P += [Wx(rr(94, 32, 98, 48, 1), 16, 21.4, 'steel', .4)]
    # on the wall plate: two coloured pipes with their socket, two double sockets, the sign
    q = [(-66, 157, 0), (-54, 157, 0)]; P += [Wx(oct8(-73, 130, -47, 166, 8), -1, 2.4, 'frame', .5, 3), lathe([(5, 0), (9.4, 0), (9.4, 3.2), (8, 4.4), (5, 4.4)], (1, -60, 143), X, 'steel', .3, 60), disc((1, -60, 143), X, 5.4, 2, 'dark', .1, 40)]
    P += [sweep(bent([(3.2, -65, 156), (3.2, -65, 222), (3.2, -31, 222), (3.2, -31, 257)], 9, 9), 3.2, 'paint', n=26), sweep(bent([(3.2, -55, 156), (3.2, -55, 211), (3.2, -20, 211), (3.2, -20, 257)], 9, 9), 3.2, 'paint', n=26)]+[Wx(rr(-70.4, z, -49.6, z+4.4, 1), -1, 7.4, 'steel', .5, 3) for z in (166, 196)]+[Wx(rr(-36.4, 236, -14.6, 240.4, 1), -1, 7.4, 'steel', .5, 3)]
    for z in (112, 57):
        P += [Wx(rr(-82, z-12, -38, z+12, 9, 8), -1, 2.6, 'frame', .6, 3)]
        for y in (-70, -50): P += [lathe([(5.4, 2), (8.4, 2), (8.4, 4.2), (7, 5.6), (5.4, 5)], (0, y, z), X, 'steel', .25, 56), lathe([(.01, 1), (5.8, 1), (5.8, 4), (3.4, 5.4), (.01, 5.9)], (0, y, z), X, 'lamp', .05, 56)]
    P += [Wx(rr(14, 224, 74, 252, 1.4, 4), -.6, 1.4, 'accent', .25, 2)]+[bolt((1.4, y, z), X, .9, .5, 'steel', 'socket') for y in (17, 71) for z in (227, 249)]
    # feet: two narrow ones, the wide one between them, covers with six bolts
    P += [foot(-31.6, 1), foot(31, 63.6), foot(1.4, 30.6, True)]+[bevel(cyl('pin', (96, -33, -32), Y, 11, 98, 60, 'steel'), .5, 2)]
    for s, y in ((-1, -31.6), (1, 63.6)): P += [lathe([(.01, -1), (25, -1), (25, 1), (23.6, 2.6), (15, 2.6), (14, 1.6), (12, 1.6), (12, 3.4), (.01, 3.4)], (96, y, -32), (0, s, 0), 'frame', .25, 84)]+[bolt((96+19.4*math.cos(a), y+s*2.5, -32+19.4*math.sin(a)), (0, s, 0), 1.9, 1.2, 'steel', 'hex') for a in np.linspace(.3, .3+2*math.pi, 7)[:-1]]
    return join('hpm', flat(P))
def machine_ink(v, p, c):
    """blue and red pipe on the wall plate, pale pipes on the shield, the three hoses"""
    x, y, z = p.T; c = np.array(c, 'f4'); near = lambda a, k: np.where(a[:, None], np.array(k, 'f4'), c); w = (x > .3) & (x < 7) & (y < -14) & (z > 152)
    blue = w & (((y < -60) & (z < 230)) | ((z > 217.5) & (z < 226) & (y < -26)) | ((z > 216) & (y < -26) & (y > -36))); c = near(w, (.33, .07, .03)); c = near(blue, (.05, .17, .33))
    c = near((x > 16.6) & (x < 20.6) & (y > 58) & (y < 121) & (z < 72) & (z > 30.8) & (x > 17.7), (.40, .40, .20))
    for a, k in ((40, (.09, .22, .13)), (47, (.11, .18, .32)), (54, (.32, .15, .16))): c = near((np.abs(y-a) < 2.7) & (x > 26) & (z < 46) & (z > 2), k)
    return c
HPM_S = [((-4, -96, 0), (0, 96, 256)), ('slab', [(0, 0), (64, 0), (64, 62.9), (32, 112.9), (32, 128), (0, 128)], -33, 64), ((0, 56, 24), (18, 168, 200)), ((18, 80, 48), (36, 144, 176)), ((36, 106, 58), (78, 133, 166)), ((0, -23, 128), (24, 87, 190)), ((40, 9, 66), (66, 55, 110)), ((0, -8, 190), (30, 24, 230)),
    ('slab', [(48, 0), (48, -16), (64, -34), (82, -61), (96, -64), (113, -60), (124, -49), (128, -32), (124, -14), (110, 0)], -34, 66), ('slab', [(64, 0), (72, -63), (92, -72), (114, -68), (133, -48), (136, -13), (110, 18), (64, 40)], 1, 31)]
