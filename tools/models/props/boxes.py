# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Things that Doom 3 only paints on flat walls: electrical boxes and the ceiling light. They are wall panels: x points out of the wall, y runs along the picture, z up, and the rim at x = 0 fills the picture exactly."""
from kit import *
from office import X, Y, Z
from furniture import bent
from supplies import soft
from underground import on, keyhole
from washroom import disc, screws
F = on('+x')

def rim(w, h, m, d):
    """pressed steel edge that covers the picture's border and turns into the box behind it"""
    f = loft('rim', [[(x, y, z) for y, z in inset(rect(0, 0, w, h), i)] for x, i in ((-.6, 0), (0, 0), (d, .18), (d, m), (-.4, m+.1), (-.6, m+.1))][:3], 'frame')
    cut(f, F(rect(m, m, w-m, h-m, .5), d-.25, d+2, 'dark', 0, 0)); return bevel(f, .08, 2)

def hinge(y, z, h=2.6, o=0):
    """lift-off hinge with its two leaves"""
    return [F(rect(y-.75, z-h/2, y+.75, z+h/2, .15), .3-o, .62-o, 'steel', .05, .05, 1), disc((.72-o, y, z-h/2-.15), Z, .3, h+.3, 'steel', .06, 16)]+screws([(.62-o, y+s*.5, z+k*h*.32) for s in (-1, 1) for k in (-1, 1)], X, .14)

def label(q, d, mat='lamp'): return F(q, d-.05, d+.06, mat, 0, .02, 1)

def switch_box():
    """28 x 52 motor starter: two breakers, pilot lamp, main switch with a long lever, maker's plate"""
    P = [rim(28, 52, .9, .2)]; d = .45   # kept thin: the maps put a curved glow picture less than a unit in front of the pilot lamp
    door = F(rect(1.15, 1.1, 26.85, 50.9, .5), -.3, d, 'paint', .12, .2, 3)
    breakers = ((2.5, 37.4), (2.5, 29.4)); cut(door, *[F(rect(y-.1, z-.1, y+5.1, z+6.9, .2), .1, 2, 'dark', 0, 0) for y, z in breakers], F(rect(4, 11.8, 24, 12.0), .3, 2, 'dark', 0, 0), *[F(rr_(5, 14.2+k*1.5, 23, 14.9+k*1.5), .05, 2, 'dark', 0, 0) for k in range(6)])
    P.append(door)
    for y, z in breakers:
        P += [F(rect(y, z, y+5, z+6.8, .25), .0, 1.15, 'dark', .1, .12, 2), F(rect(y+.5, z+2.0, y+4.5, z+5.0, .2), 1.0, 1.5, 'dark', .12, .08, 2), F(rect(y+1.5, z+2.5, y+3.5, z+4.5, .15), 1.4, 1.56, 'steel', .05, .04, 1)]
        t = bevel(loft('toggle', [[(1.45, u, v) for u, v in rect(y+1.9, z+2.9, y+3.1, z+4.1, .15)], [(2.5, u, v+.7) for u, v in rect(y+2.0, z+3.1, y+3.0, z+3.9, .15)]], 'accent'), .08, 2); P.append(t)
        P += [label(rect(y+.7, z+5.5, y+2.6, z+6.3), 1.15), label(rect(y+3.0, z+5.5, y+4.3, z+6.3), 1.15, 'accent'), label(rect(y+.7, z+.5, y+4.3, z+1.4), 1.15)]
        P += screws([(1.16, y+a, z+b) for a, b in ((.3, 1.7), (4.7, 1.7))], X, .16)
    P += [disc((d, 11.1, 40.7), X, 1.35, .35, 'steel', .1, 32), disc((d+.3, 11.1, 40.7), X, 1.0, .5, 'dark', .1, 32), bevel(cyl('pilot', (d+.6, 11.1, 40.7), X, .78, .75, 32, 'lamp', .45), .1, 3), label(rect(9.6, 42.6, 12.6, 43.5), d+.0, 'steel')]
    P += [label(rect(19.2, 41.5, 24.9, 43.9, .1), d, 'accent')]
    # main switch: quadrant plate with stops, hub and lever
    c = (21.8, 37.9); q = [(c[0]+8.6*math.cos(t), c[1]+8.6*math.sin(t)) for t in [math.radians(185+i*7) for i in range(12)]]
    P += [F([(c[0]+1.6, c[1]+1.6), (c[0]-1.6, c[1]+1.6)]+q+[(c[0]+1.6, c[1]-2)], d-.1, d+.16, 'steel', .05, .05, 1), disc((d+.1, *c), X, 2.15, .55, 'steel', .16, 48), disc((d+.6, *c), X, 1.5, .8, 'dark', .16, 40), bolt((d+1.4, *c), X, .6, .3)]
    a = math.radians(217); e = (c[0]+8.6*math.cos(a), c[1]+8.6*math.sin(a)); P.append(bent('lever', [(d+1.0, *c), (d+1.5, c[0]+3*math.cos(a), c[1]+3*math.sin(a)), (d+2.1, *e)], .36, 1.0, 'steel', 16, 4)); g = [(d+1.5+.6*k, c[0]+(3.8+5.2*k)*math.cos(a), c[1]+(3.8+5.2*k)*math.sin(a)) for k in (0, 1)]
    P.append(hose('grip', g, .62, 'rubber', 18, 6)); P.append(disc((d+2.1, *e), (.1, math.cos(a), math.sin(a)), .74, .3, 'rubber', .1, 20))
    P += [bolt((d+.1, c[0]+7.6*math.cos(t), c[1]+7.6*math.sin(t)), X, .3, .4) for t in (math.radians(192), math.radians(255))]
    P += [F(rect(18.4, 1.9, 26.0, 5.6, .2), d-.05, d+.16, 'steel', .05, .05, 1), F(rect(18.8, 2.3, 25.6, 5.2, .1), d+.1, d+.2, 'dark', .02, .02, 1)]+screws([(d+.16, y, z) for y in (18.62, 25.78) for z in (2.15, 5.35)], X, .1)
    P += keyhole(F, 12.4, 48.6, d); P += sum([hinge(y, z, o=.35) for y in (.95, 27.05) for z in (47.0, 5.0)], []); P += [F(rect(y-.6, 41.2, y+.6, 44.2, .2), .0, .9, 'dark', .1, .1, 2) for y in (.9, 27.1)]
    return join('elec_box1', P)

