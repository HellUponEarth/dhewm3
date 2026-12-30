# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The operator's chair with a high back, the wall lamp of the recycling plant with its broken pane, and loose papers."""
from cages import *
from furniture import sheet

def mix(T, t):
    """smooth value from a table of (t, a, b, ...)"""
    i = max(0, min(len(T)-2, sum(r[0] <= t for r in T)-1)); a, b = T[i], T[i+1]; k = min(1, max(0, (t-a[0])/(b[0]-a[0]))); p, q = T[max(i-1, 0)], T[min(i+2, len(T)-1)]
    def one(j): m0, m1 = ((b[j]-p[j])/(b[0]-p[0])*(b[0]-a[0]), (q[j]-a[j])/(q[0]-a[0])*(b[0]-a[0])); return (2*k**3-3*k*k+1)*a[j]+(k**3-2*k*k+k)*m0+(3*k*k-2*k**3)*b[j]+(k**3-k*k)*m1
    return [one(j) for j in range(1, len(a))]
# height: half width, front edge, back at the sides, back in the middle
SHELL = [(25.5, 9.6, 7.6, 12.4, 14.2), (30, 12.8, 7.8, 14.6, 17.0), (37, 13.4, 8.0, 16.4, 19.3), (44, 12.9, 8.8, 17.1, 20.3), (51, 12.4, 9.0, 16.4, 19.4), (58, 11.9, 7.8, 15.0, 17.4), (65, 11.3, 5.6, 12.4, 14.0), (69.5, 9.6, 4.4, 10.6, 11.6), (72, 6.4, 4.2, 9.6, 10.2)]
def outline(z, d=0, front=0):
    w, f, s, b = mix(SHELL, z); w -= d; f += front; s -= d; b -= d; r = 1.5
    right = [(w-r+r*math.sin(a), f+r-r*math.cos(a)) for a in (i*math.pi/14 for i in range(8))]+[(w-2+2*math.cos(a), s-2+2*math.sin(a)) for a in (i*math.pi/16 for i in range(9))]+[(w*t, s+(b-s)*max(0, 1-(w*t/(w-2.0))**2)**.8) for t in (.66, .5, .34, .17)]; return [(x, y, z) for x, y in right]+[(0, b, z)]+[(-x, y, z) for x, y in right[::-1]]
def arm(s):
    path = [(12, 11.2, 34.6, 1.5, 2.6), (15, 9.6, 35.8, 1.7, 2.2), (17.4, 6, 36.6, 1.8, 1.7), (18.5, 1, 36.6, 1.8, 1.35), (18.7, -6, 36.4, 1.75, 1.2), (18.4, -12, 36.1, 1.6, 1.05), (18.2, -13.9, 36.0, 1.2, .8)]; T = [(i,)+p for i, p in enumerate(path)]
    def rings(lo, hi, grow, t0, t1, n=26):
        R = []
        for k in range(n+1):
            t = t0+(t1-t0)*k/n; x, y, z, a, b = mix(T, t); q = min(1, k/2.5, (n-k)/2.5); g = .55+.45*math.sqrt(q*(2-q)); d = Vector(mix(T, min(t+.02, t1))[:3])-Vector(mix(T, max(t-.02, t0))[:3]); d.z = 0; d.normalize(); u = Vector((-d.y, d.x, 0)); R.append([tuple(Vector((x, y, z))+u*(a+grow)*g*math.copysign(abs(math.cos(h))**.6, math.cos(h))+Vector((0, 0, b*(lo+(hi-lo)*(.5+.5*math.copysign(abs(math.sin(h))**.6, math.sin(h))*g))))) for h in (2*math.pi*j/28 for j in range(28))])
        return R
    P = [loft('arm', rings(-1, .5, 0, 0, 6), 'frame'), loft('pad', rings(.35, 1.75, .25, 2.55, 6), 'rubber')]
    P += [disc((14.8, 9.4, 35.4), (1, -.25, 0), 2.1, 2.2, 'steel', .2, 32), disc((16.6, 9.0, 35.4), (1, -.25, 0), 1.1, .5, 'dark', .1, 6), B(17.4, -10.6, 35.0, 19.4, -4, 35.4, 'dark', .1), disc((18.5, -9.5, 37.7), Z, .55, .3, 'accent', .08, 20), disc((18.5, -7.9, 37.8), Z, .4, .25, 'steel', .06, 20)]
    return P if s > 0 else [o for o in flat(both_x(P)) if sum(v.co.x for v in o.data.vertices) < 0]
