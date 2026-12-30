# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Sleeping quarters and sickbay: bunk bed, mattress, field cot, drip stand, and the pipe wrench that lies about everywhere."""
from facility import *
from furniture import bent, sheet
from engines import tube_path, bend
from office import slab, frame_at
from hazard import ccw
from station import around

def loop(pts, R): return bend([pts[-1]]+pts+[pts[0]], R)[1:-1]
def ringed(p, axis, r, l, m, e=.12, n=24): return disc(tuple(Vector(p)-Vector(axis)*l/2), axis, r, l, m, e, n)

# ---- bunk bed: two bent end frames, two decks of wire mesh hung on little springs ----
def bunkbed():
    P = []
    for s in (-1, 1):
        y = s*47.8; P += [bent('end', [(-22, y, .5), (-22, y, 68.6), (22, y, 68.6), (22, y, .5)], 1.35, 5.2, 'paint', 24, 8), bent('rail', [(-22, y, 38), (22, y, 38)], .8, 1, 'paint', 18)]
        for x in (-22, 22): P += [ringed((x, y, .9), Z, 1.65, 1.8, 'rubber', .25), ringed((x, y, 30), Z, 1.62, 3.4, 'frame', .2), bolt((x, y+s*1.55, 30), (0, s, 0), .45, .35), ringed((x-math.copysign(1.9, x), y, 38), X, 1.05, .8, 'steel', .15)]
    for z in (12.3, 58.3):
        P += [bent('side', [(x, -47.8, z), (x, 47.8, z)], .95, 1, 'paint', 18) for x in (-22, 22)]+[bent('cross', [(-22, y, z), (22, y, z)], .95, 1, 'paint', 18) for y in (-47.8, 47.8)]
        for x in (-22, 22):
            for y in (-47.8, 47.8):
                P += [ringed((x, y, z), Z, 1.68, 3.6, 'frame', .25), bolt((x+math.copysign(1.55, x), y, z), (math.copysign(1, x), 0, 0), .5, .35)]
                u, v = -math.copysign(1, x), -math.copysign(1, y); P += [H(ccw([(x+u*.6, y+v*.6), (x+u*6.4, y+v*.6), (x+u*.6, y+v*6.4)]), z-.32, z+.12, 'frame', .1, 1), bolt((x+u*2.2, y+v*2.2, z+.12), Z, .42, .25)]
        # wire mesh; every wire ends in a coil spring with a hook round the frame
        for i in range(9):
            x = -17.6+i*4.4; P += rod([(x, -43.4, z-.55), (x, 43.4, z-.55)], .17, 'steel', 8)
            for s in (-1, 1): P += rod([(x, s*43.2, z-.5), (x, s*47.2, z)], .1, 'steel', 6)+[cyl('coil', (x, s*(43.9+k*.4), z-.45+k*.05), Y, .46, .22, 8, 'steel') for k in range(5)]
        for i in range(17):
            y = -40+i*5; P += rod([(-17.8, y, z-.25), (17.8, y, z-.25)], .17, 'steel', 8)
            for s in (-1, 1): P += rod([(s*17.6, y, z-.2), (s*21.4, y, z+.1)], .1, 'steel', 6)+[cyl('coil', (s*(18.2+k*.4), y, z-.18+k*.03), X, .46, .22, 8, 'steel') for k in range(4)]
    P += [F(rr(-5, 36.2, 5, 39.8, .6), -49.0, -48.5, 'frame', .15)]+[bolt((x, -49.0, 38), (0, -1, 0), .3, .2) for x in (-4.2, 4.2)]
    return join('bunkbed', flat(P))
BED = [((-23.4, -49.2, 0), (-20.7, -46.4, 68)), ((20.7, -49.2, 0), (23.4, -46.4, 68)), ((-23.4, 46.4, 0), (-20.7, 49.2, 68)), ((20.7, 46.4, 0), (23.4, 49.2, 68)), ((-22, -47.8, 11.2), (22, 47.8, 13.3)), ((-22, -47.8, 57.2), (22, 47.8, 59.3)), ((-20.7, -49.2, 67.3), (20.7, -46.4, 70)), ((-20.7, 46.4, 67.3), (20.7, 49.2, 70))]

