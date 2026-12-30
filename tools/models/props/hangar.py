# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The two control towers high up in the Mars City hangar: a long hull with a slanted glazed nose, masts, dishes and lamps. They look along +x."""
from cranes import *

def face(a, b, c, d):
    """space of a slanted wall: x along its lower edge a-b, y up to the edge c-d, z out of it; also its width and height"""
    a, b, c, d = map(Vector, (a, b, c, d)); u = (b-a).normalized(); o = (a+b)/2; v = (c+d)/2-o; v = (v-u*v.dot(u)); h = v.length; v.normalize(); m = Matrix((u, v, u.cross(v))).transposed().to_4x4(); m.translation = o; return m, (b-a).length, h
def aim(at, n):
    """space whose z looks along n and whose y points up"""
    n = Vector(n).normalized(); u = Vector((0, 0, 1)).cross(n).normalized(); m = Matrix((u, n.cross(u), n)).transposed().to_4x4(); m.translation = Vector(at); return m
def beam(p, y0, y1, w=8, mat='frame'):
    """a bar of rectangular section in the x-z plane through the points p"""
    p = [Vector((a, b)) for a, b in p]; L, S = [], []
    for i, q in enumerate(p):
        d = ((p[i+1]-q).normalized() if i+1 < len(p) else Vector((0, 0)))+((q-p[i-1]).normalized() if i else Vector((0, 0))); d.normalize(); n = Vector((-d.y, d.x))*w/2; L.append(tuple(q+n)); S.append(tuple(q-n))
    return Fy(L+S[::-1], y0, y1, mat, .8, 3)
def radar(at, n, r, foot=None):
    """a round dish with a feed on three legs; foot: height of the deck it stands on"""
    k = r/25; f = lambda x: .012*x*x/k; face_ = [(x*k, f(x*k)) for x in (22, 17, 11, 5, .01)]; Q = [lathe([(.01, -3*k), (6*k, -2.6*k)]+[(x*k, f(x*k)-1.5*k) for x in (11, 17, 22, 25)]+[(25.6*k, 6.6*k), (25*k, 8.2*k), (24*k, 7.9*k)]+face_, (0, 0, 0), Z, 'lamp', 0, 72)]
    Q += [sweep([(21*k*math.cos(a), 21*k*math.sin(a), 5*k), (1.6*k*math.cos(a), 1.6*k*math.sin(a), 17*k)], .55*k, 'steel', n=8) for a in (.5, .5+2*math.pi/3, .5+4*math.pi/3)]+[bevel(cyl('feed', (0, 0, 14.6*k), Z, 2.4*k, 5*k, 28, 'dark'), .5*k, 2), bevel(cyl('hub', (0, 0, -8*k), Z, 5*k, 7*k, 32, 'frame'), .8*k, 2)]
    P = moved(flat(Q), aim(at, n))
    if foot is not None: b = aim(at, n) @ Vector((0, 0, -7*k)); P += [bevel(cyl('pole', (b.x, b.y, foot-1), Z, 2.6*k, b.z-foot+2, 24, 'steel'), .3, 1), Hz(rr(b.x-9, b.y-9, b.x+9, b.y+9, 2), foot-1, foot+2.4, 'frame', .7, 3)]
    return P
def panel(at, n, w, h, foot=None):
    """a flat square aerial in a frame"""
    Q = [Hz(rr(-w/2, -h/2, w/2, h/2, 3), -4, 0, 'frame', 1, 3), Hz(rr(-w/2+3.4, -h/2+3.4, w/2-3.4, h/2-3.4, 2), -1, 1.4, 'paint', .8, 3), Hz(rr(-w*.3, -4, w*.3, 4, 1), -9, -3.6, 'steel', .8, 3), Hz(rr(-4, -h*.42, 4, h*.42, 1), -8, -3.6, 'steel', .8, 3)]
    P = moved(flat(Q), aim(at, n))
    if foot is not None:
        for s in (-1, 1): b = aim(at, n) @ Vector((s*w*.24, 0, -7)); P += [bevel(cyl('pole', (b.x, b.y, foot-1), Z, 2.4, b.z-foot+2, 24, 'steel'), .3, 1), Hz(rr(b.x-8, b.y-8, b.x+8, b.y+8, 2), foot-1, foot+2.4, 'frame', .7, 3)]
    return P
