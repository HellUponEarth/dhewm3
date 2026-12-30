# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Things that stand or hang in most levels: valve heads, caged lamp, health station, air cleaner, waste press, duct hood, emergency
lamps. Things on a wall hang at y = 0 and face -y, like the game's; ceiling things hang down from z = 0."""
from kit import *
from office import rr, X, Y, Z
from washroom import disc, screws, tube
from supplies import soft
from airlock import bolt

F = lambda q, y0, y1, m, e=.12, s=2, tp=0: (lambda o: bevel(o, e, s, 30) if e else o)(loft('f', [[(x, y, z) for x, z in (inset(q, tp) if tp and y == y1 else q)] for y in (y0, y1)], m))   # plate facing -y: y0 the back
H = lambda q, z0, z1, m, e=.12, s=2, tp=0: (lambda o: bevel(o, e, s, 30) if e else o)(loft('h', [[(x, y, z) for x, y in (inset(q, tp) if tp and z == z1 else q)] for z in (z0, z1)], m))   # level plate
W = lambda q, x0, x1, m, e=.12, s=2, tp=0: (lambda o: bevel(o, e, s, 28) if e else o)(plate('w', q, x0, x1, m, tp))   # side view (y, z) drawn out along x
def turned(prof, m, n=48, c=(0, 0)): return loft('turned', [[(c[0]+r*math.cos(2*math.pi*i/n), c[1]+r*math.sin(2*math.pi*i/n), z) for i in range(n)] for r, z in prof], m)
def ring(r0, r1, z0, z1, m, e=.1, n=48): o = turned([(r1, z0), (r1, z1)], m, n); cut(o, turned([(r0, z0-1), (r0, z1+1)], m, n)); return bevel(o, e, 2, 30)
def round_(n, a0=0): return [a0+2*math.pi*i/n for i in range(n)]
def at(a, r, z): return (r*math.cos(a), r*math.sin(a), z)
def around(a, objs):
    """parts drawn on the side facing -y, turned to angle a round the z axis"""
    return moved(objs, Matrix.Rotation(a, 4, 'Z'))

def valve_small():
    """14 x 14 x 20 valve head: ribbed foot, drum with a clamp band, inspection cover and bolted cap"""
    P = [bevel(turned([(5.2, 0), (5.2, 3.3)], 'frame'), .2, 2), bevel(turned([(5.3, 3.0), (6.9, 5.0), (7.0, 5.6)], 'frame'), .1, 1)]
    P += [bevel(turned([(5.7, z), (5.7, z+.55)], 'steel'), .12, 2) for z in (.5, 1.6)]+[around(a, [F(rr(-.35, 0, .35, 3.6, .1), -4.9, -6.0, 'frame', .08, 1)]) for a in round_(8, .39)]
    d = turned([(6.85, 5.4), (6.85, 14.6)], 'paint'); cut(d, *around(0, [F(rr(-2.5, 6.6, 2.5, 13.4, .7), -6.0, -9, 'dark', 0)])); P.append(bevel(d, .18, 2, 30))
    P += [F(rr(-2.25, 6.85, 2.25, 13.15, .5), -5.6, -6.35, 'paint', .14, 2), F(rr(-1.5, 11.6, 1.5, 12.6, .15), -6.2, -6.45, 'lamp', .03, 1), F(rr(-.9, 7.5, .9, 10.7, .35), -6.2, -6.5, 'dark', .08, 2), bevel(cyl('hinge', (-2.4, -6.35, 7.4), Z, .3, 5.2, 14, 'steel'), .05, 1)]+screws([(x, -6.35, z) for x in (-1.75, 1.75) for z in (7.4, 11.1)], (0, -1, 0), .2)
    P += [disc((0, -6.45, 9.1), (0, -1, 0), .62, .4, 'steel', .1, 20), W(rr(-7.15, 8.95, -6.6, 9.25, .08), -.95, .95, 'steel', .06, 1)]
    P += [ring(6.7, 7.25, 14.5, 15.9, 'steel', .14), around(2.2, [F(rr(-.9, 14.3, .9, 16.1, .2), -6.9, -7.9, 'frame', .12), bevel(cyl('b', (-1.4, -7.5, 15.2), X, .28, 2.8, 12, 'steel'), .05, 1)])]
    P += [bevel(turned([(6.85, 15.9), (6.85, 17.4), (5.75, 19.2), (5.2, 19.6)], 'paint'), .14, 2, 20), disc((0, 0, 19.5), Z, 3.7, .3, 'frame', .12, 40)]+[bolt((*at(a, 4.45, 0)[:2], 19.45), Z, .36, .3) for a in round_(8, .2)]+[disc((0, 0, 19.7), Z, 1.2, .5, 'steel', .14, 6)]
    P += [bevel(loft('vane', [[at(a-w, r, z) for r, z in ((6.6, 16.3), (7.15, 16.3), (7.15, 17.2), (6.6, 17.9))] for w in (.05, -.05)], 'frame'), .06, 1) for a in round_(12, .1)]
    for a in (math.pi*.62, math.pi*1.5): P += around(a, [F(rr(-.7, 6.2, .7, 13.6, .3), -6.6, -7.2, 'frame', .12)]+screws([(0, -7.2, z) for z in (7, 9.9, 12.8)], (0, -1, 0), .24))
    P += [tube('lead', [at(4.0, 5.9, 5.8), at(4.0, 7.35, 6.6), at(4.0, 7.35, 10), at(4.05, 7.35, 13.6), at(4.1, 6.4, 16.8)], .26, 'rubber', .4, 10)]+[around(4.0+math.pi/2, [F(rr(-.5, z, .5, z+.5, .1), -6.7, -7.65, 'steel', .06, 1)]) for z in (7.5, 11.6)]
    return join('tecknob2', P)

