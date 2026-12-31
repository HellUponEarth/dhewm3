# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""What was still old in Mars City and Mars City Underground: hangar railings, crane, robot arm under the city, desk lamp,
plastic bins, transport case, key card, lunch bag, a strip lamp and the stand's key strip."""
from welder import *
from depot import smooth

# --- railings of the hangar stairs: welded tube loops on posts, all in the level's own place ----------------------------------------
def fillet(p, R, closed=False, n=5):
    """points along p with the corners rounded"""
    p = [Vector(a) for a in p]; out = []; m = len(p)
    for i in range(m):
        if not closed and i in (0, m-1): out.append(p[i]); continue
        a, b, c = p[i-1], p[i], p[(i+1) % m]; u, v = (a-b), (c-b); r = min(R, u.length*.45, v.length*.45); s, e = b+u.normalized()*r, b+v.normalized()*r
        out += [(1-t)**2*s+2*t*(1-t)*b+t*t*e for t in (k/n for k in range(n+1))]
    return out
def sweep(pts, r, mat='paint', closed=False, n=16):
    """round tube along points; a closed one has no caps"""
    p = [Vector(a) for a in pts]; m = len(p); rings = []; T = [((p[(i+1) % m] if closed or i < m-1 else p[i])-(p[i-1] if closed or i else p[i])).normalized() for i in range(m)]
    up = Vector((0, 0, 1)) if abs(T[0].z) < .9 else Vector((1, 0, 0)); u = (up-T[0]*up.dot(T[0])).normalized()
    for i in range(m):
        u = (u-T[i]*u.dot(T[i])).normalized(); v = T[i].cross(u); rings.append([p[i]+u*r*math.cos(a)+v*r*math.sin(a) for a in round_(n)])
    if closed:   # the frame turns a little on its way round: match the last ring to the first by the nearest point
        k = min(range(n), key=lambda k: (rings[-1][k]-rings[0][0]).length); q = rings[0][-k:]+rings[0][:-k] if k else rings[0]; o = loft('tube', rings+[q], mat, False)
    else: o = loft('tube', rings, mat)
    return o
def near(a, b, c, d):
    """nearest points of the segments ab and cd"""
    from mathutils.geometry import intersect_line_line
    r = intersect_line_line(a, b, c, d)
    if not r: return None
    p, q = r; s, t = (p-a).dot(b-a)/(b-a).length_squared, (q-c).dot(d-c)/(d-c).length_squared
    return (p, q) if -.02 < s < 1.02 and -.02 < t < 1.02 and (p-q).length < 1.6 else None
def rail(loop, posts, feet=True):
    """one welded loop and its posts, whose first point stands on the floor"""
    L = [Vector(p) for p in loop]; P = [sweep(fillet(L, 3.6, True), 1, closed=True)]
    for q in posts:
        q = [Vector(p) for p in q]; P.append(sweep(fillet(q, 2) if len(q) > 2 else q, .96))
        f = q[0]; up = Vector((0, 0, 1)); P += [lathe([(.01, -.1), (2.7, -.1), (2.7, .35), (2.5, .55), (.01, .55)], tuple(f), Z, 'frame', .12, 32), lathe([(.9, .5), (1.55, .5), (1.25, 1), (.98, 1.5), (.9, 1.5)], tuple(f), Z, 'paint', .08, 24)]+[bolt((f.x+2*math.cos(a), f.y+2*math.sin(a), f.z+.55), Z, .3, .26) for a in round_(4, math.pi/4)]
        for a, b in zip(q, q[1:]):
            for c, d in zip(L, L[1:]+L[:1]):
                h = near(a, b, c, d)
                if h: ax = (d-c).normalized(); P += [lathe([(.9, -1.7), (1.16, -1.7), (1.34, -1.4), (1.34, 1.4), (1.16, 1.7), (.9, 1.7)], tuple(h[1]), tuple(ax), 'frame', .06, 24)]
    # weld seams a little before each bend
    for i, b in enumerate(L):
        for o in (L[i-1], L[(i+1) % len(L)]):
            u = o-b
            if u.length > 16: P.append(lathe([(.9, -.22), (1.06, -.22), (1.16, 0), (1.06, .22), (.9, .22)], tuple(b+u.normalized()*4.6), tuple(u.normalized()), 'steel', .03, 20))
    return P
R1 = [(573, -147, 231), (590, -130, 231), (590, 96, 227), (574, 113, 227), (574, 237, 231), (638, 237, 231), (638, 237, 207), (574, 237, 207), (574, 113, 207), (590, 96, 207), (590, -130, 207), (573, -147, 207), (449, -147, 207), (432, -130, 207), (427.2, -100.3, 207), (422.2, -100.6, 230), (428, -130, 231), (445, -147, 231)]
def rails1(): return join('rails1', rail(R1, [((608, 237, 192), (608, 237, 231)), ((574, 179, 192), (574, 179, 229.2)), ((590, 47, 192), (590, 47, 227.8)), ((582.1, 104.4, 192), (582.1, 104.4, 227)), ((590, -81, 192), (590, -81, 230.2)), ((512, -147, 192), (512, -147, 231)), ((434, -113, 192), (429.3, -113.1, 207), (424.9, -113.3, 230.4))]))
def rails2(): return join('rails2', rail([(214.2, 213.5, 208), (215.9, 213.5, 232), (218.5, 151, 294.9), (216.4, 91.9, 295), (214.6, 92, 271), (216.7, 150.6, 270.9)], [((214, 111, 256), (217.1, 110.9, 294.9)), ((214.1, 179, 224), (217.4, 178.9, 266.4))]))
def rails3(): return join('rails3', rail([(154, 213.5, 207.6), (154, 213.5, 232), (154, 150.6, 295), (154, 141, 295), (56, 144.8, 295), (-33, 143.7, 295), (-33, 142, 271), (154, 141, 271), (154, 150.6, 271)], [((-2, 141, 256), (-2, 143.7, 294.9)), ((56, 141, 256), (56, 142.3, 274.9), (56, 144.8, 295)), ((114, 141, 256), (114, 143, 294.9)), ((154, 179, 224), (154, 179, 266.5))]))
def rails4(): return join('rails4', rail([(124.4, 179.4, 202.5), (127.9, 270.6, 206.8), (127.8, 490, 206.8), (123.9, 490, 230.5), (117.6, 260.9, 229.5), (117.9, 176.9, 224)], [((130, 241.9, 192), (126.6, 241.4, 205.4), (117.7, 240.4, 228.1)), ((130, 303, 192), (127.6, 303, 206.9), (118.8, 303, 229.6)), ((130, 367, 192), (123.9, 367, 230.5)), ((130, 431, 192), (123.9, 431, 230.5))]))
def rails6(): return join('rails6', rail([(154, 136.2, 295), (56, 140.4, 295), (-91, 138.9, 295), (-91, 140.2, 271), (154, 139, 271)], [((-2, 141, 256), (-2, 138.9, 294.9)), ((56, 141, 256), (56, 139.9, 274.9), (56, 140.4, 295)), ((114, 141, 256), (114, 138.2, 294.9)), ((-60, 141, 256), (-60, 138.9, 294.9))]))
# the fifth one carries a lamp on a mast
_u = Vector((-114.3+152.2, 97-139.05, 24)).normalized(); _v = Vector((2.4, 2.1, 0)); _v = (_v-_u*_v.dot(_u)).normalized(); _w = _u.cross(_v)
if _w.z < 0: _w = -_w; _v = -_v
LAMPF = Matrix(((_u.x, _v.x, _w.x, -133.25), (_u.y, _v.y, _w.y, 118.02), (_u.z, _v.z, _w.z, 450.7), (0, 0, 0, 1)))   # x along the lamp, uphill; z away from its light
def rails5():
    a = [(-168.6, 73.4, 353.5), (-113.2, 81, 328.3), (-33, 81, 292.7), (-43, 81, 270.6), (-123.7, 83.1, 306.8), (-180, 75.4, 332.1)]; b = [(-44, 142.8, 270.6), (-33.4, 145.7, 292.4), (-108.5, 149.4, 325.3), (-152.8, 148.7, 345), (-169.2, 145.8, 353.2), (-180, 142.7, 331.6)]
    P = rail(a, [((-77.3, 81, 269.7), (-61.4, 81, 305.3)), ((-157.8, 80.6, 305.6), (-141.7, 77.1, 341))])+rail(b, [((-77.4, 141, 269.5), (-61.6, 145.7, 304.9)), ((-157.8, 140.9, 305.3), (-148, 143.9, 327.3), (-142.1, 148.9, 340.3))])
    m = [(-159.6, 147.4, 348.1), (-159.7, 147.4, 380.6), (-158.1, 145.7, 410), (-154.8, 141.9, 438.4), (-152.6, 139.5, 441.6)]; P += [sweep(smooth(m, 24), 1.2), lathe([(1, -1.6), (2.2, -1.6), (2.2, 1), (1.5, 2.2), (1, 2.2)], m[0], Z, 'frame', .15, 32)]+[lathe([(1, -.8), (1.7, -.8), (1.7, .8), (1, .8)], p, Z, 'dark', .1, 24) for p in ((-159.7, 147.4, 380.6), (-158.1, 145.7, 410))]
    for d in (0, .5): P += [sweep(smooth([(-154.4+d, 141.4+d, 441), (-159+d, 146.4+d, 437), (-160.8+d, 148.2+d, 432), (-158.8+d, 146.2+d, 420), (-159.4+d, 146.8+d, 407)], 28), .3, 'rubber', n=8), sweep(smooth([(-160.6+d, 148+d, 384), (-161.4+d, 149+d, 373), (-164.6+d, 152.6+d, 360), (-165+d, 153+d, 355), (-159.8+d, 147.4+d, 349)], 28), .3, 'rubber', n=8)]
    q = [(-3.4, 2.2), (-1.8, -.3), (1.8, -.3), (3.4, 2.2), (2.7, 4.4), (-2.7, 4.4)]; ends = lambda x, k: [(x, y*k, 2+(z-2)*k) for y, z in ccw(q)]; h = loft('case', [ends(-31, .92), ends(-30.4, 1), ends(30.4, 1), ends(31, .92)], 'dark'); L = [bevel(h, .2, 3, 25)]
    L += [H(rr(-26, -1.8, 26, 1.8, .6), 4.2, 4.9, 'dark', .15)]+[H(rr(x, -1.4, x+1.4, 1.4, .4), 4.7, 5.6, 'frame', .12) for x in range(-24, 24, 3)]+[bolt((x, y, 4.4), Z, .3, .25) for x in (-28.6, 28.6) for y in (-1.7, 1.7)]
    for s in (-1, 1):   # reflector wings on both sides, with a rolled edge
        w = [(2.6, .3), (4.4, .9), (6.8, 2.9), (6.55, 3.15), (4.2, 1.2), (2.5, .7)]; o = W(ccw([(s*y, z) for y, z in w]), -30, 30, 'frame', 0); L += [o, sweep([(-30, s*6.7, 3), (30, s*6.7, 3)], .28, 'frame', n=10)]+[W(ccw([(s*y, z) for y, z in ((2.8, .8), (4.2, 1.2), (6.2, 2.9), (3, 3))]), x-.2, x+.2, 'frame', .05) for x in (-29, -10, 10, 29)]
    L += [B(-31, -2.3, -.5, -29.9, 2.3, .4, 'frame', .15), B(29.9, -2.3, -.5, 31, 2.3, .4, 'frame', .15)]+[B(-30.4, min(s*1.85, s*2.4), -.55, 30.4, max(s*1.85, s*2.4), .2, 'frame', .12) for s in (-1, 1)]
    return join('rails5', P+moved(flat(L), LAMPF))
