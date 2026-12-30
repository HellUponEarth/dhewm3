# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Things a marine picks up or carries: air tank, BFG cell and case, flashlight, key card, lantern, adrenaline, video disc."""
from mcity import *
C0 = (0, 0, 0)

def at(objs, y0, z0):
    """something built along z, laid down along -y with its middle at height z0"""
    return moved(flat(objs), Matrix.Translation((0, y0, z0)) @ Matrix.Rotation(math.pi/2, 4, 'X'))

def air_tank():
    """13 wide, 37 high: cylinder in a wire-wound jacket, valve with a hand wheel"""
    P = [lathe([(.01, .25), (3.4, .25), (4.2, .55), (5, 0), (5.6, .1), (5.95, .7), (6, 2), (6, 5.4), (5.9, 5.55)], C0, Z, 'accent', .08, 96)]
    P += [lathe([(5.9, 5.3), (5.86, 20.2), (5.6, 20.2)], C0, Z, 'frame', 0, 96), lathe([(5.7, 20), (6, 20.1), (6, 23.2), (5.8, 24.6), (5.2, 26), (4.1, 27.1), (2.9, 27.7), (2.5, 28.1), (2.5, 29.7), (2.2, 30), (.01, 30)], C0, Z, 'paint', .06, 96)]
    P += [lathe([(5.8, z-.42), (6.12, z-.32), (6.12, z+.32), (5.8, z+.42)], C0, Z, 'steel', .05, 96) for z in (5.7, 19.8)]+[lathe([(5.85, z-.09), (5.96, z), (5.85, z+.09)], C0, Z, 'frame', 0, 96) for z in np.arange(6.6, 19.2, .42) if not 8.2 < z < 0]
    # valve block, outlet, gauge and wheel
    P += [lathe([(.01, 29.8), (2, 29.8), (2, 30.4), (1.7, 30.6), (1.7, 31), (.01, 31)], C0, Z, 'steel', .08, 6), H(rr(-1.35, -1.35, 1.35, 1.35, .3), 30.8, 34.4, 'steel', .1)]
    P += [disc((-2.6, 0, 32.8), OX, .8, 2.8, 'steel', .1, 32), lathe([(.01, -.9), (1.05, -.9), (1.05, .3), (.8, .6), (.6, .6), (.6, .4), (.01, .4)], (-4, 0, 32.8), (-1, 0, 0), 'dark', .06, 32)]+[lathe([(1, z), (1.12, z+.08), (1, z+.16)], (-4, 0, 32.8), (-1, 0, 0), 'dark', 0, 32) for z in (-.7, -.4, -.1)]
    P += [disc((1.2, 0, 32.8), OX, .7, 2.2, 'steel', .1, 24), lathe([(.01, 0), (1.1, 0), (1.35, .3), (1.35, 1.9), (1.1, 2.2), (.01, 2.2)], (3, 0, 32.8), OX, 'steel', .06, 40), disc((5.2, 0, 32.8), OX, 1.08, .16, 'lamp', .03, 40), lathe([(1.02, 0), (1.3, 0), (1.3, .35), (1.12, .35)], (5.05, 0, 32.8), OX, 'steel', .04, 40), W(rr(-.07, 32.75, .07, 33.6, .05), 5.3, 5.36, 'dark', 0)]
    P += [disc((0, 0, 34.6), Z, .55, 1.4, 'steel', .05, 20), lathe([(.01, 0), (.9, 0), (1.1, .15), (1.7, .2), (1.7, 0), (2.5, 0), (2.7, .3), (2.7, 1.5), (2.45, 1.85), (1.6, 1.85), (1.5, 1.6), (.8, 1.6), (.7, 1.95), (.01, 1.95)], (0, 0, 35.2), Z, 'accent', .08, 64)]
    P += [disc((2.68*math.cos(a), 2.68*math.sin(a), 35.35), Z, .24, 1.5, 'accent', .06, 12) for a in round_(16)]
    P += [disc((0, -s*1.5, 32.2), OY, .5, .5, 'steel', .08, 6) for s in (-1, 1)]
    return join('aircannister', flat(P))
ATANK = [('column', [(6.4*math.cos(a), 6.4*math.sin(a)) for a in round_(8, math.pi/8)], 0, 28), ((-5, -2.7, 28), (5, 2.7, 37.1))]

