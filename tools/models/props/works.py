# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mesh door, grooved tank, screen stand, decontamination bar, glass cell, air duct mouth, hatch door, EnPro tube, box monitor, cave frame, work lamp."""
from hazard import *

T_ = Matrix.Translation; R_ = Matrix.Rotation
AX = Matrix(((0, 0, 1, 0), (0, 1, 0, 0), (-1, 0, 0, 0), (0, 0, 0, 1)))   # turns the z axis into +x
def face_y(p, y0, y1, m, e=.2, k=2): return F(ccw(p), *sorted((y0, y1)), m, e, k)
def both_y(objs, mid):
    """the same parts on the other side of the plane y = mid"""
    q = flat(objs); return q+moved([link(bpy.data.objects.new('twin', o.data.copy())) for o in q], T_((0, 2*mid, 0)) @ Matrix.Scale(-1, 4, Y))

# ---- Recycling: sliding door of wire mesh in a steel frame, same from both sides ----
def mesh_door():
    inner = [(17, -55.4), (20.8, -59), (31, -59), (34.6, -55.4), (44.8, -55.4), (52.6, -47.4), (52.6, -30), (58.4, -23.8), (58.4, 23.8), (52.6, 30), (52.6, 47.4), (44.8, 55.4), (34.6, 55.4), (31, 59), (-31, 59), (-34.6, 55.4), (-44.8, 55.4), (-52.6, 47.4), (-52.6, 30), (-58.4, 23.8), (-58.4, -23.8), (-52.6, -30), (-52.6, -47.4), (-44.8, -55.4), (-34.6, -55.4), (-31, -59), (-20.8, -59), (-17, -55.4)]
    fr = F(rect(-64, -64, 64, 64), -.1, 2.1, 'paint', 0); cut(fr, F(ccw(inner), -9, 9, 'dark', 0)); P = [bevel(fr, .3, 3, 30)]; S = []
    # raised border, corner plates and their bolts, on one side; both_y() makes the other
    for s in (-1, 1): S += [face_y(rect(*((61.2, -63.4, 63.4, 63.4) if s > 0 else (-63.4, -63.4, -61.2, 63.4))), .2, -.35, 'paint', .15), face_y(rect(-61, *((61.2, 61, 63.4) if s > 0 else (-63.4, 61, -61.2))), .2, -.35, 'paint', .15)]
    for sx in (-1, 1):
        for sz in (-1, 1):
            q = [(60.4, 33), (60.4, 57.6), (57.6, 60.4), (38, 60.4), (45.6, 56.6), (53.8, 48.2), (53.8, 33)]; S += [face_y([(sx*x, sz*z) for x, z in q], .3, -.5, 'frame', .2)]+[bolt((sx*x, -.5, sz*z), (0, -1, 0), .7, .4) for x, z in ((57, 36), (57, 46), (55.6, 55.6), (46, 58.4))]
            a, b = Vector((sx*10.6, 0, sz*13.4)), Vector((sx*53.4, 0, sz*45.2)); d = (b-a).normalized(); n = Vector((-d.z, 0, d.x)); bar = [(p.x, p.z) for p in (a-n*2.0, b-n*2.0, b+n*2.0, a+n*2.0)]
            S += [face_y(bar, .95, -.3, 'steel', .2), face_y([(p.x, p.z) for p in (a+d*3-n*.9, b-d*3-n*.9, b-d*3+n*.9, a+d*3+n*.9)], -.2, -.6, 'frame', .12)]
    S += [face_y([(-10.8, -16.4), (10.8, -16.4), (10.8, -9), (9.4, -7.6), (9.4, 7.6), (10.8, 9), (10.8, 16.4), (-10.8, 16.4), (-10.8, 9), (-9.4, 7.6), (-9.4, -7.6), (-10.8, -9)], .95, -.4, 'paint', .3, 3), face_y(rr(-6.8, -12.4, 6.8, 12.4, 1.2), -.3, -.75, 'frame', .2)]+[disc((0, -.7, z), (0, -1, 0), 2.0, .5, 'steel', .12, 32) for z in (-6, 6)]+[bolt((x, -.75, z), (0, -1, 0), .5, .3) for x in (-5, 5) for z in (-10.6, 10.6)]
    P += both_y(S, 1.0)
    # woven wire: two sets of diagonals, half a wire apart
    pitch = 5.0; n = int(124/pitch*1.45)
    for d, y in ((1, .82), (-1, 1.18)):
        for i in range(-n, n+1):
            c = i*pitch; lo, hi = max(-60, -60-c), min(60, 60-c)   # z = d*(x+c)
            if hi-lo < 3: continue
            P.append(rod([(lo, y, d*(lo+c)), (hi, y, d*(hi+c))], .3, 'steel', 6))
    for x in (-46.3, -9.4, 9.4, 46.3): P += [bevel(cyl('roller', (x, -.2, -67.2), Y, 2.7, 2.4, 40, 'frame'), .3, 2), F(ccw([(x-5, -62.8), (x-3, -68), (x+3, -68), (x+5, -62.8)]), -.35, .05, 'steel', .1), F(ccw([(x-5, -62.8), (x-3, -68), (x+3, -68), (x+5, -62.8)]), 1.95, 2.35, 'steel', .1), cyl('axle', (x, -.7, -67.2), Y, .8, 3.4, 16, 'steel')]
    return join('meshdoor', P)
MESHDOOR = [((-64, -1, -70), (64, 3, 64))]

