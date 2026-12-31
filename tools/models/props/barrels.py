# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Drums of the expansion that things can be thrown with: a steel drum in a riveted boot (three paints) and a round-bellied plastic one."""
from cpuhall import *
import numpy as np
from skin import lin
import kit

def drum():
    """38 x 38 x 51 drum: pressed rolling hoops, rolled rims, steel boot with rivets and three straps, cap with handle on the lid"""
    r = 18.5; shell = [(r-.3, 17.2), (r, 17.6)]
    for z in (24.6, 37.2): shell += [(r, z-1.7), (r+.35, z-1.0), (r+.62, z), (r+.35, z+1.0), (r, z+1.7)]
    shell += [(r, 48.0), (r-.25, 48.9), (r-.3, 49.2)]
    P = [lathe([(.01, 16.9), (r-.3, 16.9)]+shell+[(.01, 49.3)], (0, 0, 0), Z, 'paint', 0, 112), ring(r-1.5, r+.55, 48.8, 51.1, 'frame', .5, 112), lathe(soft([(.01, 50.1), (r-3.6, 50.1), (r-2.6, 49.6), (r-1.2, 49.5), (r-1.2, 49.1), (.01, 49.1)]), (0, 0, 0), Z, 'paint', 0, 96)]
    P += [lathe([(.01, .6), (r-2.4, .6), (r-2, .02), (r+.3, .02), (r+.62, .5), (r+.62, 1.8), (r+.3, 2.3), (r+.3, 15.6), (r+.6, 15.9), (r+.6, 16.9), (r+.2, 17.3), (.01, 17.3)], (0, 0, 0), Z, 'frame', 0, 112)]
    for k in range(3):   # straps, and one group of rivets beside each
        G = [Wx(rr(-1.5, 2.6, 1.5, 15.2, .5), r-.2, r+.72, 'steel', .14, 2)]
        G += [bolt((r+.6, 0, z), X, .5, .26, 'dark', 'round') for z in (4.4, 13.4)]
        P += moved(flat(G), R(20+k*120, 'Z'))
    P += [o for k in range(18) for o in moved([disc((r+.2, 0, 13.6), X, .42, .3, 'frame', .14, 14)], R(k*20+10, 'Z'))]
    P += [disc((7.6, 4.4, 49.9), Z, 3.1, .8, 'steel', .2, 48), disc((7.6, 4.4, 50.5), Z, 2.3, .45, 'frame', .15, 6)]+[disc((-9, -6, 49.9), Z, 1.7, .6, 'steel', .15, 36)]
    return join('drum', flat(P))

def belly():
    """34 x 34 x 44 plastic drum: bulging body with one seam, screw lid with grips and a sunk middle"""
    q = [(.01, .3), (12.4, .3), (13.0, .0), (13.7, .5), (14.5, 2.2), (15.7, 6.0), (16.5, 10.0), (16.9, 14.4), (17.0, 20.9), (17.25, 21.2), (17.25, 22.6), (17.0, 22.9), (16.9, 29.6), (16.5, 33.4), (15.7, 37.0), (14.7, 39.6), (14.2, 40.2), (.01, 40.2)]
    P = [lathe(q, (0, 0, 0), Z, 'paint', 0, 112), lathe(soft([(.01, 42.4), (8.0, 42.4), (9.0, 43.3), (13.3, 43.6), (14.1, 43.0), (14.3, 40.1), (.01, 40.1)]), (0, 0, 0), Z, 'frame', 0, 112), ring(14.0, 14.75, 39.4, 40.3, 'steel', .15, 112)]
    P += [o for k in range(28) if k % 14 > 1 for o in moved([Hz(rect(14.0, -.42, 14.6, .42), 40.7, 42.7, 'frame', .16)], R(k*360/28, 'Z'))]
    P += [Hz(rr(-6.6, -1.0, 6.6, 1.0, .5), 42.2, 43.2, 'frame', .3), disc((0, 9.6, 43.2), Z, 1.6, .6, 'dark', .2, 28)]
    return join('belly', flat(P))

def bands(rows):
    """painted bands round the drum: rows of (from, to, colour) in height; a colour of None gives black and yellow diagonals"""
    rows = [(a, b, None if c is None else lin(c)) for a, b, c in rows]; y, k = lin((112, 76, 20)), lin((26, 25, 23))
    def paint(v, P, pc):
        x, h, z = P.T; r = np.hypot(x, h); out = np.broadcast_to(np.asarray(pc, 'f4'), P.shape).copy(); a = np.arctan2(h, x)/(2*np.pi)
        for lo, hi, c in rows:
            on = (z > lo) & (z < hi) & (r > 18.2) & (z < 48.7)
            if c is None: t = np.modf(a*36+(z-lo)/3.2+20)[0] < .5; out[on & t] = k; out[on & ~t] = y
            else: out[on] = c
        return out
    return paint
BLUE = bands([(26.6, 31.0, (108, 110, 104))])
WHITE = bands([(38.9, 41.0, (126, 78, 26)), (32.4, 35.4, (112, 26, 20)), (27.0, 30.4, None)])
BROWN = bands([(38.9, 41.0, (112, 96, 78)), (32.4, 35.4, (36, 54, 72)), (27.0, 30.4, None)])
def foot(v, P, pc):
    """red and white diagonals round the foot of the plastic drum"""
    z = P[:, 2]; a = np.arctan2(P[:, 1], P[:, 0])/(2*np.pi); on = (z > 3.0) & (z < 6.2) & (np.hypot(P[:, 0], P[:, 1]) > 14.2); t = np.modf(a*32+z/4+20)[0] < .5
    out = np.broadcast_to(np.asarray(pc, 'f4'), P.shape).copy(); out[on & t] = lin((138, 40, 28)); out[on & ~t] = lin((160, 156, 146)); return out