def valve_big():
    """29 x 28 x 32 valve housing: split shell, two feet with bolts, clamp ring round the cap"""
    P = [bevel(turned([(13.4, 0), (13.4, 1.0), (13.0, 1.0), (13.0, 2.2), (13.6, 2.2), (13.7, 2.4), (13.7, 15.6)], 'paint', 72), .16, 2, 30), turned([(13.2, 15.4), (13.2, 16.6)], 'dark', 72), bevel(turned([(13.7, 16.4), (13.7, 26.4)], 'paint', 72), .16, 2, 30)]
    P += [bevel(turned([(13.7, 26.4), (14.0, 26.6), (14.0, 27.6), (13.4, 28.0), (11.6, 31.1), (11.1, 31.4)], 'frame', 72), .14, 2, 20)]
    P += [ring(9.2, 10.9, 31.0, 31.7, 'steel', .18, 72), disc((0, 0, 30.9), Z, 8.9, .5, 'frame', .2, 60), disc((0, 0, 31.2), Z, 3.2, .5, 'dark', .16, 40), disc((0, 0, 31.4), Z, 1.3, .55, 'steel', .16, 6)]+[bolt((*at(a, 10.05, 0)[:2], 31.65), Z, .5, .3) for a in round_(12, .1)]
    P += [bevel(loft('rib', [[(r*math.cos(a)-s*math.sin(a), r*math.sin(a)+s*math.cos(a), z) for r, z in ((3.0, 31.2), (8.4, 31.2), (8.4, 31.5), (3.0, 31.85))] for s in (-.3, .3)], 'frame'), .08, 1) for a in round_(8, .3)]
    # shoes left and right
    for s in (-1, 1):
        q = [(-6.1, .05), (6.1, .05), (6.1, 8.3), (5.4, 10.2), (-5.4, 10.2), (-6.1, 8.3)]; P.append(W(q, *sorted((s*9.5, s*14.5)), 'frame', .3, 3)); i = W(inset(q, 1.1), *sorted((s*14.2, s*14.75)), 'paint', .16, 2); P.append(i)
        P += [bolt((s*14.7, y, z), (s, 0, 0), .62, .4) for y in (-3.6, 3.6) for z in (2.6, 7.6)]+[W(rr(-1.6, 3.9, 1.6, 6.3, .3), *sorted((s*14.6, s*14.95)), 'dark', .1)]
    # bands and fittings on the shell
    P += [ring(13.4, 14.15, 12.0, 13.2, 'steel', .16, 72)]
    for k, a in enumerate((0, math.pi)):
        P += around(a, [F(rr(-3.1, 17.7, 3.1, 25.0, .6), -12.9, -14.1, 'frame', .16), F(rr(-2.3, 18.5, 2.3, 24.2, .4), -14.0, -14.35, 'dark', .1), F(rr(-1.9, 19.0, 1.9, 23.7, .3), -14.2, -14.55, 'paint', .1), F(rr(-.25, 19.9, .25, 22.8, .1), -14.5, -14.9, 'steel', .06, 1)]+screws([(x, -14.1, z) for x in (-2.7, 2.7) for z in (18.1, 24.6)], (0, -1, 0), .26))
        P += around(a, [F(rr(-1.0, 11.5, 1.0, 13.7, .25), -13.9, -15.0, 'frame', .14), bevel(cyl('b', (-1.7, -14.5, 12.6), X, .34, 3.4, 12, 'steel'), .06, 1), disc((0, -13.3, 5.6), (0, -1, 0), 2.2, .75, 'steel', .2, 36), W(rr(-14.4, 5.35, -13.9, 5.85, .05), -1.5, 1.5, 'dark', .04, 1)])
        for u in (-.58, .58): P += around(a+u, [F(rr(-2.3, 3.0, 2.3, 10.2, .4), -12.9, -13.95, 'lamp' if u*(1-2*k) > 0 else 'frame', .12)]+screws([(x, -13.95, z) for x in (-1.8, 1.8) for z in (3.6, 9.6)], (0, -1, 0), .24)+([F(rr(-1.6, 4.4+j*1.05, 1.6, 4.9+j*1.05, .1), -13.9, -14.05, 'dark', .04, 1) for j in range(5)] if u*(1-2*k) < 0 else []))
        for u in (-.95, .95): P += around(a+u, [F(rr(-.45, 17.3, .45, 25.6, .2), -13.3, -14.25, 'frame', .1)])
    P += [tube('lead', [at(.62, 13.2, 3), at(.62, 14.5, 4.2), at(.62, 14.4, 10), at(.62, 14.6, 16), at(.62, 14.4, 22), at(.66, 12.6, 29)], .38, 'rubber', .5, 12)]+[around(.62+math.pi/2, [F(rr(-.7, z, .7, z+.7, .15), -13.6, -14.9, 'steel', .08, 1)]) for z in (6.2, 15.3, 23)]
    return join('tecknob1', P)

def cage_lamp():
    """12 x 12 x 13 lamp under a ceiling: mounting plate, ribbed collar, glass and wire cage"""
    P = [H(rr(-5.8, -5.8, 5.8, 5.8, 1.0), -.55, -.02, 'frame', .12, 2), H(rr(-4.9, -4.9, 4.9, 4.9, .8), -.8, -.4, 'paint', .1, 2)]+[bolt((x, y, -.8), (0, 0, -1), .4, .28) for x in (-4.3, 4.3) for y in (-4.3, 4.3)]
    P += [bevel(turned([(3.9, -.6), (3.9, -1.3), (3.5, -1.6), (3.5, -2.7), (3.9, -2.9), (3.9, -3.5)], 'paint'), .1, 2, 25), ring(3.5, 4.1, -3.7, -3.2, 'steel', .1)]+[bevel(turned([(3.7, z), (3.7, z-.25)], 'frame'), .06, 1) for z in (-1.8, -2.3)]
    P.append(turned([(2.95, -3.4), (3.05, -4), (3.05, -9.2), (2.9, -10.2), (2.5, -11.0), (1.8, -11.6), (.9, -11.9), (.15, -11.95)], 'lamp', 40))
    prof = [(3.75, -3.4), (3.85, -4.4), (3.85, -9.0), (3.6, -10.5), (2.75, -11.7), (1.5, -12.35)]
    P += [tube('wire', [at(a, r, z) for r, z in prof], .2, 'steel', .5, 8) for a in round_(8)]+[ring(3.64, 4.06, z-.2, z+.2, 'steel', .08, 40) for z in (-6.0, -8.6)]+[ring(1.2, 1.7, -12.6, -12.2, 'steel', .1, 28)]
    P += [around(a, [F(rr(-.55, -4.4, .55, -3.0, .15), -3.5, -4.45, 'frame', .1), bolt((0, -4.4, -3.55), (0, -1, 0), .24, .2)]) for a in round_(4)]
    P += [tube('conduit', [(5.0, 0, -.9), (4.6, 0, -1.7), (3.5, 0, -2.1)], .45, 'rubber', .3, 12), disc((5.0, 0, -.5), (0, 0, -1), .8, .55, 'steel', .1, 6)]
    return join('cagelight', P)