# ---- mattress: stuffed, buttoned, with a cord round both edges and a hollow where people lie ----
def mattress():
    hx, hy, hz, R = 22.7, 45.3, 3.35, 1.5; T = [((i-1)*13.6+(6.8 if j % 2 else 0)*(1 if i < 2 else 0), -36+j*12) for j in range(7) for i in range(3) if not (j % 2 and i == 2)]
    def line(h, n):   # fine near the edges, where the cloth turns down
        c = [R*(1-math.cos(math.pi/2*k/5)) for k in range(5)]; m = [R+(2*h-2*R)*k/n for k in range(n+1)]; return [-h+v for v in c+m]+[h-v for v in reversed(c)]
    U, V = line(hx, 44), line(hy, 88); bm = bmesh.new(); G = []
    for s in (1, -1):
        rows = []
        for x in U:
            row = []
            for y in V:
                d = min(hx-abs(x), hy-abs(y)); q = min(1, d/R); z = hz-R*(1-math.sqrt(max(0, q*(2-q)))); inner = min(1, max(0, d-.5)/4)
                z += inner*(.32*math.sin(x*.9+math.sin(y*.31)*2)*math.cos(y*.16)*.35+.12*math.sin(y*1.1+x*.5)*.5)
                for a, b in T: r = (x-a)**2+(y-b)**2; z -= inner*(.95*math.exp(-r/3.2)+.35*math.exp(-r/22))
                if s > 0: z -= inner*.8*math.exp(-(x/11)**2-((y-4)/24)**2)
                k = 1-.045*(abs(y)/hy)**14; l = 1-.022*(abs(x)/hx)**14; side = .28*math.sin(y*.42)*(1 if abs(x) > hx-.01 else 0); row.append(bm.verts.new((x*k+math.copysign(side, x), y*l, s*z)))
            rows.append(row)
        G.append(rows)
    n, m = len(U)-1, len(V)-1
    for i in range(n):
        for j in range(m): a, b = G; bm.faces.new((a[i][j], a[i+1][j], a[i+1][j+1], a[i][j+1])); bm.faces.new((b[i][j], b[i][j+1], b[i+1][j+1], b[i+1][j]))
    rim = [(i, 0) for i in range(n)]+[(n, j) for j in range(m)]+[(i, m) for i in range(n, 0, -1)]+[(0, j) for j in range(m, 0, -1)]
    for (a, b), (c, d) in zip(rim, rim[1:]+rim[:1]): bm.faces.new((G[0][a][b], G[1][a][b], G[1][c][d], G[0][c][d]))
    P = [obj('cloth', bm, 'paint')]; e = rr(-hx+.12, -hy+.12, hx-.12, hy-.12, 2.4, 8); e = [p for p in e]+[e[0], e[1]]
    P += [bent('cord', [(x, y, s*(hz-R+.35)+.1*math.sin(k*1.7)) for k, (x, y) in enumerate(e)], .3, .1, 'frame', 10, 2) for s in (-1, 1)]
    P += [ringed((a, b, s*(hz-1.35)), Z, .62, .3, 'frame', .12, 18) for a, b in T for s in (-1, 1)]
    for y in (-26, 26):   # handles
        for s in (-1, 1): P += [bent('strap', [(s*(hx+.05), y-5, 0), (s*(hx+.75), y-3.4, 0), (s*(hx+.75), y+3.4, 0), (s*(hx+.05), y+5, 0)], .42, 1.2, 'frame', 12)]
    return join('mattress', flat(P))

