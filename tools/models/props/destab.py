# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Alpha Labs and Delta wrecks and rigs: the smashed tram door, the bell of the destabiliser and the cap of its shaft."""
from cranes import *

# --- smashed tram door ---------------------------------------------------------------------------------------------------------------------
def sheet(path, left, right, thick=3.4, bow=0, seed=1, ragged=5, mat='paint', across=3, along=5, dent=3.2):
    """A bent steel plate, torn at its free end: a few flat facets with creases between them, not a soft cloth.
    path: (y, z) from the hinge to the tip; left, right: x of its edges along the path; bow: how far the middle stands out; ragged: size of the teeth at the torn end"""
    G = np.random.default_rng(seed); q = np.array(path, float); k = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))]); k /= k[-1]; t = np.linspace(0, 1, along); p = np.stack([np.interp(t, k, q[:, i]) for i in (0, 1)], 1)
    e = np.linspace(0, 1, len(left)); a, b = np.interp(t, e, left), np.interp(t, e, right); d = np.gradient(p, axis=0); d /= np.linalg.norm(d, axis=1)[:, None]; n = np.stack([d[:, 1], -d[:, 0]], 1); s = np.linspace(0, 1, across+1); s[1:-1] += G.uniform(-.09, .09, across-1)
    hit = G.normal(size=(along, across+1))*dent*np.clip(t*2-.6, 0, 1)[:, None]; tooth = G.uniform(-1, 1, across+1)*ragged; nick = G.uniform(-1, 1, (along, 2))*ragged*.4*t[:, None]; rings = []
    for i in range(along):
        x0, x1 = a[i]+nick[i, 0], b[i]+nick[i, 1]; x = x0+(x1-x0)*s; off = bow*4*s*(1-s)*t[i]+hit[i]
        end = tooth*(i == along-1)+tooth*.3*(i == along-2)
        rings.append([(x[j], *(p[i]+d[i]*end[j]+n[i]*(off[j]+h))) for h in (thick/2, -thick/2) for j in (range(across+1) if h > 0 else range(across, -1, -1))])
    o = loft('plate', rings, mat); return bevel(o, .55, 2, 7)
def ragged_ring(seed, w, h, n, amp):
    G = np.random.default_rng(seed); return [((w+G.uniform(-amp, amp))*(1 if abs(math.cos(a)) > .75 else 1.02*abs(math.cos(a))/.75)*(1 if math.cos(a) > 0 else -1), 206+(h+G.uniform(-amp, amp))*(1 if abs(math.sin(a)) > .7 else abs(math.sin(a))/.7)*(1 if math.sin(a) > 0 else -1)) for a in np.linspace(0, 2*math.pi, n, endpoint=False)+.04]
