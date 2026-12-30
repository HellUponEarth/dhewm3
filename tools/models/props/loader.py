# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The tracked load carrier parked in Site 3 and the loose cab door that belongs to it. The front points along +y, the cab sits on the -x side."""
from cpuhall import *

def shell(outer, d, inner, r, n=14):
    """plan of a mudguard or bonnet: `outer` = three points round the big outer corner, moved in by d; `inner` closes the shape"""
    (ax, ay), (bx, by), (cx, cy) = outer; sx, sy = (1 if bx > 0 else -1), (1 if by > 0 else -1); X_, Y_ = bx-sx*d, by-sy*d; R_ = max(2, r-d*.4)
    arc = [(X_-sx*R_+sx*R_*math.sin(a), Y_-sy*R_+sy*R_*math.cos(a)) for a in np.linspace(0, math.pi/2, n)]
    return [(ax, Y_)]+arc+[(X_, cy)]+list(inner)

def domed(name, outer, inner, r, z0, z1, z2, depth, mat, k=9):
    rings = [(z0, 0), (z1, 0)]+[(z1+(z2-z1)*math.sin(a), depth*(1-math.cos(a))) for a in np.linspace(0, math.pi/2, k)[1:]]
    out = []
    for z, d in rings:
        q = shell(outer, d, inner, r); area = sum(a[0]*b[1]-b[0]*a[1] for a, b in zip(q, q[1:]+q[:1])); out.append([(x, y, z) for x, y in (q if area > 0 else q[::-1])])
    return bevel(loft(name, out, mat), 1.2, 3, 50)

def stadium(y, z, h, r, n=18):
    """upright oval in (y, z): half length h between the two centres"""
    return [(y+h*s+r*math.cos(a), z+r*math.sin(a)) for s, o in ((1, -math.pi/2), (-1, math.pi/2)) for a in np.linspace(o, o+math.pi, n)]

def track(s, y):
    """one of the four track units: rubber belt with cleats, yellow cover with two rollers"""
    a, b = sorted((s*60, s*93)); belt = Wx(stadium(y, 23, 21, 22.6), a, b, 'rubber', 1, 2); cut(belt, Wx(stadium(y, 23, 21, 18.6), s*89, s*99, 'dark', 0)); P = [belt]
    L = 84+2*math.pi*22.6; m = 34
    for k in range(m):
        t = k*L/m
        if t < 42: p, n = (y-21+t, .4), (0, -1)
        elif t < 42+math.pi*22.6: g = -math.pi/2+(t-42)/22.6; p, n = (y+21+22.6*math.cos(g), 23+22.6*math.sin(g)), (math.cos(g), math.sin(g))
        elif t < 84+math.pi*22.6: p, n = (y+21-(t-42-math.pi*22.6), 45.6), (0, 1)
        else: g = math.pi/2+(t-84-math.pi*22.6)/22.6; p, n = (y-21+22.6*math.cos(g), 23+22.6*math.sin(g)), (math.cos(g), math.sin(g))
        if p[1] > 36: continue                                       # hidden under the frame
        c = (-n[1], n[0]); q = [(p[0]+c[0]*u+n[0]*v, p[1]+c[1]*u+n[1]*v) for u, v in ((-2.2, -1), (-1.5, 1.6), (1.5, 1.6), (2.2, -1))]; P.append(Wx(ccw(q), a+1, b-1, 'rubber', .3, 2))
    cover = Wx(stadium(y, 24, 21, 17.4), s*88.6, s*95.4, 'paint', 0); cut(cover, *[cyl('hub', (s*80, y+d, 24), X, 9.4, 40, 56, 'dark') for d in (21, -21)], Wx(rr(y-9, 17, y+9, 31, 2.4), s*93.4, s*99, 'dark', 0)); P.append(bevel(cover, 1, 3, 40))
    for d in (21, -21): P += moved([lathe([(.01, -8), (9.3, -8), (9.3, -3), (7.6, -2), (6.6, -4.6), (4.4, -4.6), (4, -1.4), (3.2, -.6), (.01, -.6)], (0, 0, 0), Z, 'steel', 0, 56), ring(8.4, 11.2, -1.4, .9, 'dark', .6, 56)], T(s*95.2, y+d, 24) @ R(s*90, 'Y'))
    return P+[bolt((s*93.4, y+d, z), (s, 0, 0), 1.3, 1, 'steel', 'hex') for d in (-5.4, 5.4) for z in (20.6, 27.4)]

