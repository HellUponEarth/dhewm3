# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""New models for single things that nothing else resembles: the snapped monorail track, empty shell cases, the rusty door of the caverns."""
from reactor import *
from scipy.interpolate import PchipInterpolator
from scipy.ndimage import gaussian_filter1d

# --- monorail track: a hollow steel girder, 80 wide and 80 high, that broke in the middle; both halves hang down ------------------------------------
# where the middle of the running surface goes, and the direction of the girder's left side there
NEAR = [((2, 394, 36), (1, 0, 0)), ((2, 350, 36), (1, 0, 0)), ((2, 304, 36), (1, 0, 0)), ((-2, 255, 25), (62, -2, 8)), ((0, 226, 3), (61, -20, 17)), ((6, 215, -28), (65, -20, 13)), ((11, 203, -52), (68, -24, 13)), ((6, 192, -74), (76, -20, 14)), ((-2, 178, -98), (84, -17, 19)), ((-10, 158, -126), (84, -17, 19))]
FAR = [((2, -334, 36), (-1, 0, 0)), ((2, -302, 36), (-1, 0, 0)), ((2, -270, 36), (-1, 0, 0)), ((-1, -210, 26), (-60, 5, 6)), ((-3, -168, 6), (-71, 2, 3)), ((8, -138, -23), (-75, 8, 20)), ((26, -112, -60), (-62, 14, 37)), ((38, -92, -90), (-62, 10, 46)), ((40, -64, -107), (-60, 12, 44)), ((38, -30, -114), (-58, 14, 44))]
def path(K):
    """length of the way and a function that puts points (along, across, up) of the straight girder on it; tight bends flatten the girder instead of folding it"""
    P, S = np.array([k[0] for k in K], 'f8'), np.array([np.array(k[1], 'f8')/np.linalg.norm(k[1]) for k in K]); d = np.append(0, np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1))); t = np.linspace(0, d[-1], int(d[-1])+1)
    C, D = PchipInterpolator(d, P)(t), PchipInterpolator(d, S)(t); pad = lambda A, s: gaussian_filter1d(A, s, axis=0, mode='nearest'); M = 2*C[0]-C[1:61][::-1]; C = pad(np.vstack([M, C]), 9)[60:]; D = pad(D, 9)
    X = np.gradient(C, t, axis=0); X /= np.linalg.norm(X, axis=1)[:, None]; Y = D-(D*X).sum(1)[:, None]*X; Y /= np.linalg.norm(Y, axis=1)[:, None]; Z_ = np.cross(X, Y)
    c = -(np.gradient(X, t, axis=0)*Z_).sum(1); squash = pad(np.minimum(1, .72/np.maximum(np.maximum(c, 0)*80, 1e-6)), 7)
    def at(p):
        i = min(max(p[0], 0), len(t)-1.001); a = int(i); f = i-a; m = lambda A: A[a]*(1-f)+A[a+1]*f; x = m(X); return Vector(m(C)+m(Y)*p[1]+m(Z_)*p[2]*m(squash)+x*(p[0]-i))
    return d[-1], at
