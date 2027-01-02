# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Canteen table and chair, refrigerator, small cart, weapon rack, monitors that hang from walls and ceilings, and the ceiling gun. They face -y; the gun points to -x."""
import random
from kit import *
from office import rr, slab, frame_at, X, Y, Z
from vending import front_slab, hole, vents
from washroom import tube, disc, oval, screws
from consoles import lay, over, size, bezel, hatch, grille, corners, castor, gauge, grip, base, GUI, UV

def bent(name, pts, r, R, mat='steel', sides=16, n=5):
    """bent tube: straight runs with round corners of radius R"""
    pts = [Vector(p) for p in pts]; out = [pts[0]]
    for a, b, c in zip(pts, pts[1:], pts[2:]):
        u, v = (a-b), (c-b); d = min(R, u.length*.48, v.length*.48); u, v = u.normalized()*d, v.normalized()*d
        out += [(b+u)*(1-t)**2+b*2*t*(1-t)+(b+v)*t*t for t in [i/n for i in range(n+1)]]
    out.append(pts[-1]); rings = []; w = None
    for i, p in enumerate(out):
        a = (p-out[i-1]).normalized() if i else (out[1]-p).normalized(); b = (out[i+1]-p).normalized() if i < len(out)-1 else a; t = (a+b).normalized(); w = t.orthogonal().normalized() if w is None else (w-t*w.dot(t)).normalized(); v = t.cross(w); k = 1/max(.6, t.dot(a))
        rings.append([p+(w*math.cos(2*math.pi*j/sides)+v*math.sin(2*math.pi*j/sides))*r*k for j in range(sides)])
    return loft(name, rings, mat)
def sheet(f, mat, th, nu=28, nv=28, square=.55):
    """padded or pressed panel over the function f(u, v) -> point, u and v from -1 to 1, with rounded corners"""
    bm = bmesh.new(); G = [[], []]
    def at(i, j): u, v = 2*i/nu-1, 2*j/nv-1; return u*math.sqrt(1-square*v*v/2), v*math.sqrt(1-square*u*u/2)
    e = 1e-3
    for s in (0, 1):
        for i in range(nu+1):
            row = []
            for j in range(nv+1):
                u, v = at(i, j); p = Vector(f(u, v)); n = (Vector(f(u+e, v))-p).cross(Vector(f(u, v+e))-p).normalized(); q = min(1, (1-max(abs(2*i/nu-1), abs(2*j/nv-1)))*5); row.append(bm.verts.new(p+n*th*(1 if s else -1)*.5*math.sqrt(q*(2-q)) if q > 0 or s == 0 else p+n*.02))
            G[s].append(row)
    for i in range(nu):
        for j in range(nv): a = G[0]; bm.faces.new((a[i][j], a[i][j+1], a[i+1][j+1], a[i+1][j])); a = G[1]; bm.faces.new((a[i][j], a[i+1][j], a[i+1][j+1], a[i][j+1]))
    rim = [(i, 0) for i in range(nu)]+[(nu, j) for j in range(nv)]+[(i, nv) for i in range(nu, 0, -1)]+[(0, j) for j in range(nv, 0, -1)]
    for (a, b), (c, d) in zip(rim, rim[1:]+rim[:1]): bm.faces.new((G[0][a][b], G[0][c][d], G[1][c][d], G[1][a][b]))
    return obj('sheet', bm, mat)

def kitchen_chair():
    """24 x 29 x 49 cantilever tube chair with padded seat and back"""
    P = []; m = lambda pts: [(-x, y, z) for x, y, z in reversed(pts)]
    leg = [(9.1, 12.9, 36), (9.1, 8.6, 22.8), (9.1, -1.8, 20.0), (9.1, -11.4, 21.4), (9.1, -13.4, 19.6), (9.1, -13.4, 13.5), (9.1, -9.3, .55), (9.1, 9.5, .55)]; P.append(bent('frame', [(9.1, 14.4, 45.4)]+leg+m(leg)+[(-9.1, 14.4, 45.4)], .55, 2.6))
    arm = [(9.1, -5.7, 21.0), (11.5, -5.7, 21.4), (11.5, -5.7, 31.2), (11.5, 12.6, 31.2)]; P.append(bent('arms', arm+m(arm), .5, 2.4)); P += [bevel(loft('rest', [[(s*11.5+x, y, z) for x, z in rr(-1.05, 31.2, 1.05, 32.4, .5, 4)] for y in (-3.4, 9.6)], 'dark'), .2, 3, 40) for s in (-1, 1)]
    seat = lambda u, v: (u*10.3, -2.6+v*11.6, 21.9+1.3*u*u+(1.9*(max(0, v)**2.2))-.5*max(0, -v)**3*2.2-1.4*(1-u*u)*(1-v*v)); back = lambda u, v: (u*10.2, 12.3+v*1.75+.9*(1-u*u)-.9*u*u*.6, 36.9+v*10.6)
    P += [sheet(lambda u, v: tuple(Vector(seat(u, v))+Vector((0, 0, .75))), 'paint', 1.5), sheet(seat, 'dark', .7), sheet(lambda u, v: tuple(Vector(back(u, v))+Vector((0, -.8, 0))), 'paint', 1.5), sheet(back, 'dark', .7)]
    P += [sheet(lambda u, v, a=a: tuple(Vector(back(a+u*.07, v*.72))+Vector((0, -1.62, 0))), 'dark', .10, 3, 20) for a in (-.45, .45)]+[sheet(lambda u, v, a=a: tuple(Vector(seat(a+u*.07, v*.72))+Vector((0, 0, 1.56))), 'dark', .10, 3, 20) for a in (-.45, .45)]
    P += [bevel(cyl('screw', (s*9.1, y, z), Z, .8, .5, 16, 'steel'), .1, 2) for s in (-1, 1) for y, z in ((-9.0, 21.5), (4.6, 21.9))]+[bolt((s*9.1, 13.6+z*.02, 32+z), Y, .4, .3) for s in (-1, 1) for z in (2, 12)]+[slab('foot', rr(s*9.1-.8, y-1.4, s*9.1+.8, y+1.4, .5), 0, .5, 'rubber', .1) for s in (-1, 1) for y in (-7.4, 6.6)]
    return join('kitchenchair', P)