def cage_flare(): yield ('textures/sfx/flare_cv', (-.2, -.2, -12.8), (.2, -.2, -12.8), (.2, .2, -12.8), (-.2, .2, -12.8), ((0, 0), (1, 0), (1, 1), (0, 1)))

HEALTH = [(-20.8, -30.2), (-20.8, -9.5), (-21.3, -7.8), (-22.4, -5.4), (-23.9, -3.0), (-25.2, -.6), (-25.9, 2.0), (-25.9, 4.8), (-25.3, 7.4), (-24.2, 9.8), (-22.7, 12.2), (-21.5, 14.2), (-20.9, 16.2), (-20.7, 18.2), (-20.7, 24.1)]
def health():
    """36 x 26 x 54 health station: enamelled housing with a bulging head, screen in a deep hood, turning locks on both sides"""
    P = []; body = [(0, 24.1), (0, -30.2)]+HEALTH; back = [(y+5.0, z) for y, z in HEALTH]
    clip = lambda d, y0, y1: F(rr(-15.8+d, -30.2+d, 15.8-d, 24.1-d, 2.6, 6), y0, y1, 'paint', 0)
    # rear half, sealing groove that follows the front, front half
    for q, d, m, e in (([(0, 24.1), (0, -30.2)]+back, 0, 'paint', .3), ([(-9, 24.1), (-9, -30.2)]+[(y+4, z) for y, z in HEALTH], .55, 'rubber', .05), ([(y+4.1, z) for y, z in HEALTH[::-1]]+HEALTH, 0, 'paint', .3)):
        o = W(q, -15.8+d, 15.8-d, m, 0); cut(o, clip(d, 2, -40), op='INTERSECT')
        if e == .3 and m == 'paint' and q[0] != (0, 24.1): cut(o, F(rr(-12.0, -23.6, 12.0, -3.2, 1.6, 5), -10, -40, 'dark', 0))
        elif q[0] == (0, 24.1): cut(o, F(rr(-12.0, -23.6, 12.0, -3.2, 1.6, 5), -14.5, -40, 'dark', 0))
        else: cut(o, F(rr(-12.0, -23.6, 12.0, -3.2, 1.6, 5), -10, -40, 'dark', 0))
        P.append(bevel(o, e, 3 if e > .1 else 1, 24))
    # hood round the screen
    h = F(rr(-12.6, -24.1, 12.6, -2.8, 2.0, 5), -14, -22.1, 'dark', 0); cut(h, F(rr(-10.9, -22.7, 10.9, -4.2, 1.2, 5), -10, -40, 'dark', 0)); cut(h, W([(-21.6, -40), (-21.6, -8), (-24, -4), (-24, 0), (-40, 0), (-40, -40)], -20, 20, 'dark', 0)); P.append(bevel(h, .22, 3, 30))
    b = F(rr(-11.2, -23.0, 11.2, -4.0, 1.2, 4), -17, -20.45, 'frame', 0); cut(b, F(rr(-9.7, -21.8, 9.7, -5.0, .5, 3), -10, -40, 'frame', 0)); P += [bevel(b, .14, 2, 30), F(rr(-10.4, -22.4, 10.4, -4.4, .5), -15, -19.4, 'screen', 0)]
    P += [F(rr(-9.4, -23.4, 9.4, -22.9, .15), -20.5, -21.3, 'steel', .08, 1)]
    P += [F(rr(x-1.1, -3.0, x+1.1, -1.9, .3), -22.5, -25.0, 'frame', .15) for x in (-7.6, 7.6)]
    # raised sign that follows the bulge
    front = lambda z: next(a[0]+(b[0]-a[0])*(z-a[1])/(b[1]-a[1]) for a, b in zip(HEALTH, HEALTH[1:]) if a[1] <= z <= b[1])
    def band(z0, z1, x0, x1, m, d, n=10): zs = [z0+(z1-z0)*i/n for i in range(n+1)]; return bevel(W([(front(z)+.5, z) for z in zs]+[(front(z)-d, z) for z in zs[::-1]], x0, x1, m, 0), .06, 2, 40)
    P += [band(1.4, 11.8, -13.6, 13.6, 'lamp', .35), band(-1.6, 1.2, -13.6, 13.6, 'accent', .35)]
    P += [disc((0, -20.4, 20.6), (0, -1, 0), 1.7, .75, 'dark', .16, 32), disc((0, -21.0, 20.6), (0, -1, 0), 1.15, .35, 'steel', .1, 28), disc((0, -21.2, 20.6), (0, -1, 0), .7, .42, 'accent', .16, 24)]
    for s in (-1, 1):
        o = F(rr(s*9.8-1.9, 15.2, s*9.8+1.9, 18.9, .5), -20.4, -21.5, 'frame', 0); cut(o, F(rr(s*9.8-1.3, 15.7, s*9.8+1.3, 18.4, .3), -21, -30, 'dark', 0)); P += [bevel(o, .12, 2, 30), W([(-20.9, 16.1), (-22.0, 16.4), (-22.0, 16.9), (-20.9, 17.1)], s*9.8-1.2, s*9.8+1.2, 'steel', .08)]
        P += [bolt((s*13.6, -20.7, 22.0), (0, -1, 0), .5, .3, 'steel', 'socket'), bolt((s*13.6, -20.8, -28.0), (0, -1, 0), .5, .3, 'steel', 'socket')]
        # turning lock in a dished ring, with a grip across
        a = (s, 0, 0); c = lambda x: (s*x, -13.1, 3.8); r = cyl('lock', c(15.2), a, 7.2, 1.5, 64, 'frame'); cut(r, cyl('c', c(16.2), a, 6.0, 3, 64, 'frame')); P += [bevel(r, .22, 3, 30), disc(c(15.4), a, 5.7, 1.5, 'frame', .25, 56), W([(-18.2, 3.2), (-8.0, 3.2), (-8.0, 4.4), (-18.2, 4.4)], *sorted((s*16.6, s*18.1)), 'frame', .25, 3, 0)]
        P += [W(rr(-14.0, z, -12.2, z+1.0, .2), *sorted((s*16.7, s*17.05)), 'dark', .06, 1) for z in (6.6, .2)]+[bolt((s*16.8, -13.1+4.9*math.cos(t), 3.8+4.9*math.sin(t)), a, .3, .2, 'steel', 'socket') for t in (.75, 2.39, 3.89, 5.53)]
        # rear shell: carrying slot, vent, plate with the maker's name, cable gland
        P += [W([(-10.6+k*1.7, 18.3-k*1.35) for k in (0, 1, 2, 3)]+[(-10.1+k*1.7, 18.95-k*1.35) for k in (3, 2, 1, 0)], *sorted((s*15.6, s*15.95)), 'dark', .04, 1), W(rr(-13.2, -26.6, -4.2, -14.0, .4), *sorted((s*15.6, s*16.0)), 'lamp', .06, 1), W(rr(-12.4, -16.2, -5.0, -14.6, .1), *sorted((s*15.9, s*16.1)), 'accent', .03, 1)]
        P += [disc((s*15.6, -8.8, -10.4), a, 1.4, .8, 'frame', .15, 24), disc((s*16.2, -8.8, -10.4), a, .8, .7, 'dark', .1, 20)]+[W(rr(-2.9, z, -1.6, z+3.0, .2), *sorted((s*15.6, s*16.2)), 'frame', .1) for z in (-22, 12)]+[bolt((s*15.8, -18.6, z), a, .34, .2, 'steel', 'socket') for z in (-26, -9.5, 19.5)]
    P += [bevel(cyl('port', (x, -9, -29.8), (0, 0, -1), 1.1, 1.2, 20, 'steel'), .12, 2) for x in (-6, 6)]+[H(rr(-9, -15, 9, -6, .8), 24.0, 24.5, 'frame', .14)]+[H(rr(-7.6, -13.8+k*1.5, 7.6, -13.2+k*1.5, .15), 24.4, 24.7, 'dark', .05, 1) for k in range(5)]
    return join('healthgui', P)
