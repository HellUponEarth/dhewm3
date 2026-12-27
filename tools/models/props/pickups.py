# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Ammunition, armour shard and the fuel barrel: the things that lie around in nearly every level. Sizes and directions are the originals'."""
from kit import *
from office import rr, slab, frame_at, X, Y, Z
from small import turned
from washroom import disc, screws, tube
from furniture import bent
from vending import front_slab
from weapons import side
from supplies import clip, soft

def cutter(q, x0, x1): return loft('c', [[(x, y, z) for y, z in q] for x in (x0, x1)], 'dark')
def shell(r, h, n=28):
    """shotgun shell standing on its brass: red hull with a folded crimp"""
    P = [turned('brass', [(.01, 0), (r*1.08, 0), (r*1.1, .06), (r*1.1, .16), (r*.98, .22), (r*1.0, h*.3), (.01, h*.3)], 'lamp', n), turned('hull', [(.01, h*.28), (r*.96, h*.28), (r*.96, h*.94), (r*.86, h), (r*.74, h*.995), (r*.62, h*.975), (.01, h*.97)], 'accent', n)]
    return P
def rocket(r, z0, z1, n=32):
    """rocket standing on its tail"""
    h = z1-z0; s = lambda t: z0+h*t
    return [turned('case', [(.01, s(0)), (r*.8, s(0)), (r*.86, s(.02)), (r, s(.05)), (r, s(.48)), (r*.94, s(.49)), (.01, s(.49))], 'lamp', n), turned('ring', [(.01, s(.485)), (r*.9, s(.485)), (r*.9, s(.515)), (.01, s(.515))], 'dark', n),
        turned('head', [(.01, s(.51)), (r*.95, s(.51)), (r, s(.525)), (r, s(.74)), (r*.97, s(.75)), (r*.97, s(.765)), (r, s(.775)), (r*.97, s(.84)), (r*.84, s(.905)), (r*.62, s(.95)), (.01, s(.95))], 'steel', n), turned('fuse', [(.01, s(.94)), (r*.6, s(.945)), (r*.44, s(.98)), (r*.2, s(1)), (.01, s(1))], 'accent', n)]

def barrel():
    """35 x 35 x 48 steel drum with rolling hoops, two bungs in the lid and warning plates on both sides"""
    n = 112; R = 17.1; w = []
    for z in (12.4, 24, 35.6): w += [(R, z-1.5), (R+.16, z-1.1), (R+.46, z-.5), (R+.5, z), (R+.46, z+.5), (R+.16, z+1.1), (R, z+1.5)]
    P = [turned('wall', [(.01, .9), (R-.5, .9), (R-.1, 1.2), (R, 1.8)]+w+[(R, 46.2), (R-.1, 46.8), (R-.5, 47.1), (.01, 47.1)], 'paint', n)]
    for z, s in ((.0, 1), (48, -1)): P.append(turned('chime', sorted([(R-1.0, z+s*1.1), (R-1.0, z+s*.3), (R-.75, z), (R+.05, z), (R+.42, z+s*.3), (R+.42, z+s*1.0), (R+.1, z+s*1.5), (R-.3, z+s*1.6)], key=lambda p: 0) if s > 0 else [(R-.3, 46.4), (R+.1, 46.5), (R+.42, 47), (R+.42, 47.7), (R+.05, 48), (R-.75, 48), (R-1.0, 47.7), (R-1.0, 46.9)], 'frame', n, ))
    P.append(turned('lid', [(.01, 46.4), (R-.9, 46.4), (R-.9, 47.15), (R-1.6, 47.15), (R-1.9, 47.3), (R-2.3, 47.3), (R-2.6, 47.15), (6.4, 47.15), (6.2, 47.28), (5.8, 47.28), (5.6, 47.15), (.01, 47.15)], 'frame', n))
    for x, y, r in ((9.6, 4.2, 2.1), (-10.2, -3.6, 1.35)):
        b = disc((x, y, 47.1), Z, r, .55, 'steel', .1, 40); cut(b, *[loft('c', [[(x+a*math.cos(t)*1-b_*math.sin(t), y+a*math.sin(t)+b_*math.cos(t), z) for a, b_ in rect(-r*.72, -r*.16, r*.72, r*.16)] for z in (47.4, 49)], 'dark') for t in (.4, .4+math.pi/2)])
        P += [disc((x, y, 47.05), Z, r*1.3, .22, 'dark', .06, 40), b]
    def plate_on(q, s, r, mat):
        """a thin plate that follows the wall: outline q (across, z) pushed through a slightly larger cylinder"""
        c = cyl('p', (0, 0, 0), Z, r, 48, n*2, mat); d = loft('o', [[(s*x, s*a, z) for a, z in q] for x in (8, 22)], mat); cut(c, d, op='INTERSECT'); return bevel(c, .05, 1, 50)
    dia = lambda k, z=29.8: soft([(0, z-k), (k, z), (0, z+k), (-k, z)], k*.22, 5); P += [plate_on(dia(9.4), 1, R+.62, 'rubber'), plate_on(dia(8.3), 1, R+.74, 'accent')]
    flame = [(0, 25.2), (2.0, 25.7), (3.0, 27.0), (2.9, 28.6), (2.0, 30.2), (1.9, 31.4), (1.0, 30.7), (.7, 32.2), (.9, 33.8), (-.6, 32.6), (-1.4, 30.9), (-1.5, 29.8), (-2.2, 30.7), (-2.9, 29.0), (-3.0, 27.1), (-1.9, 25.7)]
    P += [plate_on(soft([(a, z+1.3) for a, z in flame], .5, 3), 1, R+.86, 'rubber'), plate_on(rr(-5.0, 23.7, 5.0, 24.7, .3, 3), 1, R+.86, 'rubber')]
    P += [plate_on(rr(-6.6, 5.0, 6.6, 9.4, .5, 4), 1, R+.64, 'lamp'), plate_on(rr(-6.8, 25.8, 6.8, 34.2, .5, 4), -1, R+.64, 'lamp'), plate_on(rr(-6.2, 30.4, 6.2, 33.7, .8, 4), -1, R+.72, 'accent')]   # skin.py prints the words on them
    return join('exp_barrel', P)

