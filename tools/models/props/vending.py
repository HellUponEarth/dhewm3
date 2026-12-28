# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Machines that stand in the halls: drinks machine, snack machine, information terminal, information booth, tool chest.
All face -y like the game's. Pictures that the game's skins change (advertisements, can buttons) are flat panels from build.py that lie in the recesses made here."""
from kit import *
from office import rr, slab, frame_at, key, X, Y, Z

def front_slab(name, q, y0, y1, mat, e=.12, seg=2, angle=40):
    """outline in (x, z) standing upright, from y0 (outside) to y1"""
    return bevel(loft(name, [[(x, y, z) for x, z in q] for y in (y0, y1)], mat), e, seg, angle)
def hole(q, y0, y1): return loft('c', [[(x, y, z) for x, z in q] for y in (y0, y1)], 'dark')
def vents(x0, x1, z0, n, step, y, h=.55, out=.5, mat='dark'):
    """louvres: slanted blades one above the other, on a face that looks to -y"""
    return [bevel(plate('blade', [(y, z0+i*step), (y-out, z0+i*step), (y-out, z0+i*step+h*.4), (y, z0+i*step+h)], x0, x1, mat), .06, 1) for i in range(n)]
def foot(x, y, h=1.6, r=1.3): return [bevel(cyl('foot', (x, y, 0), Z, r, .6, 24, 'rubber', r*.85), .08, 1), cyl('stem', (x, y, .5), Z, r*.4, h, 16, 'steel')]

def soda():
    """39 x 31 x 85 drinks machine: advertisement on the left, column with screen, coins and can buttons on the right"""
    P = []; side = [(15.4, 1.2), (-13.4, 1.2), (-13.4, 7.4), (-14.6, 7.4), (-14.6, 23.6), (-13.2, 37), (-13.2, 77.9), (-15.9, 77.9), (-15.9, 85.1), (15.4, 85.1)]
    b = plate('body', side, -19.4, 7.4, 'paint'); q = plate('col', [(15.4, 1.2), (-13.4, 1.2), (-13.4, 7.4), (-14.6, 7.4), (-14.6, 85.1), (15.4, 85.1)], 7.4, 19.8, 'paint'); bevel(b, .45, 3, 24); bevel(q, .45, 3, 24)
    cut(b, plate('c', [(-14.45, 23.9), (-13.02, 37.1), (-13.02, 77.5), (-20, 77.5), (-20, 23.9)], -18.4, 6.4, 'dark'), hole(rr(-18.9, 78.5, 6.9, 84.5, .6), -20, -15.7), hole(rr(-15.6, 10.2, 3.9, 17.0, 1.0), -20, -7.4), hole(rect(-17.8, 1.9, 5.9, 6.7), -20, -12.6)); P.append(b)
    cut(q, hole(rect(8.4, 22.7, 18.8, 51.4), -20, -10.6), hole(rr(8.7, 66.4, 18.9, 77.5, .7), -20, -13.4), hole(rr(8.9, 8.7, 18.5, 20.6, .6), -20, -13.9)); P.append(q)
    # aluminium frame round the advertisement, following its slope
    for x0, x1 in ((-19.1, -18.05), (6.0, 7.1)): P.append(bevel(plate('rail', [(-15.1, 23.2), (-15.1, 24.2), (-13.75, 37.1), (-13.75, 78.0), (-12.9, 78.0), (-12.9, 37), (-14.3, 23.2)], x0, x1, 'steel'), .14, 2))
    P += [front_slab('rail', rect(-19.1, z, 7.1, z+1), y, y+.9, 'steel', .14) for z, y in ((23.1, -15.15), (77.0, -13.8))]
    P += [front_slab('trim', rr(-19.2, 78.2, 7.2, 84.8, .8), -16.2, -15.8, 'steel', .1)]; cut(P[-1], hole(rr(-18.7, 78.7, 6.7, 84.3, .5), -18, -14))
    # delivery tray: hood, flap and lip
    f = front_slab('tray', rr(-16.6, 9.2, 4.9, 18.0, 1.4), -15.35, -14.3, 'frame', .25, 3); cut(f, hole(rr(-15.2, 10.6, 3.5, 16.6, .8), -18, -12)); P.append(f); P.append(front_slab('flap', rr(-15.0, 10.9, 3.3, 16.4, .5), -12.6, -12.3, 'dark', .08, 1)); P.append(bevel(cyl('bar', (-15.2, -13.4, 16.2), X, .35, 18.7, 16, 'steel'), .05, 1))
    P.append(bevel(plate('chute', [(-14.8, 10.7), (-8, 12.4), (-8, 11.6), (-14.8, 10.1)], -15.1, 3.4, 'steel'), .08, 1)); P += vents(-17.6, 5.7, 2.2, 5, .9, -12.5, .7, .6)
    # the column: screen bezel, coin and note slots, keypad, frame of the can buttons, change cup, lock
    f = front_slab('bezel', rr(8.4, 66.2, 19.4, 77.8, .9), -15.05, -14.3, 'frame', .2, 3); cut(f, hole(rr(9.25, 67.2, 18.95, 77.0, .3), -18, -12)); P.append(f)
    n = front_slab('coins', rr(8.6, 53.4, 19.2, 65.2, .8), -15.2, -14.3, 'frame', .22, 3); cut(n, hole(rr(9.6, 61.8, 14.6, 62.7, .2), -18, -14.6), hole(rr(16.2, 60.7, 16.8, 63.6, .2), -18, -14.6)); P.append(n); P += [front_slab('lip', rr(9.2, 61.1, 15.0, 61.7, .15), -15.9, -15.1, 'steel', .1), front_slab('ring', rr(15.7, 60.2, 17.3, 60.6, .15), -15.6, -15.1, 'steel', .08)]
    for i in range(3):
        for k in range(4): P.append(front_slab('key', rr(9.6+i*1.75, 54.3+k*1.55, 10.95+i*1.75, 55.45+k*1.55, .2, 3), -15.65, -15.1, 'lamp' if k else 'accent', .1, 1))
    P += [bevel(cyl('return', (17.4, -15.1, 57), (0, -1, 0), 1.0, .7, 24, 'steel'), .12, 2), bevel(cyl('led', (17.4, -15.1, 54.8), (0, -1, 0), .35, .25, 16, 'lamp'), .06, 1)]
    for z in (22.9, 28.6, 34.3, 40.0, 45.6, 51.0): P.append(front_slab('rung', rect(8.4, z-.18, 18.8, z+.18), -11.4, -10.5, 'steel', .08, 1))
    P += [front_slab('post', rect(x, 22.5, x+.6, 51.6), -14.95, -10.5, 'frame', .12) for x in (7.9, 18.7)]
    c = front_slab('cup', rr(8.8, 8.6, 18.6, 20.7, .7), -15.1, -14.2, 'frame', .22, 3); cut(c, hole(rr(10.1, 10, 17.3, 16.0, .8), -18, -12)); P.append(c); P.append(front_slab('swing', rr(10.3, 10.6, 17.1, 15.8, .5), -14.1, -13.8, 'steel', .08, 1)); P.append(bevel(cyl('lock', (13.7, -14.9, 18.4), (0, -1, 0), 1.0, .5, 28, 'steel'), .1, 2)); P.append(front_slab('keyway', rr(13.55, 17.9, 13.85, 18.9, .08, 2), -15.5, -15.3, 'dark', .02, 1))
    P.append(bevel(cyl('bump', (13.6, -14.4, 82), (0, -1, 0), 1.9, .4, 36, 'steel'), .1, 2)); P.append(bevel(cyl('bump', (13.6, -14.7, 82), (0, -1, 0), 1.35, .3, 36, 'accent'), .08, 2))
    # sides: pressed panels, handles, louvres; back: cooler; top: caps
    for s, x in ((-1, -19.4), (1, 19.8)):
        P += [bevel(loft('press', [[(x+s*o, y, z) for y, z in rect(-10+i, 27+i, 12-i, 76-i, 1.5)] for o, i in ((-.2, 0), (.35, .35))], 'paint'), .1, 2, 24), bevel(loft('press', [[(x+s*o, y, z) for y, z in rect(-10+i, 9.5+i, 12-i, 23.5-i, 1.5)] for o, i in ((-.2, 0), (.35, .35))], 'frame'), .1, 2, 24)]
        P += [bevel(loft('slot', [[(x+s*o, y, z) for y, z in rr(-7+j*4.1, 12+k*2.0, -3.9+j*4.1, 12.9+k*2.0, .4, 3)] for o in (.25, .6)], 'dark'), .08, 1) for j in range(4) for k in range(5)]
        P += [bolt((x+s*.35, y, z), (s, 0, 0), .42, .2) for y in (-8.6, 10.6) for z in (28.6, 74.4)]
    P.append(bevel(loft('back', [[(x, y, z) for x, z in rect(-17, 5, 17.4, 80, 2)] for y in (15.2, 16.0)], 'frame'), .2, 2)); P += [bevel(cyl('fin', (-13, 16.4, 12+i*3.0), X, .3, 26.4, 10, 'dark'), .05, 1) for i in range(12)]; P += [bevel(loft('stay', [[(x+dx, y, z) for dx, y in ((0, 15.8), (.6, 15.8), (.6, 16.9), (0, 16.9))] for z in (10, 47)], 'steel'), .06, 1) for x in (-12, .1, 12.4)]
    P += [bolt((x, y, 85.0), Z, .7, .35) for x in (-17, 17.4) for y in (-12.6, 12.8)]; P += [p for x in (-16.6, 17) for y in (-10.6, 12.6) for p in foot(x, y)]
    return join('soda', P)

SODA = 'models/mapobjects/filler/sodamachine'
def soda_panels():
    """advertisement, header and can buttons with the game's pictures: (material, four corners, uv)"""
    ad = lambda m, x0, x1, u, rows, o: [(m, (x0, y0-o, z0), (x1, y0-o, z0), (x1, y1-o, z1), (x0, y1-o, z1), ((u[0], v0), (u[1], v0), (u[1], v1), (u[0], v1))) for (y0, z0, v0), (y1, z1, v1) in zip(rows, rows[1:])]
    yield from ad(SODA, -18.3, 6.3, (.012, .152), [(-14.46, 24, .282), (-13.04, 37.1, .436), (-13.04, 77.4, .910)], .02)
    yield from ad(SODA+'_add2', -18.1, 6.1, (0, 1), [(-14.46, 24, 0), (-13.04, 37.1, .253), (-13.04, 77.3, 1)], .14)
    yield from ad(SODA+'_add', -18.7, 6.7, (0, 1), [(-15.74, 78.6, 0), (-15.74, 84.4, 1)], .06)
    yield from ad(SODA, 8.5, 18.7, (.164, .223), [(-10.6, 22.9, .269), (-10.6, 51.2, .602)], .06)
    yield 'textures/common/entitygui', (9.3, -13.5, 67.3), (18.9, -13.5, 67.3), (18.9, -13.5, 76.9), (9.3, -13.5, 76.9), ((0, 0), (1, 0), (1, 1), (0, 1))