def health_screen(): yield ('textures/common/entitygui', (-9.75, -19.75, -21.9), (9.75, -19.75, -21.9), (9.75, -20.15, -4.9), (-9.75, -20.15, -4.9), ((0, 0), (1, 0), (1, 1), (0, 1)))

def cleaner():
    """54 x 62 x 118 air cleaner on the floor: round-backed base with an intake box in front, upper housing with filter drawers"""
    P = []; foot = [(-16.8, -30.5), (16.8, -30.5), (27, -14.5), (24.9, 14.8), (19.1, 23.6), (10.3, 29.4), (0, 31.4), (-10.3, 29.4), (-19.1, 23.6), (-24.9, 14.8), (-27, -14.5)]; q = soft(foot, 4, 6)
    # base
    P += [H(inset(q, 1.6), 0, 3.6, 'rubber', .2), H(inset(q, 1.0), 3.0, 5.2, 'dark', .2)]; b = H(q, 5.0, 31.5, 'paint', 0)
    for s in (-1, 1): cut(b, W(rr(-9, 11, 10, 27, 1.5), *sorted((s*24.2, s*40)), 'dark', 0))
    cut(b, F(rr(-14.2, 10.2, 14.2, 28, 1.6), -26, -50, 'dark', 0), F(rr(-14, 14, 14, 24, 1.2), 28.2, 50, 'dark', 0)); P.append(bevel(b, .5, 4, 30)); P += [H(inset(q, 1.0), 31.2, 33.2, 'dark', .15), H(inset(q, .2), 32.6, 35.0, 'frame', .35, 3)]
    # intake in front: sloped hood over a grille
    P += [W([(-20, 8), (-30.2, 8), (-32.6, 11), (-32.6, 12.6), (-30.4, 12.6)]+[(-20, 12.6)], -15, 15, 'frame', .3, 3), F(rr(-13.6, 12.8, 13.6, 27.6, 1.2), -26, -27.0, 'dark', .1)]
    P += [bevel(W([(-27, z), (-30.0, z-1.5), (-30.2, z-1.1), (-27, z+.5)], -13.4, 13.4, 'steel', 0), .06, 1) for z in (14.6, 16.9, 19.2, 21.5, 23.8, 26.1)]+[F(rr(x-.4, 12.6, x+.4, 27.8, .1), -27, -30.4, 'frame', .08, 1) for x in (-6.7, 0, 6.7)]
    P += [bolt((x, -30.5, z), (0, -1, 0), .5, .35) for x in (-15.4, 15.4) for z in (7.0, 18.5, 29.8)]
    # side hatches of the base with a round filter lid
    for s in (-1, 1):
        a = (s, 0, 0); P += [W(rr(-8.4, 11.6, 9.4, 26.4, 1.2), *sorted((s*23.6, s*25.0)), 'frame', .2), disc((s*24.8, .5, 19), a, 5.8, .9, 'steel', .25, 48), disc((s*25.5, .5, 19), a, 4.6, .7, 'dark', .2, 48), W(rr(-3.6, 18.2, 4.6, 19.8, .5), *sorted((s*25.9, s*27.0)), 'steel', .2, 3)]+[bolt((s*24.9, y, z), a, .42, .3) for y in (-7.2, 8.2) for z in (12.9, 25.1)]
    # back of the base: vent between two clamps
    P += [F(rr(-13.6, 14.4, 13.6, 23.6, 1.0), 27.4, 28.6, 'dark', .1)]+[W([(28.2, z), (30.6, z-1.2), (30.8, z-.8), (28.2, z+.5)], -13.2, 13.2, 'frame', .06, 1) for z in (16.2, 18.2, 20.2, 22.2)]+[F(rr(x-1.2, 13.6, x+1.2, 24.4, .4), 31.4-abs(x)*.12, 28, 'steel', .2) for x in (-8, 8)]
    # neck: recessed column with bellows, and struts that carry the housing
    n = soft([(-17.5, -13), (17.5, -13), (21, -9.5), (21, 13.5), (13, 24), (-13, 24), (-21, 13.5), (-21, -9.5)], 3, 5); P.append(H(inset(n, 1.6), 34, 50, 'rubber', 0))
    P += [H(inset(n, .5), z, z+1.3, 'rubber', .45, 3) for z in (35.6, 38.4, 41.2, 44.0, 46.8)]
    for s in (-1, 1): P += [bevel(cyl('strut', (s*x, y, 34.4), Z, 1.5, 15, 24, 'steel'), .1, 1) for x, y in ((21.6, -11.6), (22.4, 11.8))]+[bevel(cyl('nut', (s*x, y, z), Z, 2.2, 1.6, 6, 'frame'), .2, 2) for x, y in ((21.6, -11.6), (22.4, 11.8)) for z in (34.8, 47.2)]
    # upper housing: side view cut to its plan
    top = [(-14.2, 49), (-24.8, 71.2), (-24.8, 97.8), (-4.6, 115.6), (-1, 117.7), (14.5, 117.7), (27.6, 114.4), (29.8, 112.4), (29.8, 49)]; plan = soft([(-18.5, -40), (18.5, -40), (22.6, -21), (22.6, 14.5), (14.8, 27.6), (11.7, 29.8), (-11.7, 29.8), (-14.8, 27.6), (-22.6, 14.5), (-22.6, -21)], 1.6, 4)
    u = W(top, -30, 30, 'paint', 0); cut(u, H(plan, 40, 130, 'paint', 0), op='INTERSECT'); cut(u, F(rr(-8.4, 55.5, 8.4, 94.5, 1.0), 27.2, 50, 'dark', 0), *[W(rr(16.4, 56, 21.0, 108, 1.0), *sorted((s*19.4, s*40)), 'dark', 0) for s in (-1, 1)]); P.append(bevel(u, .5, 4, 24))
    # front: cover plate with the warning, status lamp and handle rail
    P += [F(rr(-11.6, 73.5, 11.6, 95.6, 1.4), -24.2, -25.7, 'frame', .25, 3), F(rr(-9.6, 75.4, 9.6, 93.6, .8), -25.5, -26.0, 'dark', .1), F(rr(-5.6, 78.0, 5.6, 91.0, .3), -25.9, -26.2, 'paint', .05, 1)]+screws([(x, -25.8, z) for x in (-10.6, 10.6) for z in (74.6, 94.5)], (0, -1, 0), .45)
    P += [F([(-4.6, z), (-2.2, z), (4.6, z+5.2), (4.6, z+7.2), (2.2, z+7.2), (-4.6, z+2.0)], -26.1, -26.32, 'lamp', .03, 1) for z in (78.8, 83.0)]
    n = Vector((0, -17.8, 20.2)).normalized(); up = Vector((0, 20.2, 17.8)).normalized(); c = Vector((0, -14.7, 106.7)); fr = Matrix((Vector((1, 0, 0)), up, n)).transposed().to_4x4(); fr.translation = c
    P += moved([H(rr(-13.4, -9.6, 13.4, 10.4, 2.4, 5), -.4, 1.1, 'frame', .25, 3), H(rr(-11.6, -7.8, 11.6, 8.6, 1.4), 1.0, 1.4, 'paint', .1)]+[bolt((x, y, 1.1), Z, .55, .35) for x in (-12.4, 12.4) for y in (-8.4, 9.2)]+[H([(-2.4, -.8), (2.4, -.8), (0, 3.2)], 1.3, 1.7, 'accent', 0)]+[H(rr(-6.4, -5.0-k*1.0, 6.4, -4.6-k*1.0, .1), 1.3, 1.5, 'dark', .03, 1) for k in range(2)], fr)
    # sides: six-cornered access plate, gauge, sockets
    for s in (-1, 1):
        a = (s, 0, 0); X_ = lambda q, d0, d1, m, e=.12, k=2, tp=0: W(q, s*(22.6+d0), s*(22.6+d1), m, e, k, tp); q = [(-19.6, 74.8), (-19.6, 95.4), (-5.4, 109.0), (12.8, 109.0), (12.8, 57.6), (-9.4, 57.6)]
        P += [X_(inset(q, -.9), -.5, .35, 'dark', .1, 1), X_(q, 0, 1.3, 'frame', .3, 3)]; P += [bolt((s*23.8, y, z), a, .7, .45) for y, z in ((10.4, 106.2), (10.4, 83), (10.4, 60.4), (-7.6, 60.4), (-17.2, 76), (-17.2, 94.4), (-4.6, 106.2))]
        P += [X_(rr(-6.4, 85.6, 2.6, 95.2, .6), 1.2, 1.7, 'paint', .1), X_(rr(-5.2, 90.6, 1.4, 93.8, .3), 1.6, 1.85, 'lamp', .04, 1)]+[X_(rr(-5.2, 86.6+k*1.2, 1.4, 87.1+k*1.2, .1), 1.6, 1.8, 'dark', .03, 1) for k in range(3)]
        P += [disc((s*23.7, -4, 70.2), a, 5.0, .9, 'steel', .25, 48), disc((s*24.4, -4, 70.2), a, 3.9, .6, 'dark', .15, 40), disc((s*24.8, -4, 70.2), a, 1.1, .5, 'steel', .15, 6)]+[bevel(cyl('n', (s*24.5, -4+3*math.cos(t), 70.2+3*math.sin(t)), a, .3, .6, 10, 'steel'), .05, 1) for t in round_(6)]
        # filter shaft beside the plate: two cassettes with a latch
        for z0, z1 in ((57, 71), (73, 91), (93, 107)): P += [X_(rr(16.9, z0, 20.5, z1, .5), -2.6, -.6, 'frame', .18), X_(rr(17.7, z1-4.2, 19.7, z1-2.4, .3), -.8, .1, 'steel', .1)]
        P += [tube('hose', [(s*17.0, 22.6, 34.6), (s*19.6, 23.4, 38), (s*22.6, 23.6, 47), (s*21.2, 22.6, 57)], 1.0, 'rubber', .5, 16, .22, 1.1), disc((s*17, 22.6, 34.6), Z, 1.7, 1.6, 'steel', .2, 24), disc((s*21.2, 22.6, 57), (0, 0, 1), 1.6, 2.6, 'steel', .2, 24)]
    # back: lamp triangle over three filter drawers
    P += [F(rr(-7.4, 104.6, 7.4, 108.4, .4), 29.4, 30.3, 'dark', .12), F(rr(-6.4, 105.4, 6.4, 107.6, .3), 30.1, 30.5, 'lamp', .05, 1)]
    P += [F(soft([(-5.0, 96.0), (5.0, 96.0), (1.8, 103.4), (-1.8, 103.4)], .8, 3), 29.4, 30.6, 'dark', .15), F(soft([(-3.9, 96.8), (3.9, 96.8), (1.3, 102.6), (-1.3, 102.6)], .6, 3), 30.3, 30.95, 'accent', .15)]
    for z in (57, 69.8, 82.6): P += [F(rr(-7.8, z, 7.8, z+11.4, .7), 26, 29.7, 'frame', .22, 3), F(rr(-3.6, z+4.0, 3.6, z+7.0, .4), 29.4, 30.0, 'dark', .1), F(rr(-2.6, z+4.8, 2.6, z+6.2, .25), 29.8, 30.8, 'steel', .15)]+[F(rr(x-.9, z+1.4, x+.9, z+10, .3), 29.4, 30.2, 'dark', .1) for x in (-6, 6)]
    P += [H(rr(-13, 0, 13, 12.4, 1.4), 117.4, 118.2, 'frame', .2)]+[H(rr(-11.4, 1.4+k*2.1, 11.4, 2.3+k*2.1, .2), 118.0, 118.4, 'dark', .06, 1) for k in range(5)]
    return join('inhaler', P)