# ---- Recycling: tank with a deep groove in front and a big port, against a wall at y = 34.6 ----
def groove_tank():
    def prof(k, sc=1., off=0): e, b = .85*(1-k)+.35*k, 52*(1-k)+94*k; return [((44.4+off)*math.sin(t)*sc, 34.6-(b+off)*max(math.cos(t), 0)**e) for t in [math.pi*(i/60-.5) for i in range(61)]]
    ss = lambda x: (lambda t: t*t*(3-2*t))(min(max(x, 0), 1)); lv = [0, 40, 80, 120, 160, 200]+[204+k*4 for k in range(16)]+[270, 290, 306, 320]
    body = loft('tank', [[(x, y, z) for x, y in prof(ss((z-203)/58))] for z in lv], 'paint'); cut(body, H(rr(-5, -60, 5, -9, 1), -5, 207, 'dark', 0)); P = [body]
    band = lambda z0, z1, off, m, k=0, e=.4: bevel(loft('band', [[(x, y, z) for x, y in prof(k, 1, off)] for z in (z0, z1)], m), e, 3, 30)
    P += [band(z, z+3.4, 1.5, 'frame') for z in (1, 60, 100, 138, 178)]+[band(103.4, 138, .5, 'accent', 0, .1)]+[band(z, z+4, 1.2, 'frame', 1) for z in (274, 314)]
    t = lambda i, n: math.pi*(i/n-.5)
    for i in range(5, 40):   # upright ribs on the coloured band
        a = t(i, 44); x, y = 45.2*math.sin(a), 34.6-52.8*max(math.cos(a), 0)**.85
        if abs(x) > 7: P.append(H(rr(x-.7, y-.8, x+.7, y+.8, .3, 3), 105, 137, 'accent', .12, 1))
    for z in (2.7, 61.7, 101.7, 139.7, 179.7):
        for i in range(3, 27, 2):
            a = t(i, 28); x, y = 45.9*math.sin(a), 34.6-53.5*max(math.cos(a), 0)**.85; P.append(bolt((x, y, z), Vector((math.sin(a), -math.cos(a), 0)), .85, .6)) if abs(x) > 6 else None
    for s in (-1, 1): P += [H(ccw([(s*2.8, -20.8), (s*13.2, -20.8), (s*18.2, -17.4), (s*18.2, -10), (s*2.8, -10)]), 3, 214, 'paint', .6, 3)]+[H(ccw([(s*4.6, -21.6), (s*11.6, -21.6), (s*11.6, -19), (s*4.6, -19)]), z, z+30, 'frame', .3) for z in (8, 68, 144)]+[bolt((s*8, -21.6, z), (0, -1, 0), .9, .6) for z in (11, 35, 71, 95, 147, 171)]
    P += [bevel(cyl('pipe', (0, -13.6, -.5+.5), Z, 1.7, 206, 24, 'steel'), .1, 1)]+[H(rr(-3.2, -16.4, 3.2, -9, .6), z, z+3, 'frame', .25) for z in (20, 54, 90, 126, 162, 194)]
    port = [bevel(turned([(33, -26), (33, -5), (35, -3), (35, 1.6), (33, 3), (29, 3), (28, 1.6), (27, -1.6), (.01, -1.6)], 'frame', 96), .4, 3, 25), bevel(turned([(25, -2), (25, .6), (23.4, 1.8), (12, 3.4), (10.8, 4.6), (.01, 4.6)], 'paint', 96), .3, 3, 25), ring(6.6, 8.4, 4.4, 6.2, 'steel', .3, 56), disc((0, 0, 4.4), Z, 4, 1.6, 'steel', .4, 6)]
    port += [bolt((31.2*math.cos(a), 31.2*math.sin(a), 3), Z, 1.2, .9) for a in round_(20)]+[moved([W([(12, 3), (22.6, 1.6), (22.6, 2.9), (12, 4.8)], -.8, .8, 'frame', .2)], R_(a, 4, 'Z'))[0] for a in round_(8, .39)]
    n = Vector((0, -.8, -.6)); P += moved(port, T_((0, -41, 240.4)) @ n.to_track_quat('Z', 'Y').to_matrix().to_4x4())
    return join('groovetank', [p for p in P if p])
GROOVE = [('column', [(-44, 34.6), (-36, 0), (-18, -20), (18, -20), (36, 0), (44, 34.6)], 0, 214), ('column', [(-44, 34.6), (-42, -29), (-14, -58), (14, -58), (42, -29), (44, 34.6)], 214, 320)]