def beacon(x, y, z, foot=None): return [bevel(cyl('lamp', (x-6.4, y, z), X, 3.4, 5, 28, 'lamp'), .8, 3), bevel(cyl('lamp', (x-8, y, z), X, 4.2, 3.4, 28, 'dark'), .5, 2)]+([bevel(cyl('pole', (x-6.4, y, foot-1), Z, 1, z-foot, 14, 'steel'), .2, 1)] if foot is not None else [])
def light_box(m, x0, x1, y0, y1, d=2.6):
    o = Hz(rr(x0-2.6, y0-2.6, x1+2.6, y1+2.6, 1.8), -2, d, 'dark', 0); cut(o, Hz(rr(x0, y0, x1, y1, .6), -.4, 9, 'dark', 0)); return moved([bevel(o, .6, 3, 30)], m)
def chevron(m, y, s=1):
    o = Hz([(-17*s, y), (17*s, y), (0, y+13*s)], -.5, 1.1, 'accent', 0); cut(o, Hz([(-9.6*s, y+2.8*s), (9.6*s, y+2.8*s), (0, y+10*s)], -3, 9, 'accent', 0)); return moved([bevel(o, .25, 2, 30)], m)
def hull(H, low):
    """H: (z, x where the nose starts at the sides, x of its flat front) from the bottom to the deck"""
    ring_ = lambda z, a, b: [(-735, -215, z), (a, -215, z), (b, -105, z), (b, 85, z), (a, 195, z), (-735, 195, z)]; R_ = [ring_(*h) for h in H]; P = [bevel(loft('hull', R_, 'paint'), 1.6, 3, 12)]; F = lambda i, k: face(R_[i][k], R_[i][k+1], R_[i+1][k+1], R_[i+1][k])
    for k in (1, 2, 3):
        m, w, h = F(4, k); P += moved([Hz(rr(-w/2+17, 5, w/2-17, h-3, 3), -1, 2, 'frame', .9, 3), Hz(rr(-w/2+21, 8, w/2-21, h-6, 2), 1, 2.8, 'steel', .5, 3)]+[disc((x, y, 2.4), Z, 3, 1.5, 'steel', .6, 28) for x in np.linspace(-w/2+34, w/2-34, 5) for y in (h*.36, h*.7)], m)   # riveted blinds over the glass
        for i in (1, 3, 4): m, w, h = F(i, k); P += moved([Hz(rr(s*(w/2-8)-4.4, 3, s*(w/2-8)+4.4, h-3, 1.4), -1, 2.2, 'paint', .9, 3) for s in (1, -1)], m)
        m, w, h = F(3, k)
        if k == 2: P += light_box(m, -57, 54, 4.4, 13.6)+light_box(m, -89, -63, 4.4, 13.6)+light_box(m, 62, 88, 4.4, 13.6)+light_box(m, -57, 54, 38.4, 47.6)+light_box(m, -89, -63, 38.4, 47.6)+light_box(m, 62, 88, 38.4, 47.6)+chevron(m, 18.6)
        else: P += chevron(m, 24)+moved([Hz(rr(-13, 6, 13, 19, 1.6), -1, 1.6, 'dark', .6, 3), Hz(rr(-w/2+22, 5, -24, 16, 1.6), -1, 1.4, 'frame', .6, 3), Hz(rr(24, 5, w/2-22, 16, 1.6), -1, 1.4, 'frame', .6, 3)], m)
        m, w, h = F(1, k)
        if k != 2: o = Hz(rr(-w/2+20, 11, w/2-20, h-9, 4), -1, 2.6, 'frame', 0); cut(o, Hz(rr(-w/2+26, 17, w/2-26, h-15, 2.4), -4, 9, 'dark', 0)); P += moved([bevel(o, .9, 3, 30), Hz(rr(-w/2+25, 16, w/2-25, h-14, 1), -.6, .7, 'screen', .1)], m)
    z0, z1 = H[0][0], H[-1][0]
    for s, y in ((-1, -215), (1, 195)):   # long plain panels on the sides
        for k in range(4):
            x0 = -728+k*89; P += [Fy(rr(x0, 642, x0+83, 728, 4), y-1.8, y+1.8, 'paint', 1, 3), Fy(rr(x0, 578 if k % 3 else 596, x0+83, 634, 4), y-1.8, y+1.8, 'paint', 1, 3)]
        P += [Fy([(-735, z0+1), (-364, z0+1), (-364, z0+36), (-735, z0+36)], y-2.6, y+2.6, 'frame', 1.2, 3)]
    P += [Hz(rr(-730+k*98, -208+j*202, -636+k*98, -10+j*202, 4), 735, 737.6, 'paint', .9, 3) for k in range(4) for j in range(2)]
    a, b = H[-1][1:]; e = [(-735, -212), (a-1, -212), (b-3, -103.6), (b-3, 83.6), (a-1, 192), (-735, 192)]; P += [Hz([p, q, (q[0]-(3 if i else 0), q[1]*.985), (p[0]-3, p[1]*.985)], 735, 741, 'frame', .7, 2) for i, (p, q) in enumerate(zip(e[1:4], e[2:5]))]   # low kerb round the nose
    return P