def smashed_door():
    P = []
    # what still stands: two posts, a head and a sill, with long plain panels on the outside
    for s in (1, -1):
        P += [Hz(rr(min(s*110, s*127), -51, max(s*110, s*127), 55, 1.6), 0, 448, 'frame', 1, 3)]
        for z0, z1 in ((16, 160), (184, 432)): P += [Wx(rr(-40, z0, -4, z1, 3), s*126, s*128, 'paint', .7, 3), Wx(rr(4, z0, 44, z1, 3), s*126, s*128, 'paint', .7, 3)]
        P += [Wx(rr(-46, 165, 50, 179, 2), s*126, s*128.4, 'steel', .7, 3)]
    P += [Hz(rr(-111, -49.6, 111, 54, 1), 0, 50, 'frame', 1.2, 3), Hz(rr(-111, -49.6, 111, 54, 1), 404, 447.4, 'frame', 1.2, 3)]
    P += [Fy(rr(s*60-44, 9, s*60+44, 41, 3), -51, -48.6, 'paint', .8, 3) for s in (1, -1)]+[Fy(rr(s*80-26, 414, s*80+26, 438, 3), -51, -48.6, 'paint', .8, 3) for s in (1, -1)]
    # back skin with the hole punched through it, its lips bent to the front
    back = Fy(rr(-111, 49, 111, 405, .5), 46, 53, 'paint', 0); hole = ragged_ring(5, 39, 50, 26, 5); cut(back, Fy(hole, 30, 70, 'dark', 0)); P += [bevel(back, .7, 2, 40)]
    for x0, x1, z0, z1 in ((-104, -50, 60, 238), (-44, 44, 60, 146), (50, 104, 60, 238), (-104, -50, 254, 396), (-44, 44, 266, 396), (50, 104, 254, 396)): P += [Fy(rr(x0, z0, x1, z1, 5), 52, 55, 'paint', .9, 3)]
    # ribs inside, bent beside the hole
    for s in (1, -1):
        P += [loft('rib', [[(s*(x-4+b), -34+c, z), (s*(x+4+b), -34+c, z), (s*(x+4+b), 47, z), (s*(x-4+b), 47, z)][::s] for z, x, b, c in ((49, 48, 0, 0), (110, 48, 0, 2), (150, 48, 3, 10), (190, 48, 7, 20), (222, 48, 6, 18), (262, 48, 2, 6), (300, 48, 0, 0), (405, 48, 0, 0))], 'frame')]
        for z in (152, 246, 330): P += [Hz(rr(min(s*50, s*111), -26, max(s*50, s*111), 47, .6), z-4, z+4, 'frame', .8, 3)]
        P += [Fy(rr(min(s*51, s*110), 50, max(s*51, s*110), 404, .5), 36, 40, 'dark', .3)]
        P += [Wx([(-19, 160), (-8, 149), (44, 149), (44, 264), (0, 264), (-16, 250)], s*41, s*45.4, 'steel', .6, 2)]
    P += [Hz(rr(-46, -14, 46, 47, .6), 145, 151, 'steel', .7, 3), Hz(rr(-46, -20, 46, 47, .6), 262, 268, 'steel', .7, 3)]
    # pipes and cables in the pockets
    G = np.random.default_rng(11)
    for s in (1, -1):
        for k, (x, r, m) in enumerate(((60, 5, 'steel'), (73, 6.5, 'accent'), (87, 4.4, 'frame'), (99, 5.4, 'steel'))):
            zz = (54, 110, 150, 200, 240, 320, 400); P += [sweep(smooth([(s*(x+G.uniform(-2, 2)*(0 < i < 6)), 24-(k % 2)*9+G.uniform(-3, 3)*(0 < i < 6), z) for i, z in enumerate(zz)], 60), r, m, n=20)]
            P += [bevel(cyl('collar', (s*x, 24-(k % 2)*9, z), Z, r+2.4, 7, 28, 'dark'), .7, 2) for z in (76, 306, 376)]
        for k in range(5): x, z, l = s*G.uniform(56, 106), (242, 326)[k % 2], G.uniform(24, 58); y = G.uniform(-20, 6); P += [sweep(smooth([(x, y, z), (x+2, y-4, z-l*.4), (x+G.uniform(-7, 7), y-7, z-l)], 26), 1.1, 'rubber', n=10), bevel(cyl('end', (x, y, z-3), Z, 2, 4, 14, 'steel'), .4, 2)]
    # torn plates
    P += [sheet([(-49.6, 412), (-54, 385), (-72, 340), (-100, 295), (-132, 254), (-140, 238)], [-84, -92, -102, -110, -112, -106], [-49, -48, -47, -47, -50, -58], bow=7, seed=2), sheet([(-49.6, 412), (-53, 388), (-64, 345), (-80, 300), (-91, 262), (-95, 240)], [49, 46, 48, 52, 56, 57], [86, 96, 106, 112, 113, 104], bow=11, seed=3)]
    P += [sheet([(-49, 446), (-50, 410), (-48, 360), (-40, 320), (-30, 290), (-36, 266)], [-38, -38, -36, -34, -31, -18], [38, 38, 36, 34, 31, 18], thick=5, bow=4, seed=4, ragged=3)]
    P += [sheet([(-49, 44), (-56, 60), (-72, 84), (-96, 112), (-118, 134), (-130, 152)], [-112, -112, -112, -112, -110, -92], [-17, -17, -19, -23, -40, -66], bow=6, seed=7, ragged=11), sheet([(-49, 44), (-54, 58), (-64, 80), (-90, 104), (-124, 126), (-142, 140)], [17, 17, 20, 30, 46, 72], [112, 112, 113, 116, 112, 94], bow=9, seed=9, ragged=11)]
    side = sheet([(-46, 0), (-60, 14), (-82, 26), (-98, 44), (-104, 62)], [168, 170, 172, 176, 180], [246, 248, 246, 240, 226], bow=5, seed=12, ragged=7); P += moved([side], Matrix(((0, 0, -1, 114), (0, 1, 0, 0), (1, 0, 0, 0), (0, 0, 0, 1))))
    # badge on the tongue, rivets only along the two hinges
    P += [Fy(rr(-20, 384, 20, 436, 5), -53.4, -50.4, 'frame', .8, 3), Fy(rr(-8, 392, 8, 428, 7), -54.6, -53, 'dark', .5, 3)]
    P += [bolt((s*x, -49.8, z), (0, -1, 0), 2.2, 1.6, 'steel', 'hex') for s in (1, -1) for x, z in ((24, 6), (60, 5), (96, 5), (54, 444), (106, 444))]
    return join('tram_smashdoor', flat(P))