def mudguard(sy):
    """yellow corner guard at one end of the bed, bent round the outer corner"""
    P = [domed('guard', ((-15.6, sy*178), (95.4, sy*178), (95.4, sy*88)), [(70, sy*88), (70, sy*138), (-15.6, sy*138)], 30, 50, 80, 110.6, 25, 'paint')]
    # dark end frame, lining on the inside, a rubbing strip along the foot
    P += [Fy([(68.6, 52), (96, 52), (96, 81), (94, 92), (88, 102), (79, 109), (70, 112), (68.6, 111)], sy*79.6, sy*89, 'frame', 1.6, 3)]
    P += [Wx(rr(min(sy*90, sy*136), 66, max(sy*90, sy*136), 104, 2), 67.4, 70.8, 'dark', .8, 3), Fy(rr(-12, 66, 66, 104, 2), sy*135.4, sy*138.8, 'dark', .8, 3)]
    P += [Fy(rr(18, 51, 64, 56, 1), sy*177, sy*179.4, 'frame', .8, 3), Wx(rr(min(sy*92, sy*146), 51, max(sy*92, sy*146), 56, 1), 94.6, 97, 'frame', .8, 3)]
    # round intake on the end and on the side
    for M_ in (T(50, sy*177.4, 76) @ R(-sy*90, 'X'), T(95, sy*118, 76) @ R(90, 'Y')): P += moved([ring(6.6, 11, -2, 1.8, 'rubber', .9, 64), lathe([(.01, -.4), (6.8, -.4), (6.8, .6), (4, .6), (3.6, 1.6), (.01, 1.6)], (0, 0, 0), Z, 'dark', .15, 48)], M_)
    # the guard is made of two halves: a flat strap over the joint, two lifting eyes
    P += [strip_ for strip_ in (sweep([(24, sy*(178.3-25*(1-math.cos(a))), 80+30.9*math.sin(a)) for a in np.linspace(0, math.pi/2, 14)]+[(24, sy*139, 110.9)], 1.5, 'frame', n=10),)]
    P += [Fy(rr(-6, 88, 14, 92, 1.4), sy*175.4, sy*177.6, 'dark', .5, 2)]
    return P