# ---- Communications: screen on a stand that bolts onto a platform's edge ----
SX, SZ = Vector((0, 3.9, 23.2)).normalized(), Vector((0, 4, -1)).normalized()   # up the screen, and away from the reader
def on_screen(x, h, d): p = Vector((0, 3.4, 37.5))+SX*h+SZ*d; return (x, p.y, p.z)
def tilted(q, d0, d1, m, e=.2, k=2): o = loft('t', [[on_screen(x, h, d) for x, h in ccw(q)] for d in (d0, d1)], m); return bevel(o, e, k, 30) if e else o
def screen_stand():
    base = [(0, -10.8), (13, -10.8), (16, -8), (16, -2.6), (13.7, -.2), (9.3, 4), (2.4, 4), (0, 0)]; P = [W(ccw(base), -12, 12, 'paint', .4, 3)]
    for s in (-1, 1):
        P += [W(ccw(base), *sorted((s*12.4, s*21.9)), 'frame', .4, 3), W(ccw(inset(ccw(base), 1.8)), *sorted((s*21.6, s*22.2)), 'dark', .15), F(rr(s*17-2.6, -8.2, s*17+2.6, -1.8, .5), -.3, .4, 'steel', .15)]+[bolt((s*x, 0, z), (0, -1, 0), .55, .35) for x, z in ((13.8, -9), (13.8, -1.2), (20.6, -9), (20.6, -1.2))]
        arm = [(s*6.0, 26), (s*13.4, 31), (s*13.4, 48.6), (s*9.4, 48.6), (s*9.4, 35.6), (s*6.0, 33)]; P += [F(ccw(arm), 6.8, 14.4, 'paint', .4, 3), F(ccw([(s*10.4, 33), (s*12.4, 34.4), (s*12.4, 46), (s*10.4, 46)]), 6.3, 7, 'frame', .15), W(rr(8.6, 34, 12.6, 46, .6), *sorted((s*13.2, s*13.8)), 'frame', .15)]
    P += [F(rr(-9.6, -1.2, 9.6, .8, .4), -.4, .5, 'frame', .15), F(rr(-6, -8, 6, -4, .5), -.3, .5, 'dark', .1), F([(-9, 3), (9, 3), (7, 9), (7, 26), (9.6, 33), (-9.6, 33), (-7, 26), (-7, 9)], 6.8, 13.7, 'paint', .4, 3), F(rr(-3.8, 9.6, 3.8, 27, 1.2), 6.1, 7, 'frame', .25, 3), F(rr(-2.6, 11, 2.6, 25.6, .8), 5.8, 6.3, 'dark', .1), F(rr(-4.4, 9, 4.4, 28, 1.2), 13.5, 14.3, 'frame', .25, 3)]+[F(rr(-3, z, 3, z+1, .3), 14.2, 14.6, 'dark', .08, 1) for z in (12, 15, 18, 21)]
    P += [F(rr(-7, 36.4, 7, 48.4, 1), 13, 20.6, 'frame', .5, 3), W(rr(7, 34.6, 12, 38, .6), -9.8, 9.8, 'steel', .3)]+[F(rr(-5, z, 5, z+1.1, .3), 20.4, 21, 'dark', .08, 1) for z in (39, 41.4, 43.8)]+[tube('cable', [(s*4, 17, 37), (s*4, 18, 31), (s*3.4, 16, 24), (s*3, 13.6, 20)], .7, 'rubber', .7, 12) for s in (-1, 1)]
    # screen: frame, sunk dark glass, back shell with vents
    f = tilted(rr(-22, 0, 22, 23.5, 1), 0, 4, 'frame', 0); cut(f, tilted(rr(-19.4, 2.3, 19.4, 21.4, .6), -2, 1.0, 'dark', 0)); P += [bevel(f, .3, 3, 30), tilted(rr(-19.3, 2.4, 19.3, 21.3, .5), .7, 1.2, 'screen', .05, 1), tilted(rr(-19.6, 2, 19.6, 21.6, 1), 3.8, 4.7, 'dark', .3)]+[tilted(rr(x-3, 4+k*2.2, x+3, 5+k*2.2, .3), 4.6, 5.0, 'frame', .08, 1) for x in (-15, 15) for k in range(7)]+[bolt(on_screen(x, h, 0), -SZ, .45, .3) for x in (-20.8, 20.8) for h in (1.3, 22.3)]+[tilted(rr(x-.8, .8, x+.8, 1.5, .2), .1, -.2, 'steel', .05, 1) for x in (12, 14.4, 16.8)]
    return join('stand', P)
def stand_gui():
    q = [(x, y, z) for x, y, z in ((-19, 3.9, 40.2), (19.2, 3.9, 40.2), (19.2, 8.8, 58.4), (-19, 8.8, 58.4))]; yield ('textures/common/entitygui', *[(x, y-.35, z) for x, y, z in q], ((0, 0), (1, 0), (1, 1), (0, 1)))
STAND = [((-22, 0, -10.8), (22, 16, 4)), ((-7, 6.8, 4), (7, 13.7, 36)), ('slab', [(-13.4, 30), (13.4, 30), (13.4, 48), (-13.4, 48)], 6.8, 20.6), ((-22, 3.6, 36.6), (22, 13.4, 60.6))]