def table():
    """60 x 60 x 35 canteen table on one leg"""
    P = [slab('top', rr(-29.6, -29.2, 29.2, 29.2, 2.6, 8), 33.7, 35.0, 'paint', .14, 2), slab('band', rr(-30.0, -29.6, 29.6, 29.6, 3.0, 8), 33.45, 34.85, 'steel', .16, 2), slab('under', rr(-13, -13, 13, 13, 2), 32.7, 33.6, 'dark', .2, 2)]
    P += [bevel(cyl('post', (0, 0, 4.6), Z, 1.75, 28.4, 40, 'frame'), .05, 1), disc((0, 0, 31.4), Z, 4.2, 1.4, 'frame', .35, 40), disc((0, 0, 4.2), Z, 3.3, 1.7, 'frame', .4, 40), disc((0, 0, 5.9), Z, 2.4, .5, 'steel', .15, 40)]; P += [bolt((3.3*math.cos(a), 3.3*math.sin(a), 31.45), (0, 0, -1), .4, .3) for a in (.785, 2.356, 3.927, 5.498)]
    for k in range(4):
        a = loft('leg', [[(x, s*w, z) for s, z in ((-1, z0), (1, z0), (1, z1-.5), (.72, z1), (-.72, z1), (-1, z1-.5))] for x, w, z0, z1 in ((0, 1.9, 2.4, 5.6), (4, 1.85, 2.2, 5.2), (10, 1.7, 1.5, 4.0), (15, 1.6, .7, 2.6), (17.5, 1.5, .55, 1.7))], 'frame'); P += moved([bevel(a, .22, 3, 25), disc((15.8, 0, 0), Z, 1.3, .8, 'rubber', .15)], Matrix.Rotation(k*math.pi/2, 4, 'Z'))
    return join('table', P)

def fridge():
    """40 x 43 x 83 refrigerator with a heavy door hinged on the left"""
    P = []; V = lambda x0, y0, x1, y1, z0, z1, m, e=.4, c=2.2: bevel(loft('box', [[(x, y, z) for x, y in rect(x0, y0, x1, y1, c)] for z in (z0, z1)], m), e, 3, 40)
    P += [V(-18.2, -1.6, 18.2, 28.5, 7.4, 71, 'paint'), V(-17.9, -6.3, 17.9, 28.2, .1, 7.5, 'dark', .3), V(-17.2, -2.6, 17.2, 27, 70.6, 72.4, 'dark', .1)]
    cap = loft('cap', [[(x*k, 10+(y-10)*k, z) for x, y in rect(-19.2, -9.6, 19.1, 29.7, 3.4)] for z, k in ((71.9, .985), (72.4, 1), (80.0, 1), (81.6, .97), (82.5, .88))], 'frame'); P.append(bevel(cap, .3, 2, 20))
    d = front_slab('door', rr(-18.5, 7.3, 18.1, 71.4, 3.6, 7), -9.6, -3.3, 'paint', .9, 5, 40); cut(d, *[loft('c', [[(x, y, z) for x, z in rr(-15.6, z0-.55, -4.4+i*.0, z0+.55, .5, 4)] for y in (-12, -9.0)], 'dark') for i, z0 in enumerate((25.4, 30.6, 35.8, 41.0))]); P.append(d); P.append(front_slab('seal', rr(-17.6, 8.2, 17.2, 70.5, 3.0, 6), -3.6, -2.0, 'rubber', .2))
    P += [front_slab('seam', rr(-15.9, 9.9, 15.5, 68.8, 2.8, 6), -9.85, -9.4, 'paint', .14, 2)]; cut(P[-1], hole(rr(-15.3, 10.5, 14.9, 68.2, 2.4, 6), -12, -8)); P += [front_slab('band', rect(-15.2, 48.2, 14.8, 48.9), -9.75, -9.4, 'steel', .06, 1)]
    P += [front_slab('plate', rr(-6.2, 61.4, 6.2, 64.4, .4), -9.95, -9.4, 'steel', .1), front_slab('label', rr(-5.7, 61.8, 5.7, 64.0, .3), -10.0, -9.8, 'lamp', .04, 1)]; P += screws([(s*5.95, -9.95, 62.9) for s in (-1, 1)], (0, -1, 0), .16)
    c = disc((0, -9.5, 49), (0, -1, 0), 4.4, .5, 'steel', .16, 48); cut(c, hole(rect(-.75, 50.4, .75, 55), -12, -9.7), cyl('c', (0, -9.75, 46.9), (0, -1, 0), .8, 2, 24, 'dark')); P += [c, disc((0, -9.45, 49), (0, -1, 0), 4.9, .3, 'frame', .1, 48)]
    # handle: cast grip on two feet
    P.append(bent('grip', [(14, -9.2, 28.2), (14, -11.4, 28.2), (14, -11.6, 39), (14, -9.2, 39)], .62, 1.5, 'steel', 20)); P += [front_slab('foot', rr(13, z-1.5, 15, z+1.5, .6), -10.0, -9.4, 'frame', .14) for z in (28.2, 39)]; P += [disc((14, -9.5, 43.4), (0, -1, 0), 1.0, .4, 'steel', .1), front_slab('key', rect(13.9, 42.9, 14.1, 43.9), -10.0, -9.6, 'rubber', .02, 1)]
    for z in (13.0, 57.4): P += [bevel(cyl('pin', (-19.0, -4.0, z), Z, .95, 6.6, 24, 'steel'), .15, 2), bevel(loft('leaf', [[(x, y, w) for x, y in ((-19.2, -3.4), (-18.0, -3.4), (-18.0, 2.4), (-19.2, 2.4))] for w in (z+.8, z+5.8)], 'frame'), .14, 2)]+[bolt((-19.2, y, w), (-1, 0, 0), .36, .2) for y in (-1.4, 1.2) for w in (z+1.9, z+4.7)]
    f = lambda o, n, w: (Vector(o), Vector(n), Vector((0, 0, 60)), w); L, R, B = f((-18.2, 13.4, 8), (0, -1, 0), 26), f((18.2, 13.4, 8), (0, 1, 0), 26), f((0, 28.5, 8), (-1, 0, 0), 32)
    for k in (L, R): P += lay(k, 0, 36, [slab('press', rr(-11.6, -24, 11.6, 24, 1.6), -.2, .22, 'paint', .14, 2)])+lay(k, 4.4 if k is R else -4.4, 5.2, [base(12, 8.4)]+corners(12, 8.4))
    P += lay(B, 0, 31, [slab('back', rr(-13, -28, 13, 28, 2), -.2, 1.6, 'dark', .4, 3)])+lay(B, 0, 19, moved(grille(20, 26, 15), Matrix.Translation((0, 0, 1.6))))+lay(B, 0, 45, moved(hatch(16, 20), Matrix.Translation((0, 0, 1.4)))); P += vents(-14.6, 14.6, 1.6, 5, .95, -6.3, .7, .3, 'frame')
    P += [front_slab('badge', rr(9.4, 73.8, 15.6, 75.2, .3), -9.95, -9.4, 'steel', .08, 1)]+[bolt((x, -9.6, z), (0, -1, 0), .34, .16) for x in (-15.2, 15.2) for z in (78.6,)]; return join('fridge', P)