def bow(x, y=-22.7): return y+6.3*(x/20.6)**2   # the snack machine's curved front
def arc(o=0, x=20.6, n=24): return [(x*(2*i/n-1), bow(x*(2*i/n-1))+o) for i in range(n+1)]

def snacks():
    """54 x 58 x 98 snack machine with a curved front; shelves with coils and bags behind the window"""
    P = []; ring = lambda o: arc(o)+[(26.9-o, -9.3), (26.9-o, 18.7), (23.9-o, 21.8-o), (-23.9+o, 21.8-o), (-26.9+o, 18.7), (-26.9+o, -9.3)]; at = lambda q, z: [(x, y, z) for x, y in q]
    b = loft('body', [at(ring(.4), 12.4), at(ring(0), 12.9), at(ring(0), 82.6), at(ring(.3), 82.9)], 'paint')
    cut(b, loft('c', [at(rect(-20.4, -40, 20.4, -5.6), z) for z in (49.7, 71.7)], 'dark'), loft('c', [at(arc(1.6, 20.4)+[(20.4, -5.6), (-20.4, -5.6)], z) for z in (40.9, 80.5)], 'dark'), loft('c', [at(rect(-8.8, -30, 8.8, -10.5), z) for z in (13.6, 21.2)], 'dark')); P.append(bevel(b, .3, 2, 34))
    P.append(bevel(loft('head', [at(ring(.3), 83.2), at(ring(-.1), 83.6), at(ring(-.1), 95.4), at(ring(1.1), 97.3), at(ring(2.4), 98)], 'lamp'), .25, 3, 34)); P.append(loft('gap', [at(ring(.9), z) for z in (82.6, 83.5)], 'rubber'))
    P.append(bevel(loft('plinth', [at(arc(6, 18.2)+[(23.8, -5.8), (23.8, 16), (-23.8, 16), (-23.8, -5.8)], z) for z in (.8, 12.6)], 'frame'), .3, 2, 34)); P += [bolt((x, bow(x)+5.95, 6.6), (x/20.6*.55, -1, 0), .5, .3) for x in (-15, -7.5, 0, 7.5, 15)]
    # window frame and header trim, bent like the front
    def bent(z0, z1, o0, o1, mat, x=20.6, e=.15): return bevel(loft('bent', [at(arc(o0, x)+arc(o1, x)[::-1], z) for z in (z0, z1)], mat), e, 2, 40)
    P += [bent(47.9, 49.8, -.7, 1.2, 'steel', 21.6), bent(71.6, 73.5, -.7, 1.2, 'steel', 21.6), bent(79.4, 82.4, -.35, .4, 'frame', 20.6), bent(74.3, 78.6, -.25, .4, 'dark', 20.2)]; P += [bevel(loft('post', [[(s*x, y, z) for x, y in ((20.2, -16.2), (21.0, -17.3), (22.1, -16.5), (21.4, -14.4), (20.2, -14.4))] for z in (47.9, 73.5)], 'steel'), .15, 2) for s in (-1, 1)]
    P += [bevel(loft('slot', [[(x+u*math.cos(t)+w*math.sin(t), bow(x)-.35+u*math.sin(t)*1-w*math.cos(t)*0, z) for u, w in ((-1.1, 0), (1.1, 0))]+[(x+u*math.cos(t), bow(x)+.2+u*math.sin(t), z) for u in (1.1, -1.1)] for z in (zz, zz+.7)], 'rubber'), .06, 1) for x in (-16, -12, -8, -4, 0, 4, 8, 12, 16) for t in [math.atan(12.6*x/424)] for zz in (75.2, 77.0)]
    # inside: light, three shelves, coils and bags in front of the game's picture
    P.append(bevel(cyl('tube', (-18, -13.6, 79.0), X, .6, 36, 16, 'screen'), .1, 1))
    for z in (50.6, 57.6, 64.8):
        P.append(bevel(loft('shelf', [at(arc(3.0, 20.2)+[(20.2, -5.7), (-20.2, -5.7)], z+d) for d in (0, .4)], 'steel'), .08, 1, 50)); P.append(bevel(loft('rail', [at(arc(2.7, 20.2)+arc(3.1, 20.2)[::-1], z+d) for d in (-.3, .9)], 'dark'), .06, 1, 50))
        for i in range(8):
            x = -17.5+i*5; y0 = bow(x)+3.6; P.append(slab('tag', rr(-.8, -.35, .8, .35, .1, 2), 0, .15, 'lamp', .03, 1)); P[-1].data.transform(frame_at((x, bow(x)+2.72, z+.3), (1, 12.6*x/424, 0), Z))
            if (i*7+int(z)) % 5 == 0: continue
            P.append(hose('coil', [(x+1.7*math.cos(a), y0+a*.17, z+2.3+1.7*math.sin(a)) for a in [k*math.pi/4 for k in range(41)]], .13, 'steel', 5, 1))
            for k in range(2):
                h, w = 4.4+(i*3+k) % 3*.5, 1.75; yy = y0+.7+k*2.6; m = ('accent', 'paint', 'lamp', 'accent', 'frame')[(i*3+int(z)+k) % 5]
                P.append(bevel(loft('bag', [[(x+w*sx*c, yy+t*sy, z+.5+h*f) for sx, sy in ((-1, -.1), (-.6, -1), (.6, -1), (1, -.1), (1, .1), (.6, 1), (-.6, 1), (-1, .1))] for f, c, t in ((0, .9, .1), (.06, .92, .12), (.2, 1, .7), (.5, .96, .85), (.8, 1, .6), (.94, .92, .12), (1, .9, .1))], m), .08, 1, 60))
    # delivery hatch and the pay unit with its screen
    f = bent(12.7, 22.6, -.8, .6, 'frame', 10.4, .2); cut(f, loft('c', [at(rect(-8.6, -40, 8.6, -10), z) for z in (13.9, 21.0)], 'dark')); P.append(f); P.append(bent(14.0, 20.9, .7, .95, 'dark', 8.5, .05)); P.append(bent(14.6, 15.4, .1, .8, 'steel', 4, .1))
    u = plate('pay', [(-20, 29.6), (-23.2, 30.0), (-29.1, 36.4), (-24.6, 45.9), (-23.4, 47.3), (-20, 47.3)], -7.7, 7.7, 'frame'); bevel(u, .35, 3, 24); T = frame_at((0, -29.0, 37.4), X, (0, 4.2, 8)); c = loft('c', [[(x, y, z) for x, y in rr(-6.2, -.15, 6.2, 9.2, .2)] for z in (-.12, 3)], 'dark'); c.data.transform(T); cut(u, c); P.append(u)
    z = loft('bezel', [[(x, y, z) for x, y in rr(-6.9, -.7, 6.9, 9.8, .5)] for z in (-.1, .35)], 'dark'); cut(z, loft('c', [[(x, y, z) for x, y in rr(-6.05, -.05, 6.05, 9.1, .15)] for z in (-2, 2)], 'dark')); P += moved([bevel(z, .12, 2)], T)
    s = Matrix(frame_at((0, -26.1, 33.1), X, (0, -5.9, 6.4))); P += moved([slab('slit', rr(-4.6, -.6, 1.2, .3, .2), .0, .4, 'steel', .08, 1), slab('slit', rr(-4.2, -.3, .8, 0, .08), .3, .45, 'dark', .02, 1), slab('coin', rr(3.0, -1.2, 5.2, 1.0, .3), 0, .4, 'steel', .1, 2), slab('slit', rr(3.95, -.9, 4.25, .7, .08), .3, .45, 'dark', .02, 1)], s)
    P += [bolt((sx*x, bow(x)-.05, z), (sx*x/20.6*.55, -1, 0), .4, .25, kind='sock') for sx in (-1, 1) for x, z in ((12, 26), (18.6, 26), (12, 45), (18.6, 45))]
    # sides: panels, catches; back: cooler housing
    for sx in (-1, 1):
        P += [bevel(loft('press', [[(sx*(26.8+o), y, z) for y, z in rect(-6+i, z0+i, 15.6-i, z1-i, 1.2)] for o, i in ((-.2, 0), (.4, .35))], m), .1, 2, 24) for z0, z1, m in ((17, 30, 'frame'), (33, 66, 'paint'), (69, 80, 'frame'))]; P += [bevel(loft('catch', [[(sx*(27.0+o), y, z) for y, z in rr(2.4, zz, 7.2, zz+5, .6)] for o in (.1, 1.0)], 'steel'), .2, 2) for zz in (21, 72)]
        P += [bevel(loft('chev', [[(sx*(27.1+o), 4.8+q*a, 49.5+w*(b+1.6)) for a, b in ((-6, 9.5), (-4.4, 9.5), (0, 2.2), (0, -.4))] for o in (.05, .35)], 'lamp'), .05, 1) for q in (-1, 1) for w in (-1, 1)]
    k = loft('cool', [[(x, y, z) for x, z in rect(-21.1+i, .2+i*.4, 21.1-i, 95.5-i*.8, 1.5)] for y, i in ((21, 0), (25.8, 0), (28.9, 3))], 'dark'); cut(k, loft('c', [[(x, y, z) for x, z in rect(-14, 24, 14, 42, 1)] for y in (28.0, 32)], 'dark')); P.append(bevel(k, .4, 3, 24)); P += [bevel(loft('rib', [[(x, y, z) for x, z in rr(-13.4, 25.4+i*2.6, 13.4, 26.6+i*2.6, .4, 3)] for y in (27.8, 29.2)], 'steel'), .1, 1) for i in range(6)]
    P += [bevel(cyl('fan', (0, 28.6, 62), Y, 7.2, .7, 48, 'frame'), .2, 2), bevel(cyl('hub', (0, 29.1, 62), Y, 2.0, .6, 32, 'steel'), .15, 2)]+[bevel(loft('grid', [[(r*math.cos(2*math.pi*j/64), y, 62+r*math.sin(2*math.pi*j/64)) for j in range(64)] for r, y in ((q-.2, 29.2), (q+.2, 29.2), (q+.2, 29.6), (q-.2, 29.6), (q-.2, 29.2))], 'dark', cap=False), .01, 1) for q in (3.4, 4.8, 6.2)]
    return join('snacks', P)

