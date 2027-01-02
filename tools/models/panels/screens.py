# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The small displays of the computer racks (cpupanels). Used twice: base21.py cuts them into the wall, make_panels.py draws what
they show. Places are in half world units, y down from the upper edge of the 256 x 64 wall."""
import numpy as np

SCREENS = [(35, 7, 57, 16, 'bars'), (58.4, 7, 71, 16, 'text'), (72.4, 7, 94, 16, 'hills'), (263, 6, 278, 14, 'text'), (289, 7, 351, 15, 'line'), (419, 9, 459, 17, 'text'), (460.6, 9, 478, 17, 'cyan'),
    (38, 30, 56, 43, 'scope'), (59, 30, 100, 43, 'dots'), (102, 30, 117, 43, 'grid'), (153, 28, 184, 42, 'bars'), (188, 28, 222, 43, 'scope'), (231, 32, 249, 40, 'red'),
    *[(x0, y, x1, y+7, k) for y in (29, 38) for x0, x1, k in ((272, 286, 'hills'), (289, 319, 'meter'), (321, 351, 'meter'), (353, 367, 'meter'))], (415, 29, 482, 43, 'lcd'),
    (37, 59, 56, 73, 'green'), (59, 60, 100, 65.4, 'meter'), (59, 67.4, 100, 73, 'meter'), (102, 60, 117, 65.4, 'grid'), (102, 67.4, 117, 73, 'grid'), (161, 59, 195, 73, 'meter2'), (198, 59, 222, 73, 'dots'), (231, 60, 249, 65.4, 'green'), (231, 67.4, 249, 73, 'red'),
    (297, 60, 316, 72, 'redtext'), (318.4, 59, 358, 72, 'scope'), (361, 60, 376, 72, 'red'), (416, 58, 427, 73, 'line'), (436, 58, 468, 73, 'bars'), (470, 58, 480, 73, 'grid')]

def glow(P):
    """colour of the light at points of the wall; P is depth, across, up in world units"""
    a, b = P[:, 1]*2, 128-P[:, 2]*2; o = np.zeros((len(P), 3), 'f4'); amber, lime, red = np.array([.95, .42, .06]), np.array([.12, .62, .1]), np.array([.8, .06, .02])
    noise = lambda i, k=0: np.modf(np.abs(np.sin(i*12.9898+k*78.233)*43758.5453))[0]
    for n, (x0, y0, x1, y1, kind) in enumerate(SCREENS):
        m = (a > x0+.6) & (a < x1-.6) & (b > y0+.6) & (b < y1-.6)
        if not m.any(): continue
        x, y = a[m]-x0, b[m]-y0; w, h = x1-x0, y1-y0; u, v = x/w, 1-y/h; c = np.zeros((m.sum(), 3)); k = np.floor(x/1.6); r = np.floor(y/1.9)
        lit = lambda on, col, s=1.0: np.asarray(on, float)[:, None]*col*s
        word = (noise(np.floor(x/.62), r+n) > .42) & (np.modf(y/1.9)[0] > .3) & (u < .35+.6*noise(r, n))   # lines of tiny signs
        if kind == 'bars': c = lit(np.ones_like(x), amber*np.array([.30, .22, .5])[None]*(1.3-v[:, None]))+lit((np.modf(x/3)[0] > .55) & (v < .15+.8*noise(np.floor(x/3), n)), np.array([1, .72, .12]))
        elif kind == 'hills': c = lit(v < .2+.55*noise(np.floor(x/.9), n)*(1-.5*u), np.array([.35, .55, .05]))+lit(v < .15+.3*noise(np.floor(x/.9), n+3), amber, .8)
        elif kind == 'line': c = lit(np.ones_like(x), amber, .75)*(1-.55*((np.modf(x/2.6)[0] < .16) | (np.modf(y/2.9)[0] < .16)))[:, None]
        elif kind in ('meter', 'meter2'):
            q = h/2 if kind == 'meter2' else h; c = lit((np.modf(x/1.5)[0] > .36) & (np.modf(y/q)[0] > .16) & (np.modf(y/q)[0] < .84), np.array([1, .52, .18])*(.25+.75*np.abs(np.sin(u*3.1+n)))[:, None])
        elif kind == 'grid': c = lit((np.modf(x/1.5)[0] > .4) & (np.modf(y/1.5)[0] > .4), np.array([.8, .52, .28])*(.3+.7*noise(k, r+n))[:, None])
        elif kind == 'scope': c = lit(np.abs(v-.5-.28*np.sin(u*9+n)*np.cos(u*23)) < .07, np.array([.95, .68, .2]))+lit(((x < 2.2) | (x > w-2.2)) & ((x < 1.2) | (x > w-1.2) | (y < 1.2) | (y > h-1.2)) & ((y < 3) | (y > h-3)), np.array([.7, .7, .6]))+lit(word & (v < .3), amber, .6)
        elif kind == 'lcd': f = (np.modf(y/6.4)[0] > .2) & (np.modf(y/6.4)[0] < .82) & (np.modf(x/3.6)[0] > .24) & (noise(np.floor(x/.9), np.floor(y/1.05)+n) > .46) & (x > 2) & (x < w-(4 if y1-y0 > 20 else 10)); c = lit(~f, np.array([.72, .5, .14]))+lit(f, np.array([.16, .07, .01]))
        elif kind == 'green': c = lit(word, lime)
        elif kind == 'red': c = lit(np.modf(y/2)[0] > .4, red, .8)+lit(np.modf(y/2)[0] <= .4, red, .3)
        elif kind == 'redtext': c = lit(word, red)
        elif kind == 'cyan': c = lit(word, np.array([.3, .7, .66]))
        elif kind == 'text': c = lit(word, amber)+lit(np.ones_like(x), amber, .10)
        else: c = lit(word | ((np.modf(x/1.9)[0] > .6) & (np.modf(y/1.9)[0] > .5) & (v < .3)), np.array([.85, .55, .2]))
        o[m] = np.clip(c, 0, 1)
    return o