def lamp5():
    p = [LAMPF @ Vector((x, y, -.42)) for x, y in ((-29.8, 1.8), (29.8, 1.8), (29.8, -1.8), (-29.8, -1.8))]; yield ('textures/base_light/striplight3', *[tuple(a) for a in p], ((1, 1), (0, 1), (0, 0), (1, 0)))
def fence_solid(path):
    """collision of a railing: thin upright plates along (x, y, z of the lower rail, z of the upper rail), stepped where it slopes"""
    out = []
    for a, b in zip(path, path[1:]):
        a, b = np.array(a, 'f8'), np.array(b, 'f8'); d = (b-a)[:2]; L = np.hypot(*d); nx, ny = -d[1]/L, d[0]/L; k = max(1, int(abs(b[2]-a[2])/9))
        for i in range(k): p, q = a+(b-a)*i/k, a+(b-a)*(i+1)/k; out.append(('column', ccw([(p[0]-nx, p[1]-ny), (q[0]-nx, q[1]-ny), (q[0]+nx, q[1]+ny), (p[0]+nx, p[1]+ny)]), min(p[2], q[2])-1, max(p[3], q[3])+1))
    return out
RS1 = fence_solid([(638, 237, 207, 231), (574, 237, 207, 231), (574, 113, 207, 227), (590, 96, 207, 227), (590, -130, 207, 231), (573, -147, 207, 231), (446, -147, 207, 231), (430, -130, 207, 231), (424.6, -100.5, 207, 230)])
RS2 = fence_solid([(216, 92, 271, 295), (217.6, 150.6, 271, 295), (215, 213.5, 208, 232)])
RS3 = fence_solid([(-33, 142.8, 271, 295), (56, 143, 271, 295), (154, 141, 271, 295), (154, 150.6, 271, 295), (154, 213.5, 208, 232)])
RS4 = fence_solid([(121.4, 177, 202.5, 223), (122.6, 261, 206, 229.5), (125.8, 490, 206.8, 230.5)])
RS5 = fence_solid([(-173, 74.4, 331, 351.6), (-37, 81, 271.6, 292.7)])+fence_solid([(-175, 144.2, 331, 351), (-108.5, 147, 301, 325), (-38, 144.5, 271, 292.5)])+[((-161, 139, 340), (-152, 149, 442))]
RS6 = fence_solid([(-91, 139.5, 271, 295), (56, 140, 271, 295), (154, 137.6, 271, 295)])

# --- robot arm in the shaft under Mars City -----------------------------------------------------------------------------------------
def arm_base():
    side = [(-24, -1.6), (-14, -6.1), (-14, -16.3), (-9.4, -21), (9.4, -21), (14, -16.3), (14, -6.1), (24, -1.6), (24, 19), (22, 21), (-22, 21), (-24, 19)]; b = F(ccw(side), -14, 14, 'paint', 0); cut(b, B(-40, -8, 5, 40, 8, 40, 'dark', 0), B(-5.9, -5.5, -40, 5.9, 4.2, -4.9, 'dark', 0), B(-5.9, 0, -40, 5.9, 40, 2.4, 'dark', 0)); P = [bevel(b, .6, 3, 25)]
    for s in (-1, 1): P += [F(rr(-20.6, 5, 20.6, 18.4, 2), *sorted((s*13.6, s*15)), 'frame', .35), F(rr(-18.4, 7, 18.4, 16.4, 1.4), *sorted((s*14.6, s*15.6)), 'paint', .25)]+[bolt((x, s*14, z), (0, s, 0), .8, .5) for x, z in ((-21.6, 1.4), (21.6, 1.4), (-11.8, -14.8), (11.8, -14.8))]+[bolt((x, s*15.6, z), (0, s, 0), .6, .4, 'steel', 'socket') for x in (-17, 17) for z in (8.4, 15)]
    P += [F(rr(-10.6, -13, 11.6, -5, .8), -14.6, -13.6, 'dark', .2)]+[F(ccw([(x, -12.2), (x+2.6, -12.2), (x+5.6, -5.8), (x+3, -5.8)]), -15, -14, 'accent', .15) for x in (-9.6, -4.8, 0, 4.8)]
    P += both_x([W(rr(-9, -15, 9, -8.4, 2), 13.6, 15, 'dark', .3), disc((14.6, -6, -11.7), OX, 2.2, .9, 'frame', .2, 32), disc((14.6, 6, -11.7), OX, 2.2, .9, 'frame', .2, 32), W(rr(-2.4, -13.4, 2.4, -10, .6), 14.6, 15.6, 'steel', .2)]+[B(23.4, min(s*9, s*13), 6, 24.8, max(s*9, s*13), 18, 'frame', .3) for s in (-1, 1)]+[bolt((24.8, s*11, z), OX, .6, .4) for s in (-1, 1) for z in (8, 16)])
    P += [disc((-7.4, 0, -9), OX, 2.2, 14.8, 'steel', .15, 32), B(-20, -7.4, 4.6, 20, -6, 6, 'steel', .2), B(-20, 6, 4.6, 20, 7.4, 6, 'steel', .2)]+[B(x, -8.2, 4.4, x+2, 8.2, 5.8, 'dark', .3) for x in range(-20, 20, 5)]
    return join('armbase', flat(P))
ABASE = [((-24, -14, -4), (24, 14, 5)), ((-24, -14, 5), (24, -8, 21)), ((-24, 8, 5), (24, 14, 21)), ((-14, -14, -21), (14, -5.5, -4)), ((-14, 5, -21), (14, 14, -4))]
def arm_arm():
    """hangs down 52, wide elbow housing at its end; motor and hose run along the back (+y)"""
    beam = B(-4.3, -5, -56, 4.3, 5.5, 0, 'paint', 0); cut(beam, B(-3, -5.6, -48, 3, -4, -27, 'dark', 0)); P = [bevel(beam, .5, 3, 25), B(-3.2, -4.6, -48.4, 3.2, -4.1, -26.6, 'dark', .1)]+[B(-2.6, -4.9, z, 2.6, -4.3, z+1, 'steel', .15) for z in range(-47, -28, 3)]
    m = [(4.6, -14.5), (18, -27.1), (18, -63.9), (12.5, -69.7), (4.6, -69.7)]; o = loft('motor', [[(x, y, z) for y, z in ccw(q)] for x, q in ((-4.1, inset(ccw(m), .7)), (-3.4, ccw(m)), (3.4, ccw(m)), (4.1, inset(ccw(m), .7)))], 'dark'); P.append(bevel(o, .4, 3, 25))
    P += both_x([W(rr(7.4, -48, 16, -30, 1.4), 3.7, 4.6, 'frame', .3), W(rr(8.8, -46, 14.6, -40, .8), 4.3, 5, 'dark', .2)]+[W(rr(9, z, 14.4, z+1, .4), 4.3, 5.1, 'dark', .15) for z in (-37.6, -35.4, -33.2)]+[disc((3.9, 6.6, -20), OX, 3, .9, 'frame', .25, 40), disc((4.6, 6.6, -20), OX, 1.6, .6, 'steel', .15, 6)]+[bolt((4.5, y, z), OX, .5, .3) for y, z in ((8.6, -31.4), (14.8, -31.4), (8.6, -46.8), (14.8, -46.8))]+[bolt((4.3, y, z), OX, .5, .3, 'steel', 'socket') for y in (-3.2, 3.4) for z in (-2, -12)]+[W(ccw([(-3, z), (-1.4, z), (3, z+4.6), (1.4, z+4.6)]), 4, 4.8, 'dark', .12) for z in (-17, -28)])
    hub = [(-11.5, -72), (-11.5, -56), (-7.5, -52), (8.5, -52), (12.5, -56), (12.5, -72), (8.5, -76), (-7.5, -76)]; P += [W(ccw(hub), -6.5, 6.5, 'paint', .7)]+both_x([W(inset(ccw(hub), 2.4), 6, 7.2, 'frame', .35), W(rr(-7.6, -71, 8.6, -57, 3), 6.9, 7.8, 'dark', .3), lathe([(.01, 7.4), (3.4, 7.4), (3.4, 8.6), (2.8, 9.2), (.01, 9.2)], (0, .5, -64), OX, 'steel', .2, 48), lathe([(.01, 9), (1.3, 9), (1.3, 9.8), (.01, 9.8)], (0, .5, -64), OX, 'dark', .15, 6)]+[bolt((7.8, .5+5.6*math.cos(a), -64+5.6*math.sin(a)), OX, .55, .35) for a in round_(6, .3)]+[W(rr(-10.6, z, -8.6, z+4, .5), 6.9, 7.8, 'steel', .2) for z in (-70, -62)]+[W(rr(9.6, z, 11.6, z+4, .5), 6.9, 7.8, 'steel', .2) for z in (-70, -62)])
    P += [B(-4.4, -12.2, -71, 4.4, -11, -57, 'dark', .35), B(-3.2, -12.9, -69, 3.2, -11.8, -59, 'accent', .25), H(rr(-5, -6, 5, 7, 1.4), -76.9, -75.6, 'dark', .3), B(-3.4, 17.6, -62, 3.4, 18.8, -30, 'frame', .35)]+[B(-2.6, 18.4, z, 2.6, 19.4, z+1.2, 'dark', .2) for z in range(-60, -32, 4)]
    P += [sweep(smooth([(s*2.4, 5, -4), (s*2.6, 8, -8), (s*2.4, 13, -15), (s*2.2, 17, -24)], 24), .75, 'rubber', n=12) for s in (-1, 1)]+[disc((0, 0, -1), Z, 3, 2.4, 'steel', .25, 40)]
    return join('armarm', flat(P))