def small_cart():
    """29 x 30 x 46 cart: drawers, a door behind, rails on both sides of the top"""
    P = [bevel(loft('body', [[(x*k, y*k, z) for x, y in rect(-13.1, -13.6, 13.1, 13.7, 1.0)] for z, k in ((4.4, .955), (37.8, 1))], 'paint'), .3, 2, 40), slab('sole', rr(-12.9, -13.4, 12.9, 13.4, 1.2), 3.5, 4.8, 'dark', .2)]
    t = slab('top', rr(-14.3, -15.0, 14.3, 15.0, 1.4, 6), 38.3, 40.6, 'frame', .32, 3); cut(t, slab('c', rr(-13.0, -13.4, 13.0, 13.4, 1.2, 6), 40.1, 44, 'frame', .02, 1)); P += [t, slab('neck', rr(-13.4, -14.0, 13.4, 14.0, 1), 37.6, 38.4, 'dark', .1)]
    P += [slab('mat', rr(-12.6, -13.0, 12.6, 13.0, 1.0, 5), 40.0, 40.35, 'rubber', .08)]
    for s in (-1, 1): P += [bent('rail', [(-10.6, s*12.2, 40), (-10.6, s*12.2, 44.4), (-12.9, s*12.9, 44.5), (12.9, s*12.9, 44.5), (10.6, s*12.2, 44.4), (10.6, s*12.2, 40)], .58, 1.0, 'steel', 16)]+[disc((x, s*12.2, 40.4), Z, 1.15, .4, 'steel', .1, 24) for x in (-10.6, 10.6)]
    F = (Vector((0, -13.1, 4.4)), Vector((1, 0, 0)), Vector((0, -.55, 33.4)), 25); B = (Vector((0, 13.2, 4.4)), Vector((-1, 0, 0)), Vector((0, .55, 33.4)), 25); L = (Vector((-12.6, 0, 4.4)), Vector((0, -1, 0)), Vector((-.55, 0, 33.4)), 26); R = (Vector((12.6, 0, 4.4)), Vector((0, 1, 0)), Vector((.55, 0, 33.4)), 26)
    def drawer(w, h): o = slab('d', rr(-w/2, -h/2, w/2, h/2, .7), -.3, .8, 'frame', .22, 3); cut(o, slab('c', rr(-w*.24, h*.02, w*.24, h*.34, .5), .15, 3, 'dark', .02, 1)); return [o, slab('pull', rr(-w*.24, h*.20, w*.24, h*.36, .2), .5, 1.0, 'steel', .1, 2), slab('tag', rr(-w*.16, -h*.32, w*.16, -h*.1, .15), .75, .92, 'lamp', .04, 1)]
    P += lay(F, 0, 27.4, drawer(22.6, 9.4))+lay(F, 0, 17.2, drawer(22.6, 9.4))+lay(F, 0, 6.6, drawer(22.6, 10.2))
    P += lay(B, 0, 16.8, hatch(22, 30))+lay(B, -7.6, 16.8, [bent('grip', [(0, -4, .4), (0, -4, 2.4), (0, 4, 2.4), (0, 4, .4)], .42, .9)]+[disc((0, v, .6), Z, .85, .4, 'steel', .1, 24) for v in (-4, 4)])
    for k in (L, R): P += lay(k, -5.2, 16.8, grille(11.6, 28, 18))+lay(k, 6.6, 23.4, hatch(10, 14))+lay(k, 6.6, 8.4, [base(10, 12, 'paint')]+corners(10, 12))
    P += moved([o for x in (-11.4, 11.4) for y in (-11.9, 11.0) for o in castor(x, y, 4.0, 1.7)], Matrix.Translation((0, 0, -.5))); return join('smallcart', P)