# ---- Delta: orange bar of the decontamination scanner on two posts ----
def decon_bar():
    sec = [(-5.9, -10), (-5.2, -11.4), (5.2, -11.4), (5.9, -10), (5.9, 10), (5.2, 11.4), (-5.2, 11.4), (-5.9, 10)]; o = W(ccw(sec), -25, 25, 'paint', 0); cut(o, F(rr(-22.4, -4.6, 22.4, 4.6, 4.4, 10), -20, -4.4, 'dark', 0), F(rr(-13, 5, 13, 9, .8), 5.2, 20, 'dark', 0)); P = [bevel(o, .35, 3, 30)]
    slot = F(rr(-22.2, -4.4, 22.2, 4.4, 4.2, 10), -5.3, -4.2, 'frame', 0); cut(slot, F(rr(-19.6, -2.2, 19.6, 2.2, 2, 8), -20, 0, 'dark', 0)); P += [bevel(slot, .2, 2, 30), F(rr(-19.8, -2.4, 19.8, 2.4, 2, 8), -4.4, -4.1, 'dark', 0)]+[cyl('bead', (x+(.75 if k % 2 else 0), -4.3, z), (0, -1, 0), .55, .5, 10, 'steel') for k, z in enumerate((-1.3, 0, 1.3)) for x in [-18+i*1.5 for i in range(24)]]
    P += [F(rr(-12.6, 5.4, 12.6, 8.6, .6), 5.0, 5.5, 'frame', .1)]+[F(rr(x-.5, 5.8, x+.5, 8.2, .2), 5.4, 5.8, 'dark', .05, 1) for x in range(-11, 12, 2)]
    for s in (-1, 1):
        P += [disc((s*18, y, z), (0, y, 0), 1.5, .4, 'frame', .1, 24) for y in (-5.8, 5.8) for z in (-8.2, 8.2)]+[F(ccw([(s*8, z-.6), (s*13, z+d), (s*13, z+d+1.1), (s*8, z+.5)]), -6.25, -5.7, 'dark', .1) for z, d in ((7.6, 1.6), (-8.0, -1.6))]+[disc((s*k, -5.85, z), (0, -1, 0), .5, .3, 'dark', .06, 12) for k in (1.4, 3.4, 5.4) for z in (-6.8, 6.8)]
        x = s*32; R = lambda r, z0, z1, m, e=.25: bevel(cyl('post', (x, 0, z0), Z, r, z1-z0, 72, m), e, 3)
        P += [R(5.95, -10.1, 10.1, 'paint'), H(ccw([(s*24.6, -5.9), (s*32, -5.9), (s*32, 5.9), (s*24.6, 5.9)]), -10.1, 10.1, 'paint', .3, 3), R(6.25, -5.6, 5.6, 'frame'), H(ccw([(s*26.4, -6.25), (s*32, -6.25), (s*32, 6.25), (s*26.4, 6.25)]), -5.6, 5.6, 'frame', .3, 3)]+[R(5.0, a, b, 'frame') for a, b in ((-11.6, -10), (10, 11.6))]+[R(4.0, a, b, 'steel', .5) for a, b in ((-15, -11.5), (11.5, 15))]+[bevel(cyl('knurl', (x+3.95*math.cos(a), 3.95*math.sin(a), z), Z, .32, 2.2, 8, 'steel'), .06, 1) for a in round_(18) for z in (-14.4, 12.2)]
        P += [H(rr(x-.4+5.9*math.cos(a), 5.9*math.sin(a)-.4, x+.4+5.9*math.cos(a), 5.9*math.sin(a)+.4, .1), -4.6, 4.6, 'dark', .06, 1) for a in ([-.9, -.45, 0, .45, .9] if s > 0 else [math.pi+k for k in (-.9, -.45, 0, .45, .9)])]+[F(rr(s*28-1.4, -3, s*28+1.4, 3, .4), -6.7, -6.1, 'steel', .12)]
        P.append(H(ccw([(s*25.2, -6.05), (s*26.2, -6.05), (s*26.2, 6.05), (s*25.2, 6.05)]), -11.6, 11.6, 'frame', .15))
    return join('decon', P)
DECON = [((-38, -5.9, -11.5), (38, 5.9, 11.5)), ((28, -4, -15), (36, 4, 15)), ((-36, -4, -15), (-28, 4, 15))]

# ---- Alpha Labs: glass cell with a glowing core, along x ----
def glass_cell():
    P = [bevel(turned([(.01, -26), (4, -26), (7, -23.4), (7, 23.4), (4, 26), (.01, 26)], 'lamp', 64), .2, 2)]+[ring(6.8, 8.2, z, z+1.4, 'frame', .2, 64) for z in (-20.7, -7, 5.6, 19.3)]+[rod([(7.9*math.cos(a), 7.9*math.sin(a), -30), (7.9*math.cos(a), 7.9*math.sin(a), 30)], .45, 'steel', 10) for a in round_(6)]
    for s in (-1, 1):
        cap = [bevel(turned([(.01, 25.2), (10.6, 25.2), (11.2, 26), (11.2, 33.2), (15.2, 33.2), (15.9, 34), (15.9, 35.6), (15.2, 36.2), (15.2, 37.4), (15.9, 38), (15.9, 43.4), (14.4, 46.2), (12.9, 48), (12.4, 48), (11.6, 46.6), (6.4, 46.6), (5.8, 47.6), (.01, 47.6)], 'paint', 72), .15, 2, 25), disc((0, 0, 47.4), Z, 2.0, .7, 'steel', .15, 6), ring(3.6, 5, 47.4, 48.1, 'frame', .15, 56)]+[bolt((9*math.cos(a), 9*math.sin(a), 46.6), Z, .7, .5) for a in round_(8)]
        cap += [H(ccw([(r*math.cos(a+d), r*math.sin(a+d)) for r, d in ((14.8, -.16), (16.0, -.15), (16.0, .15), (14.8, .16))]), 38.6, 42.8, 'frame', .2) for a in round_(8, .39)]+[moved([H(rr(11.0, -.7, 12.4, .7, .2), 26.4, 33.4, 'frame', .15)], R_(a, 4, 'Z'))[0] for a in round_(12)]
        P += moved(cap, R_(math.pi, 4, 'X')) if s < 0 else cap
    return moved([join('cell', P)], AX)[0]
def tube_quads(mat, r, x0, x1, n, uv, cz=0):
    for i in range(n):
        a, b = 2*math.pi*i/n, 2*math.pi*(i+1)/n; p = lambda t, x: (x, r*math.cos(t), cz+r*math.sin(t)); yield (mat, p(a, x0), p(b, x0), p(b, x1), p(a, x1), (uv(i/n, 0), uv((i+1)/n, 0), uv((i+1)/n, 1), uv(i/n, 1)))
def cell_glass(): return tube_quads('textures/sfx/chiglass1blue', 15.4, -34, 34, 48, lambda u, v: (u*2, 1-v))
CELL = [([(16*math.cos(a), 16*math.sin(a)) for a in round_(8, .39)], -48, 48)]