AARM = [((-4.3, -5, -54), (4.3, 5.5, 0)), ((-4.3, 5.5, -68), (4.3, 18, -20)), ((-6.5, -11.5, -76), (6.5, 12.5, -52))]
def arm_hand():
    base = [(-24, -31.5), (-16, -39.5), (16, -39.5), (24, -31.5), (24, -16), (16, -8), (-16, -8), (-24, -16)]; c = (0, -24, 0); P = [H(ccw(base), -64, -58, 'dark', .6), H(inset(ccw(base), 2.6), -64.8, -63.4, 'frame', .3)]
    P += [lathe([(.01, -58.6), (15, -58.6), (15, -45.4), (12.4, -40), (.01, -40)], c, Z, 'paint', .5, 96), lathe([(15, -57), (15.9, -57), (15.9, -54.6), (15, -54.6)], c, Z, 'frame', .2, 96), lathe([(15, -47.4), (15.7, -47.4), (15.7, -46), (15, -46)], c, Z, 'frame', .2, 96), lathe([(.01, -40.6), (11, -40.6), (11, -39), (10, -38.4), (.01, -38.4)], c, Z, 'dark', .3, 96), lathe([(5, -38.8), (8, -38.8), (8, -37.6), (5, -37.6)], c, Z, 'steel', .25, 64)]+[bolt((9.4*math.cos(a), -24+9.4*math.sin(a), -38.4), Z, .5, .35) for a in round_(10)]
    P += polar_at([B(14.6, -1.2, -54, 16.4, 1.2, -48, 'dark', .3)], (0, -24, 0), [-120, -90, -60, 120, 60])
    S = [H(rr(13, -31.5, 24, -16.5, 2), -58.4, -45, 'paint', .5, 3), W(rr(-30, -56.4, -18, -47, 1), 23.6, 24.6, 'dark', .2), H(rr(16, -30, 22.4, -18, 1), -45.4, -44, 'dark', .25), B(17.6, -26, -44.6, 20.8, -22, -43, 'steel', .3)]+[W(ccw([(y, -56), (y+2, -56), (y+5, -47.4), (y+3, -47.4)]), 24.2, 25, 'accent', .12) for y in (-29.6, -25.6, -21.8)]+[bolt((x, y, -45), Z, .5, .3) for x in (15, 23) for y in (-30.6, -17.4)]+[bolt((s*20, y, -58), Z, .8, .5) for s in (1,) for y in (-34, -13.6)]
    P += both_x(flat(S))
    # upright arm with its joint
    up = [(-5.5, -64), (-5.5, -53.5+4), (-1, -42.5), (-1, -36), (-5.5, -31.5), (-5.5, -6), (5, -6), (5, -31), (1.6, -36), (5, -49.5), (5, -53.5), (-2, -64)]
    A = [(-8, -64), (-5.5, -64), (5, -53.5), (5, -49.5), (-1+1.6, -42.5), (.6, -36), (5, -31), (5, -6), (-5.5, -6), (-5.5, -31.5), (-12.7, -40), (-16, -40), (-16, -42), (-8, -46)]
    o = W(ccw(A), -4.3, 4.3, 'paint', 0); P += [bevel(o, .5, 3, 25)]+both_x([disc((3.9, -6, -40), OX, 4, 1.1, 'dark', .25, 48), disc((4.8, -6, -40), OX, 2, .7, 'steel', .2, 6), W(ccw([(-4.4, -58.6), (2.8, -52.4), (2.8, -50.4), (-1.6, -46.6), (-4.4, -48)]), 3.9, 5, 'dark', .3), W(rr(-3.6, -28, 3.2, -9, 1), 3.9, 4.8, 'frame', .25), disc((4.4, -.2, -12.4), OX, 1.4, .8, 'dark', .15, 24), disc((4.4, -.2, -24.4), OX, 1.4, .8, 'dark', .15, 24)]+[bolt((4.7, y, -18.4), OX, .45, .3) for y in (-2.4, 2)])
    P += [B(-3, -6.4, -28, 3, -5.2, -10, 'dark', .25)]+[B(-2.4, -6.9, z, 2.4, -6, z+.9, 'steel', .12) for z in range(-27, -11, 3)]+[sweep(smooth([(s*2.4, 4.4, -12), (s*2.6, 7.4, -20), (s*2.6, 7, -34), (s*2.4, 3, -44), (s*2.4, 4.6, -51)], 28), .6, 'rubber', n=10) for s in (-1, 1)]
    P += [F(ccw([(-3.4, -39), (3.4, -39), (3, -36.4), (-3, -36.4)]), -14.6, -8, 'dark', .2)]
    return join('armhand', flat(P))
AHAND = [((-24, -39.5, -64), (24, -8, -58)), ((-24, -34, -58), (24, -14, -44)), ((-4.3, -8, -64), (4.3, 5, -30)), ((-4.3, -5.5, -30), (4.3, 5, -6))]
def arm_fingers():
    f = []
    b = loft('finger', [[(x, y, z) for x, y in rr(16, -3.9, 20, 4.1, .7)] for z in (-41.4, 41.6)], 'dark'); cut(b, B(19.3, -2, -26, 22, 2.2, 26, 'dark', 0)); f += [bevel(b, .25, 3, 25), B(15.6, -4.3, -41.8, 20.4, 4.5, -31, 'paint', .4), B(15.6, -4.3, 31, 20.4, 4.5, 42, 'paint', .4), disc((19.6, .1, -25), Z, .8, 50, 'steel', .1, 20)]+[B(15.2, -3.4, z, 16.4, 3.6, z+2.2, 'rubber', .3) for z in np.arange(-29, 28, 4.1)]+[W(rr(-1.8, z, 2, z+1.6, .4), 19, 20.2, 'frame', .15) for z in (-20, -10, 0, 10, 20)]+[bolt((20.4, y, z), OX, .5, .3) for y in (-2.4, 2.6) for z in (-39.6, -33, 33, 39.8)]
    return join('armfingers', both_x(flat(f)))
AFING = [((16, -3.9, -41.4), (20, 4.1, 41.6)), ((-20, -3.9, -41.4), (-16, 4.1, 41.6))]