def rr_(y0, z0, y1, z1): return soft(rect(y0, z0, y1, z1), (z1-z0)*.45, 4)

def alarm_box():
    """64 x 64 annunciator cabinet: 21 lit tiles under a frame, six edge meters, push buttons with pilot lamps, selector switches"""
    P = [rim(64, 64, 1.1, .4)]; d = 1.2; door = F(rect(1.4, 1.4, 62.6, 62.6, .7), -.1, d, 'paint', .14, .24, 3)
    meters = (6.4, 16.0, 25.9, 37.4, 47.4, 57.1); cut(door, F(rect(9.2, 44.6, 54.4, 59.2, .3), .2, 3, 'dark', 0, 0), *[F(rect(y-1.9, 33.3, y+1.9, 42.5, .2), .4, 3, 'dark', 0, 0) for y in meters], F(rect(3.4, 3.0, 40, 3.2), .95, 3, 'dark', 0, 0)); P.append(door)
    f = F(rect(8.1, 43.5, 55.5, 60.3, .6), .9, 1.9, 'dark', .25, .2, 3); cut(f, *[F(rect(9.6+k*6.35, 45.0+r*4.75, 15.5+k*6.35, 49.3+r*4.75, .2), 0, 4, 'dark', 0, 0) for k in range(7) for r in range(3)]); P.append(f)
    for k in range(7):
        for r in range(3): P.append(F(rect(9.5+k*6.35, 44.9+r*4.75, 15.6+k*6.35, 49.4+r*4.75, .2), .5, 1.55, 'accent' if (k, r) == (6, 0) else 'lamp', .22, .12, 2))
    P += screws([(1.9, y, z) for y in (8.8, 31.8, 54.8) for z in (44.1, 59.7)], X, .26)
    for y in meters:
        b = F(rect(y-1.8, 33.4, y+1.8, 42.4, .2), .3, 1.85, 'dark', .1, .14, 2); cut(b, F(rect(y-1.0, 34.6, y+1.0, 41.4, .1), 1.45, 3, 'dark', 0, 0)); P.append(b)
        P += [F(rect(y-.55, 34.9+i*.62, y+.25, 35.3+i*.62), 1.4, 1.54, 'lamp', .02, 0) for i in range(10)]+[F(rect(y+.5, 34.9+i*1.2, y+.85, 35.02+i*1.2), 1.4, 1.5, 'steel', 0, 0) for i in range(6)]+[F(rect(y-1.9, 31.7, y+1.9, 32.9, .12), d-.05, d+.18, 'steel', .04, .04, 1)]
    for c in (6.6, 16.6, 26.5, 37.8):
        for r, z in enumerate((29.3, 25.7)):
            P += [disc((d, c-2.2, z), X, 1.45, .4, 'steel', .1, 32), bevel(cyl('pilot', (d+.35, c-2.2, z), X, 1.05, .8, 28, 'lamp', .7), .12, 3), disc((d, c+2.2, z), X, 1.45, .4, 'steel', .1, 32), disc((d+.3, c+2.2, z), X, 1.05, .9, 'dark', .18, 28)]
        for z in (22.2, 18.6):
            P += [F(rect(c-1.7, z-1.35, c+1.7, z+1.35, .3), d-.05, d+.25, 'dark', .06, .06, 2), disc((d+.2, c, z), X, 1.1, .5, 'steel', .1, 28)]; a = .7 if z > 20 else -.7
            P.append(F([(c+u*math.cos(a)-v*math.sin(a), z+u*math.sin(a)+v*math.cos(a)) for u, v in rect(-1.05, -.3, 1.05, .3, .15)], d+.6, d+1.55, 'dark', .06, .08, 2))
        P.append(F(rect(c-1.7, 15.6, c+1.7, 16.7, .1), d-.05, d+.15, 'steel', .04, .04, 1))
    P += [F(rect(43.8, 2.6, 59.8, 11.4, .5), d-.05, d+.25, 'steel', .08, .08, 2), F(rect(44.3, 3.1, 59.3, 10.9, .3), d+.15, d+.3, 'dark', .02, .02, 1)]+screws([(d+.25, y, z) for y in (44.05, 59.55) for z in (2.9, 11.1)], X, .12)
    P.append(F(rect(28.6, 60.75, 34.6, 62.3, .15), d-.05, d+.2, 'accent', .04, .05, 1))
    P += sum([hinge(y, z, 3) for y in (1.2, 62.8) for z in (60, 32, 4.4)], []); P += keyhole(F, 58.6, 22, d); return join('elec_box3', P)