SMASHED = [((-128, -51, 0), (128, 55, 50)), ((-128, -51, 404), (128, 55, 448)), ((-128, -51, 50), (-44, 55, 404)), ((44, -51, 50), (128, 55, 404)), ((-44, 30, 50), (44, 55, 150)), ((-44, -30, 262), (44, 55, 404)), ((-112, -120, 60), (-20, -51, 130)), ((20, -120, 60), (112, -51, 130)), ((-110, -125, 250), (-48, -51, 380)), ((50, -95, 250), (112, -51, 380))]

# --- bell of the destabiliser: a turning drum along y with green panels between eight ribs ---------------------------------------------------
def bell():
    A = lambda o: moved(flat(o), R(-90, 'X')); n = 160
    Q = [lathe([(.01, 0), (54.6, 0), (56, 1.4), (56, 16), (55, 17), (52, 17.4), (52, 21.6), (55, 22), (56, 23), (56, 34), (55, 35), (51, 35.4), (50.6, 50), (49.4, 62), (46.9, 78), (46.4, 82), (49, 82.4), (49.9, 83.4), (49.4, 86), (45.6, 95.4), (44.6, 96), (41, 96), (40, 93), (.01, 92.4)], (0, 0, 0), Z, 'frame', 0, n)]
    Q += [lathe([(50, 38), (51.8, 38.6), (51.4, 50), (50.2, 62), (48, 76.4), (46, 77)], (0, 0, 0), Z, 'paint', 0, n)]   # one smooth green shell under the ribs
    for k in range(8):
        w = 5 if k % 2 else 8.4
        rib = Wx([(48, 34), (55.4, 34.6), (55.2, 52), (53.8, 66), (50.6, 81), (49.6, 82.8), (44, 82.8), (44, 60)], -w, w, 'frame', 1, 3)
        Q += turned([moved([rib], Matrix(((1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1))))][0:1], 22.5+k*45)
    for k in range(0, 8, 2): Q += turned([disc((0, 54.9, 58), (0, 1, 0), 4.6, 2, 'dark', .5, 36), disc((0, 55.6, 58), (0, 1, 0), 2.6, 1.8, 'steel', .4, 28)], 22.5+k*45)
    Q += [lathe([(30, 91.6), (33, 95), (36, 95), (38, 91.6)], (0, 0, 0), Z, 'steel', 0, n), lathe([(.01, 92), (12, 92), (13, 96), (11, 97.4), (.01, 97.4)], (0, 0, 0), Z, 'dark', 0, 72)]
    Q += [Hz(rr(-2.2, 20, 2.2, 47, 1), -.9, .6, 'steel', .4, 3)]+turned([Hz(rr(-2.2, 20, 2.2, 47, 1), -.9, .6, 'steel', .4, 3)], 120)+turned([Hz(rr(-2.2, 20, 2.2, 47, 1), -.9, .6, 'steel', .4, 3)], 240)
    Q += [disc((0, 0, -1.4), Z, 10, 2, 'steel', .6, 64)]
    return join('epdbell', A(Q))
