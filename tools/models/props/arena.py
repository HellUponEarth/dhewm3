# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The Sabaoth's arena: hexagon blocks, floor sections, the round stage with its dark glass, the gates, and the lightning pillars with their shields."""
from cages import *

def along(a, b, d=None, end=1e9):
    """points on the way from a to b, about d apart"""
    n = max(1, round(math.dist(a, b)/d)); return [(a[0]+(b[0]-a[0])*(k+.5)/n, a[1]+(b[1]-a[1])*(k+.5)/n) for k in range(n)]
def ring_plate(q, hole, z0, z1, mat='frame', e=.4, s=3, fn=None):
    fn = fn or H; o = fn(q, z0, z1, mat, 0); cut(o, fn(hole, z0-9, z1+9, 'dark', 0)); return bevel(o, e, s, 30)

# ---- hexagon block, a cap of painted steel on a ribbed body ----
HEX = [(43.4*a, 50.1*b) for a, b in ((0, -1), (1, -.5), (1, .5), (0, 1), (-1, .5), (-1, -.5))]
def hexagon():
    s = lambda k: [(x*k, y*k) for x, y in HEX]; P = [bevel(loft('body', [[(x, y, z) for x, y in s(k)] for z, k in ((-86.7, .985), (-46, .985))], 'frame'), .6, 3, 30), bevel(loft('cap', [[(x, y, z) for x, y in s(k)] for z, k in ((-46.4, .97), (-45.2, 1), (-40.7, 1), (-38.6, .905))], 'paint'), .7, 4, 20)]
    P += [bevel(loft('seal', [[(x, y, z) for x, y in s(.992)] for z in (-47.2, -46.2)], 'rubber'), .2, 2)]
    top = H(s(.875), -39, -37.9, 'paint', 0); cut(top, H(s(.70), -38.35, -30, 'dark', 0)); P += [bevel(top, .25, 3, 30)]
    P += [H(s(.688), -38.8, -38.1, 'paint', .15)]+[bolt((x*.79, y*.79, -37.95), Z, .85, .22, 'steel', 'socket') for k in range(6) for x, y in along(HEX[k], HEX[(k+1) % 6], 17)]
    arc = [(-30+r*math.cos(a), -22+r*math.sin(a)) for r, A in ((36, [i*math.pi/60-.12 for i in range(31)]), (28, [i*math.pi/60-.12 for i in range(30, -1, -1)])) for a in A]; P += [H(arc, -38.2, -37.85, 'lamp', .06, 1), H(rr(-3, -7, 0, 9, .5), -38.2, -37.85, 'lamp', .06, 1)]
    for x, y, a in ((15, 21, .9), (-15, -12, -2.4)):   # keyholes of the lifting gear
        d = Vector((math.cos(a), math.sin(a), 0)); P += [disc((x, y, -38.2), Z, 4.6, .5, 'steel', .15, 40), disc((x, y, -37.8), Z, 3.3, .12, 'dark', .03, 32)]; n = Vector((-d.y, d.x, 0)); P.append(H([(x+d.x*u+n.x*w, y+d.y*u+n.y*w) for u, w in ((0, -1.4), (8.6, -1.4), (8.6, 1.4), (0, 1.4))], -38.2, -37.7, 'dark', .05, 1))
    for k in range(6):   # flanks: panel, louvres, straps
        a, b = Vector(HEX[k]+(0,))*.985, Vector(HEX[(k+1) % 6]+(0,))*.985; u = (b-a).normalized(); w = u.cross(Z); M = Matrix(((u.x, 0, 0, 0), (u.y, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 1))); c = (a+b)/2; M = Matrix(((u.x, -w.x, 0, c.x), (u.y, -w.y, 0, c.y), (0, 0, 1, 0), (0, 0, 0, 1))); I = [F(rr(-20.6, -84, 20.6, -50, 1.4), -.8, .5, 'frame', .3, 3), F(rr(-23.8, -86, -21.6, -47.4, .5), -.5, .5, 'steel', .25), F(rr(21.6, -86, 23.8, -47.4, .5), -.5, .5, 'steel', .25)]
        if k % 2: I += [F(rr(-15, z, 15, z+1.8, .8), -.95, -.5, 'dark', .15, 1) for z in range(-80, -58, 4)]+[F(rr(-15, -56.6, -4, -52.4, .5), -1.0, -.6, 'steel', .12, 1)]
        else: I += [F(rr(-15, -80, 15, -55, 1.6), -1.3, -.5, 'paint', .3, 3), F(rr(-11, -76, 1, -72.6, .6), -1.6, -1.1, 'dark', .1, 1)]+[bolt((x, -1.3, z), (0, -1, 0), .6, .35, 'steel', 'socket') for x in (-13, 13) for z in (-78, -57)]
        I += [bolt((x, -.8, z), (0, -1, 0), .5, .3, 'steel', 'socket') for x in (-18.8, 18.8) for z in (-82.4, -51.6)]; P += moved(flat(I), M)
    return join('hexagon', flat(P))
HEXAGON = [('column', ccw(HEX), -86.7, -37.7)]