def shard():
    """2.6 x 7.2 x 12.8 armour plate that carries a power cell and stands on a glowing strip"""
    q = [(-3.35, .75), (2.55, .75), (2.8, 6.0), (2.8, 11.9), (2.3, 12.3), (.9, 12.3), (-2.6, 7.2), (-3.6, 6.9)]; P = [bevel(plate('base', [(-3.3, 0), (2.5, 0), (2.55, .95), (-3.35, .95)], -.72, .72, 'dark'), .1, 2), bevel(plate('strip', [(-3.45, .22), (2.65, .22), (2.65, .72), (-3.45, .72)], -.84, .84, 'lamp'), .08, 2)]
    core = side(q, .62, 'dark', .1, 2); P.append(core)
    for s in (-1, 1):
        f = lambda r, a, b, m, e=.1: bevel(loft('f', [[(s*x, y, z) for y, z in r] for x in (a, b)], m), e, 3, 25)
        low = f([(-3.42, 1.0), (2.62, 1.0), (2.76, 4.55), (-3.52, 4.0)], .5, .9, 'paint', .14); cut(low, *[cyl('c', (s*.75, .55+(i % 2)*.3+(i//2)*.55, 2.0+(i % 2)*.45), (s, 0, 0), .15, 1, 16, 'dark') for i in range(6)]); P.append(low)
        up = f([(-3.55, 4.25), (2.76, 4.8), (2.8, 11.8), (2.3, 12.2), (1.2, 12.2), (-2.5, 7.0), (-3.6, 6.7)], .5, .95, 'frame', .16); pad = [(-1.5, 5.7), (1.2, 5.5), (2.1, 6.5), (2.1, 9.5), (1.1, 9.8), (-1.2, 7.4)]; cut(up, bevel(loft('c', [[(s*x, y, z) for y, z in soft(pad, .5)] for x in (.72, 2)], 'dark'), .03, 1)); P.append(up)
        P += [f(soft([(y*.86+.05, 7.5+(z-7.5)*.86) for y, z in pad], .4), .6, .92, 'steel', .1), f(soft([(y*.5+.1, 7.4+(z-7.4)*.5) for y, z in pad], .3), .8, 1.0, 'dark', .06)]
        P += [bolt((s*.88, y, z), (s, 0, 0), .16, .1, 'steel', 'socket') for y, z in ((-3.0, 1.5), (2.2, 1.5), (2.3, 4.2), (-3.1, 3.7), (-3.1, 4.8), (2.4, 5.3), (2.4, 11.6))]+[disc((s*.85, -2.1, 2.2), (s, 0, 0), .62, .14, 'steel', .05, 28), disc((s*.92, -2.1, 2.2), (s, 0, 0), .36, .12, 'dark', .04, 24)]
    a, b = Vector((0, -3.3, 7.6)), Vector((0, .55, 11.95)); d = (b-a).normalized(); L = (b-a).length; at = lambda t: tuple(a+d*t*L)
    P += [bevel(cyl('cell', at(0), d, 1.08, L, 40, 'steel'), .22, 3), bevel(cyl('c1', at(.1), d, 1.24, L*.2, 40, 'frame'), .1, 2), bevel(cyl('c2', at(.7), d, 1.24, L*.2, 40, 'frame'), .1, 2), bevel(cyl('c3', at(.42), d, 1.16, L*.14, 40, 'lamp'), .06, 2), bevel(cyl('end', at(-.03), d, .7, L*1.06, 32, 'dark'), .1, 2)]
    P += [bevel(cyl('groove', at(t), d, 1.15, .1, 40, 'dark'), .03, 1) for t in (.34, .37, .6, .63)]
    return join('armor_shard', P)

def clips():
    """10 x 22 x 4.2: two machine gun magazines taped together"""
    P = [moved([clip()], Matrix.Translation((s*2.42, 0, 0)))[0] for s in (-1, 1)]
    for y0, y1, w in ((-7.4, -3.4, 0), (.2, 3.0, .03)):
        for k, (a, b) in enumerate(((0, .62), (.44, 1))): d = .06+.05*k+w; P.append(bevel(loft('tape', [[(x, y0+(y1-y0)*t+(x*.02 if k else -x*.015), z) for x, z in rr(-4.72-d, -.02-d*.2, 4.72+d, 4.28+d, .55, 5)] for t in (a, b)], 'lamp'), .02, 1))
    return join('clip_large', P)

def shells_small():
    """7.4 x 14.5 x 10 carton of shotgun shells with its lid folded open"""
    P = []; b = slab('box', rr(-3.55, -6.7, 3.55, 7.55, .5), .05, 6.6, 'frame', .16, 3); cut(b, slab('c', rr(-3.2, -6.35, 3.2, 1.7, .3), 1.2, 8, 'dark', .02, 1)); P.append(b)
    for i in range(3):
        for j in range(4): P += moved(shell(.95, 5.6), Matrix.Translation(((i-1)*2.08, -5.25+j*2.05, 1.9)) @ Matrix.Rotation(i+j*2.2, 4, 'Z'))
    hood = bevel(plate('hood', [(1.3, 4.6), (7.66, 4.6), (7.66, 9.5), (7.2, 10.0), (3.6, 10.0), (2.0, 9.3), (1.3, 8.4)], -3.68, 3.68, 'paint'), .26, 3); cut(hood, *[cutter([(4.2+k*.8, 7.0), (4.55+k*.8, 7.0), (4.95+k*.8, 8.8), (4.6+k*.8, 8.8)], *sorted((s*3.55, s*5))) for k in range(3) for s in (-1, 1)]); P.append(hood)
    for s in (-1, 1):
        wall = bevel(loft('wall', [[(s*x, y, z) for y, z in ((-6.8, 3.6), (1.6, 3.6), (1.6, 8.3), (.4, 7.6), (-3.6, 5.9), (-6.8, 5.6))] for x in (3.4, 3.7)], 'paint'), .1, 2); P += [wall, bevel(loft('red', [[(s*x, y, z) for y, z in ((-6.5, 4.0), (7.5, 4.9), (7.5, 5.6), (-6.5, 4.7))] for x in (3.6, 3.76)], 'accent'), .04, 1)]
        P += [disc((s*3.5, .6, 3.0), (s, 0, 0), .72, .25, 'steel', .06, 28), disc((s*3.6, .6, 3.0), (s, 0, 0), .4, .25, 'dark', .05, 24)]+[bolt((s*3.55, y, .9), (s, 0, 0), .2, .12, 'steel', 'socket') for y in (-5.8, 6.7)]
    P += [bevel(loft('front', [[(x, y, z) for x, z in rr(-3.5, 3.5, 3.5, 5.6, .2)] for y in (-6.85, -6.5)], 'paint'), .08, 2), bevel(loft('latch', [[(x, y, z) for x, z in rr(-1.5, .7, 1.5, 3.0, .3)] for y in (7.4, 7.8)], 'dark'), .08, 2)]
    return join('shells_small', P)

def tray_case(P, w, d, h, split, belly, low='paint', top='frame', e=.4):
    """a case standing on z = 0: tapered lower part, seam, lid. w, d = half sizes at the seam, belly = (z, factor) of the bend"""
    q = lambda k, r=1.1: [(x*k, y*k) for x, y in rr(-w, -d, w, d, r, 5)]; o = bevel(loft('low', [q(.88), q(belly[1]), q(1), q(1)][:3] and [[(x, y, z) for x, y in q(k)] for z, k in ((.05, .87), (belly[0], belly[1]), (split-.12, 1))], low), .18, 3, 14); P += [o, loft('seam', [[(x, y, z) for x, y in q(.965)] for z in (split-.3, split+.3)], 'rubber')]
    l = bevel(loft('lid', [[(x, y, z) for x, y in q(k)] for z, k in ((split+.12, 1), (h, .975))], top), e, 4, 40); P.append(l); return o, l

def shells_large():
    """15.7 x 20 x 12.8 case of shells: olive tub, light lid with a window, latches on all sides"""
    P = []; o, l = tray_case(P, 7.85, 10, 12.7, 7.7, (4.5, .97)); w = rr(-4.4, -6.6, 4.4, .2, .5); cut(l, slab('c', w, 8.9, 14, 'dark', .02, 1), slab('c2', rr(-5.2, 2.4, 5.2, 7.6, .5), 12.45, 14, 'dark', .02, 1))
    P.append(slab('bed', rr(-4.6, -6.8, 4.6, .4, .5), 8.7, 9.4, 'rubber', .05, 1))
    for i in range(4):   # shells lie in the window
        for j in (-1, 1): P += moved(shell(.92, 3.1), Matrix.Translation((j*.1, -5.7+i*1.72, 10.6)) @ Matrix.Rotation(j*math.pi/2, 4, 'Y'))
    rim = slab('rim', rr(-4.8, -7.0, 4.8, .6, .7), 12.5, 12.85, 'dark', .1, 2); cut(rim, slab('c', w, 11, 14, 'dark', .02, 1)); P += [rim, slab('card', rr(-5.0, 2.6, 5.0, 7.4, .4), 12.4, 12.6, 'paint', .05)]+[slab('mark', rr(x-.2, 4.2, x+.2, 6.6, .15), 12.55, 12.68, 'accent', .03, 1) for x in (3.2, 4.0, 4.6)]
    for s in (-1, 1):
        for M in (frame_at((0, s*9.95, 7.9), (-s, 0, 0), Z), ):
            P += moved([slab('hasp', rr(-2.5, -1.9, 2.5, 3.6, .4), -.2, .35, 'dark', .1), slab('lever', rr(-1.8, -1.2, 1.8, 2.7, .4), .2, .75, 'steel', .16, 3), slab('lip', rr(-1.3, -1.7, 1.3, -1.0, .3), .3, 1.0, 'steel', .1), bevel(cyl('pin', (-2.2, 3.0, .35), X, .3, 4.4, 20, 'steel'), .05, 1)], M)
        P += moved([slab('plate', rr(-2.6, -1.0, 2.6, 1.0, .3), -.1, .3, 'dark', .08), slab('grip', rr(-1.9, -.45, 1.9, .45, .3), .2, .65, 'steel', .14, 3)]+screws([(x, 0, .25) for x in (-2.25, 2.25)], Z, .16), frame_at((s*7.8, 0, 7.8), (0, s, 0), Z))
        P += [bolt((s*7.72, y, z), (s, 0, 0), .26, .14, 'steel', 'socket') for y in (-8.4, 8.4) for z in (9.0, 11.6)]+[bolt((x, s*9.86, z), (0, s, 0), .26, .14, 'steel', 'socket') for x in (-6.4, 6.4) for z in (9.0, 11.6)]
        P += [bevel(loft('rib', [[(s*a, y0+t, z) for a, z in ((6.9, 1.1), (7.32, 1.1), (7.78, 4.6), (7.95, 6.4), (7.0, 6.4))] for t in (0, .7)], 'paint'), .08, 1, 20) for y0 in (-7.6, -5.0, 4.3, 6.9)]
    return join('shells_large', P)

def belt():
    """16 x 25 x 22 chaingun ammunition box, the belt hangs out at -y"""
    out = [(-6.0, 0), (6.0, 0), (7.6, 9.5), (7.6, 17.2), (5.9, 19.8), (-5.9, 19.8), (-7.6, 17.2), (-7.6, 9.5)]; g = lambda d: inset(out, d); P = []
    b = front_slab('body', out, -10.3, 10.3, 'paint', .34, 3, 20); cut(b, *[bevel(loft('c', [[(x, y, z) for x, z in rr(-2.7, 2.2, 2.7, 17.4, .5)] for y in sorted((s*10.0, s*12))], 'dark'), .02, 1) for s in (-1, 1)]); P.append(b)
    P += [front_slab('hoop', g(-.12), y-.55, y+.55, 'frame', .12, 2, 20) for y in (-9.4, 9.4)]
    for s in (-1, 1):
        P.append(bevel(loft('grille', [[(x, s*y, z) for x, z in rr(-2.65, 2.25, 2.65, 17.3, .5)] for y in (9.8, 10.08)], 'dark'), .04, 1)); P += [bevel(loft('fin', [[(x, s*y, z) for y, z in ((9.95, 3.0+k*.8), (10.38, 3.15+k*.8), (10.38, 3.35+k*.8), (9.95, 3.55+k*.8))] for x in (-2.4, 2.4)], 'dark'), .03, 1) for k in range(17)]
        P += [bolt((x, s*10.25, z), (0, s, 0), .32, .16, 'steel', 'socket') for x, z in ((-5.2, 1.6), (5.2, 1.6), (-6.3, 16.6), (6.3, 16.6))]
        lean = lambda z: 7.6-(9.5-z)*1.6/9.5 if z < 9.5 else 7.6
        for q, d0, d1, m, e in ((rr(-8.2, 5.0, 8.2, 16.9, .7), -.2, .28, 'frame', .12), (rr(-7.7, 5.5, 7.7, 10.4, .5), .15, .46, 'lamp', .14), (rr(-7.7, 11.0, 7.7, 16.4, .5), .15, .46, 'lamp', .14), (rr(-7.9, 1.4, -.5, 4.4, .3), -.2, .2, 'dark', .08), (rr(.5, 1.4, 7.9, 4.4, .3), -.2, .2, 'dark', .08)): P.append(bevel(loft('side', [[(s*(lean(z)+d), y, z) for y, z in q] for d in (d0, d1)], m), e, 2, 35))
        P += [bevel(loft('slat', [[(s*(lean(z)+d), y, z) for d, z in ((.1, z0), (.42, z0+.1), (.42, z0+.35), (.1, z0+.45))] for y in sorted((c-3.2, c+3.2))], 'frame'), .04, 1) for z0 in (1.75, 2.55, 3.35) for c in (-4.2, 4.2)]
        P += [bevel(loft('stencil', [[(s*(6.75+d*.83), y, 18.5+d*.55+h) for y, h in ()] or [(s*(7.35-t*1.45+d*.83), y, 17.55+t*1.95+d*.55) for y, t in ((-6, .1), (2, .1), (2, .8), (-6, .8))] for d in (-.05, .12)], 'dark'), .04, 1), bevel(loft('tag', [[(s*(7.35-t*1.45+d*.83), y, 17.55+t*1.95+d*.55) for y, t in ((4, .15), (6.6, .15), (6.6, .75), (4, .75))] for d in (-.05, .16)], 'accent'), .04, 1)]
    P += [bent('handle', [(0, -3.4, 19.6), (0, -2.7, 21.4), (0, 3.7, 21.4), (0, 4.4, 19.6)], .42, 1.0, 'steel', 20), tube('grip', [(0, -1.9, 21.4), (0, .5, 21.4), (0, 2.9, 21.4)], .62, 'rubber', .16, 24, .05, .5)]+[slab('foot', rr(-1.0, y-.7, 1.0, y+.7, .3), 19.6, 20.1, 'dark', .1) for y in (-3.4, 4.4)]
    P += [bevel(loft('mouth', [[(x, y, z) for y, z in ((-9.4, 20.0), (-11.6, 19.9), (-12.6, 19.2), (-12.6, 18.4), (-12.2, 18.4), (-11.4, 19.0), (-10.2, 19.1))] for x in (-2.9, 2.9)], 'frame'), .12, 2, 25)]
    # the belt: rounds along x, held by links
    path = [Vector((-.1+t*t*-.9, -11.2-1.5*math.sin(min(1, t*3)*1.2)+max(0, t-.75)*3.2, 18.6-t*13.6)) for t in [i/60 for i in range(61)]]; d = [0]
    for a, c in zip(path, path[1:]): d.append(d[-1]+(c-a).length)
    k = 0; at = .3
    while at < d[-1]:
        while d[k+1] < at: k += 1
        p = path[k].lerp(path[k+1], (at-d[k])/(d[k+1]-d[k])); t = (path[k+1]-path[k]).normalized(); M = Matrix.Translation(p) @ Matrix.Rotation(math.atan2(-t.y, -t.z), 4, 'X') @ Matrix.Rotation(t.x*.8, 4, 'Y'); r = Matrix.Rotation(math.pi/2, 4, 'Y')
        P += moved(moved([turned('round', [(.01, -2.1), (.27, -2.1), (.29, -2.04), (.29, -1.95), (.24, -1.9), (.29, -1.82), (.28, .5), (.2, .8), (.2, 1.0), (.01, 1.0)], 'lamp', 18), turned('bullet', [(.01, .9), (.18, .9), (.18, 1.3), (.12, 1.75), (.03, 2.05), (.01, 2.06)], 'steel', 18)], r)+[bevel(cyl('link', (x, 0, 0), X, .36, .55, 18, 'dark'), .04, 1) for x in (-1.35, -.1)], M); at += .74
    return join('belt', P)

def bullets_small():
    """7.4 x 6 x 14.5 pistol magazine standing on its foot plate"""
    P = []; sec = lambda z, a, b, w: [(x, y, z) for x, y in rr(a, -w, b, w, .55, 5)]; at = lambda z: (-2.9+(z-2.2)*.142, 2.1+(z-2.2)*.12)
    b = bevel(loft('body', [sec(z, *at(z), 1.95) for z in (2.0, 12.2)], 'frame'), .12, 2, 40); mid = lambda z, o: sum(at(z))/2+o
    cut(b, *[bevel(loft('c', [[(mid(z, o), y, z) for z, o in ((4.0, -.85), (4.0, .75), (10.9, .75), (10.9, -.85))] for y in sorted((s*1.72, s*3))], 'dark'), .02, 1) for s in (-1, 1)]); P.append(b)
    for s in (-1, 1): P += [bevel(cyl('round', (mid(4.55+k*.86, -.72), s*1.62, 4.45+k*.86), (1, 0, .14), .36, 1.35, 20, 'lamp'), .06, 2) for k in range(8)]+[bevel(loft('bar', [[(mid(z, o), s*y, z) for z, o in ((z0, -.9), (z0, .8), (z0+.3, .8), (z0+.3, -.9))] for y in (1.7, 2.02)], 'frame'), .05, 1) for z0 in (6.2, 8.4)]
    P += [bevel(loft('lips', [sec(12.0, *at(12.0), 1.85), sec(13.1, at(13.1)[0]+.1, at(13.1)[1]-.1, 1.7)], 'steel'), .1, 2, 40), bevel(cyl('top', (-1.05, 0, 13.55), (1, 0, .14), .82, 2.2, 28, 'lamp'), .08, 2), turned('x', [(.01, 0), (.01, .01), (.01, .02)], 'lamp', 4)][:2]
    P += [loft('tip', [[tuple(Vector((1.05+t*1.5, 0, 13.84+t*.21))+Vector((-.14*math.sin(a), math.cos(a), math.sin(a)))*r) for a in [i*2*math.pi/28 for i in range(28)]] for t, r in ((0, .78), (.35, .72), (.7, .5), (.95, .22), (1, .05))], 'steel')]
    P += [bevel(plate('spine', [(-1.0, 3.2), (1.0, 3.2), (1.0, 11.4), (-1.0, 11.4)], 0, .2, 'steel'), .06, 2)]; P[-1].data.transform(Matrix.Translation((2.0, 0, 0)) @ Matrix(((1, 0, .12, -.12*2.2), (0, 1, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1))))
    P += [slab('foot', rr(-2.9, -2.35, 2.75, 2.35, .6), .1, 1.9, 'rubber', .22, 3), slab('collar', rr(-3.05, -2.1, 2.35, 2.1, .6), 1.8, 2.4, 'dark', .1), bevel(loft('toe', [[(x, y, z) for x, z in ((-2.6, .7), (-3.7, .8), (-4.0, 1.3), (-3.9, 2.0), (-3.4, 2.3), (-2.6, 2.0))] for y in (-1.5, 1.5)], 'rubber'), .16, 3, 30)]
    P += [bevel(loft('mark', [[(x, s*y, z) for x, z in rr(-.9, .7, 1.5, 1.2, .15, 3)] for y in (2.2, 2.42)], 'steel'), .04, 1) for s in (-1, 1)]+[bevel(cyl('hole', (at(z)[1]-.12, 0, z), (1, 0, 0), .3, .4, 20, 'dark'), .04, 1) for z in (4.4, 10.2)]
    return join('bullet_small', P)

def bullets_large():
    """9 x 23 x 17.7 box of pistol rounds in pressed olive steel"""
    q = [(-11.4, 0), (9.8, 0), (10.7, 16.3), (10.3, 16.7), (1.2, 17.7), (-3.0, 17.6), (-12.0, 16.0), (-12.5, 15.4)]; b = side(q, 4.2, 'paint', .4, 4, 12); P = [b]
    lid = [(-12.5, 13.9), (10.55, 13.9), (10.75, 16.3), (10.3, 16.75), (1.2, 17.75), (-3.0, 17.65), (-12.05, 16.05), (-12.55, 15.4)]; P += [side(lid, 4.5, 'paint', .34, 3, 12), side([(-12.4, 13.6), (10.5, 13.6), (10.5, 13.95), (-12.4, 13.95)], 4.3, 'rubber', .05, 1)]
    for s in (-1, 1):
        f = lambda r, a, c, m, e=.08: bevel(loft('f', [[(s*x, y, z) for y, z in r] for x in (a, c)], m), e, 2, 25)
        P += [f(rr(-10.2, 1.8, -1.0, 12.6, .7), 4.0, 4.4, 'frame', .12), f(rr(-9.7, 2.3, -1.5, 12.1, .5), 4.2, 4.52, 'steel', .08)]+[f([(1.0+k*1.45, 3.2+k*.5), (1.7+k*1.45, 3.2+k*.5), (3.7+k*1.45, 6.6+k*.5), (3.0+k*1.45, 6.6+k*.5)], 4.0, 4.42, 'paint', .14) for k in range(4)]+[f(rr(.6, 10.6, 8.6, 12.4, .3), 4.0, 4.34, 'dark')]
        P += [bolt((s*4.2, y, z), (s, 0, 0), .24, .14, 'steel', 'socket') for y, z in ((-10.7, 1.0), (9.0, 1.0), (9.6, 12.9))]+[f([(-4.6, 14.4), (-2.2, 14.4), (-2.2, 16.6), (-4.6, 16.6)], 4.3, 4.72, 'dark', .1)]
    P += [bevel(loft('rib', [[(x, y0+d, z) for d, z in ((.2, z0), (-.28, z0+.2), (-.28, z0+.65), (.2, z0+.9))] for x in (-2.7, 2.7)], 'paint'), .1, 2) for z0, y0 in [(3.0+k*1.75, -11.6-.07*(3.4+k*1.75)) for k in range(5)]]
    P += moved([slab('hasp', rr(-2.0, -1.7, 2.0, 2.0, .3), -.1, .4, 'dark', .1), slab('lever', rr(-1.4, -1.2, 1.4, 1.3, .3), .3, .75, 'steel', .15, 3)], frame_at((0, -12.5, 13.4), X, Z))+[bevel(cyl('stud', (x, 10.0+.055*z, z), Y, .3, .35, 20, 'steel'), .08, 2) for x in (-2.4, -.8, .8, 2.4) for z in (8, 9.7, 11.4, 13)]+[bevel(loft('card', [[(x, 9.95+.055*z+d, z) for x, z in rr(-2.6, 1.6, 2.6, 6.6, .3)] for d in (-.1, .2)], 'lamp'), .05, 1)]
    P += [bevel(loft('hinge', [[(x, y, z) for y, z in ((10.4, 13.2), (11.0, 13.4), (11.0, 14.6), (10.6, 14.9))] for x in (-2.2, 2.2)], 'dark'), .1, 2)]
    top = lambda y: 17.75-(y-1.2)*1.0/9.1; P += [bevel(loft('window', [[(x, y, top(y)+d) for x, y in rr(-2.8, 2.6, 2.8, 9.2, .5)] for d in (-.2, .16)], 'dark'), .06, 2), bevel(loft('glass', [[(x, y, top(y)+d) for x, y in rr(-2.3, 3.1, 2.3, 8.7, .4)] for d in (0, .22)], 'steel'), .05, 1)]
    P += [bevel(loft('bar', [[(x, y0+t, 16.05+(y0+t+12.05)*.172+d) for t, d in ((0, -.1), (.1, .22), (.5, .22), (.6, -.1))] for x in (-2.4, 2.4)], 'paint'), .06, 1) for y0 in (-10.6, -9.2, -7.8, -6.4)]
    return join('bullet_large', P)

def rockets_large():
    """22.6 x 11.6 x 16.4 carrier with eight rockets, high ends at -x and +x"""
    P = []; low = [(-10.2, .1), (-8.0, -.1), (8.0, -.1), (10.2, .1), (10.6, 6.0), (11.3, 10.0), (11.3, 14.2), (10.7, 15.4), (9.6, 15.5), (4.6, 8.2), (-4.6, 8.2), (-9.6, 15.5), (-10.7, 15.4), (-11.3, 14.2), (-11.3, 10.0), (-10.6, 6.0)]
    b = front_slab('tray', low, -5.4, 5.4, 'paint', .3, 3, 14); cut(b, loft('c', [[(x, y, z) for x, z in ((-9.3, 1.6), (9.3, 1.6), (9.7, 9), (9.7, 20), (-9.7, 20), (-9.7, 9))] for y in (-4.9, 4.9)], 'dark')); P.append(b)
    for i in range(4):
        for j in (-1, 1): P += moved(rocket(2.05, 1.7, 16.4), Matrix.Translation(((i-1.5)*4.5, j*2.4, 0)))
    P.append(slab('divider', rr(-9.2, -4.8, 9.2, 4.8, .3), 7.0, 7.5, 'dark', .06)); cut(P[-1], *[cyl('c', ((i-1.5)*4.5, j*2.4, 5), Z, 2.15, 5, 32, 'dark') for i in range(4) for j in (-1, 1)])
    for s in (-1, 1):
        f = lambda r, a, c, m, e=.1: bevel(loft('f', [[(x, s*y, z) for x, z in r] for y in (a, c)], m), e, 2, 25)
        P += [f([(-9.0, .8), (9.0, .8), (9.4, 5.2), (6.0, 6.0), (4.4, 7.2), (-4.4, 7.2), (-6.0, 6.0), (-9.4, 5.2)], 5.2, 5.7, 'dark', .16), f(rr(-3.4, 1.7, 3.4, 5.2, .4), 5.5, 5.85, 'frame', .12), f(rr(-2.6, 2.3, 2.6, 4.6, .3), 5.7, 5.95, 'rubber', .06)]+[f([(k*7.0, 1.6), (k*7.6, 1.6), (k*8.2, 4.4), (k*7.6, 4.4)], 5.6, 5.9, 'steel', .06) for k in (-1, 1)]+[bolt((k*x, s*5.35, z), (0, s, 0), .3, .16, 'steel', 'socket') for k in (-1, 1) for x, z in ((10.4, 9.0), (10.0, 13.6), (7.4, 9.3))]
        P += moved([slab('pad', rr(-3.6, -2.0, 3.6, 2.0, .5), -.1, .35, 'dark', .1), slab('grip', rr(-2.6, -.8, 2.6, .8, .5), .2, 1.0, 'rubber', .3, 4)], frame_at((s*11.2, 0, 11.9), (0, s, 0), Z))+[bevel(loft('rib', [[(s*x, y, z0+h) for x, h in ((10.2+z0*.08, 0), (10.6+z0*.08, .15), (10.6+z0*.08, .5), (10.2+z0*.08, .65))] for y in (-3.8, 3.8)], 'paint'), .06, 1) for z0 in (1.4, 2.6, 3.8, 5.0)]
    return join('rocket_large', P)

def rockets_small():
    """6.2 x 20.6 x 16.4 clip with four rockets in a row, its high end at +y"""
    P = []; q = [(-9.8, .05), (9.0, .05), (9.6, 3), (10.2, 9.0), (9.7, 14.8), (9.0, 15.5), (7.6, 15.4), (5.6, 13.0), (1.4, 7.2), (-9.8, 6.0)]; b = side(q, 2.95, 'paint', .28, 3, 14); cut(b, loft('c', [[(x, y, z) for y, z in ((-9.0, 1.3), (7.7, 1.3), (7.7, 20), (-9.0, 20))] for x in (-2.35, 2.35)], 'dark')); P.append(b)
    for i in range(4): P += moved(rocket(2.05, 1.4, 16.4), Matrix.Translation((0, -7.0+i*4.25, 0)))
    P += [bevel(loft('strap', [[(x, y, z) for y, z in rr(-10.35, 1.0, -9.6, 5.4, .3)] for x in (-2.2, 2.2)], 'dark'), .1, 2)]
    for s in (-1, 1):
        f = lambda r, a, c, m, e=.1: bevel(loft('f', [[(s*x, y, z) for y, z in r] for x in (a, c)], m), e, 2, 25)
        P += [f([(-6.8, 1.2), (7.0, 1.2), (8.0, 5.4), (5.8, 7.0), (4.0, 5.6), (-2.0, 4.8), (-3.6, 5.5), (-5.4, 4.6)], 2.8, 3.16, 'dark', .12), f([(-4.6, 1.9), (5.6, 1.9), (6.2, 3.6), (-3.6, 3.6)], 3.0, 3.3, 'frame', .1), f([(6.4, 9.0), (9.2, 9.0), (9.0, 13.6), (8.0, 13.8), (6.4, 11.8)], 2.8, 3.1, 'frame', .1)]+[f([(-7.6+k*.55, 4.2), (-7.35+k*.55, 4.2), (-7.0+k*.55, 5.3), (-7.25+k*.55, 5.3)], 2.85, 3.08, 'dark', .04) for k in range(3)]+[bolt((s*2.95, y, z), (s, 0, 0), .26, .14, 'steel', 'socket') for y, z in ((-9.0, 1.0), (-9.0, 5.2), (8.6, 7.4))]
    P += moved([slab('back', rr(-1.8, -4.4, 1.8, 4.4, .9), -.15, .35, 'dark', .1), slab('grip', rr(-1.2, -3.6, 1.2, 3.6, .8), .2, .7, 'rubber', .2, 3)], frame_at((0, 9.85, 5.6), (-1, 0, 0), (0, .1, 1)))
    return join('rocket_small', P)

def canister(short=False):
    """plasma cell along +x: glowing glass at the end, 17 long, radius 4.6"""
    r = Matrix.Rotation(math.pi/2, 4, 'Y'); n = 64; a = -1.2 if short else -8.6
    body = [turned('glass', [(.01, 5.4), (4.2, 5.4), (4.2, 7.0), (3.95, 7.9), (3.5, 8.35), (2.6, 8.5), (.01, 8.5)], 'lamp', n), turned('collar', [(.01, 4.6), (4.3, 4.6), (4.55, 4.8), (4.55, 5.5), (4.35, 5.8), (.01, 5.8)], 'steel', n), turned('seal', [(.01, 4.2), (4.2, 4.2), (4.2, 4.8), (.01, 4.8)], 'rubber', n), turned('drum', [(.01, -.2), (4.3, -.2), (4.55, .1), (4.55, 4.1), (4.3, 4.35), (.01, 4.35)], 'frame', n)]
    if not short: body += [turned('neck', [(.01, -5.4), (3.5, -5.4), (3.8, -5.1), (3.8, .1), (.01, .1)], 'dark', n)]+[turned('fin', [(.01, z), (4.0, z), (4.12, z+.12), (4.12, z+.32), (4.0, z+.44), (.01, z+.44)], 'steel', n) for z in (-4.6, -3.4, -2.2, -1.0)]+[turned('tail', [(.01, -8.6), (2.2, -8.6), (2.9, -8.2), (3.3, -7.2), (3.5, -5.2), (.01, -5.2)], 'frame', n), turned('plug', [(.01, -8.8), (1.1, -8.8), (1.3, -8.6), (1.3, -8), (.01, -8)], 'steel', 32)]
    P = moved(body, r)
    for k in range(4):
        M = Matrix.Rotation(k*math.pi/2, 4, 'X'); A = [bevel(loft('label', [[(x, y, z) for x, y in rr(.7, -1.5, 3.6, 1.5, .3)] for z in (4.0, 4.5+.12)], 'accent'), .06, 2), bevel(loft('chip', [[(x, y, z) for x, y in rr(1.0, -.5, 1.9, .5, .15)] for z in (4.3, 4.74)], 'dark'), .04, 1)]+[bolt((3.9, s*2.3, 3.85), (0, s*.5, .86), .2, .12, 'steel', 'socket') for s in (-1, 1)]
        if not short: A += [bevel(loft('rail', [[(x, y, z) for x, z in ((-6.6, 3.0), (-5.4, 4.2), (-.4, 4.35), (-.1, 3.6), (-6.4, 2.6))] for y in (-.7, .7)], 'frame'), .12, 2, 25)]
        P += moved(A, M @ Matrix.Rotation(math.pi/4, 4, 'X'))
    return P

def cell():
    """17 x 9 x 9.9 plasma cell lying on its side, nose up a little"""
    return join('cells_small', moved(canister(), Matrix.Translation((-.2, 0, 4.98)) @ Matrix.Rotation(-.055, 4, 'Y')))

def cells():
    """35 x 13 x 37 open case with two plasma cells"""
    P = []; q = [(-13.4, .8), (-12.8, 0), (11.6, 0), (13.0, 1.4), (13.0, 9.6), (3.2, 9.8), (-.6, 12.8), (-13.0, 13.0), (-13.6, 12.2)]; b = front_slab('tub', q, -6.3, 6.3, 'paint', .4, 4, 20)
    cut(b, loft('c', [[(x, y, z) for x, z in ((-12.4, 3), (11.8, 3), (11.8, 20), (-12.4, 20))] for y in (-5.3, 5.3)], 'dark')); P.append(b); foam = front_slab('foam', [(-12.5, 2.5), (11.9, 2.5), (11.9, 8.6), (2.8, 8.8), (-1.0, 11.7), (-12.5, 11.8)], -5.4, 5.4, 'rubber', .1, 2, 20); cut(foam, *[cyl('c', (x, 0, 3), Z, 4.75, 20, 48, 'rubber') for x in (-7.0, 6.2)]); P.append(foam)
    for x, z in ((-7.0, 9.8), (6.2, 8.4)): P += moved(canister(True), Matrix.Translation((x, 0, z+1.4)) @ Matrix.Rotation(-math.pi/2, 4, 'Y'))
    lid = [(13.0, 11.2), (19.8, 10.6), (20.9, 11.6), (21.1, 35.6), (20.0, 36.7), (15.2, 36.7), (14.0, 35.6), (14.0, 25.8), (12.0, 23.0), (12.0, 12.0)]; l = front_slab('lid', lid, -6.3, 6.3, 'paint', .4, 4, 20); cut(l, loft('c', [[(x, y, z) for x, z in ((10, 13), (18.6, 13), (18.6, 34.6), (10, 34.6))] for y in (-5.2, 5.2)], 'dark')); P.append(l)
    pad = front_slab('pad', [(13.4, 12.8), (18.8, 12.8), (18.8, 34.8), (15.6, 34.8), (15.6, 26.4), (13.4, 23.4)], -5.3, 5.3, 'rubber', .16, 2, 20); cut(pad, cyl('c', (10, 0, 18.2), X, 4.3, 5, 48, 'rubber')); P.append(pad)
    for s in (-1, 1):
        f = lambda r, a, c, m, e=.1: bevel(loft('f', [[(x, s*y, z) for x, z in r] for y in (a, c)], m), e, 2, 25)
        P += [f([(-13.3, 9.4), (-2.4, 9.4), (1.6, 6.6), (12.8, 6.6), (12.8, 9.3), (3.1, 9.4), (-.8, 12.4), (-13.3, 12.6)], 6.1, 6.5, 'frame', .12), f(rr(.6, 1.2, 7.0, 6.2, .5), 6.1, 6.55, 'frame', .14), f(rr(1.3, 1.9, 6.3, 5.5, .4), 6.4, 6.66, 'dark', .08), f([(12.2, 12.4), (15.4, 12.4), (15.4, 25), (16.6, 27.4), (16.6, 35.6), (14.4, 35.4), (14.4, 25.8), (12.4, 22.8)], 6.1, 6.5, 'frame', .12)]+[f(rr(2.0, 2.5+k*.75, 5.6, 2.9+k*.75, .12, 2), 6.55, 6.8, 'steel', .05) for k in range(4)]
        P += [bolt((x, s*6.4, z), (0, s, 0), .3, .16, 'steel', 'socket') for x, z in ((-12.4, 10.4), (-7, 11.6), (11.8, 7.8), (13.2, 13.6), (15.6, 34.4))]+[bevel(cyl('hinge', (13.6, s*y, 10.4), (0, s, 0), .85, 2.0, 28, 'steel'), .12, 2) for y in (3.6, )]+[bevel(loft('arm', [[(x, y, z) for x, z in ((11.4, 8.4), (13.6, 9.6), (14.6, 10.6), (14.4, 12.2), (13.0, 12.0), (11.4, 10.0))] for y in sorted((s*3.4, s*2.4))], 'dark'), .1, 1)]
        P += [slab('rub', rr(x-1.2, s*4.6-.9, x+1.2, s*4.6+.9, .3), -.02, .3, 'rubber', .05, 1) for x in (-10.5, 9.5)]
    P += moved([slab('hasp', rr(-2.2, -2.2, 2.2, 2.2, .4), -.1, .4, 'dark', .1), slab('lever', rr(-1.5, -1.6, 1.5, 1.5, .4), .3, .8, 'steel', .18, 3)], frame_at((-13.5, 0, 9.6), (0, -1, 0), Z))+moved([slab('panel', rr(-4.6, -8.8, 4.6, 8.8, .8), -.1, .3, 'paint', .14, 3), slab('mark', rr(-3.6, 3.6, 3.6, 5.4, .3), .2, .42, 'dark', .06)]+screws([(x, y, .28) for x in (-3.9, 3.9) for y in (-8.0, 8.0)], Z, .24), frame_at((20.98, 0, 23.6), Y, (.008, 0, 1)))
    return join('cells_large', P)