def bfg_cell():
    """11.8 square, 17 high: steel foot, yellow belt with clips, glass above that keeps the game's own glow"""
    ring = lambda w, z, r=1.2: [(x, y, z) for x, y in rr(-w, -w, w, w, r, 6)]
    P = [bevel(loft('foot', [ring(4.1, .1), ring(4.5, .15), ring(5.7, 1.3), ring(5.8, 1.7), ring(5.8, 4.3), ring(5.6, 4.5)], 'frame'), .05, 2, 25), bevel(loft('belt', [ring(5.7, 4.3), ring(5.9, 4.45), ring(5.9, 6.3), ring(5.7, 6.5)], 'paint'), .05, 2, 25)]
    P += [bevel(loft('seat', [ring(5.6, 6.4), ring(5.6, 7), ring(5.1, 7), ring(5.05, 7.5)], 'dark'), .04, 2, 25), lathe([(.01, 7.4), (3.6, 7.4), (3.4, 7.9), (2.6, 8.1), (2.4, 8.8), (1.4, 9.1), (.01, 9.1)], C0, Z, 'steel', .08, 48)]
    P += [disc((3.6*math.cos(a), 3.6*math.sin(a), 7.5), Z, .22, 8.8, 'steel', .05, 12) for a in round_(4, math.pi/4)]+[lathe([(.01, 0), (3, 0), (3.9, .3), (3.9, .7), (3, 1), (.01, 1)], (0, 0, 12.7), Z, 'steel', .06, 48)]+[lathe([(.01, 0), (1, 0), (1.2, 1.2), (.5, 1.9), (.01, 1.9)], (0, 0, 9), Z, 'dark', .05, 32)]
    side = [F(rr(-1.5, 4.5, 1.5, 6.4, .25), -6.12, -5.8, 'dark', .06), F(rr(-1.1, 4.8, 1.1, 5.7, .2), -6.24, -6, 'steel', .06), F(rr(-.9, 5.9, .9, 6.15, .1), -6.2, -6, 'steel', .04)]+[F(rr(s*2.6-.4, 4.6, s*2.6+.4, 6.2, .15), -6, -5.8, 'dark', .04) for s in (-1, 1)]
    side += [lathe([(.01, 0), (1.1, 0), (1.1, .12), (.9, .2), (.8, .1), (.01, .1)], (0, -5.75, 2.8), (0, -1, 0), 'steel', .03, 32), disc((0, -5.88, 2.8), OY, .5, .1, 'dark', .02, 6)]+[bolt((s*4.3, -5.8, 2.8), (0, -1, 0), .3, .16, 'steel', 'socket') for s in (-1, 1)]+[F(rr(-3.4+k*.8, 2.1, -3.1+k*.8, 3.5, .12), -5.86, -5.7, 'dark', .03) for k in (0, 1, 2, 6, 7, 8)]
    for k in range(4): P += moved(side if k == 3 else dup(side), Matrix.Rotation(k*math.pi/2, 4, 'Z'))
    P += [H(rr(-3, -3, 3, 3, .8), -.02, .2, 'dark', .04)]
    return join('bfgcell', flat(P))
def bfg_glass():
    m = 'models/items/bfg_ammo/bfg_ammo_blue'; n = 5; Q = []; w, r = 5.7, 1.0
    for k in range(4):   # one side and the rounded corner after it
        c, s = [round(f(k*math.pi/2)) for f in (math.cos, math.sin)]; Q.append((Vector((-(w-r), -w, 0)), Vector((w-r, -w, 0)), .69, 1.0, c, s))
        for i in range(n):
            a, b = -math.pi/2+i*math.pi/2/n, -math.pi/2+(i+1)*math.pi/2/n; Q.append((Vector((w-r+r*math.cos(a), -w+r+r*math.sin(a), 0)), Vector((w-r+r*math.cos(b), -w+r+r*math.sin(b), 0)), .65+.04*(1-i/n), .65+.04*(1-(i+1)/n), c, s))
    for a, b, u0, u1, c, s in Q:
        t = lambda p, z, k=1: (k*(p.x*c-p.y*s), k*(p.x*s+p.y*c), z); f = lambda p: (.25+p[0]/11.4*.48, .83+p[1]/11.4*.32)
        yield (m, t(a, 6.7), t(b, 6.7), t(b, 16.2), t(a, 16.2), ((u0, .67), (u1, .67), (u1, .99), (u0, .99)))
        p, q, g, h = t(a, 16.2), t(b, 16.2), t(b, 17, .8), t(a, 17, .8); yield (m, p, q, g, h, (f(p), f(q), f(g), f(h)))
        p, q = t(a, 17, .8), t(b, 17, .8); o = (0, 0, 17); yield (m, p, q, o, o, (f(p), f(q), (.25, .83), (.25, .83)))
    yield ('models/items/bfg_ammo/bfg_prt', (0, .1, 11.4), (-.2, -.1, 11.4), (.2, -.1, 11.4), (.2, -.1, 11.4), ((0, 0),)*4)
