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
def buckle(parts, y0=20, y1=44, step=9):
    """pushes the back of the door in round the hole: a broad dent with folds running through it. Whatever lies deeper than y0 stays straight"""
    f = lambda x, z: 14*math.exp(-(x/64)**2-((z-206)/92)**2)+11*abs(math.sin((x*.7+z)/33+1.3*math.sin(z/64)))*math.exp(-(x/96)**4-((z-215)/165)**4)
    for o in parts:
        if max(v.co.y for v in o.data.vertices) < y0+4: continue
        bm = bmesh.new(); bm.from_mesh(o.data)
        for a, i in ((0, (-108, 109)), (2, (56, 400))):
            lo, hi = min(v.co[a] for v in bm.verts), max(v.co[a] for v in bm.verts); n = [0, 0, 0]; n[a] = 1
            for q in np.arange(*i, step):
                if lo+.5 < q < hi-.5: c = [0, 0, 0]; c[a] = q; bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=c, plane_no=n, dist=1e-4)
        for v in bm.verts: v.co.y -= f(v.co.x, v.co.z)*min(1, max(0, (v.co.y-y0)/(y1-y0)))
        bmesh.ops.triangulate(bm, faces=[p for p in bm.faces if len(p.verts) > 4]); bm.to_mesh(o.data); bm.free()
    return parts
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
    P = buckle(flat(P))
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

# --- the destabiliser itself: a heavy gun on a yoke, its muzzle turning in front --------------------------------------------------------------
def hull(name, secs, mat, p=3.4, n=72, e=.8, seg=2):
    """Rounded body along y. secs: (y at the top, top z, y at the bottom, bottom z, half width)"""
    A = [(math.copysign(abs(math.cos(a))**(2/p), math.cos(a)), math.copysign(abs(math.sin(a))**(2/p), math.sin(a))) for a in np.linspace(0, 2*math.pi, n, endpoint=False)]
    return bevel(loft(name, [[(-u*w, (y0+y1)/2+v*(y0-y1)/2, (z0+z1)/2+v*(z0-z1)/2) for u, v in A] for y0, z0, y1, z1, w in secs], mat), e, seg, 30)
def along(o, z=0): return moved(flat(o), T(0, 0, z) @ R(-90, 'X'))
def stripes(c, s, r0, r1, n, h=.7):
    """ring of black and yellow plates on a face that looks along x"""
    P = []
    for k in range(n):
        a, b = 2*math.pi*k/n, 2*math.pi*(k+1)/n-.01; q = [(c[1]+r*math.cos(t), c[2]+r*math.sin(t)) for r, tt in ((r0, (a, (a+b)/2, b)), (r1, (b+.12, (a+b)/2+.12, a+.12))) for t in tt]
        P += [Wx(ccw(q), min(c[0], c[0]+s*h), max(c[0], c[0]+s*h), 'accent' if k % 2 else 'dark', .1)]
    return P
