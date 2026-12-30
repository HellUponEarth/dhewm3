# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Delta's reactor: its two turning rings. Also the teleporter ring of Hell, the exit pod of the teleporter and the round cover from the CPU complex.
Rings are drawn round the z axis as sections of (radius, height) and turned into place at the end."""
from cpuhall import *

def sector(q, a0, a1, mat, e=.5, segs=2, n=None):
    """the section q of (r, h), swept from angle a0 to a1 (degrees); a full turn closes on itself"""
    full = abs(a1-a0) > 359.9; n = n or max(2, int(abs(a1-a0)/(2.5 if full else 2))); bm = bmesh.new(); A = [math.radians(a0+(a1-a0)*i/n) for i in range(n+(not full))]
    R_ = [[bm.verts.new((r*math.cos(a), r*math.sin(a), h)) for r, h in q] for a in A]; m = len(q)
    for i in range(n):
        s, t = R_[i], R_[(i+1) % len(R_)]
        for j in range(m): bm.faces.new((s[j], s[(j+1) % m], t[(j+1) % m], t[j]))
    if not full: bm.faces.new(R_[0]); bm.faces.new(R_[-1][::-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:]); o = loft('sector', [[(0, 0, z), (1, 0, z), (0, 1, z)] for z in (0, 1)], mat); k = o.data.polygons[0].material_index
    for f in bm.faces: f.material_index = k
    bm.to_mesh(o.data); bm.free()
    return bevel(o, e, segs, 30) if e else o
def hoop(q, mat, e=.5, segs=2, n=144): return sector(q, 0, 360, mat, e, segs, n)
def plate(p, q, t, c):
    """section of a plate that lies on the line p-q, t thick, on the side away from the point c"""
    d = Vector((q[0]-p[0], q[1]-p[1])).normalized(); n = Vector((d.y, -d.x)); n = n if n.dot(Vector(p)-Vector(c)) > 0 else -n; return [p, q, (q[0]+n.x*t, q[1]+n.y*t), (p[0]+n.x*t, p[1]+n.y*t)]
def on(p, q, u, c):
    """matrix of a spot on the plate p-q at u = 0..1, looking outwards, at angle 0"""
    d = Vector((q[0]-p[0], 0, q[1]-p[1])).normalized(); n = Vector((d.z, 0, -d.x)); n = n if n.dot(Vector((p[0]-c[0], 0, p[1]-c[1]))) > 0 else -n; s = d.cross(n); o = Vector((p[0]+(q[0]-p[0])*u, 0, p[1]+(q[1]-p[1])*u))
    return Matrix(((s.x, d.x, n.x, o.x), (s.y, d.y, n.y, o.y), (s.z, d.z, n.z, o.z), (0, 0, 0, 1)))
def upright(parts): return moved(flat(parts), R(90, 'X'))            # heights now run towards -y

# --- inner ring: 668 across, broad cone plates outside, a ribbed track inside ---------------------------------------------------------------------
def inner_ring():
    A, B, C, D = (276, 21), (333.4, 45), (333.4, 13), (260, -45); c = (302, 8); k = lambda p, f=.95: (c[0]+(p[0]-c[0])*f, c[1]+(p[1]-c[1])*f)
    P = [hoop([k(A), k(B), k(C), k(D)], 'dark', 1)]; a, b, d, e = [k(p) for p in (A, B, C, D)]
    for i in range(8):                                                # front: long plates, every fourth one a hatch with bolts
        t = i*45+(1.1 if i % 3 == 0 else 0); w = 44.2-(1.1 if i % 3 == 0 else 0); P.append(sector(plate(a, b, 2.6, c), t, t+w, 'paint', .9, 3))
        M_ = Matrix.Rotation(math.radians(t+w/2), 4, 'Z') @ on(a, b, .5, c)
        if i % 3 == 1: P += moved([Hz(rr(-30, -19, 30, 19, 5), -1, 4, 'frame', 1, 3), Hz(rr(-14, -5, 14, 5, 4), 3.6, 4.6, 'dark', .5, 2)]+[bolt((x, y, 4), Z, 2, 1.2, 'steel', 'hex') for x in (-24, 24) for y in (-13, 13)], M_)
        else: P += moved([bolt((x, y, 2.6), Z, 1.8, 1.1, 'steel', 'hex') for x in (-3, 3) for y in (-20, 20)], Matrix.Rotation(math.radians(t+2.6), 4, 'Z') @ on(a, b, .5, c))
    P += [hoop([(d[0]-1, 17), (d[0]-1, 41), (333.6, 40), (333.6, 18)], 'steel', .8, 2)]
    for i in range(6): P.append(sector(plate(d, e, 2.4, c), i*60+.5, i*60+59.5, 'frame', .9, 3)); P += moved([Hz(rr(-17, -26, 17, 12, 4), 0, 3.8, 'paint', 1, 3), Hz(rr(-11, 18, 11, 23, 2), 0, 3.4, 'dark', .5, 2)] if i % 3 else [Hz(rr(-26+j*11, -26, -20+j*11, 24, 2.6), 0, 3.6, 'dark', .8, 2) for j in range(5)], Matrix.Rotation(math.radians(i*60+30), 4, 'Z') @ on(d, e, .5, c))
    for i in range(30): P.append(sector(plate(e, a, 2.2 if i % 5 else 3.6, c), i*12+2, i*12+(12 if i % 5 else 6), 'steel' if i % 5 else 'frame', .7, 2))
    return join('newreactor_innerring', upright(P))
INNER = [((x0, -45, z0), (x1, 45, z1)) for x0, z0, x1, z1 in ((-333, -140, -240, 140), (240, -140, 333, 140), (-140, 240, 140, 333), (-140, -333, 140, -240), (-290, 140, -140, 290), (140, 140, 290, 290), (-290, -290, -140, -140), (140, -290, 290, -140))]

# --- outer ring: 1010 across, eight teeth with lamps point at the core ------------------------------------------------------------------------------
def outer_ring():
    P = [hoop([(398, -116), (498, -116), (498, 70), (398, 70)], 'dark', 1.4, 2)]; c = (448, -22)
    for i in range(12):                                               # rim and bore: two courses of plates, joints staggered
        a = i*30; z = -34 if i % 2 else -6; P += [sector([(498, -118), (503.6, -118), (503.6, z-1), (498, z-1)], a+.3, a+29.7, 'paint', 1, 3), sector([(498, z+1), (503.6, z+1), (503.6, 72), (498, 72)], a+.3, a+29.7, 'paint', 1, 3)]
        P += [sector([(392.6, -118), (398, -118), (398, 6), (392.6, 6)], a+.3, a+29.7, 'paint', 1, 3), sector([(392.6, 24), (398, 24), (398, 72), (392.6, 72)], a+.3, a+29.7, 'frame', 1, 3)]
        if i % 6 == 2: M_ = Matrix.Rotation(math.radians(a+15), 4, 'Z'); P += moved([Wx(rr(-34, -100, 34, -50, 6), 501, 505, 'frame', 1, 3), Wx(rr(-14, -82, 14, -68, 4), 504.4, 506, 'dark', .6, 2)]+[bolt((505, y, z), X, 2.6, 1.4, 'steel', 'hex') for y in (-27, 27) for z in (-93, -57)], M_)
        elif i % 6 == 4: P += moved([Wx(rr(-44+j*19, 14, -32+j*19, 60, 5), 500, 504.6, 'dark', .8, 2) for j in range(5)], Matrix.Rotation(math.radians(a+15), 4, 'Z'))
    P += [hoop([(394.6, 9), (398, 9), (398, 21), (394.6, 21)], 'steel', .6, 2)]+[sector([(393.6, 10.5), (396, 10.5), (396, 19.5), (393.6, 19.5)], i*30+13, i*30+17, 'frame', .5, 2) for i in range(12)]
    for i in range(8):
        t = 22.5+45*i; r0, r1 = ((360.6, 370.6) if i in (0, 3, 4, 7) else (370, 382)); M_ = Matrix.Rotation(math.radians(t), 4, 'Z')
        base = [(r*math.cos(g), r*math.sin(g)) for r, G in ((393.6, np.linspace(-.1309, .1309, 7)), (447.6, np.linspace(.1309, -.1309, 7))) for g in G]; tip = [(r*math.cos(g), r*math.sin(g)) for r, G in ((r0, np.linspace(-.079, .079, 7)), (r1, np.linspace(.079, -.079, 7))) for g in G]
        at = lambda u, d=0: [((1-u)*x+u*X_+0*d, (1-u)*y+u*Y_, 74+45*u) for (x, y), (X_, Y_) in zip(base, tip)]; P += moved([bevel(loft('tooth', [[(x, y, 68) for x, y in base][::-1], at(0)[::-1], at(.62)[::-1]][::1], 'paint'), 1.6, 3, 30), bevel(loft('neck', [at(.6)[::-1], at(.7)[::-1]], 'dark'), .5, 2, 30), bevel(loft('tip', [at(.69)[::-1], at(1)[::-1]], 'frame'), 1.2, 3, 30)], M_)
        rm = (r0+r1)/2; P += moved([Hz(rr(rm-3, -23, rm+3, 23, 2.6), 117.6, 119.8, 'lamp', .8, 3)], M_)
        # front face between the teeth: sunk vents, a cover plate, bolts at its corners
        P += [sector([(400, 68), (496, 68), (496, 74.6), (400, 74.6)], t+8.6, t+36.4, 'paint', 1.2, 3), sector([(452, 68), (496, 68), (496, 74), (452, 74)], t-8, t+8, 'frame', 1.2, 3)]
        V_ = Matrix.Rotation(math.radians(t+22.5), 4, 'Z'); P += moved([Hz(rr(424, -66, 474, 66, 7), 74, 76.4, 'frame', 1, 3)]+[Hz(rr(434, y-4, 464, y+4, 3.6), 76, 77, 'dark', .5, 2) for y in range(-48, 49, 16)]+[bolt((x, y, 76.4), Z, 2.6, 1.4, 'steel', 'hex') for x in (429.6, 468.4) for y in (-59, 59)], V_) if i % 2 else moved([Hz(rr(420, -74, 478, -8, 6), 74, 76, 'frame', 1, 3), Hz(rr(420, 6, 478, 74, 6), 74, 76, 'frame', 1, 3), Hz(rr(440, 30, 458, 50, 4), 75.6, 77.4, 'dark', .7, 3)]+[bolt((x, y, 76), Z, 2.6, 1.4, 'steel', 'hex') for x in (427, 471) for y in (-67, -15, 13, 67)], V_)
    P += [sector([(404, -119.4), (492, -119.4), (492, -112), (404, -112)], i*30+.4, i*30+29.6, 'frame', 1.2, 3) for i in range(12)]
    return join('newreactor_outerring', upright(P))
OUTER = [((x0, -75, z0), (x1, 120, z1)) for x0, z0, x1, z1 in ((-503, -200, -360, 200), (360, -200, 503, 200), (-200, 360, 200, 503), (-200, -503, 200, -360), (-430, 200, -200, 430), (200, 200, 430, 430), (-430, -430, -200, -200), (200, -430, 430, -200))]

# --- ring of the small teleporter in Hell: 122 across, turns about x ---------------------------------------------------------------------------------
def tele_ring():
    c = (45, 0); P = [hoop([(30, -19), (52, -19), (59, -10.6), (59, 10.6), (52, 19.6), (36, 11)], 'dark', .4, 2, 128)]
    sh, sh2 = ((52.2, -19.4), (58.8, -10.2)), ((52.2, 19.4), (58.8, 10.2))
    for i in range(4):                                                # pale shoulders in eight parts, dark band between them
        a = i*90
        for p, q in (sh, sh2): P.append(sector(plate(p, q, 2.1, c), a+.8, a+89.2, 'paint', .6, 3)); P += moved([Hz(rr(-9, -2.6, 9, 2.6, 1.6), .8, 2.5, 'dark', .3, 2)] if i % 2 else [Hz(rr(x-1, -2.8, x+1, 2.8, .8), .9, 2.5, 'lamp' if i == 0 else 'dark', .3, 2) for x in (-5, 5)], Matrix.Rotation(math.radians(a+45), 4, 'Z') @ on(p, q, .5, c))
        P.append(sector([(58.6, -9.6), (60.9, -9.6), (60.9, 9.6), (58.6, 9.6)], a+8.2, a+81.8, 'accent', .5, 3)); P.append(sector([(58, -9.8), (61, -9.8), (61, 9.8), (58, 9.8)], a-6.6, a+6.6, 'frame', .7, 3))
        P += moved([Wx(rr(-3, -6, 3, 6, 1.4), 60.6, 61.2, 'dark', .3, 2)]+[bolt((60.9, y, z), X, .8, .4, 'steel', 'hex') for y in (-5, 5) for z in (-7, 7)], Matrix.Rotation(math.radians(a), 4, 'Z'))
    # side at +x: stepped cone down to the hub; side at -x: flat cover with the same hub
    for s, r_, f in ((1, 37, 13), (-1, 40, -18.4)):
        g = (lambda r: f+(r-37)*.56) if s > 0 else (lambda r: -21.8); P += [hoop([(44.6, g(44.6)-s*3), (52.6, g(52.6)-s*3), (52.6, g(52.6)-s*.2), (44.6, g(44.6)-s*.2)], 'paint', .7, 3, 128), hoop([(r_, f-s*3), (44, f-s*3), (44, g(43)-s*1.4), (r_, f+s*.6)], 'frame', .6, 3, 128)]
        for k in range(4): P += moved([Hz(rr(39.4, -4.4, 52.4, 4.4, 1.6), *sorted((g(48)-s*5, g(48)+s*(2 if s > 0 else .4))), 'frame', .6, 3), Hz(rr(43, -1.6, 50, 1.6, 1), *sorted((g(48)-s, g(48)+s*(2.5 if s > 0 else .8))), 'dark', .3, 2)], Matrix.Rotation(math.radians(k*90+(0 if s > 0 else 45)), 4, 'Z'))
        z = lambda a, b: sorted((f+s*a, f+s*b)); P += [disc((0, 0, z(-5, -4)[0]), Z, 38, 1, 'dark', 0, 96), hoop([(27.6, z(-4.6, -.6)[0]), (34.6, z(-4.6, -.6)[0]), (34.6, z(-4.6, -.6)[1]), (27.6, z(-4.6, -.6)[1])], 'frame', .8, 3, 96)]
        P += [Hz(rr(-29, y-2.2, 29, y+2.2, .4), *z(-4.4, -1.4), 'frame', .6, 3) for y in (0,)]+[Hz(rr(x-2.1, -28, x+2.1, 28, .4), *z(-4.4, -1.8), 'frame', .6, 3) for x in (-8.4, 8.4)]+[Hz(rr(-5.4, 8, 5.4, 25, 1), *z(-4.4, -3), 'paint', .5, 3), Hz(rr(-5.4, -25, 5.4, -8, 1), *z(-4.4, -3), 'paint', .5, 3)]
        P += [o for x in (-29.4, 29.4) for o in (Hz(ring_(x, 0, 6.6), *z(-3, .4), 'steel', .7, 3), Hz(ring_(x, 0, 4.4), *z(0, .8), 'steel', .3, 2))]+[bolt((31.2*math.cos(a), 31.2*math.sin(a), z(-.8, -.6)[0 if s < 0 else 1]), (0, 0, s), 1.3, .8, 'steel', 'hex') for a in (.6, .9, 2.24, 2.54, 3.74, 4.04, 5.38, 5.68)]
        P += [Hz(ring_(0, 0, 7), *z(-4, -.8), 'dark', .7, 3), Hz(ring_(0, 0, 4), *z(-1.4, -.2), 'steel', .5, 3)]
    return join('telering2', moved(flat(P), R(90, 'Y')))
def ring_(x, y, r, n=48): return [(x+r*math.cos(2*math.pi*i/n), y+r*math.sin(2*math.pi*i/n)) for i in range(n)]
TELE = [((-22, -43, -43), (22, 43, 43)), ((-14, -61, -26), (14, 61, 26)), ((-14, -26, -61), (14, 26, 61))]

# --- round cover from the CPU complex, looks along -y ------------------------------------------------------------------------------------------------
def cpu_disc():
    P = [lathe([(.01, -4.4), (20.4, -4.4), (21, -3.8), (21, -2.4), (17.4, 3.2), (.01, 3.6)], (0, 0, 0), Z, 'dark', 0, 96)]; p, q, c = (20.6, -3.2), (16.6, 3), (10, -3)
    for i in range(5): P.append(sector(plate(p, q, .9, c), i*72+1, i*72+71, 'paint', .35, 3)); M_ = Matrix.Rotation(math.radians(i*72+36), 4, 'Z') @ on(p, q, .5, c); P += moved([Hz(rr(-4, -1.4, 4, 1.4, .9), .1, 1.3, 'dark', .25, 2)] if i % 2 else [bolt((x, 0, .9), Z, .55, .35, 'steel', 'hex') for x in (-.9, .9)], M_)
    P += [hoop([(13.6, 2.4), (16.8, 2.4), (16.8, 4.3), (13.6, 5.4)], 'paint', .4, 3, 96), hoop([(12.2, 2), (13, 2), (13, 4.4), (12.2, 4.4)], 'rubber', .2, 2, 96), lathe([(.01, 3), (11.9, 3), (11.9, 4.9), (11.4, 5.4), (7.6, 5.7), (7.2, 5.2), (.01, 5.2)], (0, 0, 0), Z, 'frame', .2, 96)]
    P += [Hz([(6.2*math.cos(a), 6.2*math.sin(a)) for a in [math.pi/3*k for k in range(6)]], 5, 6, 'paint', .35, 3), Hz(ring_(0, 0, 2.2), 5.8, 6.6, 'dark', .3, 3)]+[bolt((4.1*math.cos(a), 4.1*math.sin(a), 6), Z, .75, .5, 'steel', 'hex') for a in [math.pi/3*k+.52 for k in range(6)]]
    P += [bolt((9.6*math.cos(a), 9.6*math.sin(a), 5.5), Z, .5, .35, 'steel', 'hex') for a in (.3, .55, 2.4, 2.65, 4.5, 4.75)]+moved([Hz(rr(-1.7, 13, 1.7, 17.4, .5), 3.6, 5.6, 'frame', .35, 3), Hz(rr(-.8, 14, .8, 16.4, .4), 5.4, 5.9, 'dark', .15, 2)], Matrix.Identity(4))
    return join('cpudisc', upright(P))
DISC = [((-20, -6, -9), (20, 4.6, 9)), ((-13, -6, -19), (13, 4.6, 19))]

# --- exit pod of the teleporter: an armoured hood round a padded niche, open towards +y ---------------------------------------------------------------
def pod(hw, z0, zb, zt, z1, y, n=16):
    """arched outline: half width hw, straight from zb to zt"""
    return [(hw*math.cos(a), y, zt+(z1-zt)*math.sin(a)) for a in np.linspace(0, math.pi, n)]+[(-hw*math.cos(a), y, zb-(zb-z0)*math.sin(a)) for a in np.linspace(0, math.pi, n)]
def exit_pod():
    X_ = lambda q, a, b, m, e=.6: [Wx(q, s*a, s*b, m, e, 3) for s in (1, -1)]
    under = lambda: Wx([(58.6, -70), (58.6, 38.6), (105, 76.6), (108, 84), (140, 84), (140, -70)], -70, 70, 'dark', 0); well = lambda g=0: loft('well', [pod(34.6-g, -21+g, 6, 104, 128.6-g, y)[::-1] for y in (20, 140)], 'dark')
    flange = loft('flange', [pod(*r)[::-1] for r in ((44.6, -17, 18, 144, 172, 0), (46.4, -18.6, 18, 146, 173.9, 1.8), (46.4, -18.6, 18, 146, 173.9, 5), (41, -20, 12, 140, 163, 14.6))], 'frame'); cut(flange, loft('hole', [pod(38.6, -12, 16, 134, 160, y)[::-1] for y in (-9, 60)], 'dark'))
    body = loft('body', [pod(*r)[::-1] for r in ((40.4, -21, 6, 138, 162, 8), (40.2, -26, 0, 136, 160, 16), (40, -28.7, -5, 134, 159, 24), (39.4, -28.7, -5, 131, 154.4, 50.4))], 'paint'); hood = loft('hood', [pod(*r)[::-1] for r in ((38.6, -28, -4, 131, 154, 49), (38.6, -28, -4, 131, 154, 52), (41, -28.9, -5, 138, 161, 53.6), (41, -28.9, -5, 138, 161, 71), (40.4, -28.7, -5, 131, 154, 107.4))], 'paint')
    for o in (body, hood): cut(o, well(), under())
    P = [bevel(flange, .9, 3, 25), bevel(body, .7, 3, 25), bevel(hood, .9, 3, 25)]
    # red lining: a padded wall in four fields on the flange side, ribs along the niche
    P += [bevel(loft('pad', [pod(*r)[::-1] for r in ((18, -8, 4, 102, 116, 1.4), (22, -12, 1, 106, 120, 4), (23, -13, 0, 108, 121, 8), (23, -13, 0, 108, 121, 14), (38, -13, 14, 132, 158, 16), (38, -13, 14, 132, 158, 21))], 'accent'), .8, 3, 20)]
    P += [Fy(rr(-15, z0, 15, z1, 6), -.4, 3, 'accent', 1.6, 4) for z0, z1 in ((4, 34), (38, 72), (76, 106))]
    for y in (28, 44, 58): lin = loft('rib', [pod(34.9, -21.4, 6, 104, 129, v)[::-1] for v in (y-4, y+4)], 'accent'); cut(lin, loft('in', [pod(33, -19.6, 6, 104, 127, v)[::-1] for v in (y-9, y+9)], 'accent')); cut(lin, under()); P.append(bevel(lin, .5, 2, 30))
    for y in (76, 94): lin = loft('rib', [pod(34.9, 10, 40, 104, 129, v)[::-1] for v in (y-4, y+4)], 'accent'); cut(lin, loft('in', [pod(33, 11, 40, 104, 127, v)[::-1] for v in (y-9, y+9)], 'accent')); cut(lin, under()); P.append(bevel(lin, .5, 2, 30))
    # two armour straps over the top, one of them punched
    for y0, y1, hw, zt, z1, m, holes in ((28, 44, 40.6, 133, 157.6, 'steel', 1), (59, 68, 41.8, 138, 162, 'frame', 0)):
        o = loft('strap', [pod(hw+.7, 60, 80, zt, z1+1, y)[::-1] for y in (y0, y1)], m); cut(o, loft('in', [pod(hw-1, 40, 60, zt, z1-1.4, y)[::-1] for y in (y0-5, y1+5)], m), Hz(rr(-60, y0-5, 60, y1+5, 1), 30, 102, 'dark', 0))
        if holes: cut(o, *[cyl('hole', (0, y, zt), (math.cos(a), 0, math.sin(a)), 1.7, 70, 18, 'dark') for y in (32.6, 39.4) for a in np.linspace(.12, math.pi-.12, 10)], *[cyl('hole', (-60, y, z), X, 1.7, 120, 18, 'dark') for y in (32.6, 39.4) for z in (110, 121)])
        P.append(bevel(o, .5, 2, 40)); P += X_(rr(y0+1, 95, y1-1, 103, 2), hw-1, hw+2.4, 'frame')
    # sides: hose housing that bends down to the foot, lock with a handle, guide rail along the slanted edge
    P += X_([(10, 54), (26, 54), (40, 63.6), (40, 97), (24, 97), (24, 71), (10, 67)], 38, 42.6, 'frame', 1)
    for s in (1, -1):
        for d in (0, 5.4): P += [sweep(smooth([(s*42.4, 29.4+d, 95), (s*43, 29.4+d, 72+d*.6), (s*43, 24+d, 62-d*.4), (s*43, 12, 61-d*.9), (s*41.4, 8, 60-d*.9)], 40), 2, 'rubber', n=16)]+[bevel(cyl('clip', (s*42.6, 29.4+d, z), Z, 2.8, 3, 28, 'steel'), .4, 2) for z in (78, 90)]
        P += [sweep(smooth([(s*40.6, 14, 52), (s*41, 14, 30), (s*41, 14, 6), (s*39.6, 9, -4)], 40), 1.5, 'rubber', n=14)]
        P += moved([ring(5.4, 8, -.6, 1.6, 'frame', .6, 56), disc((0, 0, -.4), Z, 5.6, .8, 'dark', .1, 40), Hz(rr(-1.5, -7, 1.5, 7, 1.2), .6, 2.6, 'steel', .5, 3)], T(s*39.8, 40, 16) @ R(s*90, 'Y'))
        P += [sweep([(s*40.4, 55.4, -2), (s*40.4, 55.4, 40), (s*40.8, 101.6, 78.6), (s*40.6, 104, 86), (s*40, 104, 124)], 1.1, 'steel', n=12)]
        P += [Wx(rr(y-2.6, z-2, y+2.6, z+2, .7), s*39, s*41.8, m, .4, 2) for y, z, m in ((30, 34, 'dark'), (46, 1, 'dark'), (80, 100, 'dark'), (12, 74, 'lamp'), (12, 80, 'lamp'))]+[bolt((s*(40.4 if z > 20 else 39.3), y, z), (s, 0, 0), 1, .7, 'steel', 'hex') for y, z in ((61, 60), (61, 66), (98, 90), (98, 96), (50, 2), (50, 8))]
    P += [Fy(rr(-6, 135, 6, 145, 1.6), 106.6, 109, 'frame', .7, 3), Fy(ring_(0, 140, 3.4, 40), 108.4, 109.8, 'dark', .4, 3)]+[bolt((s*32, 107.4, z), Y, 1.1, .7, 'steel', 'hex') for s in (1, -1) for z in (134, 139)]
    return join('teleporter_exit', flat(P))
POD = [((-46.5, 0, -18), (46.5, 21, 174)), ((-40, 21, -28.7), (40, 58, -20)), ((-40, 21, -20), (-34, 58, 130)), ((34, 21, -20), (40, 58, 130)), ((-40, 58, 84), (-34, 107, 130)), ((34, 58, 84), (40, 107, 130)), ((-40, 21, 128), (40, 107, 160))]

# --- the machine in the middle of the rings: a drum in the floor, six thick pipes and a head that leans over them -----------------------------------------
def block(pts, mat, e=1.4, segs=3):
    """convex body round a cloud of points"""
    bm = bmesh.new(); [bm.verts.new(p) for p in pts]; g = bmesh.ops.convex_hull(bm, input=bm.verts[:]); bmesh.ops.delete(bm, geom=list({v for v in g['geom_interior']+g['geom_unused'] if isinstance(v, bmesh.types.BMVert)}), context='VERTS')
    bmesh.ops.dissolve_limit(bm, angle_limit=math.radians(9), verts=bm.verts[:], edges=bm.edges[:]); bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:]); o = loft('block', [[(0, 0, z), (1, 0, z), (0, 1, z)] for z in (0, 1)], mat); k = o.data.polygons[0].material_index
    for f in bm.faces: f.material_index = k
    bm.to_mesh(o.data); bm.free(); return bevel(o, e, segs, 20)
def look(at, d, up=(0, 0, 1)):
    """matrix that puts +z along d and +y close to up"""
    z = Vector(d).normalized(); x = Vector(up).cross(z); x = x.normalized() if x.length > .05 else Vector((1, 0, 0)); y = z.cross(x); return Matrix(((x.x, y.x, z.x, at[0]), (x.y, y.y, z.y, at[1]), (x.z, y.z, z.z, at[2]), (0, 0, 0, 1)))
def eye(at, d, r):
    """amber lamp dome in a heavy ring"""
    return moved([lathe([(.01, -.3*r), (1.1*r, -.3*r), (1.1*r, 0), (.9*r, .1*r), (.84*r, 0), (.01, 0)], (0, 0, 0), Z, 'frame', .5, 72), lathe([(.8*r*math.cos(a), .1*r+.5*r*math.sin(a)) for a in np.linspace(0, math.pi/2-.01, 10)]+[(.01, .1*r)], (0, 0, 0), Z, 'lamp', 0, 64)]+[bolt((.99*r*math.cos(a), .99*r*math.sin(a), .04*r), Z, .06*r, .05*r, 'steel', 'hex') for a in np.linspace(0, 2*math.pi, 9)[:-1]], look(at, d))
def stub(a, b, r, m='frame'):
    a, b = Vector(a), Vector(b); L = (b-a).length; return moved([lathe([(.01, 0), (r*.86, 0), (r*.86, L-r*.5), (r, L-r*.5), (r, L-r*.1), (r*.9, L), (r*.55, L), (r*.5, L-r*.3), (.01, L-r*.3)], (0, 0, 0), Z, m, .3, 48)], look(a, b-a))
PIPES = [([(11, -2, -728), (-60, -17, -600), (-101, -28, -508), (-157, -4, -358), (-183, 34, -247), (-162, 96, -172), (-115, 168, -120), (-90, 215, -90)], 58, (.27, .62)),
    ([(-220, 80, -712), (-233, 114, -494), (-226, 145, -386), (-207, 174, -311), (-166, 198, -263), (-115, 217, -236), (-60, 230, -215)], 68, (.2, .7)),
    ([(36, -46, -712), (18, -78, -461), (-2, -87, -319), (-33, -76, -221), (-76, -40, -148), (-110, 17, -97), (-114, 84, -54), (-100, 140, -10)], 59, (.42, .72)),
    ([(156, -23, -712), (169, -32, -468), (158, -30, -378), (140, -23, -315), (110, -10, -269), (76, 6, -239), (30, 30, -215)], 38, (.16, .62)),
    ([(228, 142, -712), (242, 155, -470), (234, 156, -350), (209, 162, -252), (158, 177, -165), (90, 197, -83), (40, 215, -30)], 68, (.33, .74)),
    ([(-50, 225, -700), (2, 82, -398), (17, 37, -269), (22, 20, -190), (16, 18, -110), (6, 30, -30), (0, 55, 40), (0, 84, 96)], 59, (.3, .66))]
def tilt_head():
    d, u = Vector((0, .937, .35)).normalized(), Vector((0, -.35, .937)).normalized(); return Matrix(((1, 0, 0, 0), (0, d.y, u.y, 56), (0, d.z, u.z, 127), (0, 0, 0, 1)))
def reactor_head():
    """drawn straight: x across, y backwards, z up; the front of the face is at y = -48"""
    plan = lambda g=0: [(-51+g, 88), (-51+g, -18), (-45+g*.9, -34), (-28+g*.6, -48+g), (28-g*.6, -48+g), (45-g*.9, -34), (51-g, -18), (51-g, 88)]
    P = [bevel(loft('face', [[(x, y, z) for x, y in q] for z, q in ((2, plan(5)), (8, plan()), (94, plan()), (104, plan(4)), (120, [(x*.62, max(y, -36)+(4 if y < 0 else 0)) for x, y in plan(6)]))], 'paint'), 2.4, 4, 24)]
    P += eye((0, -47, 52), (0, -1, -.05), 25)
    # brow and jaw plates, side seams, four guard pins with their sockets
    P += [Fy(rr(-26, 86, 26, 98, 5), -51.4, -44, 'frame', 1.4, 3), Fy(rr(-26, 6, 26, 22, 5), -51.4, -44, 'frame', 1.4, 3)]+[Fy(rr(x-3, 10, x+3, 18, 2), -53, -50, 'dark', .6, 2) for x in (-12, 0, 12)]
    P += [q for s in (1, -1) for z in (100, 6) for q in (bevel(cyl('pin', (s*24, -44, z), (0, -1, 0), 2.4, 52, 20, 'steel'), .8, 2), bevel(cyl('socket', (s*24, -40, z), (0, -1, 0), 5.4, 14, 32, 'frame'), 1, 2))]
    P += [bevel(loft('jaw', [[(-34, -40, 4), (34, -40, 4), (41, 96, 4), (-41, 96, 4)][::-1], [(-24, -12, -46), (24, -12, -46), (38, 98, -46), (-38, 98, -46)][::-1]][::-1], 'frame'), 2.4, 3, 25)]+[Fy([(-24+k*0, -36+k*10), (24, -36+k*10), (24, -31+k*10), (-24, -31+k*10)], -36+0*k+(-18+k*0)*(k/3), 0, 'dark', .8, 2) for k in range(4)]
    # cowl: an arch over the head with thick edges
    out = [(-68, -40), (-68, 116), (-44, 148), (44, 148), (68, 116), (68, -40)]; inn = [(54, -44), (54, 108), (38, 131), (-38, 131), (-54, 108), (-54, -44)]
    P += [Fy(ccw(out+inn), 38, 160, 'frame', 3, 4), Fy(ccw([(-52, 0), (-52, 106), (-37, 129), (37, 129), (52, 106), (52, 0)]), 84, 156, 'dark', 1.4, 3)]
    P += [Hz(rr(-34, 50, 34, 104, 6), 146, 151, 'paint', 1.6, 3), Hz(rr(-34, 112, 34, 148, 6), 146, 150.4, 'paint', 1.6, 3)]+[Hz(rr(-20, y, 20, y+5, 2.4), 150, 152, 'dark', .8, 2) for y in (122, 133)]
    P += [Wx(rr(52, 20, 148, 98, 8), s*66.6, s*70.6, 'paint', 1.6, 3) for s in (1, -1)]+[bolt((s*70.6, y, z), (s, 0, 0), 2.6, 1.6, 'steel', 'hex') for s in (1, -1) for y in (60, 140) for z in (28, 90)]
    return moved(flat(P), tilt_head())
def drum():
    arc = lambda r, n=48: [(r*math.cos(a), 79+r*math.sin(a)) for a in np.linspace(math.pi, 2*math.pi, n)]; D_ = lambda r, y: arc(r)+[(r, y), (-r, y)]
    o = loft('drum', [[(x, y, z) for x, y in q] for z, q in ((-826, D_(368, 312)), (-622, D_(368, 312)), (-600, D_(314, 298)))], 'dark'); cut(o, loft('pit', [[(x, y, z) for x, y in q] for z, q in ((-684, D_(236, 272)), (-636, D_(236, 272)), (-590, D_(330, 285)))], 'dark')); P = [o]
    S = lambda q, a, b, m, e=1.4: moved([sector(q, a, b, m, e, 3)], T(0, 79, 0))
    for k in range(5):                                                # wall: two courses of plates, the straight ends behind them
        P += S([(366, -822), (374, -822), (374, -722), (366, -722)], 180.3+k*36, 215.7+k*36, 'paint')+S([(366, -716), (374, -716), (374, -626), (366, -626)], 180.3+k*36+(0 if k else 0), 215.7+k*36, 'frame')
        M_ = T(0, 79, 0) @ Matrix.Rotation(math.radians(198+k*36), 4, 'Z')
        P += moved([Wx(rr(-60, -700, 60, -644, 8), 366, 376.4, 'paint', 1.6, 3)]+[Wx(rr(y-5, -690, y+5, -654, 4), 374, 378, 'dark', 1, 2) for y in (-16, 0, 16)] if k % 2 else [Wx(rr(-30, -798, 30, -748, 7), 368, 378, 'frame', 1.6, 3), Wx(rr(-12, -782, 12, -766, 4), 376, 380, 'dark', 1, 2)]+[bolt((378, y, z), X, 3, 1.8, 'steel', 'hex') for y in (-23, 23) for z in (-791, -755)], M_)
        P += S(plate((368.6, -622), (314.4, -599.9), 4.6, (330, -640)), 180.4+k*36, 215.6+k*36, 'frame')
        P += moved([Hz(rr(-8, -5, 8, 5, 2.4), 1, 5, 'dark', .8, 2)], M_ @ on((371, -621), (316, -598.6), .5, (330, -640)))
    P += [o for s in (1, -1) for o in (Wx(rr(81, -822, 314, -722, 2), s*366, s*374, 'paint', 1.4, 3), Wx(rr(81, -716, 314, -626, 2), s*366, s*374, 'frame', 1.4, 3), Wx([(110, -700), (290, -700), (290, -642), (110, -642)], s*372, s*376.4, 'paint', 1.6, 3))]
    P += [bevel(loft('rim', [[(s*371, y, -621), (s*316, y, -598.6), (s*318, y, -594.6), (s*373, y, -617)][::s] for y in (82, 300)], 'frame'), 1, 2) for s in (1, -1)]
    P += [Fy(rr(-372, -822, 372, -626, 3), 310, 316, 'frame', 1.6, 3)]+[Fy(rr(x, -800, x+110, -650, 8), 314, 319, 'paint', 1.6, 3) for x in (-340, -216, 106, 230)]
    P += S([(237, -684), (246, -684), (246, -632), (237, -632)], 180, 360, 'frame', 1)+[Hz(D_(228, 266), -684, -678, 'frame', 1, 2)]
    for s in (1, -1): P += [bevel(loft('clamp', [[(s*x, y, z) for x, z in ((292, -612), (359, -620), (354, -600), (322, -577), (296, -588))][::-s] for y in (38, 112)], 'paint'), 2, 3), Fy([(s*320, -600), (s*335, -600), (s*335, -588), (s*320, -588)][::s], 34, 116, 'dark', 1, 2)]
    return P
def machine():
    P = drum()
    for k, (path, r, bands) in enumerate(PIPES):
        n = 90; c = smooth(path, n); c = [Vector(p) for p in c]; P.append(sweep(c, r, 'frame', n=56)); N = len(c)
        at = lambda t: (c[int(t*(N-1))], (c[min(N-1, int(t*(N-1))+1)]-c[max(0, int(t*(N-1))-1)]).normalized())
        for t in bands:                                               # flanged couplings, bolts on their shoulder
            p, d = at(t); w = r*.24; P += moved([hoop([(r-3, -w), (r+4, -w), (r+4, -w*.45), (r+1.6, -w*.4), (r+1.6, w*.4), (r+4, w*.45), (r+4, w), (r-3, w)], 'paint', 1, 2, 72)]+[bolt((1.02*(r+1)*math.cos(a), 1.02*(r+1)*math.sin(a), 0), (math.cos(a), math.sin(a), 0), r*.045, 2.4, 'steel', 'hex') for a in np.linspace(0, 2*math.pi, 17)[:-1]], look(p, d))
        for t in (bands[0]+.012*0-.09, bands[1]+.08): p, d = at(t); P += moved([hoop([(r-3, -3), (r+1.8, -3), (r+1.8, 3), (r-3, 3)], 'dark', .6, 2, 72)], look(p, d))
        p, d = at(.055 if k != 3 else .05); P += moved([hoop([(r-3, -7), (r+9, -7), (r+9, 2), (r+3, 9), (r-3, 9)], 'paint', 1.4, 3, 72)], look(p, d))
    # shoulders: one broad body that swallows the pipes, armour on its back and flanks
    S = lambda x0, x1, y0, y1, r, z: [(x, y, z) for x, y in rr(x0, y0, x1, y1, r, 8)]
    P += [bevel(loft('body', [S(-112, -10, 160, 292, 40, -304), S(-140, 28, 146, 408, 44, -236), S(-168, 60, 138, 412, 48, -165), S(-197, 112, 116, 411, 52, -70), S(-196, 172, 106, 408, 54, 30), S(-176, 164, 118, 374, 52, 112), S(-146, 150, 140, 336, 48, 168), S(-120, 126, 160, 312, 44, 188)], 'paint'), 2, 3, 30)]
    P += [Fy(rr(-150, -60, 130, 40, 14), 404, 415, 'frame', 3, 4), Fy(rr(-118, -190, 22, -84, 12), 404, 416, 'frame', 3, 4)]+[Fy(rr(-124, z, 104, z+9, 4), 412, 418, 'dark', 1.4, 2) for z in (-42, -22, -2, 18)]+[bolt((x, 415, z), Y, 4, 2.6, 'steel', 'hex') for x in (-140, 120) for z in (-50, 30)]
    P += [Wx(rr(200, -70, 350, 30, 14), -204, -188, 'frame', 3, 4)]+[Wx(rr(226+k*26, -50, 238+k*26, 10, 5), -207, -200, 'dark', 1.4, 2) for k in range(4)]+[Wx(rr(200, -20, 350, 60, 14), 150, 179, 'frame', 3, 4), Wx(rr(300, -4, 332, 44, 8), 176, 182, 'dark', 1.6, 3)]
    P += reactor_head()
    # collar between body and head
    P += moved([hoop([(48, -10), (67, -10), (70, -4), (70, 12), (62, 18), (48, 18)], 'frame', 2, 3, 72)], look((0, 66, 58), (0, .42, .9)))
    # cheek casings: long one with a lamp at x > 0, a short one on the other side
    q = [(46, 214), (89, 117), (168, 150), (216, 159), (264, 142), (304, 244), (206, 268), (122, 248)]; P += [Wx(q, 82, 114, 'frame', 3, 4), Wx([(y+(180-y)*.14, z+(200-z)*.14) for y, z in q], 110, 121, 'paint', 3.4, 4)]+eye((103, 86, 131), (0, -.72, -.5), 15)+[Wx(rr(226, 180, 262, 226, 6), 119, 123, 'dark', 1.4, 2)]+[bolt((121, y, z), X, 2.8, 1.8, 'steel', 'hex') for y, z in ((90, 200), (110, 146), (196, 246), (200, 178))]
    P += [Wx([(89, 238), (127, 158), (199, 190), (162, 273)], -89, -64, 'frame', 3, 4), Wx(rr(124, 196, 162, 238, 7), -92, -86, 'dark', 1.6, 3)]
    # two square arms with lamps at their elbows and a vane at each end
    for s, y0, y1, z1 in ((1, 169, 240, 181), (-1, 144, 215, 181)):
        c = [(s*48, y0, 287), (s*118, y0, 287), (s*222, y1, z1)]; u = Vector((0, .83, -.55))
        for a, b, e in ((c[0], c[1], 8), (c[1], c[2], 0)):
            a, b = Vector(a), Vector(b); L = (b-a).length; P += moved([Hz(rr(-10, -17, 10, 17, 4), 0, L+e, 'paint', 2.2, 3), Hz(rr(-12, -19, 12, 19, 4), L*.42, L*.58, 'frame', 1.6, 3), Hz(rr(-12, -8, 12, 8, 3), L*.18, L*.34, 'dark', 1.2, 2)], look(a, b-a, u))
        P += moved([ball_((0, 0, 0), 22, 'frame')], T(*c[1]))
    P += eye((105, 150, 268), (0, -.8, .1), 22)+eye((-113, 128, 270), (0, -.9, .1), 22)+eye((-113, 158, 204), (0, -.86, .5), 22)
    P += [stub((-90, 185, 190), (-113, 160, 203), 26), ][0]
    P += moved([lathe([(.01, -34), (30, -34), (43, -20), (45, -6), (45, 14), (40, 26), (26, 34), (.01, 36)], (0, 0, 0), Z, 'frame', 0, 72), hoop([(43, -4), (48, -4), (48, 8), (43, 8)], 'steel', 1, 2, 72), disc((0, 0, 35), Z, 15, 4, 'dark', 1.2, 48)], look((-163, 163, 232), (-.5, -.8, .1)))
    P += moved([lathe([(.01, -16), (16, -16), (23, -6), (23, 8), (15, 17), (.01, 18)], (0, 0, 0), Z, 'steel', 0, 56)], look((-208, 197, 162), (-.6, -.7, -.2)))
    P += moved([lathe([(.01, -60), (40, -60), (42, -56), (42, 24), (36, 32), (24, 34), (24, 30), (.01, 30)], (0, 0, 0), Z, 'frame', .8, 72), hoop([(40, -8), (47, -8), (47, 6), (40, 6)], 'steel', 1.4, 3, 72), disc((0, 0, 29), Z, 12, 6, 'dark', 1.4, 40)], look((-150, 112, 122), (-.72, -.66, -.1)))
    # canister along the right pipe, box on the left one, with connecting studs and hoses
    can = Fy(ccw([(40, -232), (62, -196), (100, -165), (150, -178), (206, -231), (236, -290), (247, -350), (180, -410), (162, -396), (150, -330), (124, -286), (88, -254)]), 40, 97, 'accent', 4, 4); lid = Fy(ccw([(70, -224), (104, -186), (146, -196), (190, -240), (214, -292), (224, -342), (186, -372), (172, -320), (140, -268), (98, -238)]), 35, 44, 'frame', 2.4, 3)
    bar = [Fy(rr(-7, -20, 7, 20, 6), 31, 38, 'steel', 2, 3)]; moved(bar, T(170, 0, -262) @ R(-42, 'Y'))
    for o in (can, lid, *bar):
        for v in o.data.vertices: v.co.y -= .4*(v.co.x-145)
    P += [can, lid, *bar]+flat([stub((134, 74, -186), (134, 68, -148), 17), stub((222, 38, -306), (264, 26, -309), 18)])+eye((76, 95, -129), (.75, -.52, .1), 26)+flat([stub((40, 140, -150), (76, 95, -130), 22, 'frame')])
    L_ = [(-181, -59, -220), (-179, -51, -196), (-147, -69, -179), (-137, -84, -196), (-120, 43, -237), (-120, 47, -212), (-88, 30, -196), (-75, 18, -214), (-148, -99, -325), (-133, -106, -344), (-103, -123, -302), (-101, -124, -327), (-86, 4, -343), (-73, -8, -361), (-42, -21, -320), (-41, -25, -344)]; P += [block(L_, 'accent', 5, 4)]
    # heavy blocks clamped to the two rear pipes
    P += [block([(287, 232, -342), (288, 125, -290), (288, 286, -242), (289, 178, -190), (296, 221, -362), (298, 118, -312), (298, 296, -222), (299, 193, -172), (345, 221, -362), (346, 117, -312), (347, 296, -222), (348, 192, -172), (355, 231, -342), (356, 124, -290), (356, 285, -242), (358, 177, -190)], 'frame', 3, 4)]
    P += [block([(-372, 123, -198), (-372, 264, -245), (-358, 113, -229), (-358, 133, -167), (-358, 253, -276), (-358, 274, -214), (-326, 138, -154), (-326, 278, -201), (-312, 95, -280), (-312, 235, -327), (-296, 95, -280), (-296, 235, -327), (-293, 133, -167), (-293, 274, -214), (-250, 106, -247), (-250, 109, -237), (-250, 246, -294), (-250, 249, -284)], 'frame', 3, 4)]
    M_ = look((-326, 118, -196), (0, -.95, .31)); P += moved([lathe([(.01, -6), (44, -6), (44, 4), (36, 8), (36, 34), (33, 42), (22, 46), (20, 42), (.01, 42)], (0, 0, 0), Z, 'paint', .8, 72), hoop([(35, 14), (40, 14), (40, 24), (35, 24)], 'steel', 1, 2, 72)]+[bolt((40*math.cos(a), 40*math.sin(a), 4), Z, 2.4, 2, 'steel', 'hex') for a in np.linspace(0, 2*math.pi, 9)[:-1]], M_)
    d = Vector((0, .44, -.9)); P += moved([Hz(rr(-22, -46, 22, 46, 8), 28, 37, 'paint', 2.4, 3), Hz(rr(-9, -14, 9, 14, 5), 36, 40, 'dark', 1.4, 2)]+[bolt((x, y, 37), Z, 2.8, 2, 'steel', 'hex') for x in (-16, 16) for y in (-39, 39)], look((322, 207, -267), (1, 0, 0), (0, .45, .9)))
    P += flat([stub((225, 170, -262), (296, 200, -262), 22, 'steel'), stub((-215, 170, -290), (-300, 185, -262), 20, 'steel')])
    # boxes at the shoulders on short brackets, a vane at the end of each arm
    for s in (1, -1):
        P += [block([(s*x, y, z) for x, y, z in ((208, 194, 112), (210, 238, 139), (210, 247, 25), (212, 291, 51), (218, 189, 110), (221, 242, 22), (269, 187, 110), (272, 240, 22), (276, 235, 139), (279, 288, 52))], 'frame', 3, 4)]
        P += moved([Hz(rr(-20, -34, 20, 34, 7), -4, 6, 'paint', 2, 3)]+[Hz(rr(-13, y-3, 13, y+3, 2.6), 5, 7.6, 'dark', 1, 2) for y in (-20, -8, 4, 16)], look((s*243, 214, 66), (0, -.852, -.523), (0, -.523, .852)))
        P += moved([Hz(rr(-14, -18, 14, 18, 5), 0, 84, 'frame', 2, 3)], look((s*140, 240, 60), (s, 0, .12)))
    for V_, a in (([(-360, 101, 216), (-331, 53, 268), (-303, 96, 182), (-280, 48, 237), (-277, 180, 247)], (-226, 218, 184)), ([(190, -12, 301), (210, -49, 322), (212, 72, 314), (240, -7, 257), (255, -45, 283)], (118, 165, 292))):
        m = Vector([sum(p[i] for p in V_)/5 for i in range(3)]); P += [block(V_, 'paint', 2.4, 3)]; P += flat([stub(a, tuple(m), 7, 'steel')]); P += moved([ball_((0, 0, 0), 12, 'frame')], T(*a))
    # small ports and the hoses that feed them
    P += flat([stub(*q) for q in (((-150, 236, 68), (-215, 203, 77), 11), ((-84, 128, 46), (-112, 67, 63), 9), ((120, 140, 74), (178, 108, 97), 6), ((100, 104, 50), (143, 60, 51), 6), ((122, 176, 96), (174, 176, 126), 6))])
    P += [sweep(smooth([(90, 80, 28), (100, 82, 40), (116, 104, 78), (128, 140, 98), (128, 178, 108), (124, 204, 106)], 50), 15, 'accent', n=40)]+[sweep(smooth(q, 70), r, 'rubber', n=16) for q, r in (([(-160, 90, 40), (-190, 40, -60), (-200, 10, -170), (-176, -20, -210)], 7), ([(-140, 100, 30), (-176, 48, -70), (-184, 16, -170), (-160, -30, -196)], 7), ([(150, 130, -20), (190, 90, -90), (176, 60, -150), (150, 64, -178)], 7), ([(-40, 60, 20), (-74, 10, -60), (-60, -40, -110), (-30, -80, -190)], 5), ([(60, 70, 30), (86, 30, -40), (70, 0, -120), (60, -10, -210)], 5))]
    return join('newreactor', flat(P))
def ball_(c, r, m, n=48): return lathe([(max(.01, r*math.sin(a)), -r*math.cos(a)) for a in np.linspace(0, math.pi, 20)], c, Z, m, 0, n)
MACHINE = [((-374, 40, -826), (374, 316, -597)), ((-330, -110, -826), (330, 40, -597)), ((-200, -280, -826), (200, -110, -597)), ((-290, 20, -597), (-90, 270, -230)), ((-60, -140, -597), (90, 30, -100)), ((120, -70, -597), (310, 230, -230)), ((-190, 115, -230), (170, 410, 185)), ((-68, -10, 90), (68, 215, 310)), ((82, 60, 110), (121, 300, 265)), ((-210, 100, 90), (-68, 260, 280)), ((40, 5, -410), (250, 110, -165)), ((-180, -120, -360), (-42, 45, -180)), ((287, 118, -362), (358, 296, -172)), ((-372, 60, -327), (-250, 278, -150)), ((205, 187, 22), (279, 291, 139)), ((-279, 187, 22), (-205, 291, 139))]