BCELL = [((-5.9, -5.9, 0), (5.9, 5.9, 17))]

def bfg_case():
    """49 x 34 x 17: transport case on a pressure cylinder, handle on its back"""
    prof = [(-15, 1.2), (-13.7, -.2), (8, -.2), (8, 10.6), (-15, 10.6)]
    P = [bevel(loft('base', [[(x, y, z) for y, z in ccw(q)] for x, q in ((-20.9, inset(ccw(prof), 1)), (-19.9, ccw(prof)), (19.9, ccw(prof)), (20.9, inset(ccw(prof), 1)))], 'paint'), .25, 3, 25)]
    ring = lambda a, z: [(x, y, z) for x, y in rr(-20.9+a, -15+a, 20.9-a, 11.2-a, 2.2, 6)]; P.append(bevel(loft('lid', [ring(.2, 11.1), ring(0, 11.4), ring(0, 14.8), ring(1.4, 16.7), ring(2.6, 17)], 'paint'), .15, 2, 25)); P.append(loft('seal', [ring(.9, 10.4), ring(.9, 11.3)], 'rubber'))
    c = (0, 9.2, 5.3); P += [disc((-20.5, c[1], c[2]), OX, 5.1, 41, 'paint', .2, 96)]+[lathe([(5, x-.5), (5.4, x-.3), (5.4, x+.3), (5, x+.5)], (0, c[1], c[2]), OX, 'steel', .06, 96) for x in (-17.5, -9, 9, 17.5)]
    for s in (-1, 1):
        d = (s, 0, 0); P += [lathe([(5.1, 20), (5.2, 20.6), (5.2, 22), (4.6, 23), (3.7, 24.3), (3.2, 24.5), (3, 24), (.01, 24)], (0, c[1], c[2]), d, 'frame', .12, 72), lathe([(.01, 23.8), (1, 23.8), (1, 24.3), (.01, 24.3)], (0, c[1], c[2]), d, 'steel', .06, 6)]
        P += [disc((s*24.2-.15, c[1]+2*math.cos(a), c[2]+2*math.sin(a)), OX, .62, .3, 'dark', .05, 24) for a in round_(3, math.pi/2)]
        P += [W(rr(-12, 3, -1, 9, .8), *sorted((s*20.7, s*21.05)), 'frame', .1)]+[W(rr(-11+k*2.1, 4, -10+k*2.1, 8, .4), *sorted((s*20.9, s*21.2)), 'dark', .08) for k in range(5)]+[bolt((s*21.05, y, z), d, .3, .2, 'steel', 'socket') for y in (-11.5, -1.5) for z in (3.5, 8.5)]
        P += [W(rr(-13, 12, 9, 14.2, .6), *sorted((s*20.7, s*21.05)), 'dark', .08)]
        for y in (-13.6, 9.8): P += [H(rr(min(s*17.4, s*21.1), y-1.6 if y > 0 else y-1.6, max(s*17.4, s*21.1), y+1.6, .7), 11.6, 14.6, 'frame', .15)]+[bolt((s*18.6, y-1.65 if y < 0 else y+1.65, 13), (0, -1 if y < 0 else 1, 0), .32, .2, 'steel', 'socket')]
        P += [F(rr(s*17.6-2.6, .4, s*17.6+2.6, 9.6, .8), -15.4, -14.7, 'frame', .15)]+[bolt((s*17.6+q, -15.4, z), (0, -1, 0), .5, .3, 'steel', 'socket') for q in (-1.5, 1.5) for z in (1.7, 8.4)]
        # latches
        P += [F(rr(s*11-2.4, 8.4, s*11+2.4, 14, .5), -15.7, -14.8, 'frame', .15), F(rr(s*11-1.8, 9, s*11+1.8, 12.6, .4), -16, -15.5, 'steel', .15), disc((s*11-2.1, -15.9, 12.9), OX, .3, 4.2, 'steel', .05, 16), F(rr(s*11-1, 9.3, s*11+1, 10, .2), -16.1, -15.9, 'dark', .05)]
        P += [B(s*13.5-2.2, 10.8, 9.6, s*13.5+2.2, 12, 13.8, 'frame', .2), disc((s*13.5-2.3, 12, 11.2), OX, .55, 4.6, 'steel', .08, 20)]
    P += [F(rr(-13.6, 1.4, 13.6, 7.4, .8), -15.25, -14.8, 'dark', .1)]+[F(rr(-13+k*3.3, 2, -10.4+k*3.3, 6.8, .4), -15.5, -15.1, 'rubber', .15) for k in range(8)]
    P += [F(ccw([(-7, 10.9), (-6, 9.5), (6, 9.5), (7, 10.9), (6, 13.4), (-6, 13.4)]), -15.5, -14.8, 'frame', .15), F(rr(-3.8, 10.4, 3.8, 12.6, .4), -15.75, -15.4, 'dark', .08)]+[F(rr(-3+k*2.1, 10.9, -1.4+k*2.1, 12.1, .2), -15.95, -15.6, 'steel', .08) for k in range(3)]
    P += [H(rr(-13, -10, 13, 5.6, 1.2), 16.8, 17.25, 'frame', .1), H(rr(-12.2, -9.2, 12.2, 4.8, .8), 17.1, 17.4, 'dark', .06)]+[bolt((x, y, 17.4), Z, .4, .22, 'steel', 'socket') for x in (-11.4, 11.4) for y in (-8.4, 4)]+[H(rr(x-1.1, -13.4, x+1.1, 9.6, .4), 16.8, 17.35, 'frame', .12) for x in (-16.4, 16.4)]
    # carrying handle on the cylinder
    P += [sweep(fillet([(-5, 13.6, 8.6), (-5.4, 18, 8.8), (5.4, 18, 8.8), (5, 13.6, 8.6)], 1.8), .62, 'steel', n=16), disc((-3.5, 18, 8.8), OX, 1.02, 7, 'rubber', .2, 32)]+[lathe([(1, x-.14), (1.14, x), (1, x+.14)], (0, 18, 8.8), OX, 'rubber', 0, 32) for x in np.arange(-3, 3.1, .6)]+[B(s*5-1.2, 12.6, 7.4, s*5+1.2, 14.2, 9.8, 'frame', .25) for s in (-1, 1)]
    P += [H(rr(x-1.6, y-1.6, x+1.6, y+1.6, .6), -.7, 0, 'rubber', .15) for x in (-16, 16) for y in (-11, 5)]
    return join('bfgcase', flat(P))