def chair():
    """high back chair on a foot screwed to the floor; faces -y"""
    n = 44; zs = [25.5+(72-25.5)*i/n for i in range(n+1)]; P = [loft('shell', [outline(z, d) for z, d in [(25.5, .5), (25.7, .15)]+[(z, 0) for z in zs[1:-1]]+[(71.6, .1), (71.9, .4), (72, .9)]], 'frame')]
    # darker back plate, a little proud, with a seam all round and the maker's boss
    def back(u, v, h=.12):
        z = 48+20*v; w, f, s, b = mix(SHELL, z); x = u*(w-2.6); k = min(1, abs(x)/(w-2.0)); return (x, s+(b-s)*(1-k*k)**.8+h, z)
    P += [sheet(lambda u, v: back(-u, v), 'paint', .5, 26, 40, .28)]
    for z in (31, 33.2, 35.4): P.append(tube('vent', [tuple(Vector(back(x/9, (z-48)/20, .32))) for x in np.linspace(-4.6, 4.6, 9)], .42, 'dark', .6, 10))
    c = back(0, -.12, .3); P += [disc(c, (0, 1, .05), 2.6, .5, 'steel', .15, 40), disc((c[0], c[1]+.45, c[2]), (0, 1, .05), 1.7, .25, 'dark', .1, 32), F(rr(-3.6, 62.2, 3.6, 64.2, .6), 14.9, 15.7, 'frame', .15)]
    P += [bolt(back(s*.86, v, .28), (s*.55, 1, 0), .42, .25, 'steel', 'socket') for s in (-1, 1) for v in (-.8, -.3, .25, .78)]
    # cushions: seat back between two bolsters, lumbar roll, pillow
    fr = lambda z: mix(SHELL, z)[1]
    P += [sheet(lambda u, v: (u*8.2, fr(42+12.4*v)-1.6-.9*math.cos(v*1.5)+1.3*(1-u*u)*.5, 42+12.4*v), 'rubber', 4.2, 26, 34, .3), sheet(lambda u, v: (u*9.6, fr(61.5+6.6*v)-1.5+.8*(1-u*u)-.5*math.cos(v*1.5), 61.5+6.6*v), 'rubber', 5.0, 30, 24, .35)]
    P += both_x([sheet(lambda u, v: (10.1+u*(2.3-.5*v), fr(42+12.2*v)-2.0-1.5*math.exp(-((v+.45)/.4)**2)+1.0*u, 42+12.2*v), 'rubber', 4.0, 16, 34, .4)])
    P += [tube('piping', [(x, fr(z)-3.85-.75*math.cos((z-42)/12.4*1.5)+.62*(1-(x/8.2)**2), z) for x in np.linspace(-6.9, 6.9, 13)], .16, 'dark', .6, 8) for z in (36.6, 41.6, 46.8)]+[tube('piping', [(x, fr(61.5)-4.0+.8*(1-(x/9.6)**2), 61.5) for x in np.linspace(-8, 8, 13)], .16, 'dark', .6, 8)]
    # seat: thick front edge that rolls down, on a pan
    top = lambda x, y: 24.0-.045*(y+8)-.9*max(0, (-y-15)/6)**2+1.0*(abs(x)/14)**3-.5*math.exp(-((x/9)**2+((y+6)/8)**2))
    P += [sheet(lambda u, v: (u*(14.4-1.3*max(0, -v)**2), -8.3+13.5*v, top(u*14.4, -8.3+13.5*v)-.9), 'rubber', 4.4, 34, 34, .4)]
    P += [tube('piping', [(x, y, top(x, y)+1.33) for x in np.linspace(-11.6, 11.6, 17)], .16, 'dark', .6, 8) for y in (-13.6, -8.2, -2.8)]
    P += [bevel(loft('pan', [[(x, y, z) for x, y in rr(-a, y0, a, y1, 4.5, 8)] for z, a, y0, y1 in ((16, 7.6, -8, 11.6), (18.2, 11.4, -12.4, 13), (20.8, 13.4, -17.6, 13.4), (21.7, 13.6, -18.8, 13.4))], 'frame'), .3, 3, 24)]
    # hinge of the back rest, column housing, levers
    P += [B(-9.4, 7.2, 20.8, 9.4, 14.2, 28.6, 'paint', .9, 4), disc((-13.4, 8.6, 25.6), OX, 3.0, 26.8, 'frame', .5, 40)]+flat(both_x([disc((13.4, 8.6, 25.6), OX, 2.2, .7, 'steel', .2, 36), disc((14, 8.6, 25.6), OX, 1.0, .5, 'dark', .12, 6), B(11.4, 6.4, 24, 13.2, 12.6, 33.5, 'frame', .5, 3)]))
    P += [bolt((x, 14.2, z), Y, .45, .28, 'steel', 'socket') for x in (-7.6, 7.6) for z in (22.6, 26.6)]+[F(rr(-5, z, 5, z+1.0, .4), 14.0, 14.45, 'dark', .1, 1) for z in (22.4, 24.4, 26.4)]
    P += [bevel(loft('house', [[(a*math.cos(t), 3.5+b*math.sin(t), z) for t in (2*math.pi*i/40 for i in range(40))] for z, a, b in ((13.2, 4.6, 4.6), (14.6, 6.4, 7.4), (16.6, 8, 9.2))], 'paint'), .3, 3, 24)]
    for s in (-1, 1): P += [bent('lever', [(s*7, -2, 18), (s*12.6, -2.4, 17.6), (s*15.4, -3.4, 18.6)], .38, 1.4, 'steel', 14, 5), disc((s*14.2, -3.0, 18.15), (s*.93, -.33, .33), .72, 2.4, 'rubber', .25, 20)]
    P += flat(arm(1))+flat(arm(-1))
    # column and foot
    lathe = lambda name, q, m, k=56: bevel(loft(name, [[(r*math.cos(2*math.pi*i/k), 3.5+r*math.sin(2*math.pi*i/k), z) for i in range(k)] for r, z in q], m), .12, 2, 30)
    P += [lathe('column', ((3.1, 6.5), (3.1, 14.4)), 'steel'), lathe('foot', ((8.6, 0), (8.6, 1.1), (7.9, 1.7), (6.6, 2.7), (5.5, 4.3), (4.9, 6.2), (4.6, 8.2), (3.6, 8.7)), 'frame'), lathe('collar', ((4.2, 10.2), (4.4, 10.5), (4.4, 11.9), (4.2, 12.2)), 'dark'), lathe('ring', ((5.7, 5.0), (5.75, 5.2), (5.55, 5.9), (5.2, 6.1)), 'dark')]
    P += [bolt((7.6*math.cos(a), 3.5+7.6*math.sin(a), 1.75), Z, .55, .4) for a in round_(8, .39)]+[B(-1.3, -.9, 8.2, 1.3, .8, 12.4, 'paint', .35, 3), disc((0, -.9, 11), (0, -1, 0), .6, .5, 'steel', .1, 20)]
    return join('chair1', flat(P))