def rack():
    """62 x 16 x 74 weapon rack: two uprights and three sloping shelves with slotted backs"""
    P = []; side = [(-8, 0), (8, 0), (8, 74), (0, 74), (-8, 66)]
    for s in (-1, 1):
        x0, x1 = sorted((s*27, s*31)); P.append(bevel(plate('upright', side, x0, x1, 'paint'), .3, 3, 20)); q = inset(side, 1.1); P.append(bevel(plate('panel', q, *sorted((s*30.8, s*31.12)), 'frame'), .05, 1))
        k = (Vector((s*31, 0, 0)), Vector((0, s, 0)), Vector((0, 0, 60)), 16); P += lay(k, 0, 50, hatch(11, 16))+lay(k, 0, 24, [slab('p', rr(-5.4, -14, 5.4, 14, 1), -.2, .25, 'paint', .12, 2)])+lay(k, 0, 24, [bolt((u, v, .2), Z, .4, .2) for u in (-4.4, 4.4) for v in (-12.8, 12.8)])
        P += [front_slab('strip', rr(s*29-1.1, z, s*29+1.1, z+h, .3), -8.35, -7.8, m, .1) for z, h, m in ((3.4, 5, 'accent'), (10, 26, 'dark'), (38, 20, 'dark'), (60, 4, 'accent'))]+[bolt((s*29, -8.3, z), (0, -1, 0), .4, .2) for z in (2, 9.2, 37, 59)]; P += [slab('foot', rr(s*29-1.9, y-1.6, s*29+1.9, y+1.6, .5), -.02, .5, 'rubber', .08) for y in (-5.6, 5.6)]
    rnd = random.Random(3)
    for z, hb, lean in ((2, 33, 5.7), (38, 17.4, 4.05), (56, 17.4, 4.05)):
        P.append(bevel(plate('tray', [(-7.9, z+1.7), (-7.9, z+3.6), (-7.2, z+3.8), (-6.9, z+2.3), (-1.3, z+2.5), (lean, z+hb+.4), (lean+1.7, z+hb+.4), (.2, z), (-1.4, z+.9)], -27.1, 27.1, 'frame'), .16, 2, 25))
        a, t = Vector((0, -1.0, z+2.6)), Vector((0, lean+1.0, hb-2.2)); F = (a, Vector((1, 0, 0)), t, 54); h = t.length; o = slab('perf', rect(-26.6, 1.2, 26.6, h-1.2), -.05, .35, 'paint', .1, 2); slots = [slab('c', rr(gx+i*2.1-.35, y, gx+i*2.1+.35, y+1.9, .3, 3), .05, 2, 'dark', .01, 1) for gx in (-19.4, -4.2, 11.0) for i in range(5) for y in [3.2+k*3.1 for k in range(int((h-6)/3.1))]]
        cut(o, join('cuts', slots)); P += lay(F, 0, 0, [o])+lay(F, 0, 0, [bolt((x, y, .3), Z, .36, .2) for x in (-25.4, 25.4) for y in (2.6, h-2.6)])
        P += [front_slab('edge', rr(-18, z+1.95, 18, z+3.4, .3), -8.2, -7.7, 'accent', .1)]+[front_slab('end', rr(s*20.4-1.6, z+1.9, s*20.4+1.6, z+3.45, .3), -8.3, -7.7, 'steel', .1) for s in (-1, 1)]
        for x in (-20, -7, 7, 20): P.append(bevel(plate('cradle', [(-6.8, z+2.4), (-1.6, z+2.4), (-1.2, z+4.6), (-2.6, z+4.0), (-4.6, z+3.6), (-6.2, z+4.6), (-6.8, z+4.4)], x-.45, x+.45, 'rubber'), .14, 2))
    return join('rack', P)

HANG = (GUI, (-18.6, -.2, -14.3), (18.3, -.2, -14.3), (18.3, -11.9, 10.9), (-18.6, -11.9, 10.9), UV)
def hang_screen(): yield HANG
def hang_monitor():
    """48 x 48 x 65 monitor under a ceiling, tilted to the floor, with a sun hood and a cooling duct below"""
    w, h = size(HANG); P = []; L = lambda parts: over(HANG, parts)   # local: x across, y up along the picture, z out of it
    box = loft('case', [[(x*k, y*q+d, z) for x, y in rect(-21, -16.4, 21, 16.8, 2.6)] for z, k, q, d in ((-.35, 1, 1, 0), (-7, 1, 1, 0), (-15, .86, .84, .6), (-24, .62, .55, 1.5))], 'paint'); P += L([bevel(box, .5, 3, 20)]+bezel(w, h, 2.1, 1.0)+[slab('lip', rr(-19.8, -16.6, 19.8, -15.2, .5), .2, 1.4, 'dark', .2)])
    # hood: top plate and two slotted cheeks
    P += L([bevel(loft('hood', [[(-21.6, y, z), (21.6, y, z), (21.6, y+.9, z), (-21.6, y+.9, z)] for y, z in ((16.2, -3), (17.6, 13.4))], 'paint'), .2, 2), bevel(loft('lip', [[(-21.7, 17.3, z), (21.7, 17.3, z), (21.7, 18.9, z), (-21.7, 18.9, z)] for z in (12.9, 13.9)], 'frame'), .18, 2)])
    for s in (-1, 1):
        q = [(-12.6, -2.5), (-9.6, 6.4), (16.4, 12.9), (16.6, -2.5)]; c = loft('cheek', [[(s*a, y, z) for y, z in q] for a in (21.2, 22.1)], 'paint'); bevel(c, .16, 2); cut(c, *[loft('c', [[(s*a, y, z) for y, z in ((-4+i*5.4, 2.2), (-2.6+i*5.4, 2.2), (-.2+i*5.4, 7.0), (-1.6+i*5.4, 7.0))] for a in (18, 25)], 'dark') for i in range(3)]); P += L([c])
        P += L([bevel(loft('hinge', [[(s*x, y, z) for x, z in ((20.4, -4.4), (22.9, -4.4), (22.9, -1.4), (20.4, -1.4))] for y in (a, a+4)], 'steel'), .2, 2) for a in (-9, 8)]); P += L([loft('tag', [[(s*a, y, z) for y, z in ((12.6, 3.2), (14.8, 3.2), (14.8, 6.2), (12.6, 6.2))] for a in (22.0, 22.25)], 'accent')])
        P += L([bevel(loft('ear', [[(s*x, y, z) for y, z in rr(-8, -14.5, 8, -4.5, 2)] for x in (19.4, 22.8)], 'frame'), .5, 3), disc((s*22.6, 0, -9.5), (s, 0, 0), 3.0, .7, 'steel', .2)]+[loft('slot', [[(s*x, y, z) for y, z in rect(-6.4+i*1.5, -13, -5.7+i*1.5, -10.8, .1)] for x in (22.7, 23.0)], 'dark') for i in range(9)])
        P += L([tube('duct', [(s*18.5, -13.8, -4), (s*17.5, -18.5, -4.5), (s*13, -21.5, -6), (s*7.5, -22.6, -8.5), (s*3, -21.8, -11)], 3.1, 'rubber', .45, 22, .45, 1.5), disc((s*18.6, -13.4, -4), (0, -1, 0), 4.0, 1.6, 'steel', .3), disc((s*13.2, -21.4, -5.9), (-s*.93, -.32, -.2), 3.95, 1.1, 'frame', .25)])
    # cooling nose under the screen
    nose = loft('nose', [oval(0, -17.0-o, a, b, z, 3, 40) for z, a, b, o in ((-19, 6, 4.4, 1.5), (-15, 8.6, 6.6, 2.6), (-7, 9, 7.6, 3.6), (-2.6, 8.0, 6.8, 3.8), (-1.6, 7.0, 5.8, 3.8))], 'frame'); g = cyl('c', (0, -20.8, -3.2), Z, 5.3, 6, 40, 'dark'); cut(nose, g); P += L([nose]+[slab('bar', rect(-5.4, -24.9+i*1.35, 5.4, -24.35+i*1.35), -3.0, -1.9, 'steel', .08, 1) for i in range(7)])
    P += L([tube('cable', [(s*4+k, -13.5, -14), (s*5+k, -16, -20), (s*3+k, -9, -26), (s*2+k, 0, -25)], .6, 'rubber', .6, 12) for s in (-1, 1) for k in (0, 1.5)]+[grille_at for grille_at in moved(grille(22, 12, 8), Matrix.Translation((0, 1.5, -24)) @ Matrix.Rotation(math.pi, 4, 'Y'))])
    # bracket to the ceiling
    P += [bevel(plate('arm', [(8, 6), (14, 3), (19, 9), (19, 26.6), (11, 26.6), (11, 15)], x-.9, x+.9, 'frame'), .25, 2) for x in (-6, 6)]+[bevel(cyl('axle', (-8.4, 13.4, 8.5), X, 1.9, 16.8, 28, 'steel'), .25, 2), slab('plate', rr(-12, 7, 12, 23, 1.6), 26.3, 27.7, 'frame', .25)]+[bolt((x, y, 26.4), (0, 0, -1), .7, .5) for x in (-10, 10) for y in (9, 21)]; return join('hangmonitor', P)