def ceiling_light():
    """64 x 24 recessed light: cast frame with a stepped bezel, ribbed diffuser held by two spring clips and a wire guard. Shines along +x"""
    P = []; w, h = 64, 24; fr = loft('frame', [[(x, y, z) for y, z in inset(rect(0, 0, w, h), i)] for x, i in ((-.8, 0), (0, 0), (.5, .3))], 'paint')
    cut(fr, F(rect(6.4, 4.4, w-6.4, h-4.4, 1.2), -.55, 3, 'dark', 0, 0), F(rect(1.6, h-1.5, w-1.6, h-1.3), .3, 3, 'dark', 0, 0), F(rect(1.6, 1.3, w-1.6, 1.5), .3, 3, 'dark', 0, 0)); P.append(bevel(fr, .1, 2))
    bz = loft('bezel', [[(x, y, z) for y, z in inset(rect(4.6, 2.7, w-4.6, h-2.7, 1.6), i)] for x, i in ((.3, 0), (1.3, .15), (1.6, .6))], 'frame'); cut(bz, loft('c', [[(x, y, z) for y, z in inset(rect(7.2, 5.0, w-7.2, h-5.0, 1.0), i)] for x, i in ((-1, .5), (.6, .4), (3, -1.1))], 'frame')); P.append(bevel(bz, .12, 3))
    P.append(F(rect(7.0, 4.8, w-7.0, h-4.8, 1.0), -.5, .25, 'lamp', .1, .08, 2)); n = 36; P += [F(rect(8.0+k*1.36, 5.7, 8.9+k*1.36, h-5.7, .2), .15, .5, 'lamp', .18, .1, 2) for k in range(35)]
    for s in (0, 1):
        m = lambda q: [((w-y) if s else y, z) for y, z in (q[::-1] if s else q)]
        P += [F(m(rect(.9, 8.6, 5.6, 15.4, .5)), .3, 1.1, 'dark', .1, .12, 2), F(m(rect(1.5, 9.6, 7.6, 14.4, .4)), 1.0, 1.75, 'steel', .1, .12, 2), F(m(rr_(2.2, 11.4, 4.6, 12.6)), 1.6, 1.95, 'dark', .06, .06, 2)]+screws([(1.76, w-3.4 if s else 3.4, z) for z in (10.4, 13.6)], X, .32)
    P += [bent('guard', [(1.0, y, 3.2), (2.5, y, 4.6), (2.5, y, h-4.6), (1.0, y, h-3.2)], .2, .7, 'steel', 10, 3) for y in (16, 26.7, 37.3, 48)]+[hose('wire', [(2.6, 6.2, z), (2.75, 20, z), (2.75, 44, z), (2.6, w-6.2, z)], .18, 'steel', 10, 3) for z in (9, 15)]
    P += [bolt((.5, y, z), X, .5, .28, 'steel', 'socket') for y in (2.6, w-2.6) for z in (3.4, h-3.4)]
    return join('striplight2', P)