def deck():
    """chassis: plates on the bed, bumpers with punched steps, lockers between the tracks"""
    P = [Hz(rr(-92, -146, 92, 146, 2), 46, 62.4, 'frame', 1, 3)]
    for s in (1, -1):
        bump = Hz(ccw([(-56, s*184), (56, s*184), (96, s*167), (96, s*143), (-96, s*143), (-96, s*167)]), 17, 50.4, 'frame', 0); foot = Hz(ccw([(-52, s*176), (52, s*176), (90, s*160), (90, s*143), (-90, s*143), (-90, s*160)]), 9.8, 18, 'dark', 1, 2)
        cut(bump, *[Fy(rr(x-20, 22, x+20, 44, 3), s*178, s*190, 'dark', 0) for x in ()]); P += [bevel(bump, 2.4, 4, 30), foot]
        # punched step plates on the bevelled corners, a tow bar with a pale plate in the middle
        for sx in (1, -1):
            u = Vector((40, -s*17*1, 0)).normalized(); g = math.degrees(math.atan2(17, 40)); pl = Fy(rr(-19, -13, 19, 13, 3), 0, 2.4, 'steel', 0); cut(pl, *[cyl('hole', (x, -6, z), Y, 1.8, 14, 20, 'dark') for x in (-12, -4, 4, 12) for z in (-6.4, 0, 6.4)])
            P += moved([bevel(pl, .5, 2, 40)], T(sx*76.2, s*174.6, 34) @ R(-sx*g*s if s > 0 else sx*g*1, 'Z') @ (Matrix.Identity(4) if s > 0 else Matrix.Rotation(math.pi, 4, 'Z')) )
        P += [Fy(rr(-29, 21, 29, 33, 2), s*183, s*185.6, 'lamp', .8, 3), Fy(rr(-36, 36, 36, 47, 2), s*183, s*185.4, 'dark', .8, 3)]+[bolt((x, s*185.6, 27), (0, s, 0), 1.3, 1, 'steel', 'hex') for x in (-25, 25)]
        P += [bevel(cyl('pin', (sx*20, s*184, 41.6), (0, s, 0), 2.6, 5, 28, 'steel'), .5, 2) for sx in (1, -1)]
        P += [Wx([(150, 50), (184, 50), (184, 74), (176, 82), (150, 82)] if s > 0 else [(-184, 50), (-150, 50), (-150, 82), (-176, 82), (-184, 74)], -16, 16, 'frame', 1.8, 3), Fy(rr(-10, 55, 10, 70, 2), s*183, s*184.8, 'dark', .6, 3)]
    # bed: five broad planks along the bed and steel ribs across it
    P += [Hz(rr(-14, -136, 68, 136, 1), 61, 63, 'dark', .3)]+[Hz(rr(x, y0, x+17.6, y1, 1.4), 62, 64, 'frame', .5, 3) for x in (-14.4, 6.2, 26.8, 47.4) for y0, y1 in ((-137, -70), (-67, 0), (3, 70), (73, 137))]+[Hz(rr(70, -78, 95.6, 78, 1.6), 58, 64, 'frame', 1, 3)]
    P += [bolt((x+dx, y, 64), (0, 0, 1), 1.1, .6, 'steel', 'hex') for x in (-5.6, 56.2) for dx in (-5, 5) for y in (-132, -75, -62, 62, 75, 132)]
    for s in (1, -1):
        # lockers between the tracks, their lids proud of the dark skirt; reflectors above
        P += [Wx(rr(-48, 11, 48, 52, 3), s*86, s*91, 'dark', 1.4, 3), Wx(rr(-45, 15, -3, 48, 2.4), s*90, s*93.4, 'paint', 1, 3), Wx(rr(1, 15, 45, 30, 2.4), s*90, s*93.4, 'paint', 1, 3), Wx(rr(1, 33, 45, 48, 2.4), s*90, s*93, 'frame', 1, 3)]
        P += [Wx(rr(y-5, z-1.6, y+5, z+1.6, 1.2), s*92.4, s*94.4, 'dark', .5, 2) for y, z in ((-24, 41), (23, 25), (23, 44))]
        P += [Wx(rr(-141, 51, 141, 62.6, 1), s*91, s*95.4, 'frame', 1.2, 3)]+[Wx(rr(y-5, 54, y+5, 59.6, .8), s*95, s*96.2, m, .4, 2) for y, m in ((-16.5, 'accent'), (-5.5, 'lamp'), (5.5, 'accent'), (16.5, 'lamp'))]
        for y in (97, -97): P += track(s, y)
        P += [sweep(smooth([(s*82, y0, 50), (s*89, y0, 40), (s*89, y1, 26), (s*84, y1+3, 12)], 24), 1.6, 'rubber', n=12) for y0, y1 in ((52, 51), (-50, -52))]
    return P