FLAT = (GUI, (-24, -4.1, -17.9), (24, -4.1, -17.9), (24, -4.1, 17.9), (-24, -4.1, 17.9), UV)
def flat_screen(): yield FLAT
def flat_monitor():
    """64 x 8 x 48 wall screen in a ruggedised frame"""
    P = []; b = front_slab('case', rect(-30.6, -22.6, 30.6, 22.6, 1.6), -2.4, 4.1, 'paint', .4, 3); P.append(b); P += over(FLAT, bezel(48, 35.8, 2.2, .75))
    for sx in (-1, 1):
        for sz in (-1, 1):   # corner bumpers
            q = [(sx*x, sz*z) for x, z in ((25.6, 24), (32, 24), (32, 14.2), (29.4, 14.2), (29.4, 21.4), (25.6, 21.4))]; P.append(front_slab('bumper', q, -4.0, 4.1, 'rubber', .5, 4)); P += [bolt((sx*30.8, -3.95, sz*18.6), (0, -1, 0), .55, .3), bolt((sx*27.4, -3.95, sz*22.8), (0, -1, 0), .4, .25)]
        P += [bevel(cyl('bar', (sx*31.0, -1.2, -14.6), Z, .7, 29.2, 20, 'steel'), .08, 1), front_slab('side', rr(sx*28.6-1.3, -12.6, sx*28.6+1.3, 12.6, .5), -3.2, -2.2, 'frame', .2)]+[front_slab('v', rect(sx*28.6-.9, -10.8+i*1.9, sx*28.6+.9, -9.9+i*1.9), -3.35, -3.0, 'dark', .06, 1) for i in range(12)]
        for z, s in ((22.3, 1), (-22.3, -1)): P += [front_slab('clamp', rr(sx*18.3-3.2, z-1.7, sx*18.3+3.2, z+1.7, .5), -4.0, 2, 'frame', .3, 3), front_slab('mark', rr(sx*18.3-1.7, z-.55, sx*18.3+1.7, z+.55, .2), -4.15, -3.9, 'accent', .05, 1)]
    k = (Vector((0, 4.1, -22)), Vector((-1, 0, 0)), Vector((0, 0, 44)), 60); P += lay(k, 0, 22, [slab('back', rr(-22, -15, 22, 15, 2.4), -.2, .02, 'dark', .02, 1)]); P += [bevel(cyl('led', (22.4, -3.4, -20.9), (0, -1, 0), .35, .5, 16, 'lamp'), .06, 1)]+[bevel(cyl('knob', (x, -2.4, -21), (0, -1, 0), .55, 1.2, 20, 'dark'), .1, 2) for x in (12.6, 10.6, 8.6)]; return join('flatmonitor', P)

def turret_mount():
    """36 x 22 x 12 cup in the ceiling that the gun hangs from"""
    P = [loft('cup', [oval(cx, 0, a, b, z, p, 72) for cx, a, b, z, p in ((-1.6, 9.0, 8.6, 8.4, 2.2), (-1.5, 11, 9.4, 8.7, 2.3), (-1.5, 16.2, 10.6, 13.6, 2.6), (-1.5, 17.6, 11.1, 14.4, 2.7), (-1.5, 18.2, 11.2, 15.3, 2.8))], 'paint'), loft('collar', [oval(-1.6, 0, a, a, z, 2, 64) for a, z in ((6.0, 3.3), (6.6, 3.0), (7.3, 3.1), (7.6, 3.6), (7.6, 9.0))], 'frame'), disc((-1.6, 0, 4.4), Z, 8.5, 1.3, 'steel', .25, 64), disc((-1.6, 0, 6.8), Z, 8.7, 1.2, 'dark', .25, 64)]
    P += [bolt((-1.6+6.95*math.cos(a), 6.95*math.sin(a), 3.15), (0, 0, -1), .35, .2) for a in [i*math.pi/6 for i in range(12)]]; P += [bevel(plate('horn', [(s*4.4, 3.4), (s*8.4, 3.2), (s*9.0, 8.6), (s*5, 8.6)], 2.6, 6.6, 'frame'), .3, 3) for s in (-1, 1)]
    P += [bevel(loft('sensor', [[(x, y, z) for y, z in rr(-2.4, 4.0, 2.4, 6.6, .6)] for x in (5, 7.4)], 'dark'), .2, 2), disc((7.3, 0, 5.3), X, .9, .5, 'accent', .12)]+[tube('cable', [(6, s*5, 6), (9, s*5.4, 7.4), (11, s*4.4, 9.6), (11.4, s*3.6, 12)], .5, 'rubber', .5, 12) for s in (-1, 1)]; return join('turretmount', P)
