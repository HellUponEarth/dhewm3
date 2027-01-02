# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Pipes. The engine bends these panels around the curve ("bend" in a wallpanels file) and splits them into strips for it, so they
are modelled flat and light: long unbroken pipe, collars where two lengths meet, a few details on the collars. x = 0 is the pipe's
surface and everything else stands on it. Drawn in the pixels of the pictures, two to a unit, x around the pipe and y along it."""
from base import *
import walls
from base23 import bumps
from walls import scale
from kit import loft

W = 64
def belt(prof, mat='frame', w=W, edge=.14):
    """a ring around the pipe from a profile of (height, y), closed below the surface"""
    ring = [(-.6, prof[0][1])]+prof+[(-.6, prof[-1][1])]
    o = loft('belt', [[(d, y, walls.H-p/walls.S) for d, p in ring] for y in (-2, w+2)], mat); return bevel(o, edge, 1, 20) if edge else o
def pipe(w=W): return [plate('pipe', rect(-2, -2, w+2, 130), BACK, 0, 'paint')]

# ---- pipe with a toothed flange, a latch below it (tecpipe1, a_tecpipe1)
def pipeflange():
    scale(2, 128); P = pipe()
    top = belt([(1.15, -8), (1.15, 8), (1.6, 9.5), (1.6, 22), (1.05, 23.5), (1.05, 41), (.5, 44.5)])
    for x in (16, 48, 80, 112): cut(top, plate('h', R(x-4, 19, x+4, 27), .75, 3, 'dark'))
    P += [top, belt([(.5, 243.5), (1.15, 247), (1.15, 264)]), bumps('teeth', [((2+4*k)/2, 128-3.4/2, 1.2) for k in range(32)], 1.1, .62, 1.13, .42, 'frame')]
    b = plate('latch', R(55, 47, 73, 65, 3), -.2, 1.0, 'steel', .22); cut(b, plate('h', R(59.5, 52, 68.5, 61), .45, 2, 'dark')); P += [bevel(b, .14, 1), slab(R(61, 41, 67, 50), -.1, 1.3, 'frame', .12, .1)]
    return done('pipeflange', P, 64, 128)

# ---- pipe with a collar held by two clips (tecpipe2, a_tecpipe2)
def pipeclip():
    scale(2, 128); P = pipe()+[belt([(1.5, -8), (1.5, 1.6), (1.0, 2.8), (1.0, 12.5), (1.5, 14.5), (1.5, 27), (1.1, 28.5), (1.1, 37), (.35, 42)]), belt([(.35, 231), (.95, 236), (.95, 245), (1.5, 247), (1.5, 264)])]
    for x in (32, 96):
        b = plate('clip', R(x-5, 9, x+5, 35, 2), .2, 2.0, 'steel', .25); cut(b, plate('h', R(x-2.6, 13, x+2.6, 21), 1.45, 3, 'dark')); P += [bevel(b, .14, 1), cyl('pin', (1.9, *p2(x, 28)), X, .75, .4, 8, 'dark', .6)]
    return done('pipeclip', P, 64, 128)

# ---- pipe with a slotted collar and stepped brackets (tecpipe3grn, a_tecpipe3grn)
def pipebracket():
    scale(2, 128); a = belt([(1.35, -8), (1.35, 8), (1.0, 9.5), (1.0, 20.5), (.4, 23)]); b = belt([(.4, 226.5), (1.0, 229), (1.0, 236), (1.35, 237.5), (1.35, 264)])
    for x in (0, 64, 128):
        for s in (-1, 1): cut(a, plate('h', R(x+s*12-1.6, 11, x+s*12+1.6, 19), .55, 3, 'dark')); cut(b, plate('h', R(x+s*12-1.6, 239, x+s*12+1.6, 270), .85, 3, 'dark'))
    P = pipe()+[a, b]
    for x in (0, 64, 128):
        P += [slab(R(x-10, 214, x+10, 230), -.2, .8, 'frame', .2, .14), slab(R(x-5.5, 201, x+5.5, 217), -.2, .55, 'frame', .2, .14), slab(R(x-7.5, 233, x+7.5, 246, 1.5), .4, 1.95, 'steel', .2, .16), slab(R(x-9, -3, x+9, 7), .4, 1.75, 'steel', .2, .16)]
    return done('pipebracket', P, 64, 128)

# ---- pipe with a perforated ring and a riveted band (a_reactorpipe)
def pipeholes():
    scale(2, 128); r = belt([(1.0, 20.5), (1.55, 22), (1.55, 34), (1.0, 35.5)], edge=.12)
    for k in range(16):
        for y, o in ((25.4, 2), (30.6, 6)): cut(r, cyl('h', (1.0, *p2(8*k+o, y)), X, 1.0, 1.5, 6, 'dark'))
    P = pipe()+[r, belt([(.35, .6), (.85, 1.8), (.85, 8), (1.45, 10), (1.45, 14), (1.0, 15.5), (1.0, 43), (1.45, 44.5), (1.45, 48), (1.0, 49.5), (1.0, 52), (.35, 54.5)]), belt([(.35, 187.5), (.95, 190), (.95, 217), (.35, 219.5)])]
    P += [slab(R(8*k+1.4, 35.6, 8*k+6.6, 42), .8, 1.35, 'frame', .12, .08) for k in range(16)]
    P += [cyl('rivet', (z-.02, *p2(x, y)), X, .62, .26, 7, 'steel', .42) for x in (16, 48, 80, 112) for y, z in ((4.8, .85), (195.5, .95), (211.5, .95))]
    return done('pipeholes', P, 64, 128)

# ---- old pipe outside, plain worn collars (outpipe1)
def pipeworn():
    scale(2, 128); P = pipe(32)+[belt(p, w=32, edge=.2) for p in ([(1.3, -8), (1.3, 14), (.85, 15.8), (1.1, 17.5), (1.1, 30.5), (.4, 32)], [(.45, 35), (1.0, 36.5), (.75, 50), (.3, 52.5)], [(.4, 245.5), (1.0, 248), (1.3, 250), (1.3, 264)])]
    return done('pipeworn', P, 32, 128)