# ---- floor section that slides in from the wall; the other hand is its mirror image ----
SLAB = [(-340, 0), (-340, -20), (-329, -51), (-195, -187.5), (-3, -187.5), (-3, 0)]
def floor_section():
    S = ccw(SLAB); s = lambda d: inset(S, d); P = [bevel(loft('slab', [[(x, y, z) for x, y in s(d)] for z, d in ((-16, 5), (-9, .8), (9, .8), (13.6, 4))], 'dark'), .5, 2, 30)]
    P += [bevel(loft('edge', [[(x, y, z) for x, y in s(d)] for z, d in ((-6, .2), (-5, -.2), (6, -.2), (8, .3), (17.4, 6.4), (18.4, 7.6))], 'frame'), .5, 3, 20)]
    field = [(-198, -84), (-160, -122), (-126, -156), (-24, -156), (-24, -26), (-148, -26), (-206, -72)]; field = ccw(field)
    deck = H(s(8.2), 17.6, 19.2, 'paint', 0); cut(deck, H(inset(field, -7), 17.9, 30, 'dark', 0), *[H(ccw(q), 18.3, 30, 'dark', 0) for q in ([(-321, -23), (-314, -45), (-186, -176), (-176, -166), (-300, -38)], [(-318, -9), (-318, -16), (-160, -16), (-160, -9)], [(-150, -9), (-150, -16), (-12, -16), (-12, -9)], [(-170, -165), (-164, -172), (-14, -172), (-14, -166)])]); P.append(bevel(deck, .35, 3, 30))
    # tread plate: raised lozenges on dark steel, in a frame with bolts
    P += [H(inset(field, -6), 17.2, 18.3, 'dark', .2), ring_plate(inset(field, -5), inset(field, 1), 17.6, 19.7, 'frame', .3)]
    q = inset(field, -2)
    for a, b in zip(q, q[1:]+q[:1]): P += [bolt((x, y, 19.7), Z, 1.0, .35, 'steel', 'socket') for x, y in along(a, b, 17)]
    inside = lambda x, y, d: all((b[0]-a[0])*(y-a[1])-(b[1]-a[1])*(x-a[0]) > d*math.dist(a, b) for a, b in zip(field, field[1:]+field[:1]))
    for i in range(24):
        for j in range(18):
            x, y = -206+i*8.2, -154+j*7.4; e = 1 if (i+j) % 2 else -1
            if not inside(x, y, 5.5) or (-104 < x < -50 and y < -112): continue
            d = Vector((1, e*.8, 0)).normalized(); n = Vector((-d.y, d.x, 0)); P.append(loft('tread', [[tuple(Vector((x, y, z))+d*a*k+n*b*k) for a, b in ((-4, 0), (-2, -1), (2, -1), (4, 0), (2, 1), (-2, 1))] for z, k in ((18.2, 1), (18.95, .72))], 'steel'))
    # hatch with the red arrow, and its hinge
    P += [H(rr(-94, -150, -58, -118, 2), 18.1, 19.4, 'paint', .35, 3), H(rr(-88, -145, -64, -123, 1.6), 19.2, 19.8, 'dark', .25), H(ccw([(-79, -142), (-73, -142), (-73, -133), (-69, -133), (-76, -126), (-83, -133), (-79, -133)]), 19.6, 20.1, 'accent', .1, 1), H(rr(-104, -155.5, -48, -150.6, 1), 18.1, 19.9, 'frame', .4, 3)]
    P += [disc((x, -153, 19.4), OX, 1.7, 11, 'steel', .3, 24) for x in (-101, -82, -62)]+[bolt((x, y, 19.4), Z, .9, .3, 'steel', 'socket') for x in (-91, -61) for y in (-147, -121)]
    # corner: grips, conduit, service covers
    for u, v, w, h, a in ((-228, -56, 13, 6, -.8), (-262, -30, 8, 4.4, 0), (-206, -34, 9, 6, 0)):
        M = Matrix.Translation((u, v, 0)) @ Matrix.Rotation(a, 4, 'Z'); P += moved([H(rr(-w, -h, w, h, 1.4), 18.9, 19.8, 'frame', .3, 3), H(rr(-w+2, -h+2, w-2, h-2, 1), 19.5, 20.0, 'dark', .15), disc((-w+4, 0, 20.0), Z, 1.1, .3, 'steel', .1, 20), disc((w-4, 0, 20.0), Z, 1.1, .3, 'steel', .1, 20)], M)
    P += [disc((-232, -31, 18.9), Z, 5.4, .9, 'steel', .3, 40), disc((-232, -31, 19.7), Z, 3.4, .3, 'dark', .1, 6)]
    n = Vector((-1, -1, 0)).normalized(); t = Vector((1, -1, 0)).normalized(); c = Vector((-248, -105, 0))
    for k, r in ((-5.2, 1.7), (0, 2.1), (5, 1.4)): P.append(tube('conduit', [tuple(c+t*u+n*k+Vector((0, 0, 18.9))) for u in np.linspace(-88, 88, 21)], r, 'steel' if k else 'rubber', 2.5, 16))
    for u in range(-80, 81, 32): p = c+t*u; P += moved([H(rr(-3, -8.6, 3, 8.6, 1), 18.4, 21.4, 'frame', .5, 3), bolt((0, -7.2, 21.4), Z, .8, .35), bolt((0, 7.2, 21.4), Z, .8, .35)], Matrix.Translation(p) @ Matrix.Rotation(-math.pi/4, 4, 'Z'))
    # rails of the long edges, with bolts, and the lamps that mark the rim
    for x0, x1 in ((-317, -161), (-149, -13)): P += [B(x0, -15.2, 18.2, x1, -13.6, 19.2, 'steel', .2), B(x0, -11.4, 18.2, x1, -9.8, 19.2, 'steel', .2)]
    P += [bolt((x, -5.4 if 0 else -20.5, 19.2), Z, .9, .35) for x in range(-312, -8, 19)]+[B(x, -170.6, 18.2, x+14, -167.4, 19.0, 'lamp' if k % 2 else 'dark', .15) for k, x in enumerate(range(-160, -26, 19))]
    # flank towards the stage: ribs, latch, buffers
    for x in range(-176, -10, 22): P += [B(x, -189.2, -4.6, x+13, -187, 5.6, 'frame', .5, 3), B(x+3, -190, -2.6, x+10, -188.6, 3.6, 'dark', .3)]
    return join('floorsection', flat(P))
FLOOR_SECTION = [('column', ccw([(-340, -42.5), (-195, -187.5), (0, -187.5), (0, 0), (-340, 0)]), -20, 20)]