def snack_panels():
    """the game's picture of the snacks behind ours, its breakable glass, the sign and the pay screen"""
    M = 'models/mapobjects/filler/snackmachine'; Q = ((0, 0), (1, 0), (1, 1), (0, 1)); yield M+'_snacks', (-20.5, -5.7, 40.9), (20.5, -5.7, 40.9), (20.5, -5.7, 80.5), (-20.5, -5.7, 80.5), Q
    yield 'textures/common/entitygui', (-6, -29.0, 37.4), (6, -29.0, 37.4), (6, -24.8, 45.4), (-6, -24.8, 45.4), Q
    n = 8
    for i in range(n):
        x0, x1 = (41*k/n-20.5 for k in (i, i+1)); u0, u1 = i/n, (i+1)/n; g = lambda x: .997-.25*abs(x)/20.5
        yield 'textures/sfx/shatterglass01', (x0, bow(x0)+.8, 49.7), (x1, bow(x1)+.8, 49.7), (x1, bow(x1)+.8, 71.7), (x0, bow(x0)+.8, 71.7), ((g(x0), .975), (g(x1), .975), (g(x1), .731), (g(x0), .731))
        yield M+'_logo', (x0, bow(x0)-.25, 85.4), (x1, bow(x1)-.25, 85.4), (x1, bow(x1)-.25, 94.7), (x0, bow(x0)-.25, 94.7), ((u0, 0), (u1, 0), (u1, 1), (u0, 1))