def tower1():
    H = [(544, -359, -259), (553, -349, -249), (605, -341, -241), (633, -313, -213), (687, -309, -209), (729, -329, -229), (736, -340, -240)]; P = hull(H, 544); m, w, h = face((-249, -105, 553), (-249, 85, 553), (-241, 85, 605), (-241, -105, 605))
    P += light_box(m, -89, -63, 1.6, 10.8)+light_box(m, 62, 88, 1.6, 10.8)+[Fy([(-272, 577), (-238, 581), (-224, 612), (-230, 626), (-272, 629)], -73.9, 53.9, 'paint', 1.6, 3), Fy([(-240, 584.6), (-235, 584.6), (-224.6, 607.6), (-229, 608.6)], -64, 44, 'frame', .8, 3)]
    # masts
    for y0 in (-90.7, 60.3): P += [beam([(-243, 735), (-279, 766), (-317, 828), (-370, 932)], y0, y0+8), Fy([(-262, 736), (-232, 736), (-236, 744), (-254, 756)], y0-1.6, y0+9.6, 'frame', .9, 3)]
    for y0 in (-207.4, 182.6): P += [beam([(-344, 730), (-359, 754), (-402, 817)], y0, y0+5.8, 7)]
    for x, z in ((-256, 746.4), (-268, 756.8), (-324, 843), (-333.6, 862)): P += [bevel(cyl('bar', (x, -86, z), Y, 2, 150, 24, 'steel'), .2, 1)]
    # lattice tower with a cabinet
    for y0 in (-42.6, 10.4): P += [beam([(-309, 736), (-276, 797), (-276, 961)], y0, y0+8, 10), beam([(-392, 812), (-279, 812)], y0+3, y0+5.4, 7.6), beam([(-392, 859), (-279, 859)], y0+3, y0+5.4, 7.6), beam([(-388, 736), (-388, 863)], y0+2, y0+6.4, 5), Hz(rr(-318, y0-3, -300, y0+11, 2), 735, 739, 'frame', .8, 3)]
    P += [Wx(rr(-46.5, z-1.4, 23.5, z+10.4, 1.6), -276, -271, 'frame', .8, 3) for z in (791.6, 871.6, 951.6)]+[bevel(cyl('bar', (-278, -36, z), Y, 2.4, 50, 24, 'steel'), .2, 1) for z in (816, 846)]
    for z in (791.6, 871.6, 951.6): P += light_box(face((-271, -45.9, z), (-271, 22.9, z), (-270.4, 22.9, z+9), (-270.4, -45.9, z+9))[0], -34.4, 34.4, 0, 9.05, 2.2)
    P += [Hz(rr(-303, -44, -276, 20, 2), 884, 959, 'paint', 1.4, 3), Wx(rr(-32, 890, 8, 947, 3), -277, -274.2, 'frame', .8, 3), Wx(rr(-28, 894, 4, 943, 2), -275, -273.2, 'paint', .6, 3)]+[Wx(rr(-24, 900+k*6, 0, 903.4+k*6, 1), -274, -272.6, 'dark', .4, 2) for k in range(3)]+[Fy(rr(-298, 892, -281, 950, 2), y, y+2, 'frame', .6, 3) for y in (-45.4, 19.4)]
    # aerials, dishes, lamps
    n = (.9, .37, .24); P += radar((-337, 126.5, 762), n, 25, 736)+panel((-309.5, -144.7, 792), n, 110, 100, 736)+panel((-294, -137.2, 796.4), n, 58, 54)+[Hz(rr(-5, -5, 5, 5, 1), 0, 13, 'steel', .5, 3)][:0]
    P += moved([Hz(rr(-6, -6, 6, 6, 1.2), -17, -3, 'steel', .6, 3)], aim((-294, -137.2, 796.4), n)); P += radar((-309, -144, 866), (.94, .3, .16), 22)+[bevel(cyl('pole', (-317, -146.6, 780), Z, 2.4, 86, 24, 'steel'), .3, 1)]+radar((-286.5, -13, 851.4), (.99, 0, .16), 13.5)+[bevel(cyl('bar', (-291, -38, 851), Y, 1.8, 50, 20, 'steel'), .2, 1)]
    P += beacon(-228.7, -103, 755.3, 728)+beacon(-228.7, 83, 755.3, 728)+beacon(-264, -123, 805)+[sweep([(-271, -124.6, 805), (-298, -134.6, 799)], 1.2, 'steel', n=10)]
    return join('hangar1tower', flat(P))