# ---- the stage: one quarter, the prop mirrors it twice ----
def stage():
    P = []; E = [(0, 0), (256, 0), (256, 128.4), (128.4, 256), (0, 256)]; P.append(H(E, -7.8, 3.2, 'dark', .0))
    def half(m):   # the sector on the right, y from 0 up; the other half of the quarter is its mirror at the diagonal
        Q = []; out = [(55, -30), (55, 50.4), (190.8, 186.2), (254.6, 122.4+3), (254.6, -30)]; glass = [(100, -30), (100, 47), (172, 119), (177, 119), (209, 87), (209, -30)]; keep = [(0, 0), (400, 0), (400, 400), (0, 400)]; o = ccw(out)
        a = H(o, 2, 12.6, 'frame', 0); cut(a, H(ccw(inset(glass, -4) if 0 else glass), -9, 30, 'dark', 0)); b = H(inset(o, 7), 12, 15.2, 'paint', 0); cut(b, H(ccw(inset(ccw(glass), -9)), -9, 30, 'dark', 0), H(rr(228, 20, 232, 104, 1), 14.4, 30, 'dark', 0), H(ccw([(118, 92), (121, 89), (166, 134), (163, 137)]), 14.4, 30, 'dark', 0), *[H(rr(236, y, 247, y+17, 1.6), 14.2, 30, 'dark', 0) for y in (26, 50, 74)]); Q += [bevel(a, .5, 3, 30), bevel(b, .6, 4, 30)]
        c = H(ccw(inset(ccw(glass), -5)), 8, 13.7, 'steel', 0); cut(c, H(ccw(inset(ccw(glass), -1.6)), -9, 30, 'dark', 0)); r = H(ccw(inset(ccw(glass), -1.8)), 8, 10.6, 'rubber', 0); cut(r, H(ccw(inset(ccw(glass), .8)), -9, 30, 'dark', 0)); Q += [bevel(c, .3, 2, 30), bevel(r, .3, 2, 30), H(glass, 3, 9.2, 'screen', 0)]
        g = inset(ccw(glass), -3.3)
        for u, v in zip(g, g[1:]+g[:1]): Q += [bolt((x, y, 13.7), Z, .8, .3, 'steel', 'socket') for x, y in along(u, v, 13) if y > .5]
        Q += [B(228.4, 21, 14, 231.6, 103, 14.9, 'dark', .1)]+[H(rr(237, y+1, 246, y+16, 1.2), 13.8, 14.9, 'frame', .25) for y in (26, 50, 74)]+[H(rr(239, y+3+k*3, 244, y+4.4+k*3, .6), 14.7, 15.1, 'dark', .1, 1) for y in (26, 50, 74) for k in range(4)]
        Q += [bolt((x, y, 15.2), Z, 1.2, .5, 'steel') for x, y in ((66, 12), (66, 40), (244, 12), (244, 108), (222, 12), (222, 110), (190, 168))]+[H(rr(74, 10, 84, 34, 1.4), 14.8, 15.8, 'frame', .35, 3), H(rr(76.4, 13, 81.6, 31, 1), 15.6, 16.1, 'dark', .15)]
        M = Matrix.Translation((196, 146, 0)) @ Matrix.Rotation(-math.pi/4, 4, 'Z')   # latch at the corner, with its lamp
        Q += moved([H(rr(-16, -7, 16, 7, 3), 14.8, 16.2, 'frame', .4, 3), H(rr(-12.6, -4.2, 2, 4.2, 2), 15.9, 16.7, 'dark', .3, 3), disc((8, 0, 16.0), Z, 4, .8, 'steel', .25, 36), disc((8, 0, 16.7), Z, 2.4, .3, 'dark', .08, 6), H(rr(-10, -1.4, -1, 1.4, .8), 16.5, 17.1, 'steel', .2), disc((13.4, 0, 16.1), Z, 1.3, .5, 'accent', .15, 20)], M)
        for u in np.linspace(16, 124, 7): p = (55+u*.985, 46+u*.985); Q.append(moved([H(rr(-5, -1.5, 5, 1.5, .6), 11.6, 13.4, 'dark', .2, 2)], Matrix.Translation((p[0]+5, p[1]+1.5, 0)) @ Matrix.Rotation(math.pi/4, 4, 'Z')))
        # rim, seen from the side
        Q += [B(253.8, y, -5, 257, y+15, 7.4, 'frame', .6, 3) for y in (4, 27, 50, 73, 96)]+[B(256.4, y+4, -2.4, 257.6, y+11, 4.4, 'dark', .3) for y in (4, 27, 50, 73, 96)]
        box = H(keep, -40, 60, 'dark', 0); R = []
        for q in flat(Q):   # cut at the mirror line, so that nothing is there twice
            z = [v.co.y for v in q.data.vertices]
            if max(z) < 0: bpy.data.objects.remove(q); continue
            if min(z) < 0: cut(q, link(bpy.data.objects.new('box', box.data.copy())), op='INTERSECT')
            R.append(q)
        bpy.data.objects.remove(box); return R
    A = half(0); P += A
    for o in A: d = link(bpy.data.objects.new('m', o.data.copy())); d.data.transform(Matrix(((0, 1, 0, 0), (1, 0, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1)))); d.data.flip_normals(); P.append(d)
    # middle: small dark pane, deeper, in a frame with clips
    P += [H([(0, 0), (52, 0), (52, 33), (33, 52), (0, 52)], 2, 4, 'screen', 0)]; f = H([(0, 0), (54.6, 0), (54.6, 54.6), (0, 54.6)], 2, 8.6, 'frame', 0); cut(f, H([(-9, -9), (48, -9), (48, 32), (32, 48), (-9, 48)], -9, 30, 'dark', 0)); P += [bevel(f, .4, 3, 30), H([(49.5, 36), (52.6, 36), (52.6, 52.6), (36, 52.6), (36, 49.5), (46, 46)], 8, 9.6, 'steel', .3)]+[bolt((x, y, 8.6), Z, .8, .3, 'steel', 'socket') for x, y in ((51, 8), (51, 24), (8, 51), (24, 51), (42.6, 42.6))]
    P += [B(46.8, 2, 7.6, 53, 14, 9.6, 'dark', .3), B(2, 46.8, 7.6, 14, 53, 9.6, 'dark', .3)]
    return join('stage', flat(P))
def _stage_solid():
    R = []; o = [(55, -50.4), (55, 50.4), (190.8, 186.2), (256, 127), (256, -127), (190.8, -186.2)]
    for k in range(4):
        c, s = ((1, 0), (0, 1), (-1, 0), (0, -1))[k]; t = lambda q: ccw([(x*c-y*s, x*s+y*c) for x, y in q])
        R += [('column', t(o), -7.8, 9.2), ('column', t([(55, -50.4), (55, 50.4), (98, 47), (98, -47)]), 9, 15.2), ('column', t([(211, -87), (211, 87), (190.8, 186.2), (256, 127), (256, -127), (190.8, -186.2)][1:5]+[(211, -87)]) if 0 else t([(211, -106), (211, 106), (232, 150), (256, 127), (256, -127), (232, -150)]), 9, 15.2)]+[('column', t([(55, e*50.4), (98, e*47), (174, e*121), (211, e*89), (211, e*168), (190.8, e*186.2)][:3]+[(190.8, e*186.2)]), 9, 15.2) for e in (1, -1)]
    return R+[('column', [(-55, -55), (55, -55), (55, 55), (-55, 55)], -7.8, 4)]
STAGE = _stage_solid()