def hood():
    """55 x 37 x 60 air duct mouth on a wall: folded sheet with a rolled lip, blades and mesh inside"""
    R = [(19, 0, -29.7), (27.3, 0, -21.8), (26.8, 0, 14.9), (17.3, 0, 30.1)]; M = [(12.6, -20.6, -30.1), (24.7, -22.6, -25.1), (25.3, -32.8, -6.7), (17.1, -36.8, -1.9)]
    ring_ = lambda q: [Vector(p) for p in q]+[Vector((-x, y, z)) for x, y, z in q[::-1]]; A, B = ring_(R), ring_(M); mid = lambda r: sum(r, Vector())/len(r); small = lambda r, k: [mid(r)+(p-mid(r))*k for p in r]; mix = lambda t: [a.lerp(b, t) for a, b in zip(A, B)]
    nm = (B[1]-B[-1]).cross(B[3]-B[0]).normalized(); nm = nm if nm.y < 0 else -nm; off = lambda r, d: [p+nm*d for p in r]
    P = [bevel(loft('sheet', [small(A, .95), small(B, .93), B, A], 'paint', False), .35, 3, 20)]
    P.append(bevel(loft('lip', [off(small(B, .90), -.8), off(small(B, .90), .7), off(small(B, 1.05), .7), off(small(B, 1.05), -.8), off(small(B, .90), -.8)], 'frame', False), .22, 3, 30))
    P.append(bevel(loft('flange', [[p+Vector((0, y, 0)) for p in small(A, k)] for y, k in ((0, .93), (-1.1, .93), (-1.1, 1.055), (0, 1.055))], 'frame', False), .2, 2, 30))
    P += [bevel(loft('rib', [small(mix(t), .99), small(mix(t), 1.02), small(mix(t+.03), 1.02), small(mix(t+.03), .99)], 'frame', False), .1, 2, 30) for t in (.36, .68)]
    # inside: dark duct, blades, mesh behind them
    D = small(mix(.55), .93); P.append(loft('back', [[p+Vector((0, .4, 0)) for p in D], D], 'dark')); c = mid(B); u = Vector((1, 0, 0)); v = nm.cross(u).normalized(); v = v if v.z > 0 else -v
    fr = Matrix((u, v, nm)).transposed().to_4x4(); fr.translation = c; L = []
    for k in range(-4, 5):
        y = k*3.0; w = 22.6 if abs(k) < 3 else 20.6 if abs(k) == 3 else 15.6; L.append(bevel(loft('blade', [[(x, y+a, z) for a, z in ((-1.3, -4.6), (-1.1, -4.8), (1.2, -.9), (1.0, -.7))] for x in (-w, w)], 'steel'), .07, 1))
    L += [H(rr(x-.45, -13, x+.45, 13, .1), -5.2, -.4, 'frame', .1) for x in (-10.6, 10.6)]; P += moved(L, fr)
    # bolts through the lip and the flange, name plate, patch, cable
    for r, d, a in ((small(B, .975), .7, nm), ([p+Vector((0, -1.1, 0)) for p in small(A, .99)], 0, Vector((0, -1, 0)))):
        n = len(r); d = Vector() if d == 0 else nm*d
        for i in range(n):
            e = r[(i+1) % n]-r[i]; k = max(1, round(e.length/9)); P += [bolt(r[i]+e*(j+.5)/k+d, a, .55, .35) for j in range(k)]
    t0, t1 = B[3], A[3]; un = (t1-t0).cross(Vector((1, 0, 0))).normalized(); un = un if un.z > 0 else -un; w = (t1-t0).normalized(); fr = Matrix((Vector((-1, 0, 0)), -w, un)).transposed().to_4x4()
    if fr.determinant() < 0: fr = Matrix((Vector((1, 0, 0)), w, un)).transposed().to_4x4()
    fr.translation = t0.lerp(t1, .5)-Vector((t0.x+t1.x, 0, 0))/2; P += moved([H(rr(-8.5, -5, 8.5, 5, .8), -.3, .6, 'frame', .15)]+[H(rr(-7, -3.6+k*2.2, 7, -2.4+k*2.2, .4), .5, .75, 'dark', .06, 1) for k in range(4)]+screws([(x, y, .6) for x in (-7.8, 7.8) for y in (-4.4, 4.4)], Z, .35), fr)
    for s in (-1, 1):
        a, b = [(p[1]+p[2])/2 for p in (A, B)]; c = a.lerp(b, .45); c.x *= s; e = (A[2]-A[1]).cross(B[1]-A[1]).normalized(); e = e if e.x > 0 else -e; e = Vector((e.x*s, e.y, e.z)); P += [disc(c-e*.4, e, 4.4, 1.0, 'frame', .2, 40), disc(c+e*.4, e, 3.2, .5, 'dark', .1, 36)]+[bolt(c+e*.6+(Vector((0, math.cos(t), math.sin(t)))*3.8), e, .35, .25) for t in round_(6)]
    return join('vent', P)

