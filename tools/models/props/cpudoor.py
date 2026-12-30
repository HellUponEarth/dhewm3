# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Door frames of the CPU Complex, their lock display and the arches of its halls. Fronts face -y."""
from cages import *

DR = 'models/mapobjects/doors/'
def skin_(name, zs, mat, bev=.4, seg=3):
    """a casing from rings of (x, y) points at heights z"""
    return bevel(loft(name, [[(x, y, z) for x, y in q] for z, q in zs], mat), bev, seg, 26)
def lean(objs):
    """the wall behind the frame leans: y -6.9 at the floor, -1.9 at the top"""
    out = flat(objs)
    for o in out:
        for v in o.data.vertices: v.co.y += -4.4+.038*(v.co.z-8)
    return out

# ---- frame, the half at x > 0; the other one is its mirror image ----
def jamb(z):
    """x of the inner side at y = -6 and y = -30"""
    T = ((-58.2, 49.7, 52.7), (-20, 49.9, 52.9), (3.5, 49.2, 52.2), (31, 45.6, 48.6), (45, 44.4, 47))
    for (a, p, q), (b, r, s) in zip(T, T[1:]):
        if z <= b: t = (z-a)/(b-a); return p+(r-p)*t, q+(s-q)*t
def liner(z0, z1, y0, y1, out, back, mat, bev=.3):
    """plate on the inner side of the opening, following its slope"""
    zs = [z0]+[z for z in (-20, 3.5, 31) if z0+.5 < z < z1-.5]+[z1]; at = lambda z, y: jamb(z)[0]+(jamb(z)[1]-jamb(z)[0])*(-6-y)/24
    return skin_('liner', [(z, [(at(z, y0)-out, y0), (at(z, y1)-out, y1), (at(z, y1)+back, y1), (at(z, y0)+back, y0)]) for z in zs], mat, bev)