# ---- lightning pillar: foot, two arms, head, and the glow between them ----
def taper(q, zs, mat='frame', e=.5, seg=3): return bevel(loft('taper', [[(x*k, y*k, z) for x, y in q] for z, k in zs], mat), e, seg, 25)
def frame_on(p, d, up=(0, 1, 0)):
    """matrix of a part that points along d: its z axis is d, its y axis stays near up"""
    z = Vector(d).normalized(); x = Vector(up).cross(z).normalized(); y = z.cross(x); return Matrix(((x.x, y.x, z.x, p[0]), (x.y, y.y, z.y, p[1]), (x.z, y.z, z.z, p[2]), (0, 0, 0, 1)))
def pillar():
    foot = ccw([(-57, -13), (-46, -23), (-20, -32), (20, -32), (46, -23), (57, -13), (57, 13), (46, 23), (20, 32), (-20, 32), (-46, 23), (-57, 13)]); P = [taper(foot, ((0, .985), (1.5, 1), (12.6, 1), (15.4, .95)), 'frame', .7), taper(foot, ((14.6, .90), (27, .72), (35.6, .56), (37.4, .50)), 'paint', .8)]
    P += [taper(foot, ((4, 1.012), (9, 1.012)), 'dark', .3)]
    for s in (-1, 1):
        I = [F(rr(-15, 1.4, 15, 13.4, 1.4), -33.2, -31, 'frame', .4, 3), F(rr(-12, 3.4, 12, 11.4, 1), -33.8, -32.6, 'dark', .25), F(rr(-9.4, 6, 9.4, 8.6, .6), -34.2, -33.4, 'steel', .15)]
        M = frame_on((0, -26.8, 21.5), (0, -.86, .51)); I += moved([H(rr(-17, -7.4, 17, 7.8, 1.6), -.6, 1.2, 'frame', .35, 3), H(rr(-12, -4.8, 12, 5, 1.2), .8, 1.8, 'dark', .2), H(rr(-7.6, -1.9, 7.6, 1.9, .6), 1.4, 2.3, 'accent', .15), H(rr(-6.2, -.9, 6.2, .9, .4), 2.1, 2.5, 'dark', .05, 1)]+[bolt((x, y, 1.2), Z, .8, .45, 'steel', 'socket') for x in (-14.8, 14.8) for y in (-5.4, 5.6)], M)
        I += [bolt((x, -29.2+abs(x)*.0, 15.2), Z, .9, .5) for x in (-14, 0, 14)]; P += I if s < 0 else moved(I, Matrix.Rotation(math.pi, 4, 'Z'))
    for x in (-1, 1): P += [disc((x*41, y, 15.2), Z, 2.6, 1.0, 'steel', .3, 28) for y in (-12, 12)]+[bolt((x*41, y, 16.2), Z, 1.3, .7) for y in (-12, 12)]+[B(x*56, -9, 3, x*58.4, 9, 12.6, 'dark', .4, 3)]
    # neck with cables, and the socket under the glow
    P += [bevel(loft('neck', [[(x, y, z) for x, y in rr(-a, -b, a, b, 4, 6)] for z, a, b in ((34, 18, 14), (44, 14.6, 11.4), (62, 14.6, 11.4), (70, 19, 13.4), (76, 17, 11.6))], 'dark'), .5, 3, 25)]
    for s in (-1, 1): P += [F(rr(-9, 42, 9, 68, 1.6), *sorted((s*11, s*13.2)), 'paint', .4, 3), F(rr(-5, 48, 5, 63, 1.2), *sorted((s*13, s*14.2)), 'frame', .3, 3), F(rr(-3, 51, 3, 60, .8), *sorted((s*14, s*14.8)), 'steel', .2)]+[bolt((x, s*13.2, z), (0, s, 0), .7, .4, 'steel', 'socket') for x in (-7, 7) for z in (44.4, 65.6)]
    A = []; d = Vector((.735, 0, -.678)); M = frame_on((30, 0, 88), d)   # arm: local z runs outwards and down
    body = ccw([(-13.4, -9), (-9, -13), (9, -13), (13.4, -9), (13.4, 9), (9, 13), (-9, 13), (-13.4, 9)]); I = [taper(body, ((6, .9), (8, 1), (64, 1), (67.4, .86)), 'frame', .6), taper(body, ((12, 1.03), (15, 1.03)), 'dark', .3), taper(body, ((56.4, 1.03), (59, 1.03)), 'dark', .3)]
    for s in (-1, 1):
        t = lambda q, a, b, m, e=.3, seg=3: moved([H(q, a, b, m, e, seg)], Matrix(((1, 0, 0, 0), (0, 0, -s, 0), (0, s, 0, 0), (0, 0, 0, 1))))   # plate on the broad side: x across, y along the arm
        y = lambda a, b: (a, b) if s > 0 else (-b, -a); I += t(rr(-8.4, y(18, 54)[0], 8.4, y(18, 54)[1], 2), 12.4, 14, 'paint')+t(rr(-5.6, y(22, 38)[0], 5.6, y(22, 38)[1], 1.4), 13.6, 14.6, 'dark', .2)+[q for k in range(5) for q in t(rr(-4.6, y(23.4+k*2.9, 24.8+k*2.9)[0], 4.6, y(23.4+k*2.9, 24.8+k*2.9)[1], .6), 14.4, 15.0, 'frame', .12, 1)]+t(rr(-5.6, y(43, 50)[0], 5.6, y(43, 50)[1], 1), 13.6, 14.6, 'steel', .2)
        I += [bolt((x, s*14, z), (0, s, 0), .8, .45, 'steel', 'socket') for x in (-6.8, 6.8) for z in (20, 40.4, 52)]+[tube('pipe', [(s*13.6, u, 9), (s*14.6, u, 16), (s*14.6, u, 54), (s*13.6, u, 62)], 1.3, 'steel' if u else 'rubber', 2, 16) for u in (-4, 0, 4)]+[B(s*13, -7, z, s*16.4, 7, z+4, 'frame', .5, 3) for z in (20, 34, 48)]
    I += [H(rr(-8, -8, 8, 8, 2), 66.6, 69.4, 'steel', .5, 3), H(rr(-5, -5, 5, 5, 1.4), 69, 70.4, 'dark', .3)]; A += moved(flat(I), M)
    A += [bevel(loft('shoulder', [[(x, y, z) for x, z in ccw([(8, 66), (22, 64), (44, 80), (45, 96), (31, 109), (25.5, 107), (24.5, 92), (12, 76)])] for y in (-12.6, 12.6)][::-1], 'paint'), 1.6, 4, 25)]
    A += [q for s in (-1, 1) for q in (disc((35, s*12.2, 89), (0, s, 0), 7.4, 2.4, 'frame', .5, 48), disc((35, s*14.4, 89), (0, s, 0), 4.6, 1.2, 'steel', .3, 40), disc((35, s*15.4, 89), (0, s, 0), 2.2, .6, 'dark', .1, 6))]+[bolt((35+6*math.cos(a), s*14.6, 89+6*math.sin(a)), (0, s, 0), .6, .4, 'steel', 'socket') for s in (-1, 1) for a in round_(8, .2)]
    A += [B(24.4, -7, 90, 26.6, 7, 105, 'steel', .4, 3)]; P += flat(both_x(A))
    # head: collar, cone and two wings with ribs
    col = ccw([(-23, -9), (-12, -16), (12, -16), (23, -9), (23, 9), (12, 16), (-12, 16), (-23, 9)]); P += [taper(col, ((371, .98), (372, 1.04), (377, 1.04), (378.4, .98)), 'steel', .4), taper(col, ((377, .9), (386, .86), (398, 1.0)), 'dark', .4), taper(col, ((380, .93), (384, .93)), 'frame', .3)]
    for s in (-1, 1): P += [F(ccw([(-13, 399), (13, 399), (6, 382), (-6, 382)]), *sorted((s*13, s*18)), 'frame', .7, 3), F(ccw([(-8, 397), (8, 397), (3.4, 385.6), (-3.4, 385.6)]), *sorted((s*17.6, s*18.8)), 'dark', .3)]
    sec = [(0, 395, 416, 25), (24, 395.6, 416, 25), (44, 396.8, 416.4, 19), (66, 397.8, 416.6, 15), (73, 402.6, 416.8, 13)]; W1 = []
    ring = lambda x, a, b, w: [(x, w-3, a), (x, w, a+3), (x, w, b-3), (x, w-3, b), (x, -w+3, b), (x, -w, b-3), (x, -w, a+3), (x, -w+3, a)]; w = bevel(loft('wing', [ring(-x, a, b, y) for x, a, b, y in sec[:0:-1]]+[ring(*q) for q in sec], 'frame'), .7, 3, 20); P.append(w)
    for s in (-1, 1):
        wy = lambda x: next(a[3]+(b[3]-a[3])*(x-a[0])/(b[0]-a[0]) for a, b in zip(sec, sec[1:]) if x <= b[0]); L = lambda z0, z1, x0, x1, o, m: loft('rib', [[(x, s*(wy(x)-1), z0), (x, s*(wy(x)-1), z1), (x, s*(wy(x)+o), z1-.7), (x, s*(wy(x)+o), z0+.7)][::-s] for x in np.linspace(x0, x1, 9)], m)
        W1 += [bevel(L(z, z+2.6, 27, 64, 1.0, 'paint'), .2, 2) for z in (401, 405.4, 409.8)]+[F(rr(-20, 400, 20, 413, 1.6), *sorted((s*24.6, s*26.4)), 'paint', .4, 3), F(rr(-14, 403, 14, 410, 1), *sorted((s*26, s*27.2)), 'dark', .25)]+[bolt((x, s*26.4, z), (0, s, 0), .8, .45, 'steel', 'socket') for x in (-17.6, 17.6) for z in (402.4, 410.6)]
    P += W1[:3]+[o for o in moved([link(bpy.data.objects.new('r', o.data.copy())) for o in W1[:3]], Matrix.Rotation(math.pi, 4, 'Z'))]+W1[3:]+[bevel(L2, .2, 2) for L2 in []]
    n = len(W1)//2; P += [link(bpy.data.objects.new('r', o.data.copy())) for o in []]; P += moved([link(bpy.data.objects.new('r', o.data.copy())) for o in W1[n:n+3]], Matrix.Rotation(math.pi, 4, 'Z'))
    P += flat(both_x([H(rr(30, -9, 58, 9, 2), 395.0, 398.4, 'paint', .4, 3), H(rr(35, -5, 53, 5, 1.4), 394.2, 395.6, 'dark', .25), B(74.4, -8, 405, 76, 8, 414, 'steel', .4)]))
    return join('pillar', flat(P))
