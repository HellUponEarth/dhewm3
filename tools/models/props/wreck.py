# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The bridge in the Delta Labs that something tore in two: two stumps of deck, their girders and rails curled over the gap.
Every long part is drawn as a section carried along a path; a path is a list of points from the wall to the torn tip."""
from reactor import *
from depot import smooth

def carry(path, sect, mat, n=0, e=.35, out=(0, 1, 0), taper=0, seed=0):
    """section (sideways, up) carried along the path; 'out' is where sideways points; taper: how much of the section is left at the tip"""
    p = [Vector(q) for q in (smooth(path, n) if n else path)]; m = len(p); rings = []; G = np.random.default_rng(seed)
    for i in range(m):
        t = (p[min(i+1, m-1)]-p[max(i-1, 0)]).normalized(); s = Vector(out); s = (s-t*s.dot(t)).normalized(); u = t.cross(s); u = -u if u.z < 0 or (abs(u.z) < .2 and u.x*p[0].x < 0) else u
        k = 1-taper*max(0, i/(m-1)*2.2-1.2); tip = [t*G.uniform(-2.5, 1.5) if i == m-1 else Vector() for _ in sect]
        rings.append([p[i]+s*a*k+u*b*k+w for (a, b), w in zip(sect, tip)])
    o = loft('carried', rings, mat); return bevel(o, e, 2, 40) if e else o
def cut_path(path, step):
    """the same path in pieces of one length"""
    p = np.array(path, float); k = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]); n = max(2, int(round(k[-1]/step))); t = np.linspace(0, k[-1], n+1); return [tuple(np.interp(x, k, p[:, i]) for i in range(3)) for x in t], k
def tube(path, r, mat='steel', n=36, sides=14, hot=1):
    """a rail; its torn end is pinched and still warm"""
    q = [Vector(a) for a in smooth(path, n)]; P = [sweep(q, r, mat, n=sides)]
    d = (q[-1]-q[-2]).normalized(); w = Vector((d.y, -d.x, .3)).normalized(); P.append(loft('tip', [[q[-1]+d*h+(w*math.cos(a)*r*x+d.cross(w)*math.sin(a)*r*y) for a in np.linspace(0, 2*math.pi, sides, endpoint=False)] for h, x, y in ((-1.4, 1.04, 1.04), (.6, 1.12, .74), (2.2, 1.0, .34), (3.1, .7, .16))], 'lamp' if hot else mat)); return P
def warned(path, r, first, last, sides=16):
    """a rail with yellow and black bands between two of its points"""
    q = [Vector(a) for a in smooth(path, 12*(len(path)-1))]; a, b = first*12, last*12; P = tube([tuple(x) for x in q], r, 'frame', len(q)-1, sides); i = a; k = 0
    while i < b: j = min(b, i+3); P.append(sweep(q[i:j+1], r+.22, 'dark' if k % 2 else 'accent', n=sides)); i = j; k += 1
    return P
def netting(A, B, size=7.5, seed=0):
    """diamond wire between two rails A and B, given at the same stations; a few wires are missing near the torn end"""
    A, B = np.array(A, float), np.array(B, float); M = (A+B)/2; k = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(M, axis=0), axis=1))]); L = k[-1]; H = 34; G = np.random.default_rng(seed); P = []
    def at(u, v): a = np.array([np.interp(u, k, A[:, i]) for i in range(3)]); b = np.array([np.interp(u, k, B[:, i]) for i in range(3)]); return tuple(a+(b-a)*v/H)
    for s in (1, -1):
        for c in np.arange(-H, L+H, size):
            lo, hi = 0, H; u = lambda v: c+s*(v-H/2)
            t = sorted((H/2+s*(0-c), H/2+s*(L-c))); lo, hi = max(0, t[0]), min(H, t[1])
            if hi-lo < 3: continue
            if c > L*.55 and G.random() < .22: hi = lo+(hi-lo)*G.uniform(.3, .75)
            n = max(2, int((hi-lo)/5)); P.append(sweep([Vector(at(u(v), v))+Vector((0, 0, .25*s)) for v in np.linspace(lo, hi, n+1)], .42, 'steel', n=5))
    return P

# (path of the outer rail, path of the inner rail, where the bands end, station lists of the net)
FANS = [
    ([(-230, 63, -4), (-230, 71, -4), (-229, 98, 23), (-194, 98, 22), (-167, 101, 22), (-142, 104, 14), (-120, 119, 5), (-100, 119, -1), (-86, 128, -20)], [(-230, 71, -4), (-199, 71, -5), (-172, 74, -6), (-149, 82, -19), (-137, 89, -37), (-137, 92, -60), (-141, 98, -78)],
     [(-229, 98, 23), (-199, 98, 22), (-171, 99, 20), (-150, 100, 6), (-141, 112, -20), (-137, 119, -50), (-138, 119, -78)], [(-229, 71, -4), (-199, 71, -5), (-172, 74, -7), (-154, 78, -20), (-145, 82, -40), (-140, 90, -58), (-144, 98, -84)]),
    ([(-230, -65, -4), (-230, -73, -4), (-229, -100, 23), (-195, -101, 22), (-168, -103, 19), (-144, -106, 23), (-120, -105, 18), (-104, -115, 22), (-88, -128, 20)], [(-230, -73, -4), (-199, -73, -5), (-173, -76, -10), (-151, -85, -20), (-130, -92, -23), (-111, -104, -33), (-95, -111, -53)],
     [(-229, -100, 23), (-199, -100, 22), (-168, -103, 18), (-145, -96, 5), (-122, -106, 5), (-107, -124, -16), (-88, -117, -34)], [(-229, -73, -4), (-199, -73, -5), (-173, -78, -10), (-150, -84, -19), (-128, -92, -23), (-110, -104, -31), (-96, -108, -40)]),
    ([(218, 62, -7), (218, 69, -9), (217, 104, 7), (183, 105, 6), (158, 104, 0), (138, 106, -13), (127, 106, -32), (114, 103, -48), (109, 93, -70)], [(218, 69, -9), (188, 69, -11), (161, 68, -16), (143, 67, -25), (136, 70, -39), (138, 74, -57), (130, 72, -75)],
     [(217, 104, 7), (188, 104, 5), (159, 105, -1), (142, 107, -16), (135, 121, -36), (124, 125, -58), (123, 120, -86)], [(217, 69, -9), (188, 69, -11), (162, 70, -17), (142, 76, -28), (136, 86, -48), (127, 94, -72), (126, 94, -95)]),
    ([(218, -65, -4), (218, -73, -4), (217, -100, 23), (182, -102, 24), (145, -103, 31), (116, -111, 48), (93, -113, 68), (87, -111, 89), (87, -111, 108)], [(218, -73, -4), (173, -73, -5), (139, -80, -19), (126, -86, -47), (114, -96, -56), (108, -101, -78), (110, -97, -100)],
     [(217, -100, 23), (187, -101, 22), (151, -104, -2), (131, -111, -31), (128, -118, -58), (138, -119, -72), (148, -111, -94)], [(217, -73, -4), (187, -73, -7), (152, -74, -28), (130, -83, -44), (118, -96, -67), (126, -105, -93), (141, -102, -114)])]
RAILS = [
    [(-260, 60, 40), (-220, 60, 39), (-180, 63, 39), (-141, 68, 48), (-86, 78, 83), (-48, 95, 127), (-24, 110, 147)], [(-260, 60, 21), (-215, 60, 20), (-174, 60, 17), (-136, 61, 16), (-114, 61, 24), (-105, 68, 26), (-96, 80, 37)],
    [(-260, -62, 40), (-220, -62, 39), (-182, -63, 39), (-137, -69, 49), (-114, -74, 73), (-96, -96, 85), (-99, -113, 108)], [(-266, -88, 21), (-264, -66, 21), (-215, -62, 20), (-174, -63, 18), (-137, -65, 15), (-104, -68, 10), (-74, -71, 4), (-49, -76, -4)],
    [(248, 60, 40), (222, 60, 39), (197, 65, 36), (177, 68, 33), (163, 73, 35), (151, 73, 43), (144, 72, 58)], [(248, 60, 21), (218, 62, 20), (191, 61, 16), (160, 73, 19), (138, 88, 16), (127, 104, 9), (120, 112, -6)],
    [(248, -62, 40), (222, -62, 39), (198, -63, 37), (177, -62, 32), (158, -66, 28), (142, -79, 33), (126, -84, 30)], [(248, -62, 21), (217, -64, 20), (191, -62, 16), (168, -62, 11), (148, -62, 3), (132, -63, -8), (120, -64, -20)]]
POSTS = [[(-198, 60, -1), (-195, 61, 7), (-192, 60, 14), (-190, 60, 20), (-189, 59, 27), (-190, 59, 33), (-192, 62, 39)], [(-198, -62, -1), (-194, -62, 7), (-186, -62, 14), (-182, -62, 20), (-187, -63, 28), (-190, -63, 34), (-192, -62, 39)],
    [(186, -62, -1), (182, -62, 7), (180, -62, 13), (178, -62, 24), (177, -62, 32)], [(186, 60, -1), (182, 60, 7), (180, 63, 14), (178, 66, 22), (177, 68, 33)], [(-75, -66, -10), (-71, -70, -4), (-70, -72, 1), (-71, -72, 7), (-74, -72, 13), (-75, -70, 20)]]
STAYS = [[(-146, 103, 15), (-146, 98, 5), (-140, 96, -5), (-139, 100, -14), (-140, 98, -23), (-140, 92, -28), (-143, 78, -31)], [(-143, -106, 24), (-141, -110, 15), (-143, -110, 5), (-139, -98, -8), (-136, -91, -17), (-136, -88, -26), (-135, -80, -30)], [(131, 106, -23), (131, 96, -25), (132, 89, -28), (136, 82, -33), (137, 72, -36), (138, 68, -29)], [(140, -104, 34), (134, -100, 27), (125, -97, 19)], [(137, -93, -26), (134, -87, -28), (133, -81, -31), (132, -74, -31), (133, -69, -28)]]
BEAMS = [[(-262, 64.5, -9), (-200, 65, -9), (-170, 70, -16.5), (-143, 80, -31), (-130, 87, -56), (-110, 94, -71)], [(-262, -66.5, -9), (-198, -68, -9.5), (-162, -72, -10), (-131, -78, -20), (-109, -90, -35), (-93, -108, -53)], [(250, 64.5, -9), (188, 66, -9), (157, 68.5, -16.5), (127, 68, -33), (115, 68, -58), (113, 70, -84)], [(250, -66.5, -9), (188, -67, -9), (156, -70, -21), (120, -67, -50), (108, -56, -84), (105, -42, -108)]]

def step(x, *q): a, b = zip(*q); return float(np.interp(x, a, b))
# height of the four pieces of deck; x, y in the level
def h_lp(x, y): return step(x, (-262, 0), (-200, 0), (-188, -4), (-174, -8), (-158, -16), (-140, -25), (-130, -30))
def h_ln(x, y): return step(x, (-262, 0), (-200, 0), (-170, -2), (-145, -4), (-125, -7))
def h_fall(x, y): return -9+step(x, (-138, 1), (-120, -4), (-100, -17), (-78, -36))-max(0, -y-60)*.12
def h_rp(x, y): return -step(x, (125, 26), (136, 22), (155, 11), (171, 5), (187, 0), (250, 0))
def h_rn(x, y): return -step(x, (125, 27), (144, 22), (160, 16), (187, 3), (196, 0), (250, 0))
def edge(*q): return lambda y: step(y, *q)
DECKS = [(h_lp, 2, 62, edge((0, -262), (70, -262)), edge((2, -166), (24, -161), (33, -153), (38, -142), (45, -143), (68, -147)), 1), (h_ln, -64, -2, edge((-70, -262), (0, -262)), edge((-72, -133), (-46, -131), (-28, -127), (-15, -148), (-4, -154)), 2),
    (h_fall, -92, -14, edge((-92, -112), (-73, -135), (-35, -121), (-13, -112)), edge((-93, -92), (-80, -79), (-71, -87), (-58, -103), (-31, -97), (-20, -95), (-15, -105)), 3),
    (h_rp, 2, 62, edge((0, 250), (70, 250)), edge((4, 163), (19, 160), (38, 155), (58, 128), (68, 127)), 4), (h_rn, -64, -2, edge((-70, 250), (0, 250)), edge((-64, 126), (-51, 135), (-33, 146), (-22, 165), (-12, 155), (-3, 160)), 5)]
def plank(f, y0, y1, x0, x1, z0, z1, mat, e=.3, tip=0):
    """a strip of deck from x0 to x1 that follows the height f"""
    n = max(2, int(abs(x1-x0)/6)); rings = []
    for i in range(n+1):
        x = x0+(x1-x0)*i/n; t = max(0, i/n*4-3)*tip; rings.append([(x, y0, f(x, y0)+z0-t), (x, y1, f(x, y1)+z0+t*.6), (x, y1, f(x, y1)+z1+t*.6), (x, y0, f(x, y0)+z1-t)])
    if tip: rings[-1] = [(p[0]+d, p[1], p[2]) for p, d in zip(rings[-1], (-2, 2.4, 1.6, -3))]
    return bevel(loft('plank', rings, mat), e, 2, 35)
def deck():
    P = []
    for f, y0, y1, a, b, seed in DECKS:
        G = np.random.default_rng(seed); n = max(4, round((y1-y0)/10)); w = (y1-y0)/n; s = 1 if b(0) > a(0) else -1
        for i in range(n):
            u, v = y0+i*w+.7, y0+(i+1)*w-.7; m = (u+v)/2; e = b(m)+s*G.uniform(-4, 2); P.append(plank(f, u, v, a(m), e, -1.6, 0, 'frame', .3, G.uniform(-1.6, 1.6)))
            if abs(e-a(m)) > 14: P.append(plank(f, m-1, m+1, a(m)+s*2, e-s*G.uniform(7, 14), -.4, .55, 'steel', .25))
            if i and seed != 3: P.append(plank(f, u-1.7, u+.3, a(u), b(u)-s*8, -6.5, -1.3, 'dark', .25))                     # bearers under the joints
        P += [plank(f, y0+.4, y0+2.6, a(y0), b(y0)-s*3, -7.6, .9, 'paint', .4), plank(f, y1-2.6, y1-.4, a(y1), b(y1)-s*3, -7.6, .9, 'paint', .4)]                       # rims
        for x in np.arange(-250, 251, 20):                                        # cross ties close the joints now and then
            r = [y for y in np.linspace(y0+1, y1-1, 25) if min(a(y), b(y))+3 < x < max(a(y), b(y))-6]
            if len(r) > 4: P.append(loft('tie', [[(x-1.5, y, f(x, y)-7.4), (x+1.5, y, f(x, y)-7.4), (x+1.5, y, f(x, y)-1.2), (x-1.5, y, f(x, y)-1.2)] for y in r], 'dark'))
        for x in np.arange(-242, 251, 40):
            for y in (y0+5.7, y1-5.7):
                if min(a(y), b(y))+4 < x < max(a(y), b(y))-10: P.append(bolt((x, y, f(x, y)-.1), Z, .95, .6, 'steel', 'hex'))
    return P
def bridge():
    P = deck()
    for i, b in enumerate(BEAMS):       # channel girders, open towards the outside
        o = (0, 1 if b[0][1] > 0 else -1, 0); P += [carry(b, [(-1.4, -9), (.6, -9), (.6, 9), (-1.4, 9)], 'paint', 30, .3, o, .25, i), carry(b, [(-1, 6.8), (4.2, 6.8), (4.2, 9), (-1, 9)], 'frame', 30, .4, o, .35, i+9), carry(b[:5], [(-1, -9), (4.2, -9), (4.2, -6.8), (-1, -6.8)], 'frame', 28, .4, o, .3, i+5)]
        s = 1 if b[0][0] < 0 else -1; y = o[1]
        P += [Wx(rr(min(b[0][1]+.2*y, b[0][1]+3.8*y), -16.6, max(b[0][1]+.2*y, b[0][1]+3.8*y), -1.4, .3), *sorted((b[0][0]+s*k, b[0][0]+s*(k+1.4))), 'frame', .3) for k in (1, 21, 42)]
    for x0, x1, s in ((-262, -168, 1), (250, 176, -1)): P += [Wx(rr(-3.4, -17, 3.4, -7, .8), *sorted((x0, x1)), 'paint', .5)]+[Fy([(x0+s*k-2, -15.6), (x0+s*k+2, -15.6), (x0+s*k+2, -6.6), (x0+s*k-2, -6.6)], -65, 65, 'frame', .4) for k in (6, 34, 58)]
    for i, (a, b, A, B) in enumerate(FANS): P += warned(a, 2.1, 2, 6)+warned(b, 2, 0, 4)+netting(A, B, 7.5, i)
    for q in RAILS: P += tube(q, 1.15)
    for q in POSTS: P += [sweep(smooth(q, 24), 1.2, 'steel', n=12), Hz(rr(q[0][0]-3, q[0][1]-2.4, q[0][0]+3, q[0][1]+2.4, .8), q[0][2]-1, q[0][2]+2, 'frame', .3)]
    for q in STAYS: P.append(sweep(smooth(q, 30), 1.9, 'frame', n=14))
    # loose cable out of the girders
    for q in ([(-160, -70, -14), (-128, -74, -26), (-120, -70, -52), (-124, -66, -70)], [(170, 40, -9), (150, 44, -26), (138, 40, -60), (142, 36, -78)], [(-190, 30, -7), (-166, 26, -20), (-152, 28, -48), (-156, 32, -62)]): P += tube(q, .9, 'dark', 24, 10)
    return join('brokenbridge', flat(P))
def sparks():
    """small faces that throw the level's own sparks, on the torn tips"""
    T_ = [q[-1] for q in RAILS+BEAMS]+[p[-1] for f in FANS for p in f[:2]]+[(b(y), y, f(b(y), y)) for f, y0, y1, a, b, _ in DECKS for y in np.linspace(y0+4, y1-4, 3)]
    return [('textures/hell/emitfrompoly_delta3bridge', *[tuple(np.array(c)+np.array(d)) for d in ((-1.5, -1.5, .6), (1.5, -1.5, .6), (1.5, 1.5, .6), (-1.5, 1.5, .6))]) for c in T_]
_bars = lambda x0, x1, y: [((x0, y-1.5, z-1.5), (x1, y+1.5, z+1.5)) for z in (20, 39.5)]
BRIDGE = [((-262, -68, -18), (-200, 68, 0)), ('slab', [(-200, -18), (-145, -34), (-145, -23), (-174, -8), (-200, 0)], 0, 72), ('slab', [(-200, -18), (-132, -20), (-132, -5), (-200, 0)], -74, 0), ((188, -68, -18), (250, 68, 0)), ('slab', [(188, -18), (188, 0), (171, -6), (130, -25), (130, -38)], 0, 70), ('slab', [(188, -18), (188, -3), (160, -13.5), (128, -26), (128, -44)], -72, 0)]+_bars(-262, -150, 61)+_bars(-262, -150, -63)+_bars(160, 250, 62)+_bars(160, 250, -63)