def terminal():
    """45 x 40 x 92 information terminal: tilted screen, key shelf, round pods at the sides; the sign is the game's"""
    side = [(13, .6), (-14, .6), (-16.5, 13.5), (-15.4, 27), (-19.1, 32.8), (-20, 37), (-24.3, 40.2), (-25, 50.6), (-22.9, 53.1), (-18.7, 78.7), (-18.4, 91.1), (-12.6, 92.0), (-8.4, 91.2), (4.8, 88), (15, 74.5), (13.1, 60.6), (10.5, 55.5), (13.5, 52.5), (13, 38), (10.5, 17), (13, 12.5)]
    P = []; b = plate('core', side, -15.2, 15.2, 'frame'); T = frame_at((0, -22.9, 53.6), X, (0, 3.9, 23.6))
    c = loft('c', [[(x, y, z) for x, y in rr(-13.7, -.2, 13.7, 24.2, .4)] for z in (-.25, 6)], 'dark'); c.data.transform(T); cut(b, c, hole(rr(-14.4, 79.5, 14.4, 90.5, .8), -30, -18.1), hole(rr(-9.4, 14.6, 9.4, 25.4, 1), -30, -14.6), hole(rr(-9, 2.4, 9, 11.4, 1), -30, -13.4)); P.append(bevel(b, .35, 2, 20))
    f = loft('bezel', [[(x, y, z) for x, y in rr(-15.0+i, -1.2+i, 15.0-i, 25.0-i, 1.2)] for z, i in ((-.3, 0), (.5, 0), (.9, .5))], 'dark'); cut(f, loft('c', [[(x, y, z) for x, y in rr(-13.45, -.02, 13.45, 23.95, .3)] for z in (-2, 3)], 'dark')); P += moved([bevel(f, .15, 2, 24)], T)
    P.append(front_slab('sign', rr(-15.0, 78.9, 15.0, 91.0, 1.0), -19.0, -18.2, 'steel', .2, 2)); cut(P[-1], hole(rr(-14.2, 79.7, 14.2, 90.2, .6), -22, -17)); P.append(front_slab('signback', rr(-14.4, 79.4, 14.4, 90.6, .4), -18.45, -18.0, 'dark', .05, 1))
    # key shelf: housing, keys, card reader, speaker, palm guard
    sh = plate('shelf', [(-19, 38.6), (-24.5, 40.0), (-25.9, 42.0), (-26.0, 49.2), (-24.4, 51.6), (-21, 52.6), (-18, 52.6)], -16.6, 16.6, 'paint'); bevel(sh, .45, 3, 24); cut(sh, hole(rr(-6.4, 42.0, 6.4, 48.4, .5), -30, -25.4), hole(rr(8.2, 45.4, 14.6, 46.4, .2), -30, -24), hole(rr(-14.8, 42.2, -8.2, 48.6, .8), -30, -25.4)); P.append(sh)
    K = frame_at((0, -25.45, 42.0), X, Z); P += moved([key(-4.9+i*1.63, 1.0+k*1.5, 1.4, 1.25, 0, .55, 'accent' if (i, k) == (6, 0) else 'lamp' if k == 3 else 'dark') for i in range(7) for k in range(4)], K); P += [cyl('dot', (-13.9+i*.96, -25.4, 43.1+k*.96), (0, -1, 0), .3, .18, 10, 'steel') for i in range(6) for k in range(6)]
    P += [front_slab('reader', rr(7.6, 44.7, 15.2, 45.3, .2), -26.7, -25.7, 'steel', .12), front_slab('sticker', rr(8.4, 42.2, 11.2, 44.0, .2), -26.1, -25.8, 'accent', .04, 1), front_slab('lamp', rr(12.4, 42.4, 14.6, 43.6, .3), -26.25, -25.8, 'lamp', .08, 1), front_slab('lamp', rr(8.4, 47.6, 14.4, 48.0, .15), -26.2, -25.8, 'lamp', .05, 1)]
    P += vents(-9.0, 9.0, 15.6, 6, 1.6, -14.4, 1.2, 1.2); d = front_slab('door', rr(-8.6, 2.8, 8.6, 11.0, .8), -14.6, -13.2, 'dark', .15, 2); P.append(d); P.append(front_slab('grip', rr(-3, 6.2, 3, 7.4, .4), -15.3, -14.5, 'steel', .15, 2)); P += [bolt((x, -14.6, z), (0, -1, 0), .35, .2, kind='sock') for x in (-7.6, 7.6) for z in (3.8, 10)]
    for s in (-1, 1):
        cheek = [(10.5, 3), (-10.2, 3), (-13.4, 13.5), (-12.6, 28.5), (-16.4, 34.4), (-20.5, 40.6), (-21.6, 52.2), (-17, 78.6), (-15.6, 88.6), (-5.4, 87.2), (4.2, 84.6), (12.2, 74), (10.6, 61.4), (7.6, 56), (10.8, 52), (10.2, 38.6), (7.6, 17.4), (10.5, 12.6)]
        p = loft('cheek', [[(s*x, y, z) for y, z in (inset(cheek, i) if i else cheek)] for x, i in ((15, 0), (17.3, 0), (18.6, 1.2))], 'paint'); bevel(p, .3, 2, 22); cut(p, loft('c', [[(s*x, y, z) for y, z in rr(-8.6, 16, 3.4, 30, 1.4)] for x in (17.9, 24)], 'dark'), loft('c', [[(s*x, y, z) for y, z in rect(-11, 62, 6, 80, 5)] for x in (18.0, 24)], 'dark')); P.append(p)
        P += [bevel(loft('gill', [[(s*x, y, z) for y, z in rr(-7.8, 17.2+i*2.05, 2.6, 18.3+i*2.05, .4, 3)] for x in (17.7, 18.7)], 'dark'), .12, 1) for i in range(6)]
        # pod with rings, the cable that enters it, and the arm under it
        a = (s, 0, 0); c = lambda x, y=-13.1, z=51: (s*x, y, z); P += [bevel(cyl('pod', c(17), a, 6.4, 3.2, 48, 'frame', 5.9), .35, 3), bevel(cyl('ring', c(20.0), a, 5.2, 1.6, 48, 'steel', 4.8), .25, 2), bevel(cyl('cap', c(21.4), a, 3.9, 1.3, 48, 'paint', 3.3), .3, 3), bevel(cyl('eye', c(22.5), a, 1.6, .35, 32, 'lamp'), .1, 2)]; P += [bolt((s*21.5, -13.1+4.45*math.cos(t), 51+4.45*math.sin(t)), a, .34, .22, kind='sock') for t in [k*math.pi/4+.3 for k in range(8)]]
        P.append(hose('cable', [(s*18.2, -9.6, 46.6), (s*20.4, -5, 43.5), (s*20.0, 1.4, 39), (s*18.8, 3.4, 33), (s*17.4, 3.2, 28)], 1.05, 'rubber', 12, 5)); P += [bevel(cyl('clamp', (s*19.7, 1.9, 38.2), (0, -.35, 1), 1.45, 1.3, 20, 'steel'), .12, 2), bevel(cyl('gland', (s*17.2, 3.2, 27.2), Z, 1.6, 1.8, 20, 'steel'), .15, 2)]
        P += [bevel(loft('pad', [[(s*x, y, z) for y, z in inset(rect(-9.6, 63.6, 4.6, 78.6, 4.4), i)] for x, i in ((17.8, 0), (18.5, 0), (18.8, .4))], 'frame'), .1, 2, 24), bevel(cyl('port', (s*18.6, -2.4, 71), a, 2.6, .7, 32, 'steel', 2.2), .15, 2), bevel(cyl('port', (s*19.2, -2.4, 71), a, 1.5, .3, 24, 'dark'), .06, 1)]; P += [bolt((s*18.7, y, z), a, .4, .25) for y, z in ((-8.4, 69), (3.4, 73), (-5, 65), (0, 77))]
    P += [bevel(loft('rib', [[(x, y, z) for x, z in rr(-11, 62+i*2.6, 11, 63.4+i*2.6, .5, 3)] for y in (12.4, 15.2)], 'dark'), .15, 1) for i in range(5)]; P.append(bevel(loft('hatch', [[(x, y, z) for x, z in rect(-9, 39.6, 9, 51, 1)] for y in (12.6, 14.0)], 'paint'), .2, 2)); P += [bolt((x, 13.9, z), (0, 1, 0), .4, .25) for x in (-8, 8) for z in (40.8, 49.8)]
    P.append(bevel(loft('base', [[(x, y, z) for x, y in rect(-17.8, -13.4, 17.8, 12.6, 3)] for z in (0, 3.2)], 'rubber'), .3, 2))
    return join('terminal', P)