def pillar_quads():
    """the glow, with the game's own material"""
    n = 32; R = []
    for i in range(n+1): a = math.pi/2-2*math.pi*i/n; x, y = 23.4*math.sin(a), -15.8*math.cos(a); R.append((x*.99, y*.99, 72+34*(abs(x)/23.4)**1.4, 374.2, .5+.5*x/23.4))
    for a, b in zip(R, R[1:]):
        q = ((a[0], a[1], a[2]), (b[0], b[1], b[2]), (b[0], b[1], b[3]), (a[0], a[1], a[3])); u = ((a[4], 0), (b[4], 0), (b[4], 1), (a[4], 1)); m = ((a[0]+b[0])/2, (a[1]+b[1])/2); f = (b[1]-a[1])*m[0]-(b[0]-a[0])*m[1] > 0; yield ('models/mapobjects/cpu/sab_shield2_add',)+(q if f else q[::-1])+(u if f else u[::-1],)
PILLAR = [('column', ccw([(-57, -13), (-20, -32), (20, -32), (57, -13), (57, 13), (20, 32), (-20, 32), (-57, 13)]), 0, 37), ((-24, -16, 37), (24, 16, 396)), ((24, -13, 60), (48, 13, 100)), ((46, -13, 40), (84, 13, 72)), ((-48, -13, 60), (-24, 13, 100)), ((-84, -13, 40), (-46, 13, 72)), ((-74, -18, 397), (74, 18, 417))]