# ---- vent box: mouth of an air duct, looking down along +y, back at y = -48.9 ----
def vent_box():
    A, B = Vector((25, -32)), Vector((48.9, 9.4)); d = (B-A).normalized(); n = Vector((d.y, -d.x)); at = lambda k, h: tuple(A+d*k+n*h); q = [(-48.9, -32), (25, -32), (48.9, 9.4), (48.2, 15.4), (15, 32), (-48.9, 32)]; o = W(ccw(q), -28, 28, 'paint', 0); bevel(o, 6, 6, 40); L = (B-A).length
    cut(o, W(ccw([at(7, 20), at(L-6, 20), at(L-6, -30), at(7, -30)]), -20.5, 20.5, 'dark', 0)); P = [bevel(o, .5, 3, 40)]
    lip = W(ccw([at(4.6, 1.2), at(L-3.6, 1.2), at(L-3.6, -3), at(4.6, -3)]), -23, 23, 'frame', 0); cut(lip, W(ccw([at(7.4, 20), at(L-6.4, 20), at(L-6.4, -30), at(7.4, -30)]), -20, 20, 'dark', 0)); P.append(bevel(lip, .35, 3, 30)); P.append(W(ccw([at(6, -14), at(L-5, -14), at(L-5, -16), at(6, -16)]), -21, 21, 'dark', 0))
    P += [W(ccw([at(k, -1.4), at(k+.7, -1.0), at(k-2.6, -7.4), at(k-3.3, -7.0)]), -20.4, 20.4, 'frame', .1, 1) for k in [11.4+i*4.4 for i in range(8)]]+[W(ccw([at(7, -2.0), at(L-6, -2.0), at(L-6, -7), at(7, -7)]), x-.5, x+.5, 'frame', .1) for x in (-7, 7)]
    P += [bolt((x, *at(k, 1.2)), Vector((0, n.x, n.y)), .8, .5) for x in (-21.5, 21.5) for k in (6, L/2, L-5)]
    for y in (-46, -20, 6): g = F(rr(-29, -33, 29, 33, 10.4, 10), y, y+3.4, 'frame', 0); cut(g, F(rr(-27, -31, 27, 31, 9, 10), y-1, y+5, 'dark', 0)); P += [bevel(g, .3, 2, 30)]+[bolt((s*29, y+1.7, z), (s, 0, 0), .8, .5) for s in (-1, 1) for z in (-16, 0, 16)]+[bolt((x, y+1.7, s*33), (0, 0, s), .8, .5) for s in (-1, 1) for x in (-14, 14)]
    for s in (-1, 1):   # blanked-off pipe flange on either side, louvres behind it
        hub = [bevel(turned([(14.5, 0), (14.5, 1.2), (13.6, 2), (10.4, 2), (9.8, 1.2), (8.6, 1.2), (8, 2.6), (7, 3.2), (.01, 3.2)], 'frame', 72), .15, 2, 25), disc((0, 0, 3.2), Z, 2.4, .7, 'steel', .15, 6)]+[bolt((12*math.cos(a), 12*math.sin(a), 2), Z, .9, .6) for a in round_(12)]
        P += moved(hub, T_((s*27.8, 25.6, -3)) @ Vector((s, 0, 0)).to_track_quat('Z', 'Y').to_matrix().to_4x4())+[W(rr(-38, -15, -25, 15, 1.2), *sorted((s*27.6, s*28.9)), 'paint', .3)]+[W(rr(-12, z, 0, z+1.4, .5), *sorted((s*27.6, s*28.6)), 'dark', .1) for z in (-10, -5, 0, 5, 10)]
    return join('ventbox', P)
VENTBOX = [((-28, -48.9, -32), (28, 20, 32)), ((-28, 20, -8), (28, 47, 15))]

# ---- L-shaped hatch leaf, lies flat: x, y outline, 8 thick ----
def hatch_leaf():
    out = [(-40, -40), (-16, -40), (-16, -16), (16, 16), (16, 40), (-40, 40)]; P = [H(ccw(out), -3.0, 3.0, 'frame', .25, 3)]
    for s in (-1, 1):
        Q = lambda q, a, b, m, e=.2, k=2: H(ccw(q), *sorted((s*a, s*b)), m, e, k); top = Q(inset(ccw(out), .5), 2.4, 3.7, 'paint', 0); inn = [(-33, -4), (-19, -4), (-3, 13), (-3, 31), (-9, 35), (-29, 35), (-33, 31)]
        cut(top, Q(inn, 3.0, 9, 'dark', 0), Q(rr(-34, -35, -22, -22, 1), 3.0, 9, 'dark', 0), Q(rr(3, 25, 13, 36, 1), 3.0, 9, 'dark', 0)); P += [bevel(top, .3, 3, 30), Q(inset(ccw(inn), .8), 2.8, 3.5, 'accent', .25, 3), Q(inset(ccw(inn), 5), 3.4, 3.8, 'frame', .2)]
        P += [Q(rr(-33.4, -34.4, -22.6, -22.6, .8), 2.8, 3.2, 'dark', .1), Q(rr(3.6, 25.6, 12.4, 35.4, .8), 2.8, 3.3, 'frame', .1)]+[Q(rr(-32, y, -24, y+1.2, .4), 3.1, 3.6, 'steel', .1, 1) for y in (-32.6, -30, -27.4, -24.8)]+[disc((8, 30.5, s*3.2), (0, 0, s), 2.6, .5, 'steel', .15, 32), Q(rr(7.4, 28.6, 8.6, 32.4, .3), 3.6, 3.9, 'frame', .06, 1)]
        P += [bolt((x, y, s*3.7), (0, 0, s), .75, .28) for x, y in ((-37, -37), (-19, -37), (-37, -10), (-37, 14), (-37, 37), (-19, -17), (-12, 37), (13, 19), (0, 3), (13, 38))]
    # edges: rubber seal, tongues and sunk handles
    for (x0, y0), (x1, y1) in zip(out, out[1:]+out[:1]):
        a, b = Vector((x0, y0)), Vector((x1, y1)); d = (b-a).normalized(); nn = Vector((d.y, -d.x)); q = [tuple(a+d*1.2+nn*k) for k in (-1, .35)]+[tuple(b-d*1.2+nn*k) for k in (.35, -1)]; P += [H(ccw(q), z-.45, z+.45, 'rubber', .15) for z in (-1.9, 1.9)]
        m = (a+b)/2; q = [tuple(m+d*u+nn*k) for u, k in ((-4, -1), (4, -1), (4, .3), (-4, .3))]; P.append(H(ccw(q), -1.1, 1.1, 'steel', .15))
    return join('hatch', P)