# --- small things -------------------------------------------------------------------------------------------------------------------
def desk_lamp():
    """23 wide shade on a slanting arm over a square foot, 22 high"""
    foot = loft('foot', [[(x*k, 3.2+(y)*k+d, z) for x, y in rr(-5.2, -5.2, 5.2, 5.2, .9)] for z, k, d in ((0, .98, 0), (.3, 1, 0), (1.1, 1, 0), (1.5, .95, 0), (2.6, .55, .5), (4, .28, 1.2), (5.4, .2, 1.8))], 'paint'); P = [bevel(foot, .12, 3, 25)]
    P += [disc((-1.6, 5.4, 5.2), OX, 1.15, 3.2, 'frame', .15, 32), disc((-2, 5.4, 5.2), OX, .5, 4, 'steel', .08, 6), H(rr(-3.6, -.8, -1, .9, .3), 1.5, 2.1, 'dark', .1), H(rr(-3.1, -.4, -2.2, .5, .2), 2, 2.4, 'accent', .08)]+[lathe([(.01, -.12), (.7, -.12), (.7, .1), (.01, .1)], (x, y, .02), Z, 'rubber', .04, 16) for x in (-4, 4) for y in (-1, 7.4)]
    a, b = Vector((0, 5.4, 5.2)), Vector((0, -3.2, 21)); u = (b-a).normalized(); n = u.cross(Vector((1, 0, 0)))
    P += [sweep([a+Vector((s*.85, 0, 0)), b+Vector((s*.85, 0, 0))], .32, 'steel', n=14) for s in (-1, 1)]+[sweep(smooth([a+n*.9+u*1.4, a+n*1.3+u*5, b+n*1.2-u*4, b+n*.7-u*1.4], 20), .18, 'rubber', n=8)]
    P += [bevel(loft('grip', [[a+u*t+Vector((x, 0, 0))+n*y for x, y in rr(-1.25, -.55, 1.25, .55, .3)] for t in (7.6, 9)], 'dark'), .1, 2, 25)]
    # shade: thin shell, open below, with a tube and two sockets inside
    prof = [(-12, 18.05), (-12, 18.9), (-9.6, 20.3), (-4.2, 20.3), (-3.4, 19.7), (-3.4, 18.05)]; sh = loft('shade', [[(x, y, z) for y, z in ccw(q)] for x, q in ((-11.5, inset(ccw(prof), .25)), (-11.2, ccw(prof)), (11.2, ccw(prof)), (11.5, inset(ccw(prof), .25)))], 'paint'); cut(sh, W(ccw([(-11.5, 17), (-11.5, 18.7), (-9.4, 19.9), (-4.3, 19.9), (-3.8, 19.5), (-3.8, 17)]), -11, 11, 'frame', 0)); P.append(bevel(sh, .08, 2, 25))
    P += [disc((-9.4, -7.4, 18.7), OX, .55, 18.8, 'lamp', .05, 24)]+[B(min(s*9.2, s*10.8), -8.5, 18, max(s*9.2, s*10.8), -6.3, 19.8, 'dark', .15) for s in (-1, 1)]+[H(rr(-9.6, -11, 9.6, -4.4, .4), 19.6, 19.85, 'frame', .05)]
    slope = Matrix.Translation((0, -10.8, 19.6)) @ Matrix.Rotation(math.atan2(1.4, 2.4), 4, 'X'); P += moved([H(rr(-8.4, -1, 8.4, 1, .5), -.1, .14, 'frame', .06)]+[H(rr(x, -.6, x+.5, .6, .2), .05, .26, 'dark', .04) for x in np.arange(-7.6, 7.6, 1.1)], slope)
    P += [B(-1.7, -4.7, 19.8, 1.7, -2.2, 21.2, 'frame', .2), disc((-2.1, -3.3, 20.9), OX, .75, 4.2, 'steel', .1, 24), disc((1.9, -3.3, 20.9), OX, 1, .8, 'dark', .1, 12)]+[H(rr(x, -5.6, x+2.6, -4.9, .2), 20.2, 20.45, 'dark', .05) for x in (-6.6, 4)]
    return join('desklamp', flat(P))
def desk_flare(): yield ('textures/sfx/flare', (8.1, -5.3, 18), (8.1, -10.1, 18), (-8.1, -10.1, 18), (-8.1, -5.3, 18), ((0, 0), (0, 1), (1, 1), (1, 0)))
DLAMP = [((-5.2, -2, 0), (5.2, 8.5, 4)), ((-11.5, -12, 18), (11.5, -2.4, 21))]   # a moveable: two boxes are the limit, the arm goes without

def tub(w, d, h, lid, r, g=1.0):
    """plastic tub with a clip-on lid: half sizes of the lid, height, height of the lid, corner radius"""
    k = g; ring = lambda a, b, z, q: [(x, y, z) for x, y in rr(-a, -b, a, b, q)]; z1 = h-lid; tw, td = w*.885, d*.885
    t = loft('tub', [ring(tw*.86, td*.84, .1*k, r), ring(tw*.89, td*.88, .5*k, r*1.1), ring(tw*.93, td*.93, z1*.18, r*1.15), ring(tw, td, z1+.2*k, r*1.2)], 'frame'); P = [bevel(t, .06*k, 2, 25)]
    P += [bevel(loft('rim', [ring(tw+.25*k, td+.25*k, z1-1.1*k, r*1.2), ring(tw+.5*k, td+.5*k, z1-.8*k, r*1.2), ring(tw+.5*k, td+.5*k, z1, r*1.2)], 'frame'), .06*k, 2, 25)]
    L = loft('lid', [ring(w-.15*k, d-.15*k, z1-.35*k, r), ring(w, d, z1, r), ring(w, d, h-.6*k, r), ring(w-.5*k, d-.5*k, h-.1*k, r), ring(w-1.5*k, d-1.5*k, h-.1*k, r*.9), ring(w-1.9*k, d-1.9*k, h-.5*k, r*.8), ring(w-3*k, d-3*k, h-.5*k, r*.6), ring(w-3.4*k, d-3.4*k, h-.15*k, r*.5)], 'paint'); P.append(bevel(L, .08*k, 2, 25))
    for s in (-1, 1): P += [B(-2.6*k, min(s*(d-.2*k), s*(d+.35*k)), z1-1.5*k, 2.6*k, max(s*(d-.2*k), s*(d+.35*k)), z1+.9*k, 'paint', .12*k, 2), B(min(s*(w-.3*k), s*(w+.3*k)), -2.2*k, z1-.3*k, max(s*(w-.3*k), s*(w+.3*k)), 2.2*k, z1+1.2*k, 'paint', .1*k)]
    for s in (-1, 1): P += moved([B(x*k-.3*k, -.18*k, .8*k, x*k+.3*k, .22*k, z1-1.4*k, 'frame', .08*k) for x in (-tw/k*.78, tw/k*.78)], Matrix.Translation((0, s*td*.955, 0)) @ Matrix.Rotation(-s*math.atan2(td*.09, z1), 4, 'X'))
    return P
def plastic_bin(): return join('plasticbin', flat(tub(16.8, 11, 12.4, 2.4, 1.6)))
PBIN = [((-16, -10.4, 0), (16, 10.4, 12.4))]
def plastic_bin_mini(): return join('plasticbinmini', flat(tub(6.4, 6, 4, .8, .8, .42)))
PBINM = [((-6.4, -6, 0), (6.4, 6, 4))]
def lunch_bag():
    """paper bag, 10.6 high, top folded over twice"""
    import random; rnd = random.Random(7); R = []; n = 48
    def ring(z, a, b, wob):
        out = []
        for i in range(n):
            t = 4*i/n; k, f = int(t), t-int(t); x, y = [(-1+2*f, -1), (1, -1+2*f), (1-2*f, 1), (-1, 1-2*f)][k]; g = abs(f-.5)*2; pinch = (1-g)*(.32 if k in (1, 3) else 0)*max(0, z/10.6)**1.5
            out.append(((x*a)*(1-pinch)+wob*math.sin(z*2.3+i*1.7)*.5, y*b+wob*math.sin(z*1.9+i*.9+k), z+wob*.4*math.sin(i*1.1)))
        return out
    hs = [(0, 4, 2.8, 0), (.12, 4.1, 2.9, .01), (1, 4.05, 2.85, .05), (2.2, 4, 2.8, .09), (3.4, 4.05, 2.7, .1), (4.6, 3.95, 2.55, .12), (5.8, 4, 2.2, .12), (6.8, 3.98, 1.75, .1), (7.8, 4, 1.2, .08), (8.6, 4, .75, .05), (9.2, 4.02, .42, .02)]; b = loft('bag', [ring(*h) for h in hs], 'paint'); P = [bevel(b, .05, 2, 40)]
    fold = [(-.5, 7.6), (-.62, 7.7), (-.75, 9.6), (-.55, 10.3), (0, 10.6), (.4, 10.3), (.55, 9.4), (.5, 8.6), (.3, 8.7), (.2, 9.9), (-.2, 10), (-.36, 9.5), (-.38, 7.7)]; P.append(loft('fold', [[(x, y+.09*math.sin(x*1.7), z+.06*math.sin(x*2.3+1)) for y, z in ccw(fold)] for x in np.linspace(-4.08, 4.08, 15)], 'paint'))
    P += [H(rr(-3.6, -2.4, 3.6, 2.4, .4), -.03, .1, 'paint', .03)]
    return join('lunchbag', flat(P))
LUNCH = [((-4, -2.8, 0), (4, 2.8, 8)), ((-4, -1, 8), (4, 1, 10.6))]
LETTERS = {'F': [[(0, 0), (.1, 1)], [(.05, .98), (.6, 1.05)], [(.05, .55), (.45, .6)]], 'R': [[(0, 0), (.08, 1), (.5, .95), (.52, .6), (.08, .48), (.6, 0)]], 'A': [[(0, 0), (.35, 1.05), (.62, -.05)], [(.14, .36), (.54, .4)]], 'N': [[(0, 0), (.06, .98), (.5, .05), (.6, 1.05)]], 'K': [[(.05, 1.02), (0, -.02)], [(.55, 1), (.04, .45), (.62, -.05)]],
    'G': [[(.55, .85), (.3, 1), (.02, .6), (.1, .1), (.45, 0), (.6, .4), (.32, .42)]], 'B': [[(0, 0), (.08, 1), (.45, .9), (.4, .6), (.08, .52), (.55, .4), (.5, .05), (0, 0)]], 'r': [[(0, .6), (.05, 0)], [(.04, .4), (.2, .6), (.36, .56)]], 'a': [[(.42, .5), (.2, .6), (.02, .3), (.12, .02), (.36, .1), (.44, .55), (.48, 0)]], 'n': [[(0, .6), (.05, 0)], [(.05, .42), (.25, .6), (.4, .45), (.44, 0)]],
    't': [[(.16, 1), (.12, .1), (.3, 0)], [(-.04, .66), (.36, .7)]], 's': [[(.36, .56), (.12, .58), (.08, .4), (.34, .26), (.28, .02), (0, .06)]], 'o': [[(.2, .6), (.02, .34), (.14, .02), (.38, .12), (.4, .48), (.2, .6)]], ' ': []}