BFCASE = [((-20.9, -15, -.4), (20.9, 9, 17.3)), ((-24.5, 4, .2), (24.5, 14.4, 10.4))]

def torch():
    """15.8 long: ribbed tube with a flared head towards -y"""
    P = [lathe([(.01, -7.4), (.85, -7.4), (1, -7.25), (1.02, -5.6), (.96, -5.5)], C0, Z, 'dark', .04, 64), lathe([(.8, -5.6), (.97, -5.6), (.97, 3.7), (.8, 3.7)], C0, Z, 'paint', 0, 64), lathe([(.9, 3.6), (1.08, 3.66), (1.08, 4.1), (.9, 4.2)], C0, Z, 'steel', .03, 64)]
    P += [disc((.98*math.cos(a), .98*math.sin(a), -4.8), Z, .07, 4.6, 'dark', .02, 8) for a in round_(18)]+[lathe([(.95, z-.05), (1.03, z), (.95, z+.05)], C0, Z, 'dark', 0, 64) for z in np.arange(-7.1, -5.7, .16)]
    P += [lathe([(.9, 4), (1.02, 4.1), (1.1, 4.6), (1.22, 5.4), (1.32, 6.4), (1.32, 7.7), (1.38, 7.8), (1.38, 8.3), (1.26, 8.4), (1.14, 8.4), (1.1, 8.1), (1.0, 7.9)], C0, Z, 'dark', .02, 64), lathe([(1.12, 8.15), (.95, 7.7), (.6, 7.1), (.32, 6.9), (.01, 6.9)], C0, Z, 'steel', 0, 64), lathe([(.01, 6.8), (.2, 6.8), (.2, 7.3), (.01, 7.5)], C0, Z, 'lamp', .03, 24)]
    P += [loft('rib', [[Vector((r*math.cos(a+d), r*math.sin(a+d), z)) for r, d in ((k-.12, -w), (k+.1, -w*.6), (k+.1, w*.6), (k-.12, w))] for z, w, k in ((4.7, .05, 1.02), (5.6, .12, 1.25), (6.5, .13, 1.34), (7.5, .13, 1.34), (7.8, .05, 1.2))], 'dark') for a in round_(8)]
    # slide switch on top, lanyard loop at the back
    P = at(P, 0, 1.0)+[B(-.42, -4.3, 1.7, .42, -1.6, 2.12, 'dark', .1), B(-.24, -3.5, 2.05, .24, -2.6, 2.32, 'accent', .06)]+[B(-.24, y, 2.28, .24, y+.08, 2.38, 'accent', .02) for y in (-3.3, -3.1, -2.9)]+[lathe([(.3, -.07), (.42, 0), (.3, .07), (.2, 0)], (-.05, 7.55, 1), OX, 'steel', 0, 24)]
    return join('flashlight', flat(P))