def bonnet():
    P = [domed('bonnet', ((-16, -178), (-95.4, -178), (-95.4, 12)), [(-16, 12)], 27, 50, 92, 112.6, 11, 'paint')]
    P += [Wx(rr(-140, 51, 8, 60, 1.4), -96.6, -94, 'frame', 1, 3), Fy(rr(-66, 51, -20, 57, 1.4), -179.6, -177, 'frame', 1, 3), Wx(rr(-134, 65, 8, 69, 1), -17, -14.6, 'frame', .8, 3)]
    # cooling fan in the top, two hatches, exhaust
    P += moved([ring(18.6, 24, -1, 2.6, 'frame', 1.2, 96), disc((0, 0, -.6), Z, 19, .9, 'dark', 0, 72), disc((0, 0, .2), Z, 4.6, 2.2, 'dark', .8, 40)]+[ring(r, r+1.3, .9, 2, 'dark', .3, 72) for r in (8.4, 12, 15.6)]+[Hz(rr(-19, -.8, 19, .8, .3), .4, 1.6, 'dark', .3)]+turned([Hz(rr(-19, -.8, 19, .8, .3), .4, 1.6, 'dark', .3)], 90), T(-54, -138, 112.6))
    P += [Hz(rr(-80, -98, -28, -46, 4), 112, 114, 'paint', 1, 3), Hz(rr(-80, -40, -28, 2, 4), 112, 114, 'paint', 1, 3)]+[Hz(rr(-40, y, -33, y+16, 1.4), 113.4, 115, 'dark', .5, 2) for y in (-80, -27)]
    P += [bevel(cyl('exhaust', (-81, -112, 108), Z, 4, 17, 48, 'steel'), .5, 2), bevel(cyl('rain cap', (-81, -112, 124.6), Z, 5, 1.6, 48, 'dark'), .5, 2), ring_at((-81, -112, 112), 5.8, 2)]
    # sides: row of small vents and a door towards the bed, louvres towards the wall
    P += [Wx(rr(y, 98, y+10, 103, 1.2), -17, -14.8, 'dark', .5, 2) for y in (-76, -60, -44, -28)]+[Wx(rr(-134, 73, -92, 99, 3), -17, -14.8, 'paint', .9, 3), Wx(rr(-102, 83, -97, 91, 1.2), -15.6, -13.8, 'dark', .5, 2)]
    P += slab_louvres(-95.6, -1, (-60, -14), (70, 90))+[Wx(rr(-134, 66, -70, 90, 3), -96.8, -95, 'paint', .8, 3)]
    P += [Fy(rr(-60, 84, -26, 100, 3), -178.8, -176.6, 'dark', .8, 3)]+[Fy(rr(-57, z, -29, z+2, .6), -180, -178, 'frame', .5, 2) for z in (86, 90, 94)]
    return P

def ring_at(c, r, h): return moved([ring(r-1.8, r, 0, h, 'frame', .5, 48)], T(*c))[0]
def slab_louvres(x, s, ys, zs, m=5):
    y0, y1 = ys; z0, z1 = zs; P = [Wx(rr(y0, z0, y1, z1, 2), x-s*1, x+s*.6, 'dark', .4, 2)]; h = (z1-z0-4)/m
    return P+[loft('louvre', [[(x+s*.2, y, z0+2+k*h+h*.75), (x+s*2, y, z0+2+k*h), (x+s*2, y, z0+3+k*h), (x+s*.2, y, z0+2.9+k*h+h*.75)][::1 if s > 0 else -1] for y in (y0+2, y1-2)], 'frame') for k in range(m)]