def lunch_print(v, P, pc):
    """the owner's name in felt pen on the front, creases in the paper"""
    x, y, z = P.T; ink = np.full(len(x), 9., 'f4'); front = (y < 0) & (z < 7.4) & (np.abs(y) > 1.2)
    for text, x0, z0, h in ([('Grant', -2.6, 4.1, 1.35), ('Baston', -2.9, 2.2, 1.35)] if v else [('FRANK', -2.9, 2.9, 1.7)]):
        for c in text:
            for l in LETTERS[c]:
                for (a, b), (d, e) in zip(l, l[1:]):
                    ax, az, dx, dz = x0+a*h, z0+b*h, (d-a)*h, (e-b)*h; t = np.clip(((x-ax)*dx+(z-az)*dz)/(dx*dx+dz*dz), 0, 1); ink = np.minimum(ink, np.hypot(x-ax-t*dx, z-az-t*dz))
            x0 += (.78 if c.isupper() else .56)*h
    k = np.clip((.105-ink)/.03, 0, 1)*front; return pc*(1-k[:, None])+np.array([.012, .012, .014], 'f4')*k[:, None]
def keyboard_lab():
    """the office keyboard at the size of this one: 22.6 by 11"""
    from small import keyboard
    return moved([keyboard()], Matrix.Translation((0, .27, 0)) @ Matrix.Diagonal((.875, .865, .84, 1)))[0]
KEYB = [([(-5.8, 0), (5.3, 0), (5, 2.8), (-5.8, .6)], -11.3, 11.3)]

def metal_case():
    """transport case 25 x 44 x 22 with a lid, handles on the short sides"""
    X, Yy = 12.4, 22; cham = lambda x, y, c: [(-x+c, -y), (x-c, -y), (x, -y+c), (x, y-c), (x-c, y), (-x+c, y), (-x, y-c), (-x, -y+c)]
    lo = loft('body', [[(x, y, z) for x, y in cham(X-d, Yy-d, 2)] for z, d in ((.2, 1), (1.4, 0), (15.6, 0))], 'paint'); hi = loft('lid', [[(x, y, z) for x, y in cham(X-d, Yy-d, 2)] for z, d in ((16.4, 0), (20.6, 0), (22.1, 1.5))], 'paint'); cut(lo, *[B(-3.8, min(s*21, s*24), 7.4, 3.8, max(s*21, s*24), 12.4, 'dark', 0) for s in (-1, 1)], *[B(min(s*11.7, s*14), -15.4, 3, max(s*11.7, s*14), 15.4, 11, 'dark', 0) for s in (-1, 1)]); P = [bevel(lo, .35, 3, 25), bevel(hi, .35, 3, 25), H(cham(X-.4, Yy-.4, 2), 15, 17, 'dark', .1), H(cham(X+.35, Yy+.35, 2.1), 14.5, 15.5, 'frame', .15), H(cham(X+.35, Yy+.35, 2.1), 16.5, 17.5, 'frame', .15)]
    for s in (-1, 1):
        P += [B(-3.9, min(s*20.4, s*21.1), 7.3, 3.9, max(s*20.4, s*21.1), 12.5, 'dark', .1), tube('handle', [(-2.8, s*21, 11.6), (-2.8, s*22.4, 11.2), (-2.4, s*22.8, 9), (2.4, s*22.8, 9), (2.8, s*22.4, 11.2), (2.8, s*21, 11.6)], .45, 'steel', 1, 12)]+[bolt((x, s*22, z), (0, s, 0), .35, .2, 'steel', 'socket') for x in (-4.9, 4.9) for z in (7.6, 12.2)]
        P += [W(rr(-15, 3.4, 15, 10.6, 1), *sorted((s*11.2, s*12)), 'dark', .15)]+[W(ccw([(y, 4), (y+2.6, 4), (y+7, 10), (y+4.4, 10)]), *sorted((s*11.8, s*12.35)), 'accent', .1) for y in (-14.4, -8.4, -2.4, 3.6)]+[bolt((s*11.95, y, z), (s, 0, 0), .4, .25) for y in (-14, 14) for z in (4.3, 9.7)]
        # latches on one long side, hinges on the other
        P += [q for y in (-12, 0, 12) for q in ([W(rr(y-1.6, 12.6, y+1.6, 19, .4), s*X, s*X+.5, 'steel', .1), W(rr(y-1.1, 13.4, y+1.1, 18, .3), s*X+.4, s*X+1, 'frame', .12), disc((s*X+.7, y-1.3, 16), Y, .5, 2.6, 'steel', .08, 16)] if s > 0 else [W(rr(y-2, 13.4, y+2, 18.6, .3), s*X-.4, s*X, 'steel', .1), disc((s*X-.4, y-2, 16), Y, .7, 4, 'steel', .1, 20)]+[bolt((s*X-.4, y+k, z), (s, 0, 0), .28, .16, 'steel', 'socket') for k in (-1.3, 1.3) for z in (14.2, 17.8)])]
        for t in (-1, 1): c = [(x*s, y*t) for x, y in ((X+.4, Yy-5.4), (X+.4, Yy-1.9), (X-1.9, Yy+.4), (X-5.4, Yy+.4), (X-5.4, Yy-.4), (X-2.1, Yy-.4), (X-.4, Yy-2.1), (X-.4, Yy-5.4))]; P += [H(ccw(c), .9, 4.4, 'steel', .15), H(ccw(c), 18.4, 21, 'steel', .15)]
    P += [H(rr(-9, -18, 9, 18, 1.4), 21.8, 22.5, 'frame', .2), H(ccw([(0, -11), (7, 0), (0, 11), (-7, 0)]), 22.3, 22.75, 'accent', .1)]+[disc((x, y, 22.7), Z, 1.05, .22, 'dark', .06, 20) for x, y in ((0, -6), (-2.2, -2.6), (2.2, -2.6), (0, 0), (-2.2, 2.6), (2.2, 2.6), (0, 6))]+[bolt((s*8, t*17, 22.5), Z, .4, .25) for s in (-1, 1) for t in (-1, 1)]
    P += [H(rr(s*8-1.6, t*17-1.6, s*8+1.6, t*17+1.6, .5), 0, .5, 'rubber', .1) for s in (-1, 1) for t in (-1, 1)]
    return join('metalbox', flat(P))
MBOX = [((-12.4, -22, .2), (12.4, 22, 22.3))]

def key_card():
    """11.8 x 21.2 card, ring in the lower half, window with a glowing circuit above"""
    body = [(-4.9, 0), (4.6, 0), (5.6, .9), (5.6, 3), (5.3, 5), (5.9, 8), (5.3, 11), (5.3, 19.6), (4.2, 21.2), (-3.2, 21.2), (-5.4, 17.6), (-5.4, 11), (-5.9, 8.6), (-5.4, 5), (-5.7, 3), (-5.7, .9)]; win = [(-4.7, 13), (-2.2, 13), (-.6, 11.9), (1.6, 11.9), (2.8, 12.8), (4.4, 13), (4.4, 17), (3.6, 18.2), (-2.6, 18.2), (-4.7, 15.4)]
    top = [(x, z) for x, z in [(-5.4, 11), (-3, 11.4), (-1.4, 10.4), (1.2, 10.4), (2.4, 11.4), (5.3, 11), (5.3, 19.6), (4.2, 21.2), (-3.2, 21.2), (-5.4, 17.6)]]
    c = F(ccw(body), -.42, .42, 'accent', 0); cut(c, F(ccw(win), -2, 2, 'dark', 0)); t = F(ccw(top), -.6, .6, 'frame', 0); cut(t, F(ccw(win), -2, 2, 'dark', 0)); P = [bevel(c, .14, 3, 25), bevel(t, .14, 3, 25)]
    fr = F(ccw(inset(ccw(win), -.32)), -.72, .72, 'dark', 0); cut(fr, F(inset(ccw(win), .02), -2, 2, 'dark', 0)); P.append(bevel(fr, .06, 2, 25))
    for s in (-1, 1):
        y = lambda a, b: sorted((s*a, s*b)); d = (0, s, 0); c = (0, 0, 5.7)
        P += [lathe([(.01, .3), (4.9, .3), (4.7, .95), (4.3, 1.1), (.01, 1.1)], c, d, 'accent', .1, 72), lathe([(3, 1), (4.1, 1), (4.1, 1.3), (3.9, 1.42), (3.2, 1.42), (3, 1.3)], c, d, 'paint', .05, 72), lathe([(.01, 1), (2.7, 1), (2.6, 1.22), (.01, 1.22)], c, d, 'accent', .05, 64), lathe([(.2, 1.15), (.5, 1.15), (.5, 1.32), (.2, 1.32)], c, d, 'dark', .03, 24)]+[F(rr(-.12, 5.7+k*1.9-.4, .12, 5.7+k*1.9+.4, .08), *y(1.15, 1.3), 'dark', .02) for k in (-1, 1)]
        P += [F(rr(x, 19, x+.32, 20.6, .12), *y(.5, .74), 'dark', .04) for x in np.arange(-1.7, 2.2, .58)]+[F(rr(2.6, 9.3, 4.4, 10.2, .2), *y(.3, .66), 'dark', .05), F(rr(2.9, 9.5, 4.1, 10, .15), *y(.5, .74), 'steel', .04)]+[bolt((x, s*(.6 if z > 11 else .42), z), d, .16, .1, 'steel', 'socket') for x, z in ((-4.6, 16.4-.3), (4.8, 18.9), (-4.9, 1.1), (4.8, 1.1), (4.9, 11.8), (-5, 11.9))]
    return join('keycard', flat(P))