HATCH = [('column', [(-40, -40), (-16, -40), (-16, 40), (-40, 40)], -4, 4), ('column', [(-16, -16), (16, 16), (16, 40), (-16, 40)], -4, 4)]

# ---- EnPro: long plasma tube along x, glass seen through windows underneath ----
def enpro_tube():
    sh = ring_x(0, .6, 31.9, 36.4, -146, 146, 'paint', 0); win = []
    for sx in (-1, 1):
        for sy in (-1, 1): win.append(H(ccw([(sx*x, sy*y) for x, y in ((50, 3.4), (57, 17), (65, 28.4), (143, 28.4), (143, 24), (128, 16.4), (119, 3.4))]), -60, -8, 'dark', 0))
    cut(sh, *win); P = [bevel(sh, .4, 3, 35)]
    half = lambda r0, r1, x0, x1, m, a0=-.5, a1=math.pi+.5: bevel(loft('half', [[(x, r*math.cos(a), .6+r*math.sin(a)) for r, A in ((r1, [a0+(a1-a0)*i/48 for i in range(49)]), (r0, [a1-(a1-a0)*i/48 for i in range(49)])) for a in A] for x in (x0, x1)], m), .3, 2, 30)
    P += [half(35.8, 37.6, x-w, x+w, 'frame') for x, w in ((-104, 2.2), (-72, 2.2), (-26, 2.2), (26, 2.2), (72, 2.2), (104, 2.2))]+[ring_x(0, .6, 35.6, 37.7, *sorted((s*139.6, s*145.6)), 'frame', .4) for s in (-1, 1)]
    for s in (-1, 1):
        P += [H(ccw([(-138, s*3.2-1.1), (138, s*3.2-1.1), (138, s*3.2+1.1), (-138, s*3.2+1.1)]), 36, 37.9, 'frame', .25)]+[bolt((x, 0, 37), Z, 1.0, .6) for x in (s*20, s*88)]
        end = [bevel(turned([(.01, 144), (31.4, 144), (33, 146), (36.2, 146), (36.2, 148), (34, 150.4), (31.6, 158.6), (29.6, 161), (25, 161), (24, 159.4), (17, 159.4), (16, 161), (.01, 161)], 'paint', 96), .3, 3, 25), ring(9, 12, 160.6, 161.8, 'frame', .3, 64), disc((0, 0, 160.6), Z, 6, 1.0, 'steel', .3, 40)]+[bolt((20.4*math.cos(a), 20.4*math.sin(a), 159.4), Z, 1.3, .9) for a in round_(12)]+[moved([H(rr(33.4, -2.2, 37.0, 2.2, .5), 147, 154, 'frame', .3)], R_(a, 4, 'Z'))[0] for a in round_(10, .3)]
        end += [bevel(turned([(.01, 128), (11, 128), (12, 129), (12, 134), (20, 138), (20, 144.4), (.01, 144.4)], 'frame', 72), .3, 3)]; end = moved(end, T_((0, 0, .6)) @ AX); P += moved(end, R_(math.pi, 4, 'Z')) if s < 0 else end
    P += [bevel(cyl('core', (-130, 0, .6), OX, 4.6, 260, 40, 'lamp'), .1, 1)]+[ring_x(0, .6, 4.4, 7, x-1, x+1, 'steel') for x in (-90, -45, 0, 45, 90)]
    # slots on the cover, cooling ribs along the sides
    for x in (-88, -49, 0, 49, 88):
        for s in (-1, 1): P += moved([H(rr(x-9, -1.1, x+9, 1.1, 1), 35.9, 36.8, 'dark', .1), H(rr(x-10.4, -2.3, x+10.4, 2.3, 1.6), 35.6, 36.6, 'frame', .15)], T_((0, 0, .6)) @ R_(s*.42, 4, 'X'))+moved([H(rr(x-12, -4, x+12, 4, 1.4), 35.4, 37.1, 'paint', .3)], T_((0, 0, .6)) @ R_(s*1.0, 4, 'X'))
    return join('enprotube', P)
def enpro_glass(): return tube_quads('textures/sfx/enprotubeglass', 30.4, -144.3, 144.3, 48, lambda u, v: (u, .08+.84*v), .6)
ETUBE = [([(37*math.cos(a), .6+37*math.sin(a)) for a in round_(8, .39)], -161, 161)]