CHAIR1 = [((-8, -4, 0), (8, 11, 16)), ((-14, -21, 16), (14, 13, 26.5)), ((-13, 3, 26.5), (13, 19.5, 58)), ((-11, 1, 58), (11, 14, 72)), ((-20.5, -14, 34.5), (-14, 12, 39.5)), ((14, -14, 34.5), (20.5, 12, 39.5))]

# ---- wall lamp with a slanted, broken pane ----
FACE = Matrix(((1, 0, 0, 0), (0, -.4472, -.8944, -4), (0, .8944, -.4472, -8), (0, 0, 0, 1)))   # x along the wall, y up the pane, z out of it
def wall_lamp():
    sec = [(8, -16), (8, 16), (-6.8, 16), (-7.5, 15.3), (-7.5, .3), (.3, -15.4), (.8, -16)]; body = loft('body', [[(x, y, z) for y, z in sec] for x in (-31.2, 31.2)], 'paint'); hole = loft('c', [[(x, y, z) for x, y in rr(-a, -b, a, b, 1.2)] for z, a, b in ((-4.6, 21.5, 3.4), (3, 25.6, 6.1))], 'dark'); moved([hole], FACE); cut(body, hole); P = [bevel(body, .4, 3, 25)]
    I = [H(rr(-21.4, -3.3, 21.4, 3.3, .8), -4.8, -4.3, 'steel', .1)]
    # frame round the pane, clamps, clips
    r = H(rr(-28.6, -7.6, 28.6, 7.8, 1.6), -.1, .75, 'frame', 0); cut(r, H(rr(-24.4, -5.2, 24.4, 5.2, .9), -2, 3, 'dark', 0)); g = H(rr(-24.9, -5.7, 24.9, 5.7, 1), -.7, .5, 'rubber', 0); cut(g, H(rr(-23.9, -4.7, 23.9, 4.7, .8), -3, 3, 'dark', 0)); I += [bevel(r, .22, 3, 30), bevel(g, .15, 2, 30)]
    I += [bolt((x, y, .75), Z, .5, .3, 'steel', 'socket') for x in (-20, -10, 0, 10, 20) for y in (-6.5, 6.6)]
    for s in (-1, 1): I += [H(rr(s*27.2-1.9, -3.4, s*27.2+1.9, 3.4, .5), .5, 1.3, 'dark', .2), H(rr(s*27.2-1.0, -2.2, s*27.2+1.0, 2.2, .4), 1.1, 1.8, 'steel', .2, 3)]+[bolt((s*27.2, y, 1.3), Z, .34, .22, 'steel', 'socket') for y in (-2.8, 2.8)]
    # sockets, one whole tube, one broken off
    I += [H(rr(min(s*19.2, s*21.4), -3.2, max(s*19.2, s*21.4), 3.2, .5), -4.5, -1.2, 'dark', .2) for s in (-1, 1)]+[tube('tube', [(-18.4, 1.6, -2.7), (18.4, 1.6, -2.7)], .75, 'lamp', 2, 24)]+[disc((s*19.4, y, -2.7), (-s, 0, 0), .82, 1.5, 'steel', .1, 24) for s in (-1, 1) for y in (-1.6, 1.6)]
    rnd = random.Random(5); jag = lambda x, s: [[(x+(d if i % 2 else 0)*s+(0 if k == 0 else 0), -1.6+.75*math.cos(2*math.pi*i/22), -2.7+.75*math.sin(2*math.pi*i/22)) for i, d in enumerate(D)] for k in (0,)]; D = [rnd.uniform(.2, 1.6) for _ in range(22)]
    ring = lambda x: [(x, -1.6+.75*math.cos(2*math.pi*i/22), -2.7+.75*math.sin(2*math.pi*i/22)) for i in range(22)]; I += [loft('stub', [ring(-18.4), ring(-12)]+jag(-11.8, 1), 'lamp'), loft('stub', jag(14.6, -1)+[ring(14.8), ring(18.4)], 'lamp')]
    # what is left of the pane: shards held by the seal
    n = 15; edge = []; per = [(-24.2, -5)]+[(-24.2+48.4*i/n, -5) for i in range(1, n+1)]+[(24.2, 5)]+[(24.2-48.4*i/n, 5) for i in range(1, n+1)]
    for a, b in zip(per, per[1:]+per[:1]):
        m = ((a[0]+b[0])/2, (a[1]+b[1])/2); far = abs(m[0])/24.2; d = (.5+rnd.random()*1.4+4.6*max(0, far-.62)*2.2)*(1 if rnd.random() < .85 else .3)
        if abs(m[1]) < 1: tip = [(m[0]-math.copysign(7+rnd.random()*3, m[0]), rnd.uniform(-2, 2))]
        else: tip = [(m[0]+rnd.uniform(-1.5, 1.5), m[1]-math.copysign(min(d, 4.4), m[1]))]
        I.append(H(ccw([a, b]+tip), -.15, .15, 'accent', .03, 1))
    I += [H(ccw([(x, y), (x+a, y+b), (x+c, y+d)]), -4.2, -4.0, 'accent', .03, 1) for x, y, a, b, c, d in ((-6, -2.6, 2.6, .3, 1, 1.8), (3, -1.2, 1.8, -1, 2.2, 1), (9, -2.8, 2, .6, .4, 1.4), (-1, .2, 1.2, .2, .3, 1.1))]
    P += moved(flat(I), FACE)
    # housing: end caps, cover with screws, conduit stubs, wall flange
    P += flat(both_x([bevel(loft('cap', [[(x, y, z) for y, z in sec2] for x, sec2 in ((30.4, [(8, -16), (8, 16), (-7.3, 16), (-8, 15.3), (-8, 0), (0, -16)]), (32, [(8, -16), (8, 16), (-7.3, 16), (-8, 15.3), (-8, 0), (0, -16)]))], 'frame'), .3, 3, 30)]+[bolt((32, y, z), OX, .5, .1, 'steel', 'socket') for y, z in ((5.5, -13), (5.5, 13), (-5.5, 13), (-5.5, 1.5))]))
    P += [F(rr(-28.4, 3, 28.4, 13.6, .8), -7.95, -7.3, 'paint', .2, 3), F(rr(-26, 5, -9, 11.6, .6), -8.0, -7.8, 'frame', .08, 1)]+[bolt((x, -7.95, z), (0, -1, 0), .45, .1, 'steel', 'socket') for x in (-27, -7, 7, 27) for z in (4.4, 12.2)]+[F(rr(x, 5.4, x+1.4, 11.2, .6), -8, -7.6, 'dark', .08, 1) for x in np.arange(10, 25, 2.6)]
    return join('walllamp', flat(P))