BELL = [((-52, 0, -22), (52, 36, 22)), ((-22, 0, -52), (22, 36, 52)), ((-39, 0, -39), (39, 80, 39)), ((-32, 80, -32), (32, 97, 32))]

# --- cap of the shaft: an eight-sided mouth, two window arms, a switch box on each side and a bent hood on top -------------------------------
def shaft_cap():
    O = [(-56.4, 0), (56.4, 0), (67.4, 15), (82, 44), (82, 147), (67.4, 176), (59, 179), (-59, 179), (-67.4, 176), (-82, 147), (-82, 44), (-67.4, 15)]; I = [(-32, 32), (32, 32), (48, 64), (48, 128), (32, 160), (-32, 160), (-48, 128), (-48, 64)]
    ring_ = Fy(O, -9, 0, 'frame', 0); cut(ring_, Fy(I, -20, 20, 'dark', 0)); P = [bevel(ring_, 1.2, 3, 25)]
    J = inset(I, -7); lip = Fy(J, -11.4, -8, 'steel', 0); cut(lip, Fy(I, -20, 20, 'dark', 0)); P += [bevel(lip, .6, 2, 25)]
    # warning stripes: flat plates on the lip
    for i in range(8):
        a, b = Vector(I[i]), Vector(I[(i+1) % 8]); c, d = Vector(J[i]), Vector(J[(i+1) % 8]); L = (b-a).length; n = max(2, round(L/9)); sk = .5/n
        for k in range(n):
            f = lambda p, q, t: tuple(p+(q-p)*min(1, max(0, t))); m = 'accent' if k % 2 else 'dark'
            P += [Fy(inset([f(a, b, k/n), f(a, b, (k+1)/n), f(c, d, (k+1)/n+sk*(k < n-1)), f(c, d, k/n+sk*(k > 0))], .25), -12, -11, m, .12)]
    for s in (1, -1):
        # arm: an upright wall with a tall window, slanted walls above and below with small ones
        wall = Wx([(-105, 48), (-101, 44), (0, 44), (0, 147), (-101, 147), (-105, 143)], s*74, s*82, 'paint', 0); cut(wall, Wx(rr(-93, 56, -51, 134, 4), s*60, s*100, 'dark', 0)); P += [bevel(wall, 1.1, 3, 25)]
        fr = Wx(rr(-96, 53, -48, 137, 5), s*81, s*83.6, 'frame', 0); cut(fr, Wx(rr(-92, 57, -52, 133, 3.4), s*60, s*100, 'dark', 0)); P += [bevel(fr, .7, 3, 25)]
        for up in (0, 1):
            Zz = lambda z: 191-z if up else z
            A, B, C, D = (s*67.4, Zz(15)), (s*82, Zz(45)), (s*74, Zz(48)), (s*60.2, Zz(19)); e = lambda u, v: tuple(Vector(A)+(Vector(B)-Vector(A))*u+(Vector(D)-Vector(A))*v)
            q = [(*A, -73), (*B, -103), (*C, -103), (*D, -73)]; w = loft('slant', [[(x, 0, z) for x, z in (A, B, C, D)], [(x, y, z) for x, z, y in q]], 'paint')
            hole = loft('hole', [[(e(.2, -.6)[0], -40, e(.2, -.6)[1]), (e(.8, -.6)[0], -40, e(.8, -.6)[1]), (e(.8, -.6)[0], -84, e(.8, -.6)[1]), (e(.2, -.6)[0], -66, e(.2, -.6)[1])], [(e(.2, 1.6)[0], -40, e(.2, 1.6)[1]), (e(.8, 1.6)[0], -40, e(.8, 1.6)[1]), (e(.8, 1.6)[0], -84, e(.8, 1.6)[1]), (e(.2, 1.6)[0], -66, e(.2, 1.6)[1])]], 'dark')
            cut(w, hole); P += [bevel(w, .9, 3, 25)]
        # switch box with a big knob
        P += [Hz([(s*x, y) for x, y in ([(80, -38), (92, -38), (98, -24), (98, -10), (104, -8), (104, 0), (80, 0)])], 55, 143, 'paint', 1.6, 3), Hz([(s*x, y) for x, y in ([(80, -43), (91.9, -43.4), (99, -25), (99, -14), (80, -14)])], 75, 88, 'frame', 1.2, 3), Hz([(s*x, y) for x, y in ([(80, -43), (91.9, -43.4), (99, -25), (99, -14), (80, -14)])], 112, 125, 'frame', 1.2, 3)]
        P += [Wx([(-13, 57), (0, 54.4), (0, 144), (-13, 141)], s*100, s*107, 'frame', 1.2, 3), bevel(cyl('knob', (s*96, -20, 100), Vector((s, -.35, 0)), 9, 14, 48, 'dark'), 1.6, 3), bevel(cyl('knob', (s*102.6, -22.2, 100), Vector((s, -.35, 0)), 6.2, 4, 40, 'steel'), .9, 3)]
    P += [Wx(rr(-96, 48.6, -60, 52, .8), 81.4, 83.2, 'steel', .4, 2), Wx(rr(-92, 48.9, -86, 51.7, .6), 82.8, 83.8, 'lamp', .3), Wx(rr(-72, 48.9, -66, 51.7, .6), 82.8, 83.8, 'lamp', .3)]
    P += [Fy(rr(-26, 8, 26, 20, 2), -11, -8, 'dark', .5, 3)]+[bolt((x, -9, z), (0, -1, 0), 1.8, 1.4, 'steel', 'hex') for x, z in ((-60, 30), (60, 30), (-62, 161), (62, 161))]
    # hood: a bent sheet standing on the ring, open to the back
    def half(z, w, d, y): return [(w*math.sin(a), y-d*math.cos(a)**.8 if abs(a) < 1.57 else y, z+(1-math.cos(a))*0) for a in np.linspace(-math.pi/2, math.pi/2, 41)]
    out = [half(176, 58, 36, 0), half(196, 55, 66, 0), half(226, 53, 74, 0), half(262, 51, 77, 0), half(271, 50, 75, 0)]; inn = [[(x*.93, y*.95+(0 if i in (0, 40) else 0), z) for i, (x, y, z) in enumerate(r)] for r in out]
    P += [bevel(loft('hood', [a+b[::-1] for a, b in zip(out, inn)], 'steel'), .7, 2, 35)]
    P += [sweep([(x*1.004, y*1.006, z) for x, y, z in half(z, w, d, 0)], .9, 'frame', n=10) for z, w, d in ((206, 54.4, 68.6), (262, 51, 77))]
    return join('shaftcap', flat(P))
CAP = [((-82, -11, 0), (82, 0, 32)), ((-82, -11, 160), (82, 0, 180)), ((48, -11, 32), (82, 0, 160)), ((-82, -11, 32), (-48, 0, 160))]+[((min(s*74, s*82), -105, 44), (max(s*74, s*82), 0, 147)) for s in (1, -1)]+[((min(s*82, s*107), -40, 55), (max(s*82, s*107), 0, 143)) for s in (1, -1)]+[((-55, -74, 180), (55, -40, 272))]