# ---- field cot: canvas on a tube frame, three folding legs ----
def cot():
    P = [bent('frame', loop([(-22, -48.3, 13.8), (22, -48.3, 13.8), (22, 48.3, 13.8), (-22, 48.3, 13.8)], 4.4), 1.3, .1, 'frame', 20, 2)]
    folds = lambda u, v: .16*math.sin(v*38+3*math.sin(u*5))*(abs(u)**3)+.14*math.sin(u*23+2*math.sin(v*9))*(abs(v)**4)+.1*math.sin((u+v)*17)*math.sin(v*11)
    f = lambda u, v: (u*21.6, v*47.6, 14.95-2.1*(1-u*u)*(1-v**6)-.35*(1-u*u)*math.cos(v*5)+folds(u, v)); P += [sheet(f, 'paint', .34, 44, 84, .30)]
    P += [bent('sleeve', [(s*22, -39.5, 13.8), (s*22, 39.5, 13.8)], 1.52, 1, 'paint', 20) for s in (-1, 1)]+[bent('sleeve', [(-15, s*48.3, 13.8), (15, s*48.3, 13.8)], 1.52, 1, 'paint', 20) for s in (-1, 1)]
    P += [ringed((s*22, y, 13.8), Y, 1.62, .55, 'paint', .15) for s in (-1, 1) for y in (-39.4, -13, 13, 39.4)]+[ringed((x, s*48.3, 13.8), X, 1.62, .55, 'paint', .15) for s in (-1, 1) for x in (-14.8, 14.8)]
    # stitched hems and eyelets
    for s in (-1, 1): P += [bent('hem', [(s*19.2, -38, 14.62), (s*19.2, 0, 14.3), (s*19.2, 38, 14.62)], .16, 6, 'frame', 8)]+[ringed((s*17.3, y, 14.42), Z, .55, .5, 'steel', .1, 16) for y in (-36, 36)]
    for y0, y1 in ((-38.6, -45.3), (38.6, 45.3), (0, 0)):
        P += [bent('leg', [(-22, y0, 13.8), (-22, y1, 1.45), (22, y1, 1.45), (22, y0, 13.8)], 1.15, 4.2, 'frame', 20, 7)]
        for x in (-22, 22): P += [ringed((x, y0, 13.8), X, 1.95, 2.5, 'steel', .25), bolt((x+math.copysign(1.2, x), y0, 13.8), (math.copysign(1, x), 0, 0), .6, .4)]
        for x in (-11, 11): P += [ringed((x, y1, 1.45), X, 1.42, 3.4, 'rubber', .3)]
        if y0: P += [bolt((x, y0*.995+(y1-y0)*.42, 8.6), (math.copysign(1, x), 0, 0), .4, 1.3) for x in (-22, 22)]+[strut((y0*.82, 13.2), (y0+(y1-y0)*.45, 8.2), 1.1, *sorted((s*20.55, s*20.9)), 'frame', .1) for s in (-1, 1)]
    return join('cot', flat(P))
COT = [((-23.4, -49.7, 12.6), (23.4, 49.7, 15)), ((-23.4, -46.6, 0), (23.4, -43.2, 12.6)), ((-23.4, 43.2, 0), (23.4, 46.6, 12.6)), ((-23.4, -1.4, 0), (23.4, 1.4, 12.6))]