def cab():
    side = [(10, 60), (168, 52), (184, 66), (184, 112), (151, 184), (18, 184), (10, 176)]
    door, back, fwd = rr(24, 66, 90, 176, 5), rr(24, 112, 90, 176, 4), [(98, 120), (148, 120), (165, 128.6), (145, 176), (98, 176)]
    near, far = Wx(side, -24, -16, 'paint', 0), Wx(side, -96, -88, 'paint', 0); cut(near, Wx(door, -30, -10, 'dark', 0), Wx(fwd, -30, -10, 'dark', 0)); cut(far, Wx(back, -100, -80, 'dark', 0), Wx(fwd, -100, -80, 'dark', 0)); P = [bevel(o, 1.3, 3, 30) for o in (near, far)]
    seal = lambda q, x: sweep([(x, y, z) for y, z in q+q[:1]], 1, 'rubber', n=10)
    P += [seal(q, x) for x, q in ((-20.4, fwd), (-91.6, fwd), (-92.4, back))]
    P += [Wx([(10, 50), (168, 50), (183, 65), (10, 65)], -95, -17, 'frame', 1.4, 3), Hz(rr(-86, 26, -26, 92, 3), 64.6, 66, 'rubber', .5, 2)]+[Hz(rr(-82, y, -30, y+2, .8), 65.6, 66.8, 'rubber', .4, 2) for y in range(32, 90, 7)]
    # rear bulkhead with its window, roof, the bar between roof light and windscreen, front panel
    P += [Fy(rr(-90, 64, -22, 109, 1), 10.6, 24, 'paint', 1.2, 3), Fy(rr(-90, 173, -22, 183, 1), 10.6, 20, 'paint', 1.2, 3), Hz(rr(-90, 18, -22, 114, 2), 177, 183.6, 'paint', 1.3, 3), Wx([(147, 180), (150.6, 183.4), (152.4, 180.4), (149, 177)], -90, -22, 'frame', .6, 2), Hz(rr(-90, 112, -22, 116, .6), 178, 184.6, 'rubber', .7, 3)]
    P += [Wx([(176, 65), (184, 66), (184.4, 110), (178, 110)], -90, -22, 'paint', 1.2, 3), sweep([(-89, 184, 110.4), (-23, 184, 110.4)], 1.1, 'rubber', n=10)]+[sweep([(x, 184.6, 111), (x, 151, 183.4)], 1.3, 'rubber', n=10) for x in (-88.6, -23.4)]
    P += [sweep([(-89, 12.6, 109.6), (-23, 12.6, 109.6)], 1.1, 'rubber', n=10), sweep([(-89, 12.6, 174), (-23, 12.6, 174)], 1.1, 'rubber', n=10)]+[sweep([(x, 12.6, 109.6), (x, 12.6, 174)], 1.1, 'rubber', n=10) for x in (-88.4, -23.6)]
    # controls: console with its display, two levers, a row of keys, pedals
    P += [Wx([(97, 66), (97, 95.4), (107.4, 118.6), (149, 118.6), (164, 126), (172, 113), (178, 110), (178, 66)], -88.6, -23.4, 'dark', 1.4, 3)]
    tilt = Matrix(((1, 0, 0, -56), (0, .4467, -.8947, 99.95), (0, .8947, .4467, 108.3), (0, 0, 0, 1)))
    P += moved([Hz(rr(-15.2, -12.2, 15.2, 12.2, .6), -2, -.35, 'screen', .1)]+[Hz(rr(-18.6, z, 18.6, z+3, 1), -3, 1.4, 'frame', .7, 3) for z in (-15.2, 12.2)]+[Hz(rr(x, -15.2, x+3.2, 15.2, 1), -3, 1.4, 'frame', .7, 3) for x in (-18.6, 15.4)], tilt)
    P += [Hz(rr(-80+k*5, 122, -76+k*5, 127, .8), 118, 120, 'steel' if k % 3 else 'accent', .5, 2) for k in range(6)]+[Hz(rr(-46, 116, -28, 140, 2), 118, 120.4, 'frame', .8, 3)]
    P += [o for x, a in ((-33, 10), (-41, -6)) for o in (moved([sweep([(0, 0, 0), (0, 0, 14)], .8, 'steel', n=14), bevel(cyl('grip', (0, 0, 12), Z, 1.7, 7, 28, 'rubber'), .6, 3), lathe([(.01, 0), (3.4, 0), (2.4, 2.6), (1, 3.4), (.01, 3.4)], (0, 0, 0), Z, 'rubber', .2, 32)], T(x, 126, 120) @ R(a, 'X')))]
    P += [moved([Wx([(0, 0), (2, 0), (7, 9), (5, 9.6)], x, x+7, 'steel', .5, 2)], T(0, 89, 66))[0] for x in (-66, -54)]
    # front: broad grille, horn, two work lamps; grab rails at the door; hatch and beacon base on the roof
    P += [Fy(rr(-76, 84, -36, 104, 3), 183.6, 186, 'frame', 1.2, 3)]+[Fy(rr(-72, z, -40, z+2.2, .8), 185, 187, 'dark', .5, 2) for z in (87.4, 92.4, 97.4)]+[Fy(rr(-72, 66, -40, 80, 3), 183, 185.4, 'dark', 1, 3)]
    for x in (-85, -27): P += moved([lathe([(.01, -2), (5, -2), (5.8, 1), (5.8, 3), (5, 3.4), (4.6, 2.2), (.01, 2.9)], (0, 0, 0), Z, 'steel', .2, 56), ring(5.4, 7.2, -1, 2.4, 'rubber', .6, 56)], T(x, 184.4, 76) @ R(-90, 'X'))
    P += [sweep(smooth([(-16.6, y, z0), (-12.6, y, z0+2), (-12.6, y, z1-2), (-16.6, y, z1)], 30), .9, 'steel', n=14) for y, z0, z1 in ((17, 100, 142), (94, 124, 160))]
    P += [Hz(rr(-74, 36, -38, 76, 4), 183, 185.4, 'dark', 1, 3), Hz(rr(-70, 40, -42, 72, 3), 184.8, 186.2, 'frame', .7, 3), Hz(rr(-60, 66, -52, 69, 1.2), 186, 187.6, 'dark', .5, 2)]
    P += [moved([ring(3.6, 5.6, 0, 2, 'dark', .6, 48), lathe([(.01, 0), (3.8, 0), (3.8, 5), (3, 6.6), (.01, 7)], (0, 0, 0), Z, 'accent', .2, 48)], T(-83, 94, 183.4))]
    # mirror on the far side, door runner over the opening
    P += [sweep(smooth([(-94.6, 167, 138), (-100, 167.4, 139), (-103, 165, 140)], 24), .8, 'steel', n=12), Fy(rr(-107, 129, -99, 149, 2), 162, 166, 'dark', 1, 3), Wx(rr(16, 176.6, 98, 180, 1), -17, -13.6, 'frame', .8, 3), Wx(rr(16, 62, 98, 65.4, 1), -17, -13.8, 'frame', .8, 3)]
    return P