def key_window(): yield ('textures/sfx/keycircuit', (-5, 0, 11.8), (4.8, 0, 11.8), (4.8, 0, 18.4), (-5, 0, 18.4), ((.11, .22), (.88, .22), (.88, .715), (.11, .715)))
KCARD = [((-5.6, -.6, 0), (5.6, .6, 21.2)), ((-4.7, -1.4, 1), (4.7, 1.4, 10.4))]

def lamp_caps():
    """end caps and holder of a strip lamp, the glass between them keeps the game's flickering material"""
    P = []
    for a, b, s in ((-57, -50.4, 1), (-4, -8.2, -1)):
        o = loft('cap', [[(x, a+s*d, -75.5+z) for x, z in rr(-2.05+k, -2.05+k, 2.05-k, 2.05-k, .7)] for d, k in ((0, .3), (.3, 0), (abs(b-a)-.8, 0), (abs(b-a), .35))], 'paint'); P += [bevel(o, .08, 2, 25)]+[lathe([(1.75, 0), (2.2, 0), (2.2, .5), (1.75, .5)], (0, b-s*1.2 if s > 0 else b+.7, -75.5), Y, 'dark', .06, 32)]+[B(-2.2, min(a+s*q, a+s*(q+.35)), -76.6, 2.2, max(a+s*q, a+s*(q+.35)), -74.4, 'dark', .06) for q in (1.4, 2.2, 3)]+[bolt((0, a, -75.5), (0, -s, 0), .5, .2, 'steel', 'socket')]
    return join('stripcaps', flat(P)+[B(-.5, -52, -73.9, .5, -7, -73.4, 'frame', .1)])
def lamp_glass(n=16):
    m = 'models/mapobjects/swinglights/swinglighttex2a'; p = lambda i, y: (1.72*math.sin(2*math.pi*i/n), y, -75.5-1.72*math.cos(2*math.pi*i/n))
    for i in range(n): yield (m, p(i, -57+6.4), p(i+1, -57+6.4), p(i+1, -8), p(i, -8), ((.25+i/n, .12), (.25+(i+1)/n, .12), (.25+(i+1)/n, .925), (.25+i/n, .925)))
SCAPS = [((-2, -57, -77.5), (2, -4, -73.5))]

def key_strip():
    """keys on the foot of the hangar's screen stand"""
    P = [F(rr(-14, -10.8, 13.4, 3.6, .8), -.6, .7, 'frame', .2), F(rr(-13, -9.8, 12.4, 2.6, .5), -.8, 0, 'dark', .12)]+[F(rr(x, z, x+2.3, z+2, .3), -1.15, -.5, 'paint' if (i+j) % 4 else 'accent', .1) for i, x in enumerate(np.arange(-12, 2, 2.9)) for j, z in enumerate((-8.8, -6, -3.2, -.4))]+[F(rr(4.4, -8.8, 11.6, -3, .4), -1.05, -.5, 'frame', .1), F(rr(5, -8.2, 11, -3.6, .3), -1.2, -.9, 'lamp', .05)]+[lathe([(.01, .5), (1, .5), (1, 1.5), (.8, 1.7), (.01, 1.7)], (x, 0, .6), (0, -1, 0), 'steel', .08, 28) for x in (5.8, 10.2)]+[bolt((x, -.62, z), (0, -1, 0), .3, .2, 'steel', 'socket') for x in (-13.4, 12.8) for z in (-10.2, 3)]
    return join('keystrip', flat(P))
KSTRIP = [((-14, -1, -10.8), (13.4, 1, 3.6))]