def frame():
    P = []
    # wall plate with raised panels, seams and bolts
    P += lean([F([(0, 46.4), (33, 46.8), (41, 48.6), (45, 44.8), (46.6, 31), (50.4, 3.5), (51, -20), (50.6, -58.2), (91, -58.2), (81.9, 74.7), (0, 74.7)], 3, 0, 'frame', .1)])
    for q in ([(74.4, -55.6), (87.6, -55.6), (86.0, -31), (74.4, -31)], [(74.4, -28.6), (85.8, -28.6), (84.0, -2), (74.4, -2)], [(75, 36), (82.4, 36), (81.0, 58), (73.6, 58)], [(68.6, 60.6), (79.6, 60.6), (79, 72), (58, 72)]):
        P += lean([F(q, .6, -1.5, 'paint', .45, 3), F(inset(q, 2.6), -1.3, -1.75, 'paint', .15, 1)][:1 if q[0][1] == 36 else 2]+[bolt((x, -1.7, z), (0, -1, 0), .55, .3, 'steel', 'socket') for x, z in inset(q, 1.4)])
    P += lean([F(rr(76.4, z, 83, z+1.3, .5), -1.6, -2.3, 'dark', .15) for z in (-21, -18, -15, -12)]+[F(rr(77.5, -47, 84, -41, .5), -1.6, -2.1, 'accent', .08, 1), F(rect(75.2, 0, 77.4, 34), -.2, -2.4, 'rubber', .5, 3), F(rect(78.4, 0, 80.2, 34), -.2, -2.0, 'rubber', .5, 3)]+[F(rr(74.4, z, 81.2, z+2.4, .4), -.4, -3, 'steel', .2) for z in (3, 16, 29)])
    # column: dark core, inner lining, outer casing
    P += [skin_('core', [(z, [(jamb(z)[0]+2.4, -4), (jamb(z)[1]+1.6, -28), (57, -31), (66, -31), (69.6, -25), (69.6, -4)]) for z in (-58.2, -20, 3.5, 31, 45)], 'dark', .2)]
    P += [liner(-58.2, 45, -5, -30, 0, 2.2, 'frame', .35), liner(-54, -25.4, -8, -27.6, .55, 1, 'paint'), liner(8, 27.6, -8, -27.6, .55, 1, 'paint'), liner(31.6, 42.6, -8, -27.6, .55, 1, 'paint'), liner(-24, 6.4, -18.4, -27.6, .55, 1, 'paint')]
    P += [liner(z, z+1.2, -11, -24.6, .9, .6, 'dark', .12) for z in (-50, -47.6, -45.2)]+[liner(z, z+1.3, -12.4, -16.8, .8, .5, 'lamp', .06) for z in (-37.4, -34.8)]+[liner(z, z+1.3, -20, -24.4, .8, .5, 'lamp', .06) for z in (-37.4, -34.8)]
    P += [bolt((jamb(z)[0]+(jamb(z)[1]-jamb(z)[0])*(-6-y)/24-.6, y, z), (-1, -.12, 0), .6, .35) for z in (-52.4, -27, 9.6, 26, 33.2, 41) for y in (-9.6, -26)]
    # foot, waist with rams and hoses, chest casing
    P += [skin_('foot', [(z, [(a, -22), (a, f+4.4), (a+4.6, f), (b-5.6, f), (b, f+8.6), (b, -5)]) for z, a, b, f in ((-58.2, 52.2, 72, -41.4), (-39, 52.8, 71.4, -41.0), (-33, 53.4, 70.8, -37.6), (-26.4, 53.6, 70.6, -30.6))], 'paint', .7, 4)]
    P += [F(rr(57.6, -55, 65.6, -42.4, 1), -40.8, -42.0, 'frame', .35, 3)]+[F(rr(59, -53.6+k*2.6, 64.2, -52.2+k*2.6, .5), -41.7, -42.3, 'dark', .12) for k in range(4)]+[bolt((x, -41.9, z), (0, -1, 0), .5, .3, 'steel', 'socket') for x in (58.5, 64.7) for z in (-54.1, -43.3)]
    P += [bevel(cyl('ram', (x, -31.6, -28), (0, 0, 1), 1.9, 17, 32, 'frame'), .3, 3) for x in (58.4, 65)]+[cyl('rod', (x, -31.6, -12), (0, 0, 1), 1.05, 16, 28, 'steel') for x in (58.4, 65)]+[ringed((x, -31.6, z), (0, 0, 1), 2.4, 1.5, 'steel', .25) for x in (58.4, 65) for z in (-25.4, -11.8)]
    P += [tube('hose', [(x, -29, -27), (x+.4, -34.6, -20), (x-.2, -33.4, -9), (x, -30, 2)], .85, 'rubber', .9, 14, .1) for x in (61.0, 62.6)]+[tube('lead', [(68.4, -26, -28), (69.6, -30.2, -18), (69.0, -28.6, -6), (68.4, -25, 2)], .7, 'dark', .9, 12), F(rr(56.2, -20.2, 67.2, -17.6, .5), -29, -33, 'frame', .3)]
    P += [skin_('waist', [(z, [(68.8, -26), (72.2, -22), (72.2, -5), (68.8, -5)]) for z in (-27, 3)], 'paint', .4)]
    S = ((-1, 54, 70.6, -34.6), (3.5, 52.6, 71.6, -38.6), (15.6, 51.6, 72.4, -42.4), (31.4, 49.6, 73, -45.4), (40.6, 49.0, 72, -43.4), (45.4, 50.0, 70, -38.6))
    P += [skin_('chest', [(z, [(a, -24), (a, f+7), (a+6.4, f), (b-6.8, f), (b, f+8.4), (b, -5)]) for z, a, b, f in S], 'paint', .8, 4)]
    P += [skin_('badge', [(z, [(a, f+.8), (a, f-.35), (b, f-.35), (b, f+.8)]) for z, a, b, f in ((5.6, 60.6, 64.2, -39.4), (15.6, 58.8, 65.0, -42.4), (31.4, 57.4, 65.4, -45.4), (38, 58.4, 64.4, -44.1))], 'frame', .2), F(rr(60, 21, 63.8, 22.8, .3), -43.6, -44.5, 'lamp', .06, 1), F(rr(60, 24.4, 63.8, 26.2, .3), -44.2, -45.1, 'lamp', .06, 1)]
    side = [(-33, 6), (-31.4, 4.6), (-21, 4.6), (-19.4, 6), (-19.4, 30), (-21, 31.4), (-31.4, 31.4), (-33, 30)]
    P += [W(ccw(side), 71, 75.0, 'paint', .6, 4), W(rr(-31, 21.4, -21.4, 29, .7), 74.8, 75.4, 'accent', .1, 1), W(rr(-31, 8, -21.4, 18.6, .7), 74.8, 75.5, 'frame', .25)]+[W(rr(-30, 9.4+k*2.2, -22.4, 10.6+k*2.2, .4), 75.3, 75.9, 'dark', .12) for k in range(4)]+[bolt((75, y, z), OX, .55, .35, 'steel', 'socket') for y, z in ((-32, 20), (-20.4, 20), (-32, 6.4), (-20.4, 6.4), (-32, 30), (-20.4, 30))]
    P += [W(rr(-17.4, -52, -7, -34, .8), 71.4, 73.2, 'frame', .3, 3), W(rr(-17.4, -24, -7, 0, .8), 71.6, 73.2, 'frame', .3, 3), W(rr(-17.4, 6, -7, 40, .8), 71.6, 73.4, 'frame', .3, 3)]
    # shoulder: two layers that turn the column into the lintel
    P += [F([(47.6, 43.6), (74, 43.6), (74, 46), (67.4, 58), (55, 68), (40.5, 72.5), (20, 72.5), (20, 48.4), (31, 48.4), (41, 50)], -1, -20, 'frame', .6, 3)]
    a = [(50.6, 47.4), (70, 47.4), (63.6, 57.4), (52.6, 65.6), (39.6, 70), (33, 70), (33, 50.6), (42, 51.6)]; b = [(51.4, 50), (64.6, 50), (59.4, 56.8), (50.4, 62.2), (39.4, 65.8), (34, 65.8), (34, 53.2), (42.4, 54)]
    P += [bevel(loft('shoulder', [[(x, y, z) for x, z in q] for q, y in ((a, -12), (a, -27), (b, -34.6))][::-1], 'paint'), .7, 4, 26), F(inset(ccw(b), 2.2), -34, -35.2, 'frame', .25), F(inset(ccw(b), 3.8), -35, -35.6, 'paint', .25)]+[bolt((x, -35.5, z), (0, -1, 0), .6, .35, 'steel', 'socket') for x, z in inset(ccw(b), 5.2)]
    P += [F([(64.6, 48.2), (69.2, 48.2), (63, 57.2), (59.6, 55)], -26, -31, 'frame', .4, 3)]
    # clamp that carries the hood
    q = [(-3, 49), (-23.6, 47.6), (-38, 47.6), (-57.6, 51.2), (-60, 54), (-60, 60), (-38, 75), (-19.4, 75.6), (-3, 75.6)]
    P += [W(ccw(q), 25.2, 32.4, 'paint', .8, 4), W(ccw(inset(ccw(q), 3)), 24.6, 33.2, 'frame', .4, 3), W(ccw(inset(ccw(q), 5.4)), 24.2, 33.7, 'paint', .4, 3)]+[bolt((33.7, y, z), OX, 1.0, .6) for y, z in ((-50, 58), (-42, 55), (-42, 63), (-30, 54), (-30, 68), (-16, 56))]
    P += [F(rr(26.4, 54.6, 31.2, 58.6, .5), -59.6, -60.6, 'accent', .12, 1), loft('strap', [[(x, y, z) for y, z in q] for x in (26.6, 31.0) for q in ([(-57, 61.4), (-41, 72.4), (-41.6, 73.6), (-57.6, 62.6)],)], 'frame')]
    # hood: three ribbed bays, cooling slots in front, a lamp trough below
    def arc(k): return [(-24+k*.2, 47.8+k*.6), (-39, 47.8+k), (-53.4+k, 50.4+k), (-57.6+k, 53.8+k*.6), (-58.2+k, 57.7), (-55.2+k*.7, 61.6-k*.7), (-49.4+k*.5, 65.4-k*.9), (-41.4+k*.3, 68.6-k), (-32, 70.8-k), (-24, 72-k), (-3, 72.4-k), (-3, 50)]
    P += [W(ccw(arc(.9)), 0, 25, 'dark', .1, 1)]
    for x0, x1 in ((.0, 7.2), (8.4, 15.6), (16.8, 24)): o = W(ccw(arc(0)), x0, x1, 'paint', 0); cut(o, F(rr(x0+1.4 if x0 else -2, 55, x1-1.4, 58.8, .6), -54, -70, 'dark', 0)); P.append(bevel(o, .5, 3, 26))
    P += [F(rect(0, 55.8+k*1.1, 24, 56.4+k*1.1), -55.4, -57.2, 'steel', .1, 1) for k in range(3)]+[bolt((x, -45.6, 67.0), (0, -.5, .87), .6, .5, 'steel') for x in (3.6, 12, 20.4)]
    P += [bevel(loft('step', [[(x, y, z) for x in (x0+1.2, x1-1.2) for y, z in ()] or [(x0+1.2, y, z), (x1-1.2, y, z), (x1-1.2, y+.4, z-1.4), (x0+1.2, y+.4, z-1.4)] for y, z in ((-38, 70.4), (-26, 72.6))], 'frame'), .2, 2) for x0, x1 in ((.6, 7.2), (8.4, 15.6), (16.8, 24))]
    P += [B(0, -39.6, 44.6, 23.2, -36, 49, 'frame', .4), B(0, -25.4, 44.6, 23.2, -21.8, 49, 'frame', .4), B(21, -39.6, 44.6, 24.6, -21.8, 49, 'frame', .4), B(0, -37, 46.0, 22, -24, 48.4, 'dark', .1)]+[bolt((x, y, 44.6), (0, 0, -1), .5, .35, 'steel', 'socket') for x in (4, 13, 22.4) for y in (-37.8, -23.6)]
    # grab rail with its brackets, and the thin rod that hangs from the clamp
    P += [tube('rail', [(56.2, -30, 5.8), (56.2, -44, 6.6), (56.2, -50.2, 11), (56.2, -51, 18), (56.2, -51, 33), (55.2, -50.8, 39.4), (47, -50.6, 47.4), (35, -50.4, 56)], 1.75, 'steel', .8, 28)]+[bevel(loft('grip', [[(56.2+x*k, y, z+w*.5*k) for x, w in ((-3.4, -6.4), (3.4, -6.4), (3.4, 6.4), (-3.4, 6.4))] for y, k in ((-36, 1), (-48, .9), (-53.6, .72))], 'accent'), .5, 3, 26) for z in (13.4, 37)]
    P += [ringed((56.2, -51, z), (0, 0, 1), 2.5, 1.2, 'frame', .25) for z in (18.4, 31.6)]+[ringed((56.2, -51, 25), (0, 0, 1), 2.15, 9, 'rubber', .3)]
    P += [bent('rod', [(42.8, -34, 54.6), (42.6, -39.8, 54.4), (38, -58.6, 44.9), (44.8, -57.6, 39.0), (50.3, -38.6, 48), (50.4, -34, 50)], .62, 1.6, 'steel', 14, 5), F(rr(40.8, 52.6, 44.6, 56.4, .6), -34, -36.6, 'frame', .25)]
    return join('cpuframe', flat(P))