# ---- shield: half a shell of armour on a hinge ----
FACETS = [((2, -42), (36, -34.4)), ((36, -34.4), (57, -21.4)), ((57, -21.4), (57, 21.4)), ((57, 21.4), (36, 34.4)), ((36, 34.4), (2, 42))]
def shield():
    P = []; outer = [f[0] for f in FACETS]+[(2, 42)]; inner = [(2, 36), (33, 29.4), (51, 18.4), (51, -18.4), (33, -29.4), (2, -36)]; shell = ccw(outer+inner)
    a = H(shell, -43, 238, 'dark', 0); P.append(bevel(a, .5, 2, 30))
    lo = [-30, -45, -45, -45, -30]; hi = [214, 236, 241, 236, 214]
    for k, (p, q) in enumerate(FACETS):
        u = Vector((q[0]-p[0], q[1]-p[1], 0)); L = u.length; u.normalize(); o = Vector((u.y, -u.x, 0)); M = Matrix(((u.x, -o.x, 0, p[0]), (u.y, -o.y, 0, p[1]), (0, 0, 1, 0), (0, 0, 0, 1))); I = []; z0, z1 = lo[k], hi[k]   # local: x along the facet, -y outwards
        head = 196
        if k == 2:
            b = F(rr(.6, z0, L-.6, head-1, 1.6), -3.2, .5, 'paint', 0); cut(b, F([(13, z0+22), (L-13, z0+22), (L-13, 172), (L-17, 180), (L-17, 192), (17, 192), (17, 180), (13, 172)], -9, -1.4, 'dark', 0), F([(12+(L/2-12)*(1-math.cos(t)), z0-1+16*math.sin(t)) for t in (math.pi*i/20 for i in range(21))], -9, -1.6, 'dark', 0)); I += [bevel(b, .5, 3, 30)]
            I += [F([(14.4, z0+23.4), (L-14.4, z0+23.4), (L-14.4, 171), (L-18.4, 179), (L-18.4, 190.6), (18.4, 190.6), (18.4, 179), (14.4, 171)], -2.8, -1, 'frame', .4, 3)]+[F(rr(17.4, z, L-17.4, z+33, 1), -3.5, -2.4, 'steel', .25) for z in range(-17, 160, 37)]+[bolt((x, -3.5, z+e), (0, -1, 0), .8, .4, 'steel', 'socket') for z in range(-17, 160, 37) for x in (19.4, L-19.4) for e in (2.2, 30.8)]
            I += [disc((L/2, -1.2, z0+5), (0, -1, 0), 4.4, 1.6, 'steel', .3, 36), disc((L/2, -2.6, z0+5), (0, -1, 0), 2.2, .7, 'dark', .1, 6)]+[F(rr(x, z, x+4.6, z+13, .8), -3.6, -2.6, 'frame', .25) for x in (4, L-8.6) for z in range(-22, 176, 24)]
            I += [F(rr(-1, head, L+1, z1, 1.6), -5.4, .5, 'paint', .6, 3), F(rr(10, head-4, L-10, z1-3, 1.2), -6.6, -4, 'frame', .4, 3)]+[F(rr(x, head-7, x+3.6, head+7, .8), -7.6, -5, 'steel', .3) for x in (12, L-15.6)]+[F(rr(15, z, L-15, z+1.8, .8), -7.0, -6.2, 'dark', .15, 1) for z in range(210, 234, 4)]
        elif k in (1, 3):
            I += [F(rr(.6, z0, L-.6, head-1, 1.6), -3, .5, 'paint', .5, 3), F(rr(5, z0+16, L-5, 184, 2), -4.2, -2.4, 'frame', .5, 3), F(rr(-.6, head, L+.6, z1, 1.6), -5.2, .5, 'paint', .6, 3)]+[F(rr(8, z, L-8, z+22, 1.2), -4.9, -3.8, 'paint', .3, 3) for z in range(-24, 160, 26)]+[bolt((L/2, -4.9, z+e), (0, -1, 0), .7, .4, 'steel', 'socket') for z in range(-24, 160, 26) for e in (3, 19)]+[bolt((x, -3, z), (0, -1, 0), .9, .5) for x in (4, L-4) for z in (-39, 190)]+[F(rr(8, z, L-8, z+2.2, .9), -5.6, -4.8, 'dark', .2, 1) for z in (204, 210, 216, 222)]
        else:
            m = lambda x: x if k == 0 else L-x; R = lambda x0, z0, x1, z1, r=1: rr(min(m(x0), m(x1)), z0, max(m(x0), m(x1)), z1, r); b = F(R(1, z0, L-.6, 193, 1.6), -2.6, .5, 'paint', 0); S = []
            for i, z in enumerate(range(4, 128, 15)):   # slanted slots
                x = 9 if i % 2 else 20; q = [(m(x), z), (m(x+7), z+9), (m(x+7), z+12.6), (m(x), z+3.6)]; S.append(F(ccw(q), -9, -1.2, 'dark', 0))
            cut(b, *S, F(R(26.6, 132, 31.4, 188, 2), -9, -1.0, 'dark', 0)); I += [bevel(b, .4, 3, 30), F(R(4, -24, 30, -8, 1.4), -3.8, -2, 'frame', .4, 3), F(R(27.6, 134, 30.4, 186, 1.2), -2.2, -.6, 'steel', .3)]
            I += [F(R(2, 134, 24, 188, 1.6), -3.6, -2, 'frame', .4, 3), F(R(5, 160, 21, 184, 1.2), -4.4, -3.2, 'paint', .3, 3), F(R(5, 138, 21, 155, 1.2), -4.0, -3.2, 'dark', .2)]+[F(R(6.4, z, 19.6, z+1.8, .8), -4.6, -3.8, 'steel', .15, 1) for z in (140, 144, 148, 152)]+[bolt((m(x), -3.6, z), (0, -1, 0), .8, .45, 'steel', 'socket') for x in (3.6, 22.4) for z in (136, 157.4, 186)]+[bolt((m(x), -3.8, z), (0, -1, 0), .8, .45, 'steel', 'socket') for x in (6.6, 27.4) for z in (-21.4, -10.6)]
            I += [F(R(0, 194, L+.6, z1, 1.6), -4.8, .5, 'paint', .6, 3)]+[F(R(8, z, 28, z+2.2, .9), -5.3, -4.4, 'dark', .2, 1) for z in (199, 204, 209)]
        P += moved(flat(I), M)
    # what is seen from behind: ribs, the lifting rams and their brackets
    P += [B(50.4, y-1.2, -40, 45.4, y+1.2, 234, 'frame', .4, 3) for y in (-14, 0, 14)]+[H(ccw([(x*.985-1, y*.975) for x, y in inner]+[(x*.86-1, y*.80) for x, y in inner[::-1]]), z, z+3.4, 'frame', .5, 3) for z in (-20, 40, 100, 160, 218)]
    for s in (-1, 1): P += [tube('ram', [(2.6, s*24, 26), (2.6, s*24, 128)], 3.4, 'paint', 8, 28), tube('ram', [(2.6, s*24, 126), (2.6, s*24, 214)], 2.0, 'steel', 8, 24), B(-2.4, s*21.6, 25.6, 5, s*26.2, 40.6, 'frame', .8, 4), B(-1.4, s*21.6, 205, 5, s*26.2, 217, 'frame', .8, 4), ringed((2.6, s*24, 126), Z, 4.2, 5, 'steel', .5, 32), B(0, s*23, 27, 12, s*34, 38, 'dark', .6, 3), B(0, s*23, 207, 10, s*36, 215, 'dark', .6, 3)]
    # side plates that carry the shell on the hinge
    cheek = ccw([(-33.6, -49), (-32, -58), (30, -58), (43, -51), (44, -43), (10, -40), (1.6, -29), (1.6, -.6), (-22.8, -.6), (-22.8, -29)])
    for s in (-1, 1):
        y = lambda a, b: sorted((s*a, s*b)); pl = F(cheek, *y(36, 41.6), 'frame', 0); hole = lambda x, z, r: moved([cyl('h', (x, s*30, z), (0, s, 0), r, 30, 24, 'dark')], Matrix()); cut(pl, *hole(-26, -52, 2.4), *hole(-16, -12, 1.8), F(rr(-14, -53.6, -5, -50.4, 1.5), *y(30, 60), 'dark', 0)); P += [bevel(pl, .6, 4, 30), F(ccw([(-20, -5), (-1.4, -5), (-1.4, -30), (7, -43), (-6, -46), (-28, -46), (-20, -28)]), *y(41.2, 42.6), 'paint', .4, 3)]
        P += [F(rr(18.6, -54.6, 32, -47.4, 1.2), *y(41, 42.8), 'dark', .3), F(rr(20, -53.2, 30.6, -48.8, .8), *y(42.4, 43.4), 'accent', .25), F(ccw([(-13, -43), (-4, -43), (-8.5, -35)]), *y(42.4, 42.8), 'accent', .05, 1), F(ccw([(-11.2, -42), (-5.8, -42), (-8.5, -37)]), *y(42.6, 42.95), 'dark', .04, 1)]
        P += [bolt((x, s*42.6, z), (0, s, 0), .9, .5, 'steel', 'socket') for x, z in ((-18, -7), (-3.4, -7), (-18, -24), (-24.6, -43.4), (2, -43))]+[bolt((x, s*41.6, z), (0, s, 0), 1.2, .7) for x, z in ((6, -54), (38, -50))]
        # knuckles of the hinge
        P += [disc((22, s*26, -84), (0, s, 0), 21, 11, 'paint', 1.4, 64), disc((22, s*36.6, -84), (0, s, 0), 15, 2, 'frame', .6, 56), disc((22, s*38.2, -84), (0, s, 0), 8, 1.6, 'steel', .4, 48), disc((22, s*39.6, -84), (0, s, 0), 3.8, .8, 'dark', .15, 6)]+[bolt((22+11.6*math.cos(a), s*38.6, -84+11.6*math.sin(a)), (0, s, 0), 1.1, .7) for a in round_(8, .39)]
        P += [tube('hose', [(6, s*30, -58), (-2, s*32, -66), (-1, s*31, -80), (6, s*28, -92)], 1.7, 'rubber', 2, 16, .25, 1.6), tube('hose', [(12, s*32, -58), (5, s*34.4, -68), (5, s*33.6, -78)], 1.2, 'steel', 2, 14)]
    P += [disc((22, -27, -84), Y, 17.5, 54, 'dark', .8, 64)]+[ringed((22, y, -84), Y, 18.6, 4, 'frame', .6, 64) for y in (-14, 0, 14)]
    P += [bevel(loft('block', [[(x, y, z) for x, y in rr(x0, -b, x1, b, 5, 6)] for z, x0, x1, b in ((-72, 3, 48, 27), (-60, -1, 50, 34.6), (-46, -1, 52, 35), (-43, 1, 50, 33))], 'paint'), .8, 4, 25)]
    M = frame_on((44, 0, -52), (.66, 0, -.75))   # snout: the lock that holds the shield up
    P += moved([taper(ccw([(-14, -16), (14, -16), (16, -10), (16, 10), (14, 16), (-14, 16), (-16, 10), (-16, -10)]), ((-6, 1), (10, 1), (16, .86), (20, .7)), 'paint', 1.2, 4), taper(rr(-9, -9, 9, 9, 3), ((18, 1), (30, 1), (34, .8)), 'frame', .8, 4), H(rr(-6, -6, 6, 6, 2), 33, 36, 'steel', .5, 3), H(rr(-3, -3, 3, 3, 1), 35.6, 36.4, 'dark', .15)]+[bolt((x, y, 16), Z, 1.1, .7) for x in (-11.4, 11.4) for y in (-10, 10)]+[bolt((s*15.9, y, 4), (s, 0, 0), 1.0, .6) for s in (-1, 1) for y in (-7, 7)], M)
    P += [F(rr(10, -112, 34, -98, 2.4), -24, 24, 'frame', 1.0, 4), B(15, -18, -113.4, 29, 18, -111, 'dark', .5, 3), B(-1.6, -14, -66, 2, 14, -48, 'frame', .6, 3), B(-2.4, -10, -63, -1, 10, -51, 'dark', .3)]
    return join('shield', flat(P))