TORCH = [((-1.3, -8.4, -.4), (1.3, 7.5, 2.4))]

def key_plug():
    """12 x 21 key: ribbed steel blade in an orange round grip"""
    body = [(5.5, 10.9), (2.8, 10.9), (1.8, 12), (-1.8, 12), (-2.8, 10.9), (-5.5, 10.9), (-5.7, 9.4)]+[(6*math.cos(a), 5.7+5.7*math.sin(a)) for a in np.linspace(math.radians(152), math.radians(388), 60)]+[(5.7, 9.4)]
    P = [bevel(F(body, -.95, .95, 'paint', 0), .3, 3, 25), bevel(F(ccw([(-5.2, 10.4), (5.2, 10.4), (5.2, 21.2), (-2.7, 21.2), (-5.2, 18.6)]), -.5, .5, 'frame', 0), .12, 3, 25)]
    for s in (-1, 1):
        y = lambda a, b: sorted((s*a, s*b)); d = (0, s, 0); c = (0, 0, 5.7)
        P += [F(rr(x-.42, 12.4, x+.42, 20.4 if x > -3 else 18, .3), *y(.4, .72), 'frame', .08) for x in (-4.1, -2.45, -.8, .85, 2.5, 4.15)]+[F(rr(x-.09, 12.8, x+.09, 20 if x > -3 else 17.6, .06), *y(.4, .56), 'dark', .02) for x in (-3.3, -1.62, .03, 1.68, 3.33)]
        P += [lathe([(.01, .85), (4.7, .85), (4.6, 1.15), (4.3, 1.25), (4.2, 1.15), (3, 1.15), (2.9, 1.25), (2.6, 1.35), (.01, 1.35)], c, d, 'paint', .04, 72), lathe([(3.05, 1.1), (4.15, 1.1), (4.15, 1.26), (3.05, 1.26)], c, d, 'lamp', .04, 72), lathe([(.01, 1.3), (.34, 1.3), (.34, 1.42), (.01, 1.42)], c, d, 'dark', .03, 24), lathe([(1.5, 1.3), (1.7, 1.42), (1.9, 1.3)], c, d, 'dark', 0, 48)]
        P += [F(rr(-.22, 5.7+k*2.05-.5, .22, 5.7+k*2.05+.5, .1), *y(1.3, 1.44), 'dark', .03) for k in (-1, 1)]+[F(rr(2.6, 9.4, 4.7, 10.3, .15), *y(.85, 1.02), 'dark', .04), F(rr(2.9, 9.6, 4.4, 10.1, .1), *y(.95, 1.08), 'steel', .03)]
        P += [bolt((x, s*.95, z), d, .2, .1, 'steel', 'socket') for x, z in ((-4.6, 10), (-5.2, 3.7), (5.2, 3.7), (4.9, 7.9))]
    P += [B(min(s*5.75, s*6.05), -.5, 5, max(s*5.75, s*6.05), .5, 7.6, 'dark', .1) for s in (-1, 1)]
    return join('keycard', flat(P))
KPLUG = [((-5.4, -.6, 9), (5.4, .6, 21.2)), ((-6, -1.4, 0), (6, 1.4, 11))]