def frame_quads():
    for m, z in (('cpudoor2light', 45.12), ('cpudoor2light2', 45.52)): yield (DR+m, (20.4, -35.34, z), (-20.4, -35.34, z), (-20.4, -26.16, z), (20.4, -26.16, z), ((1, 0), (0, 0), (0, 1), (1, 1)))
FRAME = [s for k in (1, -1) for s in [(tuple(min(k*a[0], k*b[0]) if i == 0 else a[i] for i in range(3)), tuple(max(k*a[0], k*b[0]) if i == 0 else b[i] for i in range(3))) for a, b in (((50, -38, -58.2), (72, -5, 48)), ((53, -53, 5), (59, -36, 42)), ((74, -8, -58.2), (90, -2, 74)))]]+[((-74, -36, 48), (74, -3, 74)), ((-32.4, -59, 48), (32.4, -36, 70))]

# ---- lock display on the right column, turned towards the player ----
CX, CY, CZ, US, UC = 58.65, -50.95, 7, .9066, -.422
def turned(objs):
    out = flat(objs)
    for o in out:
        for v in o.data.vertices: s, y, z = v.co; v.co = (CX+s*US-y*UC, CY+s*UC+y*US, z+CZ)
    return out
def at(s, y, z): return (CX+s*US-y*UC, CY+s*UC+y*US, z+CZ)
def display(back):
    """front of the display; the picture is at y = 0"""
    oct_ = lambda a, b, c: [(-a+c, -b), (a-c, -b), (a, -b+c), (a, b-c), (a-c, b), (-a+c, b), (-a, b-c), (-a, -b+c)]
    o = F(oct_(13.2, 12.9, 2.2), back, -.9, 'paint', 0); cut(o, F(rr(-10.2, -9.5, 10.2, 9.5, .7), .5, -9, 'dark', 0)); r = F(rr(-10.9, -10.2, 10.9, 10.2, 1), 0, -1.3, 'frame', 0); cut(r, F(rr(-9.9, -9.2, 9.9, 9.2, .6), .6, -9, 'dark', 0))
    P = [bevel(o, .5, 4, 30), bevel(r, .25, 3, 30), F(rect(-10.4, -9.7, 10.4, 9.7), .7, .18, 'screen', 0)]
    P += [F(rr(-5.6, 10.7, 5.6, 12.1, .4), -.7, -1.35, 'frame', .15), F(rr(-4.9, 11.1, 4.9, 11.7, .25), -1.2, -1.5, 'lamp', .05, 1), F(rr(2.6, -12.4, 7.4, -10.6, .4), -.7, -1.3, 'dark', .12)]+[F(rr(x, -12.2, x+1.6, -10.9, .3), -.8, -1.5, 'steel', .15) for x in (-8.4, -6.2, -4.0)]+[bolt((x, -.9, z), (0, -1, 0), .5, .3, 'steel', 'socket') for x in (-11.9, 11.9) for z in (-9.6, 9.6, 0)]
    return P