# ---- CPU complex: small box monitor, screen towards -y ----
def box_monitor():
    b = F(rr(-8.3, -7.6, 8.3, 7.2, .7), -10.4, 13, 'frame', 0); P = [bevel(b, .3, 3, 30)]; z = F(rr(-8.5, -7.8, 8.5, 7.4, .8), -12.2, -9.6, 'paint', 0); cut(z, F(rr(-7.1, -6.1, 7.1, 4.3, .5), -20, -11.2, 'dark', 0)); P += [bevel(z, .2, 3, 30), F(rr(-7.0, -6.0, 7.0, 4.2, .4), -11.35, -11.0, 'screen', .04, 1)]
    P += [W(ccw([(-13.4, 5.0), (-13.0, 4.4), (-10, 4.4), (-10, 7.4), (-12.2, 7.4)]), -7.4, 7.4, 'paint', .2, 3)]+[W(ccw([(-12.9, 4.6), (-12.3, 2.5), (-10, 2.5), (-10, 7.0), (-12.3, 7.0)]), *sorted((s*7.0, s*8.6)), 'paint', .2, 3) for s in (-1, 1)]+[F(rr(4.4, -7.3, 6.6, -6.7, .2), -12.4, -12.1, 'steel', .05, 1), disc((-6.6, -12.1, -7.0), (0, -1, 0), .35, .3, 'accent', .06, 16)]
    for s in (-1, 1):
        pl = W(rr(-3, -5.4, 9, 1.8, .8), *sorted((s*8.1, s*8.6)), 'paint', 0); cut(pl, *[W(rr(y, z0, y+4.4, z0+1.7, .3), *sorted((s*8.35, s*20)), 'dark', 0) for y in (-2, 3.6) for z0 in (-4.2, -1)]); P += [bevel(pl, .12, 2, 30)]+[W(rr(y+.5, z0+.4, y+3.9, z0+1.3, .2), *sorted((s*8.3, s*8.5)), 'steel', .05, 1) for y in (-2, 3.6) for z0 in (-4.2, -1)]+[W(rr(y, 3.6, y+.7, 6.2, .2), *sorted((s*8.1, s*8.5)), 'dark', .05, 1) for y in [-7+k*1.5 for k in range(12)]]+[bolt((s*8.3, y, z), (s, 0, 0), .3, .2) for y in (-8.6, 11.6) for z in (-6.4, 6)]
    P += [F(rr(-6.6, 4.4, 6.6, 6.0, .4), 12.9, 13.2, 'dark', .08), F(rr(-6.2, 4.8, 6.2, 5.6, .3), 13.0, 13.3, 'steel', .06, 1)]+[F(rr(-7, z, 7, z+.8, .3), 12.8, 13.3, 'frame', .1) for z in (-4.6, -2.6, -.6, 1.4)]+[disc((x, 12.9, -6.2), (0, 1, 0), .7, .5, 'steel', .1, 20) for x in (-3.6, -1.2, 1.2, 3.6)]
    return join('boxmon', P)
def monitor_gui(): yield ('textures/common/entitygui', (-6.8, -11.55, -5.8), (6.8, -11.55, -5.8), (6.8, -11.55, 4), (-6.8, -11.55, 4), ((0, 0), (1, 0), (1, 1), (0, 1)))
BOXMON = [((-8.4, -12.2, -7.8), (8.4, 13.2, 7.4))]

# ---- caves: riveted steel frame that holds the tunnel, 128 wide ----
def cave_frame_():
    P = []; b = [(32, 100), (54, 100), (64, 68), (64, -60), (54, -92), (32, -92), (32, -84), (46.6, -83), (56, -60), (56, 68), (46.6, 91), (32, 92)]
    for s in (-1, 1):
        S = lambda q: ccw([(s*x, z) for x, z in q]); o = F(S(b), -8, 8, 'paint', 0); web = [(57.8, 66), (62.2, 66), (62.2, -58), (57.8, -58)]
        cut(o, F(S(web), -20, -2.2, 'dark', 0), F(S(web), 2.2, 20, 'dark', 0)); P.append(bevel(o, .35, 3, 30))
        P += [F(S([(56.6, z), (63.4, z), (63.4, z+2), (56.6, z+2)]), -7.4, 7.4, 'paint', .25) for z in (-34, -10, 14, 40)]+[bolt((s*60, y*2.3, z+d), (0, y, 0), 1.0, .8) for y in (-1, 1) for z in (-34, -10, 14, 40) for d in (-3, 5)]
        P += [F(S([(33.4, 93), (52.6, 93), (52.6, 99), (33.4, 99)]), -9, 9, 'frame', .3), F(S([(33.4, -91), (52.6, -91), (52.6, -85), (33.4, -85)]), -9, 9, 'frame', .3)]+[bolt((s*x, y*9, z), (0, y, 0), 1.1, .8) for y in (-1, 1) for x in (36, 43, 50) for z in (96, -88)]+[F(S([(53, 92), (64.8, 70), (64.8, 58), (54.8, 58), (54.8, 68), (45.6, 90)]), y*8-.6, y*8+.6, 'frame', .25) for y in (-1, 1)]+[F(S([(53, -84), (64.8, -62), (64.8, -50), (54.8, -50), (54.8, -60), (45.6, -82)]), y*8-.6, y*8+.6, 'frame', .25) for y in (-1, 1)]+[bolt((s*x, y*8.6, z), (0, y, 0), .9, .7) for y in (-1, 1) for x, z in ((60.4, 61), (60.4, 71), (55, 82), (60.4, -53), (60.4, -63), (55, -74))]
        P += [F(S([(36, 77.6), (39.6, 77.6), (47.4, 88.6), (44, 92), (34, 92), (31.6, 84.6)]), -2.6, 2.6, 'frame', .3)]+[bolt((s*x, y*2.6, z), (0, y, 0), .8, .6) for y in (-1, 1) for x, z in ((37.6, 81), (42.4, 88), (35.6, 88))]
    P += [F([(-39, 84.2), (39, 84.2), (39, 85.6), (-39, 85.6)], -3, 3, 'paint', .2), F([(-39, 88.6), (39, 88.6), (39, 90), (-39, 90)], -3, 3, 'paint', .2), F([(-39, 85), (39, 85), (39, 89), (-39, 89)], -.5, .5, 'paint', .1)]+[F(ccw([(x-.4, 85.4), (x+.4, 85.4), (x+.4, 88.8), (x-.4, 88.8)]), -2.6, 2.6, 'paint', .1, 1) for x in (-24, -12, 0, 12, 24)]
    return join('caveframe', P)