def gun():
    n = 144; P = [hull('shell', [(-49, 134, -49, 84, 31), (-45, 139.6, -45, 78, 37), (0, 135.6, 0, 46, 42), (36, 132.4, 36, 28, 42), (54, 130, 54, 19, 41), (68, 116, 66, 30, 37), (73, 110, 72, 38, 34)], 'paint', 2.9)]
    # barrel: thick sleeve with a deep mouth, one collar at the root
    P += along([lathe([(.01, -84), (19, -84), (19, -92), (20, -94), (26.4, -95), (28, -93.6), (29.4, -66), (30, -52), (30, -46), (.01, -46)], (0, 0, 0), Z, 'steel', 0, n), ring(29.6, 32, -57, -50, 'frame', .8, n), ring(28.4, 29.9, -84, -81, 'frame', .4, n), disc((0, 0, -83), (0, 0, -1), 13, 5, 'dark', .8, 64), disc((0, 0, -87), (0, 0, -1), 6, 3, 'steel', .6, 48)], 110)
    P += [o for k in range(6) for o in along(turned([bolt((23.2, 0, -94.7), (0, 0, -1), 1.5, 1.1, 'steel', 'hex')], 30+60*k), 110)]
    # lower body, belly plate and foot
    P += [Wx([(-97, 17), (-98.6, 55), (-84, 80), (-60, 81), (-30, 75), (12, 62), (50, 42), (53, 18), (35, 14.6), (-40, 14.4)], -36, 36, 'frame', 5, 4)]
    P += [Wx([(-66, 38), (-40, 45), (4, 44), (34, 31), (2, 27), (-28, 21), (-60, 21)], -41.6, 41.6, 'paint', 1.6, 3)]
    P += [lathe([(.01, 2), (21, 2), (22.6, 3.4), (22.6, 8), (25, 11), (25, 17), (.01, 17)], (0, -2, 0), Z, 'steel', 0, 96)]
    P += [Fy(rr(-20, 24, 20, 50, 3), -99.4, -96, 'paint', 1, 3)]+[Fy(rr(-15, z, 15, z+2.4, .8), -100.4, -99, 'dark', .4) for z in (29, 34, 39, 44)]
    # an arm on each side that runs back into a drum
    for s in (1, -1):
        X_ = lambda q, a, b, m, e=.4, g=2: Wx(q, min(s*a, s*b), max(s*a, s*b), m, e, g)
        P += [X_([(-47, 98), (-8, 104), (12, 92), (15, 64), (30, 52), (50, 55), (61, 74), (54, 97), (26, 112), (-8, 128), (-47, 128)], 34, 59, 'paint', 3, 4), X_([(-42, 103), (-12, 108), (-12, 122), (-42, 122)], 58, 60.2, 'frame', .8, 3)]
        P += [bevel(cyl('drum', (34 if s > 0 else -61.5, 37, 75), X, 25, 27.5, 96, 'frame'), 1.2, 3), *stripes((s*61.3, 37, 75), s, 17.6, 22.6, 24), disc((s*61, 37, 75), (s, 0, 0), 15, 2.2, 'paint', .8, 72), disc((s*63, 37, 75), (s, 0, 0), 5, 1, 'steel', .4, 6)]
        P += [Fy(rr(min(s*38, s*56), 103, max(s*38, s*56), 123, 2), -49, -46, 'dark', .6, 3)]+[bolt((s*60, y, z), (s, 0, 0), 1.2, .9, 'steel', 'hex') for y, z in ((-39, 105.4), (-39, 119.6), (-15, 109.6), (-15, 119.6))]
    # rear port with its yellow band
    P += along([lathe([(.01, 66), (37, 66), (37, 73), (35.6, 75), (34.6, 80), (31.4, 100.6), (30, 102), (25, 102), (24, 100.6), (24, 95), (.01, 95)], (0, 0, 0), Z, 'steel', 0, n), lathe([(33.6, 84), (34.7, 84.2), (33.2, 93.4), (32.2, 93.6)], (0, 0, 0), Z, 'accent', 0, n), disc((0, 0, 94), Z, 12, 4, 'dark', .8, 64), ring(16, 19, 94, 97, 'frame', .5, 72)], 74)
    # on the back: a vent, a service lid and, on one side only, a cable that runs to the barrel
    P += [moved([Hz(rr(-13, -34, 13, -4, 3), -1.4, 1.2, 'frame', .8, 3)]+[Hz(rr(-10, y, 10, y+2.6, .8), .8, 2, 'dark', .4) for y in (-30, -24.6, -19.2, -13.8)], T(0, 0, 135.7) @ R(-5.2, 'X')), moved([Hz(rr(-10, 8, 12, 38, 3), -1.4, 1, 'paint', .7, 3)], T(0, 0, 135.4) @ R(-5.2, 'X'))]
    P += [sweep(smooth([(33, 26, 112), (31, 10, 127), (30, -20, 131), (27, -44, 134), (22, -54, 131), (18, -60, 124)], 60), 2.2, 'rubber', n=18), sweep(smooth([(38, 24, 108), (36, 8, 122), (35, -20, 127.6), (32, -44, 129), (26, -54, 126), (23, -62, 121)], 60), 1.6, 'rubber', n=16)]
    P += [moved([Hz(rr(24, -2, 40, 2, 1), -2, 2.8, 'steel', .5, 3)], T(0, y, z) @ R(24, 'Y')) for y, z in ((-10, 142), (-34, 144))]
    return join('destabmain', flat(P))