def lamp_quads(s=1):
    """door lamps on both inner sides and on the display, with the game's red and green glow"""
    w = ((0, 0), (1, 0), (1, 1), (0, 1))
    for k in (1, -1):
        q = [(k*x, y, z) for x, y, z in ((49.72, -13.0, -19.1), (50.55, -15.2, -19.0), (49.92, -15.1, 2.4), (49.08, -12.9, 2.3))]; yield (DR+'doorlocklightg',)+(tuple(q) if k > 0 else (q[1], q[0], q[3], q[2]))+(w,)
def lock_quads(picture=True):
    w = ((0, 0), (1, 0), (1, 1), (0, 1)); yield from lamp_quads()
    yield (DR+'doorlocklightg', at(3.3, -1.36, -12.2), at(6.7, -1.36, -12.2), at(6.7, -1.36, -10.8), at(3.3, -1.36, -10.8), ((0, 0), (0, 1), (1, 1), (1, 0)))
    yield (DR+'doorlocklightg', at(-13.82, 4.6, -6), at(-13.82, 2.4, -6), at(-13.82, 2.4, 5.7), at(-13.82, 4.6, 5.7), w)
    if picture: yield (GUI_, (49.83, -46.84, -2), (67.47, -55.05, -2), (67.47, -55.05, 16), (49.83, -46.84, 16), w)
    else: yield (DR+'doormonitorarrow', at(-9.7, .1, -9), at(9.7, .1, -9), at(9.7, .1, 9), at(-9.7, .1, 9), w)   # levels put both displays in one place, so this one stays behind the picture
def arrow_quads(): return lock_quads(False)
GUI_ = 'textures/common/entitygui'
def lock():
    P = display(6); L = [F(rr(-12.4, -12.0, 12.4, 12.0, 2), 5.6, 8, 'dark', .3), bevel(loft('neck', [[(s*k, y, z*k) for s, z in ((-11, -9), (-9, -11), (9, -11), (11, -9), (11, 9), (9, 11), (-9, 11), (-11, 9))] for y, k in ((7.6, 1.1), (13, 1.04), (20, .74))], 'paint'), .6, 4, 26)]
    L += [B(-13.75, 1.4, -7.4, -12.6, 5.6, 7.1, 'dark', .25)]+[B(-13.95, 1.6, z, -12.8, 5.4, z+.5, 'steel', .1) for z in (-6.9, 6.1)]+[B(12.9, .8+k*1.2, -8, 13.6, 1.4+k*1.2, 8, 'dark', .1) for k in range(4)]+[F(rr(-8+k*4, 12.6, -5+k*4, 13.2, .2), 4.6, 1, 'dark', .1) for k in range(5)]
    L += [tube('lead', [(s, 7, -9.4), (s+.3, 10.5, -13.4), (s-.4, 15, -15.4), (s, 20, -14)], .65, 'rubber', .9, 12, .1) for s in (-4, -2, 0)]+[bolt((s, 7.9, z), (0, -1, 0), .6, .3) for s in (-11.6, 11.6) for z in (-7, 7)]
    P = turned(P+L)
    for k in (1, -1):   # housings of the door lamps
        q = lambda y0, y1, a, b, z0, z1, m, e: skin_('lamp', [(z, [(k*(jamb(z)[0]+(jamb(z)[1]-jamb(z)[0])*(-6-y)/24-d), y) for y, d in ((y0, b), (y0, a), (y1, a), (y1, b))][::k]) for z in (z0, z1)], m, e)
        P += [q(-11.6, -12.5, 1.25, -.4, -21.4, 4.6, 'frame', .2), q(-15.7, -16.6, 1.25, -.4, -21.4, 4.6, 'frame', .2), q(-12, -16.2, 1.25, -.4, -21.4, -19.6, 'frame', .2), q(-12, -16.2, 1.25, -.4, 2.9, 4.6, 'frame', .2), q(-12, -16.2, .5, -.4, -20, 3.4, 'dark', .1)]
    return join('cpulock', flat(P))