# ---- drip stand: castors, telescopic mast, pump head with a bag on its rail ----
def infusion():
    P = []; V = lambda q, z0, z1, m, e=.12, s=3: H(q, z0, z1, m, e, s)
    for k in range(4):
        P += around(k*math.pi/2, [bevel(loft('leg', [[(x, y, z) for x, z in ((-w, a), (w, a), (w, b), (-w, b))] for y, w, a, b in ((-1.2, .85, 1.9, 3.7), (-6, .75, 1.9, 3.2), (-11.6, .62, 1.9, 2.75))], 'paint'), .18, 3), ringed((0, -11.4, 2.75), Z, .8, .35, 'steel', .12), cyl('stem', (0, -11.4, 1.2), Z, .22, .9, 12, 'steel'), ringed((-.32, -11.6, .85), X, .84, .42, 'rubber', .12, 28), ringed((.32, -11.6, .85), X, .84, .42, 'rubber', .12, 28), cyl('axle', (-.62, -11.6, .85), X, .2, 1.24, 12, 'steel')])
    P += [turned([(1.9, 1.8), (2.0, 2.0), (2.0, 3.8), (1.5, 4.6), (1.5, 5.2)], 'frame', 40), bolt((0, -1.95, 3), (0, -1, 0), .35, .25)]
    P += [V(rr(-2.3, -1.25, 1.75, 1.25, .5), 4.8, 41, 'paint', .15), V(rr(-2.5, -1.45, 1.95, 1.45, .6), 8.8, 11.2, 'accent', .18), V(rr(-2.5, -1.45, 1.95, 1.45, .6), 38.8, 41.4, 'accent', .2), V(rr(-4.9, -.95, -2, .95, .5), 39.3, 41, 'accent', .2), V(rr(-1.5, -.85, 1.3, .85, .4), 41.2, 42, 'frame', .15), V(rr(-1, -.42, 1.08, .42, .25), 41, 68.6, 'steel', .05)]
    P += [F(rr(-1.7, z0, 1.15, z1, .3), -1.42, -1.2, 'frame', .06) for z0, z1 in ((13.5, 36.5),)]+[F(rr(-.5, 15+i*1.9, 0, 16.1+i*1.9, .2), -1.5, -1.38, 'dark', .04, 1) for i in range(11)]
    P += [disc((1.9, 0, 40), X, .3, 1.1, 'steel', .05, 16), disc((2.9, 0, 40), X, .95, .7, 'rubber', .2, 24)]   # clamp of the mast
    P += [F(rr(-.2, 44+i*2, .3, 44.18+i*2, .05), -.48, -.4, 'dark', .01, 1) for i in range(12)]
    # head
    b = F(ccw([(-4.7, 72.2), (-2, 72.2), (-2, 68.2), (2.1, 68.2), (2.9, 70), (2.9, 76), (-4.7, 76)]), 1.0, -1.0, 'paint', 0); P += [bevel(b, .28, 3, 30), F(rr(-3.6, 73, 1.9, 75.2, .3), -1.12, -.95, 'frame', .06), F(rr(-3.3, 73.3, -.2, 74.9, .15), -1.17, -1.05, 'screen', .02, 1), F(rr(-1.2, 69, 1.4, 71.6, .3), -1.12, -.95, 'dark', .06)]
    P += [disc((x, -1.1, z), (0, -1, 0), .27, .2, m, .06, 16) for x, z, m in ((.4, 74.5, 'accent'), (1.2, 74.5, 'steel'), (.4, 73.7, 'steel'), (1.2, 73.7, 'steel'), (-.6, 70.9, 'steel'), (.2, 70.9, 'steel'), (1, 70.9, 'accent'), (-.6, 69.8, 'steel'), (.2, 69.8, 'steel'), (1, 69.8, 'steel'))]
    for z in (73.15, 74.95): P += [ringed((-4.65, 0, z), X, .34, 16.9, 'steel', .1, 18), ringed((-13.1, 0, z), X, .46, .5, 'rubber', .12, 18), ringed((3.7, 0, z), X, .46, .5, 'rubber', .12, 18)]
    # bag with its hooks, two lines, drip chamber
    out = lambda k, z: [(-8.65+a*k, b, z) for a, b in rr(-2.95, -.0, 2.95, .001, .0004)]
    prof = [(72.3, 2.5, .12), (71.6, 2.85, .2), (70.6, 2.9, .5), (69, 2.95, .85), (67.4, 2.98, 1.12), (65.9, 2.9, 1.08), (64.9, 2.45, .7), (64.3, 1.9, .3), (63.8, 1.5, .14)]
    P += [bevel(loft('bag', [[(-8.65+w*math.copysign(abs(math.cos(t))**.55, math.cos(t)), d*math.copysign(abs(math.sin(t))**.9, math.sin(t)), z) for t in round_(32, .05)] for z, w, d in prof], 'lamp'), .05, 1, 60)]
    P += [bent('seam', loop([(-11.75, 0, 72.3), (-5.55, 0, 72.3), (-5.55, 0, 65), (-7.4, 0, 63.6), (-9.9, 0, 63.6), (-11.75, 0, 65)], .9), .13, .1, 'lamp', 8, 2)]
    for x in (-11.15, -6.0): P += [bent('hook', [(x, 0, 71.6), (x, -.62, 72), (x, -.62, 73.8), (x, .1, 74), (x, .62, 73.2), (x, .5, 72.6)], .17, .4, 'accent', 10), ringed((x, 0, 71.7), Y, .5, .34, 'accent', .08, 16)]
    P += [tube_path(bend(p, .9, 5), .24, 'lamp', 10) for p in ([(-10.1, 0, 63.9), (-10.4, 0, 57), (-10.4, 0, 53.7), (-9.9, 0, 49.5), (-8.3, 0, 45.6), (-6.6, 0, 43.2), (-4.4, 0, 41.5), (-2.6, 0, 41)], [(-7.3, 0, 63.9), (-6.6, 0, 54.2), (-6.5, 0, 47), (-7.5, 0, 38.6), (-8.35, 0, 34.6), (-7.6, 0, 31.8), (-5.9, 0, 30.8), (-4, 0, 31.8), (-3, 0, 35), (-3, 0, 39.6)])]
    P += [turned([(.24, 56.6), (.42, 57), (.42, 59.2), (.24, 59.6)], 'accent', 18, (-10.4, 0)), V(rr(-7.3, -.45, -6.1, .45, .2), 50, 52.4, 'accent', .08), ringed((-6.7, -.5, 51.2), Y, .42, .3, 'steel', .06, 16)]
    return join('infusion', flat(P))