def terminal_panels():
    yield 'models/mapobjects/kiosk/infokiosk2fx', (-14.2, -18.55, 79.7), (14.2, -18.55, 79.7), (14.2, -18.5, 90.2), (-14.2, -18.5, 90.2), ((.03, .05), (.97, .05), (.97, .50), (.03, .50))
    yield 'textures/common/entitygui', (-13.4, -22.9, 53.6), (13.4, -22.9, 53.6), (13.4, -19.0, 77.2), (-13.4, -19.0, 77.2), ((0, 0), (1, 0), (1, 1), (0, 1))

def tri(r, d=0, n=8):
    """the booth's outline: right angle with round corners, right angle at +x +y; d moves it inwards"""
    out = []; c = [(17.9, 18.2, -22.5, 112.5), (-18.5, 18.2, 67.5, 247.5-22.5), (17.9, -18, 202.5+22.5, 382.5-22.5)]; c = [(17.9, 18.2, 0, 90), (-18.5, 18.2, 90, 225), (17.9, -18, 225, 360)]
    for x, y, a0, a1 in c: out += [(x+(r-d)*math.cos(math.radians(a0+(a1-a0)*i/n)), y+(r-d)*math.sin(math.radians(a0+(a1-a0)*i/n))) for i in range(n+1)]
    return out