LOCK = [('column', [(47, -43), (71, -55), (75, -45), (64, -30), (52, -30)], -6, 20)]
def panel(): return join('cpupanel', flat([display(1.0), F(rr(-11.6, -11.4, 11.6, 11.4, 1.6), .8, 1.5, 'dark', .15), F(rr(-8, -8, -1, 3, .5), 1.3, 1.8, 'frame', .15), F(rr(1, -6, 8, 7, .5), 1.3, 1.75, 'steel', .15)]))
PANEL = [((-13.2, -1.3, -12.9), (13.2, 1.5, 12.9))]

# ---- hood that arches from the wall down over a door ----
HC = ((45.2, 54.5), (27, 49.8), (10.8, 42.6), (-3.6, 30), (-13, 15), (-21, 0), (-27.6, -14.6), (-33.8, -30), (-39.6, -44.6), (-43, -53.4))   # y, z along the middle
HE = ((45.2, 16), (35.6, 16), (24.4, 10), (13.8, 3), (4.9, -4.6), (-2.6, -13), (-9.2, -22.4), (-15, -32), (-19.6, -41.4), (-22, -47.4))      # and along the edge, x = 36
def spline(P, t):
    t = min(max(t, 0), 1)*(len(P)-1); i = min(int(t), len(P)-2); f = t-i; a, b, c, d = (Vector(P[min(max(j, 0), len(P)-1)]) for j in (i-1, i, i+1, i+2)); return b+(c-a)*f/2+(a-b*2.5+c*2-d*.5)*f*f+(b*1.5-a*.5-c*1.5+d*.5)*f**3
def hood_at(t, x, h=0):
    S = lambda t, x: (lambda a, b, w: Vector((x, a.x+(b.x-a.x)*w, a.y+(b.y-a.y)*w)))(spline(HC, t), spline(HE, t), (abs(x)/36)**1.55)
    p = S(t, x); n = (S(min(t+.01, 1), x)-S(max(t-.01, 0), x)).cross(S(t, x+.2)-S(t, x-.2)).normalized(); n = -n if n.z-n.y < 0 else n; return p+n*h, n
def patch(t0, t1, x0, x1, h0, h1, mat, e=.3, nt=10, nx=8, seg=3):
    """plate between two heights above the hood"""
    X = [x0+(x1-x0)*i/nx for i in range(nx+1)]; return bevel(loft('patch', [[tuple(hood_at(t, x, h1)[0]) for x in X]+[tuple(hood_at(t, x, h0)[0]) for x in X[::-1]] for t in (t0+(t1-t0)*i/nt for i in range(nt+1))], mat), e, seg, 40)
def on_hood(t, x, r, l, h, mat, e=.2, n=40): p, a = hood_at(t, x, h); return disc(tuple(p), tuple(a), r, l, mat, e, n)
def hood():
    P = [patch(0, 1, -36, 36, -4.4, -.5, 'dark', .3, 30, 24)]; H1 = []
    T = [(.015, .235), (.25, .47), (.485, .985)]
    for t0, t1 in T: H1 += [patch(t0, t1, 14.8, 32.4, -1, .7, 'paint', .4, 12, 8)]
    P += [patch(t0, t1, -14, 14, -1, 1.6, 'paint', .5, 14, 12) for t0, t1 in ((.015, .3), (.315, .985))]
    H1 += [patch(.01, .99, 33, 36.9, -5.4, 1.3, 'frame', .6, 30, 3, 4)]+[patch(t-.012, t+.012, 32.4, 37.3, -5.8, 1.9, 'steel', .25, 2, 3) for t in (.12, .36, .6, .84)]
    # turret-like hub, its cover below and two knobs
    P += [on_hood(.6, 0, r, l, h, m, e, 72) for r, l, h, m, e in ((13.4, 3, .6, 'frame', .8), (11.6, 1.4, 3.4, 'steel', .35), (10.2, 1.6, 3.4, 'frame', .5), (6.6, 1.2, 4.8, 'dark', .2), (5.8, 1.4, 4.8, 'steel', .4), (3.0, .8, 6.1, 'frame', .25))]
    c, n = hood_at(.6, 0, 4.7); u = Vector((1, 0, 0)); v = n.cross(u); P += [bolt(tuple(c+u*8.6*math.cos(a)+v*8.6*math.sin(a)+n*.25), tuple(n), .75, .45, 'steel', 'socket') for a in round_(10, .2)]
    P += [patch(.735, .885, -7.6, 7.6, 1.2, 5.2, 'frame', .8, 6, 6, 4), patch(.752, .80, -5.4, 5.4, 5, 5.9, 'steel', .3, 3, 5), patch(.815, .868, -5.4, 5.4, 5, 5.5, 'dark', .2, 3, 5)]+[patch(.822+k*.015, .829+k*.015, -4.6, 4.6, 5.3, 6, 'steel', .12, 1, 4) for k in range(3)]
    H1 += [on_hood(.715, 18.2, r, l, h, m, e) for r, l, h, m, e in ((3.6, 1.2, .5, 'frame', .3), (2.4, 1.6, 1.2, 'steel', .3), (1.1, .5, 2.7, 'lamp', .1))]
    H1 += [patch(.905, .962, 2, 24, .6, 2.2, 'steel' if 0 else 'frame', .4, 3, 8), on_hood(.933, 14, 1.5, .8, 2.1, 'steel', .2, 28), on_hood(.933, 20, 1.5, .8, 2.1, 'steel', .2, 28)]
    H1 += [patch(.2, .275, 3.4, 6.6, 1.4, 2.5, 'frame', .25, 3, 2), patch(.214, .261, 4.2, 5.8, 2.3, 2.8, 'lamp', .1, 2, 2)]
    H1 += [patch(t, t+.012, 18, 29.4, .5, 1.3, 'dark', .12, 1, 5) for t in (.08, .102, .124, .146)]+[patch(.29, .43, 18, 29.4, .5, 1.2, 'paint', .25, 6, 6)]+[(lambda p, n: bolt(tuple(p), tuple(n), .6, .38, 'steel', 'socket'))(*hood_at(t, x, .75)) for a, b in T for t in (a+.02, b-.02) for x in (16.6, 30.8)]
    H1 += [tube('hose', [tuple(hood_at(t, x, h)[0]) for t, x, h in ((.47, 15.6, -.4), (.49, 14.8, 2.4), (.52, 13.6, 3.4), (.55, 12.4, 2.6))], .8, 'rubber', .7, 14, .1)]
    # below: a frame with hub, belt cover and two lamps
    P += [patch(.44, .95, -25, 25, -6, -4, 'frame', .6, 18, 14), patch(.7, .92, -9.6, 9.6, -7.4, -5.6, 'dark', .5, 8, 8)]
    H1 += [patch(.46, .93, 11.4, 14, -7.2, -5.6, 'steel', .4, 16, 2), patch(.57, .67, 18.4, 21, -7.0, -5.6, 'frame', .3, 4, 2), patch(.58, .66, 19, 20.4, -7.3, -6.6, 'lamp', .15, 3, 2)]+[(lambda p, n: bolt(tuple(p), tuple(-n), .9, .5, 'steel', 'socket'))(*hood_at(t, x, -6)) for t, x in ((.47, 22.6), (.72, 22.8), (.92, 22.4), (.82, 18))]
    P += [(lambda p, n: disc(tuple(p), tuple(-n), r, l, m, e, 64))(*hood_at(t, 0, -h)) for t, r, l, h, m, e in ((.58, 10.6, 2.6, 5.6, 'paint', .6), (.58, 8.8, 1, 8, 'dark', .3), (.58, 7.6, 1.4, 8, 'steel', .4), (.58, 4.4, 1.2, 9.2, 'frame', .3), (.81, 6.2, 1.8, 7, 'frame', .4), (.81, 4.2, 1.2, 8.6, 'steel', .3), (.81, 1.8, .8, 9.6, 'dark', .15))]
    return join('cpuhood', flat([P, both_x(H1)]))