HEAD = [(-.1, 30.7), (-17.4, 30.7), (-33.0, 5.8), (-39.6, 5.4), (-39.8, -5.0), (-36.2, -5.6), (-24.6, -9.8), (-17.8, -10.2), (-11.0, -10.0), (-5.6, -14.0), (-.1, -16.5)]
JAW = [(-39.7, -5.8), (-39.5, -18.4), (-22.4, -30.2), (-14.8, -30.6), (-8.6, -23.4), (-9.4, -14.0), (-14.5, -11.2), (-19.4, -12.4), (-24.6, -10.4), (-36.4, -6.2)]
def press(turn=0):
    """27 x 40 x 62 waste press on a wall. turn opens the jaw round its pin, in degrees"""
    P = [W(HEAD, -11.2, 11.2, 'paint', .45, 3)]; j = [W(JAW, -11.3, 11.3, 'paint', .4, 3)]
    cut(j[0], W([(-37.8, -2), (-37.6, -17.2), (-22, -28), (-18, -28), (-17, -2)], -9.7, 9.7, 'dark', 0))
    # cheeks: sunken frame, thick plate, bolts
    for s in (-1, 1):
        a = (s, 0, 0); S = lambda q, d0, d1, m, e=.12, k=2, tp=0: W(q, s*d0, s*d1, m, e, k, tp)
        o = S([(-3.2, 26.6), (-15.2, 26.6), (-31.8, 5.2), (-31.8, -1.2), (-23.6, -8.8), (-3.2, -8.8)], 11.0, 12.2, 'frame', .25, 3); q = [(-4.6, 23.6), (-13.8, 23.6), (-29.2, 4.4), (-28.9, .2), (-22.4, -5.6), (-4.6, -5.6)]
        P += [o, S(inset(q, -.6), 12.0, 12.45, 'dark', .08, 1), S(q, 12.0, 13.6, 'paint', .4, 3), S([(-8.2, 17.8), (-13.0, 17.8), (-22.4, 5.4), (-8.2, 5.4)], 13.4, 13.9, 'frame', .14)]+[bolt((s*13.6, y, z), a, .55, .35) for y, z in ((-6, 22), (-13.2, 22), (-27.4, 4.2), (-27.2, 1), (-21.8, -4.2), (-6, -4.2))]
        P += [S(rr(-18.6, -3.4, -7.0, 2.6, .5), 13.4, 13.95, 'dark', .1)]+[S(rr(-17.8, -2.6+k*1.3, -7.8, -2.0+k*1.3, .15), 13.8, 14.05, 'steel', .05, 1) for k in range(4)]
        # pin that the jaw turns on, and its piston
        P += [disc((s*10.8, -14.5, -16.4), a, 5.0, 1.8, 'frame', .3, 48), disc((s*12.4, -14.5, -16.4), a, 3.6, .8, 'steel', .22, 40), disc((s*13.0, -14.5, -16.4), a, 1.5, .5, 'dark', .1, 6)]+[bolt((s*12.5, -14.5+4.3*math.cos(t), -16.4+4.3*math.sin(t)), a, .32, .22) for t in round_(8, .3)]
        j += [S([(-36.6, -9.0), (-36.4, -17.0), (-23.6, -26.0), (-20.6, -26.0), (-20.6, -14.2), (-25.4, -12.2)], 11.0, 11.8, 'frame', .2)]+[bolt((s*11.7, y, z), a, .45, .3) for y, z in ((-35, -10.4), (-34.8, -16.2), (-23.4, -24.4), (-22, -14.8))]
    # front: button field on the slope, slot with a flap, buffer lip
    m = Vector((0, -30.6+5.4, 17.8)); n = Vector((0, -24.9, 15.6)).normalized(); fr = Matrix((Vector((1, 0, 0)), Vector((0, 15.6, 24.9)).normalized(), n)).transposed().to_4x4(); fr.translation = m
    P += moved([H(rr(-7.6, -8.0, 7.6, 8.6, 1.4, 5), -.4, .9, 'frame', .25, 3), H(rr(-6.4, -6.8, 6.4, 7.4, .8), .8, 1.1, 'dark', .06, 1), H(rr(-5.4, 1.6, 5.4, 6.6, .4), 1.0, 1.3, 'lamp', .04, 1)]+[H(rr(x-1.3, y-1.0, x+1.3, y+1.0, .3), 1.0, 1.6, c, .12) for y in (-1.0, -4.4) for x, c in ((-3.8, 'frame'), (0, 'frame'), (3.8, 'accent' if y < -2 else 'frame'))]+[bolt((x, y, .9), Z, .4, .25) for x in (-7.0, 7.0) for y in (-7.3, 7.9)], fr)
    P += [F(rr(-8.6, -2.6, 8.6, 3.4, .7), -39.2, -40.1, 'frame', .2, 3), F(rr(-7.2, -.8, 7.2, 1.8, .4), -39.9, -40.3, 'dark', .06, 1), F(rr(-7.0, .3, 7.0, 1.6, .3), -40.1, -40.6, 'steel', .12), H([(-10.6, -38.6), (10.6, -38.6), (10.6, -21), (-10.6, -21)], -6.6, -5.0, 'rubber', .2)]
    P += [bolt((x, -8.8, 30.7), Z, .6, .4) for x in (-8, 8)]+[H(rr(-5, -14.8, 5, -3, .8), 30.5, 31.2, 'frame', .15)]+[tube('pipe', [(x, -7, 30.8), (x, -7, 33.0), (x, -4, 34.2), (x, -.2, 34.2)], .9, 'steel', .5, 18) for x in (-2.6, 2.6)]
    j += [H([(-10.8, -39.4), (10.8, -39.4), (10.8, -36.8), (-10.8, -36.8)], -7.2, -5.9, 'steel', .15), F(rr(-6.4, -15.6, 6.4, -10.6, .6), -39.0, -40.0, 'frame', .2), F(rr(-5.2, -13.6, 5.2, -11.8, .5), -39.8, -40.5, 'steel', .15)]+[W([(-37.9, -7.6), (-36.6, -7.6), (-36.6, -11)], x-.5, x+.5, 'steel', .08, 1) for x in range(-8, 9, 2)]
    j += [W([(-33.6, -23.3), (-32.9, -24.4), (-24.6, -30.2), (-23.4, -30.4), (-23.0, -29.4)], x-1.1, x+1.1, 'frame', .2) for x in (-6.5, 6.5)]
    if turn: c = Vector((0, -14.5, -16.4)); j = moved(j, Matrix.Translation(c) @ Matrix.Rotation(math.radians(turn), 4, 'X') @ Matrix.Translation(-c))
    # throat behind the jaw, piston rods
    P += [H(rr(-9.4, -21, 9.4, -9.8, 1.2), -16.5, -9.4, 'dark', .1)]+[bevel(cyl('rod', (x, -7.4, -9.5), (0, -.35 if not turn else .1, -1), .8, 7.5, 20, 'steel'), .08, 1) for x in (-7.4, 7.4)]
    return join('binplug', P+j)