GUN = [((-32, -95, 82), (32, -47, 139)), ((-42, -49, 60), (42, 73, 136)), ((-36, -98, 14), (36, 53, 78)), ((-60, -47, 98), (60, 20, 128)), ((-63, 12, 50), (63, 62, 100)), ((-34, 66, 42), (34, 102, 108)), ((-23, -26, 2), (23, 22, 16))]
def yoke():
    P = []
    for s in (1, -1):
        X_ = lambda q, a, b, m, e=.4, g=2: Wx(q, min(s*a, s*b), max(s*a, s*b), m, e, g)
        P += [X_([(0, -101.6), (30, -101.6), (53, -60), (52, 0), (0, 0)], 45, 74, 'paint', 2, 4), X_([(6, -94), (26, -94), (46, -57), (46, -34), (6, -34)], 73.4, 75.2, 'frame', .8, 3), X_(rr(14, -26, 38, -8, 3), 73.4, 75, 'dark', .6, 3)]
        P += [disc((s*60, 52.6, z), (0, 1, 0), 5, 2, 'steel', .6, 40) for z in (-18, -44)]+[Fy(rr(min(s*49, s*70), -52, max(s*49, s*70), -10, 3), 51.4, 53.4, 'frame', .7, 3)]
        P += [bolt((s*75, y, z), (s, 0, 0), 1.3, .9, 'steel', 'hex') for y, z in ((10, -90), (24, -90), (42, -38), (10, -38))]
        P += [bevel(cyl('pin', (41 if s > 0 else -49, 44, -48), X, 14, 8, 72, 'steel'), .9, 3)]
    P += [hull('block', [(1, -20, 1, -74, 46), (46, -16, 40, -79, 46), (56, -13, 48, -82, 44), (100, -28, 78, -93, 35), (105, -32, 80.6, -91, 32)], 'paint', 3.6)]
    # front face: a sunk round seat for the gun and a lip above it
    a = math.atan2(105-80.6, 91-32); F = T(0, 92.8, -61.5) @ R(-90, 'X') @ R(math.degrees(a), 'X')
    P += [moved([ring(20, 26, -3, 2.6, 'steel', .9, 96), disc((0, 0, -1), Z, 20.6, 2.4, 'dark', .4, 72), disc((0, 0, .8), Z, 9, 3, 'steel', .7, 48)]+[o for k in range(6) for o in turned([bolt((23, 0, 2.5), (0, 0, 1), 1.5, 1, 'steel', 'hex')], 60*k)], F)]
    P += [sweep(smooth([(38, 30, -14), (37, 58, -20), (34, 80, -30), (31, 96, -45), (23, 97, -58)], 50), 2, 'rubber', n=18), sweep(smooth([(43, 28, -20), (43, 58, -27), (39, 80, -38), (35, 92, -50), (25, 95, -62)], 50), 1.6, 'rubber', n=16)]
    return join('destabase', flat(P))
YOKE = [((s*60-15, 0, -101), (s*60+15, 52, 0)) for s in (1, -1)]+[((-45, 0, -80), (45, 56, -16)), ((-36, 56, -90), (36, 98, -24))]
def muzzle():
    n = 144; Q = [ring(18, 24, 26.4, 40, 'steel', .9, n)]
    Q += [ring(23.6, 24.6, 30.4, 32, 'frame', .3, n)]
    for k in range(3):
        arm = [loft('arm', [[(x*w, -y*g, z) for x, y in ((-6, 17.6), (-6, 22), (-3, 25), (3, 25), (6, 22), (6, 17.6))] for z, w, g in ((0, .94, 1.0), (27, 1, 1.03), (34, 1.04, 1.06), (40, .9, .98))], 'paint')]
        arm = [bevel(arm[0], .8, 3, 25), Hz(rr(-3.6, -25.2, 3.6, -20, .8), -.6, 2, 'dark', .4), bolt((0, -25.8, 33.6), (0, -1, 0), 1.3, .9, 'steel', 'hex')]
        if k: arm += [Fy([(x, 12), (x+1.8, 12), (x+3.4, 18), (x+1.6, 18)], -26, -24.8, 'accent', .15) for x in (-3.6, 0)]
        Q += turned(arm, 120*k)
    Q += turned([Hz(rr(-4.6, -25, 4.6, -22, .8), 33.4, 37, 'dark', .3)], 60)
    return join('destabarrel', along(Q))
MUZZLE = [((-24, 26, -24), (24, 40, 24)), ((-7, 0, 17), (7, 27, 27)), ((-24, 0, -16), (-12, 27, -4)), ((12, 0, -16), (24, 27, -4))]