def torn(G, end, w0, w1, n=9, deep=22):
    """ragged edge from w0 to w1 across the end of a plate"""
    k = 34; w = np.linspace(w0, w1, k); w[1:-1] += G.uniform(-.35, .35, k-2)*(w1-w0)/k   # a few long tongues, small nicks between them
    c = np.sort(G.uniform(0, 1, n//2+1)); d = np.interp(np.linspace(0, 1, k), np.concatenate([[0], c, [1]]), G.uniform(-1, 1, len(c)+2)); d = d*deep+G.normal(0, .11*deep, k); return [(end+float(a), float(b)) for a, b in zip(d, w)]
def girder(K, seed):
    G = np.random.default_rng(seed); L, at = path(K); L -= 26; P = []; curl = []
    def plate(o, k): curl.append((o, k)); P.append(o); return o
    # running surface, chamfered shoulders, sides, underside: 1.6 thick plates with torn ends
    plate(Hz([(0, -32)]+torn(G, L, -32, 32, 11)+[(0, 32)], -2, 0, 'frame', .25, 2), (2, G.uniform(-.2, .5)))
    for s in (-1, 1):
        q = [(0, -78)]+torn(G, L+6, -78, -9, 11)+[(0, -9)]; plate(Fy(q, *sorted((s*38, s*39.6)), 'paint', .25, 2), (1, s*G.uniform(.1, .7)))
        e = L-G.uniform(4, 26); P.append(Wx(ccw([(s*31, -.2), (s*40, -9.2), (s*40, -11.4), (s*38, -11.4), (s*38, -9.6), (s*30.4, -2.2)]), 0, e, 'paint', .3, 2))
        # three rolled ribs along each side, upright stiffeners with bolts between them
        for z in (-27, -50, -73): P.append(Wx(ccw([(s*39.4, z-4), (s*41, z-2.6), (s*41, z+2.6), (s*39.4, z+4)]), 0, L-G.uniform(0, 34), 'paint', .5, 3))
        for i in range(int(L/64)+1):
            u = 16+64*i
            if u < L-30: P += [Fy(rr(u-3.4, -76, u+3.4, -13, 1), *sorted((s*39.2, s*42)), 'frame', .35, 2)]+[bolt((u, s*42, z), (0, s, 0), 1.3, .7, 'steel', 'hex') for z in (-17.5, -38.5, -61.5)]
        # running rail and the ledge outside it
        P.append(Hz(rr(0, *sorted((s*14.6, s*20.4))[:1], L-G.uniform(0, 20), max(s*14.6, s*20.4), .4), -.4, 1.5, 'steel', .45, 3))
        for i in range(int(L/32)+1):
            u = 2+32*i
            if u+28 < L-18: P += [Hz(rr(u, min(s*22.4, s*30.8), u+28, max(s*22.4, s*30.8), 1.6), -.3, .9, 'frame', .35, 2)]
    plate(Hz([(0, -39)]+torn(G, L-12, -39, 39, 12)+[(0, 39)], -80, -78.2, 'dark', .2, 2), (2, -G.uniform(.1, .5)))
    # one hatch per 64 between the rails, cross ribs between the hatches
    for i in range(int(L/64)+1):
        u = 8+64*i
        if u+48 < L-14: P += [Hz(rr(u, -11.4, u+46, 11.4, 4), -.3, 1.0, 'frame', .4, 3), Hz(rr(u+8, -6.2, u+38, 6.2, 2), .8, 1.7, 'frame', .35, 2)]+[bolt((u+a, b, 1), Z, 1, .6, 'steel', 'hex') for a in (4, 42) for b in (-7.6, 7.6)]
        if u+54 < L-14: P.append(Hz(rr(u+50, -13, u+54, 13, .6), -.3, 1.2, 'steel', .3, 2))
    # inside, seen through the break: frames, stringers, pipes and cables
    for u in (L-30, L-80, L-130):
        for a, b, c, d in ((-38, -78, 38, -71), (-38, -9, 38, -2), (-38, -71, -31, -9), (31, -71, 38, -9)): P.append(Wx(rr(a+.4, b+.3, c-.4, d-.3, .5), u-1.4, u+1.4, 'frame', .3, 2))
    for s, z in ((-28, -14), (28, -14), (-28, -66), (28, -66)): P.append(Wx(rr(s-2.6, z-2.6, s+2.6, z+2.6, .5), L-150, L+G.uniform(-16, 8), 'frame', .4, 2))
    for i in range(7):
        y, z, r = G.uniform(-20, 20), G.uniform(-58, -22), G.uniform(.8, 1.9); e = G.uniform(6, 26); P.append(sweep(smooth([(L-150, y, z), (L-60, y, z), (L-14, y+G.uniform(-3, 3), z-2), (L+e*.5, y+G.uniform(-8, 8), z-G.uniform(2, 9)), (L+e, y+G.uniform(-14, 14), z-G.uniform(6, 20))], 40), r, 'dark' if i % 3 else 'accent', n=14))
    for o, (ax, k) in curl:
        for v in o.data.vertices:
            f = max(0, v.co.x-(L-24))/24
            if f: v.co[ax] += k*7*f*f*(1+.6*math.sin(v.co[3-ax]*.21+seed))
    for o in flat(P):
        bm = bmesh.new(); bm.from_mesh(o.data); xs = [v.co.x for v in bm.verts]
        for x in np.arange(5, max(xs)-.5, 5.):
            if x > min(xs)+.05: bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=(x, 0, 0), plane_no=(1, 0, 0), dist=1e-5)
        for v in bm.verts: v.co = at(v.co)
        bm.to_mesh(o.data); bm.free()
    return flat(P)
def broken_track(): return join('broken_track', girder(NEAR, 5)+girder(FAR, 11))
TRACK = [((-38, 300, -44), (42, 394, 36)), ((-38, 180, -90), (48, 300, 20)), ((-38, -334, -44), (42, -230, 36)), ((-44, -230, -110), (66, -60, 10))]

# --- shell cases that guns throw out; the game shows them for seconds, a hand's breadth from the player ------------------------------------------------
def brass():
    """rifle case, 1.6 long, thrown out empty: open mouth, bottleneck, groove and primer"""
    o = [(.02, -.74), (.13, -.74), (.13, -.725), (.15, -.72), (.29, -.72), (.31, -.7), (.31, -.665), (.295, -.65), (.255, -.63), (.255, -.585), (.30, -.545), (.302, -.3), (.292, .38), (.2, .56), (.196, .86), (.186, .87), (.17, .86), (.17, .57), (.255, .38), (.262, -.5), (.02, -.52)]
    return join('brass', [lathe(o, (0, 0, 0), Z, 'steel', .004, 40), lathe([(.01, -.752), (.112, -.752), (.12, -.745), (.12, -.72), (.01, -.72)], (0, 0, 0), Z, 'frame', .003, 28)])
def shotshell():
    """12 gauge shell after the shot: brass foot, ribbed red plastic, the crimped mouth open"""
    P = [lathe([(.02, -1.66), (.24, -1.66), (.27, -1.68), (.74, -1.68), (.77, -1.65), (.77, -1.57), (.74, -1.54), (.69, -1.53), (.69, -.72), (.67, -.69), (.6, -.69), (.6, -1.5), (.02, -1.5)], (0, 0, 0), Z, 'steel', .008, 48), lathe([(.01, -1.69), (.2, -1.69), (.215, -1.675), (.215, -1.64), (.01, -1.64)], (0, 0, 0), Z, 'frame', .006, 32)]
    n = 96; rings = []
    for z, r in ((-.9, .655), (-.7, .662), (-.66, .67), (1.42, .665), (1.55, .655), (1.66, .635), (1.7, .61), (1.66, .585), (1.5, .575), (-.9, .575)):
        out = r > .6 and z < 1.6; rings.append([((r+(.012*math.cos(24*a) if out and z > -.69 else 0)+(.02*math.cos(6*a) if z > 1.5 else 0))*math.cos(a), (r+(.012*math.cos(24*a) if out and z > -.69 else 0)+(.02*math.cos(6*a) if z > 1.5 else 0))*math.sin(a), z) for a in np.linspace(0, 2*math.pi, n, endpoint=False)])
    b = bpy.data.meshes.new('hull'); V = [p for q in rings for p in q]; k = len(rings); b.from_pydata(V, [], [(i*n+j, i*n+(j+1) % n, ((i+1) % k)*n+(j+1) % n, ((i+1) % k)*n+j) for i in range(k) for j in range(n)]); o = bpy.data.objects.new('hull', b); bpy.context.collection.objects.link(o); b.materials.append(bpy.data.materials.get('paint') or bpy.data.materials.new('paint'))
    return join('shotshell', [*P, o, lathe([(.02, -.6), (.57, -.6), (.57, -.5), (.02, -.5)], (0, 0, 0), Z, 'dark', .01, 32)])

six_ = lambda r: [(r*math.cos(a), r*math.sin(a)) for a in np.arange(6)*math.pi/3]
CASE, HULL = [('column', six_(.3), -.74, .88)], [('column', six_(.75), -1.68, 1.7)]   # moving things may have 32 edges at most

# --- caverns: rusty yellow door leaf, 80 x 120 x 4 -----------------------------------------------------------------------------------------------------------
def cave_leaf():
    """both faces alike: a plate with a deep coffin-shaped field, frame ribs around it, pockets in the lower corners"""
    core = Wx(rr(-39.6, .3, 39.6, 119.7, .8), -.5, .5, 'paint', .15, 2); P = [core]; field = [(-15.5, 38), (15.5, 38), (24.5, 82), (17.5, 98), (-17.5, 98), (-24.5, 82)]
    grow = lambda q, d: [(y*(1+d/22), (z-68)*(1+d/30)+68) for y, z in q]
    for s in (-1, 1):
        a = lambda d, h: sorted((s*d, s*h)); W = lambda q, d, h, m, e=.25, g=2: Wx(ccw(q), *a(d, h), m, e, g)
        skin = Wx(rr(-39.8, .1, 39.8, 119.9, 1), *a(.35, 1.6), 'paint', 0)
        cuts = [grow(field, 2.4), [(-35, 13), (-22, 13), (-26, 33), (-28.5, 36), (-35, 36)], [(35, 13), (22, 13), (26, 33), (28.5, 36), (35, 36)]]
        cut(skin, join('holes', [Wx(ccw(q), *a(.2, 3), 'dark', 0) for q in cuts])); P.append(bevel(skin, .25, 2, 30))
        rim = Wx(ccw(grow(field, 3.2)), *a(1.3, 2), 'frame', 0); cut(rim, Wx(ccw(grow(field, .4)), *a(1, 3), 'dark', 0)); P += [bevel(rim, .2, 2, 30), W(grow(field, 1.4), .4, .72, 'dark', .1)]
        # the field is a plain sheet with one cross rib, held by bolts around the rim
        P += [W([(-23.3, 71.4), (23.3, 71.4), (23.6, 74.6), (-23.6, 74.6)], 0.6, 1.5, 'frame', .3)]+[W([(-w, z), (w, z), (w, z+1.4), (-w, z+1.4)], .6, 1.05, 'dark', .2) for w, z in ((24.6, 79), (24, 84.5), (21.8, 90))]
        g = grow(field, 1.8); P += [bolt((s*1.98, y0+(y1-y0)*t, z0+(z1-z0)*t), (s, 0, 0), .75, .22, 'steel', 'hex') for (y0, z0), (y1, z1) in zip(g, g[1:]+g[:1]) for t in ((.08, .5) if abs(y1-y0)+abs(z1-z0) > 30 else (.08,))]
        for q in cuts[1:]: c = np.mean(q, 0); P.append(W([(c[0]+(y-c[0])*.9, c[1]+(z-c[1])*.9) for y, z in q], .4, .75, 'dark', .1)); P += [W([(c[0]-4.4, z), (c[0]+4.4, z), (c[0]+4.4, z+1.6), (c[0]-4.4, z+1.6)], .6, 1.25, 'frame', .2) for z in (18, 23, 28)]
        P += [W([(-37, 104), (-20, 114.6), (20, 114.6), (37, 104), (37, 107.4), (21, 117.6), (-21, 117.6), (-37, 107.4)], 1.4, 2, 'frame', .22), W(rr(-37.6, 3, 37.6, 9, .8), 1.4, 2, 'frame', .22)]
        P += [lathe([(1.3, -.3), (2.5, -.3), (2.5, .2), (2.2, .34), (1.5, .34), (1.3, .2)], (s*1.6, y, z), (s, 0, 0), 'steel', .05, 32) for y, z in ((-8, 28), (8, 28), (0, 20))]+[W(rr(e*34-2.6, z-2.6, e*34+2.6, z+2.6, .5), 1.4, 1.95, 'steel', .15) for e in (-1, 1) for z in (56, 94)]
    return join('cave_leaf', flat(P))
CAVED = [((-2, -40, 0), (2, 40, 120))]