# --- crane of the caverns and the underground: cab on a telescopic mast, engine drum at the back --------------------------------------
def crane():
    P = []; Fr = lambda q, a, b, m='paint', e=.7: W(ccw(q), a, b, m, e, 3)
    # cab: floor, roof, window posts, front bar with lamps, legs below it
    P += [B(-39.8, -86.6, 0, 39.8, -19, 7.6, 'paint', .8), H(rr(-30, -80, 30, -22, 3), 7.4, 8.3, 'dark', .3)]+[H(rr(-28, y, 28, y+4.6, 1), 8, 8.9, 'frame', .25) for y in range(-78, -24, 8)]
    for s in (-1, 1):
        a, b = sorted((s*31, s*40)); P += [Fr([(-99.6, 50), (-89.6, 123), (-80.6, 128), (-19, 128), (-19, 120), (-82, 120), (-84.6, 116), (-93.6, 50)], a, b), Fr([(-99.6, 36), (-93.6, 34), (-83, 6), (-86.6, 0), (-90, 3)], a, b), Fr([(-94, 40), (-82, 51), (-76.6, 45), (-76.6, 2), (-85.6, 2)], *sorted((s*35.6, s*39.6)), 'paint', .6)]
        P += [W(ccw([(-91, 40), (-83, 47), (-79, 43), (-79, 8), (-84, 8)]), *sorted((s*39.2, s*40.6)), 'frame', .35), Fr([(-97, 58), (-89.4, 114), (-87.4, 114), (-95, 58)], *sorted((s*39.6, s*40.8)), 'dark', .25), W(rr(-74, 122, -26, 126, 1.4), *sorted((s*39.6, s*40.9)), 'dark', .3)]+[bolt((s*40.2, y, z), (s, 0, 0), .8, .5) for y, z in ((-82.4, 11), (-82.4, 42), (-96.4, 54), (-88.4, 118.6), (-78, 124), (-22.4, 124))]
        P += [tube('rail', [(s*37.6, -72, 7), (s*37.6, -72, 42), (s*37.6, -69, 45), (s*37.6, -27, 45), (s*37.6, -24, 42), (s*37.6, -24, 7)], 1.1, 'steel', 2, 14)]   # guard rail in the open side
    bar = [(-105.3, 38.7), (-103.6, 37), (-99.6, 34.6), (-93.4, 34.6), (-93.4, 51.6), (-99.6, 51.6), (-103.6, 49.2), (-105.3, 47.4)]; o = W(ccw(bar), -34, 34, 'paint', 0); P += [bevel(o, .7, 3, 25), W(ccw(inset(ccw(bar), .5)), -40, 40, 'paint', .8), F(rr(-30.6, 38.6, 30.6, 47.6, 2), -106.2, -104, 'frame', .4), F(rr(-20, 39.8, 20, 46.4, 1.4), -106.8, -105, 'dark', .3)]
    P += [F(rr(x, 41, x+2, 45.2, .8), -107.4, -106, 'frame', .2) for x in range(-18, 18, 4)]
    P += both_x([lathe([(.01, 0), (3.9, 0), (3.9, 1.8), (3.3, 2.4), (3, 1.9), (.01, 1.9)], (25.4, -105.6, 43.1), (0, -1, 0), 'dark', .15, 48), lathe([(.01, 1.8), (2.9, 1.8), (1.8, 2.5), (.01, 2.7)], (25.4, -105.6, 43.1), (0, -1, 0), 'lamp', .05, 48)])
    # desk with the driver's screen; the game draws on it
    dk = [(-96.8, 50), (-94.6, 66.9), (-92, 66.9), (-85, 46.6), (-88, 39.5), (-93.6, 36)]; P += [W(ccw(dk), -20.4, 20.4, 'dark', .6)]
    n = Vector((0, 18.6, 6.4)).normalized(); up = Vector((0, -6.4, 18.6)).normalized(); M = Matrix(((-1, 0, 0, .3), (0, up.y, n.y, -87.8), (0, up.z, n.z, 56.6), (0, 0, 0, 1)))   # u to the driver's right, v up the slope, out of the screen
    fr = H(rr(-20.4, -10.8, 20.4, 10.8, 1.2), -1.6, .75, 'frame', 0); cut(fr, H(rr(-18.4, -9.7, 18.4, 9.7, .5), -.35, 4, 'screen', 0)); P += moved([bevel(fr, .2, 2, 25)], M)
    P += moved([H(rr(-19, -16.4, 19, -11.6, 1), -4.6, -3, 'frame', .3)]+[H(rr(x, -15.4, x+2.4, -13, .5), -3.4, -2.2, 'accent' if i % 5 == 0 else 'steel', .15) for i, x in enumerate(np.arange(-16.4, 15, 3.6))], M)
    P += both_x([lathe([(.01, 0), (2.6, 0), (2.6, 1.6), (1.6, 2.6), (.01, 2.6)], (26, -90, 51.2), Z, 'dark', .3, 32), tube('lever', [(26, -90, 53), (26.4, -89, 60)], .7, 'steel', 1, 12), lathe([(.01, -1.6), (1.3, -1), (1.6, .6), (1, 1.8), (.01, 2)], (26.4, -89, 61), Z, 'rubber', .1, 24)])
    P += [Fr([(-98, 34.8), (-92, 34.8), (-84, 8), (-86.4, 3)], -9.4, 9.4, 'frame', .8), F(rr(-6, 13, 6, 25, 1.4), -95, -90.4, 'dark', .4)]
    # roof with two round lamp housings
    P += [B(-39.4, -81, 120.2, 39.4, -19, 127.6, 'paint', .8), H(rr(-18, -68, 18, -26, 3), 127.2, 129, 'frame', .5), H(rr(-14, -64, 14, -30, 2), 128.6, 130, 'paint', .4)]+[H(rr(-10, y, 10, y+2.6, 1), 129.6, 131, 'dark', .3) for y in range(-60, -34, 6)]+[H(rr(-29, -78, 29, -24, 3), 118.4, 120.6, 'dark', .5)]+[lathe([(.01, 118.6), (5, 118.6), (5.6, 117), (5.6, 116.2), (.01, 116.2)], (0, -50, 0), Z, 'frame', .2, 48), lathe([(.01, 116.6), (4.6, 116.6), (4, 115.6), (.01, 115.2)], (0, -50, 0), Z, 'lamp', .05, 48)]
    hump = [(21.1, 127), (21.1, 138.9)]+[(28-6.9*math.cos(a), 138.9+6.9*math.sin(a)) for a in np.linspace(.12, math.pi-.12, 15)]+[(34.9, 138.9), (34.9, 127)]
    P += both_x([F(ccw(hump), -70.2, -56.5, 'paint', .5, 3), F(ccw(inset(ccw(hump), -.7)), -71, -68, 'frame', .35), lathe([(.01, 0), (5.4, 0), (5.4, 2.6), (4.8, 3.2), (4.4, 2.4), (.01, 2.4)], (28, -70, 138.6), (0, -1, 0), 'dark', .2, 48), lathe([(.01, 2.3), (4.3, 2.3), (2.6, 3.3), (.01, 3.6)], (28, -70, 138.6), (0, -1, 0), 'lamp', .05, 48), bolt((34.9, -63, 133), OX, .9, .6)])
    # tower behind the cab
    P += [Fr([(-19.6, .3), (30.4, .3), (30.4, 48), (53.4, 67), (53.4, 127.7), (-19.6, 127.7)], -39.6, 39.6, 'paint', 1)]
    P += [F(rr(-30, 12, 30, 112, 4), -21, -19, 'frame', .6), F(rr(-14, 56, 14, 106, 3), -22.8, -20.4, 'rubber', .9, 3), F(rr(-14, 14, 14, 34, 3), -22, -20.4, 'dark', .5)]+[F(rr(-11, z, 11, z+3, 1.2), -23.4, -22, 'rubber', .5) for z in range(60, 102, 8)]+[F(rr(-10, 40, 10, 52, 1.6), -23.6, -20.4, 'frame', .5), F(rr(-7, 43, -1, 49, .8), -24.2, -23, 'dark', .2), disc((4, -24.6, 46), Y, 2.2, 1.4, 'accent', .2, 32)]
    P += both_x([tube('pipe', [(x, -21.6, 104), (x, -23, 100), (x, -23, 58), (x-1.4, -23, 51), (x-6, -23, 46.6), (9, -23, 46.6)], .95, 'rubber', 3, 12) for x in (20, 23.4)]+[F(rr(18, z, 25.4, z+2.6, .6), -24.4, -20.6, 'steel', .2) for z in (62, 78, 94)])
    S = [W(ccw([(-13, 14), (9, 14), (13, 20), (13, 112), (9, 118), (-13, 118), (-17, 112), (-17, 20)]), 39.2, 41, 'frame', .6)]
    for z in (20, 41, 62, 83): S += [W(rr(-11, z, 7, z+16, 2.4), 40.6, 41.8, 'dark', .3), W(rr(-9, z+2, 5, z+14, 1.6), 41.4, 42.8, 'paint', .4)]+[bolt((42.6, y, z+8), OX, .7, .4, 'steel', 'socket') for y in (-6.4, 2.4)]
    S += [W(rr(-9, 104, 5, 112, 2), 40.6, 41.6, 'dark', .3)]+[W(rr(-7, z, 3, z+1.4, .5), 41.2, 42.4, 'steel', .2) for z in (105.4, 108)]+[bolt((39.8, y, z), OX, .9, .6) for y, z in ((-17.2, 6), (26, 6), (26, 44), (48, 70), (-17.2, 122), (48, 122))]+[W(rr(17, 8, 27, 44, 2), 39.2, 40.8, 'frame', .4)]+[W(rr(19, z, 25, z+2.4, .8), 40.4, 41.6, 'dark', .25) for z in range(12, 42, 5)]
    P += both_x(S)
    # house on top with windows of the winch room, and the foot of the mast
    h0 = [(-35.2, 127), (-35.2, 171), (-16, 176), (16, 176), (35.2, 171), (35.2, 127)]; house = loft('house', [[(x, y, z) for x, z in ccw(q)] for y, q in ((-31.9, h0), (48.1, h0), (76.1, [(-35.2, 127), (-35.2, 148), (-16, 153), (16, 153), (35.2, 148), (35.2, 127)]))], 'paint'); P += [bevel(house, .9, 3, 20)]
    P += [F(rr(-20, 142, 20, 160, 2.4), -33.4, -31, 'frame', .5), F(rr(-18, 144, -1, 158, 1.6), -34.2, -32.8, 'dark', .3), F(rr(1, 144, 18, 158, 1.6), -34.2, -32.8, 'dark', .3)]+[F(rr(x, z, x+14, z+1.3, .5), -35.2, -33.8, 'frame', .2) for x in (-16.4, 2.6) for z in (146, 149, 152, 155)]
    T = [W(ccw([(-20, 143), (34, 143), (39, 149), (39, 156), (34, 162), (-20, 162)]), 34.6, 36.4, 'frame', .5), W(ccw([(-6, 146), (32, 146), (36, 150.4), (36, 155), (32, 159), (-6, 159)]), 36, 37.1, 'dark', .3), W(rr(-17.6, 145.6, -8.6, 159.4, 1.4), 36, 37, 'dark', .25)]+[W(rr(y, 148, y+8, 157, 1.4), 36.8, 37.8, 'frame', .25) for y in (0, 11, 22)]+[W(rr(50, 131, 72, 145, 2.4), 34.8, 36.4, 'frame', .4)]+[bolt((36.2, y, z), OX, .7, .45) for y in (52.6, 69.4) for z in (133.6, 142.4)]+[bolt((35.4, y, z), OX, .8, .5) for y in (-28, 44) for z in (131, 167)]
    P += both_x(T)+[B(-15.6, 74, 128, 15.6, 91.8, 140.6, 'paint', .8)]+moved([H(rr(-26, -9, 26, 9, 2.4), -.4, 1.4, 'frame', .5), H(rr(-22, -6.4, 22, 6.4, 1.6), 1, 2.2, 'dark', .3)]+[H(rr(x, -5, x+3.4, 5, 1), 1.8, 3.2, 'frame', .3) for x in range(-20, 18, 6)], Matrix.Translation((0, 62.4, 162.6)) @ Matrix.Rotation(-math.atan2(23, 28), 4, 'X') @ Matrix.Diagonal((.56, 1, 1, 1)))
    P += [H(rr(-22, -20, 22, 34, 3), 175.4, 177.4, 'frame', .5), loft('foot', [[(x*k, .1+y*k, z) for x, y in ccw([(-15.6, -11), (-11, -14.8), (11, -14.8), (15.6, -11), (15.6, 11), (11, 14.8), (-11, 14.8), (-15.6, 11)])] for z, k in ((176, 1), (184, 1), (189.4, .62))], 'paint'), F(rr(-7, 178, 7, 182.6, 1), -15.8, -14.2, 'dark', .3)]+[bolt((s*18.4, y, 177.4), Z, 1, .6) for s in (-1, 1) for y in (-16, 0, 16, 30)]
    # mast: three sections, elbow, two hydraulic struts, coupling at the top
    sec = lambda r, z0, z1, m: H(rr(-r, .1-r*.52, r, .1+r*.52, r*.12), z0, z1, m, .35, 3)
    P += [sec(8, 188, 241, 'paint'), sec(7, 240, 300, 'dark'), sec(6.2, 299, 352, 'steel'), sec(8.6, 236, 241.4, 'frame'), sec(7.8, 296, 301, 'frame')]+both_x([W(rr(-2, 192, 2.2, 232, .8), 7.7, 8.8, 'dark', .25), W(rr(-1.6, 284, 1.8, 294, .8), 6.7, 7.7, 'frame', .2), W(rr(-1.4, 304, 1.6, 344, .6), 5.9, 6.8, 'dark', .2)])
    P += [Fr([(-13.4, 262.8), (-13.4, 273.8), (-3.9, 279.7), (4.1, 279.7), (9, 262), (12, 244), (4.1, 240), (-3.9, 256)], -15.6, 15.6, 'paint', .8)]+both_x([Fr([(-10, 264.6), (-10, 272), (-3, 276.2), (2.6, 276.2), (7.6, 256), (4, 247), (-2, 258)], 15.2, 16.6, 'frame', .4), disc((16, 5.2, 250.6), OX, 3.6, 1.8, 'steel', .3, 40), disc((17.4, 5.2, 250.6), OX, 1.6, .8, 'dark', .15, 6), bolt((16.4, -6, 268), OX, 1, .6)])
    a, b = Vector((12, 6, 250)), Vector((12, 41, 177)); u = (b-a).normalized(); q = []
    lath = lambda pr, m, e=.2, k=36: lathe(pr, tuple(a), tuple(u), m, e, k); L = (b-a).length
    q += [lath([(.01, 1), (2.6, 1), (2.6, 34), (.01, 34)], 'steel', .1), lath([(.01, 32), (4.4, 32), (4.6, 34), (4.6, L-7), (4, L-5.4), (.01, L-5.4)], 'dark'), lath([(3.9, 31), (5, 31), (5, 35), (4.4, 35.6), (3.9, 35.6)], 'frame'), lath([(4.4, 50), (5, 50), (5, 52.4), (4.4, 52.4)], 'paint', .15), lath([(.01, L-8), (4.9, L-8), (4.9, L-3), (.01, L-3)], 'paint', .4), disc((6.6, 41, 178.6), OX, 3.4, 10.8, 'steel', .3, 32), Fr([(35.6, 176.6), (46.4, 176.6), (44.6, 181.6), (41, 183), (37.4, 181.6)], 6.4, 8.4, 'paint', .4), Fr([(35.6, 176.6), (46.4, 176.6), (44.6, 181.6), (41, 183), (37.4, 181.6)], 15.6, 17.6, 'paint', .4)]
    q += [tube('hose', [(12, 22, 226), (13, 27, 224), (13, 33, 210), (12.4, 42, 194), (10, 47, 184), (8, 46, 176)], .9, 'rubber', 4, 10)]
    P += both_x(q)
    P += [loft('head', [[(x*k, .1+y*k*.8, z) for x, y in rr(-10, -10, 10, 10, 1)] for z, k in ((351, .9), (352.4, 1), (362, 1), (367.4, .62))], 'paint'), H(rr(-7, -5, 7, 5.2, 1), 366.8, 368, 'steel', .25)]+[bolt((s*10, y, 357), (s, 0, 0), .8, .5) for s in (-1, 1) for y in (-4.4, 4.6)]+[F(rr(-6, 354, 6, 360.6, 1), -9, -7.6, 'dark', .25)]
    # engine drum
    U = lambda r, y0, n=40: [(r, y0)]+[(r*math.cos(t), 60+r*math.sin(t)) for t in np.linspace(0, math.pi, n+1)]+[(-r, y0)]
    P += [H(ccw(U(35.7, 30)), 31, 90, 'paint', .8), H(ccw(U(26.1, 30)), 23.2, 31.6, 'dark', .8), H(ccw(U(60.6, 30)), 91.1, 118.6, 'paint', 1.2, 3), H(ccw(U(35, 30)), 118, 120, 'frame', .5), H(ccw(U(26, 30)), 119, 127.6, 'dark', .8)]
    P += [H(ccw(U(r, 30)), z0, z1, m, .4) for r, z0, z1, m in ((36.8, 86, 91.4, 'frame'), (36.6, 59, 63, 'frame'), (36.6, 31.4, 35, 'frame'), (61.4, 96, 98, 'frame'), (61.4, 111.6, 113.6, 'frame'))]
    fan = lambda t, r, z, o: moved(o, Matrix.Translation((0, 60, z)) @ Matrix.Rotation(math.radians(t), 4, 'Z') @ Matrix.Translation((r, 0, 0)))
    for t in range(9, 180, 27):
        P += fan(t, 0, 0, [W(rr(-7, 66.5, 7, 83, 1.4), 34.6, 36.5, 'dark', .35)]+[W(rr(-5.6, z, 5.6, z+1.8, .6), 36, 37.3, 'frame', .25) for z in (69, 73, 77)]+[W(rr(-7, 39, 7, 55, 1.4), 34.6, 36.5, 'dark', .35)]+[W(rr(-5.6, z, 5.6, z+1.8, .6), 36, 37.3, 'frame', .25) for z in (42, 46, 50)])
    for t in range(12, 180, 26): P += fan(t, 0, 0, [W(rr(-9.4, 100.4, 9.4, 109.4, 1.6), 59.4, 61.4, 'frame', .4), W(rr(-2, 101.8, 2, 108, .7), 61, 62.2, 'dark', .25)]+[bolt((61.3, y, 105), OX, .8, .5) for y in (-6.4, 6.4)])
    P += [H(rr(-3, 62+k*0, 3, 84, 1), 118.4, 121, 'steel', .4) for k in (0,)]+fan(90, 0, 0, [H(rr(39, y, 55, y+3, 1.2), 118.2, 119.6, 'dark', .3) for y in range(-20, 20, 6)])
    # boxes at the sides: air filter and battery
    g = [(20.9, 93), (29.9, 84.2), (70, 84.2), (75.7, 90), (75.7, 122), (70, 127.8), (29.9, 127.8), (20.9, 119)]
    for s, x1 in ((-1, -77.6), (1, 70.6)):
        x0 = s*36; o = loft('box', [[(x, y, z) for y, z in ccw(q)] for x, q in ((x0, g), (x1-s*3.4, g), (x1, inset(ccw(g), 4)))], 'paint'); P.append(bevel(o, .9, 3, 20))
        P += [W(ccw(inset(ccw(g), 8)), *sorted((x1-s*.4, x1+s*1.2)), 'frame', .4)]+[disc((x1+(.9 if s > 0 else -2.1), 38, 106), OX, 6.4, 1.2, 'dark', .3, 48), disc((x1+(1.8 if s > 0 else -2.9), 38, 106), OX, 3.4, 1.1, 'steel', .25, 32), W(rr(48, 98, 66, 114, 2), *sorted((x1+s*.9, x1+s*2.1)), 'dark', .3)]+[W(rr(50, z, 64, z+1.8, .6), *sorted((x1+s*1.7, x1+s*2.8)), 'frame', .25) for z in (100.6, 104.6, 108.6)]
        xa, xb = sorted((x0+s*8, x1-s*7)); P += [F(rr(xa, 98, xb, 114, 2), 19.6, 21.6, 'dark', .4)]+[F(rr(xa+2, z, xb-2, z+1.8, .6), 18.8, 20.4, 'frame', .25) for z in (101, 105, 109)]+[H(rr(xa, 36, xb, 66, 2.4), 127.2, 128.8, 'frame', .4)]+[H(rr(xa+3, y, xb-3, y+4.4, 1.6), 128.4, 129.6, 'dark', .3) for y in (39, 48, 57)]+[bolt((x, y, 128.6), Z, .7, .45) for x in (xa+2, xb-2) for y in (37.6, 64.4)]
        P += [tube('hose', [((xa+xb)/2, 74, 90), ((xa+xb)/2, 82, 84), (s*44, 84, 76), (s*34, 74, 70)], 2, 'rubber', 6, 14)]
    return join('crane', flat(P))