TOWER1 = [('column', [(-735, -215), (-350, -215), (-250, -105), (-250, 85), (-350, 195), (-735, 195)], 544, 605), ('column', [(-735, -215), (-320, -215), (-218, -105), (-218, 85), (-320, 195), (-735, 195)], 605, 736), ((-312, -46, 736), (-271, 22, 961)), ((-350, -200, 736), (-280, -90, 845))]
def tower2():
    H = [(526, -349, -234), (538, -339, -224), (605, -331, -216), (633, -313, -144.4), (687, -309, -138.3), (729, -329, -168.7), (736, -340, -188)]; P = hull(H, 526); m, w, h = face((-224, -105, 538), (-224, 85, 538), (-216, 85, 605), (-216, -105, 605))
    P += light_box(m, -90.4, -64.4, 3, 12.1)+light_box(m, 64.6, 90.6, 3, 12.1)
    # the leg under the hull, with a keel that runs up its front
    P += [Fy([(-567.8, 382), (-279.8, 382), (-215.8, 446), (-215.8, 527), (-203.3, 572), (-203.3, 618), (-230, 626), (-567.8, 626)], -57.9, 38.1, 'paint', 2, 3), Fy([(-567, 366), (-271.8, 366), (-199.8, 438), (-199.8, 526), (-187.3, 572), (-187.3, 617), (-197, 628), (-240, 628), (-240, 450), (-300, 390), (-567, 390)], -49.9, 30.1, 'frame', 1.8, 3)]
    for s, y in ((-1, -57.9), (1, 38.1)): P += [Fy([(-556, 392), (-404, 392), (-404, 516), (-556, 516)], y-1.8, y+1.8, 'paint', 1.2, 3), Fy([(-392, 392), (-286, 392), (-228, 450), (-228, 516), (-392, 516)], y-1.8, y+1.8, 'frame', 1.2, 3), Fy([(-380, 402), (-291, 402), (-239, 454), (-239, 506), (-380, 506)], y-3, y+3, 'paint', 1, 3)]
    P += [Wx(rr(-40, 456, 20, 512, 3), -201, -198, 'paint', .9, 3)]; m, w, h = face((-271.8, -49.9, 366), (-271.8, 30.1, 366), (-199.8, 30.1, 438), (-199.8, -49.9, 438)); P += light_box(m, -23.2, 20, 32.4, 41.4)+light_box(m, -23.2, 20, 46.5, 55.5)
    m, w, h = face((-199.8, -49.9, 526), (-199.8, 30.1, 526), (-187.3, 30.1, 572), (-187.3, -49.9, 572)); P += chevron(m, 16, .8); m, w, h = face((-199.8, -49.9, 438), (-199.8, 30.1, 438), (-199.8, 30.1, 526), (-199.8, -49.9, 526)); P += chevron(m, 5, .8)
    # masts
    for y0 in (-82.7, 59.3): P += [Fy([(-246, 730), (-190, 730), (-190, 744), (-252, 781), (-262, 772)], y0, y0+8, 'frame', 1, 3), beam([(-246, 768), (-340, 874), (-476 if y0 < 0 else -450, 1074 if y0 < 0 else 1036)], y0+.6, y0+7.4, 9.4)]
    P += [bevel(cyl('bar', (x, -80, z), Y, 2.6, 143, 24, 'steel'), .2, 1) for x, z in ((-207.4, 746.8), (-235, 761.4))]
    blind = lambda a, b, z0, z1, lean, n=5: (lambda m, w, h: moved([Hz(rr(-w/2, 0, w/2, h, 2), -2, 1.4, 'frame', .8, 3)]+[Hz(rr(-w/2+5, 4+k*(h-8)/3, w/2-5, 4+(k+.62)*(h-8)/3, 1), 1, 2, 'dark', .3, 2) for k in range(3)], m))(*face((*a, z0), (*b, z0), (b[0]-lean, b[1], z1), (a[0]-lean, a[1], z1)))
    P += blind((-295.9, -189.4), (-203.6, -125.4), 731, 756, 7)+blind((-174, -60.5), (-174, 42.8), 731, 756, 8)+blind((-203.6, 109.4), (-295.9, 173.4), 731, 756, 7)+blind((-358, -74.9), (-358, 61.1), 901.8, 928, 20)
    P += [sweep([(x, s*y-6, 742), (x-16, s*(y-14)-6, 734)], 1.6, 'steel', n=12) for s in (1, -1) for x, y in ((-226, 131), (-274, 164))]
    # aerials, dishes, lamps
    for y in (-139, 129): P += radar((-337.4, y, 762), (.9, .37*(1 if y > 0 else -1), .24), 25, 736)+radar((-337.4, y, 832), (.9, .37*(1 if y > 0 else -1), .24), 25)+[bevel(cyl('pole', (-343.6, y-(2.6 if y > 0 else -2.6), 755), Z, 2.6, 78, 24, 'steel'), .3, 1)]
    P += panel((-300, -5, 813.6), (.97, .01, .24), 140, 137, 736)+panel((-272, -5, 818), (.97, .01, .24), 75, 74)+moved([Hz(rr(-9, -9, 9, 9, 2), -27, -3, 'steel', .8, 3)], aim((-272, -5, 818), (.97, .01, .24)))+beacon(-249.7, -5, 826.3)+[bevel(cyl('rod', (-277, -5, 826), X, 1.4, 21, 18, 'steel'), .2, 1)]
    for y in (-103.5, 82.6): P += [bevel(cyl('aerial', (-223.4, y, 735), Z, 1.1, 152, 18, 'steel'), .3, 1), Hz(rr(-229, y-5, -218, y+5, 1.4), 735, 739, 'frame', .6, 3)]+beacon(-218.9, y, 749.3)+beacon(-218.9, y, 814.3)+beacon(-218.9, y, 889.3)
    # the drum and the strings of small dishes hanging under it
    ax = Vector((.957, 0, .29)); A = aim((-310, -10, 295.4), ax); P += moved([lathe([(.01, 0), (52, 0), (55, 1.6), (55.8, 5), (55.8, 56), (54, 60), (40, 61), (.01, 61)], (0, 0, 0), Z, 'frame', 1, 96), ring(55, 58.4, 6, 14, 'steel', .8, 96), ring(55, 58.4, 46, 54, 'steel', .8, 96)], A)+radar((-262, -10, 306.4), ax, 60)+[Hz(rr(-304, -26, -276, 6, 3), 340, 370, 'frame', 1.2, 3)]
    for y, top, end in ((-29.4, 262, -53.7), (10.6, 262, 81)): P += [bevel(cyl('cable', (-282.7, y, end), Z, 1.5, top-end, 20, 'dark'), .3, 1), bevel(cyl('end', (-282.7, y, end-2), Z, 2.6, 8, 24, 'steel'), .6, 2)]
    P += [bevel(cyl('bar', (-282.7, -31, z), Y, 1.7, 43, 20, 'steel'), .3, 1) for z in (206.6, 224.6)]+radar((-273, -26.2, 141), (.97, .01, .24), 18.4)+radar((-273, 8.8, 186), (.97, .01, .24), 18.4)
    for y, z in ((-29.7, -52.7), (-29.7, 12.3), (10.3, 78.3)): P += beacon(-278.6, y, z)
    P += [Wx(rr(y-3, z-2.6, y+3, z+2.6, 1), -285, -278, 'steel', .5, 2) for y, z in ((-28.6, 138), (10, 183), (-29.4, 12.3))]
    return join('hangar2tower', flat(P))
TOWER2 = [('column', [(-735, -215), (-340, -215), (-225, -105), (-225, 85), (-340, 195), (-735, 195)], 526, 605), ('column', [(-735, -215), (-320, -215), (-150, -105), (-150, 85), (-320, 195), (-735, 195)], 605, 736), ((-567, -58, 366), (-216, 38, 526)), ((-320, -75, 736), (-260, 65, 885)), ((-326, -68, 240), (-250, 48, 366))]
