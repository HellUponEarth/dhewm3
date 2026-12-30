# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""EnPro's fusion column: three models that stand on top of each other in one shaft, 5000 units high.
Each is a quarter, turned three times. The plates are modelled flat (x across, y up, z towards the viewer) and then wrapped onto the round walls."""
from reactor import *
_Hz, _Fy, _rr = Hz, Fy, rr
# two steps per rounded edge are enough at this size: a quarter comes four times
def rr(x0, y0, x1, y1, r, n=3): return _rr(x0, y0, x1, y1, r, n)
def Hz(q, z0, z1, m, e=0, segs=2): return _Hz(q, z0, z1, m, e, min(segs, 2))
def Fy(q, y0, y1, m, e=0, segs=2): return _Fy(q, y0, y1, m, e, min(segs, 2))

def wrap(parts, prof, ref, inward=False, step=5.0):
    """bends flat parts onto a round wall. prof: (radius, height) from the bottom up, y runs along it; ref: radius at which x is true to size"""
    p = [Vector(q) for q in prof]; Y = [0]; s = -1 if inward else 1
    for a, b in zip(p, p[1:]): Y.append(Y[-1]+(b-a).length)
    N = [Vector(((b-a).y, -(b-a).x)).normalized()*s for a, b in zip(p, p[1:])]; w = ref*math.radians(step); out = flat(parts)
    def spot(x, y, h):
        i = max(0, min(len(N)-1, int(np.searchsorted(Y, y, 'right'))-1)); n = N[i]
        for j in range(1, len(N)):
            if abs(y-Y[j]) < 1e-3: n = (N[j-1]+N[j]).normalized(); n = n/max(.3, n.dot(N[j])); i = j
        q = p[i]+(p[i+1]-p[i])*((y-Y[i])/(Y[i+1]-Y[i]))+n*h; a = s*x/ref; return Vector((q.x*math.cos(a), q.x*math.sin(a), q.y))
    for o in out:
        bm = bmesh.new(); bm.from_mesh(o.data); X = [v.co.x for v in bm.verts]; H = [v.co.y for v in bm.verts]
        cuts = [((k*w, 0, 0), (1, 0, 0)) for k in range(math.ceil(min(X)/w+.02), math.floor(max(X)/w-.02)+1)] if max(X)-min(X) > w*.8 else []
        for co, no in cuts+[((0, y, 0), (0, 1, 0)) for y in Y[1:-1] if min(H) < y-.01 and max(H) > y+.01]: bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], dist=1e-4, plane_co=co, plane_no=no)
        for v in bm.verts: v.co = spot(*v.co)
        bm.to_mesh(o.data); bm.free()
    return out
def about(parts, a): return moved(flat(parts), R(a, 'Z'))
def quarter_(q, m, e=0, segs=2, n=30): return sector(q, 0, 90, m, e, segs, n)
def clip(q, y0, y1):
    """polygon, cut off below y0 and above y1"""
    for lim, s in ((y0, 1), (y1, -1)):
        r = []
        for a, b in zip(q, q[1:]+q[:1]):
            u, v = (a[1]-lim)*s, (b[1]-lim)*s
            if u >= 0: r.append(a)
            if u*v < 0: t = u/(u-v); r.append((a[0]+(b[0]-a[0])*t, lim))
        q = r
    return q
def six(c, w, h, tip): """hexagon that stands on its tip; w, h: half width and half height, tip: height of the slanted part"""; return [(c[0]-w, c[1]-h+tip), (c[0], c[1]-h), (c[0]+w, c[1]-h+tip), (c[0]+w, c[1]+h-tip), (c[0], c[1]+h), (c[0]-w, c[1]+h-tip)]
def vent(c, w, h, z, n=7, mat='frame'):
    """frame with slanted slats on a plate at height z"""
    x, y = c; P = [Hz(rr(x-w, y-h, x+w, y+h, 6), z-2, z+1, 'dark', 0), Hz(rr(x-w, y+h-8, x+w, y+h, 3), z-1, z+8, mat, 1.6, 3), Hz(rr(x-w, y-h, x+w, y-h+8, 3), z-1, z+8, mat, 1.6, 3)]+[Hz(rr(x+s*(w-4)-4, y-h+4, x+s*(w-4)+4, y+h-4, 1), z-1, z+8, mat, 1.6, 3) for s in (-1, 1)]
    d = (2*h-16)/n; return P+[Wx([(y-h+8+d*(i+.1), z), (y-h+8+d*(i+.3), z), (y-h+8+d*(i+.95), z+5.5), (y-h+8+d*(i+.7), z+6.5)], x-w+6, x+w-6, 'steel', .5, 1) for i in range(n)]
def bolts(pts, z, r=4): return [bolt((x, y, z), Z, r, r*.6, 'steel', 'hex') for x, y in pts]
def block6(c, w, h, tip, y0, y1, H, z=6):
    """the big hexagonal cushion that stands out of the wall"""
    f = lambda i, k: [(x, y, k) for x, y in six(c, w-i, h-i*1.1, tip-i*.12)]; return bevel(loft('cushion', [f(0, z), f(4, z+14), f(i_ := 46, H-6), f(i_+7, H)], 'paint'), 3, 3, 20)
def hexwall(c, k, y0, y1, w=165, h=373, tip=110, high=0):
    """one hexagon of the shell with what sits on it"""
    q = clip(six(c, w, h, tip), y0, y1); P = [Hz(ccw(q), -3, 10, 'paint', 4, 3)]; lo, hi = min(y for _, y in q), max(y for _, y in q)
    if high:
        P += [block6(c, w-22, h-32, tip-6, y0, y1, 74), Hz(six(c, w-92, h-120, tip-44), 72, 78, 'frame', 2, 3), Hz(six(c, w-101, h-133, tip-49), 76, 80, 'paint', 1.4, 2)]+vent((c[0], c[1]+66), 40, 66, 80)
        return P+bolts([(c[0]+s*46, c[1]+t) for s in (-1, 1) for t in (-150, -132)], 80, 4.4)
    a = clip(six(c, w-34, h-52, tip-14), y0+34, y1-34); P += [Hz(ccw(a), 8, 14, 'paint', 2.4, 3)]; m = (max(lo, c[1]-h+tip)+min(hi, c[1]+h-tip))/2
    if k % 3 == 0: P += vent((c[0], m+40), 44, 70, 14)+[Hz(rr(c[0]-30, m-92, c[0]+30, m-80, 5), 13, 17, 'dark', 1.2, 2)]
    elif k % 3 == 1: P += [Hz(rr(c[0]-9, m-130, c[0]+9, m+130, 8), 13, 19, 'frame', 2, 3), Hz(rr(c[0]-4, m-122, c[0]+4, m+122, 3.6), 18, 20, 'dark', .6, 2)]
    else: P += [Hz(rr(c[0]-62, m-88, c[0]+62, m+60, 14), 13, 20, 'frame', 2.4, 3), Hz(rr(c[0]-52, m-78, c[0]+52, m+50, 10), 19, 23, 'paint', 1.6, 3), Hz(rr(c[0]-22, m-68, c[0]+22, m-54, 5), 22, 27, 'steel', 1.6, 3)]+bolts([(c[0]+s*46, m+38) for s in (-1, 1)], 23, 3.6)
    if hi-lo > 600: P += bolts([(c[0]+s*x, c[1]+t*(h-tip-60)) for s, t in ((-1, 1), (1, -1)) for x in (w-17,)]+[(c[0]+s*(w-17), c[1]+t*(h-tip-84)) for s, t in ((-1, 1), (1, -1))], 10, 4.4)
    return P

# --- middle: the shell of hexagons round the shaft -------------------------------------------------------------------------------------------------
B0, B1 = -3090, -1123
def ring(z):
    """a thin ring round the shaft, carried by three spokes a quarter"""
    P = [quarter_([(200, z-9), (217, z-9), (221, z-5), (221, z+5), (217, z+9), (200, z+9), (197, z+5), (197, z-5)], 'steel', 1.4)]
    for a in (10, 40, 70): P += about([Fy([(76, z-22), (96, z-22), (204, z-6), (204, z+5), (96, z+16), (76, z+16)], -5, 5, 'frame', 1.4), Fy(rr(190, z-12, 226, z+12, 3), -11, 11, 'frame', 2, 3)], a)
    return P
def shaft(z0, z1, n, seed=0):
    """the shaft: collars, and long plates between them"""
    H = (z1-z0)/n; P = [quarter_([(60, z0), (75, z0), (75, z1), (60, z1)], 'dark', n=24)]; w = 79*math.pi/2; F = []
    for i in range(n+1):
        z = min(max(z0+i*H, z0+14), z1-14); P.append(quarter_([(72, z-14), (88, z-14), (94, z-8), (94, z+8), (88, z+14), (72, z+14)], 'frame', 1.6, 3, 24))
        if i == n: break
        for j in range(2):
            x = w*(j+.5)/2+3; F.append(Hz(rr(x-w/4+2.5, i*H+18, x+w/4-2.5, (i+1)*H-18, 6), -5, 4, 'paint', 1.6, 3)); k = (i*2+j+seed) % 5
            if k == 0: F += [Hz(rr(x-13, i*H+H*.3, x+13, i*H+H*.7, 5), 3, 7, 'frame', 1.4, 3), Hz(rr(x-7, i*H+H*.33, x+7, i*H+H*.67, 3), 6, 8, 'dark', .6, 2)]
            if k == 3: F += [Hz(rr(x-16, i*H+H*.12+t*11, x+16, i*H+H*.12+t*11+5, 2.4), 3, 6.5, 'steel', .8, 2) for t in range(4)]
    return P+wrap(F, [(79, z0), (79, z1)], 79, step=6)
def middle():
    q = 676*math.radians(30); H = B1-B0; P = []; C = [(B1-B0-327, 0), (B1-B0-327-653, .5), (B1-B0-327-1306, 0)]
    for r, (y, s) in enumerate(C):
        for j in range(3): P += hexwall((q*(j+s), y), r*4+j*2+(r == 1), 5, H-5, high=(j == 0 if s == 0 else j == 1))
    # studs in the joints between the hexagons
    for r, (y, s) in enumerate(C):
        for j in range(3): x = q*(j+s+.5); P += [Hz(rr(x-7, y-250, x+7, y+250, 3), -4, 5, 'frame', 1.6, 2)]+[Hz(rr(x-11, y+t-22, x+11, y+t+22, 4), 0, 13, 'steel', 2, 3) for t in (-190, 190)]
    S = [quarter_([(676, B0), (700, B0), (700, B1), (676, B1)], 'dark')]
    return join('enpro_silo_b', flat([S, wrap(P, [(676, B0), (676, B1)], 676, True), shaft(-3316, -1055, 8), ring(-1801), ring(-2641)]+[quarter_([(655, z-9), (680, z-14), (680, z+14), (655, z+9)], 'frame', 2, 3) for z in (B0+14, B1-14)]))

# --- louvred skirts and toothed bands of the two drums -----------------------------------------------------------------------------------------
def skirt(prof, ref, n, rows, y0, y1):
    """n windows a quarter between frames, slanted slats inside; prof is a straight cone"""
    w = ref*math.pi/2/n; P = []
    for i in range(n):
        x = w*i; P += [Hz(rr(x-9, y0-6, x+9, y1+6, 4), -6, 17, 'paint', 3, 3)]
        if i % 3 == 2: P += [Hz(rr(x+13, y0+4, x+w-13, y1-4, 8), -4, 9, 'paint', 2.4, 3), Hz(rr(x+34, y0+22, x+w-34, y1-22, 8), 8, 13, 'frame', 2, 3)]+bolts([(x+24, y1-14), (x+36, y1-14)], 9, 3.4); continue
        d = (y1-y0)/rows; P += [Wx([(y0+d*(j+.05), -3), (y0+d*(j+.3), -3), (y0+d*(j+.95), 7), (y0+d*(j+.65), 9)], x+6, x+w-6, 'frame', .9, 2) for j in range(rows)]
    return P
def tooth(x, w, y0, y1, slope, up): """a pale tooth that reaches over the dark band from its edge"""; q = [(x-w, y0), (x+w, y0), (x+w, y0+(y1-y0)*.35), (x+w-slope, y1), (x-w+slope, y1), (x-w, y0+(y1-y0)*.35)]; return ccw(q)

# --- top: housing, core, drum ------------------------------------------------------------------------------------------------------------------------
def fin(poly, t, cheeks=()):
    """upright plate at angle 0 with thicker pads"""
    return [Fy(ccw(poly), -t, t, 'paint', 2.4, 3)]+[Fy(ccw(q), -t-d, t+d, m, 1.8, 3) for q, d, m in cheeks]
def cbracket(top, dz=0):
    """the bracket that bridges the gap between two parts of the column"""
    return [Fy(ccw(top), -8, 8, 'frame', 2.4, 3)]
def housing():
    Q = [(150, -32), (234, 55), (234, 445)]; L = math.hypot(84, 87); w = 234*math.pi/4; F = []; P = [quarter_([(120, -28), (147, -28), (229, 57), (229, 445), (120, 445)], 'dark', n=36), quarter_([(.5, -32), (150, -32), (150, -20), (.5, -20)], 'frame', 1.5), quarter_([(.5, 436), (228, 436), (228, 450), (.5, 450)], 'frame', 1.5)]
    for i in range(2):
        x = w*(i+.5); a, b = x-w/2+15, x+w/2-15
        F += [Hz(rr(a, L+8, b, L+128, 10), -5, 5, 'paint', 2.4, 3), Hz(rr(a, L+134, b, L+262, 10), -5, 5, 'paint', 2.4, 3), Hz(rr(a, L+268, b, L+384, 10), -5, 5, 'paint', 2.4, 3), Hz([(x-w/2+20, 6), (x+w/2-20, 6), (x+w/2-16, L-6), (x-w/2+16, L-6)], -5, 5, 'paint', 2.4, 3)]
        if i: F += [Hz(rr(x-46, L+152, x+46, L+244, 8), 4, 10, 'frame', 2, 3)]+[lathe([(30, 0), (30, 5), (25, 8), (22, 3), (.5, 3)], (x, L+198, 9), Z, 'paint', .8, 48)]+vent((x, L+66), 50, 34, 5, 4)
        else: F += [Hz(ccw([(x-34, L+164), (x+34, L+198), (x-34, L+232)]), 4, 9, 'frame', 2, 3), Hz(rr(x-52, L+288, x+52, L+360, 8), 4, 9, 'frame', 2, 3), Hz(rr(x-44, L+296, x+44, L+352, 5), 8, 11, 'paint', 1.4, 3)]
        F += bolts([(a+12, L+20), (a+24, L+20), (b-12, L+372), (b-24, L+372)], 5, 3.2)
    P += wrap(F, Q, 234); f = [(214, 30), (254, 30), (284, 62), (284, 440), (262, 464), (214, 464)]
    for a in (0, 45): P += about(fin(f, 9, [([(214, 70), (262, 70), (262, 108), (214, 108)], 5, 'frame'), ([(214, 396), (262, 396), (262, 434), (214, 434)], 5, 'frame')]), a)
    return P
def core_top():
    Q = [(79, -1055), (174, -855), (174, -760), (108, -680), (234, -500), (234, -300), (150, -213)]; Y = np.concatenate([[0], np.cumsum([math.dist(a, b) for a, b in zip(Q, Q[1:])])]); w = 234*math.pi/4; F = []
    P = [quarter_([(40, -1055)]+[(r-5, z) for r, z in Q]+[(40, -216)], 'dark', n=36), quarter_([(.5, -224), (150, -224), (150, -213), (142, -207), (.5, -207)], 'frame', 1.5)]
    for i in range(2):
        x = w*(i+.5); box = lambda j, m, e=5: Hz(rr(x-w/2+m, Y[j]+e, x+w/2-m, Y[j+1]-e, 10), -5, 5, 'paint', 2.4, 3)
        F += [box(0, 6), box(1, 5), box(2, 6), box(3, 5), box(5, 5), Hz(rr(x-w/2+36, Y[4]+5, x+w/2-36, Y[5]-5, 8), -5, 5, 'paint', 2.4, 3), Hz(six((x, (Y[4]+Y[5])/2), 40, 74, 26), 4, 9, 'frame', 2, 3), Hz(six((x, (Y[4]+Y[5])/2), 32, 64, 22), 8, 11, 'paint', 1.4, 2)]
        F += [Hz(six((x, (Y[3]+Y[4])/2), 46, 74, 28), 4, 9, 'frame', 2, 3)] if i else vent((x, (Y[3]+Y[4])/2), 48, 52, 5, 6)
        F += [Hz(rr(x-8, Y[0]+50, x+8, Y[1]-40, 7), 4, 8, 'frame', 1.6, 3)]
    P += wrap(F, Q, 234)
    for a in (0, 45): P += about([sector([(226, -500), (236, -503), (283, -483), (283, -317), (236, -297), (226, -300)], -8.5, 8.5, 'paint', 3, 3), sector([(280, -462), (289, -458), (289, -400), (280, -396)], -5, 5, 'frame', 1.6), sector([(280, -376), (286, -374), (286, -346), (280, -344)], -5, 5, 'dark', 1)], a)
    for z in (-855, -760, -680): r = {-855: 174, -760: 174, -680: 108}[z]; P.append(quarter_([(r-8, z-7), (r+6, z-6), (r+9, z), (r+6, z+6), (r-8, z+7)], 'frame', 1.6, 3))
    # thin walkway disc on eight arms
    P += [quarter_([(297, -172), (396, -172), (399, -168), (399, -162), (396, -159), (297, -159), (294, -162), (294, -168)], 'frame', 1.2, 2), quarter_([(306, -160), (387, -160), (387, -156), (306, -156)], 'dark', .8)]
    for a in (0, 45): P += about([Fy(ccw([(222, -300), (236, -338), (250, -330), (386, -182), (386, -170), (300, -170), (252, -290)]), -9, 9, 'frame', 2.4, 3)], a)
    for a in (11, 34, 56, 79): P += about([sweep([(114, 0, -212), (114, 0, -150), (120, 0, -132), (138, 0, -122), (168, 0, -122)], 7, 'steel', n=16), lathe([(7, 0), (14, 0), (14, 8), (7, 10)], (114, 0, -209), Z, 'frame', .8, 24), lathe([(4, -4), (11, -4), (11, 6), (4, 6)], (168, 0, -122), (1, 0, 0), 'frame', .8, 24)], a)
    c = [(118, 27), (146, 27), (225, -18), (254, -42), (254, -277), (221, -322), (205, -322), (239, -270), (239, -52), (126, 0)]
    for a in (22.5, 67.5): P += about(cbracket(c)+[Fy(rr(234, z-13, 264, z+13, 3), -12, 12, 'steel', 2, 3) for z in (-60, -262)], a)
    return P
def claw():
    """hook that grips the drum from inside"""
    o = [(581, -183), (592, -184), (640, -220), (645, -555), (633, -560), (444, -366), (432, -330), (432, -262), (441, -245)]; k = [(588, -214), (622, -238), (626, -506), (458, -356), (447, -326), (447, -272), (452, -262)]
    return [Fy(ccw(o), -11, 11, 'frame', 3, 3), Fy(ccw(k), -21, 21, 'paint', 4, 3)]+[Fy(ccw([(520, -276), (600, -262), (600, -400), (520, -330)]), -23.5, 23.5, 'frame', 2, 3), Fy(rr(424, -326, 440, -272, 4), -16, 16, 'steel', 2, 3)]+[lathe([(9, -24), (9, 24), (.5, 24), (.5, -24)][:2]+[(.5, 24), (.5, -24)], (474, 0, -304), (0, 1, 0), 'steel', 1, 32)]
def top():
    A, B = (675, -1123), (553, -923); L = math.dist(A, B); S = [quarter_([A, B, (553, -383), (710, -163), (735, -163), (735, -1123)], 'dark', n=36)]; w = 553*math.pi/2; P = []
    P += skirt(None, 553, 12, 8, 84, L-22)+[Hz(rr(w*i/6+4, 8, w*(i+1)/6-4, 70, 8), -4, 9, 'paint', 2.6, 3) for i in range(6)]+[lathe([(17, 0), (17, 5), (13, 8), (10, 3), (.5, 3)], (w*(i+.5)/6+s*46, 39, 8), Z, 'frame', .8, 32) for i in range(6) for s in (-1, 1)]+[Hz(rr(0, L-16, w, L+14, 4), -4, 14, 'frame', 3, 3)]
    y0, y1 = L+20, L+540; n = 4; q = w/n
    for i in range(n):
        x = q*(i+.5); P += [Hz(rr(x-q/2+3, y0, x+q/2-3, y1-6, 6), -4, 3, 'frame', 1.6, 2)]+[Hz(rr(x+t-3, y0+130, x+t+3, y1-160, 2), 1, 6, 'dark', 1, 2) for t in (-24, 0, 24)]
        for s, ya, yb in ((1, y0, y0+112), (-1, y1-4, y1-138)): P += [Hz(tooth(x+q/2*(s < 0), 66, ya, yb, 26, s), 0, 13, 'paint', 3, 3)]+bolts([(x+q/2*(s < 0)+t, ya+s*22) for t in (-46, -32, 46)], 13, 4)
        P += [Hz(rr(x-q/2, y0-4, x+q/2, y0+26, 4), 0, 11, 'paint', 2.6, 3), Hz(rr(x-q/2, y1-30, x+q/2, y1-4, 4), 0, 11, 'paint', 2.6, 3)]
    M = math.dist((553, -383), (710, -163)); y2 = L+540
    for i in range(3):
        a, b = w*i/3, w*(i+1)/3; x = (a+b)/2; P += [Hz(rr(a+4, y2+6, b-4, y2+M*.56, 14), -4, 9, 'paint', 3, 3), Hz(rr(a+4, y2+M*.56+8, x-4, y2+M-30, 12), -4, 9, 'paint', 3, 3), Hz(rr(x+4, y2+M*.56+8, b-4, y2+M-30, 12), -4, 9, 'paint' if i % 2 else 'frame', 3, 3)]
        P += [Hz(clip(six((x, y2+82), 84, 96, 50), y2+20, y2+136), 8, 15, 'frame', 2.6, 3), Hz(clip(six((x, y2+82), 72, 84, 44), y2+30, y2+126), 14, 18, 'paint', 2, 3)]+(vent((x+70, y2+M*.77), 38, 24, 9, 3) if i % 2 else [])+bolts([(b-24, y2+24), (b-38, y2+24), (a+24, y2+M*.5), (a+38, y2+M*.5)], 9, 4)
    P += [Hz(rr(0, y2+M-24, w, y2+M-2, 4), -4, 14, 'frame', 3, 3)]
    P = wrap(P, [A, B, (553, -383), (710, -163)], 553, True)+[quarter_([(538, -392), (560, -392), (560, -374), (545, -374)], 'frame', 2, 3)]
    return join('enpro_silo_a', flat([S, P, housing(), core_top(), ring(-1080), about(claw(), 0), about(claw(), 45)]))

# --- bottom: drum, tulip end of the shaft, core, lamp claws ---------------------------------------------------------------------------------
def grab(o, inner, hoods, lamps, w):
    """dark steel arm with a pale insert, seen from the side in (radius, height)"""
    P = [Fy(ccw(o), -w, w, 'frame', 5, 3), Fy(ccw(inner), -w-5, w+5, 'paint', 3, 3)]+[Fy(rr(x-a, z-b, x+a, z+b, 5), -w-9, w+9, 'steel', 2.4, 3) for x, z, a, b in hoods]
    for x, z in lamps: P += [Wx(rr(-w+9, z-12, w-9, z+12, 5), x-6, x+10, 'dark', 1.6, 2), Wx(rr(-w+13, z-8, w-13, z+8, 4), x-8.5, x, 'lamp', 1.6, 3)]
    return P
def bottom():
    D = [(657, -3501), (540, -3391), (540, -3211), (675, -3090)]; L0 = math.dist(D[0], D[1]); L1 = math.dist(D[2], D[3]); w = 540*math.pi/2; S = [quarter_(D+[(700, -3090), (700, -3501)], 'dark', n=36)]
    P = skirt(None, 540, 12, 7, 26, L0-16)+[Hz(rr(0, 2, w, 20, 4), -4, 14, 'frame', 3, 3)]; y = L0+184; P += [q for q in moved(skirt(None, 540, 12, 7, 20, L1-28), T(0, y, 0))]+[Hz(rr(0, y+L1-22, w, y+L1-2, 4), -4, 14, 'frame', 3, 3)]
    for i in range(3):
        a, b = w*i/3, w*(i+1)/3; x = (a+b)/2; g = 46; P += [Hz(rr(a+3, L0+4, b-3, y-6, 8), -4, 8, 'paint', 3, 3), Hz(ccw([(a+30, L0+48), (a+60, L0+48), (a+72, L0+34), (b-72, L0+34), (b-60, L0+48), (b-30, L0+48), (b-30, y-52), (b-60, y-52), (b-72, y-38), (a+72, y-38), (a+60, y-52), (a+30, y-52)]), 6, 13, 'frame', 2.6, 3), Hz(rr(a+84, L0+48, b-84, y-52, 10), 12, 16, 'dark', 2, 3)]+bolts([(a+42, L0+62), (a+42, L0+76), (b-42, y-66)], 13, 4)
    P = wrap(P, D, 540, True)
    # tulip
    q = [(129, -3576), (129, -3546), (113, -3501), (79, -3316)]; P += [quarter_([(40, -3574)]+[(r-4, z) for r, z in q]+[(40, -3316)], 'dark', n=30), quarter_([(.5, -3580), (122, -3580), (129, -3574), (129, -3566), (.5, -3566)], 'frame', 1.6, 3)]; u = 113*math.pi/2; Y = [0, 30, 30+math.dist(q[1], q[2])]
    P += wrap([Hz(rr(u*i/2+3, Y[2]+5, u*(i+1)/2-3, Y[2]+180, 9), -5, 4, 'paint', 2, 3) for i in range(2)]+[Hz(six((u*(i+.5)/2, Y[2]+88), 24, 58, 18), 3, 7, 'frame', 1.6, 3) for i in range(2)]+[Hz(rr(u*i/3+3, 34, u*(i+1)/3-3, Y[2]-4, 5), -5, 4, 'paint', 1.8, 3) for i in range(3)], q, 113, step=5)+[quarter_([(108, -3509), (120, -3507), (122, -3501), (118, -3495), (104, -3493)], 'frame', 1.6, 3), quarter_([(74, -3330), (90, -3328), (94, -3320), (94, -3308), (88, -3304), (70, -3304)], 'frame', 1.6, 3)]
    # core with eight deep ribs
    q = [(234, -4568), (234, -3870), (150, -3783)]; v = 234*math.pi/4; F = []; H = 698
    P += [quarter_([(120, -4566), (229, -4566), (229, -3870), (146, -3786), (120, -3786)], 'dark', n=36), quarter_([(.5, -3793), (150, -3793), (150, -3783), (142, -3777), (.5, -3777)], 'frame', 1.5), quarter_([(.5, -4574), (230, -4574), (240, -4566), (240, -4552), (.5, -4552)], 'frame', 2, 3)]
    for i in range(2):
        x = v*(i+.5); F += [Hz(rr(x-v/2+36, 22, x+v/2-36, 330, 8), -5, 5, 'paint', 2.4, 3), Hz(rr(x-v/2+36, 338, x+v/2-36, H-4, 8), -5, 5, 'paint', 2.4, 3), Hz(rr(x-v/2+5, H+4, x+v/2-5, H+116, 10), -5, 5, 'paint', 2.4, 3)]
        F += [Hz(six((x, 180 if i else 510), 40, 130, 28), 4, 9, 'frame', 2, 3), Hz(six((x, 180 if i else 510), 32, 118, 24), 8, 11, 'paint', 1.4, 3)]+vent((x, 540 if i else 180), 38, 62, 5, 7)+bolts([(x-44, 40), (x-32, 40), (x+44, 672), (x+32, 672)], 5, 3.4)
    P += wrap(F, q, 234)
    for a in (0, 45):
        P += about([sector([(226, -4566), (238, -4566), (283, -4490), (283, -3890), (236, -3867), (226, -3870)], -8.5, 8.5, 'paint', 3, 3), sector([(280, -4440), (289, -4434), (289, -4210), (280, -4204)], -5, 5, 'frame', 1.6), sector([(280, -4120), (289, -4114), (289, -3960), (280, -3954)], -5, 5, 'frame', 1.6)]+[sector([(286, z-3), (291, z-3), (291, z+3), (286, z+3)], -3.4, 3.4, 'steel', .8) for z in range(-4410, -4220, 18)], a)
    c = [(84, -3485), (108, -3485), (200, -3560), (226, -3581), (226, -3790), (196, -3836), (178, -3836), (213, -3780), (213, -3590), (92, -3506)]
    for a in (22.5, 67.5): P += about(cbracket(c)+[Fy(rr(207, z-12, 236, z+12, 3), -12, 12, 'steel', 2, 3) for z in (-3602, -3772)], a)
    P += [quarter_([(196, -3860), (367, -3860), (371, -3855), (371, -3847), (367, -3842), (196, -3842)], 'frame', 1.6, 2), quarter_([(244, -3843), (357, -3843), (357, -3839), (244, -3839)], 'dark', .8)]
    for a in (0, 45): P += about([Fy(ccw([(228, -3962), (296, -3896), (356, -3862), (356, -3856), (228, -3856)]), -7, 7, 'frame', 2, 3)], a)
    P += about(grab([(510, -3044), (680, -3044), (680, -3096), (630, -3483), (628, -3542), (451, -3542), (436, -3523), (436, -3183), (415, -3125), (415, -3109), (424, -3094), (496, -3047)], [(524, -3076), (648, -3076), (606, -3460), (606, -3506), (480, -3506), (466, -3490), (466, -3190), (452, -3126)], [(560, -3130, 40, 16), (540, -3440, 40, 16)], [(436, -3260), (436, -3440)], 34), 45)
    P += about(grab([(458, -3774), (623, -3774), (627, -3935), (484, -4066), (462, -4080), (408, -3966), (408, -3944), (448, -3888), (448, -3789)], [(478, -3802), (600, -3802), (603, -3922), (478, -4032), (440, -3956), (474, -3900)], [(540, -3850, 36, 14)], [(448, -3838)], 34), 45)
    P += about([Fy(ccw([(226, -3930), (296, -3900), (420, -3930), (420, -3968), (300, -3950), (226, -3990)]), -12, 12, 'frame', 3, 3), Fy(rr(398, -3976, 432, -3922, 4), -20, 20, 'steel', 2.4, 3)], 45)
    return join('enpro_silo_c', flat([S, P, ring(-3290)]))

_xy = lambda r, a: (r*math.cos(math.radians(a)), r*math.sin(math.radians(a)))
def _tube(r0, r1, z0, z1, step=30): return [('column', [_xy(r0, a), _xy(r1, a), _xy(r1, a+step), _xy(r0, a+step)], z0, z1) for a in range(0, 360, step)]
def _rod(r, z0, z1): return [('column', [_xy(r, a) for a in range(0, 360, 30)], z0, z1)]
TOP = _rod(234, -20, 450)+_rod(234, -500, -213)+_rod(150, -1055, -500)+_tube(553, 720, -923, -383)+_tube(294, 399, -172, -158)+[('column', [(x*c-y*s, x*s+y*c) for x, y in ((434, -20), (640, -20), (640, 20), (434, 20))], -540, -190) for c, s in [(math.cos(math.radians(a)), math.sin(math.radians(a))) for a in range(0, 360, 45)]]
MIDDLE = _tube(672, 700, B0, B1)+_rod(80, -3316, -1055)
BOTTOM = _tube(540, 690, -3391, -3211)+_rod(125, -3576, -3316)+_rod(240, -4568, -3783)+_tube(240, 371, -3860, -3842)+[('column', [(x*c-y*s, x*s+y*c) for x, y in ((430, -36), (640, -36), (640, 36), (430, 36))], z0, z1) for z0, z1 in ((-3540, -3046), (-4060, -3776)) for c, s in [(math.cos(math.radians(a)), math.sin(math.radians(a))) for a in range(45, 360, 90)]]