def lantern():
    """8.8 wide, 20 high: lamp with a ribbed grey back and a carrying ring; its light is the game's own"""
    ring = lambda z, w, y0, y1, r: [(x, y, z) for x, y in rr(-w, y0, w, y1, r, 6)]
    P = [bevel(loft('back', [ring(0, 2.6, -1.4, 1.8, .7), ring(.5, 3.3, -1.6, 2.4, .9), ring(1.6, 3.7, -1.6, 2.8, 1), ring(7, 3.7, -1.6, 2.9, 1), ring(7.9, 3.3, -1.6, 2.4, 1), ring(14.8, 3.3, -1.6, 2.4, 1), ring(15.6, 3.8, -1.6, 2.6, 1), ring(16.4, 3.6, -1.6, 2.3, 1), ring(16.9, 3, -1.4, 1.8, .8)], 'paint'), .08, 2, 25)]
    bow = [(-3.45, -.2)]+[(x, y) for x, y in ((-2.95, -2.6), (-2.5, -3.3), (-1.4, -3.75), (0, -3.9), (1.4, -3.75), (2.5, -3.3), (2.95, -2.6))]+[(3.45, -.2)]
    cap = lambda z0, z1, z2, k: bevel(loft('cap', [[(x*q, -.2+(y+.2)*q, z) for x, y in bow] for z, q in sorted(((z0, 1.05), (z1, 1.05), (z2, k)))], 'frame'), .1, 2, 25)
    P += [cap(2.1, 1.2, .1, .72), cap(14.7, 15.6, 17.4, .62)]+[loft('reflector', [[(x*.55, -.1+(y+.2)*.3, z) for x, y in bow] for z in (2, 14.8)], 'steel')]
    P += [disc((x, -2.1, 1.9), Z, .52, 13, 'lamp', .1, 24) for x in (-1.15, 1.15)]+[disc((x, -2.1, z), Z, .7, .7, 'steel', .08, 24) for x in (-1.15, 1.15) for z in (1.9, 14.2)]
    P += [disc((s*2.98, -2.5, 2), Z, .16, 12.8, 'steel', .04, 10) for s in (-1, 1)]+[sweep([(x*1.04, -.2+(y+.2)*1.04, z) for x, y in bow], .13, 'steel', n=10) for z in (5.4, 8.5, 11.6)]
    # grip ribs, battery door, switch and foot on the back
    P += [F(rr(-2.4, z, 2.4, z+.5, .2), 2.2, 2.75, 'rubber', .1) for z in np.arange(8.4, 14.2, .85)]+[F(rr(-2.6, 1.9, 2.6, 6.8, .6), 2.7, 3.1, 'frame', .1), F(rr(-1.2, 5.6, 1.2, 6.4, .3), 3, 3.2, 'dark', .06)]+[bolt((x, 3.1, z), (0, 1, 0), .26, .14, 'steel', 'socket') for x in (-2.1, 2.1) for z in (2.4, 6.3)]
    P += [W(rr(-1, 3, 1.4, 6.2, .4), *sorted((s*3.6, s*3.9)), 'dark', .08) for s in (-1, 1)]+[W(rr(-.6, z, 1, z+.35, .15), *sorted((s*3.8, s*4)), 'rubber', .05) for s in (-1, 1) for z in np.arange(3.4, 5.9, .6)]+[W(rr(-.6, 9.4, .8, 13.6, .3), *sorted((s*3.2, s*3.45)), 'dark', .06) for s in (-1, 1)]
    P += [disc((-1.2, .6, 16.7), Z, .7, .5, 'dark', .1, 24), disc((-1.2, .6, 17), Z, .48, .45, 'accent', .08, 24), H(rr(.4, 0, 2, 1.2, .2), 16.8, 17.05, 'dark', .05)]
    # carrying ring
    P += [bevel(loft('ring', [[(x+0*q, .4+u, z) for u in (-.75, .75)]+[(x2, .4+u, z2) for u in (.75, -.75)] for (x, z, x2, z2) in ((-3.5, 15.6, -2.5, 16), (-3.7, 17, -2.9, 17), (-2.4, 19.8, -2, 19), (0, 20.1, 0, 19.2), (2.4, 19.8, 2, 19), (3.7, 17, 2.9, 17), (3.5, 15.6, 2.5, 16)) for q in (0,)], 'frame'), .16, 3, 25), B(-1.6, -.5, 18.9, 1.6, 1.3, 20.05, 'rubber', .2)]+[disc((min(s*3.9, s*3), .4, 16.4), OX, .75, .9, 'steel', .1, 24) for s in (-1, 1)]
    return join('lantern', flat(P))
def lantern_light():
    m = 'models/items/lantern/'; p = [(-3.3, -.3)]+[(3.3*math.cos(a)*(1 if abs(math.cos(a)) < .9 else 1), -.9+3.1*math.sin(a)) for a in np.linspace(math.radians(190), math.radians(350), 14)]+[(3.3, -.3)]
    s = [0]
    for a, b in zip(p, p[1:]): s.append(s[-1]+math.hypot(b[0]-a[0], b[1]-a[1]))
    u = [.03+abs(k/s[-1]*2-1)*.92 for k in s]
    for i in range(len(p)-1): a, b = p[i], p[i+1]; yield (m+'lanternglow.tga', (*a, 2.1), (*b, 2.1), (*b, 14.8), (*a, 14.8), ((u[i], .01), (u[i+1], .01), (u[i+1], .99), (u[i], .99)))
    for z0, z1 in ((3.2, 21.3), (-4.1, 14)): yield (m+'lanternflare.tga', (-9.5, -1.9, z0), (8.7, -1.9, z0), (8.7, -1.9, z1), (-9.5, -1.9, z1))
LANTERN = [((-3.8, -4, 0), (3.8, 3, 20.1))]