# --- console of Alpha Labs: a screen on an arm, clamped to the edge of a desk ---------------------------------------------------------------------
def arm_console():
    P = []
    for x in (-34, -23.4):
        P += [Wx([(-10.4, 16.4), (9.6, 16.4), (9.6, 5), (13, 8), (13, 27), (9.8, 29.4), (-4, 29.4), (-10.4, 25.6)], x-2.9, x+2.9, 'paint', .6, 3)]
    P += [Wx([(-8, 17.4), (9.8, 17.4), (9.8, 14), (12.4, 14), (12.4, 26.4), (-8, 25)], -32.4, -25, 'dark', .3, 2)]
    for x, s in ((-37, -1), (-20.4, 1)): P += [disc((x-s*.4, 1.6, 23), (s, 0, 0), 4.6, 1, 'accent', .25, 48), disc((x+s*.4, 1.6, 23), (s, 0, 0), 1.6, .6, 'dark', .15, 6)]
    P += [Fy(rr(-31, 18.6, -26.4, 24, .6), 12.2, 13.8, 'frame', .3)]+[Fy(rr(x-1.6, 19, x+1.6, 23, .4), 12.8, 13.6, 'dark', .2) for x in (-34.2, -23.2)]+[Fy(rr(-30.4, 25, -27, 26.6, .3), 12.2, 13.5, 'accent', .15)]
    # bent arm between the cheeks, a hinge and the cone that carries the screen
    P += [Wx([(.6, 28), (-1.4, 33), (3.8, 42), (9, 44), (9, 51), (1, 48.4), (-1.2, 45), (-8, 32), (-5.6, 27)], -30.8, -26.6, 'frame', .6, 3), Wx([(-1.6, 32.4), (2, 40), (.2, 42.6), (-5.6, 32.6)], -31.2, -26.2, 'paint', .4, 2)]
    P += [bevel(cyl('hinge', (-32.3, 10.6, 48.4), X, 5, 7.4, 56, 'frame'), .5, 3), disc((-32, 10.6, 48.4), (-1, 0, 0), 3, .8, 'steel', .2, 32), bevel(cyl('neck', (-26, 10.6, 47.8), X, 3.1, 5, 40, 'dark'), .3, 2)]
    P += [loft('cone', [[(x, 10.6+r*math.cos(a), 47.8+r*math.sin(a)) for a in np.linspace(0, 2*math.pi, 40, endpoint=False)] for x, r in ((-22, 3.5), (-20.4, 3.5), (-17.4, 1.4))], 'accent')]
    P += [sweep(smooth([(-28.6, -6.6, 27), (-28.6, -10, 33), (-28.6, -5.6, 42), (-28.6, .6, 50.6), (-27, 8, 53.8), (-24, 10.6, 51)], 50), .55, 'rubber', n=12)]
    # screen: two halves of a frame, the hinge side in yellow
    M = T(0, 11.2, 46.8) @ R(18.1, 'X'); hole = [(-16, -9.4), (-13.4, -12.4), (12.8, -12.4), (15.4, -9.4), (15.4, 9.4), (12.8, 12.4), (-13.4, 12.4), (-16, 9.4)]
    def half(q, d, m): o = Fy(q, -d, d, m, 0); cut(o, Fy(hole, -9, 9, 'dark', 0)); return bevel(o, .45, 3, 25)
    S = [half([(-12, -16.2), (15.8, -16.2), (19.6, -12.2), (19.6, 12.2), (15.8, 16.2), (-12, 16.2)], 1.15, 'frame'), half([(-21, -14), (-17.4, -17.4), (-10.8, -17.4), (-8.4, -12.2), (-8.4, 12.2), (-10.8, 17.4), (-17.4, 17.4), (-21, 14)], 1.45, 'accent')]
    S += [Fy(rr(16.2, z, 19.9, z+8.4, .4), -1.4, 1.4, 'accent', .25) for z in (-10, 1.6)]+[Fy(inset(hole, -.3), -.35, .15, 'screen', 0)]
    S += [bolt((x, s*1.4, z), (0, s, 0), .75, .5, 'dark', 'hex') for s in (1, -1) for x, z in ((-18.4, 11.6), (-13.4, 15), (-18.4, -11.6), (-13.4, -15))]+[Fy(rr(3, -14.9, 9, -13.7, .4), 1, 1.35, 'dark', .1), disc((12, 1.1, -14.3), (0, 1, 0), .6, .5, 'lamp', .1, 16)]
    return join('alphalabcon', flat(P+moved(S, M)))
CONSOLE = [((-37, -10.4, 16.4), (-20.4, 13, 29.4)), ((-31, -8, 28), (-26, 14, 53)), ((-21, 6, 30), (19.6, 16, 63))]