WALL_LAMP = [([(-8, 0), (0, -16), (8, -16), (8, 16), (-8, 16)], -32, 32)]
def wall_flare(): yield ('textures/sfx/flare_cv', (-15.2, -4.6, -12.1), (15.2, -4.6, -12.1), (15.2, -6.5, -8.3), (-15.2, -6.5, -8.3))

# ---- two loose sheets of paper ----
def leaf(cx, cy, a, z, curl, seed):
    ca, sa = math.cos(a), math.sin(a)
    def f(u, v): x, y = u*4.75, v*6.15; h = z+curl*max(0, u*v+.1*seed)**3*1.0+.05*math.sin(u*2.6+seed)*math.cos(v*2+seed)+.10*max(0, -v-.55)**2*6*curl; return (cx+x*ca-y*sa, cy+x*sa+y*ca, h)
    bm = bmesh.new(); n = 26; G = [[[bm.verts.new(tuple(Vector(f(i/n*2-1, j/n*2-1))+Vector((0, 0, s*.02)))) for j in range(n+1)] for i in range(n+1)] for s in (-1, 1)]
    for i in range(n):
        for j in range(n): q = lambda g: (g[i][j], g[i+1][j], g[i+1][j+1], g[i][j+1]); bm.faces.new(q(G[1])); bm.faces.new(q(G[0])[::-1])
    rim = [(i, 0) for i in range(n)]+[(n, j) for j in range(n)]+[(i, n) for i in range(n, 0, -1)]+[(0, j) for j in range(n, 0, -1)]
    for (p, q), (r, s) in zip(rim, rim[1:]+rim[:1]): bm.faces.new((G[0][p][q], G[0][r][s], G[1][r][s], G[1][p][q]))
    return obj('leaf', bm, 'paint')