def carrier(): return join('loadtranscomp', flat([deck(), bonnet(), cab(), mudguard(1), mudguard(-1)]))
CARRIER = [((-96, -184, 0), (96, 184, 64)), ((-96, -178, 64), (-16, 24, 112)), ((-96, 24, 64), (-88, 184, 112)), ((-96, 94, 64), (-16, 184, 120)), ((-96, 10, 112), (-16, 14, 184)), ((-96, 14, 112), (-88, 151, 184)), ((-24, 90, 112), (-16, 151, 184)), ((-96, 10, 176), (-16, 151, 184)), ((-96, 151, 120), (-16, 166, 150)), ((-16, 138, 64), (96, 178, 111)), ((70, 80, 64), (96, 138, 111)), ((-16, -178, 64), (96, -138, 111)), ((70, -138, 64), (96, -80, 111))]
GL = 'textures/sfx/chiglass1blue'
def carrier_glass():
    q = lambda m, *c: (m, *c[:4], c[4:]); e = lambda x: [(x, 94.1, 115.1), (x, 176.3, 115.1), (x, 148.3, 177.1), (x, 94.1, 177.1)]
    return [q('textures/common/entitygui', (-71.2, 94.5, 97.4), (-40.8, 94.5, 97.4), (-40.8, 105.4, 119.2), (-71.2, 105.4, 119.2), (0, 0), (1, 0), (1, 1), (0, 1)),
        q(GL, (-92.5, 94.9, 109.1), (-92.5, 20.7, 109.1), (-92.5, 20.7, 177.1), (-92.5, 94.9, 177.1), (0, 0), (1, 0), (1, 1), (0, 1)), q(GL, *e(-91.5)[::-1], (1, .91), (.34, .91), (0, 0), (1, 0)), q(GL, *e(-20.5), (1, 0), (0, 0), (.34, .91), (1, .91)),
        q(GL, (-89.2, 110, 182.6), (-22.8, 110, 182.6), (-22.8, 149.6, 182.6), (-89.2, 149.6, 182.6), (0, 0), (1, 0), (1, 1), (0, 1)), q(GL, (-92.9, 13.5, 109.1), (-18.7, 13.5, 109.1), (-18.7, 13.5, 177.1), (-92.9, 13.5, 177.1), (0, 0), (1, 0), (1, 1), (0, 1)),
        q(GL, (-22.8, 183.8, 110.6), (-89.2, 183.8, 110.6), (-89.2, 149.6, 182.6), (-22.8, 149.6, 182.6), (1, 0), (0, 0), (0, 1), (1, 1))]