def turret_gun():
    """115 x 20 x 40 automatic cannon; it turns round (0, 0)"""
    P = []; az = -15.1; ax = (-1, 0, 0)
    P += [loft('dome', [oval(0, 0, a, a, z, 2, 56) for a, z in ((6.8, -2), (6.8, 2.6), (6.3, 4.4), (4.8, 6.2), (2.6, 7.1), (.6, 7.3))], 'frame'), disc((0, 0, 1.2), Z, 7.3, .9, 'steel', .2, 56)]
    side = [(-7.4, -4.6), (-4.6, -1.0), (17.5, -1.4), (24.8, -5.2), (27.2, -11.4), (27.2, -18.6), (22.6, -25.6), (6, -27.6), (-4.6, -26.2), (-7.4, -21)]; b = loft('body', [[(x if k > .9 else x*.96+.4, y, z if k > .9 else -14.4+(z+14.4)*.86) for x, z in side] for y, k in ((-9.4, .8), (-7.9, 1), (7.9, 1), (9.4, .8))], 'paint'); P.append(bevel(b, .35, 3, 16))
    for s in (-1, 1):
        k = (Vector((9.5, s*9.3, -25)), Vector((-s, 0, 0)), Vector((0, 0, 22)), 28); f = lambda u, v, o: lay(k, -s*u if s > 0 else u, v, o); g = lambda x: (x-9.5)*(-s)
        P += lay(k, g(-1.2), 13.6, [base(9, 13, 'frame', .5, 1.2)]+[slab('slot', rr(-3.2, -4.8+i*3.6, 3.2, -3.0+i*3.6, .7), .4, .8, 'dark', .16, 2) for i in range(3)]+corners(9, 13))+lay(k, g(13.6), 12.6, [slab('ring', oval2(5.2), -.2, .9, 'frame', .25, 2), slab('cover', oval2(4.0), .5, 1.4, 'steel', .3, 3)]+[bolt((4.6*math.cos(a), 4.6*math.sin(a), .85), Z, .3, .2) for a in [i*math.pi/4 for i in range(8)]])
        P += lay(k, g(5.4), 4.0, [base(6, 3.6, 'dark')]+[slab('sign', rr(-2.4, -1.2, 2.4, 1.2, .3), .4, .6, 'accent', .06, 1)])+lay(k, g(20.6), 4.6, [base(7, 4.6, 'frame')]+corners(7, 4.6))+lay(k, g(5.8), 19.4, [slab('rail', rr(-10.5, -.8, 10.5, .8, .4), -.2, .7, 'steel', .15, 2)])
        P += [bevel(plate('yoke', [(s*4.6, -9), (s*7.0, -9), (s*7.0, -23.5), (s*4.6, -23.5)], -22, -5, 'frame'), .5, 3), bevel(cyl('pivot', (-14.4, s*6.6, az), (0, s, 0), 3.4, 2.4, 32, 'steel'), .35, 3)]
        P.append(tube('feed', [(-19, s*3.4, -23), (-15, s*6.6, -27.5), (-6, s*7.8, -28.6), (3, s*6.6, -26.5)], 1.5, 'rubber', .3, 18, .3, 1.0))
    P += [bevel(loft('lens', [[(x, y, z) for y, z in rr(-4.4, -12.4, 4.4, -7.4, 1.2)] for x in (26.0, 28.0)], 'frame'), .3, 3), bevel(loft('glass', [[(x, y, z) for y, z in rr(-3.5, -11.6, 3.5, -8.2, .8)] for x in (27.8, 28.2)], 'lamp'), .08, 1), bevel(loft('light', [[(x, y, z) for y, z in rr(-3.4, -17.8, 3.4, -15.2, .5)] for x in (26.8, 27.7)], 'accent'), .12, 2)]
    # breech, recoil sleeve, barrel in a slotted jacket, muzzle brake
    P += [bevel(loft('breech', [[(x, y, z) for y, z in rect(-4.8, -21.5, 4.8, -8.7, 1.6)] for x in (-30.5, -4)], 'dark'), .4, 3), bevel(loft('mag', [[(x+(z+22)*-.22, y, z) for x, y in rect(-18, -3.2, -9, 3.2, .8)] for z in (-22, -31.8)], 'frame'), .4, 3)]
    P += [bevel(cyl('sleeve', (-29.5, 0, az), ax, 6.0, 10.8, 40, 'frame'), .5, 3), bevel(cyl('ring', (-38.6, 0, az), ax, 5.4, 2.4, 40, 'steel'), .3, 2)]; j = cyl('jacket', (-40, 0, az), ax, 4.6, 36, 40, 'paint'); cut(j, join('cuts', [moved([loft('c', [[(-43.5-i*5.2+x, y, z) for x, y in rr(-1.7, -.8, 1.7, .8, .75, 3)] for z in (2, 7)], 'dark')], Matrix.Translation((0, 0, az)) @ Matrix.Rotation(a*math.pi/4, 4, 'X'))[0] for i in range(6) for a in range(8)])); P.append(j)
    P += [cyl('barrel', (-38, 0, az), ax, 3.1, 44, 32, 'steel')]+[bevel(cyl('band', (x, 0, az), ax, 4.9, 1.0, 40, 'steel'), .15, 2) for x in (-40.2, -57.6, -75)]; m = cyl('muzzle', (-77.5, 0, az), ax, 4.4, 10.4, 40, 'dark'); bevel(m, .4, 3); cut(m, cyl('bore', (-80, 0, az), ax, 1.9, 12, 28, 'dark'), *[loft('c', [[(-80-i*3+x, y, z) for x, z in rr(-.7, az-2, .7, az+2, .4, 3)] for y in (-8, 8)], 'dark') for i in range(3)]); P.append(m); return join('turretgun', P)
def oval2(r, n=36): return [(r*math.cos(2*math.pi*i/n), r*math.sin(2*math.pi*i/n)) for i in range(n)]