HOOD = [((-36, 8, 0), (36, 45, 20)), ((-14, -4, 14), (14, 45, 46)), ((-34, -28, -48), (34, 4, 0)), ((-14, -44, -56), (14, -18, -8))]

# ---- tall rib of the halls: a slim post with a slot in it, on a jointed foot; the wall is at y = 79 ----
SLOT = [(10.5, 92), (17, 84.5), (28, 84.5), (36.5, 92), (38, 100), (38, 239), (21, 257), (6.5, 243), (6.5, 100)]
def rib():
    slot = ccw(SLOT); P = []; S = []
    front = ((90, 6, -11.6), (97, 6, -11.6), (103, 6, -8.7), (206, 6, -8.6), (221, 11, -8.6), (252.5, 11, -8.8), (277, 11, -18.4), (293, 11, -18.4), (300.4, 11, -11.6), (331.6, 11, -11.6))
    P += [bevel(loft('front', [[(-w, 6.7, z), (-w, f+7.4, z), (-w*.45, f, z), (w*.45, f, z), (w, f+7.4, z), (w, 6.7, z)] for z, w, f in front], 'paint'), .7, 4, 26)]
    P += [bevel(loft('back', [[(-w, 37.8, z), (w, 37.8, z), (w, 79, z), (-w, 79, z)] for z, w in ((70, 6), (205.7, 6), (221.4, 11), (331.6, 11))], 'paint'), .7, 4, 26)]
    P += [W(ccw([(6, 242.4), (21, 257.6), (38.5, 238), (38.5, 331.6), (6, 331.6)]), -11, 11, 'paint', .5, 3)]
    # lining of the slot, in two widths, with bolts
    out, inn = inset(slot, -2.2), inset(slot, 1.0); t = W(out, -7.2, 7.2, 'frame', 0); cut(t, W(inn, -20, 20, 'dark', 0)); P.append(bevel(t, .5, 3, 26))
    top = [(4.2, 225), (6.4, 225), (6.4, 243.2), (21, 257.4), (38.1, 239.4), (38.1, 225), (40.4, 225), (40.4, 240.6), (21, 260.6), (4.2, 244.4)]; P.append(W(ccw(top), -11.8, 11.8, 'frame', .35, 3))
    S += [bolt((7.2, y, z), OX, .7, .45, 'steel', 'socket') for y in (5.0, 39.4) for z in (104, 128, 152, 176, 200)]
    # neck that carries the post, and the housing at the back
    P += [W(ccw([(-8, 100), (-11, 92), (-11, 74), (-6, 66), (4, 54), (24, 56), (41, 70), (41, 92), (37, 93), (28, 85), (17, 85), (10, 93), (8, 100)]), -6.5, 6.5, 'frame', .8, 4)]
    S += [W(ccw([(-7, 74.6), (-1, 66), (4.4, 70), (4.4, 92), (1, 96), (-7, 96)]), 6.2, 7.8, 'paint', .4, 3), disc((7.2, -1.4, 87), OX, 4.4, 1.6, 'steel', .4, 48), disc((8.4, -1.4, 87), OX, 2.4, 1.0, 'dark', .2, 6)]
    # foot, knee and cradle
    P += [W(ccw([(21, 0), (79, 0), (79, 43), (52, 26), (27, 19)]), -15.6, 15.6, 'frame', .8, 3), W(ccw([(12, 13), (27, 16), (79, 20), (79, 62), (66, 66), (54, 74), (43.4, 61), (24.6, 53), (15, 42)]), -14.2, 14.2, 'paint', 1.0, 4)]
    P += [W(ccw([(20, 33), (40, 38), (79, 57), (79, 74), (75, 91), (58, 91), (53.6, 74), (42.6, 62), (24, 54)]), -11, 11, 'dark', .6, 3)]
    a = [(45.5, 1), (78, 1), (78, 39), (52.4, 22.8)]; S += [bevel(loft('boot', [[(x, y, z) for y, z in inset(ccw(a), k)] for x, k in ((13, 0), (17, 0), (18.6, 1.6))], 'paint'), .5, 3, 26), disc((18.2, 64.5, 13), OX, 9.0, .9, 'frame', .3, 6), disc((18.8, 64.5, 13), OX, 7.2, .9, 'steel', .3, 6), disc((19.4, 64.5, 13), OX, 2.8, .8, 'dark', .2, 28)]
    S += [W([(y, z), (y+4.2, z+2.4), (y+.6, z+3.8)], 18.3, 18.95, 'accent', .06, 1) for y, z in ((54.6, 19.2), (62.4, 24.6))]+[bolt((18.6, y, z), OX, .8, .5) for y, z in ((49, 3.6), (75.4, 3.8), (75.4, 34), (54.2, 21))]
    b = [(24, 21), (47, 25), (76, 43), (76, 56), (56, 46), (34, 35.4), (22, 33)]; S += [W(ccw(b), 14, 16.4, 'paint', .6, 4), W(ccw(inset(ccw(b), 2.4)), 16.2, 16.9, 'frame', .25)]+[W(rr(33+k*4, 27.6+k*1.9, 35.4+k*4, 32.4+k*1.9, .8), 16.7, 17.3, 'dark', .2) for k in range(5)]+[bolt((16.4, y, z), OX, .7, .45, 'steel', 'socket') for y, z in ((26, 23), (74.4, 45), (74.4, 53.4), (24, 31.6))]
    S += [bevel(loft('back housing', [[(x, y, z) for y, z in inset(ccw([(43.8, 76), (55, 74), (66, 92), (64, 124), (43.8, 124)]), k)] for x, k in ((5, 0), (11.4, 0), (13, 2.2))], 'frame'), .6, 3, 26)]+[W(rr(56.4, z, 61.6, z+1.4, .5), 12.7, 13.5, 'dark', .15) for z in (98, 101, 104, 107)]
    # the big pipe over the cradle, with collars, and two hoses beside it
    pts = [(11.4, 50, 134), (12.6, 50, 116), (13.2, 49, 96), (13.6, 44.6, 80), (13.6, 34, 68.6), (13.4, 21.4, 60), (12.8, 12, 49), (11, 6.4, 38)]; S += [tube('pipe', pts, 3.9, 'steel', .85, 40), ringed((11.8, 50, 126.6), (0, 0, 1), 4.9, 4, 'frame', .4, 48), ringed((12.6, 50, 114.4), (0, 0, 1), 4.7, 1.8, 'accent', .3, 48), ringed((13.2, 48.8, 95), (0, .1, 1), 4.8, 2.6, 'frame', .4, 48), ringed((13.7, 39.6, 73.6), (0, .7, .75), 4.8, 2.6, 'frame', .4, 48), ringed((13.4, 21.8, 60.3), (0, .85, .55), 4.8, 2.6, 'frame', .4, 48), W(rr(44.6, 124, 55.4, 137.4, 1.4), 5.6, 14.6, 'frame', .8, 4), W(rr(46.6, 126, 53.4, 135.4, 1), 14.4, 15.1, 'steel', .25)]
    for d, r in ((0, 1.7), (4.0, 1.2)): S.append(tube('hose', [(9, 58+d, 92), (13.2, 57.4+d, 84), (13.6, 53+d, 72.6-d*.4), (13.6, 42+d, 61-d*.7), (13.4, 30+d, 52.6-d*.8), (12.6, 19, 43-d), (9, 12, 36-d)], r, 'rubber', 1.0, 20, .1))
    S += [strut((56, 76.6), (64, 68), 3.4, 13, 16.6, 'steel', .3, 3), strut((33, 58), (38, 48.6), 3.0, 13, 16.4, 'steel', .3, 3)]
    # joint at the front: a drum between two cheeks, with a guard over it
    P += [bevel(cyl('drum', (-15.4, 3.4, 34), OX, 11.6, 30.8, 72, 'frame'), .8, 4), bevel(cyl('core', (-9.8, -4, 47), OX, 11.4, 19.6, 64, 'paint'), .9, 4)]
    P += [W(ccw([(-9, 60), (-16, 55), (-18, 46), (-16.4, 32), (-10.4, 20.4), (2, 21), (0, 30), (-6, 36), (-7, 47), (-3, 57)]), -5, 5, 'paint', .7, 4), W(ccw([(-15.6, 52), (-17, 46), (-15.6, 34), (-18.0, 33), (-19.6, 46), (-18, 53)]), -2.6, 2.6, 'steel', .4, 3)]
    S += [disc((15.4, 3.4, 34), OX, 9.2, 1.4, 'paint', .4, 64), disc((16.6, 3.4, 34), OX, 6.4, 1, 'steel', .3, 56), disc((17.4, 3.4, 34), OX, 3.4, .9, 'dark', .2, 36)]+[bolt((16.7, 3.4+7.8*math.cos(a), 34+7.8*math.sin(a)), OX, .65, .4, 'steel', 'socket') for a in round_(8, .2)]+[disc((9.8, -4, 47), OX, 7, 1.0, 'frame', .3, 48)]
    S += [W([(1.4, 33), (5.8, 32.6), (3.8, 36.4)], 18.0, 18.7, 'accent', .06, 1), W(ccw([(-13, 25), (-9, 19.6), (4, 17), (13, 13.6), (17, 17), (8, 21.4), (-4, 24.6), (-10, 30)]), 4.4, 12.4, 'steel', .7, 4)]
    # sides of the head
    for q in ([(1, 263), (18, 263), (18, 268), (9, 276), (1, 276)], [(42.6, 262), (74, 262), (74, 296), (51, 296), (42.6, 288)], [(3, 303), (74, 303), (74, 327), (3, 327)], [(42.6, 222.8), (75, 222.8), (75, 246), (42.6, 246)]): S += [W(ccw(q), 10.6, 12.2, 'paint', .45, 3)]+[bolt((12.2, y, z), OX, .75, .45, 'steel', 'socket') for y, z in inset(ccw(q), 1.9)]
    S += [disc((11, 17.4, 286), OX, r, l, m, e, 64) for r, l, m, e in ((8.4, 2.4, 'frame', .5), (6.8, 3.4, 'steel', .4), (4.4, 4.0, 'dark', .2), (3.0, 4.8, 'frame', .4))]+[disc((11, 33, 280), OX, 3.0, 2.2, 'frame', .3, 36), disc((11, 33, 280), OX, 1.6, 3.0, 'steel', .3, 28)]
    S += [W(rr(46, 226.6, 71.6, 242, 1.6), 12, 12.9, 'frame', .25), W(rr(47.4, 228, 70.2, 240.6, 1), 12.8, 13.1, 'dark', .08, 1)]+[W(rr(48, z, 68, z+1.8, .7), 12, 12.8, 'dark', .2) for z in (268, 272, 276, 280)]+[W(rr(50, 309, 70, 321, .8), 12, 12.7, 'frame', .2)]+[W(rr(6+k*4, 308, 8.4+k*4, 322, .9), 12, 12.7, 'dark', .2) for k in range(5)]
    # sides of the post: plates, a level gauge and a cable run
    for z0, z1 in ((140, 163), (166, 200)): q = [(43, z0), (74, z0), (74, z1), (43, z1)]; S += [W(q, 5.6, 7.1, 'paint', .4, 3)]+[bolt((7.1, y, z), OX, .7, .42, 'steel', 'socket') for y, z in inset(q, 1.8)]
    S += [W(rr(48, z, 60, z+1.6, .6), 7, 7.7, 'dark', .2) for z in (171, 175, 179)]+[disc((7, 67, 152), OX, 4, 1.2, 'frame', .3, 40), disc((7.6, 67, 152), OX, 2.4, 1.2, 'steel', .25, 32)]
    S += [W(rr(-1.0, 112, 4.0, 142, .7), 5.6, 6.9, 'frame', .2), W(rr(.2, 116.6, 2.8, 140.6, .4), 6.8, 7.1, 'dark', .06, 1), W(rr(.2, 113.2, 2.8, 115.6, .4), 6.8, 7.2, 'accent', .06, 1)]+[W([(.4, 117.4+k*2.4), (2.6, 118.6+k*2.4), (2.6, 119.8+k*2.4), (.4, 118.6+k*2.4)], 7.0, 7.25, 'lamp', .03, 1) for k in range(9)]
    S += [tube('lead', [(6.6, 77, 96), (7, 77, 130), (7, 77, 200), (11.8, 77.2, 222), (12, 77.2, 330)], .9, 'rubber', .9, 12)]+[W(rr(75.4, z, 78.8, z+2.2, .4), x, x+1.6, 'steel', .2) for z, x in ((110, 6), (138, 6), (164.4, 6), (201, 6), (250, 11.4), (299, 11.4))]
    P += [bevel(loft('strap', [[(-w-.7, 4, z+h), (-w-.7, f+7, z+h), (-w*.45-.3, f-.8, z+h), (w*.45+.3, f-.8, z+h), (w+.7, f+7, z+h), (w+.7, 4, z+h)] for h in (0, 3)], 'frame'), .3, 3, 26) for z, w, f in ((106, 6, -8.7), (150, 6, -8.65), (198, 6, -8.6), (226, 11, -8.6), (306, 11, -11.6))]
    P += [bevel(loft('nose plate', [[(-3.6, -18.2, z), (-3.6, -19.4, z), (3.6, -19.4, z), (3.6, -18.2, z)] for z in (279.4, 290.6)], 'steel'), .3, 3), disc((0, -19.2, 285), (0, -1, 0), 2.2, .9, 'dark', .2, 32)]
    return join('cpurib', flat([P, both_x(S)]))
RIB = [((-11, -12, 100), (11, 7, 331)), ((-11, 38, 90), (11, 79, 331)), ((-11, 6, 256), (11, 39, 331)), ((-16, 20, 0), (16, 79, 60)), ((-16, -16, 20), (16, 20, 58)), ((-7, -11, 56), (7, 41, 92)), ((-14, 42, 60), (14, 79, 136))]