def cab_door():
    hole = [(-58, 60), (-41, 48), (-13, 48), (-13, 108), (-58, 108)]; pane = Wx(rr(-68.6, .4, -.4, 116.6, 2), .4, 3.6, 'paint', 0); cut(pane, Wx(hole, -9, 9, 'dark', 0), *[Wx(rr(-46, 5, -20, 33, 3), x, x+4, 'dark', 0) for x in (-2.4, 2.4)]); P = [bevel(pane, .5, 3, 30)]
    P += [Wx(q, 0, 4, 'frame', .7, 3) for q in (rr(-69, 0, -60.4, 117, 1), rr(-8.6, 0, 0, 117, 1))]
    lip = [(y+(-1.6 if y < -35 else 1.6), z+(1.6 if z > 90 else -1.6)) for y, z in hole]
    for x in (.3, 3.7): P += [sweep([(x, y, z) for y, z in lip+lip[:1]], 1.1, 'rubber', n=12)]
    for x0, x1, s in ((1.8, 2.2, 1), (1.8, 2.2, -1)):
        a = lambda u, v: sorted((2+s*u, 2+s*v)); P += [Wx(rr(-45, 6, -21, 32, 2.4), *a(0, .5), 'dark', .1)]+[Wx(rr(-41, z, -25, z+1.8, .7), *a(.3, 1.2), 'frame', .4, 2) for z in (22, 26)]
        P += [Wx(rr(-57, 37, -47, 46, 1.6), *a(1.4, 2.1), 'dark', .3, 2), Wx(rr(-53.6, 38.4, -50.6, 44.6, 1), *a(1.8, 2.9), 'steel', .5, 3)]
        P += [bolt((2+s*2, y, z), (s, 0, 0), .8, .5, 'steel', 'hex') for y in (-64.6, -4.4) for z in (8, 11.4, 105.6, 109)]
    return join('loadtransdoor', flat(P))
CABDOOR = [((0, -69, 0), (4, 0, 48)), ((0, -69, 48), (4, -58, 117)), ((0, -13, 48), (4, 0, 117)), ((0, -58, 108), (4, -13, 117))]
CABDOOR_GLASS = [(GL, (1.7, -63.5, 44.1), (1.7, -6.2, 44.1), (1.7, -6.2, 112.1), (1.7, -63.5, 112.1), (1, 0), (0, 0), (0, 1), (1, 1))]