CAVEFRAME = [('slab', [(s*x, z) for x, z in q], -8, 8) for s in (-1, 1) for q in ([(56, -60), (64, -60), (64, 68), (56, 68)], [(56, 68), (64, 68), (54, 100), (46, 90)], [(64, -60), (56, -60), (46, -82), (54, -92)], [(32, 92), (47, 91), (54, 100), (32, 100)], [(32, -92), (54, -92), (47, -84), (32, -84)])]+[((-46, -2, 84), (46, 2, 90))]

# ---- work lamp: two floodlights on a tripod, light goes to -x ----
def work_lamp():
    P = [bevel(cyl('pole', (0, 0, 11), Z, 1.15, 26, 28, 'paint'), .1, 1), bevel(cyl('pole2', (0, 0, 30), Z, .85, 24, 24, 'paint'), .08, 1), bevel(cyl('clamp', (0, 0, 35.4), Z, 1.7, 3, 32, 'frame'), .2, 2), bevel(cyl('foot', (0, 0, 10.6), Z, 2.0, 3.2, 32, 'frame'), .25, 2), bevel(cyl('slide', (0, 0, 21.8), Z, 1.7, 2.4, 32, 'frame'), .2, 2), bevel(cyl('head', (0, 0, 51.6), Z, 1.8, 4.2, 32, 'frame'), .25, 2), cyl('knob', (1.4, 0, 36.9), OX, .35, 2.2, 12, 'steel'), disc((3.2, 0, 36.9), OX, 1.0, .6, 'rubber', .12, 10), bevel(cyl('bar', (0, -16.4, 54), Y, 1.0, 32.8, 28, 'steel'), .1, 1)]
    for a, l in ((0, 33.), (math.atan2(28.4, -16.4), 32.8), (math.atan2(-28.4, -16.4), 32.8)):
        leg = [rod([(1.2, 0, 12.4), (l-2.2, 0, 1.5)], .8, 'paint', 20), rod([(1.3, 0, 23), (18.2, 0, 6.3)], .32, 'paint', 12), bevel(cyl('lug', (18.2, -1.1, 6.2), Y, .8, 2.2, 20, 'frame'), .1, 2), bevel(cyl('lug', (1.6, -.7, 23), Y, .7, 1.4, 20, 'frame'), .1, 2), bevel(cyl('lug', (1.8, -.9, 12.1), Y, 1.0, 1.8, 20, 'frame'), .1, 2), bevel(cyl('pad', (l-1.9, 0, 0), Z, 1.8, 1.0, 28, 'rubber'), .25, 2), rod([(l-6.4, 0, 3.3), (l-2.0, 0, 1.3)], 1.05, 'rubber', 18)]; P += moved(leg, R_(a, 4, 'Z'))
    for s in (-1, 1):
        y = s*14; box = loft('lamp', [[(x, y+u*h, 60+v*g) for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1))] for x, h, g in ((-2.2, 8, 4), (.6, 7.4, 3.6), (2.2, 6, 2.2))], 'paint'); cut(box, loft('c', [[(x, y+u*h, 60+v*g) for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1))] for x, h, g in ((-5, 7.4, 3.4), (-.8, 6.6, 2.8))], 'dark')); P += [bevel(box, .3, 3, 25), W(rr(y-7.1, 56.9, y+7.1, 63.1, .4), -1.6, -1.2, 'lamp', .05, 1)]
        P += [W(rr(y-5+k*2-.25, 57.4, y-5+k*2+.25, 62.6, .1), 1.4, 2.9, 'frame', .06, 1) for k in range(6)]+[W(rr(y-8.1, z, y+8.1, z+.5, .2), -2.7, -1.9, 'frame', .08) for z in (55.8, 63.7)]+[W(rr(y+u-.25, 55.9, y+u+.25, 64.1, .1), -2.7, -1.9, 'frame', .08) for u in (-8, 8)]
        P += [rod([(-2.4, y+u, 56), (-3.3, y+u, 57.4), (-3.3, y+u, 62.6), (-2.4, y+u, 64)], .13, 'steel', 8) for u in (-6, -4, -2, 0, 2, 4, 6)]+[rod([(-2.4, y-8, z), (-3.3, y-7, z), (-3.3, y+7, z), (-2.4, y+8, z)], .13, 'steel', 8) for z in (58, 60, 62)]
        P += [F(rr(-1.6, 53.0, 1.6, 57, .5), y-.6, y+.6, 'frame', .15), bevel(cyl('clip', (0, y-1.2, 54), Y, 1.6, 2.4, 28, 'frame'), .2, 2), disc((0, y+s*1.1, 54), (0, s, 0), .9, .8, 'steel', .1, 8), tube('wire', [(2, y, 58), (3.2, y-s*2, 56), (2.4, y-s*6, 53.4), (1.4, s*2, 51), (1.3, 0, 46)], .28, 'rubber', .5, 10)]
    return join('worklamp', P)
WORKLAMP = [((-3, -22, 55.8), (2.4, 22, 64)), ((-1.6, -1.6, 0), (1.6, 1.6, 56)), ('slab', [(-1, 13), (1, 13), (32, 2), (32, 0), (28, 0)], -1.2, 1.2)]