SHIELD = [('column', ccw([(0, -43), (36, -37), (60, -22), (52, -18), (32, -30), (0, -36)]), -44, 240), ('column', ccw([(0, 43), (36, 37), (60, 22), (52, 18), (32, 30), (0, 36)]), -44, 240), ((51, -22, -44), (61, 22, 241)), ((-34, -42.5, -58), (44, -35.5, -1)), ((-34, 35.5, -58), (44, 42.5, -1)), ((0, -38, -112), (43, 38, -44)), ((43, -13, -78), (74, 13, -44))]

# ---- gate of the arena: slanting beams that carry a lintel; half of it, the prop mirrors it ----
def gate():
    P = []; beam = ccw([(222, .3), (166, .3), (67, 134.6), (57, 141), (0, 141), (0, 168.6), (52, 168.6), (83, 168), (90, 177.4)])
    wall_ = ccw([(161, 0), (77, 0), (77, 112), (66, 133), (56, 138)]); P += [F(wall_, -23, .2, 'dark', 0), F(ccw([(158, -4.6), (72, -4.6), (72, .8), (161, .8)]), -26, .2, 'frame', .5, 3)]
    b = F(ccw([(216, .4), (166, .4), (67.6, 133), (57, 140), (0, 140), (0, 181), (80, 181), (86, 172)]), -31, .2, 'dark', .4); P.append(b)
    f = F(ccw([(209.6, .8), (166.6, .8), (69, 133.8), (58, 141.4), (0, 141.4), (0, 167), (83, 167)]), -36.4, -30, 'paint', 0); T = lambda q: F(ccw(q), -60, -34.2, 'dark', 0); cut(f, T([(196, 9), (175, 9), (166, 22), (190, 22)]) , T([(183.4, 33), (160, 33), (112, 98), (134, 98)]) , T([(125, 110), (103, 110), (87, 131), (109, 131)]), T([(-9, 146), (30, 146), (34, 150), (34, 158), (30, 162), (-9, 162)]), T([(41, 146), (58, 146), (67, 140), (76, 152), (66, 162), (41, 162)])); P.append(bevel(f, .7, 3, 25))
    P += [F(ccw([(224, -.6), (212, -.6), (84, 169), (91, 179)]) if 0 else ccw([(221.6, .6), (212, .6), (85, 168.6), (90, 176.6), (86, 181)]), -33, .2, 'frame', .8, 4)]
    I = lambda q, d, m, e=.4: F(inset(ccw(q), 1.6), -36.2-d, -33.6, m, e, 3); P += [I([(196, 9), (175, 9), (166, 22), (190, 22)], -.6, 'steel'), I([(183.4, 33), (160, 33), (112, 98), (134, 98)], -.4, 'frame'), I([(125, 110), (103, 110), (87, 131), (109, 131)], -.6, 'steel'), I([(41, 146), (58, 146), (67, 140), (76, 152), (66, 162), (41, 162)], -.4, 'frame'), F(rr(-9, 147.6, 32.4, 160.4, 3), -35.6, -33.6, 'frame', .4, 3)]
    d = Vector((-(183.4-134), 98-33)).normalized(); n = Vector((d.y, -d.x))   # along the beam, and across it
    for k in range(9): c = Vector((171.5, 37))+d*(6+k*7.4); P.append(F(ccw([tuple(c+d*a+n*b_) for a, b_ in ((-1.3, -7), (1.3, -7), (1.3, 7), (-1.3, 7))]), -36.6, -35.2, 'dark' if k % 3 else 'steel', .3, 2))
    for x, z in ((203, 5), (172, 5), (190, 27.6), (158, 27.6), (139, 104), (108.6, 104), (113.6, 135.6), (84.6, 135.6), (80, 163), (36.6, 150), (36.6, 158)): P.append(bolt((x, -36.4, z), (0, -1, 0), 1.3, .8))
    for t in (.12, .3, .48, .66, .84): c = Vector((217, 6))*(1-t)+Vector((88, 172))*t; P.append(moved([B(-7, -34.4, -2.4, 7, -31, 2.4, 'steel', .6, 3)], Matrix.Translation((c.x, 0, c.y)) @ Matrix.Rotation(math.radians(52.6), 4, 'Y'))[0])
    # inner beam, the louvred wall behind it, and the jamb of the opening
    P += [F(ccw([(157, .4), (148, .4), (76.4, 100), (76.4, 112), (66, 134), (70, 134)]), -33, -22, 'frame', .8, 3), F(ccw([(76.6, .4), (64.2, .4), (64.2, 113.4), (53.4, 127.8), (0, 127.8), (0, 141.6), (58, 141.6), (68, 134), (76.6, 112)]), -26, .2, 'paint', .8, 4), F(ccw([(73.4, 6), (67.2, 6), (67.2, 112), (58, 124.6), (62.6, 128.4), (73.4, 110)]), -27.4, -25, 'frame', .4, 3)]
    P += [F(rr(80, z, max(83, 146.5-z*.72), z+3.4, 1.4), -26, -22.4, 'frame', .7, 3) for z in range(8, 84, 7)]+[bolt((70.4, -27.4, z), (0, -1, 0), 1.0, .6, 'steel', 'socket') for z in range(12, 112, 16)]+[F(rr(4, 130.6, 50, 138.6, 1.4), -27.6, -25, 'frame', .4, 3)]+[F(rr(x, 132.4, x+9, 136.8, .8), -28.4, -27, 'dark', .25) for x in (7, 19, 31)]
    P += [W(rr(-22, z, -4, z+17, 1.6), 63.4, 65.4, 'frame', .4, 3) for z in (8, 30, 52, 74, 92)]+[W(rr(-19, z+3, -7, z+14, 1.2), 62.9, 64, 'dark', .25) for z in (8, 30, 52, 74)]
    # lintel: warning lamp, crest with a ventilated box
    P += [F(ccw([(0, 166), (46, 166), (50, 172), (48, 180.6), (0, 180.6)]), -30, .2, 'frame', .8, 4), F(ccw([(0, 180), (43, 180), (43, 186.2), (0, 186.2)]), -17, .2, 'paint', .6, 3), F(ccw([(0, 166.6), (20.4, 166.6), (17.4, 179.6), (17, 186), (0, 189.2)]), -33.4, -16, 'paint', .8, 4), F(ccw([(-1, 170), (15.6, 170), (13.6, 177.6), (-1, 177.6)]), -34.6, -33, 'dark', .3), F(rr(0, 185.6, 26.6, 189.7, 1), -15.8, .2, 'frame', .5, 3)]
    P += [F(rr(2, 171.4, 12.6, 176.2, .8), -35.4, -34.2, 'accent', .3)]+[F(rr(23.6, z, 43, z+2, .9), -31, -29.4, 'dark', .2, 1) for z in (169, 172.6, 176.2)]+[F(rr(56, 170, 79, 178.4, 1.2), -32.4, -30, 'steel', .4, 3)]+[bolt((x, -30, 178.4), (0, -1, 0), .9, .5, 'steel', 'socket') for x in (24, 45)]
    P += [tube('cable', [(x, -33+o, 6), (x-44, -34.6+o, 66), (x-92, -33+o, 130)], 1.6, 'rubber', 4, 16) for x, o in ()]
    box = H(rect(0, -99, 400, 99), -60, 400, 'dark', 0); R = []
    for q in flat(P):
        z = [v.co.x for v in q.data.vertices]
        if min(z) < 0: cut(q, link(bpy.data.objects.new('box', box.data.copy())), op='INTERSECT')
        R.append(q)
    bpy.data.objects.remove(box); return join('gate', R)
GATE = [((-90, -34, 128), (90, 0, 186))]+[q for s in (1, -1) for q in ((((64 if s > 0 else -100), -30, 0), ((100 if s > 0 else -64), 0, 128)), (((100 if s > 0 else -130), -34, 0), ((130 if s > 0 else -100), 0, 118)), (((130 if s > 0 else -165), -35, 0), ((165 if s > 0 else -130), 0, 72)), (((165 if s > 0 else -215), -35, 0), ((215 if s > 0 else -165), 0, 30)))]