def locker():
    """80 x 37 x 96 weapon locker for the roll-up door that shutter() makes; the control housing on the right has a flat face for the keypad of the map"""
    B = lambda x0, y0, z0, x1, y1, z1, m, e=.3, s=3: bevel(loft('b', [[(x, y, z) for x, y in rect(x0, y0, x1, y1)] for z in (z0, z1)], m), e, s, 40)
    P = [B(-38, -14.8, 6.2, -36, 16, 88, 'paint'), B(-38, -16, 0, 42, 16, 6, 'frame', .45), B(-36.4, 12, 5.6, 26.6, 16, 87, 'dark', .1, 1), B(-36.2, -11.8, 82, 26.2, 12.4, 84, 'dark', .15, 2), B(-36, -14, 5.9, 26, 12.1, 6.3, 'dark', .05, 1)]
    lid = [(-15.0, 87.6), (-15.6, 86.9), (-15.6, 86.2), (-16, 86.0), (-16, 90.8), (-15.3, 93.4), (-13.4, 95.3), (-10.8, 96), (15.4, 96), (16, 95.4), (16, 87.6)]; P.append(bevel(loft('lid', [[(x, y, z) for y, z in lid] for x in (-38, 42)], 'paint'), .22, 2, 30))
    for x in (-24, -3, 18): P.append(bevel(loft('band', [[(a, y, z) for y, z in ((-16.25, 88.2), (-16.25, 90.9), (-15.5, 93.6), (-13.5, 95.55), (-10.8, 96.25), (12, 96.25), (12, 95.6), (-10.6, 95.6), (-13.1, 95.0), (-14.9, 93.2), (-15.6, 90.7), (-15.6, 88.2))] for a in (x-1.5, x+1.5)], 'frame'), .1, 2, 30))
    P += [bolt((x+s, -16.2, 89.4), (0, -1, 0), .4, .2) for x in (-24, -3, 18) for s in (-.8, .8)]
    # door frame: posts with a guide channel, sill with tread, lintel with a brush
    for x, s in ((-37, 1), (27.2, -1)): P += [front_slab('post', rr(x-1.05, 5.8, x+1.05, 86.4, .3), -16.0, -14.6, 'frame', .2)]+[bolt((x, -15.95, z), (0, -1, 0), .42, .2) for z in (9, 22, 35, 48, 61, 74, 84)]+[B(x+s*.9-.12, -14.9, 6, x+s*.9+.12, -12.9, 86, 'steel', .05, 1)]
    P += [front_slab('brush', rect(-35.8, 85.4, 25.8, 86.6), -15.0, -14.7, 'rubber', .05, 1)]+[front_slab('sill', rr(-35, .9, 25, 5.0, .5), -16.4, -15.8, 'dark', .16)]+[front_slab('slot', rr(-33+i*6, 2.0, -29+i*6, 3.9, .5), -16.55, -16.2, 'steel', .1) for i in range(10)]
    # inside: ribbed back with pegs, rails and light strips
    P += [front_slab('rib', rr(x-3.1, 9, x+3.1, 80, .5), 11.2, 12.2, 'frame', .3) for x in (-31, -22.4, -13.8, -5.2, 3.4, 12, 20.6)]+[front_slab('rail', rr(-35.6, z-1.1, 25.6, z+1.1, .3), 10.6, 11.6, 'steel', .15) for z in (26, 48, 70)]
    P += [bevel(cyl('hole', (x, 10.65, z), (0, -1, 0), .45, .12, 14, 'dark'), .02, 1) for z in (26, 48, 70) for x in range(-34, 26, 3)]+[B(-34, -10, 81.2, 24, -7.4, 82.1, 'lamp', .2, 2), B(-34.8, -10.8, 81.7, 24.8, -6.6, 82.2, 'steel', .1, 1)]
    # control housing
    side = [(-16, 5.6), (-16, 50), (-21, 57), (-21, 78), (-16, 86), (-16, 88), (16, 88), (16, 5.6)]; P.append(bevel(loft('housing', [[(x, y, z) for y, z in side] for x in (28.0, 42)], 'paint'), .4, 3, 20)); P.append(B(26, -15, 5.8, 28.2, 16, 88, 'dark', .1, 1))
    P += [front_slab('rim', rr(28.4, 57.4, 41.6, 77.6, .8), -21.18, -20.8, 'frame', .08)]; cut(P[-1], hole(rr(29.3, 58.3, 40.7, 76.7, .5), -23, -19)); P += [front_slab('pad', rr(29.2, 58.2, 40.8, 76.8, .5), -21.05, -20.7, 'dark', .03, 1)]
    F = (Vector((35, -16, 6)), Vector((1, 0, 0)), Vector((0, 0, 44)), 13)
    P += lay(F, 0, 22, [base(11.4, 40, 'frame', .45, .9)]+corners(11.4, 40))+lay(F, 0, 34.4, [slab('sign', rr(-4.6, -5, 4.6, 5, .4), .3, .7, 'dark', .1)]+[slab('stripe', [(-4.2+i*2.4+max(0, -(i*2.4))*0, -4.4), (-3.0+i*2.4, -4.4), (-1.8+i*2.4, 4.4), (-3.0+i*2.4, 4.4)], .62, .82, 'accent', .04, 1) for i in range(3)])
    P += lay(F, 0, 18.4, moved(grille(8.6, 17, 11), Matrix.Translation((0, 0, .5))))+lay(F, -2.6, 5.6, [slab('lampbase', rr(-1.7, -1.3, 1.7, 1.3, .4), .3, 1.0, 'steel', .15), slab('lamp', rr(-1.1, -.7, 1.1, .7, .3), .9, 1.3, 'lamp', .12)])+lay(F, 2.6, 5.6, [disc((0, 0, .4), Z, 1.5, .8, 'steel', .15), slab('key', rr(-.18, -.8, .18, .8, .1), 1.1, 1.28, 'dark', .02, 1)])
    P += [tube('conduit', [(x, -16.2, 46), (x, -17.4, 47.6), (x, -17.8, 50), (x, -18.4, 52.2), (x, -17.6, 53)], .62, 'rubber', .3, 16, .3, .7) for x in (30.4, 32.4)]+[disc((x, -16.1, 45.8), (0, -.8, .6), 1.0, .7, 'steel', .14, 24) for x in (30.4, 32.4)]
    for z in (60, 67.5, 75): P += [loft('fin', [[(42.0+a, y, z+b) for y, b in rr(-19, -1.0, -8, 1.0, .5)] for a in (-.2, .55)], 'frame')]
    # outer sides, back and top
    L = (Vector((-38, 0, 0)), Vector((0, -1, 0)), Vector((0, 0, 88)), 32); R = (Vector((42, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 88)), 32); K = (Vector((0, 16, 0)), Vector((-1, 0, 0)), Vector((0, 0, 88)), 80); T = (Vector((2, -9, 96)), Vector((1, 0, 0)), Vector((0, 24, 0)), 80)
    for k in (L, R):
        P += lay(k, 0, 66, hatch(23, 32))+lay(k, 0, 27, [slab('press', rr(-12, -18, 12, 18, 1.4), -.2, .3, 'paint', .18, 2)])
        for v in (18, 27, 36): P += lay(k, 0, v, [slab('rib', rr(-9.5, -1.6, 9.5, 1.6, 1.4), .1, .85, 'paint', .35, 3)])
    P += lay(K, 0, 44, [slab('press', rr(-34, -36, 34, 36, 2), -.2, .35, 'paint', .2, 2)])+lay(T, -18, 12, moved(grille(26, 12, 8), Matrix.Translation((0, 0, .05))))+lay(T, 18, 12, hatch(26, 14)); return join('locker', P)