def injector():
    """17 long hand syringe: red nose at -y, a glass with the drug, curved white grip and a wide end piece"""
    c = lambda y: Vector((.05+1.0*math.exp(-((y+.4)/3.4)**2)-(.75 if y > 4 else .75*max(0, (y-1)/3)**2 if y > 1 else 0), y, 1.5))
    def body(S, mat, e=.05, n=28, sq=2.6):   # rings of rounded boxes along the bent middle line: y, half width, half height, sideways shift
        R = []
        for y, w, h, d in S:
            q = c(y); R.append([(q.x+d+math.copysign(abs(math.cos(a))**(2/sq), math.cos(a))*w, y, q.z+math.copysign(abs(math.sin(a))**(2/sq), math.sin(a))*h) for a in round_(n)][::-1])
        return bevel(loft('body', R, mat), e, 2, 28)
    P = [body([(-9.5, .34, .34, 0), (-9.36, .56, .56, 0), (-9.1, .75, .75, 0), (-8.7, .9, .9, 0), (-8.3, .97, .97, 0), (-7.4, 1, 1, 0), (-6.6, 1, 1, 0), (-6.45, .9, .9, 0)], 'accent'), body([(-6.9, .78, .78, 0), (-1.6, .8, .8, 0)], 'dark', 0), body([(-2.1, .95, .95, 0), (-1.95, 1.1, 1.05, 0), (-.8, 1.1, 1.05, 0), (.9, 1.2, 1.05, 0), (1.4, 1.35, 1.05, 0)], 'accent')]
    P += [body([(y-.16, 1, 1, 0), (y-.1, 1.06, 1.06, 0), (y+.1, 1.06, 1.06, 0), (y+.16, 1, 1, 0)], 'paint', .02) for y in (-8.1, -7.5, -6.7)]
    P += [body([(1.1, 1.3, .95, 0), (1.3, 1.55, 1.12, .1), (2.6, 2.15, 1.22, .3), (4, 2.45, 1.2, .15), (5, 2.5, 1.15, .1)], 'paint', .1), body([(4.5, 2.6, 1.3, .1), (4.8, 2.85, 1.6, .1), (5.6, 3.05, 1.78, .1), (6.5, 3, 1.75, .1), (7.05, 2.7, 1.45, .1), (7.25, 2.2, 1, .1)], 'paint', .12), body([(4.35, 2.5, 1.22, .1), (4.7, 2.62, 1.36, .1)], 'dark', .03)]
    P += [body([(1.35, 1.6, 1.16, .1), (1.6, 1.66, 1.2, .12)], 'dark', .02)]
    for s in (-1, 1):   # plates, screws and trigger pad
        z = lambda a, b: sorted((1.5+s*a, 1.5+s*b)); d = (0, 0, s)
        P += [H(rr(.05, 2.3, 1.75, 3.5, .25), *z(1.05, 1.34), 'dark', .05), H(rr(.3, 2.55, 1.5, 3.25, .15), *z(1.2, 1.42), 'steel', .04), H(rr(-1.6, 5.1, 1, 6.3, .3), *z(1.6, 1.86), 'frame', .05)]+[disc((x, 5.7, 1.5+s*1.82-(.0 if s > 0 else .1)), Z, .3, .1, 'dark', .02, 24) for x in (-1, .3)]+[bolt((x, y, 1.5+s*1.17), d, .15, .12, 'steel', 'socket') for x, y in ((-.9, 4), (2.2, 3.9), (.2, 1.9))]
    P += [sweep([c(y)+Vector((.93*math.cos(a), 0, .93*math.sin(a))) for y in np.linspace(-6.7, -1.9, 8)], .09, 'steel', n=8) for a in round_(4, math.pi/4)]
    P += [disc((-4.2, 4.9, z), Z, .28, .3, 'steel', .03, 16) for z in ()]+[tube_ for tube_ in [sweep(fillet([(-2.6, 4.9, z), (-3.7, 4.7, z), (-3.9, 5.2, z), (-2.8, 5.5, z)], .4), .12, 'steel', n=10) for z in (.9, 2.1)]]
    return join('adrenalin', flat(P))
def injector_drug(n=20):
    c = lambda y: .05+1.0*math.exp(-((y+.4)/3.4)**2); m = 'models/items/powerups/adrenalinfx'; Y = np.linspace(-6.5, -2, 7)
    for y0, y1 in zip(Y, Y[1:]):
        for i in range(n):
            a, b = 2*math.pi*i/n, 2*math.pi*(i+1)/n; p = lambda t, y: (c(y)+.88*math.sin(t), y, 1.5+.88*math.cos(t)); v = lambda y: (y+6.5)/4.5
            yield (m, p(a, y0), p(b, y0), p(b, y1), p(a, y1), ((i/n, v(y0)), ((i+1)/n, v(y0)), ((i+1)/n, v(y1)), (i/n, v(y1))))