def papers(): return join('papers', [leaf(.1, -.1, .13, .16, .05, 1), leaf(-.15, .1, -.05, .30, .14, 2)])
def paper_print(v, P, pc):
    """a typed letter on the upper sheet"""
    x, y, z = P.T; c, s = math.cos(-.05), math.sin(-.05); x, y = (x+.15)*c+(y-.1)*s, -(x+.15)*s+(y-.1)*c; top = (z > .27) & (np.abs(x) < 4.75) & (np.abs(y) < 6.15)
    row = np.floor((4.7-y)/.21); line = np.modf((4.7-y)/.21)[0]; word = np.modf(np.abs(np.sin(np.floor((x+9+row*3.31)*4.2)*12.9898+row*78.233)*43758.5453))[0]; short = np.modf(np.abs(np.sin(row*39.346)*24634.63))[0]; gap = np.isin(row, (1, 2, 5, 13, 20, 21, 30)); end = np.where(np.isin(row, (0, 4, 12, 19, 29)), 1.2, 3.7-.9*short)
    text = top & (row >= 0) & (row < 40) & ~gap & (line > .25) & (line < .72) & (word > .2) & (x > -3.7) & (x < end) & (np.modf(np.abs(x+9)*13.3+row*.37)[0] > .25); photo = top & (x > .9) & (x < 3.6) & (y < -2.0) & (y > -4.2); text &= ~(top & (x > .7) & (y < -1.8) & (y > -4.4))
    head = top & (y > 5.1) & (y < 5.45) & (x > -3.7) & (x < -.4) & (np.modf(np.abs(x+9)*3.1)[0] > .2); pc = np.where((text | head)[:, None], np.array([.06, .06, .065], 'f4'), pc)
    return np.where(photo[:, None], (.07+.2*np.abs(np.sin(x*2.3+np.sin(y*2.9)*1.3)*np.cos(y*2.4)))[:, None]*np.array([1, .9, .75], 'f4'), pc)