def booth():
    """44 x 44 x 102 information booth with a screen on the two outer sides, speakers below and a service hatch on the slanted side"""
    P = []; at = lambda q, z: [(x, y, z) for x, y in q]; b = loft('low', [at(tri(3.9), z) for z in (1.4, 40)], 'paint'); u = loft('mid', [at(tri(3.75), z) for z in (40.6, 91.4)], 'dark'); h = loft('head', [at(tri(3.9), 92), at(tri(3.9), 101.2), at(tri(3.9, .9), 102)], 'paint')
    # frames: F puts x along a side, y up and z outwards for each outer side
    SX = frame_at((21.8, 0, 0), (0, 1, 0), Z); SY = frame_at((0, 22.1, 0), (-1, 0, 0), Z); s = math.sqrt(.5); SD = frame_at((-.3-3.85*s, .1-3.85*s, 0), (s, -s, 0), Z)
    def place(o, M): o.data.transform(M); return o
    box = lambda q, z0, z1: loft('c', [[(x, y, z) for x, y in q] for z in (z0, z1)], 'dark')
    for M in (SX, SY):
        cut(b, place(box(rr(-15.4, 4.6, 15.4, 33, 2.4), -.9, 9), M)); o = .25 if M is SX else .75; cut(u, place(box(rr(-16.8+o-.25, 47.8, 17.2-o+.0, 88.2, .5), -.35, 9), M)); cut(h, place(box(rr(-18.2, 93.4, 18.2, 100.6, .8), -.35, 9), M))
    P += [bevel(b, .35, 3, 34), bevel(u, .2, 2, 34), bevel(h, .3, 3, 34)]; P += [bevel(loft('gap', [at(tri(3.9, .6), z) for z in (39.6, 41.0)], 'steel'), .05, 1), bevel(loft('gap', [at(tri(3.9, .6), z) for z in (91, 92.4)], 'steel'), .05, 1), bevel(loft('ledge', [at(tri(3.9, -.45), z) for z in (40.0, 40.9)], 'steel'), .2, 2, 34), bevel(loft('plinth', [at(tri(3.9, .9), z) for z in (0, 1.6)], 'rubber'), .1, 1, 34)]
    for M, x0, x1 in ((SX, -16.1, 16.6), (SY, -15.6, 17.1)):
        Q = []; f = loft('bezel', [[(x, y, z) for x, y in rr(x0-1.5+i, 46.7+i, x1+1.5-i, 89.3-i, .9)] for z, i in ((-.5, 0), (.45, 0), (.85, .5))], 'frame'); cut(f, box(rr(x0-.05, 48.15, x1+.05, 87.85, .2), -3, 3)); Q.append(bevel(f, .14, 2, 24))
        Q += [slab('bar', rr(x-.45, 50, x+.45, 86, .4), .0, .75, 'lamp', .12, 2) for x in (x0-2.4, x1+2.4) if abs(x) < 19]; Q.append(bevel(box(rr(-14.6, 5.4, 14.6, 32.2, 1.8), -1.1, -.35), .12, 2)); Q[-1].data.materials[0]
        Q += [bevel(cyl('spk', (0, 21.4, -.6), Z, 7.6, .9, 56, 'frame', 7.2), .2, 3), bevel(cyl('cone', (0, 21.4, .1), Z, 6.2, .3, 56, 'dark'), .08, 1)]+[cyl('hole', (r*math.cos(a), 21.4+r*math.sin(a), .35), Z, .32, .12, 8, 'steel') for r, n in ((0, 1), (1.4, 6), (2.8, 12), (4.2, 18), (5.5, 24)) for a in [2*math.pi*i/n for i in range(n)]]; Q += [bolt((6.75*math.cos(a), 21.4+6.75*math.sin(a), .28), Z, .3, .15, kind='sock') for a in [math.pi/4*(2*i+1) for i in range(4)]]
        Q += [slab('slit', rr(-9, 8.2+i*1.5, 9, 8.9+i*1.5, .3), -.5, .0, 'rubber', .1, 1) for i in range(3)]; Q += [bolt((x, y, -.35), Z, .4, .22) for x in (-13.2, 13.2) for y in (6.9, 30.7)]
        f = loft('trim', [[(x, y, z) for x, y in rr(-18.6, 93.0, 18.6, 101.0, 1.0)] for z in (-.3, .3)], 'steel'); cut(f, box(rr(-18.0, 93.6, 18.0, 100.4, .6), -3, 3)); Q.append(bevel(f, .1, 2)); P += moved(Q, M)
    # slanted side: hatch with a lit handle, hinges, cable and vents
    Q = [bevel(loft('hatch', [[(x, y, z) for x, y in rect(-17+i, 46+i, 17-i, 88-i, 1.4)] for z, i in ((-.4, 0), (.5, 0), (.8, .35))], 'paint'), .15, 2, 24)]; g = loft('grip', [[(x, y, z) for x, y in rr(-3.6, 54, 3.6, 80, 1.2)] for z in (.5, 1.7)], 'dark'); cut(g, box(rr(-2.4, 60, 2.4, 78, .8), 1.1, 5)); Q.append(bevel(g, .25, 3)); Q += [bevel(loft('bar', [[(x, y, z) for x, y in ((-2.0, 61+i*3.3), (2.0, 63+i*3.3), (2.0, 64.6+i*3.3), (-2.0, 62.6+i*3.3))] for z in (1.05, 1.45)], 'lamp' if i % 2 else 'steel'), .08, 1) for i in range(4)]; Q += [slab('led', rr(-1.6, 56, .4, 57.6, .3), 1.6, 1.95, 'accent', .08, 1)]
    Q += [bevel(cyl('hinge', (-17.4, y, .7), (0, 1, 0), .8, 5, 20, 'steel'), .1, 2) for y in (52, 77)]; Q += [bolt((x, y, .8), Z, .45, .25) for x in (-14.6, 15) for y in (48.4, 85.6)]; Q += [slab('vent', rr(x-3.4, 14+i*3, x+3.4, 15.4+i*3, .5), -.1, .35, 'dark', .12, 1) for x in (-11, 11) for i in range(6)]; Q += [slab('hatch', rect(-6, 12, 6, 32, 1), -.2, .5, 'frame', .12, 2)]+[bolt((x, y, .5), Z, .35, .2) for x in (-4.8, 4.8) for y in (13.4, 30.6)]; P += moved(Q, SD)
    P.append(hose('cable', [(-15.5, 12, 96), (-15.5, 12, 104), (-9, 8, 107), (-2, 6, 105), (0, 5.4, 101.6)], .9, 'rubber', 12, 6)); P += [bevel(cyl('gland', (x, y, 101.6), Z, 1.6, 1.2, 24, 'steel'), .15, 2) for x, y in ((-15.5, 12), (0, 5.4))]
    return join('booth', P)