INJECT = [((-3.3, 1, -.2), (3, 7.3, 3.2)), ((-1.2, -9.5, .5), (2.2, 1, 2.5))]

def video_disc():
    """20 x 21 caddy: two dark rails and a slider around the disc"""
    P = []
    def plate(q, y0, y1, m, e): return bevel(F(ccw(q), y0, y1, m, 0), e, 3, 25)
    top = [(-9, 19.3), (-2.9, 19.3), (-1.7, 20.3)]+[(x, 20.3-.0145*(x+1.7)**2+.0) for x in np.linspace(1, 10.4, 10)]; hi = [(-9, 20.9), (-1.7, 20.9)]+[(x, 20.95-.0135*(x+1.7)**2) for x in np.linspace(1, 10.6, 10)]
    P += [plate(top+hi[::-1], -1.2, .9, 'paint', .14), plate([(-9.4, 0), (9.5, 0), (9.5, 1.6), (4.3, 1.6), (3.3, .75), (-3.2, .75), (-4.2, 1.6), (-9.4, 1.6)], -1.2, .9, 'paint', .14)]
    body = plate([(-8.3, .6), (8.6, .6), (8.6, 20), (-8.3, 20.2)], -.12, .3, 'frame', .05); cut(body, F(rr(-5.4, .2, 5.7, 3, .5), -2, 2, 'dark', 0)); P.append(body)
    P += [B(min(s*7.7, s*8.5)+.15, -.8, .8, max(s*7.7, s*8.5)+.15, .55, 20.2, 'dark', .08) for s in (-1, 1)]+[B(min(s*7.9, s*8.35)+.15, -.95, z, max(s*7.9, s*8.35)+.15, -.7, z+2.6, 'steel', .05) for s in (-1, 1) for z in (2.2, 15.8)]
    at_ = (.15, -.12, 11.85); P += [lathe([(7.7, 0), (8.0, 0), (8.0, .5), (7.85, .6), (7.7, .5)], at_, (0, -1, 0), 'dark', .04, 96), lathe([(.01, 0), (1, 0), (1, .62), (.8, .72), (.01, .72)], at_, (0, -1, 0), 'steel', .05, 40)]+[disc((at_[0]+.55*math.cos(a), -.92, at_[2]+.55*math.sin(a)), OY, .12, .1, 'dark', .02, 12) for a in round_(3)]
    # the back: turntable ring, arm slot and screws
    b = (.15, .3, 11.85); P += [lathe([(6.4, 0), (7.1, 0), (7.1, .2), (6.95, .3), (6.55, .3), (6.4, .2)], b, OY, 'dark', .04, 96), lathe([(3.2, 0), (4.6, 0), (4.5, .16), (3.3, .16)], b, OY, 'paint', .04, 72), lathe([(.01, 0), (1.3, 0), (1.2, .4), (.01, .4)], b, OY, 'steel', .06, 48)]
    P += [F(rr(-6.4, 1.5, 6.7, 3.4, .5), .2, .55, 'dark', .06)]+[bolt((x, .35, z), OY, .3, .16, 'steel', 'socket') for x in (-7.2, 7.5) for z in (3.4, 18.6)]+[F(rr(x, 19.7, x+.4, 20.6, .15), -1.36, -1.1, 'dark', .04) for x in np.arange(-8.4, -3, .8)]+[F(rr(x, .4, x+.4, 1.3, .15), -1.36, -1.1, 'dark', .04) for x in np.arange(5, 9, .8)]+[F(rr(-8.6, .35, -5, 1.25, .2), -1.32, -1.1, 'steel', .06), F(rr(3.6, 19.9, 6.4, 20.15, .1), -1.32, -1.1, 'accent', .03)]
    return join('videocd', flat(P))
def disc_shine():
    for y, w in ((-.62, 1), (-.60, 0)):
        for m in ('cd2.tga', 'cd2fx.tga'):
            q = [(-7.4, y-(.02 if 'fx' in m else 0), 4.3), (7.7, y-(.02 if 'fx' in m else 0), 4.3), (7.7, y-(.02 if 'fx' in m else 0), 19.4), (-7.4, y-(.02 if 'fx' in m else 0), 19.4)]
            if w: yield ('models/items/pda/'+m, *q)
VDISC = [((-9.4, -1.2, 0), (10.6, .9, 20.9))]