INFUSION = [((-4.7, -1.6, 0), (2.9, 1.6, 76))]

# ---- pipe wrench, 24 inches of it, standing on its handle ----
def wrench():
    P = []; h = ccw([(-1.75, -10.6), (-1.4, -11.3), (-.5, -11.35), (-.05, -10.8), (-.12, -9.2), (-.1, 2.1), (.55, 3.1), (1.0, 5.6), (2.6, 6.2), (2.6, 7.5), (1.95, 8.05), (-2.05, 8.05), (-2.15, 7.2), (-1.72, -9.2)])
    b = F(h, .5, -.5, 'paint', 0); cut(b, cyl('hole', (-.93, -2, -10.45), Y, .3, 4, 24, 'paint'), F(ccw([(.45, 5.3), (2.05, 5.3), (2.05, 9), (.45, 9)]), 2, -2, 'dark', 0))
    for s in (-1, 1): cut(b, F(ccw([(-1.42, -8.8), (-.42, -8.8), (-.42, 2.6), (-1.75, 2.6)]), *sorted((s*.27, s*2), reverse=True), 'paint', 0))   # the handle is an I beam
    P += [bevel(b, .13, 3, 30)]
    P += [F(rr(-1.05-.12, -7.6, -.72, 1.4, .2), .34, -.34, 'paint', .1)]
    # heel jaw with teeth
    j = F(ccw([(-2.1, 7.2), (.38, 7.2), (.38, 8.75), (-2.55, 8.3), (-2.5, 7.7)]), .62, -.62, 'steel', 0); cut(j, *[F([(-2.35+i*.3, 8.75), (-2.2+i*.3, 8.2+.045*i), (-2.05+i*.3, 8.75)], 1, -1, 'steel', 0) for i in range(9)]); P += [bevel(j, .05, 2, 30)]+[bolt((-1.2, s*.5, 7.65), (0, s, 0), .3, .2, 'steel', 'socket') for s in (-1, 1)]
    # hook jaw: threaded shank through the housing
    k = F(ccw([(.75, 1.15), (1.05, .8), (1.65, .8), (1.95, 1.15), (1.95, 8.6), (1.95, 10.4), (1.65, 11.1), (1.0, 11.65), (-.2, 11.85), (-1.8, 11.6), (-2.75, 11.05), (-2.85, 10.45), (-2.55, 9.95), (-.4, 10.02), (.1, 9.75), (.55, 9.0)]), .42, -.42, 'steel', 0)
    cut(k, *[F([(-2.4+i*.3, 9.8), (-2.25+i*.3, 10.22), (-2.1+i*.3, 9.8)], 1, -1, 'steel', 0) for i in range(6)]); P += [bevel(k, .1, 3, 30)]
    P += [F([(1.88, 1.5+i*.32), (2.08, 1.62+i*.32), (2.08, 1.7+i*.32), (1.88, 1.8+i*.32)], .4, -.4, 'steel', .02, 1) for i in range(13)]
    for z0, z1 in ((4.1, 5.15),):   # knurled nut
        P += [bevel(loft('nut', [[(1.3+r*math.cos(t), r*math.sin(t), z) for t in round_(48)] for z, r in ((z0, .86), (z0+.12, 1), (z1-.12, 1), (z1, .86))], 'steel'), .04, 1, 30)]+[loft('knurl', [[(1.3+r*math.cos(t+d), r*math.sin(t+d), z) for r, d in ((.96, -.05), (1.05, 0), (.96, .05))] for z in (z0+.2, z1-.2)], 'steel') for t in round_(28)]
    P += [bent('spring', [(.62, 0, 5.4), (.5, 0, 6.4), (.62, 0, 7.4)], .13, .5, 'steel', 8)]
    return join('wrench', flat(P))