def crane_gui(): yield ('textures/common/entitygui', (18.9, -84.6, 47.3), (-18.3, -84.6, 47.3), (-18.3, -91, 65.9), (18.9, -91, 65.9))
CRANE = [((-40, -99, 0), (40, -19, 8)), ((-40, -105, 34), (40, -93, 52)), ((-20, -97, 36), (20, -85, 67)), ((-40, -90, 120), (40, -19, 128)), ((-40, -98, 52), (-31, -82, 120)), ((31, -98, 52), (40, -82, 120)), ((-40, -94, 8), (-31, -77, 45)), ((31, -94, 8), (40, -77, 45)), ((-40, -20, 0), (40, 30, 128)), ((-40, 30, 60), (40, 53, 128)), ((-35, -32, 128), (35, 62, 176)), ((-16, 62, 128), (16, 92, 145)), ((-16, -15, 176), (16, 15, 190)), ((-8, -4, 188), (8, 4, 368)), ((-16, -13, 242), (16, 10, 280)), ((-78, 21, 84), (71, 76, 128)), ('column', [(x, y) for x, y in [(35.7, 30)]+[(35.7*math.cos(t), 60+35.7*math.sin(t)) for t in np.linspace(0, math.pi, 7)]+[(-35.7, 30)]], 23, 91), ('column', [(60.6, 30)]+[(60.6*math.cos(t), 60+60.6*math.sin(t)) for t in np.linspace(0, math.pi, 7)]+[(-60.6, 30)], 91, 119)]

def cabinet_door():
    """64 x 64 glass door of a wall cabinet, hinge side at -x"""
    o = F(rr(-32, -32, 32, 32, .8), -2, 2, 'paint', 0); cut(o, F(rr(-28, -24, 28, 24, 3.4), -4, -.9, 'dark', 0), F(rr(-28, -24, 28, 24, 3.4), .9, 4, 'dark', 0), F(rr(-26, -22, 26, 22, 2.6), -4, 4, 'dark', 0)); P = [bevel(o, .3, 3, 25)]
    for s in (-1, 1):
        y = lambda a, b: sorted((s*a, s*b)); g = F(rr(-27.6, -23.6, 27.6, 23.6, 3.2), *y(.5, 1.5), 'rubber', 0); cut(g, F(rr(-25.7, -21.7, 25.7, 21.7, 2.4), -4, 4, 'dark', 0)); P += [bevel(g, .18, 2, 25), F(rr(-30.4, -30.4, 30.4, -25.8, 1), *y(1.8, 2.35), 'frame', .12), F(rr(-30.4, 25.8, 30.4, 30.4, 1), *y(1.8, 2.35), 'frame', .12)]
        P += [F(ccw([(x, -29.8), (x+2, -29.8), (x+5.4, -26.4), (x+3.4, -26.4)]), *y(2.2, 2.6), 'accent', .05) for x in np.arange(-29.6, 26, 4.4)]+[bolt((x, s*2.3, 28.1), (0, s, 0), .5, .3) for x in (-28.4, -9.5, 9.5, 28.4)]+[bolt((x, s*2, z), (0, s, 0), .45, .28, 'steel', 'socket') for x in (-30, 30) for z in (-18, 0, 18)]
        P += [F(rr(28.7, -6, 31.4, 6, .8), *y(1.8, 2.7), 'dark', .15), tube('pull', [(30, s*2.4, -4.6), (30, s*4, -4), (30, s*4, 4), (30, s*2.4, 4.6)], .42, 'steel', .8, 12)]
    P += [disc((-32, 0, z), Z, 1.1, 7, 'steel', .15, 24) for z in (-25, -3.5, 18)]
    return join('cabinetdoor', flat(P))
def cabinet_glass(): yield ('textures/glass/outdoor_glass1', (-26.5, 0, -22.5), (26.5, 0, -22.5), (26.5, 0, 22.5), (-26.5, 0, 22.5))
CDOOR = [((-32, -2, -32), (32, 2, 32))]