def shutter(parts):
    """the locker as the game animates it: the body on the root joint, eight real slats that bend round joint8 as they roll up. The slats keep the game's own material and picture layout, so every skin still shows its own lettering"""
    import numpy as np, game
    m = game.mesh('models/md5/environments/storagecabinet.md5mesh'); H = m.pos[2:, 2]; J = list(zip(m.names, m.parents, m.pos, m.quat[:, :3]))   # joints: origin, joint9 behind the door, joint8 to joint1 down its front
    out = []
    for mat, P, N, U, T in parts: P, N = (np.stack([-v[:, 1], v[:, 0], v[:, 2]], 1) for v in (np.asarray(P), np.asarray(N))); W = np.zeros((len(P), 10)); W[:, 0] = 1; out.append((mat, P, np.stack([U[:, 0], 1-U[:, 1]], 1), np.asarray(T)[:, ::-1], W))
    prof = []; pitch = 10.29
    for i in range(7):   # one slat: rounded nose, flat face, step back to the hinge
        z = 87-i*pitch; prof += [(z-pitch*a, x) for a, x in ((0, 13.45), (.02, 13.75), (.06, 14.05), (.11, 14.22), (.18, 14.28), (.34, 14.3), (.5, 14.3), (.66, 14.3), (.8, 14.26), (.87, 14.12), (.93, 13.85), (.98, 13.5))]
    prof += [(15, 13.5), (14.8, 14.0), (14.4, 14.2), (12.4, 14.25), (11.4, 14.6), (11.05, 15.6), (10.8, 15.85), (10.4, 16), (6.7, 16), (6.35, 15.85), (6.2, 15.5), (6.1, 14.2)]
    back = [(6.1, 13.2)]+[(87-pitch*k/4, 13.0) for k in range(30, -1, -1)]; ys = [-36.0, -35.85]+[-36+62*i/12 for i in range(1, 12)]+[25.85, 26.0]
    def strip(line, front):
        P = np.array([(x-(.12 if y in (-36, 26) else 0)*(1 if front else -1), y, z) for z, x in line for y in ys]); U = np.array([((y+36)/62, (87-z)/81) for z, x in line for y in ys]); n = len(ys); T = []
        for i in range(len(line)-1):
            for j in range(n-1): a = i*n+j; T += [(a, a+n, a+1), (a+1, a+n, a+n+1)]
        return P, U, np.array(T)
    parts = [strip(prof, True), strip(back, False)]; ends = []
    zs = np.linspace(87, 6.1, 60); xf = np.interp(-zs, [-z for z, x in prof], [x for z, x in prof])
    for y in (-36, 26): P = np.array([(x, y, z) for z, x0 in zip(zs, xf) for x in (13.0, x0-.12)]); U = np.array([(.05+(x-14)*.01, (87-z)/81) for x, y_, z in P]); T = [t for i in range(59) for t in ((2*i, 2*i+1, 2*i+2), (2*i+1, 2*i+3, 2*i+2))]; parts.append((P, U, np.array(T)))
    P = np.concatenate([p[0] for p in parts]); U = np.concatenate([p[1] for p in parts]); o = np.cumsum([0]+[len(p[0]) for p in parts]); want = [(1, 0, 0), (-1, 0, 0), (0, -1, 0), (0, 1, 0)]; T = []
    for (p, u, t), k, d in zip(parts, o, want):
        n = np.cross(p[t[:, 1]]-p[t[:, 0]], p[t[:, 2]]-p[t[:, 0]]).sum(0); T.append((t if n@np.array(d) < 0 else t[:, ::-1])+k)   # clockwise
    T = np.concatenate(T); W = np.zeros((len(P), 10)); h = H; z = np.clip(P[:, 2], h[-1], h[0]); i = np.clip(np.searchsorted(-h, -z, 'right')-1, 0, 6); f = (h[i]-z)/(h[i]-h[i+1]); r = np.arange(len(P)); W[r, 2+i] = 1-f; W[r, 3+i] += f; W[W < .002] = 0; W /= W.sum(1, keepdims=True)
    out.append(('textures/object/storagecabdoor', P, U, T, W)); S = np.zeros((4, 10)); S[:2, 9] = 1; S[2:, 1] = 1
    out.append(('textures/common/shadow', np.array([(14., -36, 15), (14, 26, 15), (-13.5, 26, 86.5), (-13.5, -36, 86.5)]), np.array([(0., 1), (1, 1), (1, 0), (0, 0)]), np.array([(0, 1, 2), (0, 2, 3)]), S)); return J, out