KIOSK = 'models/mapobjects/deltakiosk/deltakiosk'
def booth_panels():
    """the lit word INFORMATION from the game, and the two screens"""
    G = 'textures/common/entitygui'; Q = ((0, 0), (1, 0), (1, 1), (0, 1))
    yield KIOSK, (21.55, -17.9, 93.7), (21.55, 17.9, 93.7), (21.55, 17.9, 100.3), (21.55, -17.9, 100.3), ((.048, .776), (.311, .776), (.311, .839), (.048, .839))
    yield KIOSK, (17.8, 21.85, 93.7), (-18.2, 21.85, 93.7), (-18.2, 21.85, 100.3), (17.8, 21.85, 100.3), ((.348, .776), (.611, .776), (.611, .839), (.348, .839))
    yield G, (15.6, 22.6, 48.2), (-17.1, 22.6, 48.2), (-17.1, 22.6, 87.8), (15.6, 22.6, 87.8), Q
    yield G+'2', (21.9, -16.1, 48.2), (21.9, 16.6, 48.2), (21.9, 16.6, 87.8), (21.9, -16.1, 87.8), Q

def toolchest():
    """41 x 21 x 70 chest with eight drawers, steel rails and lock"""
    P = []; b = plate('body', [(10.6, 1.8), (-9.6, 1.8), (-9.6, 66.4), (-8.9, 68.2), (-7.4, 69.4), (10.6, 69.4)], -20.6, 20.6, 'paint'); bevel(b, .35, 3, 24); cut(b, hole(rect(-18.3, 8.6, 18.3, 64.6), -20, -8.9)); P.append(b); z = 9.0
    for k, h in enumerate((8.6, 9.6, 8.6, 6.6, 6.2, 6.0, 6.0, 3.4)):
        z1 = z+h-.35; d = plate('drawer', [(-8, z), (-9.9, z), (-9.9, z1-1.5), (-9.6, z1-1.2), (-9.6, z1), (-8, z1)], -18.0, 18.0, 'paint'); P.append(bevel(d, .12, 2, 24)); P.append(bevel(plate('rail', [(-9.4, z1-1.45), (-10.5, z1-1.35), (-10.75, z1-.9), (-10.55, z1-.15), (-10.2, z1-.1), (-10.3, z1-.8), (-9.4, z1-.75)], -18.0, 18.0, 'steel'), .07, 2, 24))
        if h > 5: P += [front_slab('label', rr(-15.6, z+1.2, -9.8, z+3.0, .15), -10.1, -9.85, 'steel', .06, 1), front_slab('card', rr(-15.2, z+1.5, -10.2, z+2.7, .08), -10.14, -10.0, 'lamp', .02, 1)]; P += [bevel(cyl('rivet', (x, -9.88, z+1.4), (0, -1, 0), .22, .12, 12, 'steel'), .04, 1) for x in (-17, 17)]
        z += h
    P.append(front_slab('kick', rect(-20.2, 1.9, 20.2, 8.2, .5), -10.2, -9.3, 'frame', .15, 2)); P += [bolt((x, -10.2, z), (0, -1, 0), .4, .25) for x in (-18.8, -9, 9, 18.8) for z in (3.2, 6.9)]; P += [front_slab('pull', rr(-5, 4.4, 5, 5.9, .5), -11.0, -10.1, 'steel', .2, 2), bevel(cyl('lock', (15.6, -9.5, 66.4), (0, -1, 0), .85, .5, 28, 'steel'), .1, 2), front_slab('slit', rr(15.45, 65.9, 15.75, 66.9, .06, 2), -10.1, -9.95, 'dark', .02, 1), front_slab('badge', rr(-5, 65.4, 5, 67.6, .4), -9.95, -9.5, 'steel', .1, 2)]
    for s in (-1, 1):
        P.append(hose('handle', [(s*20.4, -5, 44), (s*22.0, -5, 44), (s*22.5, -4, 44), (s*22.5, 4.6, 44), (s*22.0, 5.6, 44), (s*20.4, 5.6, 44)], .5, 'steel', 12, 4)); P += [bevel(loft('mount', [[(s*x, y+a, z) for a, z in rr(-1.2, 42.6, 1.2, 45.4, .5, 3)] for x in (20.5, 21.1)], 'steel'), .12, 2) for y in (-5, 5.6)]; P.append(bevel(loft('press', [[(s*(20.5+o), y, z) for y, z in rect(-7.6+i, 12+i, 8.6-i, 39-i, 1)] for o, i in ((-.2, 0), (.3, .3))], 'paint'), .08, 2, 24))
        for y in (-7, 7.8): P += [bevel(cyl('wheel', (s*17.6-.8, y, 1.15), X, 1.45, 1.6, 28, 'rubber'), .2, 2), bevel(loft('fork', [[(s*17.6+a, y+b, z) for a, b in ((-1.3, -1.2), (1.3, -1.2), (1.3, 1.2), (-1.3, 1.2))] for z in (1.6, 2.4)], 'steel'), .1, 1)]
    m = slab('mat', rr(-19.4, -6.6, 19.4, 9.6, .8), 69.3, 69.75, 'rubber', .1, 1); P.append(m); P += [slab('rib', rect(-18.8, -6+i*1.25, 18.8, -5.6+i*1.25), 69.7, 69.9, 'rubber', .05, 1) for i in range(12)]
    return join('toolchest', P)