def press_open(): return press(36.4)

def twin_lamp():
    """18 x 9.5 x 17 emergency light: battery case on a wall with two turning lamp heads"""
    b = F(rr(-6.2, -6.6, 6.2, 3.0, .7, 5), 3.6, -2.4, 'paint', 0); P = [bevel(b, .22, 3, 30)]; c = F(rr(-5.9, -6.3, 5.9, 2.7, .6, 5), -2.2, -3.15, 'paint', 0); cut(c, F(rr(-5.0, -4.6, .4, -2.5, .3), -2.75, -5, 'dark', 0)); P.append(bevel(c, .2, 3, 30))
    P += [F(rr(-5.9, -6.35, 5.9, 2.75, .6), -2.2, -2.5, 'rubber', .03, 1), F(rr(-4.7, -4.3, .1, -2.8, .2), -2.6, -2.95, 'dark', .06, 1), disc((2.4, -3.0, -3.5), (0, -1, 0), .55, .4, 'steel', .1, 20), disc((2.4, -3.35, -3.5), (0, -1, 0), .32, .22, 'accent', .06, 16), disc((4.3, -3.05, -3.5), (0, -1, 0), .3, .2, 'lamp', .05, 14)]
    P += [F(rr(-4.6, 1.4-k*.75, 4.6, 1.75-k*.75, .12), -3.05, -3.3, 'dark', .05, 1) for k in range(4)]+screws([(x, -3.15, z) for x in (-5.4, 5.4) for z in (-5.8, 2.2)], (0, -1, 0), .2)+[W(rr(-1.8, z, 2.6, z+.35, .1), *sorted((s*6.0, s*6.35)), 'dark', .04, 1) for s in (-1, 1) for z in (-4.6, -3.7, -2.8)]
    for s in (-1, 1):
        a = Vector((s*1.9, 1.2, 9.2)); b = Vector((s*6.55, -3.75, 6.4)); d = (b-a).normalized(); L = (b-a).length; q = d.to_track_quat('Z', 'Y').to_matrix().to_4x4(); q.translation = a
        P += [disc((s*2.6, .5, 2.9), Z, 1.2, .5, 'frame', .12, 24), bevel(cyl('post', (s*2.6, .5, 3.2), Z, .45, 3.3, 16, 'steel'), .05, 1), W(rr(-.2, 5.9, 1.2, 8.6, .35), *sorted((s*2.25, s*2.95)), 'frame', .1)]
        o = turned([(1.35, -.6), (1.75, 0), (2.25, 2.4), (3.05, 5.6), (3.15, 6.4), (3.15, 7.55)], 'paint', 40); cut(o, turned([(1.0, 5.4), (2.75, 7.0), (2.8, 9)], 'dark', 40)); h = [bevel(o, .1, 2, 22), ring(2.7, 3.35, 7.0, 7.75, 'rubber', .14, 40)]
        h += [bevel(turned([(r, z), (r, z+.22)], 'paint', 40), .05, 1) for r, z in ((2.1, .7), (2.25, 1.4), (2.45, 2.1))]+[disc((0, 0, -1.0), Z, .7, .5, 'rubber', .12, 16), disc((0, 0, 5.8), Z, .62, .7, 'steel', .2, 16)]
        h += [turned([(2.74, 7.2), (2.0, 6.6), (1.1, 6.1), (.5, 6.0)], 'lamp', 40)]
        P += moved(h, q)+[tube('lead', [(s*2.0, 2.4, 2.8), (s*2.1, 2.9, 4.6), (s*1.6, 2.6, 7.2), (s*1.35, 1.75, 9.5)], .2, 'rubber', .3, 10)]
    return join('emerlight', P)
