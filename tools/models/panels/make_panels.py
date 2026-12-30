# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
#!/usr/bin/env python3
"""Builds the wall panels: python3 make_panels.py WORKDIR [scale] [panel ...]

Same steps and Python packages as ../props/build.py, the files end up in WORKDIR/mod. No game data is read. The engine
puts a panel where one whole copy of a picture named in PANELS covers a wall (neo/renderer/WallPanels.h).
"""
import ast, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(os.path.dirname(HERE), 'props'), os.path.dirname(HERE)]
import build as props
import cables, screens

import numpy as np
from skin import lin, ss, fbm
EN, BW, MC = 'textures/enpro/', 'textures/base_wall/', 'textures/mcity/'
OB, BT = 'textures/object/', 'textures/base_trim/'
T, W, BLACK, RED = (176, 172, 160), (24, 24, 24), (20, 20, 20), (120, 26, 18)

# ---- paint zones: (picture variant, points of the painted parts, paint) -> colour of each point
def full(c, P): return np.broadcast_to(np.asarray(c, 'f4'), P.shape).copy()
def within(P, y0, y1, z0, z1): return (P[:, 1] > y0) & (P[:, 1] < y1) & (P[:, 2] > z0) & (P[:, 2] < z1)
def px(P, x0, y0, x1, y1, s=7.28, h=128): return within(P, x0/s, x1/s, h-y1/s, h-y0/s)   # the drawing points of walls.py
def stripes(P, wide, slope): return ss(-.05, .05, np.sin((P[:, 1]+P[:, 2]*slope)*2*np.pi/wide))[:, None]
def white(v, P, c): return full(lin(150, 148, 138), P)
def z_mcityc5(v, P, c):
    o = full(lin(108, 114, 112), P); z = P[:, 2]; o[z > 79.6] = lin(168, 166, 152); b = (z > 49.6) & (z <= 79.6); o[b] = lin(96, 92, 70)
    s = (z > 53.6) & (z < 60.4); o = np.where(s[:, None], lin(74, 72, 60)+(lin(136, 132, 112)-lin(74, 72, 60))*stripes(P, 9.2, -1.0), o)
    r = np.hypot(P[:, 1]-31.7, z-63.85); o[(r < 9.3) & (P[:, 0] > .02)] = lin(166, 164, 148)
    for r in ((88, 180, 130, 222), (328, 178, 390, 218), (52, 324, 218, 370)): o[px(P, *r) & (P[:, 0] > .02)] = lin(160, 156, 142)
    o[px(P, 58, 328, 212, 338) & (P[:, 0] > .02)] = lin(*RED); o[px(P, 104, 756, 152, 818) & (P[:, 0] > .02)] = lin(150, 112, 40); o[z < 7.8] = lin(56, 50, 44); return o
def z_mcityc2(v, P, c):
    q = lambda *r: px(P, *r, s=8); o = full(lin(112, 119, 118), P); z = P[:, 2]; top = q(47, 10, 465, 632); o[top] = lin(178, 176, 160); o[top & (z < 80)] = lin(98, 94, 74)
    b = top & (z < 60.8) & (z > 53.6); o = np.where(b[:, None], lin(78, 76, 66)+(lin(146, 143, 126)-lin(78, 76, 66))*stripes(P, 9.2, -1.0), o)
    for x in (22, 460): o[q(x-1, 592, x+31, 638) & (P[:, 0] > .02)] = lin(172, 168, 142)
    o[q(12, 656, 500, 700) & (P[:, 0] > .02)] = lin(78, 84, 82); n = q(231, 653, 277, 696) & (P[:, 0] > .1); o[n] = lin(168, 166, 158); o[n & (z > 128-662/8)] = lin(*RED)
    o[q(106, 896, 144, 928) & (P[:, 0] > -.05)] = lin(158, 138, 96); o[q(250, 896, 302, 926) & (P[:, 0] > -.6)] = lin(166, 166, 160); o[q(372, 896, 410, 928) & (P[:, 0] > -.05)] = lin(146, 150, 128); o[z < 7.9] = lin(62, 58, 48); return o
def z_minwall4(v, P, c):
    q = lambda *r: px(P, *r, s=8); o = full(c, P); o[q(22, 50, 234, 398)] = lin(82, 88, 96); m = q(48, 454, 208, 514) & (P[:, 0] > .12); o[m] = lin(172, 174, 170)
    h = q(48, 518, 208, 547) & (P[:, 0] > .1); return np.where(h[:, None], lin(96, 98, 98)+(lin(150, 152, 150)-lin(96, 98, 98))*stripes(P, 4.6, -1.0), o)
def z_stewall3b(v, P, c):
    q = lambda *r: px(P, *r, s=8); o = full(c, P); f = P[:, 0]
    o[q(72, -30, 952, 220)] = lin(82, 88, 96); o[q(72, 541, 952, 606)] = lin(80, 86, 94); o[q(70, 606, 954, 732)] = lin(200, 199, 174); o[q(72, 806, 952, 948)] = lin(120, 115, 82); o[q(72, 948, 952, 1050)] = lin(78, 84, 92)
    b = q(72, 734, 952, 804); o = np.where(b[:, None], lin(86, 83, 70)+(lin(152, 148, 128)-lin(86, 83, 70))*stripes(P, 6.4, -1.0), o); o[q(472, 733, 552, 754) & (f > -.42)] = lin(18, 128, 166)
    o[q(85, 232, 139, 271) & (f > -.3)] = lin(186, 132, 44); n = q(899, 232, 943, 271) & (f > -.3); o[n] = lin(186, 182, 176); o[n & (P[:, 2] > 128-242/8)] = lin(*RED); return o
def z_skpanel8(v, P, c):
    q = lambda *r: px(P, *r, s=8); o = full(c, P); o[q(39, 596, 129, 611) & (P[:, 0] > -.5)] = lin(176, 180, 176); o[q(39, 613, 143, 647) & (P[:, 0] > -.5)] = lin(26, 104, 108); return o
def z_mcityc12(v, P, c):
    o = full(c, P)
    for r in ((184, 632, 282, 676), (184, 712, 282, 742), (64, 644, 100, 676), (368, 644, 404, 676)): o[px(P, *r) & (P[:, 0] > .04)] = lin(150, 142, 116)
    o[px(P, 54, 756, 411, 858)] = lin(70, 78, 62); o[P[:, 2] < 7.8] = lin(56, 50, 44); return o
def z_shutter(v, P, c):   # worn stripes on the band below the sill
    b = px(P, 4, 704, 462, 772); return np.where(b[:, None], c*.32+(c*.95-c*.32)*stripes(P, 30.2, -1.0), full(c, P))
def z_enwall21(v, P, c):
    o = full(c, P); f = P[:, 0] > .02; b = px(P, 96, 470, 376, 686) & f; o = np.where(b[:, None], lin(40, 32, 28)+(lin(168, 104, 30)-lin(40, 32, 28))*stripes(P, 16, 1.0), o)
    o[px(P, 208, 438, 260, 468) & f] = lin(150, 146, 134); r = np.hypot(P[:, 1]-32.1, P[:, 2]-90.2); o[(r < 20) & (P[:, 0] > .05) & (P[:, 2] > 72) & px(P, 100, 130, 370, 420)] = lin(98, 94, 86); return o
def z_lfwall16(v, P, c):
    o = full(c, P); o[px(P, 217, 418, 307, 478) & (P[:, 0] > -.45)] = lin(142, 132, 88)
    pipe = (px(P, 86, 400, 158, 565) | px(P, 198, 670, 270, 880) | (np.abs((P[:, 1]-16.76)*.674+(P[:, 2]-49.7)*.739-5.2) < 5.4) & px(P, 80, 540, 274, 700)) & (P[:, 0] > -1.45)
    o[pipe] = lin(158, 146, 108); return o
def z_sopanel18(v, P, c):
    o = full(c, P); o[px(P, 238, 552, 274, 584) & (P[:, 0] > 4.4)] = lin(158, 154, 142); o[px(P, 228, 638, 278, 676) & (P[:, 0] > 4.4)] = lin(158, 142, 100); return o
def z_sopanel20(v, P, c):
    o = full(c, P); o[px(P, 180, 428, 222, 554)] = lin(48, 78, 104); o[px(P, 140, 246, 202, 284) & (P[:, 0] > 6.7)] = lin(158, 154, 142); o[px(P, 38, 782, 70, 826) & (P[:, 0] > 5.1)] = lin(160, 130, 60); return o
def z_sopanel21(v, P, c):
    o = full(c, P); f = P[:, 0] > 4.95
    for r in ((44, 648, 76, 692), (156, 648, 188, 692), (7, 726, 25, 754), (208, 726, 226, 754)): o[px(P, *r) & f] = lin(160, 158, 148)
    o[px(P, 44, 648, 76, 656) & f] = lin(*RED); o[px(P, 156, 648, 188, 658) & f] = lin(40, 80, 130); return o

# ---- the first batch of base walls (base.py)
def line(P, pts, w, s=4, h=128):
    """1 along a painted polyline through drawing points"""
    d = np.full(len(P), 1e9, 'f4')
    for (ax, ay), (bx, by) in zip(pts, pts[1:]):
        a, b = np.array((ax/s, h-ay/s)), np.array((bx/s, h-by/s)); e = b-a; t = np.clip(((P[:, 1]-a[0])*e[0]+(P[:, 2]-a[1])*e[1])/(e@e), 0, 1); d = np.minimum(d, np.hypot(P[:, 1]-a[0]-t*e[0], P[:, 2]-a[1]-t*e[1]))
    return (1-ss(w*.8, w*1.2, d))[:, None]
def z_lfwall5(v, P, c):
    if v == '_red': return full(c, P)
    q = lambda *r: px(P, *r, s=4, h=256); o = full(c, P); f = P[:, 0] > -1.0; w = c*1.75
    o[q(650, 94, 952, 216) & f & (P[:, 1]*4+(256-P[:, 2])*4 < 1450)] = w; o[q(446, 545, 564, 666) & f] = w; o[q(598, 777, 814, 906) & f] = w; o[q(114, 436, 186, 570) & (P[:, 0] > .02)] = w
    x = np.maximum(line(P, [(134, 520), (164, 556)], .9, 4, 256), line(P, [(164, 520), (134, 556)], .9, 4, 256)); o = np.where((x > .5) & q(114, 436, 186, 570)[:, None], lin(26, 26, 24), o); return o
def z_lfwall13f(v, P, c):
    o = full(c, P); m = 0
    for y0, y1, up in ((26, 114, 0), (152, 244, 1), (274, 372, 0), (402, 500, 1)):
        a, b = (y1, y0) if up else (y0, y1); m = np.maximum(m, line(P, [(118, b), (30 if y0 > 100 else 38, a), (206, a), (256, (a+b)/2), (306, a), (482 if y0 > 100 else 474, a), (394, b), (118, b)], .28))
    return o+(lin(150, 108, 44)-o)*m*(.75 if v != '4' else .3)
def z_lfwall15(v, P, c):
    o = full(c, P); q = px(P, 19, 29, 237, 479, 4) & (P[:, 0] < .2); o[q] = lin(74, 74, 71); b = px(P, 38, 239, 218, 271, 4) & (P[:, 0] > -.1); o[b] = lin(66, 66, 63)
    x = np.maximum(line(P, [(52, 245), (72, 265)], .9), line(P, [(72, 245), (52, 265)], .9)); return np.where((x > .5) & b[:, None], lin(168, 118, 44), o)
def z_enwall12(v, P, c):
    q = lambda *r: px(P, *r, s=4); o = full(c, P); f = P[:, 0] > -.42; l = lin(116, 114, 106)
    for r in ((126, 18, 256, 214), (216, 122, 368, 228), (354, 18, 494, 156), (220, 228, 364, 352), (122, 400, 382, 492), (386, 356, 480, 496), (366, 294, 494, 356)): o[q(*r) & f] = l
    return o
def z_mcity1(v, P, c):
    o = full(c, P); o[px(P, 366, 5, 432, 245, 4)] = c*.72; o[px(P, 14, 12, 350, 180, 4) & (P[:, 0] < -.3)] = c*.8; return o
def z_tile(v, P, c):   # punched holes, staggered
    o = full(c, P); y, z = P[:, 1]-32, P[:, 2]-32; i = np.round(z/1.0); y1 = y-np.where(i % 2 == 0, 0, 1.0); d = np.hypot(y1-np.round(y1/2)*2, z-i)
    m = ((1-ss(.24, .4, d))*((np.abs(y) < 24.6) & (np.abs(z) < 24.6) & (P[:, 0] > -.8)))[:, None]; return o+(lin(14, 14, 15)-o)*m
def two_tone(P, c, lo, hi, dark, wide, slope):   # warning stripes in a shade of the paint between two heights
    b = (P[:, 2] > lo) & (P[:, 2] < hi) & (P[:, 1] > .5); return np.where(b[:, None], c*dark+(c*1.1-c*dark)*stripes(P, wide, slope), full(c, P))
def z_mcityc1(v, P, c):   # cream above, a tan band with stripes above the ledge
    o = two_tone(P, c, 107, 121, .34, 18, -1.0); b = (P[:, 2] >= 121) & (P[:, 2] < 159.6) | (P[:, 2] <= 107) & (P[:, 2] > 104); o[b] = np.asarray(c)*(.44, .42, .36); z = P[:, 2]; o[z < 104] = lin(166, 175, 171); o[(z < 104) & (z > 95)] = lin(170, 168, 152); o[(z < 95) & (z > 73.6)] = lin(134, 142, 140); return o
def z_minwall8(v, P, c): o = two_tone(P, c, 206, 260, .55, 44, -1.0); b = (P[:, 0] > -.45) | (P[:, 1] < 16) | (P[:, 1] > 240); o[b] = full(c, P)[b]; return o
def z_stewall2a(v, P, c): o = full(c, P); o[(P[:, 2] > 130) & (P[:, 2] < 192.6)] = lin(178, 181, 174) if v in ('_grn', '_blu') else np.clip(np.asarray(c)*1.2, 0, .55); a = (P[:, 2] > 25.6) & (P[:, 2] < 128.6); o[a] = np.asarray(c)*.8; return o
def z_sopbox1(v, P, c):   # labels, a dark lid and foot
    o = full(c, P); q = lambda *r: px(P, *r, s=.5, h=256); o[P[:, 2] < 127] = np.asarray(c)*((.62, .5, .34) if v == '' else (.8, .8, .8)); k = lin(168, 170, 92) if v == '' else lin(160, 164, 160)
    o[q(17, 13, 46.8, 27) & (P[:, 0] > -.55)] = k; o[q(23.4, 52, 41.6, 58.6) & (P[:, 0] > -.8)] = k; o[q(16.4, 105, 24.4, 110) & (P[:, 0] > -.08)] = lin(170, 140, 96); return o
def z_tram(v, P, c):   # chevrons on the pointed plate in the middle
    o = full(c, P); x, y = P[:, 1]/4, 128-P[:, 2]/4; m = (np.abs(x-35.5) < 7) & (y > 43) & (y < 53); s = ((np.abs(x-35.5)+y) % 6 < 3)
    return np.where(m[:, None], np.where(s[:, None], lin(150, 148, 140), lin(56, 54, 52)), o)
def z_column(v, P, c):   # Mars City's column: a dark striped band
    o = full(c, P); b = (P[:, 2] > 256-158.6) & (P[:, 2] < 256-97); o = np.where(b[:, None], lin(64, 70, 76)+(lin(88, 95, 99)-lin(64, 70, 76))*stripes(P, 16, -1.0), o)
    l = (P[:, 0] > -1.45) & (P[:, 1] > 6) & (P[:, 1] < 59.2) & (P[:, 2] > 256-156.8) & (P[:, 2] < 256-147.6); return np.where(l[:, None], lin(178, 176, 162), o)
def z_tecserver3(v, P, c):   # a warning stripe on the narrow door, grey plates below
    o = full(c, P); q = lambda *r: px(P, *r, s=1); o[q(-4, 104, 24, 132)] = np.asarray(c)*.8; f = P[:, 0] > -.1
    w = q(29.4, 64.6, 62.4, 76.4) & f; o = np.where(w[:, None], lin(196, 112, 34)+(lin(212, 156, 96)-lin(196, 112, 34))*stripes(P, 11, -1.0), o)
    o[q(119, 86, 125.4, 96.6) & (P[:, 0] > .6)] = lin(150, 142, 116); return o
def z_lfwall13b(v, P, c):   # a pale worn band under the pipes
    o = full(c, P); b = (P[:, 2] > 16) & (P[:, 2] < 27.4); o[b] = o[b]*.45+{'': lin(96, 96, 88), '_r': lin(150, 104, 86), 'al': lin(70, 78, 74)}[v]*.55; return o
def z_sopanel27(v, P, c):   # orange and white marks along the upper edge
    o = full(c, P); q = lambda *r: px(P, *r, s=1); f = P[:, 0] > .1
    for x0, x1, k in ((16, 28, 0), (31, 36, 0), (36.4, 43.4, 1), (84.6, 91.6, 1), (92, 97, 0), (99.6, 111.4, 0)): o[q(x0, 7.6, x1, 9.6) & f] = lin(176, 84, 34) if k else lin(112, 114, 112)
    return o
def z_enwall8a4(v, P, c): o = full(c, P); z = P[:, 2]; o[(z > 31) & (z < 41.8) | (z > 14) & (z < 22.4)] = lin(118, 106, 86); return o   # pale bands
def rusted(P, c, w, h, rust, more=0.0):   # paint eaten by rust in patches, w x h is the picture's size so the patches tile
    s = np.zeros(len(P)); y, z = P[:, 1]*2*np.pi/w, P[:, 2]*2*np.pi/h
    for k, (a, b, f) in enumerate(((1, 2, .5), (2, -3, .45), (3, 7, .4), (5, -11, .35), (9, 19, .3), (14, -31, .25), (23, 53, .2))): s += f*np.sin(a*y+b*z+k*1.7+1.3*np.sin((a+1)*y+k))
    m = ss(-.25, .4, s+more)[:, None]; return full(c, P)*(1-m)+lin(*rust)*m
def z_corrugated05(v, P, c): return rusted(P, c, 64, 128, (96, 46, 24), -.35)
def z_asupport07d(v, P, c): return rusted(P, c, 32, 128, (112, 62, 36), -.1)
def z_sopanel2b(v, P, c):   # a pale band, stripes and a dark cabinet
    z = P[:, 2]; o = full(c, P); o[(z > 71.6) & (z < 93)] = np.asarray(c)*1.7; o[z < 53] = lin(46, 58, 57); b = (z > 34.2) & (z < 52.6); o[b] = (np.asarray(c)*(.5+.16*stripes(P, 22, -1.0)))[b]; return o
def z_mcityc7(v, P, c):
    z = P[:, 2]; o = full(c, P); o[z < 80] = lin(130, 130, 108); b = (z > 52.4) & (z < 61.4); o[b] = (lin(124, 124, 112)+(lin(178, 178, 164)-lin(124, 124, 112))*stripes(P, 9, -1.0))[b]; o[z < 48] = lin(132, 138, 136); return o
def z_mcityc7a(v, P, c): o = full(c, P); o[P[:, 2] < 48.6] = lin(122, 126, 122); o[(P[:, 0] > .72) & (P[:, 2] < 48.6) & (P[:, 2] > 45)] = lin(176, 140, 36); return o
def z_gotbwall2(v, P, c):
    z = P[:, 2]; o = full(c, P); o[z < 33] = lin(18, 32, 42) if v == 'dark' else lin(82, 90, 97); b = z > 118; o[b] = (lin(26, 26, 26)+(lin(62, 62, 62)-lin(26, 26, 26))*stripes(P, 14, -1.0))[b]; return o
def z_gotbflat3(v, P, c):   # hazard tabs on the drawers, the lower half of the old version is rusty
    o = rusted(P, c, 128, 128, (74, 42, 28), -.5+.5*(P[:, 2] < 64)) if v == 'b' else full(c, P); y, z = P[:, 1], P[:, 2]
    b = (y % 32 < 5.8) & ((z > 96) | (z > 64) & (y < 64)); o[b] = (lin(24, 24, 24)+(lin(150, 118, 34)-lin(24, 24, 24))*stripes(P, 6, 1.0))[b]; return o
def z_sopanel2(v, P, c): o = full(c, P); z = P[:, 2]; y = P[:, 1]; o[(P[:, 0] > .12) & (z > 81) & (z < 93) & (abs(abs(y-32)-12.5) < 4.2)] = lin(196, 104, 30); return o
def z_mchangar7(v, P, c): return rusted(P, c, 128, 128, (84, 40, 32) if v == 'a' else (70, 62, 34), -1.0+.55*(P[:, 2] < 76))   # flakes below the hatches
def z_cavvac1(v, P, c):   # a warning stripe across the lower box
    o = rusted(P, c, 128, 128, (52, 40, 24), -1.0); q = px(P, 15, 95, 113, 104.4, s=1) & (P[:, 0] < -1); return np.where(q[:, None], lin(26, 24, 20)+(lin(140, 104, 30)-lin(26, 24, 20))*stripes(P, 9, 1.0), o) if v == 'b' else o
def z_cavvac2(v, P, c): return rusted(P, c, 64, 128, (52, 40, 24), -1.0)
def z_cavwall4(v, P, c): return rusted(P, c, 64, 64, (54, 42, 26), -.95)
def z_cavpanel1(v, P, c): return rusted(P, c, 64, 32, (70, 40, 22), .3)
def z_warshutter1(v, P, c): return rusted(P, c, 128, 64, (60, 46, 34), -.6)
def z_mchangar1(v, P, c):   # flaking orange with two short warning stripes
    z = P[:, 2]; y = P[:, 1]; o = rusted(P, c, 128, 64, (58, 50, 26), -.7); t = (z > 19.4) & (z < 22.4) & ((abs(y-16.5) < 5.6) | (abs(y-111.5) < 5.6))
    return np.where(t[:, None], lin(46, 36, 30)+(lin(176, 164, 146)-lin(46, 36, 30))*stripes(P, 3, -1.0), o)
def z_minwall2(v, P, c): return rusted(P, c, 64, 32, (84, 70, 54), -1.35)
def z_gotgimwall2(v, P, c):   # pipes and housings in four greys
    y, z = P[:, 1]*7.8125, 500-P[:, 2]*7.8125; o = full(c, P); o[(np.abs(z-62) < 24) | (z > 440)] *= 1.3; o[(np.abs(z-236) < 40) & (y > 540)] *= .8; o[(y < 490) & (z < 96) | (y > 1040) & (y < 1290) & (z > 268)] *= 1.18; return o
def z_lfwall1(v, P, c):   # a worn pale rail along the girder, paler plates around it
    o = rusted(P, c, 256, 128, (70, 62, 44), -1.0); y, z = P[:, 1], 128-P[:, 2]; o[(P[:, 0] > .6) & (np.abs(y-z-46) < 6.4)] = lin(142, 138, 122); o[(y > 43) & (y < 140) & (z > 95)] *= 1.35; o[(y > 128) & (y < 146) & (z < 48)] *= 1.5; return o
def z_sopanel33(v, P, c):   # flaked paint, an orange warning tab
    o = rusted(P, c, 128, 128, (62, 58, 52), -.9); t = px(P, 37, 9.4, 65, 16.4, s=1) & (P[:, 0] > -.2); return np.where(t[:, None], lin(52, 48, 44)+(lin(156, 84, 50)-lin(52, 48, 44))*stripes(P, 7, -1.0), o)
def z_stewall3(v, P, c): o = full(c, P); o[P[:, 2] < 60] = np.asarray(c)*.88; return o
def z_stewall1(v, P, c):   # a pale band above the seam, darker below
    o = full(c, P); z = P[:, 2]; b = (z > 64.4) & (z < 96); o[b] = lin(178, 181, 174) if v else np.clip(np.asarray(c)*1.12, 0, .6); o[z < 64] = np.asarray(c)*(.62 if v else .84); return o
def z_minwall13(v, P, c): o = full(c, P); z = P[:, 2]; b = (z > 32.4) & (z < 60.6); o[b] = (np.asarray(c)*.7+np.asarray(c)*.55*stripes(P, 22, -1.0))[b]; return o
def z_enwall16(v, P, c): o = rusted(P, c, 128, 128, (66, 50, 32) if v == '' else (48, 40, 28), -.2); return o*(.6+.4*ss(118, 84, P[:, 2]))[:, None]
def z_lfwall27c(v, P, c): return rusted(P, c, 64, 64, (62, 58, 46), -.85)
def z_rib_panel2(v, P, c): return rusted(P, c, 128, 128, (62, 48, 38), -.7)
def z_cavgrate1(v, P, c): return rusted(P, c, 64, 64, (78, 46, 30) if v else (50, 27, 15), -.35)
def z_cavflpanel1(v, P, c): return rusted(P, c, 64, 64, (70, 36, 16), -.6)
def z_skpanelt2(v, P, c): return rusted(P, c, 8, 128, (88, 58, 40), -.1)
def z_skpanel12(v, P, c): o = full(c, P); z = P[:, 2]; b = (z > 88) & (z < 97); o[b] = np.clip(np.asarray(c)*1.5, 0, .5); return o
def z_steribpanel6(v, P, c): return rusted(P, c, 64, 128, (52, 50, 50), -.9)
def z_mcityc11(v, P, c): o = full(c, P); z = P[:, 2]; o[(z > 22) & (z < 29.6)] *= 1.3; return o
def z_corrugated01(v, P, c): return rusted(P, c, 128, 64, (100, 54, 28), -.35)
def z_ghoventtrim(v, P, c): return rusted(P, c, 32, 64, (96, 80, 70) if v else (76, 50, 38), -.95 if v else -.45)
def z_lfwall13a(v, P, c):   # a worn bare foot under the middle plate
    o = rusted(P, c, 128, 128, (58, 48, 38), -1.1); y, z = P[:, 1], 128-P[:, 2]; o[(y > 26) & (y < 59) & (z > 96) & (z < 105.6)] = np.clip(np.asarray(c)*2, 0, .5); return o
def z_mcityc3(v, P, c):   # cream above, olive in the middle, a striped band, grey below
    o = full(c, P); z = 128-P[:, 2]; o[(z > 47.8)] = np.asarray(c)*.42; b = (z > 67) & (z < 75); o[b] = (np.asarray(c)*(.3+.34*stripes(P, 9, -1.0)))[b]; o[z > 79.5] = lin(134, 140, 135); return o
def z_mcityc27b(v, P, c): o = full(c, P); z = 128-P[:, 2]; o[(z > 54.6) & (z < 66)] *= 1.35; return o
def z_mcityc32(v, P, c): return rusted(P, c, 128, 128, (88, 86, 80), -.95)
def z_mchangar11(v, P, c): return rusted(P, c, 128, 64, (72, 44, 30), -.75)
def z_outfactory8a(v, P, c): return rusted(P, c, 128, 128, (84, 38, 24), -.5)
def z_sopanel13(v, P, c): return rusted(P, c, 128, 64, (70, 62, 50), -.95)
def z_enwall11(v, P, c): o = rusted(P, c, 64, 128, (78, 48, 32), -.55); o[(P[:, 0] > .9) & (abs(P[:, 1]-32) < 9) & (P[:, 2] > 40)] = lin(112, 116, 118); return o   # the bar is bare metal
def z_mcityc29(v, P, c): return rusted(P, c, 128, 64, (92, 60, 40), -.5) if v else full(c, P)
def z_lfwall18a(v, P, c): return rusted(P, c, 128, 32, (62, 50, 38), -.85)
def z_r2panel2b(v, P, c): return rusted(P, c, 64, 128, (120, 62, 30), -.15)
def z_stepanel6(v, P, c): o = full(c, P); y, z = P[:, 1], 128-P[:, 2]; m = (abs(y-32) < 8.6) & (z > 8) & (z < 27) | (abs(y-32) < 10.6) & (z > 50) & (z < 65); o[m] = np.asarray(c)*.45; return o
def z_lfwall31b(v, P, c): return rusted(P, c, 128, 64, (60, 46, 36), -.7)
def z_mchangar15(v, P, c): return rusted(P, c, 128, 128, (70, 64, 58), -.6) if not v else full(c, P)
def z_enwall6(v, P, c): return rusted(P, c, 128, 128, (66, 60, 38), -.75)
def z_mcityc6_2(v, P, c):   # cream above, olive and a striped band in the middle, grey below
    o = full(c, P); z = 128-P[:, 2]; o[z > 47.8] = np.asarray(c)*.42; b = (z > 67) & (z < 79.6); o[b] = (np.asarray(c)*(.3+.34*stripes(P, 9, -1.0)))[b]; o[z > 79.8] = lin(120, 126, 121); return o
def z_sopanel9(v, P, c):   # wide dark stripes on the rail
    o = full(c, P); z = P[:, 2]; b = (z > 41.8) & (z < 58); o[b] = (np.asarray(c)*(.12+.2*stripes(P, 32, -1.0)))[b]; return o
def z_sopanel25(v, P, c): o = full(c, P); z = 128-P[:, 2]; b = (z > 106) & (z < 118) & (P[:, 1] > 14.6) & (P[:, 1] < 113.4); o[b] = (np.asarray(c)*(.7+1.1*stripes(P, 8, -1.0)))[b]; return o
def z_outfactory_new4(v, P, c): o = rusted(P, c, 480, 320, (82, 62, 48), -.35); o[P[:, 0] < -4] = lin(56, 46, 40); return o
def z_skpanel25(v, P, c): o = full(c, P); o[(P[:, 2] < 15.8) & (P[:, 0] < .22)] *= 1.9; return o   # the two trays are pale
def z_tecserver1side(v, P, c): o = full(c, P); b = P[:, 0] > .3; o[b] = lin(118, 130, 140); b &= P[:, 1] < 24.4; o[b] = (np.asarray(lin(150, 160, 170))*(.35+.65*stripes(P, 9, 1.0)))[b]; return o
def z_stepanel5a(v, P, c): return rusted(P, c, 128, 128, (84, 62, 44), -.3) if v == 'dirty' else full(c, P)
def z_stepanel5b(v, P, c): o = full(c, P); o[within(P, 40, 63.4, -2, 96)] = lin(178, 118, 14); return o   # the toothed bar is yellow
def z_sopanel2b5(v, P, c):   # pale above the ledge, dark green below, with a light band
    o = full(c, P); z = 128-P[:, 2]; o[z > 59] = lin(50, 62, 58); o[(z > 89.6) & (z < 95.8) & (P[:, 0] > .1)] = lin(80, 92, 88); return o
def z_sopanel2b4(v, P, c): o = z_sopanel2b5(v, P, c); b = within(P, 40, 87.8, 21, 52.6) & (P[:, 0] < -.5); o[b] = (np.asarray(lin(52, 64, 60))*(.8+.75*stripes(P, 12, -1.0)))[b]; return o
def z_lfwall21(v, P, c): return rusted(P, c, 64, 128, (60, 40, 30), -.6)
def z_reactorwall1a3(v, P, c):   # one kind has a dark foot, one is weathered
    if v == '5': return rusted(P, c, 128, 128, (92, 88, 70), -.85)
    o = full(c, P)
    if v == '4': o[P[:, 2] < 49.6] = lin(58, 64, 60)
    return o
def z_mcityb20(v, P, c): return rusted(P, c, 128, 128, (90, 80, 62), -.9)
def z_minwall3a(v, P, c): return rusted(P, c, 64, 128, (104, 102, 80), -.45) if v == 'yel' else full(c, P)
def z_minwall3dcut(v, P, c): return rusted(P, c, 64, 32, (104, 102, 80), -.45) if v == 'yel' else full(c, P)
def z_mcityc15(v, P, c): return full(c, P)*(.8+.4*stripes(P, 24, -1.0))
def z_lfwall32(v, P, c):   # a worn white sign: a ring under an arrow
    y, z = P[:, 1]/3, 128-P[:, 2]/3; o = full(c, P); r = np.hypot(y-32, z-97.6); a = abs(y-32); w = (r > 20) & (r < 24) & ~((z < 88) & (a > 17)); w |= (z > 46+a) & (z < 63+a*1.0) & (a < 29) & (z < 83) & (P[:, 0] > -1); w |= (z > 63) & (z < 83) & (a > 17.6) & (a < 29) & (z > 46+a)
    worn = rusted(P, (0, 0, 0), 192, 384, (255, 255, 255), .05)[:, :1]   # the paint is thin in fine flakes, never in blots
    return np.where(w[:, None], o*(.45+.55*worn)+lin(150, 154, 152)*(.55-.55*worn), o)
def z_rfwallpanel02(v, P, c): return np.where((P[:, 2] > 105.6)[:, None], lin(98, 106, 116), full(c, P))   # the steel band on top
def z_reactortrim3(v, P, c): return rusted(P, c, 896, 448, (92, 88, 80), -.7)
def z_outfactory13(v, P, c): return rusted(P, c, 64, 128, (66, 44, 34), -.05)
def z_cavwarhaz1(v, P, c): return np.where((P[:, 0] > -.6)[:, None], lin(48, 38, 14)+(np.asarray(c)-lin(48, 38, 14))*stripes(P, 16, 1.0), full(c, P)*.4)
def z_maldoor(v, P, c): o = rusted(P, c, 96, 160, (84, 40, 22), -.45); o[P[:, 2] < 7] = lin(66, 52, 24); return o
def z_sopanel28(v, P, c): o = full(c, P); b = within(P, 69, 129, 104, 111); o[b] = (np.asarray(c)*(.55+1.1*stripes(P, 9, 1.0)))[b]; return o
def z_cavwafpanel3(v, P, c): return rusted(P, c, 64, 128, (74, 50, 36), -.5)
def z_lfwall19(v, P, c): return rusted(P, c, 128, 32, (62, 54, 42), -1.0)
def z_redsky2(v, P, c): return rusted(P, c, 128, 256, (40, 27, 21), .1)
def z_outfactory8(v, P, c): return rusted(P, c, 256, 64, (52, 34, 28), -.35)
def z_girders(v, P, c):   # olive paint eaten by red rust, most at the edges of the fields and near the floor
    w = np.zeros(len(P)); y, z = P[:, 1]*2*np.pi/64, P[:, 2]*2*np.pi/256
    for k, (a, b, f) in enumerate(((1, 3, .5), (2, -5, .45), (3, 11, .4), (5, -17, .35), (9, 31, .3), (14, -47, .25), (23, 83, .2))): w += f*np.sin(a*y+b*z+k*1.7+1.3*np.sin((a+1)*y+k))
    m = ss(-.25, .35, w+.35*np.cos(z)+.15)[:, None]; return full(c, P)*(1-m)+lin(84, 37, 23)*m
def z_sopanel28a(v, P, c):   # stripes on the leaning edge, a dark plate at the foot
    o = full(c, P); z = P[:, 2]; b = z > 57.2; o = np.where(b[:, None], c*.6+(np.minimum(c*2.3, .5)-c*.6)*stripes(P, 9.4, 1.0), o); o[z < 13.4] = np.asarray(c)*.55; return o
def z_stewall4(v, P, c):   # Mars City: slate, grey and olive; the coloured ones have a white band between two fields
    o = full(c, P); z = P[:, 2]
    if v == '_mc': o[z > 100] = np.asarray(c)*(.36, .42, .5); o[z < 60.6] = np.asarray(c)*(.5, .56, .66); o[z < 52] = np.asarray(c)*(.82, .8, .52)
    elif v: o[z < 96.4] = lin(188, 190, 182); o[z < 61] = {'_yel': lin(158, 104, 28), '_grn': lin(94, 118, 104), '_blu': lin(48, 68, 92)}[v]
    return o
def z_cavwall2(v, P, c):   # rust runs down from the upper edge and gathers at the joint
    o = full(c, P); m = (np.exp(-(256-P[:, 2])/26)+np.exp(-np.abs(P[:, 2]-66)/7))[:, None]; y = P[:, 1:2]*2*np.pi/128; f = np.clip((np.sin(y*3+1)+np.sin(y*7+2)*.8+np.sin(y*13)*.6+np.sin(y*29+4)*.5)/2+.25, 0, 1); return o+(lin(96, 40, 20)-o)*np.clip(m*f*1.2, 0, .8)
def z_enwall14(v, P, c):   # warning stripes in the sunken band
    b = within(P, 13.6, 114.4, 128-105, 128-96.4) & (P[:, 0] < -1); s = ss(-.05, .05, np.sin((P[:, 1]-P[:, 2]*1.0)*2*np.pi/32))[:, None]
    return np.where(b[:, None], c*.45+(c*1.15-c*.45)*s, full(c, P))
AL, PH = 'textures/alphalabs/', 'textures/phobos/'
def z_snpanel8(v, P, c):   # two worn pale bands on the hatch
    o = full(c, P); y = P[:, 1]*128/224; x = np.minimum(y, 128-y); d = (224-P[:, 2])*128/224; b = ((d > 14) & (d < 22) & (x > 8) & (x < 24)) | ((d > 14) & (d < 34) & (abs(x-22-(d-14)*1.15) < 8.5)) | ((d > 32.6) & (d < 37) & (x > 38) & (x < 57)); o = rusted(P, o, 224, 224, (70, 60, 56), -.45); worn = rusted(P, (0, 0, 0), 112, 112, (255, 255, 255), -.1)[:, :1]; return np.where(b[:, None], o*(.35+.35*worn)+lin(136, 134, 126)*(.65-.35*worn), o)
def z_redskybuilding3(v, P, c): return rusted(P, c, 128, 256, (110, 58, 34), -.1)
def z_track(v, P, c): o = rusted(P, c, 64, 64, (88, 54, 36), -.15); o[P[:, 0] < -1.2] = lin(66, 44, 32); return o
def z_s_stairs(v, P, c): return rusted(P, c, 128, 128, (134, 116, 88), -.3)
def z_sfltrim7y(v, P, c): o = rusted(P, c, 64, 16, (78, 50, 22), -.4); o[P[:, 0] < -1.6] = lin(48, 34, 20); return o
def z_mcityb12(v, P, c): return lin(76, 74, 68)+(np.asarray(c)-lin(76, 74, 68))*stripes(P, 32, -1.0)
def z_cavfgirder2(v, P, c): return rusted(P, np.where((P[:, 1] < 5)[:, None], np.asarray(c), lin(76, 58, 46)), 16, 128, (72, 50, 38), -.75)
def z_diamondstairs(v, P, c): o = full(c, P); b = P[:, 2] < 4.2; o[b] = (lin(26, 22, 18)+(lin(172, 122, 34)-lin(26, 22, 18))*stripes(P, 5, 1.0))[b]; return o
def z_bluetex1e2(v, P, c): return rusted(P, c, 64, 128, (122, 54, 34), .15)
def z_tinnytrim(v, P, c): return rusted(P, c, 128, 32, (62, 30, 22), -.3)
def flakes(P, w, h, more=0.0): return rusted(P, (0, 0, 0), w, h, (255, 255, 255), more)[:, :1]   # 0 to 1, for paint that is thin in places
def z_pipeflange(v, P, c):   # three finishes: yellow with hazard marks, red with a dark band, black; the dirty ones have rust running down
    y, d = P[:, 1]*2, 256-P[:, 2]*2; o = full(c, P); old = v.startswith('a')
    if 'yel' in v:
        q = np.asarray(lin(196, 158, 46)); k = flakes(P, 64, 128, -.75); m = ((d > 48.5) & (d < 53)) | (((np.abs(y-17) < 2) | (np.abs(y-111) < 2)) & (d > 53) & (d < 231)) | ((d > 230.5) & (d < 233))
        o = np.where(m[:, None], q*(1-k)+o*k, o); b = (d > 233) & (d < 244); o[b] = (lin(54, 42, 28)*(1-stripes(P, 9.14, -1.0))+q*stripes(P, 9.14, -1.0))[b]
        for a in (17, 111): b = (np.abs(y-a) < 4) & (d > 74) & (d < 105); o[b] = np.where((np.sin(d[b]*2.4)+.6*np.sin(d[b]*5.1+1) > -.35)[:, None], lin(34, 30, 26), np.asarray(c))
    elif 'red' in v: b = d < 62; o[b] = np.asarray(c)*.42; m = (np.abs(np.abs(y-64)-13) < 1.2) & (d > 45) & (d < 62); o[m] = np.asarray(c)*1.3
    elif 'burn' in v: b = ss(86, 110, d+9*np.sin(y*np.pi/32)+5*np.sin(y*np.pi/16+1))*ss(244, 226, d); o = o*(1-b[:, None])+rusted(P, lin(22, 17, 14), 64, 128, (44, 28, 16), .1)*b[:, None]
    return runs(P, o, d-44) if old else o
def runs(P, o, d, rust=(104, 58, 24), w=64, long=70):   # rust that has run down the pipe from a collar at d = 0
    y = P[:, 1]*2*np.pi/w; r = sum(a*np.sin(k*y+p) for a, k, p in ((.5, 3, .4), (.45, 5, 2.1), (.4, 11, 4.0), (.35, 17, 1.2), (.3, 29, .3))); m = (ss(.55, 1.0, r)*ss(long, 4, d-26*r)*(d > -4)*.75)[:, None]; return o*(1-m)+lin(*rust)*m
def z_pipeclip(v, P, c): d = 256-P[:, 2]*2; return runs(P, full(c, P), d-40, (92, 60, 36)) if v.startswith('a') else full(c, P)
def z_pipebracket(v, P, c): d = 256-P[:, 2]*2; return runs(P, full(c, P), d-22, (112, 66, 34)) if v.startswith('a') else full(c, P)
def z_pipeholes(v, P, c):
    rust = {'02b': (112, 84, 72), '03c': (92, 58, 22), '03': (92, 58, 40), '03b': (92, 66, 30), '01': (112, 58, 44), '05': (104, 66, 48), '05b': (96, 56, 30)}.get(v, (74, 44, 34)); d = 256-P[:, 2]*2
    o = rusted(P, c, 64, 128, rust, -.5); return runs(P, o, d-52, rust, long=40)
def z_pipeworn(v, P, c): o = rusted(P, c, 32, 128, (72, 58, 44), -.7); return runs(P, o, 256-P[:, 2]*2-50, (120, 78, 28), 32, 26)
def z_cavslashtrim(v, P, c):   # a yellow band, its lower half striped
    o = rusted(P, c, 128, 32, (76, 54, 38), -.6); y, d = P[:, 1], 32-P[:, 2]; b = (d > 4.4) & (d < 11) & (y > 20.6) & (y < 127); q = lin(214, 172, 22); k = b & (d > 7.2) & (y > 58.4) & (y < 111)
    b2 = np.broadcast_to(q, P.shape).copy(); b2[k] = (lin(52, 60, 36)+(q-lin(52, 60, 36))*stripes(P, 9, 1.0))[k]; f = flakes(P, 128, 32, -.45); return np.where(b[:, None], b2*(1-f)+o*f, o)
def z_metal1(v, P, c):   # every sheet has its own height and with it its own rust
    k = np.sin(P[:, 0]*23.7+1)[:, None]*.5+.5; return rusted(P, np.asarray(c)*(1-k)+lin(88, 70, 60)*k, 128, 128, (44, 28, 20), .0)
def z_mcityc9(v, P, c):
    d = 128-P[:, 2]; o = full(c, P); o[(d > 53) & (P[:, 0] < 9)] = lin(118, 130, 120); b = (d > 61) & (d < 79.8) & (P[:, 1] > 8) & (P[:, 1] < 120); o[b] = (lin(52, 56, 44)+(lin(112, 122, 106)-lin(52, 56, 44))*stripes(P, 14, -1.0))[b]; o[(d >= 79.8) & (P[:, 1] > 8) & (P[:, 1] < 120)] = lin(78, 86, 70); low = (d > 53)[:, None]; return np.where(low, rusted(P, o, 128, 128, (84, 74, 58), -.95), o)   # the pale upper half stays clean
def z_sopanel2b2(v, P, c):
    d = 128-P[:, 2]; o = full(c, P); o[(d > 30) & (d < 65.6) & (P[:, 1] > 9) & (P[:, 1] < 119) & (P[:, 0] < -.3)] = lin(108, 109, 122); o[d > 70] = lin(60, 78, 78); b = (d > 74) & (d < 82.6); o[b] = (lin(58, 72, 70)+(lin(112, 132, 130)-lin(58, 72, 70))*stripes(P, 64, -1.0))[b]; o[(d < 25) & (P[:, 0] < -.1) & ((P[:, 1] < 17.4) | (P[:, 1] > 110.6))] = lin(150, 152, 148); return o
def z_mchangar12(v, P, c): return rusted(P, c, 128, 128, (58, 54, 50), -.3)
def z_enwall2(v, P, c): return rusted(P, c, 32, 256, (84, 62, 34), -.4)
def z_cavwafpanel1win(v, P, c): o = full(c, P); o[P[:, 0] < -1] = lin(52, 46, 42); return rusted(P, o, 64, 128, (66, 52, 42), -.45)
def z_outfactory14(v, P, c): return rusted(P, c, 128, 16, (124, 62, 42), -.05)
def z_mcitya5(v, P, c):   # pale above, a striped board, a green foot
    y, d = P[:, 1], 128-P[:, 2]; o = full(c, P); o[d > 63.8] = lin(116, 124, 114); o[(d > 100) & (P[:, 0] < -1)] = lin(92, 100, 86); o[(d > 26) & (d < 63.6) & (y > 3) & (y < 125)] = lin(200, 202, 190)
    b = (d > 64) & (d < 95.4) & (y > 3) & (y < 125); o[b] = (lin(96, 102, 98)+(lin(138, 143, 138)-lin(96, 102, 98))*stripes(P, 25.6, -1.0))[b]; return o
def z_mcityc6(v, P, c):
    d = 128-P[:, 2]; o = full(c, P); o[d > 48] = lin(136, 135, 113); b = (d > 66.6) & (d < 77); o[b] = (lin(92, 92, 80)+(lin(150, 150, 136)-lin(92, 92, 80))*stripes(P, 8, -1.0))[b]; o[d > 77] = lin(166, 172, 168); o[(d > 82) & (d < 91) & (P[:, 0] > .3)] = lin(92, 104, 128)
    o[(d > 73) & (d < 78.2) & (P[:, 0] > .6)] = lin(196, 194, 176); return o
def z_mcityc27a(v, P, c):   # plate, pale band, two hazard tags, a lighter door with labels
    y, d, x = P[:, 1], 128-P[:, 2], P[:, 0]; o = full(c, P); o[(d > 54.9) & (d < 65.7)] = lin(118, 118, 110); b = (d > 42.8) & (d < 47.2) & (x > .3); o[b] = (lin(34, 34, 32)+(lin(170, 170, 160)-lin(34, 34, 32))*stripes(P, 1.8, -1.0))[b]; o[(x > .5) & (np.hypot(y-32, d-44.8) < 3.6)] = lin(206, 206, 198)
    o[(d > 80) & (d < 119.4)] = lin(120, 130, 128); t = (d > 91) & (d < 119) & (x > .25); o[t & ((y < 12) | (y > 52))] = lin(118, 40, 34); o[t & (y > 28) & (y < 38)] = lin(192, 188, 178); return o
def z_minpanel1w(v, P, c):   # a warning sign in a striped frame
    y, d, x = P[:, 1], 128-P[:, 2], P[:, 0]; o = full(c, P); g = (d > 26.8) & (d < 84.8) & (y > 8.8) & (y < 55.2) & ((x < -2.6) | (d > 66.6) & (d < 79.6) & (y > 22.8) & (y < 41.2)); o[g] = lin(*{'': (88, 88, 91), '_g': (112, 112, 115)}.get(v, (150, 150, 153)))
    b = (x < -1.6) & (x > -2.8) & (d > 35) & (d < 54) & (y > 16) & (y < 48); o[b] = (lin(24, 34, 26)+(lin(186, 172, 48)-lin(24, 34, 26))*stripes(P, 4.6, 1.0))[b]; i = b & (d > 38.2) & (d < 50.4) & (y > 19) & (y < 45); o[i] = lin(96, 96, 96)
    o[i & (d > 41) & (d < 48.4) & (y > 21.4) & (y < 42.6)] = lin(22, 84, 48); r = np.hypot(y-25.6, d-44.7); o[i & (r < 3) & (r > 2.3)] = lin(178, 196, 40); o[i & (d > 42) & (d < 47.4) & (y > 30.4) & (y < 41.6)] = lin(178, 196, 40); o[i & (d > 43) & (d < 46.4) & (y > 31.6) & (y < 40.4) & (np.sin(d*5.4) > .1)] = lin(26, 40, 26)
    k = (d-42.9)/3; o[i & (k > 0) & (k < 1) & (abs(y-25.6) < k*1.7)] = lin(178, 196, 40); return o
def z_sopanel1(v, P, c):   # the fourth board is striped, the last one olive
    d, x = 128-P[:, 2], P[:, 0]; o = full(c, P); b = (d > 74) & (d < 98.4); o[b] = (lin(60, 64, 72)+(lin(98, 102, 112)-lin(60, 64, 72))*stripes(P, 32, -1.0))[b]; o[b & (x > .7)] = lin(178, 180, 180); o[d > 98.4] = lin(62, 66, 54); return o
def z_reactorwall1(v, P, c): return rusted(P, c, 128, 128, (72, 62, 50), -.35)
def z_lfwall14b(v, P, c): o = full(c, P); o[P[:, 2] < 53] = lin(56, 60, 57); return rusted(P, o, 64, 128, (74, 58, 46), -.6)
def z_yelhaz2(v, P, c): f = flakes(P, 64, 64, -.35); return full(c, P)*(1-f)+lin(70, 42, 26)*f
def z_lfwall13c(v, P, c):   # upper board, the two below it, the painted band at the foot
    d, x = 128-P[:, 2], P[:, 0]; o = full(c, P); band = {'_al': (92, 84, 48), '2': (118, 98, 88), '_pj': (168, 164, 158), '': (84, 84, 82)}[v]; o[(d > 99.8) & (d < 113.2)] = lin(*band)
    if v == '_pj': o[(d > 36) & (d < 68)] = lin(8, 38, 26)
    return rusted(P, o, 128, 128, {'2': (62, 40, 34), '_al': (46, 42, 38)}.get(v, (78, 52, 38)), -.85)
def z_outfactory7(v, P, c): o = full(c, P); o[P[:, 2] < 30] = lin(136, 108, 92); o[(P[:, 2] > 90) & (P[:, 0] < -3)] = lin(64, 46, 38); return rusted(P, o, 128, 128, (92, 62, 52), -.35)
def z_mcityc26(v, P, c): d = 128-P[:, 2]; o = full(c, P); o[d > 80] = lin(162, 172, 168); o[d > 119.8] = lin(94, 96, 84); return o
def z_minwall9(v, P, c):   # armour boards, a pale top and column, bare brown metal between them
    y, d, x = P[:, 1], 128-P[:, 2], P[:, 0]; pale, bare = {'': ((148, 164, 156), (98, 93, 85)), '_blu': ((116, 122, 128), (98, 93, 85)), '_mc': ((60, 63, 66), (80, 84, 83))}[v]; o = full(c, P); top = (y < 52) & (d < 25.2); o[top | (y > 96)] = lin(*pale); o[top & (d > 11.6) & (y < 37.6)] = lin(*bare)
    o[(y > 96) & (d > 75.6) & (d < 96)] = lin(*bare); i = (x < 0) & (y > 107) & (y < 117.2); s = i & (d < 31.8); o[s] = (lin(66, 66, 64)+(lin(128, 128, 124)-lin(66, 66, 64))*stripes(P, 9, -1.0))[s]; l = i & (d > 35.6) & (d < 49); o[l] = lin(196, 196, 188); o[l & (y > 109) & (y < 115.4) & (d > 41) & (d < 47.6) & (np.sin(d*5) > 0)] = lin(80, 80, 78); o[l & (d > 37) & (d < 39) & (y > 109) & (y < 115.4)] = lin(40, 40, 40)
    o[(y > 107.4) & (y < 117.2) & (d > 111.8) & (d < 118.4) & (x > .15)] = lin(148, 98, 44); return o
def z_mchangar8(v, P, c): return rusted(P, c, 64, 64, (108, 62, 46), -.1)
def z_mcityc4(v, P, c):
    y, d, x = P[:, 1], 128-P[:, 2], P[:, 0]; o = full(c, P); o[d > 80] = lin(172, 180, 175); o[d > 119.8] = lin(88, 90, 85); l = (d > 112.4) & (d < 118) & (y > 3.8) & (y < 12.4) & (x > .1); o[l] = lin(206, 204, 198); o[l & (d < 113.8)] = lin(140, 44, 34); o[l & (y > 5) & (y < 11.4) & (d > 114.6) & (np.sin(d*6) > .2)] = lin(70, 70, 70); return o
def mcfoot(o, P):   # ledge, kick board and its label colours
    d = 128-P[:, 2]; o[(d > 80) & (d < 120.2)] = lin(122, 132, 130); return d
def z_mcityc31(v, P, c):
    y, x = P[:, 1], P[:, 0]; o = full(c, P); d = mcfoot(o, P); a = v == 'a'; k = (d > 6) & (d < 74.6) & (x > -1.3); e = ((abs(y-16.1) < 7.6) | (abs(y-47.9) < 7.6)) & ((d < 22.4) | (d > 31.9) & (d < 48) | (d > 58.2)) & k; o[e] = lin(166, 104, 26) if a else lin(92, 99, 88)
    u = (d-np.where(d < 24, 6.4, np.where(d < 50, 32, 58.4))); g = e & (u > 4) & (u < 12) & ((u < 5.6) | (u > 10.4) | (abs(abs(y-32)-15.9) > 5)); o[g] = lin(112, 112, 106) if a else lin(98, 103, 96)
    s = (abs(y-32) < 7.4) & ((d < 36.8) | (d > 43.8)) & k; q = stripes(P, 8.4, 1.0); o[s] = ((lin(78, 82, 30)+(lin(170, 108, 26)-lin(78, 82, 30))*q) if a else (lin(82, 87, 82)+(lin(104, 108, 102)-lin(82, 87, 82))*q))[s]; b = s & (abs(y-32) > 5.4) & (x > .7); o[b] = lin(114, 114, 108) if a else lin(96, 101, 95)
    t = (d-61.6)/6; w = abs(y-32); h = s & (t > 0) & (t < 1) & (w < t*3.6) & ((w > t*3.6-1) | (t > .86)); o[h] = lin(186, 62, 22); o[(d > 93) & (d < 103.4) & (abs(y-32) < 22.6) & (x > .1)] = lin(112, 122, 104); return o
def z_mcityc27(v, P, c):
    y, x = P[:, 1], P[:, 0]; o = full(c, P); d = mcfoot(o, P); o[(d > 55) & (d < 66) & (y > 14.4) & (x > .45)] = lin(120, 119, 110); t = (x > .25) & (d > 91); l = t & (y > 20.6) & (y < 42.4) & (d < 98.6); o[l] = lin(176, 174, 172); o[l & (d < 94.6)] = lin(136, 46, 44); o[l & (y > 22) & (y < 41) & (d > 95.2) & (np.sin(d*5.4) > .2)] = lin(96, 94, 96)
    o[t & (abs(y-31.8) < 3.4) & (d > 108.8) & (d < 117.4)] = lin(190, 146, 82); o[t & (y > 50.4) & (y < 56.4) & ((d < 95) | (d > 116.8))] = lin(128, 48, 48); return o
def z_mcityb23(v, P, c):   # hazard tags at the sides
    y, d = P[:, 1], 64-P[:, 2]; o = rusted(P, c, 128, 64, (96, 78, 52), -1.05); w = abs(y-64); b = (w > 47.6) & (w < 52) & (d > 25.2) & (d < 38.8) & (P[:, 0] > 0); o[b] = lin(206, 206, 196); i = b & (w > 48.3) & (w < 51.2) & (d > 25.9) & (d < 38.1); o[i] = (lin(84, 84, 76)+(lin(158, 158, 146)-lin(84, 84, 76))*stripes(P, 5, -1.0))[i]; return o
def z_gotbwall4b(v, P, c): d = 128-P[:, 2]; o = full(c, P); o[d < 32] = lin(32, 43, 60); o[d > 95.8] = lin(82, 90, 96); return o
def z_skpanel13(v, P, c): d = 128-P[:, 2]; o = full(c, P); o[((d < 17) | (d > 109)) & (P[:, 0] > -.4)] = lin(162, 164, 163) if v else lin(110, 112, 111); return o
def z_skpanel7(v, P, c):   # a pale tag with small signs
    y, d = P[:, 1], 128-P[:, 2]; o = full(c, P); t = (d > 72.2) & (d < 75) & (y > 3) & (y < 15) & (P[:, 0] > -1.3); o[t] = lin(176, 184, 180); o[t & (np.hypot(y-10.6, d-73.6) < 1.1)] = lin(150, 44, 34); o[t & (abs(y-13.6) < .9) & (abs(d-73.6) < 1)] = lin(30, 32, 32); return o
def z_enwall10(v, P, c):   # brown struts round the pale ring
    y, d = P[:, 1], 128-P[:, 2]; o = full(c, P); o[(P[:, 0] < -1.4) & (P[:, 0] > -3)] = lin(70, 68, 58); return o
def z_cables(v, P, c, name, col, w, h):   # each kind of cable has its own colour, worn where they rub
    k = cables.kinds(name, P); o = np.stack([lin(*q) for q in col])[k]; n = .5+.5*np.sin(P[:, 1]*2*np.pi/w*5+k*2.1)*np.sin(P[:, 2]*2*np.pi/h*3+k); return o*(.82+.3*n[:, None])
def z_hoser5(v, P, c): return (.72+.5*cables.braid(P))[:, None]*z_cables(v, P, c, 'hoser5', {'': ((30, 30, 31), (74, 54, 28), (84, 84, 86)), '6': ((172, 20, 24), (146, 96, 48), (54, 48, 74))}[v], 128, 64)
def z_gohoser(v, P, c): return z_cables(v, P, c, 'gohoser', {'y': ((182, 172, 20), (184, 106, 26), (124, 26, 32)), 'b': ((28, 84, 122), (48, 74, 78), (34, 98, 140))}[v], 128, 32)
def z_cpupanels1a(v, P, c):   # striped tag in the middle of the case
    y, d = P[:, 1], 64-P[:, 2]; o = full(c, P); t = (P[:, 0] > 0) & (y > 11.4) & (y < 20.6) & (d > 15) & (d < 20.6); o[t] = (lin(26, 26, 24)+(lin(222, 216, 184)-lin(26, 26, 24))*stripes(P, 3.2, -1.0))[t]; return o
def z_conpanel1(v, P, c):   # striped tag in the slot
    y, d = P[:, 1], 64-P[:, 2]; o = full(c, P); t = (P[:, 0] > -.6) & (P[:, 0] < -.2) & (y > 5.4) & (y < 8.6) & (d > 5) & (d < 16.4); o[t] = (lin(60, 60, 60)+(lin(224, 158, 34)-lin(60, 60, 60))*stripes(P, 5, 1.0))[t]; return o
def z_minpanel1(v, P, c):   # the tray, two of the EnPro ones have a striped label in it
    x, y, d = P[:, 0], P[:, 1]*2, 64-P[:, 2]*2; o = full(c, P); t = (x < -1.6) & (y > 18) & (y < 110) & (d > 19) & (d < 42); o[t] = lin(52, 53, 52) if v[:1] != 'e' else lin(36, 36, 35)
    if v[-1:] == 'h': t &= (y > 21) & (y < 107) & (d > 22) & (d < 39); o[t] = (lin(16, 16, 15)+(lin(150, 86, 26)-lin(16, 16, 15))*stripes(P, 9.6, -1.0))[t]
    return o
def z_boxpanel6(v, P, c): return rusted(P, c, 64, 64, (92, 52, 34) if not v else (44, 32, 22), -.1)
def z_sopcrate(v, P, c):   # shipping labels, the orange crate has a white band
    s = 128/96; y, d, x = P[:, 1]*s, (96-P[:, 2])*s, P[:, 0]; o = full(c, P); saw = v == 'saw'
    if saw: o[(d > 30) & (d < 46.4) & (x > -.6)] = lin(150, 132, 118)
    l = (y > 16.2) & (y < 47.8) & (d > 12.8) & (d < 28) & (x > .05); o[l] = lin(112, 54, 22) if saw else lin(118, 148, 142); r = np.sin(d*4.4) > .1; o[l & (d > 21.4) & (d < 26.6) & (y > 18) & (y < 38) & r] = lin(66, 74, 70); b = l & (y > 40) & (y < 45.6) & (d > 15) & (d < 20.6); o[b] = lin(60, 72, 70)
    q = (y > 23.2) & (y < 41.6) & (d > 51.6) & (d < 58.2) & (x > 0); o[q] = lin(170, 170, 156); o[q & (d > 54.8) & (d < 57.4) & (y > 24) & (y < 33.6)] = lin(96, 92, 58); o[q & (y > 34.6) & (d > 54.8)] = lin(44, 44, 38); o[q & (d > 52.4) & (d < 54) & (y > 24) & (y < 35) & (np.sin(y*3.4) > -.2)] = lin(50, 54, 50)
    z = (x > -.3) & (d > 80) & (d < 85.4) & (y > 24.4) & (y < 39.6) & (np.sin(y*5.1)+np.sin(y*9.7) > 0); o[z] = o[z]*1.7; g = (x > -.3) & (d > 105.6) & (d < 110.8) & ((abs(y-20.8) < 3.8) | (abs(y-44) < 3.8)); o[g] = lin(150, 70, 30) if saw else lin(112, 132, 128); return o
def z_servertex1(v, P, c):   # blue doors, grey green columns, pale cabinets, a brown side
    s = 128/96; y, d, x = P[:, 1]*s, (96-P[:, 2])*s, P[:, 0]; o = full(c, P); o[y < 74] = lin(52, 72, 88); o[(y > 41) & (y < 62.4) & (x > -.2) & (d < 119)] = lin(98, 110, 102); o[(y > 130) & (y < 191.4)] = lin(108, 106, 98); o[(y > 191.4) & (y < 234) & (d < 64)] = lin(94, 90, 78)
    w = (y > 86) & (y < 113) & (d > 10) & (d < 28) & (x < -.2); o[w] = (lin(26, 26, 24)+(lin(96, 96, 88)-lin(26, 26, 24))*stripes(P, 8.4, -1.0))[w]; return o
def z_floorslots(v, P, c): return rusted(P, c, 64, 64, (66, 52, 42), -.55)
def z_deck(v, P, c):   # broad bands in two greys across each plate; the big plate is worn or rusty all over
    if v == '': b = np.floor(P[:, 2]/6.4).astype(int) % 2 == 0; o = full(c, P); o[b] *= .72; return o
    return rusted(P, c, 128, 128, {'a': (84, 52, 38), 'c': (62, 42, 26), 'f': (128, 92, 58)}[v], {'a': -.2, 'c': -.3, 'f': -.95}[v])
def z_hexfloor(v, P, c):   # the sunk fields are rusty, the ribs and rims worn clean
    d = P[:, 0] < -.3; o = rusted(P, c, 128, 128, (104, 66, 36) if not v else (84, 52, 40), -.45); r = np.tile(np.asarray(lin(84, 56, 34) if not v else lin(58, 44, 38)), (len(P), 1)); o[d] = r[d]; return o
def z_treadplate(v, P, c): o = rusted(P, c, 64, 64, (84, 46, 32), -.5); b = P[:, 0] > .05; o[b] = lin(150, 118, 100); return o
def z_floorgrate(v, P, c): return rusted(P, c, 64, 64, (92, 46, 32) if v == 'r' else (100, 56, 34) if v == 'cav' else (66, 54, 46), {'r': -.05, 'cav': -.05, 'a': -.9}.get(v, -.6))
def z_bigplate(v, P, c): return rusted(P, c, 128, 128, (64, 50, 40), -.6)
def z_grill(v, P, c): return rusted(P, c, 32, 32, (104, 62, 34) if v else (56, 54, 48), -.25 if v else -.8)
def z_bargrate(v, P, c): return rusted(P, c, 64, 64, (66, 40, 28), -.35)
def z_rustslots(v, P, c): return rusted(P, c, 64, 64, {'4': (112, 60, 38), '3': (52, 40, 26), '2': (62, 66, 50)}[v], -.3)
def z_hexplates(v, P, c): return rusted(P, c, 64, 64, (62, 40, 34), -.25)
def z_clampgrate(v, P, c): return rusted(P, c, 64, 64, (108, 62, 24), -.15)
def z_ribmat(v, P, c): o = full(c, P); o[(P[:, 0] < -.26)] *= .8; return o
def z_discfloor(v, P, c):   # greener plates between grey bands
    o = full(c, P)
    if not v: d = (64-P[:, 2])*464/64; b = ((d > 50) & (d < 176)) | ((d > 283) & (d < 410)); o[b] = lin(96, 104, 104)
    return o if not v else rusted(P, o, 64, 64, (76, 54, 42), -.5)
def z_slotfloor(v, P, c): return rusted(P, c, 64, 64, (58, 48, 42), -.9)
def holes(P):   # 0 to 1, the fine holes of ghofloor1c in ten fields
    x, d = P[:, 1]*7.25, (64-P[:, 2])*7.25; k = np.floor(d/8.2); a = (x/8.2+.5*(k % 2)) % 1-.5; b = d/8.2 % 1-.5
    f = np.zeros(len(P), bool)
    for x0, x1 in ((40, 106), (120, 186), (200, 264), (280, 346), (360, 426)): f |= (x > x0) & (x < x1) & (((d > 41) & (d < 189)) | ((d > 271) & (d < 419)))
    return ss(.34, .24, np.hypot(a, b))*f*(P[:, 0] > -.1)
def z_holeplate(v, P, c): return np.asarray(c)*(1-.8*holes(P)[:, None])
def ovals(P):   # 0 to 1, the dimples of cavfloorflat1, small because so many
    y, d = P[:, 1], 64-P[:, 2]; k = np.floor(d/3.6); a = (y/4.2+.5*(k % 2)) % 1-.5; b = d/3.6 % 1-.5; m = np.abs(y-64)
    return ss(.38, .27, np.hypot(a, b*1.15))*(m > 5)*(m < 57)*(np.abs(d-32) < 25)*(P[:, 0] > -.1)
def z_hingeplate(v, P, c): return rusted(P, c, 128, 64, (96, 58, 44) if not v else (104, 72, 38), -.75)*(1-.55*ovals(P)[:, None])
def z_liftpad(v, P, c):   # the outer field a little paler than the sunk one
    o = rusted(P, c, 128, 128, (58, 52, 45), -1.2); o[P[:, 0] < -.4] *= .72; return o
def z_fiveboards(v, P, c):
    d = (128-P[:, 2])*7.5; o = full(c, P); o[d < 179] = lin(108, 112, 110); y = (d > 366) & (d < 554); k = (d > 554) & (d < 742); o[y] = lin(196, 140, 30); o[y] *= (1-.14*stripes(P, 24, -1.0))[y]
    o[k] = (lin(38, 41, 47)+(lin(68, 71, 77)-lin(38, 41, 47))*stripes(P, 24, -1.0))[k]; o[d > 742] = lin(54, 56, 44); o[k & (P[:, 0] > .12)] = lin(150, 152, 154); return o
def z_chutewall(v, P, c): return rusted(P, c, 64, 256, (84, 64, 52), -.5)
def z_crosscover(v, P, c): return np.asarray(c)*(1-.16*flakes(P, 128, 128, -.3))
def z_pipeouter(v, P, c):   # weathered in soft patches of olive and grey, not in hard flakes
    k = .5*flakes(P, 32, 128, .1); o = full(c, P)*(1-k)+np.asarray(lin(84, 86, 62))*k; k = .6*flakes(P+np.array([0, 9.0, 37.0]), 32, 128, -.4); o = o*(1-k)+np.asarray(lin(116, 74, 46))*k; return runs(P, o, 256-P[:, 2]*2-24, (118, 72, 42), 32, 60)
def z_pipegrip(v, P, c):   # a red and white band on the collar and a green line below it
    o, d = full(c, P), 256-P[:, 2]*2; o[(d < 43) & (P[:, 0] > .2)] = lin(70, 72, 68); b = (d > 6) & (d < 20); o[b] = (lin(206, 200, 184)+(lin(176, 62, 44)-lin(206, 200, 184))*stripes(P, 5.333, -1.0))[b]; o[(d > 54) & (d < 56) & (P[:, 0] < .1)] = lin(84, 122, 100); return o
def z_pipebraid(v, P, c): return runs(P, rusted(P, c, 32, 128, (88, 62, 46), .1), 256-P[:, 2]*2-44, (104, 62, 40), 32, 90) if v == 'dirt' else full(c, P)
def z_pipelattice(v, P, c): return rusted(P, c, 128, 256, (66, 34, 26), -.45)
def z_twinblind(v, P, c): return np.asarray(c)*(1-.3*flakes(P, 128, 64, -.62))
def z_sheetbay(v, P, c):   # no two sheets came from the same roll
    y = np.floor(P[:, 1]/256*960/169).astype(int); n = np.where(P[:, 0] > -1.8, y, y+7); return np.asarray(c)*(.86+.24*((n*7) % 5)/4)[:, None]*(1-.12*flakes(P, 256, 256, -.6))
def z_valvebay(v, P, c): return rusted(P, c, 384, 128, (120, 106, 102), -.35)
def z_oddplates(v, P, c): return rusted(P, c, 128, 128, (104, 74, 52), .0)
def z_halfgrate(v, P, c):   # hazard paint on one half of the bar
    o = full(c, P); y = P[:, 1]; b = (y > 16) & (y < 17.4) & (P[:, 2] > 2) & (P[:, 2] < 22) & (P[:, 0] > -.05); o[b] = (lin(34, 32, 30)+(lin(150, 88, 48)-lin(34, 32, 30))*stripes(P, 2.0, -1.0))[b]; return o
def z_honeyplates(v, P, c): return rusted(P, c, 128, 128, (60, 48, 40), -.9)
def z_treadhatch(v, P, c):   # the frame beside the lid in its three finishes
    o = rusted(P, c, 64, 128, (98, 66, 46) if v == 'r' else (62, 44, 38), -.2 if v == 'r' else -.7)
    if v == 'haz': y = np.abs(P[:, 1]-32); b = y > 20; o[b] = (lin(26, 25, 22)+(lin(176, 140, 26)-lin(26, 25, 22))*stripes(P, 9.14, 1.0))[b]
    return o
def z_sunkpipe(v, P, c):
    o = rusted(P, c, 32, 64, (72, 60, 52), -.4); b = P[:, 1] > 23; k = P[:, 1] < 10
    if v == 'g': o[b] = rusted(P, lin(150, 116, 30), 32, 64, (92, 70, 28), -.4)[b]
    if v == 'b': o[k] = rusted(P, lin(66, 74, 66), 32, 64, (92, 62, 48), .1)[k]
    return o
def z_meshplate(v, P, c):   # the wires carry the rust
    o = rusted(P, c, 64, 64, (116, 74, 52), -.35); b = (P[:, 0] > -.17) & (np.abs(P[:, 1]-32) < 27.6) & (np.abs(P[:, 2]-32) < 27.6); o[b] = (np.asarray(o)*.35+lin(142, 92, 62)*.65*(1-.35*flakes(P, 64, 64, -.2)))[b]; return o
def z_quadtile(v, P, c):   # soft grey joints
    o = full(c, P); b = P[:, 0] < -.12; o[b] = lin(128, 131, 120); return o
def z_ribframe(v, P, c):
    o = rusted(P, c, 16, 32, (92, 84, 72), -.7); b = P[:, 1] > 13.1; o[b] = lin(110, 104, 82); return o
def z_louvrewall(v, P, c):   # the bent rails are bare grey, the boards blue
    o = full(c, P); b = np.abs(P[:, 1]-56) > 39.2; o[b] = lin(150, 151, 150); return o*(1-.18*flakes(P, 112, 102, -.35))
def z_hatchlane(v, P, c):   # the lane is brown, the pads green-grey
    o = full(c, P); x = P[:, 1]; b = (x > 37.4) & (x < 81.8); o[b] = lin(64, 60, 51); return o*(1-.25*flakes(P, 128, 128, -.3))
def z_slotstep(v, P, c):
    o = rusted(P, c, 128, 16, (84, 62, 44), -.6); y, d = P[:, 1]*7.8125, 125-P[:, 2]*7.8125; b = (d > 93) & (d < 117) & (y > 130) & (y < 870) & (P[:, 0] < -.05) & (P[:, 0] > -.3); o[b] = (lin(48, 38, 32)+((lin(170, 112, 38) if v == 'b' else lin(126, 88, 34))-lin(48, 38, 32))*stripes(P, 12.8, 1.0))[b]; return o
def z_chevronstep(v, P, c):   # two shades that meet in the middle
    o = full(c, P); y, d = P[:, 1]*15.625, 250-P[:, 2]*15.625; b = (P[:, 0] < -.35) & (P[:, 0] > -.7) & (y > 130) & (y < 880); Q = np.array(P); Q[:, 1] = 32-np.abs(P[:, 1]-32); o[b] = (lin(84, 88, 90)+(lin(118, 124, 127)-lin(84, 88, 90))*stripes(Q, 8.0, -1.0))[b]; return o
def z_liftdeck(v, P, c):   # the ring around the hatch is white
    o = full(c, P); y, d = P[:, 1]*2.5, 640-P[:, 2]*2.5; b = P[:, 0] > .05; w = (y+d-644)/1.414; t = (y-d)/1.414; b &= (np.abs(t) < 128) & (np.abs(w) < 236) & ~((y > 392) & (d < 260)); o[b] = lin(186, 190, 184); b = P[:, 0] > .05
    for a, e in ((142, 142), (372, 132), (508, 268), (162, 370), (272, 478), (498, 498)): o[b & (np.hypot(y-a, d-e) < 17)] = lin(168, 172, 166)
    b = P[:, 0] < -.9; o[b] = lin(50, 54, 56); return o*(1-.12*flakes(P, 256, 256, -.5))
def z_ringpipe(v, P, c):   # hazard stripes above the lower band
    o = rusted(P, c, 32, 256, (150, 140, 118), -1.1); d = (256-P[:, 2])*2.5; b = (d > 511) & (d < 552); o[b] = (lin(150, 146, 140)+(lin(212, 212, 206)-lin(150, 146, 140))*stripes(P, 6.4, 1.0))[b]; return o
def z_storehatch(v, P, c):   # chipped blue, a white emblem, a yellow label and a red and white bar at the foot
    o = rusted(P, c, 64, 128, (74, 48, 36), -.6); y, d = P[:, 1]*7.734, 990-P[:, 2]*7.734; b = (d > 826) & (d < 876) & (y > 66) & (y < 430) & (P[:, 0] > -.6); o[b] = (lin(132, 122, 110)+(lin(140, 66, 40)-lin(132, 122, 110))*stripes(P, 9.14, -1.0))[b]
    b = (y > 178) & (y < 322) & (d > 236) & (d < 342) & (P[:, 0] > -.36) & ~((d > 252) & (d < 258)) & ~((d > 272) & (d < 279)); o[b] = lin(140, 136, 116); b = (y > 341) & (y < 411) & (d > 295) & (d < 347); o[b] = lin(168, 128, 34); return o
def z_ventlocker(v, P, c):
    o = rusted(P, c, 64, 128, (118, 66, 34) if v == 'r' else (92, 84, 70), .05 if v == 'r' else -1.0); y, d = P[:, 1]*7.734, 990-P[:, 2]*7.734
    orange = lin(176, 108, 52) if v == 'r' else lin(186, 116, 62)
    b = (((y > 30) & (y < 180) & (d > 150+(y-60)*.3) & (d < 258-(y-30)*.35)) | ((y > 30) & (y < 96) & (d > 34) & (d < 170)) | ((y > 300) & (y < 462) & (d > 120+(462-y)*.55) & (d < 258-(462-y)*.4))); o[b] = (lin(62, 72, 64)+(orange-lin(62, 72, 64))*stripes(P, 7.0, -1.0))[b]
    b = (y > 58) & (y < 140) & (d > 296) & (d < 344); o[b] = lin(84, 122, 138); b &= ((y-62) % 38 < 32) & ((d-300) % 22 < 18) & (y < 136); o[b] = lin(150, 160, 160); return o   # a worn blue label
def z_plankgate(v, P, c):   # the planks carry a worn pattern of broad stripes
    o = full(c, P); d = 660-P[:, 2]*5.156; b = (d > 133) & (d < 562); o[b] = (np.asarray(c)*(.78+.22*stripes(P, 18.28, -1.0)))[b]; return o
def z_greenniche(v, P, c): return rusted(P, c, 64, 128, (128, 84, 62), -.5)
def z_stackplates(v, P, c):
    o = full(c, P); d = 660-P[:, 2]*5.156; b = (d > 380) & (d < 508); o[b] = (lin(62, 64, 80)+(lin(108, 112, 124)-lin(62, 64, 80))*stripes(P, 16.0, -1.0))[b]; o[d > 508] = lin(52, 54, 42); return o
def z_washpanel(v, P, c): return full(c, P)*(1-.25*flakes(P, 128, 128, -.5))
def z_toothsill(v, P, c):   # a hazard bar on both sides of the block
    o = rusted(P, c, 128, 32, (112, 96, 82), -.3); y, d = np.abs(P[:, 1]*6.78-434), 217-P[:, 2]*6.78; b = (y > 48) & (y < 186) & (d > 138) & (d < 164) & (P[:, 0] > -.3); o[b] = (np.asarray(c)+(lin(150, 120, 56)-np.asarray(c))*.6*stripes(P, 5.333, 1.0))[b]; return o
def z_lidsill(v, P, c): return rusted(P, c, 128, 32, (124, 122, 112), -.55)
def z_ribfactory(v, P, c):
    o = rusted(P, c, 128, 128, (128, 88, 66), -.3); y, d = P[:, 1]*1.703, 218-P[:, 2]*1.703; b = (y > 23) & (y < 58) & (d > 16) & (d < 24); o[b] = (lin(40, 36, 30)+(lin(150, 134, 44)-lin(40, 36, 30))*stripes(P, 4.0, -1.0))[b]; return o
def z_tubetrim(v, P, c):   # hazard paint on the cover, on the two rails as well, or rust alone
    if v == 'r': return rusted(P, c, 128, 16, (150, 74, 46), .0)
    o = full(c, P); d = 125-P[:, 2]*7.81; k = stripes(P, 14.2, -1.0); on = np.ones(len(P), bool) if v == '' else (d > 26) & (d < 99); o[on] = (lin(46, 36, 26)+(lin(150, 142, 30)-lin(46, 36, 26))*k)[on]; return o*(1-.35*flakes(P, 128, 16, -.5))
def z_covertrim(v, P, c): return z_tubetrim(v, P, c)
def z_scratchbar(v, P, c):   # thin dark scratches that cross at all angles, the period of each fits the picture
    o = full(c, P); y, z = P[:, 1]*2*np.pi/128, P[:, 2]*2*np.pi/32; m = np.zeros(len(P))
    for k, (a, b) in enumerate(((3, 2), (7, -3), (11, 1), (5, 4), (17, -5), (13, 6))):
        t = np.abs(np.sin((a*y+b*z)*.5+.9*np.sin(y*2+k)+.5*np.sin(z+y*3+k*2))); m = np.maximum(m, ss(.035, .008, t)*ss(.1, .5, np.sin(y*(k+2)+z*2+k*1.3)+.3*np.sin(z*3-y*5)))
    e = ss(3.2, .5, np.minimum(P[:, 2], 32-P[:, 2])+1.2*np.sin(y*19)+.7*np.sin(y*43)); m = np.clip(m*(1 if v == '' else .5)+e*.8, 0, 1)[:, None]; return o*(1-m)+lin(70, 50, 20)*m
def z_studlid(v, P, c): return rusted(P, c, 32, 64, (70, 44, 32), -.35)
def z_treadplate2(v, P, c): o = rusted(P, c, 64, 64, (58, 54, 44), -.7); b = P[:, 0] > .05; o[b] = np.clip(np.asarray(c)*1.35, 0, .5); return o
def z_haz(v, P, c):   # Marine Command's long wall in yellow or blue: a coloured top with or without stripes, a pale plate, two dark bands
    q = lambda y0, y1: px(P, 72, y0, 952, y1, s=8); o = np.tile(np.asarray(lin(150, 148, 150)), (len(P), 1)); d = lin(62, 82, 108) if v == 'blu' else lin(152, 110, 34); a = q(-30, 252); o[a] = np.asarray(c)
    if v:
        b = q(126, 252); o = np.where(b[:, None], np.asarray(d)*.9+(np.asarray(c)-np.asarray(d)*.9)*stripes(P, 25, -1.0), o); o[q(252, 270)] = lin(214, 150, 16)
    o[q(270, 508)] = lin(208, 210, 200); o[q(536, 604)] = d; o[q(734, 940)] = d; return o
def z_post20c(v, P, c):   # a rusty orange edge around the dark locker
    o = rusted(P, c, 32, 128, (62, 44, 34) if v != 'a' else (74, 48, 30), -.75); y, z = P[:, 1], P[:, 2]
    if not v: e = (y < 3.4) | (y > 28.6) | (z < 8.5) | (z > 121.5); o[e] = rusted(P, lin(126, 70, 34), 32, 128, (60, 40, 30), -.5)[e]
    return o
def z_stecolumn1m(v, P, c): b = px(P, -20, 388, 276, 636, s=8); return np.where(b[:, None], lin(82, 88, 96)+(lin(112, 118, 126)-lin(82, 88, 96))*stripes(P, 8, -1.0), full(c, P))
def z_lfwall18r(v, P, c): return rusted(P, c, 128, 32, (64, 44, 46), -.45)
def z_gotgimwall2l(v, P, c):   # covers and tanks in slightly different greys, as if they came from different works
    o = full(c, P); y, d = P[:, 1]*2, 256-P[:, 2]*2
    for x0, y0, x1, y1, k in ((111, 7, 178, 41, 1.2), (280, 11, 434, 43, .8), (154, 51, 190, 82, 1.2), (126, 103, 246, 184, .8), (60, 205, 172, 250, .82), (232, 167, 346, 246, .84), (413, 180, 512, 208, 1.12), (579, 154, 621, 186, 1.2), (857, 9, 917, 57, 1.1), (921, 94, 1030, 124, .84), (962, 131, 1008, 191, .8), (720, 18, 750, 102, 1.16)):
        o[(y > x0) & (y < x1) & (d > y0) & (d < y1)] *= k
    return o
def grid(w, h, n=32): return [(1, y) for y in range(n, w, n)]+[(2, z) for z in range(n, h, n)]

# colour of the picture's copies: name -> (pictures, paint, structure)
# the pipe sets are often mirrored in the levels, so their labels read the same both ways
BF = 'textures/base_floor/'
HE, CA = 'textures/hell/', 'textures/caves/'
GREY, STEEL, E13 = (96, 95, 91), (92, 95, 100), EN+'enwall13'
PANELS = {
    'enwall13': dict(make=('enwall13', 'panel'), size=(40, 160), rusty=3, cuts=[(2, 45), (2, 83), (2, 121)], looks={
        '': ([E13+'b'], (104, 58, 32), (80, 74, 66)), 'a': ([E13+'a'], (62, 60, 58), (74, 70, 64)), '_o': ([E13], (82, 76, 46), (126, 122, 116)),
        'c': ([E13+'c'], (58, 68, 74), (72, 80, 84)), '_al': (['textures/alphalabs/a_enwall13c'], (34, 58, 72), (56, 68, 76))},
        decals=[('MIXOM', '+x', 15.4, 6.2, 3.0, T), ('E-13', '+x', 9.0, 25.95, 1.6, W), ('4 x 118 KV', '+x', 24.6, 25.95, 1.2, W)]+[('%02d' % (k+1), '+x', 20, 143.2-31.9*k-1.2, 3.4, T) for k in range(4)]),
    'mcityc5': dict(looks={'': ([MC+'mcityc5'], (120, 124, 120), (118, 118, 114))}, zones=z_mcityc5, rusty=1.6,
        decals=[('CAUTION', '+x', 18.6, 80.4, 1.1, BLACK), ('AIR 05', '+x', 15, 100.6, .9, BLACK), ('HIGH VOLTAGE', '+x', 49.3, 100.8, .75, RED), ('PRESS TO OPEN', '+x', 31.7, 99, .9, W), ('MIXOM', '+x', 50, 18, 2.2, (70, 74, 74))]),
    'mcityc2': dict(looks={'': ([MC+'mcityc2'], (112, 119, 118), (150, 156, 162))}, zones=z_mcityc2, rusty=1.6),
    'mcityc12': dict(looks={'': ([MC+'mcityc12'], (100, 108, 102), (94, 92, 90))}, zones=z_mcityc12, rusty=2.0,
        decals=[('MIXOM', '+x', 44, 124.7, 2.1, T), ('CAUTION', '+x', 32, 38.9, 1.8, BLACK), ('NO STEP', '+x', 32, 36.6, 1.0, BLACK), ('DUCT 12', '+x', 32, 28.1, 1.6, BLACK), ('8-10', '+x', 13, 68, 3.0, (150, 156, 150))]),
    'enwall8a3': dict(bare=.45, looks={'': ([EN+'enwall8a3', EN+'enwall8a6'], (52, 52, 47), (48, 46, 37)), 'a': ([EN+'enwall8a'], (44, 45, 36), (46, 45, 35))}, zones=z_shutter, rusty=1.8),
    'enwall8a2': dict(bare=.45, looks={'': ([EN+'enwall8a2', EN+'enwall8a5'], (50, 51, 47), (47, 46, 37)), 'a': ([EN+'enwall8'], (50, 51, 41), (47, 46, 37))}, zones=z_shutter, rusty=1.8),
    'enwall21': dict(looks={'': ([EN+'enwall21c', EN+'enwall21b'], (70, 72, 80), (96, 94, 88)), '_br': ([EN+'enwall21'], (112, 66, 46), (96, 94, 88)), 'a': ([EN+'enwall21a'], (84, 86, 84), (96, 94, 88)), '_al': (['textures/alphalabs/a_enwall21a'], (52, 64, 74), (80, 86, 90))}, zones=z_enwall21, rusty=3,
        decals=[('4D09', '+x', 11.2, 122.6, 3.6, T), ('LOCK', '+x', 32.1, 65.8, 1.6, BLACK)]),
    'enwall7': dict(size=(128, 128), looks={'': ([EN+'enwall7'], (94, 91, 66), (70, 62, 48))}, rusty=2.6),
    'lfwall16': dict(looks={'': ([BW+'lfwall16a'], (74, 72, 64), (78, 86, 92))}, zones=z_lfwall16, rusty=1.8, decals=[('MIXOM', '+x', 32, 92, 3.2, (190, 188, 178)), ('DANGER', '+x', 36, 67.6, 1.8, BLACK), ('HOT PIPE', '+x', 36, 65, 1.2, BLACK), ('CL', '+x', 35.4, 46.6, 2.0, T)]),
    'sopanel18': dict(solid=False, looks={'': ([BW+'sopanel18'], (112, 114, 114), STEEL)}, zones=z_sopanel18, rusty=1.2, decals=[('▲ ! ▲', '+x', 34.8, 38.4, 1.3, RED), ('||| | |||', '+x', 34.8, 36.6, 1.0, BLACK)]),
    'sopanel20': dict(size=(32, 128), solid=False, looks={'': ([BW+'sopanel20', 'textures/ice/sopanel20_ice'], (108, 110, 110), (72, 75, 82))}, zones=z_sopanel20, rusty=1.2, decals=[('▲ ! ▲', '+x', 23.5, 92.4, 1.7, RED), ('||| | || | |||', '+x', 23.5, 90.3, 1.1, BLACK), ('▲', '+x', 7.4, 17.4, 1.7, BLACK)]),
    'sopanel21': dict(size=(32, 128), solid=False, looks={'': ([BW+'sopanel21'], (120, 122, 120), STEEL), '_y': ([BW+'sopanel21_y'], (84, 82, 52), (74, 76, 78))}, zones=z_sopanel21, rusty=1.2, decals=[('▲ ! ▲', '+x', 8.2, 35.6, 1.2, RED), ('||| |||', '+x', 23.6, 35.4, 1.1, BLACK)]),
    'girder': dict(size=(32, 32), res=1024, looks={'': (['textures/base_trim/sgirder1a'], (98, 92, 62), (104, 62, 42))}, rusty=3),
    'skpanel8': dict(make=('columns', 'skpanel8'), size=(32, 128), looks={'': ([BW+'skpanel8'], (88, 100, 94), (152, 166, 168))}, zones=z_skpanel8, rusty=1.6),
    'minwall4': dict(make=('columns', 'minwall4'), size=(32, 128), looks={'': ([MC+'minwall4', BW+'minwall4'], (142, 147, 145), (148, 154, 158))}, zones=z_minwall4, rusty=1.6,
        decals=[('MIXOM', '+x', 16, 66.9, 3.4, (66, 70, 74)), ('AIR 04', '+x', 16, 18.3, 2.2, (66, 70, 74))]),
    'stecolumn1a': dict(make=('columns', 'stecolumn1a'), size=(32, 128), looks={'': ([MC+'stecolumn1a'], (136, 140, 112), (88, 94, 100))}, rusty=1.8,
        decals=[('UAC TM 4403', '+x', 16, 7.0, 2.5, (206, 206, 196)), ('REGULATIONS REQUIRE', '+x', 16, 3.6, 1.35, (190, 190, 180))]),
    'stewall3b': dict(make=('columns', 'stewall3b'), size=(128, 128), looks={'': ([MC+'stewall3b', BW+'stewall3b'], (134, 143, 138), (136, 142, 148))}, zones=z_stewall3b, rusty=1.8,
        decals=[('MIXOM', '+x', 64, 43.9, 4.2, (150, 148, 128)), ('TURN TO CLOSE', '+x', 64, 23.2, 2.3, (186, 182, 156)), ('LIFT OUT', '+x', 33, 5.4, 2.8, (186, 188, 184)), ('LIFT OUT', '+x', 95, 5.4, 2.8, (186, 188, 184)), ('▲ ! ▲', '+x', 14, 96.8, 1.7, BLACK), ('NO STEP', '+x', 26, 66.0, 1.2, W)]),
    'grate4': dict(make=('columns', 'grate4'), size=(64, 64), res=1024, ceiling=True, looks={'': ([BF+'sflpanel4a'], (76, 74, 72), (82, 80, 76))}, rusty=3),
    'cover6': dict(make=('columns', 'cover6'), size=(64, 64), res=1024, ceiling=True, looks={'': ([BF+'sflpanel6'], (78, 70, 62), (102, 95, 86))}, rusty=3),
    'cover7': dict(make=('columns', 'cover7'), size=(64, 128), res=1024, ceiling=True, looks={'': ([BF+'sflpanel7'], (78, 70, 62), (102, 95, 86))}, rusty=3),
    'open_grate': dict(make=('columns', 'open_grate'), size=(32, 32), res=1024, entities=True, keys='\tnoShadows\n', cuts=[], looks={'': ([BF+'sflgratetrans1'], (74, 73, 71), (82, 81, 78))}, rusty=2.6),
    'girder4': dict(make=('beams', 'girder4'), size=(128, 32), cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([MC+'mchangar4'], (84, 80, 66), (120, 117, 108))}, rusty=3),
    'support5': dict(make=('beams', 'support5'), size=(128, 64), cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([MC+'mchangar5'], (88, 82, 68), (120, 116, 106))}, rusty=3),
    'post20': dict(make=('beams', 'post20'), size=(32, 128), looks={'': ([EN+'enwall20a'], (104, 62, 36), (82, 77, 70))}, rusty=3),
    'lfwall5': dict(make=('base9', 'lfwall5'), res=4096, bare=0.6, size=(256, 256), cuts=grid(256, 256, 128), looks={'': ([BW+'lfwall5'], (94, 96, 89), (96, 96, 90)), '_red': ([BW+'lfwall5_red'], (84, 10, 9), (56, 40, 38))}, zones=z_lfwall5, rusty=1.8, decals=[('MIXOM', '+x', 128, 256-712/4, 7, (150, 150, 140))]),
    'gotsilvercol1': dict(make=('base', 'gotsilvercol1'), bare=0.75, cuts=[(2, 64)], looks={'': (['textures/base_trim/gotsilvercol1'], (134, 135, 137), (62, 62, 64)), '_r': (['textures/base_trim/gotrustcol1'], (92, 82, 68), (64, 58, 50))}, rusty=1.8),
    'enwall19': dict(make=('base', 'enwall19'), bare=0.25, size=(128, 128), cuts=grid(128, 128, 64), rusty=3, looks={'': ([EN+'enwall19d'], (100, 87, 60), (80, 76, 66)), 'b': ([EN+'enwall19b'], (92, 85, 78), (80, 76, 66)), 'a': ([EN+'enwall19a'], (54, 60, 70), (76, 73, 66)), 'c': ([EN+'enwall19c'], (96, 50, 28), (78, 74, 66)),
        'f': ([EN+'enwall19f'], (142, 124, 98), (84, 78, 66)), '_s': ([BW+'stepanel5'], (186, 189, 182), (128, 130, 132))}),
    'lfwall13g': dict(make=('base', 'lfwall13g'), bare=0.55, size=(128, 128), cuts=grid(128, 128, 64), rusty=1.8, looks={'': ([BW+'lfwall13g3'], (82, 85, 82), (70, 72, 72)), '_al': ([AL+'a_lfwall13g4'], (30, 52, 66), (62, 68, 72)), '4': ([BW+'lfwall13g4', PH+'pj_lfwall13g4'], (62, 70, 76), (66, 70, 74))}),
    'lfwall13f': dict(make=('base', 'lfwall13f'), bare=0.35, size=(128, 128), cuts=grid(128, 128, 64), rusty=2, zones=z_lfwall13f, looks={'': ([BW+'lfwall13f3', PH+'pj_lfwall13f3'], (64, 71, 77), (66, 70, 74)), '_al': ([AL+'a_lfwall13f3'], (30, 50, 61), (62, 68, 72)), '4': ([BW+'lfwall13f4'], (56, 48, 44), (62, 58, 54)), '2': ([BW+'lfwall13f2'], (114, 64, 38), (74, 68, 62))},
        decals=[('▲ ! ▲', '+x', 8, 128-108/4, 1.7, (170, 110, 40)), ('▲ ! ▲', '+x', 120, 128-108/4, 1.7, RED)]),
    'lfwall2': dict(make=('base', 'lfwall2'), bare=0.55, cuts=[(2, 64)], looks={'': ([BW+'lfwall2'], (88, 93, 89), (66, 68, 68)), '_d': ([BW+'lfwall2dirt'], (68, 69, 62), (58, 57, 52))}, rusty=2),
    'mcity1': dict(make=('base', 'mcity1'), bare=0.15, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mcity1a'], (88, 64, 55), (70, 66, 62)), '_o': ([MC+'mcity1'], (84, 40, 22), (70, 66, 62))}, zones=z_mcity1, rusty=3, decals=[('MIXOM', '+x', 40, 128-54/4, 7, T)]),
    'enwall12': dict(make=('base', 'enwall12'), bare=0.45, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([EN+'enwall12'], (78, 74, 60), (84, 80, 68))}, zones=z_enwall12, rusty=2),
    'lfwall15': dict(make=('base', 'lfwall15'), bare=0.5, cuts=[(2, 64)], looks={'': ([BW+'lfwall15a'], (80, 82, 80), (82, 82, 80)), '_o': ([BW+'lfwall15'], (112, 60, 32), (82, 82, 80))}, zones=z_lfwall15, rusty=2, decals=[('TO OPEN', '+x', 42.5, 128-250/4, 2.0, (168, 118, 44)), ('LIFT HANDLE', '+x', 42.5, 128-262/4, 2.0, (168, 118, 44))]),
    'ribs': dict(make=('base', 'ribs'), bare=0.45, size=(128, 128), cuts=[], looks={'': ([BW+'a_rib_panel_04_fin'], (76, 69, 60), (80, 76, 70))}, rusty=3),
    'r2panel2': dict(make=('base', 'r2panel2'), bare=0.5, cuts=[(2, 64)], looks={'': ([BW+'a_r2panel2_03'], (106, 91, 83), (94, 70, 54))}, rusty=3),
    'coffer': dict(make=('base', 'coffer'), bare=0.35, size=(64, 64), res=1024, ceiling=True, cuts=[(1, 32)], looks={'': ([BF+'ghoceiling1'], (108, 108, 112), (62, 66, 68)), '_r': ([BF+'a_ghoceiling1_05', BF+'a_ghoceiling1_04'], (108, 92, 84), (98, 78, 66))}, rusty=2),
    'tile': dict(make=('base', 'tile'), bare=0.4, size=(64, 64), res=1024, ceiling=True, cuts=[(1, 32)], looks={'': ([BF+'stetile4'], (158, 158, 160), (102, 103, 106))}, zones=z_tile, rusty=1.2),
    'gotcgate2': dict(make=('base2', 'gotcgate2'), bare=0.5, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'gotcgate2'], (56, 52, 47), (46, 42, 37))}, rusty=3),
    'skpanel20': dict(make=('base2', 'skpanel20'), bare=0.45, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([BW+'skpanel20d'], (50, 51, 49), (52, 49, 40)), '_l': ([BW+'skpanel20'], (92, 97, 96), (92, 94, 92))}, rusty=3),
    'gotendo1': dict(make=('base2', 'gotendo1'), bare=0.5, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'gotendo1dirt'], (46, 38, 28), (62, 38, 21)), '_g': ([BW+'gotendo1'], (50, 47, 43), (46, 42, 37))}, rusty=3),
    'superpipes': dict(make=('base3', 'superpipes'), bare=0.45, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'superpipes'], (82, 86, 83), (70, 74, 73)), '_r': ([BW+'a_superpipes_d03', BW+'a_superpipes_02'], (54, 44, 40), (66, 44, 32))}, rusty=2.6),
    'lfwall4': dict(make=('base3', 'lfwall4'), bare=0.5, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'lfwall4'], (150, 148, 138), (104, 104, 98))}, rusty=1.2),
    'enwall18': dict(make=('base3', 'enwall18'), bare=0.28, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([EN+'enwall18d'], (74, 66, 52), (40, 38, 32)), 'a': ([EN+'enwall18a'], (43, 41, 37), (40, 38, 33)), '_b': ([EN+'enwall18'], (98, 62, 44), (48, 38, 32)), 'e': ([EN+'enwall18e'], (98, 73, 34), (46, 40, 28))}, rusty=6),
    'enwall9': dict(make=('base3', 'enwall9'), bare=0.4, size=(256, 128), cuts=grid(256, 128, 64), looks={'': ([EN+'enwall9'], (76, 72, 62), (92, 89, 80))}, rusty=2.4),
    'enwall14': dict(make=('base3', 'enwall14'), bare=0.4, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([EN+'enwall14'], (72, 68, 56), (70, 67, 55))}, zones=z_enwall14, rusty=2.6),
    'mcityc13': dict(make=('base4', 'mcityc13'), bare=0.45, size=(64, 256), cuts=grid(64, 256, 64), looks={'': ([MC+'mcityc13'], (108, 115, 101), (84, 88, 82)), 'a': ([MC+'mcityc13a'], (72, 75, 70), (62, 64, 61)), '_blu': ([MC+'mcityc13blu'], (92, 106, 112), (78, 86, 90))}, rusty=1.4),
    'lfwall27a': dict(make=('base4', 'lfwall27a'), bare=0.5, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'lfwall27a'], (112, 114, 110), (84, 85, 83))}, rusty=1.6),
    'lfwall27b': dict(make=('base4', 'lfwall27b'), bare=0.5, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'lfwall27b'], (120, 121, 118), (84, 85, 83)), '_r': ([BW+'lfwall27b2'], (88, 52, 36), (60, 48, 42))}, rusty=1.8),
    'lfwall26': dict(make=('base4', 'lfwall26'), bare=0.5, size=(256, 256), cuts=grid(256, 256, 128), looks={'': ([BW+'lfwall26'], (122, 123, 120), (86, 87, 85))}, rusty=1.6),
    'lfwall14g4': dict(make=('base4', 'lfwall14g4'), bare=0.45, size=(32, 256), cuts=grid(32, 256, 64), looks={'': ([BW+'lfwall14g4'], (54, 59, 62), (58, 58, 56)), 'al': ([AL+'a_lfwall14g4'], (32, 48, 58), (46, 46, 45)), '_g': ([BW+'lfwall14g3'], (92, 92, 72), (62, 60, 50)), '_r': ([BW+'lfwall14g2'], (92, 56, 40), (62, 52, 46))}, rusty=2),
    'enwall22': dict(make=('base4', 'enwall22'), bare=0.4, size=(128, 256), cuts=grid(128, 256, 64), looks={'': ([EN+'enwall22b'], (54, 58, 61), (56, 56, 54)), 'al': ([AL+'a_enwall22b'], (32, 46, 54), (50, 50, 46)), 'e': ([EN+'enwall22e'], (44, 43, 41), (52, 50, 46)), '_r': ([EN+'enwall22'], (100, 72, 55), (60, 50, 42))}, rusty=3),
    'outfactory11': dict(make=('base4', 'outfactory11'), bare=0.25, size=(256, 256), cuts=grid(256, 256, 64), looks={'': (['textures/outside/outfactory11'], (122, 88, 68), (84, 66, 52))}, rusty=6),
    'outfactory15': dict(make=('base4', 'outfactory15'), bare=0.2, size=(256, 256), cuts=grid(256, 256, 64), looks={'': (['textures/outside/outfactory15'], (150, 138, 124), (86, 80, 74)), 'a': (['textures/outside/outfactory15a'], (114, 102, 82), (72, 66, 56))}, rusty=4),
    'gotcgate': dict(make=('base5', 'gotcgate'), bare=0.45, size=(128, 256), cuts=grid(128, 256, 64), looks={'': ([BW+'gotcgate'], (62, 57, 51), (46, 43, 40))}, rusty=3),
    'sgirder2': dict(make=('base5', 'sgirder2'), keys='\tnoShadows\n', bare=0.4, size=(128, 64), cuts=grid(128, 64, 64), looks={'': (['textures/base_trim/a_sgirder2_01'], (114, 76, 52), (98, 71, 54)), '_cav': (['textures/base_trim/a_sgirder2cav'], (78, 62, 52), (68, 57, 50))}, rusty=3),
    'wafer': dict(make=('base5', 'wafer'), bare=0.35, size=(256, 64), cuts=grid(256, 64, 64), looks={'': ([BW+'stelabwafer1'], (122, 122, 126), (110, 110, 114)), '_mc': ([MC+'stelabwafer1'], (120, 126, 128), (110, 114, 116)), '_g': ([BW+'gholabwafer1'], (80, 80, 81), (72, 72, 73))}, rusty=0.8),
    'cpupanels1': dict(make=('base5', 'cpupanels1'), bare=0.3, size=(512, 128), cuts=grid(512, 128, 128), looks={'': (['textures/object/cpupanels1'], (52, 62, 60), (64, 72, 70))}, rusty=1.6),
    'minwall11': dict(make=('base5', 'minwall11'), bare=0.3, size=(256, 256), cuts=grid(256, 256, 64), looks={'': ([MC+'minwall11'], (128, 134, 136), (158, 158, 148)), '_whi': ([BW+'minwall11whi'], (176, 178, 173), (166, 166, 158)), '_grn': ([BW+'minwall11'], (117, 129, 123), (158, 158, 148)), '_yel': ([BW+'minwall11yel'], (172, 156, 102), (158, 158, 148)), '_blu': ([BW+'minwall11blu'], (110, 119, 129), (158, 158, 148))}, rusty=0.8),
    'minwall8': dict(make=('base5', 'minwall8'), bare=0.4, size=(256, 256), cuts=grid(256, 256, 64), looks={'': ([MC+'minwall8'], (80, 85, 88), (100, 102, 101)), '_blu': ([BW+'minwall8blu'], (98, 107, 113), (112, 116, 116)), '_grn': ([BW+'minwall8'], (100, 105, 100), (112, 114, 110))}, zones=z_minwall8, rusty=0.8),
    'mcityc10': dict(make=('base5', 'mcityc10'), bare=0.3, size=(256, 128), cuts=grid(256, 128, 64), looks={'': ([MC+'mcityc10'], (102, 110, 102), (92, 96, 90))}, rusty=1.0),
    'mcityc1': dict(make=('base5', 'mcityc1'), bare=0.25, size=(256, 256), cuts=grid(256, 256, 64), looks={'': ([MC+'mcityc1'], (188, 184, 166), (124, 126, 124))}, zones=z_mcityc1, rusty=0.7),
    'stewall2a': dict(make=('base5', 'stewall2a'), bare=0.3, size=(256, 256), cuts=grid(256, 256, 64), looks={'': ([BW+'stewall2a'], (174, 177, 170), (122, 122, 118)), '_grn': ([BW+'stewall2a_grn'], (100, 119, 109), (128, 127, 125)), '_mc': ([MC+'stewall2a'], (104, 107, 102), (98, 97, 93)), '_blu': ([BW+'stewall2a_blu'], (62, 82, 108), (124, 125, 128))}, zones=z_stewall2a, rusty=0.8),
    'minwall3d': dict(make=('base5', 'minwall3d'), bare=0.35, size=(128, 256), cuts=grid(128, 256, 64), looks={'': ([BW+'minwall3d'], (108, 120, 112), (96, 100, 96)), '_blu': ([BW+'minwall3dblu'], (96, 101, 106), (90, 94, 98)), '_yel': ([BW+'minwall3dyel'], (160, 152, 108), (110, 108, 96)), '_g': ([BW+'ghowall3d'], (86, 100, 91), (80, 84, 80))}, rusty=1.0),
    'cavfgirder1': dict(make=('base6', 'cavfgirder1'), bare=0.4, size=(32, 256), cuts=grid(32, 256, 64), looks={'': ([CA+'cavfgirder1'], (62, 40, 28), (56, 42, 32)), '2': ([CA+'cavfgirder2'], (92, 74, 64), (82, 70, 62))}, rusty=4),
    'cavwafpanel1': dict(make=('base6', 'cavwafpanel1'), bare=0.35, size=(128, 256), cuts=grid(128, 256, 64), looks={'': ([CA+'cavwafpanel1'], (78, 73, 67), (54, 51, 47))}, rusty=2.4),
    'cavwarcol1': dict(make=('base6', 'cavwarcol1'), bare=0.35, size=(64, 256), cuts=grid(64, 256, 64), looks={'': ([CA+'cavwarcol1', CA+'cavwarcol2'], (82, 68, 54), (74, 60, 50))}, rusty=3),
    'cavwall2': dict(make=('base6', 'cavwall2'), bare=0.3, size=(128, 256), cuts=grid(128, 256, 64), looks={'': ([CA+'cavwall2'], (62, 78, 50), (58, 74, 48)), '_yel': ([CA+'cavwall2_yel'], (118, 82, 30), (84, 62, 34))}, zones=z_cavwall2, rusty=3),
    'sopbox1': dict(make=('base6', 'sopbox1'), bare=0.35, size=(256, 256), cuts=grid(256, 256, 64), looks={'': (['textures/object/a_sopbox1_d02e'], (82, 78, 52), (76, 72, 50)), '_b': (['textures/object/a_sopbox1_d04b'], (64, 94, 108), (74, 88, 94)), '_y': (['textures/object/a_sopbox1_d05b'], (112, 108, 78), (96, 92, 70))}, zones=z_sopbox1, rusty=3,
        decals=[('0417', '+x', 52, 222, 13, BLACK), ('UAC STORES', '+x', 60, 206, 4.4, BLACK), ('MARS CITY 2', '+x', 65, 145, 4, BLACK)]),
    'lfwall22': dict(make=('base6', 'lfwall22'), bare=0.3, size=(256, 256), cuts=grid(256, 256, 64), looks={'': ([BW+'lfwall22a'], (76, 75, 56), (74, 78, 80)), '_r': ([BW+'lfwall22'], (92, 58, 40), (66, 58, 52)), '2': ([BW+'lfwall22a2'], (88, 88, 76), (82, 86, 88))}, rusty=2),
    'tramwaydoor': dict(zones=z_tram, make=('base6', 'tramwaydoor'), bare=0.3, size=(256, 512), cuts=grid(256, 512, 128), looks={'': (['textures/outside/tramwaydoor'], (98, 68, 46), (78, 72, 58))}, rusty=3),
    'skpanel17a': dict(make=('base6', 'skpanel17a'), bare=0.35, size=(256, 256), cuts=grid(256, 256, 64), looks={'': ([BW+'skpanel17a_d', BW+'skpanel17a_d_trans'], (104, 110, 108), (92, 97, 96)), 'b': ([BW+'skpanel17b_d'], (124, 133, 130), (98, 104, 102)), 'cg': ([BW+'skpanel17cg'], (78, 86, 87), (74, 79, 80)), 'e': ([BW+'skpanel17e_d'], (106, 116, 112), (92, 98, 96))}, rusty=1),
    'stecolumn2': dict(make=('base6', 'stecolumn2'), bare=0.3, size=(64, 256), cuts=grid(64, 256, 64), looks={'': ([BW+'stecolumn2'], (172, 175, 168), (116, 116, 114)), '_grn': ([BW+'stecolumn2grn'], (122, 138, 128), (110, 113, 110)), '_yel': ([BW+'stecolumn2yel'], (158, 147, 100), (114, 110, 98)), '_blu': ([BW+'stecolumn2blu'], (92, 104, 116), (108, 111, 114))}, rusty=1),
    'stecolumn2m': dict(make=('base6', 'stecolumn2m'), bare=0.3, size=(64, 256), cuts=grid(64, 256, 64), looks={'': ([MC+'stecolumn2'], (122, 126, 106), (118, 122, 122))}, zones=z_column, rusty=1, decals=[('MIXOM', '+x', 32, 103.6, 5.6, BLACK)]),
    'mcityc18c': dict(make=('base6', 'mcityc18c'), bare=0.25, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([MC+'mcityc18c'], (102, 110, 104), (178, 182, 176))}, rusty=.9),
    'bluetex': dict(make=('base6', 'bluetex'), bare=0.4, size=(128, 64), cuts=grid(128, 64, 64), looks={'': (['textures/base_trim/a_bluetex3k2_01'], (78, 64, 53), (70, 58, 48)), '3': (['textures/base_trim/a_bluetex3k2_03'], (134, 102, 54), (92, 72, 48)), '4': (['textures/base_trim/a_bluetex3k2_04'], (98, 88, 51), (76, 68, 46)), '7': (['textures/base_trim/a_bluetex3k2_07'], (112, 112, 112), (92, 92, 92)), '_r': (['textures/base_trim/a_bluetex3k2_01_red'], (104, 38, 26), (76, 48, 38))}, rusty=4),
    'enwall4': dict(make=('base7', 'enwall4'), bare=0.35, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([EN+'enwall4'], (80, 81, 77), (74, 69, 58))}, rusty=2.6),
    'tecserver3': dict(make=('base7', 'tecserver3'), zones=z_tecserver3, decals=[('ELECTRICAL HAZARD', '+x', 40, 46.6, 2.3, BLACK), ('NO WATER NEAR UNIT', '+x', 40, 43.4, 2.1, BLACK)], bare=0.25, size=(128, 128), cuts=grid(128, 128, 64), looks={'': (['textures/object/tecserver3'], (164, 164, 146), (106, 105, 101))}, rusty=2),
    'lfwall13b': dict(make=('base7', 'lfwall13b'), zones=z_lfwall13b, bare=0.35, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'lfwall13b'], (52, 57, 60), (66, 63, 56)), '_r': ([BW+'lfwall13b2'], (88, 44, 25), (70, 60, 50)), 'al': ([AL+'a_lfwall13b'], (18, 38, 53), (38, 40, 38))}, rusty=2),
    'sopanel27': dict(make=('base7', 'sopanel27'), zones=z_sopanel27, bare=0.3, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'sopanel27'], (58, 63, 61), (54, 56, 64))}, rusty=1.6),
    'sopanel28a': dict(make=('base7', 'sopanel28a'), zones=z_sopanel28a, bare=0.3, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([BW+'sopanel28a'], (62, 66, 64), (52, 54, 62))}, rusty=1.6),
    'stewall4': dict(make=('base7', 'stewall4'), zones=z_stewall4, bare=0.25, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'stewall4'], (188, 190, 182), (132, 130, 130)), '_yel': ([BW+'stewall4yel'], (178, 160, 98), (132, 130, 130)), '_grn': ([BW+'stewall4grn'], (140, 160, 146), (132, 130, 130)), '_blu': ([BW+'stewall4blu'], (106, 124, 148), (132, 130, 130)), '_mc': ([MC+'stewall4'], (146, 152, 150), (132, 142, 138))}, rusty=0.8),
    'enwall3': dict(make=('base7', 'enwall3'), bare=0.35, size=(32, 256), cuts=grid(32, 256, 64), looks={'': ([EN+'enwall3'], (70, 64, 52), (72, 68, 60))}, rusty=2.6),
    'girders02e': dict(make=('base7', 'girders02e'), zones=z_girders, bare=0.35, size=(128, 256), cuts=grid(128, 256, 64), looks={'': (['textures/recyc_wall/girders02e128_fin'], (88, 74, 34), (86, 50, 32))}, rusty=9),
    'girders02d': dict(make=('base7', 'girders02d'), zones=z_girders, bare=0.35, size=(64, 256), cuts=grid(64, 256, 64), looks={'': (['textures/recyc_wall/girders02d128_fin'], (88, 74, 34), (86, 50, 32))}, rusty=9),
    'outfactory1': dict(make=('base7', 'outfactory1'), bare=0.3, size=(64, 64), cuts=grid(64, 64, 64), looks={'': (['textures/outside/outfactory1'], (126, 90, 62), (124, 98, 80))}, rusty=9),
    'mcityc30': dict(make=('base7', 'mcityc30'), ceiling=True, bare=0.3, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mcityc30b'], (80, 91, 68), (164, 172, 166)), 'a': ([MC+'mcityc30a'], (44, 51, 58), (172, 184, 178))}, rusty=1),
    'wafer2': dict(make=('base7', 'wafer2'), bare=0.35, size=(64, 32), cuts=grid(64, 32, 64), looks={'': ([BW+'stelabwafer2'], (136, 136, 137), (100, 100, 102)), '_mc': ([MC+'stelabwafer2'], (122, 130, 134), (96, 102, 106)), '_g': ([BW+'gholabwafer2'], (62, 62, 63), (50, 50, 51))}, rusty=0.8),
    'lfwall3a': dict(make=('base7', 'lfwall3a'), bare=0.4, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'lfwall3a'], (72, 71, 71), (70, 69, 68))}, rusty=1.6),
    'sopanel32': dict(make=('base7', 'sopanel32'), keys='\tnoShadows\n', bare=0.35, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([BW+'sopanel32'], (56, 63, 68), (70, 78, 80))}, rusty=1.4),
    'enwall8a4': dict(make=('base7', 'enwall8a4'), zones=z_enwall8a4, bare=0.35, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([EN+'enwall8a4'], (72, 62, 44), (58, 50, 38))}, rusty=3.5),
    'steslashtrim': dict(make=('base8', 'steslashtrim'), bare=0.35, size=(32, 128), cuts=[(1, 16), (2, 64)], looks={'': (['textures/base_trim/steslashtrim'], (104, 106, 110), (48, 49, 50)), '2': (['textures/base_trim/steslashtrim2'], (70, 63, 60), (42, 38, 36))}, rusty=1.4),
    'corrugated05': dict(make=('base8', 'corrugated05'), zones=z_corrugated05, bare=0.3, size=(64, 128), cuts=grid(64, 128, 64), looks={'': (['textures/recyc_wall/corrugated05_4_fin'], (92, 84, 42), (80, 70, 52))}, rusty=5),
    'mchangar7': dict(make=('base8', 'mchangar7'), zones=z_mchangar7, bare=0.3, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mchangar7'], (138, 66, 24), (62, 54, 46)), 'a': ([MC+'mchangar7a'], (96, 99, 100), (62, 54, 46))}, rusty=2.6),
    'sopanel2c': dict(make=('base8', 'sopanel2c'), bare=0.35, size=(128, 16), cuts=[(1, 64)], looks={'': ([BW+'sopanel2c'], (90, 98, 97), (62, 72, 72))}, rusty=1.2),
    'asupport07d': dict(make=('base8', 'asupport07d'), zones=z_asupport07d, bare=0.3, size=(32, 128), cuts=[(2, 64)], looks={'': (['textures/recyc_wall/asupport07d_fin'], (128, 124, 104), (110, 90, 70))}, rusty=6),
    'minwall3c': dict(make=('base8', 'minwall3c'), bare=0.25, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'minwall3c'], (118, 132, 123), (110, 112, 110)), 'yel': ([BW+'minwall3cyel'], (174, 164, 118), (110, 112, 110))}, rusty=1.4),
    'steribwall1': dict(make=('base8', 'steribwall1'), bare=0.25, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([MC+'steribwall1'], (114, 117, 102), (110, 112, 110)), 'grn': ([BW+'steribwall1grn'], (138, 153, 143), (110, 112, 110)), 'yel': ([BW+'steribwall1yel'], (174, 164, 118), (110, 112, 110))}, rusty=1),
    'stewall6': dict(make=('base8', 'stewall6'), bare=0.25, size=(64, 128), cuts=grid(64, 128, 64), looks={'blu': ([BW+'stewall6blu'], (100, 112, 126), (110, 112, 110))}, rusty=0.4),   # green and yellow are half curved walls, which stay flat: a new strip beside them shows
    'gotvertpanel1': dict(make=('base8', 'gotvertpanel1'), bare=0.35, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'gotvertpanel1'], (54, 54, 54), (50, 50, 50))}, rusty=1.2),
    'redsky2': dict(make=('base8', 'redsky2'), zones=z_redsky2, bare=0.08, size=(128, 256), cuts=grid(128, 256, 64), looks={'': (['textures/outside/a_redskybuilding2_d01'], (68, 38, 25), (104, 80, 64))}, rusty=8),
    'outfactory_new8': dict(make=('base8', 'outfactory_new8'), zones=z_outfactory8, bare=0.3, size=(256, 64), cuts=[(1, 64), (1, 128), (1, 192)], looks={'': (['textures/outside/outfactory_new8'], (56, 50, 38), (62, 64, 68))}, rusty=5),
    'sopanel2b': dict(make=('base9', 'sopanel2b'), zones=z_sopanel2b, bare=0.3, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'sopanel2b'], (88, 94, 91), (74, 80, 79))}, rusty=.6, decals=[('985820', '+x', 23, 44, 7, (120, 128, 126))]),
    'snpanel2': dict(make=('base9', 'snpanel2'), bare=0.3, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([BW+'snpanel2'], (52, 54, 54), (56, 58, 58)), 'c': ([BW+'snpanel2c'], (40, 39, 37), (42, 40, 38)), 'rust': ([BW+'snpanel2rust'], (72, 54, 42), (70, 56, 46))}, rusty=2.6),
    'enwall17a': dict(make=('base9', 'enwall17a'), bare=0.1, size=(128, 128), cuts=grid(128, 128, 64), looks={'': (['textures/enpro/enwall17a'], (52, 58, 50), (84, 50, 31))}, rusty=5),
    'skpanel11': dict(make=('base9', 'skpanel11'), bare=0.2, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'skpanel11', BW+'skpanel11a'], (54, 61, 61), (50, 56, 56)), '_dirt': ([BW+'skpanel11_dirt'], (36, 32, 21), (36, 32, 22))}, rusty=2),
    'mcityc7': dict(make=('base9', 'mcityc7'), zones=z_mcityc7, bare=0.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mcityc7'], (206, 207, 192), (164, 169, 167))}, rusty=.35),
    'mcityc7a': dict(make=('base9', 'mcityc7a'), zones=z_mcityc7a, bare=0.25, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mcityc7a'], (112, 120, 108), (150, 153, 148))}, rusty=.8),
    'gotbwall2': dict(make=('base9', 'gotbwall2'), zones=z_gotbwall2, bare=0.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'gotbwall2'], (24, 44, 62), (92, 92, 92)), 'dark': ([BW+'gotbwall2dark'], (18, 32, 42), (78, 78, 78))}, rusty=.5),
    'sopanel2': dict(make=('base9', 'sopanel2'), zones=z_sopanel2, bare=0.3, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'sopanel2'], (122, 132, 126), (100, 108, 104))}, rusty=1),
    'gotbflat3': dict(make=('base9', 'gotbflat3'), zones=z_gotbflat3, bare=0.25, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'gotbflat3'], (40, 48, 54), (56, 64, 70)), 'b': ([BW+'gotbflat3b'], (48, 48, 44), (58, 58, 56))}, rusty=1,
        lamp=(20, 60, 24), glow=(.1, 1, .1), glowing={'': '.3 * sintable[ .2 + time ] + .2'}, decals=[('OM-0080', '+x', 98, 89.5, 5, (120, 122, 112))]),
    'stetrim2': dict(make=('base9', 'stetrim2'), bare=0.3, size=(16, 128), cuts=[(2, 64)], looks={'': (['textures/base_trim/stetrim2'], (54, 48, 40), (50, 45, 39))}, rusty=3),
    'cavvac1': dict(make=('base10', 'cavvac1'), zones=z_cavvac1, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([CA+'cavvac1'], (58, 62, 40), (54, 56, 42)), 'b': ([CA+'cavvac1b'], (58, 62, 40), (54, 56, 42))}, rusty=1.6),
    'cavvac4': dict(make=('base10', 'cavvac4'), zones=z_cavvac1, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([CA+'cavvac4'], (54, 62, 42), (52, 56, 42))}, rusty=3),
    'cavvac2': dict(make=('base10', 'cavvac2'), zones=z_cavvac2, bare=.2, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([CA+'cavvac2'], (56, 60, 42), (54, 56, 42)), '_yel': ([CA+'cavvac2_yel'], (118, 82, 20), (74, 60, 32))}, rusty=3),
    'cavwall4': dict(make=('base10', 'cavwall4'), zones=z_cavwall4, bare=.2, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([CA+'cavwall4'], (60, 62, 40), (56, 56, 42)), 'b': ([CA+'cavwall4b'], (58, 68, 46), (54, 60, 46))}, rusty=3),
    'cavpanel1': dict(make=('base10', 'cavpanel1'), zones=z_cavpanel1, bare=.15, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': ([CA+'cavpanel1'], (72, 66, 48), (66, 42, 26))}, rusty=5),
    'warshutter1': dict(make=('base10', 'warshutter1'), zones=z_warshutter1, bare=.2, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([CA+'warshutter1'], (70, 64, 56), (66, 58, 50))}, rusty=3),
    'mchangar1': dict(make=('base10', 'mchangar1'), zones=z_mchangar1, bare=.25, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([MC+'mchangar1'], (150, 74, 26), (74, 74, 62))}, rusty=1.0),
    'skpanelt': dict(make=('base10', 'skpanelT'), bare=.25, size=(8, 128), res=1024, cuts=[(2, 64)], looks={'': ([BW+'skpanelt'], (108, 114, 112), (126, 130, 128))}, rusty=.8),
    'rib_panel': dict(make=('base10', 'rib_panel'), bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'rib_panel'], (64, 67, 68), (70, 72, 72))}, rusty=.8),
    'gotgimwall2': dict(make=('base11', 'gotgimwall2'), zones=z_gotgimwall2, bare=.3, size=(256, 64), cuts=grid(256, 64, 64), looks={'': ([BW+'gotgimwall2mini'], (92, 101, 106), (108, 114, 117))}, rusty=1.2),
    'lfwall1': dict(make=('base11', 'lfwall1'), zones=z_lfwall1, bare=.25, size=(256, 128), cuts=grid(256, 128, 64), looks={'': ([BW+'lfwall1'], (82, 83, 77), (88, 88, 82))}, rusty=1.1),
    'skpanel1': dict(make=('base11', 'skpanel1'), bare=.25, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'skpanel1'], (52, 60, 56), (60, 64, 64)), 'c': ([BW+'skpanel1c'], (44, 41, 38), (52, 49, 46))}, rusty=1.4, decals=[('SEM43', '+x', 30, 101.4, 3.6, (170, 172, 164)), ('UAC', '+x', 90, 71.6, 6, (176, 178, 172))]),
    'sopanel33': dict(make=('base11', 'sopanel33'), zones=z_sopanel33, bare=.3, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'sopanel33'], (98, 104, 102), (74, 78, 78))}, rusty=1.4),
    'stewall3': dict(make=('base11', 'stewall3'), zones=z_stewall3, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'stewall3'], (206, 208, 200), (128, 130, 126))}, rusty=.4),
    'stewall1': dict(make=('base11', 'stewall1'), zones=z_stewall1, bare=.2, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'stewall1'], (204, 208, 200), (140, 142, 138)), 'grn': ([BW+'stewall1grn'], (124, 138, 128), (104, 108, 104)), 'blu': ([BW+'stewall1blu'], (98, 112, 124), (98, 102, 106)), 'mc': ([MC+'stewall1'], (102, 110, 110), (90, 94, 94))}, rusty=.4),
    'minwall13': dict(make=('base11', 'minwall13'), zones=z_minwall13, bare=.2, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'minwall13'], (124, 138, 131), (112, 116, 112)), 'whi': ([BW+'minwall13whi'], (192, 194, 188), (130, 132, 128)), 'yel': ([BW+'minwall13yel'], (188, 170, 108), (120, 118, 106)), 'mc': ([MC+'minwall13'], (46, 51, 53), (112, 116, 118))}, rusty=.4),
    'minwall2': dict(make=('base11', 'minwall2'), zones=z_minwall2, bare=.2, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': ([MC+'minwall2'], (120, 128, 132), (110, 112, 112)), 'grn': ([BW+'minwall2'], (118, 132, 122), (110, 112, 112)), 'yel': ([BW+'minwall2yel'], (170, 156, 100), (110, 112, 112)), 'blu': ([BW+'minwall2blu'], (102, 111, 118), (110, 112, 112))}, rusty=.6),
    'minpanel1': dict(make=('base11', 'minpanel1'), zones=z_minpanel1, bare=.2, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': ([BW+'minpanel1cut'], (106, 118, 110), (92, 94, 92)), 'blu': ([BW+'minpanel1cutblu'], (92, 98, 106), (92, 94, 96)), 'yel': ([BW+'minpanel1cutyel'], (148, 138, 94), (92, 92, 86)), 'e1': ([EN+'minpanel1cut1a'], (50, 50, 47), (58, 58, 55)), 'e1h': ([EN+'minpanel1cut2a'], (50, 50, 47), (58, 58, 55)), 'e2': ([EN+'minpanel1cut1'], (84, 48, 28), (66, 56, 48)), 'e2h': ([EN+'minpanel1cut2'], (84, 48, 28), (66, 56, 48))}, rusty=1),
    'enwall16': dict(make=('base11', 'enwall16'), zones=z_enwall16, bare=.15, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([EN+'enwall16'], (92, 86, 62), (70, 70, 62)), 'c': ([EN+'enwall16c'], (64, 58, 42), (54, 52, 44))}, rusty=3),
    'lfwall27c': dict(make=('base11', 'lfwall27c'), zones=z_lfwall27c, bare=.25, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BW+'lfwall27c'], (80, 82, 76), (60, 61, 58))}, rusty=1.8),
    'steribpanel6': dict(make=('base11', 'steribpanel6'), zones=z_steribpanel6, bare=.25, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'steribpanel6'], (90, 101, 111), (104, 102, 102))}, rusty=1.4),
    'rib_panel2': dict(make=('base11', 'rib_panel2'), zones=z_rib_panel2, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'rib_panel2'], (66, 66, 62), (70, 70, 66))}, rusty=1.6),
    'cavgrate1': dict(make=('base11', 'cavgrate1'), zones=z_cavgrate1, bare=.35, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([CA+'cavgrate1'], (56, 38, 28), (60, 44, 34)), 'dust': ([CA+'cavgrate1dust'], (74, 64, 58), (72, 62, 54))}, rusty=3),
    'cavflpanel1': dict(make=('base11', 'cavflpanel1'), zones=z_cavflpanel1, bare=.2, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([CA+'cavflpanel1'], (62, 42, 31), (50, 36, 28))}, rusty=3),
    'skpanel4': dict(make=('base11', 'skpanel4'), bare=.2, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([BW+'skpanel4'], (100, 108, 106), (92, 98, 98))}, rusty=.8),
    'skpanel12': dict(make=('base11', 'skpanel12'), zones=z_skpanel12, bare=.2, size=(16, 128), res=1024, cuts=[(2, 64)], looks={'': ([BW+'skpanel12'], (124, 134, 131), (110, 116, 114)), 'a': ([BW+'skpanel12a'], (56, 66, 60), (62, 68, 64)), 'b': ([BW+'skpanel12b'], (66, 77, 73), (68, 74, 72))}, rusty=1),
    'skpanelt2': dict(make=('base11', 'skpanelt2'), zones=z_skpanelt2, bare=.2, size=(8, 128), res=1024, cuts=[(2, 64)], looks={'': ([BW+'skpanelt2'], (94, 82, 70), (96, 80, 64))}, rusty=4),
    'mcityc11': dict(make=('base12', 'mcityc11'), zones=z_mcityc11, bare=.2, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([MC+'mcityc11'], (150, 153, 142), (92, 94, 88))}, rusty=.5),
    'corrugated01': dict(make=('base12', 'corrugated01'), zones=z_corrugated01, bare=.2, size=(128, 64), cuts=grid(128, 64, 64), looks={'': (['textures/recyc_wall/corrugated01_4_fin'], (94, 86, 50), (90, 80, 52))}, rusty=4),
    'ghoventtrim': dict(make=('base12', 'ghoventtrim'), zones=z_ghoventtrim, bare=.3, size=(32, 64), res=1024, cuts=[(2, 32)], looks={'': (['textures/base_trim/ghoventtrim2'], (68, 60, 58), (76, 68, 62)), '1': (['textures/base_trim/ghoventtrim1'], (116, 114, 114), (104, 98, 94))}, rusty=4),
    'lfwall13a': dict(make=('base12', 'lfwall13a'), zones=z_lfwall13a, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'lfwall13a'], (60, 68, 74), (70, 64, 57)), '2': ([BW+'lfwall13a2'], (100, 52, 28), (66, 56, 46)), 'a': (['textures/alphalabs/a_lfwall13a', BW+'a_lfwall13a'], (24, 50, 68), (56, 52, 48))}, rusty=1.6),
    'sopanel24': dict(make=('base12', 'sopanel24'), bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'sopanel24'], (86, 91, 88), (66, 67, 65))}, rusty=1),
    'mcityc3': dict(make=('base12', 'mcityc3'), zones=z_mcityc3, bare=.2, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([MC+'mcityc3'], (168, 170, 158), (80, 78, 70))}, rusty=.5),
    'lfwall19': dict(make=('base12', 'lfwall19'), zones=z_lfwall19, bare=.25, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BW+'lfwall19'], (80, 82, 80), (92, 94, 91)), 'en': ([BW+'lfwall19_en'], (50, 48, 44), (60, 58, 52))}, rusty=1.6),
    'lfwall25': dict(make=('base12', 'lfwall25'), zones=z_lfwall19, bare=.25, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BW+'lfwall25'], (76, 79, 77), (74, 76, 73))}, rusty=1.6),
    'sopanel34': dict(make=('base12', 'sopanel34'), bare=.35, size=(64, 64), cuts=[(1, 32), (2, 32)], res=1024, looks={'a': ([BW+'sopanel34a'], (76, 82, 87), (104, 108, 104)), '': ([BW+'sopanel34'], (96, 102, 90), (110, 114, 106))}, rusty=1),
    'mcityc27b': dict(make=('base12', 'mcityc27b'), zones=z_mcityc27b, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mcityc27b'], (104, 110, 106), (92, 96, 93))}, rusty=.8),
    'mchangar11': dict(make=('base12', 'mchangar11'), zones=z_mchangar11, bare=.2, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([MC+'mchangar11'], (76, 76, 73), (84, 83, 79)), '10': ([MC+'mchangar10'], (134, 60, 20), (110, 56, 24))}, rusty=1.8),
    'mcityc32': dict(make=('base12', 'mcityc32'), zones=z_mcityc32, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mcityc32'], (70, 75, 65), (104, 106, 102))}, rusty=1),
    'lfwall17': dict(make=('base12', 'lfwall17'), bare=.2, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'lfwall17'], (96, 52, 32), (56, 52, 47)), 'a': ([BW+'lfwall17a'], (64, 68, 68), (54, 55, 52)), 'al': (['textures/alphalabs/a_lfwall17a', BW+'a_lfwall17a'], (22, 46, 64), (48, 51, 45))}, rusty=1.8),
    'outfactory8': dict(make=('base12', 'outfactory8'), zones=z_outfactory8a, bare=.12, size=(128, 128), cuts=grid(128, 128, 64), looks={'': (['textures/outside/outfactory8'], (128, 68, 50), (98, 60, 46))}, rusty=3),
    'sopanel13': dict(make=('base13', 'sopanel13'), zones=z_sopanel13, bare=.25, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([BW+'sopanel13'], (90, 95, 93), (78, 80, 84))}, rusty=1),
    'enwall11': dict(make=('base13', 'enwall11'), zones=z_enwall11, bare=.2, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([EN+'enwall11'], (66, 61, 51), (74, 72, 66))}, rusty=2.6),
    'mcityc29': dict(make=('base13', 'mcityc29'), entities=True, zones=z_mcityc29, bare=.2, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([MC+'mcityc29'], (150, 156, 148), (112, 116, 116)), 'rusty': ([MC+'mcityc29rusty'], (76, 72, 62), (72, 70, 64))}, rusty=1,
        lamp=(214, 212, 200), glow=(1, .98, .92), glowing={'': 'parm0 * global0\n\t\tgreen\tparm1 * global0\n\t\tblue\tparm2 * global0', 'rusty': 'parm0\n\t\tgreen\tparm1\n\t\tblue\tparm2'}),
    'lfwall18a': dict(make=('base13', 'lfwall18a'), zones=z_lfwall18a, bare=.25, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BW+'lfwall18a'], (62, 67, 69), (64, 65, 60)), 'a': (['textures/alphalabs/a_lfwall18a', BW+'a_lfwall18a'], (22, 46, 64), (60, 62, 54))}, rusty=1.8),
    'r2panel2b': dict(make=('base13', 'r2panel2b'), zones=z_r2panel2b, bare=.3, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'a_r2panel2_02'], (90, 78, 70), (92, 60, 40))}, rusty=4),
    'gotbflat1': dict(make=('base13', 'gotbflat1'), bare=.15, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'gotbflat1'], (20, 38, 52), (62, 64, 64))}, rusty=.8),
    'stepanel6': dict(make=('base13', 'stepanel6'), zones=z_stepanel6, bare=.2, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'stepanel6'], (190, 192, 185), (62, 63, 62))}, rusty=.5),
    'lfwall31b': dict(make=('base13', 'lfwall31b'), zones=z_lfwall31b, bare=.2, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([BW+'lfwall31b'], (76, 74, 62), (62, 64, 62))}, rusty=2),
    'mchangar15': dict(make=('base13', 'mchangar15'), zones=z_mchangar15, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mchangar15'], (150, 72, 22), (118, 70, 38)), 'b': ([MC+'mcityb22'], (132, 128, 116), (108, 106, 98))}, rusty=1.8),
    'enwall6': dict(make=('base13', 'enwall6'), zones=z_enwall6, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([EN+'enwall6'], (76, 78, 73), (72, 70, 48))}, rusty=2.4),
    'minwall1': dict(make=('base13', 'minwall1'), bare=.15, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BW+'minwall1'], (118, 130, 121), (108, 112, 108)), 'mc': ([MC+'minwall1'], (128, 135, 139), (110, 112, 112)), 'blu': ([BW+'minwall1blu'], (100, 108, 115), (106, 108, 110)), 'yel': ([BW+'minwall1yel'], (164, 152, 102), (110, 108, 98))}, rusty=.7),
    'mcityc6_2': dict(make=('base13', 'mcityc6_2'), zones=z_mcityc6_2, bare=.2, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([MC+'mcityc6_2'], (172, 174, 162), (126, 126, 116))}, rusty=.5),
    'sopanel10a': dict(make=('base13', 'sopanel10a'), bare=.25, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BW+'sopanel10a'], (80, 82, 82), (78, 80, 80)), 'b': ([BW+'sopanel10'], (108, 116, 112), (96, 100, 98))}, rusty=1.2),
    'sopanel9': dict(make=('base13', 'sopanel9'), zones=z_sopanel9, bare=.2, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([BW+'sopanel9'], (142, 148, 146), (104, 108, 106))}, rusty=.6),
    'sopanel25': dict(make=('base13', 'sopanel25'), zones=z_sopanel25, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'sopanel25'], (78, 82, 76), (42, 44, 48))}, rusty=1),
    'outfactory_new4': dict(make=('base14', 'outfactory_new4'), zones=z_outfactory_new4, bare=.1, size=(480, 320), cuts=grid(480, 320, 160), looks={'': (['textures/outside/outfactory_new4'], (112, 98, 80), (80, 68, 58))}, rusty=2.8),
    'skpanel25': dict(make=('base14', 'skpanel25'), zones=z_skpanel25, bare=.2, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([BW+'skpanel25'], (90, 98, 93), (92, 98, 94)), 'a': ([BW+'skpanel25a'], (68, 74, 71), (70, 76, 72))}, rusty=1),
    'tecserver1side': dict(make=('base14', 'tecserver1side'), entities=True, zones=z_tecserver1side, bare=.15, size=(64, 128), cuts=grid(64, 128, 64), looks={'': (['textures/object/tecserver1side'], (36, 48, 60), (48, 47, 46))}, rusty=.5),
    'stepanel5a': dict(make=('base14', 'stepanel5a'), zones=z_stepanel5a, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'stepanel5a'], (156, 158, 152), (72, 72, 73)), 'blu': ([BW+'stepanel5ablu'], (72, 77, 84), (72, 70, 70)), 'grn': ([BW+'stepanel5agrn'], (102, 113, 107), (72, 71, 70)), 'dirty': (['textures/dirty/stepanel5a_dirty'], (112, 108, 98), (70, 66, 62))}, rusty=.7),
    'stepanel5b': dict(make=('base14', 'stepanel5b'), zones=z_stepanel5b, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'stepanel5b'], (164, 166, 160), (66, 66, 67)), 'grn': ([BW+'stepanel5bgrn'], (102, 113, 107), (64, 64, 64))}, rusty=.7),
    'sopanel15b': dict(make=('base14', 'sopanel15b'), bare=.2, size=(8, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([BW+'sopanel15b'], (72, 77, 81), (76, 78, 80))}, rusty=.8),
    'mcityb20': dict(make=('base14', 'mcityb20'), zones=z_mcityb20, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mcityb20d'], (78, 82, 83), (74, 77, 78)), 'b': ([MC+'mcityb20b'], (124, 122, 102), (96, 100, 94))}, rusty=1.2),
    'sopanel2b5': dict(make=('base14', 'sopanel2b5'), zones=z_sopanel2b5, bare=.2, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'sopanel2b5'], (78, 84, 80), (62, 64, 72))}, rusty=.7, decals=[('UAC', '+x', 32, 101, 7, (214, 218, 216))]),
    'sopanel2b4': dict(make=('base14', 'sopanel2b4'), zones=z_sopanel2b4, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'sopanel2b4'], (76, 82, 78), (62, 64, 72))}, rusty=.7, decals=[('UAC', '+x', 64, 101.4, 5.4, (214, 218, 216))]),
    'lfwall21': dict(make=('base14', 'lfwall21'), zones=z_lfwall21, bare=.3, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'lfwall21'], (112, 58, 30), (62, 63, 60)), 'b': ([BW+'lfwall21b', 'textures/phobos/pj_lfwall21b'], (62, 66, 66), (60, 62, 60)), 'al': (['textures/alphalabs/a_lfwall21b'], (24, 46, 64), (62, 63, 56))}, rusty=1.8),
    'skpanel5': dict(make=('base14', 'skpanel5'), bare=.2, size=(32, 64), res=1024, cuts=[(2, 32)], looks={'': ([BW+'skpanel5'], (45, 50, 48), (96, 101, 97))}, rusty=.8),
    'reactorwall1a3': dict(make=('base14', 'reactorwall1a3'), zones=z_reactorwall1a3, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'reactorwall1a3'], (108, 115, 113), (92, 98, 97)), '4': ([BW+'reactorwall1a4'], (112, 119, 118), (66, 70, 68)), '5': ([BW+'reactorwall1a5'], (52, 68, 68), (72, 84, 80))}, rusty=.8),
    'minwall3a': dict(make=('base14', 'minwall3a'), zones=z_minwall3a, bare=.15, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'minwall3a'], (120, 132, 125), (66, 65, 65)), 'gho': ([BW+'ghowall3a'], (52, 68, 60), (66, 65, 65)), 'blu': ([BW+'minwall3ablu'], (74, 82, 89), (64, 63, 63)), 'yel': ([BW+'minwall3ayel'], (168, 158, 106), (110, 110, 114))}, rusty=.7),
    'minwall3dcut': dict(make=('base14', 'minwall3dcut'), zones=z_minwall3dcut, bare=.15, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': ([BW+'minwall3dcut'], (112, 122, 116), (98, 102, 98)), 'blu': ([BW+'minwall3dcutblu'], (142, 150, 156), (112, 116, 118)), 'yel': ([BW+'minwall3dcutyel'], (166, 154, 104), (108, 106, 96))}, rusty=.7),
    'gotbflat2': dict(make=('base14', 'gotbflat2'), bare=.15, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'gotbflat2'], (24, 34, 44), (100, 97, 92))}, rusty=.7),
    'conpanel7a': dict(make=('base14', 'conpanel7a'), entities=True, bare=.15, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': (['textures/object/conpanel7a'], (200, 204, 198), (150, 152, 150)), 'tec': (['textures/object/conpanel7atec'], (78, 78, 80), (80, 80, 82))}, rusty=.4),
    'mcityc15': dict(make=('base14', 'mcityc15'), zones=z_mcityc15, bare=.15, size=(16, 64), res=1024, cuts=[(2, 32)], looks={'': ([MC+'mcityc15'], (102, 108, 97), (90, 94, 86))}, rusty=.7),
    'stehalllight': dict(make=('base14', 'stehalllight'), entities=True, bare=.15, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': (['textures/base_light/stehalllight'], (128, 128, 126), (74, 74, 74)), 'global': (['textures/base_light/stehalllight_global'], (128, 128, 126), (74, 74, 74)), 'off': (['textures/base_light/stehalllight_off'], (128, 128, 126), (74, 74, 74))}, rusty=.8,
        lamp=(206, 206, 200), glow=(1, 1, 1), glowing={'': 'parm0 * 2\n\t\tgreen\tparm1 * 2\n\t\tblue\tparm2 * 2', 'global': 'parm0 * 2 * global0\n\t\tgreen\tparm1 * 2 * global1\n\t\tblue\tparm2 * 2 * global2'}),
    'lfwall32': dict(make=('base15', 'lfwall32'), zones=z_lfwall32, bare=.2, size=(192, 384), cuts=grid(192, 384, 96), looks={'': ([BW+'lfwall32'], (112, 118, 116), (84, 74, 66))}, rusty=1),
    'reactortrim3': dict(make=('base15', 'reactortrim3'), zones=z_reactortrim3, bare=.1, size=(896, 448), cuts=grid(896, 448, 224), looks={'': (['textures/base_trim/reactortrim3'], (80, 80, 79), (128, 129, 126))}, rusty=1),
    'outfactory13': dict(make=('base15', 'outfactory13'), zones=z_outfactory13, bare=.1, size=(64, 128), cuts=grid(64, 128, 64), looks={'': (['textures/outside/outfactory13'], (116, 90, 76), (90, 70, 60))}, rusty=2.6),
    'cavwarhaz1': dict(make=('base15', 'cavwarhaz1'), zones=z_cavwarhaz1, bare=.15, size=(16, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': (['textures/caves/cavwarhaz1'], (196, 148, 14), (70, 62, 50))}, rusty=1.6),
    'maldoor': dict(make=('base15', 'maldoor'), zones=z_maldoor, bare=.1, size=(96, 160), cuts=grid(96, 160, 80), looks={'': (['textures/recyc_wall/maldoor_org02_d'], (168, 68, 28), (66, 52, 38))}, rusty=3),
    'sopanel28': dict(make=('base15', 'sopanel28'), zones=z_sopanel28, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'sopanel28'], (86, 91, 88), (56, 58, 66))}, rusty=1),
    'reactorwalla3': dict(make=('base15', 'reactorwalla3'), bare=.15, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'reactorwalla3a'], (110, 117, 116), (88, 94, 92)), 'b': ([BW+'reactorwalla3b'], (30, 30, 29), (36, 36, 35))}, rusty=.8),
    'cavwafpanel3': dict(make=('base15', 'cavwafpanel3'), zones=z_cavwafpanel3, bare=.2, size=(64, 128), cuts=grid(64, 128, 64), looks={'': (['textures/caves/cavwafpanel3'], (88, 81, 73), (60, 54, 48))}, rusty=2),
    'stelabwafer3': dict(make=('base15', 'stelabwafer3'), bare=.1, size=(32, 32), res=1024, cuts=[(1, 16), (2, 16)], looks={'': ([BW+'stelabwafer3'], (76, 76, 77), (80, 80, 80)), 'mc': ([MC+'stelabwafer3'], (126, 134, 138), (110, 114, 116))}, rusty=.6),
    'snpanel8': dict(make=('base16', 'snpanel8'), zones=z_snpanel8, bare=.15, size=(224, 224), cuts=grid(224, 224, 112), looks={'': ([BW+'snpanel8'], (84, 77, 66), (84, 78, 68))}, rusty=1.2),
    'redskybuilding3': dict(make=('base16', 'redskybuilding3'), zones=z_redskybuilding3, bare=.2, size=(128, 256), cuts=grid(128, 256, 64), looks={'': (['textures/outside/a_redskybuilding3_d01'], (92, 72, 58), (84, 64, 52))}, rusty=2),
    'track': dict(make=('base16', 'track'), zones=z_track, bare=.2, size=(64, 64), res=1024, cuts=grid(64, 64, 32), looks={'': (['textures/outside/track'], (86, 94, 84), (128, 126, 120))}, rusty=1.6),
    's_stairs': dict(make=('base16', 's_stairs'), zones=z_s_stairs, bare=.1, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([CA+'s_stairs'], (124, 86, 56), (110, 88, 66))}, rusty=2),
    'sfltrim7y': dict(make=('base16', 'sfltrim7y'), zones=z_sfltrim7y, bare=.1, size=(64, 16), res=1024, cuts=[(1, 32)], looks={'': (['textures/base_trim/a_sfltrim7_d01', 'textures/base_trim/a_sfltrim7_d02'], (192, 140, 14), (90, 70, 44))}, rusty=1.6),
    'mcityb12': dict(make=('base16', 'mcityb12'), zones=z_mcityb12, bare=.2, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': (['textures/mcity/mcityb12'], (126, 98, 52), (72, 64, 52))}, rusty=1),
    'cavfgirder2': dict(make=('base16', 'cavfgirder2'), zones=z_cavfgirder2, bare=.04, size=(16, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([CA+'a_cavfgirder2_'+x for x in ('d02b', 'd03b', 'd02', 'd03')], (222, 168, 36), (62, 46, 38))}, rusty=1),
    'sfltrim7': dict(make=('base16', 'sfltrim7'), bare=.15, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': (['textures/base_trim/sfltrim7'], (54, 36, 26), (104, 78, 62))}, rusty=2),
    'conpanel6': dict(make=('base16', 'conpanel6'), bare=.2, size=(64, 36), res=1024, cuts=[(1, 32)], looks={'': (['textures/object/conpanel6tec'], (76, 75, 75), (88, 88, 88)), 'b': (['textures/object/conpanel6'], (166, 167, 161), (140, 140, 136))}, rusty=.6,
        lamp=(150, 118, 60), glow=(1, .72, .3), glowing={'': '1.5', 'b': '1.5'}),
    'diamondstairs': dict(make=('base16', 'diamondstairs'), zones=z_diamondstairs, bare=.3, size=(80, 20), res=1024, cuts=[(1, 40)], looks={'': ([CA+'a_diamondstairs_d01i', CA+'a_diamondstairs_d01l'], (74, 54, 42), (96, 58, 44))}, rusty=1.6),
    'bluetex1e2': dict(make=('base16', 'bluetex1e2'), zones=z_bluetex1e2, bare=.15, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'a_bluetex1e2_03'], (98, 80, 74), (96, 62, 50))}, rusty=2),
    'bluetex3k2': dict(make=('base16', 'bluetex3k2'), bare=.2, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': (['textures/base_trim/bluetex3k2', 'textures/base_trim/bluetex3k2_ed'], (106, 106, 100), (112, 112, 106))}, rusty=1),
    'treadpanel': dict(make=('base16', 'treadpanel'), bare=.3, size=(48, 24), res=1024, cuts=[(1, 24)], looks={'': (['textures/base_trim/a_treadpanel_d03'], (50, 47, 40), (58, 54, 46))}, rusty=1),
    'tinnytrim': dict(make=('base16', 'tinnytrim'), zones=z_tinnytrim, bare=.15, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([HE+'tinnytrim'], (36, 25, 21), (112, 102, 88))}, rusty=.8),
    'tiles32': dict(make=('base17', 'tiles32'), stain=0.05, bare=0, size=(64, 64), res=1024, looks={'': (['textures/lab/medtile01'], (206, 205, 200), (150, 148, 142)), 'c': (['textures/washroom/rfceilingtile01'], (206, 206, 200), (150, 148, 142))}, rusty=0),
    'tiles8': dict(make=('base17', 'tiles8'), stain=0.08, bare=0, size=(32, 32), res=1024, looks={'': (['textures/washroom/btile01'], (186, 183, 178), (80, 78, 74)), 'g': (['textures/washroom/greenbtile01'], (76, 100, 108), (60, 66, 68)), 'b': (['textures/washroom/blackbtile01'], (40, 40, 38), (60, 60, 58))}, rusty=0),
    'lfwall1a': dict(make=('base17', 'lfwall1a'), bare=.2, size=(32, 32), res=512, looks={'': ([BW+'lfwall1a'], (92, 92, 90), (90, 90, 88))}, rusty=1),
    'cavslashtrim': dict(make=('base17', 'cavslashtrim'), zones=z_cavslashtrim, bare=.1, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([CA+'cavslashtrim'], (66, 82, 54), (84, 82, 70))}, rusty=1.6),
    'metal1': dict(make=('base17', 'metal1'), zones=z_metal1, bare=.1, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([HE+'metal1'], (84, 46, 28), (74, 56, 44))}, rusty=1.5),
    'mcityc9': dict(make=('base17', 'mcityc9'), zones=z_mcityc9, stain=0.1, bare=.1, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mcityc9'], (184, 184, 170), (84, 86, 84))}, rusty=.8),
    'sopanel2b2': dict(make=('base17', 'sopanel2b2'), zones=z_sopanel2b2, stain=0.12, bare=.1, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'sopanel2b2'], (94, 99, 96), (72, 78, 84))}, rusty=.6),
    'mchangar12': dict(make=('base17', 'mchangar12'), zones=z_mchangar12, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mchangar12'], (72, 70, 69), (96, 94, 90))}, rusty=.8),
    'minwall3': dict(make=('base17', 'minwall3'), bare=.15, size=(64, 128), res=1024, cuts=grid(64, 128, 32), looks={'': ([BW+'minwall3'], (112, 126, 118), (110, 112, 110)), 'yel': ([BW+'minwall3yel'], (164, 152, 100), (110, 112, 110))}, rusty=.7),
    'mcityc14': dict(make=('base17', 'mcityc14'), bare=.1, size=(32, 64), res=1024, cuts=[(2, 32)], looks={'': ([MC+'mcityc14'], (116, 124, 110), (112, 116, 108))}, rusty=.6),
    'enwall2': dict(make=('base17', 'enwall2'), zones=z_enwall2, bare=.15, size=(32, 256), res=1024, cuts=[(2, 64), (2, 128), (2, 192)], looks={'': (['textures/enpro/enwall2'], (96, 94, 62), (92, 92, 88))}, rusty=1),
    'cavwafpanel1win': dict(make=('base17', 'cavwafpanel1win'), zones=z_cavwafpanel1win, bare=.2, size=(64, 128), res=1024, cuts=grid(64, 128, 32), looks={'': ([CA+'cavwafpanel1win'], (78, 71, 63), (70, 64, 57))}, rusty=1),
    'whiteroof2': dict(make=('base17', 'whiteroof2'), bare=.05, size=(64, 64), res=1024, looks={'': (['textures/lab/whiteroof2_d'], (92, 92, 80), (134, 134, 126))}, rusty=.2),
    'mcitya5': dict(make=('base18', 'mcitya5'), zones=z_mcitya5, stain=.12, bare=.1, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([MC+'mcitya5'], (206, 208, 194), (84, 88, 84))}, rusty=.6, decals=[('T4902a', '+x', 27.4, 72.4, 2.6, (70, 74, 70)), ('MIXOM', '+x', 100.4, 72.4, 2.6, (70, 74, 70)), ('UAC', '+x', 64, 40, 4.4, (206, 208, 204))]),
    'mcityc6': dict(make=('base18', 'mcityc6'), zones=z_mcityc6, stain=.12, bare=.1, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([MC+'mcityc6'], (204, 206, 190), (92, 96, 94))}, rusty=.6),
    'mcityc27a': dict(make=('base18', 'mcityc27a'), zones=z_mcityc27a, stain=.25, bare=.1, size=(64, 128), cuts=grid(64, 128, 32), looks={'': ([MC+'mcityc27a'], (94, 99, 95), (112, 114, 108))}, rusty=.8),
    'minpanel1w': dict(make=('base18', 'minpanel1w'), zones=z_minpanel1w, stain=.25, bare=.1, size=(64, 128), cuts=grid(64, 128, 32), looks={'': ([BW+'minpanel1'], (80, 90, 84), (74, 74, 76)), '_y': ([BW+'minpanel1yel'], (170, 160, 112), (128, 128, 130)), '_b': ([BW+'minpanel1blu'], (110, 117, 124), (128, 128, 130)), '_g': ([BW+'ghopanel1'], (62, 74, 66), (98, 98, 100))}, rusty=.8),
    'sopanel1': dict(make=('base18', 'sopanel1'), zones=z_sopanel1, stain=.2, bare=.1, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'sopanel1'], (108, 114, 110), (104, 104, 104))}, rusty=.6, decals=[('UAC', '+x', 116, 69, 3.6, (214, 124, 48))]),
    'reactorwall1': dict(make=('base18', 'reactorwall1'), zones=z_reactorwall1, bare=.3, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'reactorwall1'], (88, 87, 78), (84, 82, 74))}, rusty=1),
    'lfwall14b': dict(make=('base18', 'lfwall14b'), zones=z_lfwall14b, bare=.3, size=(64, 128), cuts=grid(64, 128, 32), accent=(112, 58, 34), looks={'': ([BW+'lfwall14b'], (74, 76, 74), (72, 74, 72))}, rusty=1),
    'gotbwall1vent': dict(make=('base18', 'gotbwall1vent'), bare=.2, size=(64, 128), cuts=grid(64, 128, 32), accent=(36, 52, 68), looks={'': ([BW+'gotbwall1vent'], (98, 98, 98), (84, 84, 84))}, rusty=.8),
    'skpanel8a': dict(make=('base18', 'skpanel8a'), bare=.15, size=(16, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([BW+'skpanel8a'], (92, 100, 94), (88, 86, 86))}, rusty=.6),
    'skpanel3': dict(make=('base18', 'skpanel3'), bare=.2, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([BW+'skpanel3'], (102, 113, 110), (78, 84, 82)), 'a': ([BW+'skpanel3a'], (66, 76, 69), (58, 62, 60)), 'b': ([BW+'skpanel3b'], (66, 76, 69), (58, 62, 60)), 'a_dust': ([BW+'skpanel3a_dust'], (82, 83, 63), (76, 76, 60)), 'b_dust': ([BW+'skpanel3b_dust'], (82, 83, 63), (76, 76, 60))}, rusty=.8,
        lamp=(66, 68, 70), glow=(1, 1, 1), glowing={**{v: 'parm0 * .32\n\t\tgreen\tparm1 * .58\n\t\tblue\tparm2 * .6' for v in ('', 'b', 'b_dust')}, **{v: 'parm0 * 1.4\n\t\tgreen\tparm1 * .3\n\t\tblue\tparm2 * .08' for v in ('a', 'a_dust')}}),
    'yelhaz2': dict(make=('base18', 'yelhaz2'), zones=z_yelhaz2, bare=.1, size=(64, 64), res=1024, cuts=grid(64, 64, 32), looks={'': (['textures/base_trim/yelhaz2', 'textures/base_trim/yelhaz2_ed'], (206, 148, 34), (58, 40, 32))}, rusty=1.8),
    'lfwall13c': dict(make=('base18', 'lfwall13c'), zones=z_lfwall13c, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), accent=(130, 66, 24), looks={'': ([BW+'lfwall13c'], (48, 55, 58), (62, 62, 60)), '_al': (['textures/alphalabs/a_lfwall13c'], (18, 31, 45), (42, 42, 36)), '2': ([BW+'lfwall13c2'], (88, 48, 30), (80, 78, 76)), '_pj': (['textures/phobos/pj_lfwall13c'], (72, 59, 46), (62, 62, 60))}, rusty=1),
    'outfactory7': dict(make=('base18', 'outfactory7'), zones=z_outfactory7, bare=.2, size=(128, 128), cuts=grid(128, 128, 64), looks={'': (['textures/outside/outfactory7'], (124, 86, 71), (112, 90, 80))}, rusty=1.2),
    'mcityc26': dict(make=('base19', 'mcityc26'), zones=z_mcityc26, stain=.12, bare=.1, size=(16, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([MC+'mcityc26'], (208, 210, 194), (96, 98, 90))}, rusty=.6),
    'minwall9': dict(make=('base19', 'minwall9'), zones=z_minwall9, stain=.2, bare=.15, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'minwall9'], (72, 80, 77), (98, 100, 98)), '_blu': ([BW+'minwall9blu'], (72, 89, 104), (98, 100, 100)), '_mc': ([MC+'minwall9'], (60, 64, 66), (76, 78, 78))}, rusty=.9),
    'mchangar8': dict(make=('base19', 'mchangar8'), zones=z_mchangar8, bare=.2, size=(64, 64), res=1024, cuts=grid(64, 64, 32), accent=(92, 72, 58), looks={'': ([MC+'mchangar8'], (100, 78, 66), (44, 38, 30))}, rusty=1.6),
    'mcityc4': dict(make=('base19', 'mcityc4'), zones=z_mcityc4, stain=.12, bare=.1, size=(16, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([MC+'mcityc4'], (218, 220, 204), (104, 106, 108))}, rusty=.6),
    'mcityc31': dict(make=('base19', 'mcityc31'), zones=z_mcityc31, stain=.25, bare=.1, size=(64, 128), cuts=grid(64, 128, 32), accent=(196, 74, 20), looks={'': ([MC+'mcityc31'], (102, 109, 103), (112, 113, 106)), 'a': ([MC+'mcityc31a'], (102, 109, 103), (112, 113, 106))}, rusty=.8),
    'mcityc27': dict(make=('base19', 'mcityc27'), zones=z_mcityc27, stain=.25, bare=.1, size=(64, 128), cuts=grid(64, 128, 32), accent=(226, 146, 20), looks={'': ([MC+'mcityc27'], (96, 101, 97), (112, 113, 106))}, rusty=.8),
    'mcityb23': dict(make=('base19', 'mcityb23'), zones=z_mcityb23, stain=.2, bare=.15, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([MC+'mcityb23'], (152, 150, 137), (100, 98, 92))}, rusty=1, decals=[('LOCK DOORS', '+x', 64, 16.4, 3.6, (178, 176, 162))]),
    'minwall5': dict(make=('base19', 'minwall5'), stain=.25, bare=.15, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([BW+'minwall5'], (46, 69, 61), (122, 124, 128)), 'b': ([BW+'minwall5b'], (125, 139, 130), (122, 124, 128)), 'byel': ([BW+'minwall5byel'], (184, 174, 126), (122, 124, 128))}, rusty=.8),
    'gotbwall4b': dict(make=('base19', 'gotbwall4b'), zones=z_gotbwall4b, stain=.25, bare=.15, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'gotbwall4b'], (66, 80, 89), (92, 92, 92))}, rusty=.8),
    'gotbwall1': dict(make=('base19', 'gotbwall1'), stain=.25, bare=.2, size=(64, 128), cuts=grid(64, 128, 32), accent=(26, 48, 66), looks={'': ([BW+'gotbwall1'], (82, 90, 96), (92, 92, 92))}, rusty=.8),
    'skpanel13': dict(make=('base19', 'skpanel13'), zones=z_skpanel13, stain=.15, bare=.15, size=(16, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([BW+'skpanel13'], (88, 96, 94), (104, 112, 112)), 'a': ([BW+'skpanel13a'], (118, 127, 127), (138, 146, 146))}, rusty=.4),
    'skpanel7': dict(make=('base19', 'skpanel7'), zones=z_skpanel7, bare=.2, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([BW+'skpanel7'], (70, 78, 75), (72, 78, 75))}, rusty=.8,
        lamp=(168, 182, 178), glow=(.86, 1, .97), glowing={'': 'parm0 * 1.4\n\t\tgreen\tparm1 * 1.4\n\t\tblue\tparm2 * 1.4'}),
    'enwall1': dict(make=('base20', 'enwall1'), bare=.25, size=(128, 128), cuts=grid(128, 128, 64), accent=(206, 206, 194), looks={'': (['textures/enpro/enwall1'], (92, 98, 84), (62, 56, 50)), 'a': (['textures/enpro/enwall1a'], (92, 90, 86), (62, 56, 50))}, rusty=.9),
    'enwall10': dict(make=('base20', 'enwall10'), zones=z_enwall10, bare=.2, size=(64, 128), cuts=grid(64, 128, 32), accent=(118, 118, 114), looks={'': (['textures/enpro/enwall10'], (88, 85, 68), (78, 76, 66))}, rusty=.8, lamp=(220, 226, 214)),
    'hoser5': dict(make=('base20', 'hoser5'), normals=lambda P, N: cables.normals('hoser5', P, N), relief=lambda P: (cables.braid(P)-.5)*.09, zones=z_hoser5, bare=0, stain=.2, size=(128, 64), cuts=grid(128, 64, 32), looks={'': (['textures/object/hoser5'], (84, 84, 86), (40, 40, 40)), '6': (['textures/object/hoser6'], (54, 48, 74), (40, 40, 40))}, rusty=.2),
    'gohoser': dict(make=('base20', 'gohoser'), normals=lambda P, N: cables.normals('gohoser', P, N), zones=z_gohoser, bare=0, stain=.2, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'y': (['textures/object/gohoser_y'], (196, 116, 26), (40, 40, 40)), 'b': (['textures/object/gohoser_b'], (26, 72, 104), (40, 40, 40))}, rusty=.2),
    'cpupanels1a': dict(make=('base20', 'cpupanels1a'), zones=z_cpupanels1a, bare=.2, size=(32, 64), res=1024, cuts=[(2, 32)], accent=(66, 64, 52), looks={'': (['textures/object/cpupanels1a'], (62, 78, 76), (84, 88, 86))}, rusty=.8),
    'conpanel1': dict(make=('base20', 'conpanel1'), zones=z_conpanel1, bare=.15, stain=.2, size=(64, 64), res=1024, cuts=grid(64, 64, 32), accent=(222, 154, 34), looks={'': (['textures/object/conpanel1'], (150, 152, 147), (150, 152, 148)), 'tec': (['textures/object/conpanel1tec'], (70, 70, 70), (92, 92, 92))}, rusty=.4,
        lamp=(200, 204, 190), glow=(1, 1, .8), glowing={'': '.8\n\t\tgreen\t.8\n\t\tblue\t.8', 'tec': '.8\n\t\tgreen\t.8\n\t\tblue\t.8'}),
    'boxpanel6': dict(make=('base20', 'boxpanel6'), zones=z_boxpanel6, bare=.2, size=(64, 64), res=1024, cuts=grid(64, 64, 32), looks={'': (['textures/base_wall/a_boxpanel_06'], (82, 74, 66), (84, 62, 48)), '_rust': (['textures/base_wall/boxpanel_rust'], (44, 38, 30), (48, 40, 32))}, rusty=1.8),
    'sopcrate': dict(make=('base20', 'sopcrate'), zones=z_sopcrate, entities=True, stain=.25, bare=0, size=(96, 96), cuts=grid(96, 96, 48), accent=(84, 104, 82), looks={'': (['textures/object/sopbox1'], (90, 92, 82), (116, 118, 108)), 'saw': (['textures/object/sopcsawbox'], (122, 56, 18), (78, 74, 36))}, rusty=.1, decals=[('4903', '+x', 20.6, 83.4, 4.2, (28, 34, 32))]),
    # the last ones of the original game
    'meshplate': dict(make=('base32', 'meshplate'), floor=True, zones=z_meshplate, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': (['textures/caves/cavtrfloor2dust'], (92, 74, 62), (74, 64, 57)), 'f': (['textures/caves/cavtrfloor1dust'], (94, 76, 63), (76, 65, 58))}, bare=.05, stain=.3, rusty=1.0),
    'ribframe': dict(make=('base32', 'ribframe'), zones=z_ribframe, size=(16, 32), res=1024, looks={'': ([BF+'doortrim'], (92, 92, 86), (56, 55, 51))}, bare=.08, stain=.25, rusty=.4),
    'hallplate': dict(make=('base32', 'hallplate'), size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([BF+'stehallpanel'], (138, 140, 141), (72, 73, 74))}, bare=.06, stain=.15, rusty=.2),
    'louvrewall': dict(make=('base32', 'louvrewall'), zones=z_louvrewall, size=(112, 102), cuts=grid(112, 102, 56), looks={'': ([BF+'floorpgrate'], (78, 98, 108), (104, 105, 105))}, bare=.05, stain=.25, rusty=.4, lamp=(150, 168, 166), glow=(.62, .7, .68), glowing={'': 'throbtable[ time * .5 ]'}),
    'eightbars': dict(make=('base32', 'eightbars'), size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'sflpanel3'], (68, 64, 60), (80, 78, 72))}, bare=.08, stain=.35, rusty=.8),
    'hatchlane': dict(make=('base32', 'hatchlane'), floor=True, zones=z_hatchlane, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BF+'bluetex1c_ed'], (68, 68, 58), (66, 74, 70))}, bare=.06, stain=.3, rusty=.25),
    'clipstrip': dict(make=('base32', 'clipstrip'), floor=True, size=(16, 64), res=1024, looks={'': ([BF+'reactorfloor2a'], (156, 157, 152), (92, 92, 91))}, bare=.1, stain=.25, rusty=.4),
    'bulgestrip': dict(make=('base32', 'bulgestrip'), floor=True, size=(16, 64), res=1024, looks={'': ([BF+'reactorfloor2b'], (156, 157, 152), (92, 92, 91))}, bare=.1, stain=.25, rusty=.4),
    'slotstep': dict(make=('base32', 'slotstep'), floor=True, zones=z_slotstep, size=(128, 16), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BF+'a_stairs_d01'], (56, 52, 48), (52, 46, 42)), 'b': ([BF+'a_stairs_d02'], (104, 94, 84), (88, 78, 70))}, bare=.1, stain=.3, rusty=.8),
    'diaggrate': dict(make=('base32', 'diaggrate'), floor=True, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'sflgrate2diag'], (72, 66, 61), (72, 66, 61)), 'a': ([BF+'sflgrate2adiag'], (100, 103, 104), (100, 103, 104))}, bare=.2, stain=.25, rusty=.7),
    'chevronstep': dict(make=('base32', 'chevronstep'), floor=True, zones=z_chevronstep, size=(64, 16), res=1024, cuts=[(1, 32)], looks={'': ([BF+'sofloor2'], (138, 142, 147), (156, 158, 160))}, bare=.08, stain=.2, rusty=.3),
    'diamondplate': dict(make=('base32', 'diamondplate'), floor=True, size=(32, 32), res=1024, looks={'': ([BF+'diamond05'], (84, 84, 78), (84, 84, 78)), 'r': ([BF+'diamond05rust'], (76, 65, 57), (76, 65, 57))}, bare=.2, stain=.3, rusty=.8),
    'longtile': dict(make=('base32', 'longtile'), size=(32, 64), res=1024, cuts=[(2, 32)], looks={'': ([BF+'ghotile2'], (92, 92, 94), (92, 92, 94))}, bare=.1, stain=.12, impacts=0, rusty=.1),
    'liftdeck': dict(make=('base32', 'liftdeck'), floor=True, zones=z_liftdeck, size=(256, 256), res=4096, cuts=grid(256, 256, 64), looks={'': (['textures/base_wall/sab_shieldfloor'], (92, 95, 102), (68, 82, 62))}, bare=.05, stain=.2, rusty=.3),
    'ringpipe': dict(make=('base32', 'ringpipe'), bend=True, zones=z_ringpipe, size=(32, 256), res=1024, cuts=[(2, 32*k) for k in range(1, 8)], looks={'': ([BT+'reactorpipe2'], (198, 200, 194), (92, 90, 80))}, bare=.04, stain=.2, rusty=.5),
    # pipes, which the engine bends
    'pipeflange': dict(make=('base25', 'pipeflange'), bend=True, zones=z_pipeflange, bare=.12, stain=.25, size=(64, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={
        'red': ([OB+'tecpipe1red'], (62, 25, 30), (96, 96, 98)), 'yel': ([OB+'tecpipe1yel'], (132, 104, 66), (84, 84, 86)), 'blk': ([OB+'tecpipe1blk'], (38, 38, 39), (100, 100, 100)), 'burn': ([OB+'tecpipe1blkburn'], (32, 32, 33), (80, 80, 82)),
        'ayel': ([OB+'a_tecpipe1yel'], (116, 90, 50), (92, 86, 78)), 'ared': ([OB+'a_tecpipe1red'], (64, 26, 22), (86, 74, 62)), 'ablk': ([OB+'a_tecpipe1blkdirty'], (40, 40, 41), (100, 94, 88))}, rusty=1.2),
    'pipeclip': dict(make=('base25', 'pipeclip'), bend=True, zones=z_pipeclip, bare=.12, stain=.3, size=(64, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={
        'sil': ([OB+'tecpipe2sil'], (96, 96, 98), (72, 72, 74)), 'blu': ([OB+'tecpipe2blu'], (40, 42, 60), (68, 68, 72)), 'grn': ([OB+'tecpipe2grn'], (24, 35, 30), (66, 68, 70)),
        'asil': ([OB+'a_tecpipe2sil'], (90, 87, 83), (82, 80, 78)), 'agrn': ([OB+'a_tecpipe2grn'], (42, 46, 30), (72, 68, 64)), 'ablu': ([OB+'a_tecpipe2blu'], (26, 30, 50), (66, 58, 52))}, rusty=1),
    'pipebracket': dict(make=('base25', 'pipebracket'), bend=True, zones=z_pipebracket, bare=.12, stain=.3, size=(64, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([OB+'tecpipe3grn'], (94, 103, 99), (86, 85, 88)), 'a': ([OB+'a_tecpipe3grn'], (98, 103, 93), (90, 86, 82))}, rusty=1.2),
    'pipeholes': dict(make=('base25', 'pipeholes'), bend=True, zones=z_pipeholes, bare=.12, stain=.3, size=(64, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={
        '02': ([BT+'a_reactorpipe_02black_fin', BT+'a_reactorpipe_02blackb_fin', BT+'a_reactorpipe_02blackb_fin_ns'], (66, 56, 51), (58, 46, 40)), '02b': ([BT+'a_reactorpipe_02b_fin'], (142, 130, 125), (134, 112, 100)), '03c': ([BT+'a_reactorpipe_03c_fin'], (64, 52, 32), (104, 74, 40)),
        '03': ([BT+'a_reactorpipe_03_fin'], (72, 56, 48), (104, 74, 42)), '03b': ([BT+'a_reactorpipe_03b_fin'], (74, 66, 42), (104, 74, 42)), '01': ([BT+'a_reactorpipe_01_fin'], (98, 72, 62), (134, 82, 60)), '05': ([BT+'a_reactorpipe_05_fin'], (100, 82, 78), (150, 92, 52)), '05b': ([BT+'a_reactorpipe_05b_fin'], (84, 68, 62), (124, 104, 76))}, rusty=2.2),
    'pipeworn': dict(make=('base25', 'pipeworn'), bend=True, zones=z_pipeworn, bare=.15, stain=.4, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': (['textures/outside/outpipe1'], (67, 70, 66), (76, 68, 62))}, rusty=2.5),
    # floors, and ceilings of the same pictures
    'bigplate': dict(make=('base24', 'bigplate'), zones=z_bigplate, bare=.25, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BF+'sflpanel8'], (68, 64, 60), (78, 73, 67))}, rusty=.8),
    'railplate': dict(make=('base24', 'railplate'), bare=.25, stain=.3, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BF+'gothallpanel2'], (52, 65, 77), (140, 140, 138))}, rusty=.4),
    'concretevent': dict(make=('base24', 'concretevent'), bare=0, stain=.4, size=(32, 32), res=1024, looks={'': ([BF+'floorvent02'], (106, 103, 96), (106, 103, 96))}, rusty=0),
    'plaintile': dict(make=('base24', 'plaintile'), bare=.1, stain=.1, impacts=0, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'ghotile3', BF+'ghotile3a'], (92, 92, 94), (92, 92, 94)), 'ste': ([BF+'stetile3'], (206, 206, 206), (206, 206, 206))}, rusty=0),
    'slotgrate5': dict(make=('base24', 'slotgrate5'), bare=.35, stain=.3, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': ([BF+'sflgrate5'], (66, 62, 58), (76, 72, 66))}, rusty=1.2),
    'slotgrate4': dict(make=('base24', 'slotgrate4'), bare=.35, stain=.3, size=(64, 16), res=1024, cuts=[(1, 32)], looks={'': ([BF+'sflgrate4'], (62, 59, 56), (76, 72, 66))}, rusty=1.2),
    'bargrate': dict(make=('base24', 'bargrate'), zones=z_bargrate, bare=.3, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'a_sflpanel4a_01'], (106, 72, 54), (104, 72, 56))}, rusty=1.5),
    'studplate': dict(make=('base24', 'studplate'), bare=.4, stain=.3, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'sflpanel4b'], (72, 71, 69), (62, 61, 59))}, rusty=.6),
    'studlid': dict(make=('base24', 'studlid'), zones=z_studlid, bare=.05, size=(32, 64), res=1024, cuts=[(2, 32)], looks={'': ([BF+'a_skpanel5_03'], (70, 58, 52), (72, 60, 56))}, rusty=1.5),
    'clipplate': dict(make=('base24', 'clipplate'), bare=.3, stain=.4, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'sflpanel1b'], (68, 63, 59), (92, 86, 80))}, rusty=1),
    'grillplate': dict(make=('base24', 'grillplate'), zones=z_grill, bare=.35, size=(32, 32), res=1024, looks={'': ([BF+'grill_floor3'], (64, 63, 60), (56, 56, 54)), '5': ([BF+'grill_floor5'], (62, 58, 54), (92, 60, 36))}, rusty=1),
    'treadplate2': dict(make=('base24', 'treadplate2'), zones=z_treadplate2, bare=.35, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'diafloor', 'textures/phobos/pj_diafloor'], (72, 76, 69), (70, 71, 66))}, rusty=.8),
    'rustslots': dict(make=('base24', 'rustslots'), zones=z_rustslots, bare=.35, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'4': ([BF+'a_sfloor_04_fin'], (104, 78, 60), (100, 68, 56))}, rusty=1.5),
    'rustslots2': dict(make=('base24', 'rustslots2'), zones=z_rustslots, bare=.35, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'3': ([BF+'a_sfloor_03_fin'], (72, 56, 42), (70, 50, 42)), '2': ([BF+'a_sfloor_02_fin'], (80, 72, 62), (82, 56, 48))}, rusty=1.5),
    'hatchplate': dict(make=('base24', 'hatchplate'), bare=.35, stain=.4, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'sflpanel5'], (64, 63, 62), (68, 67, 66))}, rusty=.8),
    'ceilinglid': dict(make=('base24', 'ceilinglid'), bare=.25, stain=.3, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'ghoceiling1a'], (40, 45, 49), (74, 74, 76))}, rusty=.4),
    'ceilinglid2': dict(make=('base24', 'ceilinglid2'), bare=.25, stain=.3, accent=(62, 64, 66), size=(128, 64), res=1024, cuts=grid(128, 64, 64), looks={'': ([BF+'ghoceiling2a'], (42, 47, 52), (74, 74, 77))}, rusty=.4),
    'rodtrim': dict(make=('base24', 'rodtrim'), bare=.3, stain=.35, size=(16, 64), res=1024, cuts=[(2, 32)], looks={'': ([BF+'insettrim'], (58, 68, 65), (124, 122, 114))}, rusty=.8),
    # floors and ceilings, second part
    'hexplates': dict(make=('base26', 'hexplates'), floor=True, zones=z_hexplates, bare=.25, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': (['textures/recyc_floor/recycfloor1_1_fin'], (92, 57, 35), (84, 58, 42))}, rusty=1.6),
    'clampgrate': dict(make=('base26', 'clampgrate'), floor=True, zones=z_clampgrate, bare=.25, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': (['textures/recyc_floor/a_sen_techgrate_02_fin'], (98, 80, 42), (84, 72, 48))}, rusty=1.4),
    'ribmat': dict(make=('base26', 'ribmat'), floor=True, zones=z_ribmat, bare=.05, stain=.3, accent=(66, 66, 67), size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'stefloormat1'], (44, 44, 44), (92, 92, 92))}, rusty=.2),
    'discfloor': dict(make=('base26', 'discfloor'), floor=True, zones=z_discfloor, edges=.5, bare=.15, stain=.3, accent=(168, 92, 40), size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'sofloor3'], (84, 88, 96), (84, 88, 92))}, rusty=.4),
    'studtile': dict(make=('base26', 'studtile'), floor=True, bare=.2, stain=.18, size=(32, 32), res=1024, looks={'': ([BF+'squaretile'], (122, 119, 115), (104, 103, 100))}, rusty=.5),
    'eventile': dict(make=('base26', 'eventile'), floor=True, bare=.12, stain=.18, size=(32, 32), res=1024, looks={'': ([BF+'ghotile1'], (100, 100, 101), (100, 100, 101))}, rusty=.3),
    'slotfloor': dict(make=('base26', 'slotfloor'), floor=True, zones=z_slotfloor, bare=.3, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'sflgrate3'], (50, 48, 46), (62, 60, 57))}, rusty=.9),
    'lockplate': dict(make=('base26', 'lockplate'), floor=True, bare=.3, stain=.45, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'sflpanel4'], (60, 59, 58), (66, 65, 63))}, rusty=.7),
    'holeplate': dict(make=('base26', 'holeplate'), floor=True, zones=z_holeplate, relief=lambda P: -.12*holes(P), bare=.12, stain=.18, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'ghofloor1c'], (144, 144, 146), (120, 120, 122))}, rusty=.3),
    'trayplate': dict(make=('base26', 'trayplate'), floor=True, bare=.3, stain=.4, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': ([BF+'reactorwalk1a'], (42, 42, 38), (62, 62, 57))}, rusty=.8),
    'hingeplate': dict(make=('base26', 'hingeplate'), floor=True, zones=z_hingeplate, relief=lambda P: -.2*ovals(P), bare=.2, size=(128, 64), res=1024, cuts=grid(128, 64, 64), looks={'': (['textures/caves/cavfloorflat1'], (66, 60, 57), (112, 60, 42)), '_y': (['textures/caves/cavfloorflat1yel'], (150, 112, 44), (104, 62, 48))}, rusty=1.3),
    # small walls, a lift floor and trims
    'liftpad': dict(make=('base27', 'liftpad'), zones=z_liftpad, floor=True, bare=.3, stain=.3, accent=(150, 150, 146), size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'lflift'], (64, 65, 63), (102, 104, 100))}, rusty=.35),
    'fiveboards': dict(make=('base27', 'fiveboards'), bend=True, zones=z_fiveboards, bare=.12, stain=.3, accent=(196, 92, 40), size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'sopanel1a'], (106, 111, 108), (62, 70, 68))}, rusty=.7),
    'partition': dict(make=('base27', 'partition'), bare=.08, stain=.14, impacts=.4, size=(64, 128), res=1024, cuts=grid(64, 128, 64), looks={'': ([BW+'offcubicleframe1'], (124, 124, 126), (118, 118, 120))}, rusty=.1),
    'chutewall': dict(make=('base27', 'chutewall'), zones=z_chutewall, bare=.3, stain=.12, accent=(112, 96, 74), size=(64, 256), cuts=[(1, 32)]+[(2, k) for k in range(32, 256, 32)], looks={'': (['textures/outside/outfactory12'], (98, 94, 88), (104, 76, 60))}, rusty=1.2),
    'footpost': dict(make=('base27', 'footpost'), bare=.2, stain=.35, accent=(168, 104, 40), size=(16, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([BW+'a_sopanel2a_d01b'], (64, 61, 57), (72, 66, 60)), 'g': ([BW+'sopanel2a'], (80, 90, 86), (84, 92, 90))}, rusty=.9),
    'grooveseam': dict(make=('base27', 'grooveseam'), bare=.15, stain=.18, size=(16, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': (['textures/base_door/stedoorframe2_trim'], (122, 122, 124), (122, 122, 124))}, rusty=.3),
    'enamelplate': dict(make=('base27', 'enamelplate'), bare=0, stain=.14, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': (['textures/object/a_conpanel7'], (122, 176, 158), (96, 116, 108)), 'blk': (['textures/object/a_conpanel7blk'], (54, 53, 53), (58, 57, 57))}, rusty=.3),
    # curved in most places, so they need the engine that bends panels
    'pipeouter': dict(make=('base29', 'pipeouter'), bend=True, zones=z_pipeouter, bare=.15, stain=.25, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': (['textures/outside/outerpipe'], (108, 103, 90), (74, 76, 62))}, rusty=.8),
    'pipesleeve': dict(make=('base29', 'pipesleeve'), bend=True, bare=.08, stain=.3, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([MC+'mcitypipe2'], (98, 44, 32), (98, 62, 55)), 'blk': ([MC+'mcitypipe1'], (50, 50, 50), (62, 62, 62))}, rusty=.7),
    'pipegrip': dict(make=('base29', 'pipegrip'), bend=True, zones=z_pipegrip, bare=.06, stain=.2, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': (['textures/washroom/bpipe'], (200, 196, 174), (70, 72, 68))}, rusty=.5),
    'pipebraid': dict(make=('base29', 'pipebraid'), bend=True, zones=z_pipebraid, bare=.04, stain=.25, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={
        '': (['textures/object/tecpipebraid2'], (124, 134, 130), (52, 52, 53)), 'org': (['textures/object/tecpipebraid3'], (204, 134, 54), (52, 52, 53)), 'blu': (['textures/object/tecpipebraid4'], (44, 64, 112), (52, 52, 53)), 'red': (['textures/object/tecpipebraid4red'], (124, 40, 34), (52, 52, 53)), 'dirt': (['textures/object/tecpipebraid2dirt'], (74, 76, 72), (54, 50, 46))}, rusty=.6),
    'pipelattice': dict(make=('base29', 'pipelattice'), zones=z_pipelattice, bare=.1, stain=.35, accent=(120, 70, 34), size=(128, 256), cuts=grid(128, 256, 64), looks={'': (['textures/recyc_wall/girders2pipesb_fin'], (72, 68, 42), (92, 56, 34))}, rusty=2.6),
    'twinblind': dict(make=('base29', 'twinblind'), bend=True, zones=z_twinblind, bare=.08, stain=.25, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([EN+'encyl10'], (212, 214, 204), (60, 68, 76))}, rusty=.6),
    'sheetbay': dict(make=('base29', 'sheetbay'), bend=True, zones=z_sheetbay, relief=lambda P: .2*np.sin(P[:, 1]*2*np.pi/(256/84)), bare=.06, stain=.18, accent=(84, 150, 176), res=4096, size=(256, 256), cuts=grid(256, 256, 64), looks={'': ([BW+'xiantex3_dark'], (158, 157, 154), (128, 124, 118))}, rusty=.9),
    'gripplate': dict(make=('base29', 'gripplate'), bare=.12, stain=.3, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'xiantex2'], (86, 92, 93), (72, 78, 79))}, rusty=.4),
    'valvebay': dict(make=('base29', 'valvebay'), bend=True, zones=z_valvebay, bare=.15, stain=.35, accent=(196, 116, 48), size=(384, 128), cuts=grid(384, 128, 64), looks={'': ([BW+'xiantex1'], (180, 173, 166), (190, 191, 184)), 'dark': ([BW+'xiantex1_dark'], (132, 127, 122), (140, 141, 136)), 'delta1': (['specialcase/delta1/xiantex1'], (180, 173, 166), (190, 191, 184))}, rusty=.8,
        lamp=(206, 206, 180), glow=(1, 1, .86), glowing={'': '.3 * sintable[ .15 + time * .5 ] + .7', 'dark': '.3 * sintable[ .15 + time * .5 ] + .7', 'delta1': '( global0 == 0 ) * ( .3 * sintable[ .15 + time * .5 ] + .7 )'}),
    'slimpost': dict(make=('base29', 'slimpost'), bare=.06, stain=.12, size=(16, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([MC+'mcityc18a'], (198, 204, 201), (170, 174, 172))}, rusty=.3),
    'corewall': dict(make=('base29', 'corewall'), bend=True, bare=.1, stain=.2, accent=(176, 96, 68), size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'cpuwall2'], (212, 212, 204), (190, 191, 184))}, rusty=.4,
        lamp=(220, 218, 212), glow=(1, .98, .95), glowing={'': 'parm0 * 2\n\t\tgreen\tparm1 * 2\n\t\tblue\tparm2 * 2'}),
    'oddplates': dict(make=('base30', 'oddplates'), zones=z_oddplates, bare=.1, stain=.3, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BF+'a_bluetex1a_02'], (104, 84, 66), (84, 74, 66)), 'g': ([BF+'bluetex1a_ed'], (76, 76, 67), (74, 74, 68))}, rusty=1.6),
    'halfgrate': dict(make=('base30', 'halfgrate'), floor=True, zones=z_halfgrate, bare=.3, stain=.3, size=(32, 32), res=1024, looks={'': ([BF+'grill_floor'], (126, 126, 118), (76, 76, 73))}, rusty=.7),
    'threeplanks': dict(make=('base30', 'threeplanks'), bare=.15, stain=.3, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([BF+'sflcgateceiling1'], (42, 39, 34), (34, 31, 28))}, rusty=.7),
    'deeptray': dict(make=('base30', 'deeptray'), bare=.1, stain=.2, size=(128, 64), cuts=grid(128, 64, 64), looks={'': ([BF+'ghoceiling2'], (54, 57, 60), (66, 69, 72))}, rusty=.3),
    'holehatch': dict(make=('base30', 'holehatch'), floor=True, bare=.25, stain=.3, size=(64, 128), res=1024, cuts=grid(64, 128, 32), looks={'': ([BF+'reactorfloor1'], (88, 88, 82), (68, 66, 64))}, rusty=.8),
    'treadhatch': dict(make=('base30', 'treadhatch'), floor=True, zones=z_treadhatch, bare=.25, stain=.3, size=(64, 128), res=1024, cuts=grid(64, 128, 32), looks={
        '': ([BF+'a_reactorfloor2_1_fin'], (62, 60, 59), (96, 93, 91)), 'r': ([BF+'a_reactorfloor2_2_fin'], (86, 72, 62), (130, 110, 94)), 'haz': ([BF+'a_reactorfloor2_1b_fin'], (62, 60, 59), (96, 93, 91)), 'p': ([BF+'reactorfloor2'], (108, 108, 104), (134, 134, 129))}, rusty=1.0),
    'honeyplates': dict(make=('base30', 'honeyplates'), floor=True, zones=z_honeyplates, bare=.06, stain=.3, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BF+'gothoneytrap2'], (56, 51, 45), (44, 40, 35))}, rusty=.8),
    'gripfloor': dict(make=('base30', 'gripfloor'), floor=True, edges=.5, bare=.1, stain=.2, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'stetilepygrip4'], (44, 44, 45), (44, 44, 45))}, rusty=.2),
    'quadtile': dict(make=('base30', 'quadtile'), zones=z_quadtile, floor=True, bare=0, impacts=0, edges=.15, stain=.14, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'stectile1quad'], (182, 187, 169), (134, 137, 122)), 'g': ([BF+'stetile1green'], (184, 188, 181), (142, 146, 140))}, rusty=.1),
    'doorgutter': dict(make=('base30', 'doorgutter'), bare=.2, stain=.25, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': (['textures/base_door/deldoorgutter'], (136, 136, 138), (76, 76, 78))}, rusty=.5),
    'sunkpipe': dict(make=('base30', 'sunkpipe'), zones=z_sunkpipe, bare=.12, stain=.3, size=(32, 64), res=1024, cuts=[(2, 32)], looks={'': ([BF+'a_insettrim_d01a'], (66, 66, 64), (82, 78, 72)), 'g': ([BF+'a_insettrim_d01g'], (66, 64, 62), (84, 70, 60)), 'b': ([BF+'a_insettrim_d01b'], (66, 66, 64), (82, 80, 78))}, rusty=1.4),
    'notchstrip': dict(make=('base30', 'notchstrip'), bare=.2, stain=.2, size=(64, 8), res=1024, cuts=[(1, 16), (1, 32), (1, 48)], looks={'': ([BF+'sflframetrim1'], (78, 73, 69), (78, 73, 69))}, rusty=.8),
    'hoodwall': dict(make=('base31', 'hoodwall'), size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'bluetex1e2'], (112, 110, 108), (122, 130, 126))}, bare=.12, stain=.35, rusty=.8),
    'storehatch': dict(make=('base31', 'storehatch'), zones=z_storehatch, size=(64, 128), cuts=grid(64, 128, 64), looks={'': (['textures/base_door/stor_door'], (48, 58, 64), (46, 52, 54))}, bare=.12, stain=.35, rusty=1.2),
    'ventlocker': dict(make=('base31', 'ventlocker'), zones=z_ventlocker, size=(64, 128), cuts=grid(64, 128, 64), looks={'r': ([BW+'a_r2panel'], (92, 88, 82), (88, 62, 46)), '': ([BW+'r2panel'], (92, 94, 94), (84, 84, 82))}, bare=.12, stain=.35, rusty=1.2),
    'instrlocker': dict(make=('base31', 'instrlocker'), size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'gotbflat4'], (32, 32, 31), (46, 55, 62))}, bare=.1, stain=.2, rusty=.3),
    'plankgate': dict(make=('base31', 'plankgate'), zones=z_plankgate, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'sopanel2b3'], (96, 104, 100), (88, 96, 92))}, bare=.1, stain=.25, accent=(44, 56, 56), rusty=.4),
    'greenniche': dict(make=('base31', 'greenniche'), zones=z_greenniche, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'doomwall03_03_fin'], (150, 124, 104), (128, 86, 44))}, bare=.02, stain=.4, accent=(104, 106, 82), rusty=1.4),
    'stackplates': dict(make=('base31', 'stackplates'), zones=z_stackplates, size=(64, 128), cuts=grid(64, 128, 64), looks={'': ([BW+'sopanel1b'], (98, 104, 102), (104, 106, 106))}, bare=.08, stain=.2, rusty=.3),
    'footlamp': dict(make=('base31', 'footlamp'), size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'lfwall3'], (62, 62, 64), (58, 57, 56))}, bare=.1, stain=.25, rusty=.4, lamp=(226, 208, 168), glow=(1, .88, .64), glowing={'': '.55'}),
    'washpanel': dict(make=('base31', 'washpanel'), zones=z_washpanel, size=(128, 128), cuts=grid(128, 128, 64), looks={'': (['textures/washroom/rfwallpanel04'], (30, 44, 42), (62, 56, 40))}, bare=.06, stain=.25, rusty=.4),
    'toothsill': dict(make=('base31', 'toothsill'), zones=z_toothsill, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BT+'bluetex3j_ed'], (100, 98, 94), (104, 96, 90))}, bare=.12, stain=.3, rusty=.7),
    'lidsill': dict(make=('base31', 'lidsill'), zones=z_lidsill, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BT+'bluetex3i_ed'], (100, 104, 94), (92, 82, 72))}, bare=.08, stain=.3, rusty=.5),
    'longtray': dict(make=('base31', 'longtray'), size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BW+'gotbpanel2'], (36, 33, 28), (38, 38, 40))}, bare=.1, stain=.2, rusty=.2),
    'shorttray': dict(make=('base31', 'shorttray'), size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': ([BW+'gotbpanel1'], (36, 33, 28), (38, 38, 40))}, bare=.1, stain=.2, rusty=.2),
    'pegsheet': dict(make=('base31', 'pegsheet'), size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BW+'lfwall10'], (86, 88, 98), (92, 94, 102))}, bare=.12, stain=.3, rusty=.2),
    'padledge': dict(make=('base31', 'padledge'), size=(32, 8), res=1024, cuts=[(1, 16)], looks={'': ([BT+'rustrim', BT+'rustrim_ed'], (74, 73, 68), (74, 73, 68))}, bare=.12, stain=.3, rusty=.5),
    'ribfactory': dict(make=('base31', 'ribfactory'), zones=z_ribfactory, size=(128, 128), cuts=grid(128, 128, 64), looks={'': (['textures/outside/outfactory4'], (132, 112, 90), (100, 96, 92))}, bare=.05, stain=.35, rusty=1.2),
    'slotlamp': dict(make=('base31', 'slotlamp'), size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': (['textures/base_light/snpanel15light'], (72, 70, 56), (74, 72, 58)), 'b': (['textures/base_light/snpanel15lightb'], (72, 70, 56), (74, 72, 58))}, bare=.1, stain=.3, rusty=.8, lamp=(200, 194, 166), glow=(1, 1, 1), glowing={'': 'parm0\n\t\tgreen\tparm1 * .93\n\t\tblue\tparm2 * .55', 'b': 'parm0 * .8\n\t\tgreen\tparm1 * .8\n\t\tblue\tparm2 * .87'}),
    'tubetrim': dict(make=('base31', 'tubetrim'), zones=z_tubetrim, size=(128, 16), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': (['textures/base_light/a_trimlight_04_fin'], (90, 80, 34), (100, 88, 40)), 'g': (['textures/base_light/a_trimlight_01_fin'], (90, 80, 34), (112, 118, 122)), 'r': (['textures/base_light/a_trimlight_08_fin'], (112, 70, 44), (128, 72, 54))}, bare=.05, stain=.25, rusty=1.0, lamp=(196, 196, 194), glow=(.35, .35, .34), glowing={k: 'blamptable[ time * 5 ]' for k in ('', 'g', 'r')}),
    'covertrim': dict(make=('base31', 'covertrim'), zones=z_covertrim, size=(128, 16), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': (['textures/base_light/a_trimlight_04b_fin'], (90, 80, 34), (100, 88, 40)), 'g': (['textures/base_light/a_trimlight_01b_fin'], (90, 80, 34), (112, 118, 122))}, bare=.05, stain=.25, rusty=1.0),
    'slotstrip': dict(make=('base31', 'slotstrip'), size=(128, 16), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BW+'a_sopanel2c_d01f'], (58, 53, 51), (58, 53, 51)), 'e': ([BW+'a_sopanel2c_d01e'], (142, 142, 142), (120, 120, 120)), 'b': ([BW+'a_sopanel2c_d01b'], (46, 52, 56), (64, 50, 44))}, bare=.1, stain=.3, rusty=.8),
    'ninerib': dict(make=('base31', 'ninerib'), size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BW+'steribpanel3'], (70, 77, 84), (74, 80, 86))}, bare=.1, stain=.25, rusty=.3),
    'scratchbar': dict(make=('base31', 'scratchbar'), zones=z_scratchbar, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BT+'a_sfltrim5_d05a'], (198, 146, 28), (198, 146, 28)), 'b': ([BT+'a_sfltrim5_d05b', BT+'a_sfltrim5_d04'], (206, 154, 28), (206, 154, 28))}, bare=.04, stain=.2, rusty=.4),
    'crosscover': dict(make=('base27', 'crosscover'), bend=True, zones=z_crosscover, bare=.05, stain=.16, size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([EN+'encyl7'], (212, 215, 206), (196, 198, 190))}, rusty=.5),
    'ribbedsteel': dict(make=('base8', 'stewall6'), relief=lambda P: .07*np.sin(P[:, 1]*2*np.pi/1.6), bend=True, bare=.12, stain=.2, size=(64, 128), res=1024, cuts=grid(64, 128, 64), looks={'': ([BW+'stewall6grn'], (134, 148, 140), (120, 126, 120)), 'y': ([BW+'stewall6yel'], (166, 156, 114), (130, 126, 112))}, rusty=.4),
    'floorgrate': dict(make=('base23', 'floorgrate'), zones=z_floorgrate, bare=.35, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'sflgrate2'], (78, 74, 69), (88, 80, 72)), 'a': ([BF+'sflgrate2a'], (92, 94, 96), (92, 94, 96)), 'cav': ([BF+'sflgrate1cav'], (92, 74, 62), (88, 74, 62)), 'r': ([BF+'a_sflgrate2_01_fin'], (80, 66, 60), (80, 62, 54))}, rusty=1.5),
    'floorslots': dict(make=('base23', 'floorslots'), zones=z_floorslots, bare=.4, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'sfloor'], (74, 74, 72), (92, 93, 92))}, rusty=1),
    'deckplates': dict(make=('base23', 'deckplates'), zones=z_deck, bare=.25, stain=.25, accent=(40, 40, 42), size=(128, 128), cuts=grid(128, 128, 64), looks={'': ([BF+'sofloor1'], (84, 88, 94), (84, 88, 92))}, rusty=.4),
    'deckplate': dict(make=('base23', 'deckplate'), zones=z_deck, bare=.25, size=(128, 128), cuts=grid(128, 128, 64), looks={'a': ([BF+'a_sofloor1_d01a', BF+'a_sofloor1_d01aclean'], (72, 70, 70), (84, 66, 54)), 'c': ([BF+'a_sofloor1_d01c'], (54, 54, 46), (74, 58, 42)), 'f': ([BF+'a_sofloor1_d01f'], (126, 128, 123), (134, 104, 76))}, rusty=1.5),
    'hexfloor': dict(make=('base23', 'hexfloor'), zones=z_hexfloor, bare=.3, size=(128, 128), cuts=grid(128, 128, 64), looks={'': (['textures/caves/cavhexfloor2'], (142, 133, 114), (110, 96, 80)), 'dark': (['textures/caves/cavhexrubber1'], (82, 72, 66), (70, 62, 58))}, rusty=1),
    'treadplate': dict(make=('base23', 'treadplate'), zones=z_treadplate, bare=.35, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'a_diafloor_1b_fin'], (72, 66, 62), (84, 68, 60))}, rusty=1.5),
    'flatplate1d': dict(make=('base23', 'flatplate1d'), bare=.25, stain=.35, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'sflpanel1d'], (74, 71, 67), (74, 71, 67))}, rusty=.5),
    'floortiles': dict(make=('base23', 'floortiles'), bare=0, stain=.1, size=(64, 64), res=1024, cuts=[(1, 32), (2, 32)], looks={'': ([BF+'stectile1quad2'], (184, 188, 170), (184, 188, 170))}, rusty=0),
    'stecolumn1m': dict(make=('base22', 'stecolumn1m'), zones=z_stecolumn1m, size=(32, 128), looks={'': ([MC+'stecolumn1'], (128, 131, 114), (88, 94, 100))}, rusty=1.8,
        decals=[('UAC TM 4403', '+x', 16, 7.0, 2.5, (206, 206, 196)), ('REGULATIONS REQUIRE', '+x', 16, 3.6, 1.35, (190, 190, 180))]),
    'stecolumn1p': dict(make=('base22', 'stecolumn1p'), bare=.1, stain=.12, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([BW+'stecolumn1'], (206, 210, 203), (150, 152, 152)), 'grn': ([BW+'stecolumn1grn'], (156, 172, 163), (140, 146, 142)), 'blu': ([BW+'stecolumn1blu'], (104, 119, 133), (118, 122, 126)), 'yel': ([BW+'stecolumn1yel'], (182, 170, 115), (140, 136, 118))}, rusty=.5),
    'stewall3by': dict(make=('base22', 'stewall3by'), zones=z_haz, size=(128, 128), looks={'': ([BW+'stewall3b_yel'], (196, 180, 122), (146, 146, 148))}, rusty=1.8),
    'stewall3bh': dict(make=('base22', 'stewall3bh'), zones=z_haz, size=(128, 128), looks={'yel': ([BW+'stewall3bhaz_yel'], (192, 180, 116), (146, 146, 148)), 'blu': ([BW+'stewall3bhaz_blu'], (138, 150, 170), (146, 146, 148))}, rusty=1.2,
        decals=[('UAC TM 4403', '+x', 64, 26.6, 2.6, (206, 206, 196)), ('REGULATIONS REQUIRE', '+x', 64, 22.6, 1.3, (196, 196, 186)), ('USE OF EVA ENABLED CLEARANCE', '+x', 64, 20.4, 1.3, (196, 196, 186))]),
    'post20c': dict(make=('base22', 'post20c'), zones=z_post20c, size=(32, 128), looks={'': ([EN+'enwall20'], (78, 74, 72), (86, 82, 78)), 'd': ([EN+'enwall20d'], (68, 73, 74), (76, 80, 80)), 'f': ([EN+'enwall20f'], (62, 59, 56), (70, 68, 64)), 'a': (['textures/alphalabs/a_enwall20d'], (18, 52, 78), (60, 64, 66))}, rusty=2.4),
    'minwall4y': dict(make=('base22', 'minwall4y'), size=(32, 128), res=1024, stain=.2, looks={'': ([BW+'minwall4yel'], (182, 170, 114), (140, 136, 118))}, rusty=1),
    'minwall13b': dict(make=('base22', 'minwall13b'), zones=z_minwall13, bare=.2, size=(64, 128), res=1024, cuts=grid(64, 128, 64), looks={'': ([BW+'minwall13blu'], (120, 129, 140), (112, 116, 122))}, rusty=.4),
    'enwall16d': dict(make=('base22', 'enwall16d'), zones=z_enwall16, bare=.15, size=(128, 128), res=1024, cuts=grid(128, 128, 64), looks={'d': ([EN+'enwall16d'], (128, 128, 122), (92, 92, 84))}, rusty=2),
    'lfwall18r': dict(make=('base22', 'lfwall18r'), zones=z_lfwall18r, bare=.25, size=(128, 32), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([BW+'lfwall18'], (118, 62, 32), (72, 70, 62))}, rusty=1.8),
    'lfwall16l': dict(make=('base22', 'lfwall16l'), zones=z_lfwall16, looks={'': (['textures/alphalabs/a_lfwall16a', BW+'a_lfwall16a'], (42, 56, 48), (38, 60, 80))}, rusty=1.8, decals=[('MIXOM', '+x', 32, 92, 3.2, (190, 188, 178)), ('DANGER', '+x', 36, 67.6, 1.8, BLACK), ('HOT PIPE', '+x', 36, 65, 1.2, BLACK), ('CL', '+x', 35.4, 46.6, 2.0, T)]),
    'wafer2g': dict(make=('base22', 'wafer2g'), bare=.2, size=(64, 32), res=1024, cuts=grid(64, 32, 64), looks={'': ([BW+'stelabwafer2grn'], (92, 108, 78), (88, 100, 78))}, rusty=.8),
    'lfwall2l': dict(make=('base22', 'lfwall2l'), bare=.55, cuts=[(2, 64)], looks={'': ([BW+'lfwall2glow'], (88, 93, 89), (66, 68, 68)), 'blu': ([BW+'lfwall2glow2'], (88, 93, 89), (66, 68, 68))}, rusty=2,
        lamp=(150, 150, 146), glow=(1, 1, 1), glowing={'': '1\n\t\tgreen\t.66\n\t\tblue\t.3', 'blu': 'parm0 * .45\n\t\tgreen\tparm1 * .8\n\t\tblue\tparm2'}),
    'tilelight': dict(make=('base22', 'tilelight'), bare=.4, size=(64, 64), res=1024, cuts=[(1, 32)], looks={'': (['textures/base_floor/stetile4sqlight'], (140, 141, 143), (112, 113, 115))}, rusty=.8,
        lamp=(170, 170, 170), glow=(.8, .8, .8), glowing={'': 'parm0\n\t\tgreen\tparm1\n\t\tblue\tparm2'}),
    'gotgimwall2l': dict(make=('base21', 'gotgimwall2l'), zones=z_gotgimwall2l, bare=.3, stain=.3, res=4096, size=(512, 128), cuts=grid(512, 128, 64), looks={'': (['textures/base_wall/gotgimwall2'], (98, 97, 98), (106, 104, 104))}, rusty=.7),
    'cpupanels': dict(make=('base21', 'cpupanels'), bare=.1, stain=.2, res=2048, size=(256, 64), cuts=grid(256, 64, 64), accent=(204, 122, 66), looks={'': (['textures/object/cpupanels'], (47, 60, 58), (54, 62, 61))}, rusty=.4,
        lamp=(10, 9, 8), glow=screens.glow, glowing={'': '.9\n\t\tgreen\t.9\n\t\tblue\t.9'}),
    'gotbpanel2light': dict(make=('base21', 'gotbpanel2light'), bare=.2, size=(128, 32), res=1024, cuts=grid(128, 32, 32), looks={'': (['textures/base_wall/gotbpanel2light'], (38, 38, 38), (78, 75, 72))}, rusty=.8,
        lamp=(200, 200, 196), glow=(1, 1, 1), glowing={'': 'parm0\n\t\tgreen\tparm1\n\t\tblue\tparm2'}),
    'redskyroadwall': dict(make=('base21', 'redskyroadwall'), bare=.25, stain=.35, size=(128, 64), cuts=grid(128, 64, 32), looks={'': (['textures/outside/redskyroadwall'], (94, 93, 90), (88, 84, 78))}, rusty=2.2),
    'sfltrim5': dict(make=('base21', 'sfltrim5'), bare=.2, size=(64, 16), res=1024, cuts=[(1, 16), (1, 32), (1, 48)], looks={'': (['textures/base_trim/sfltrim5', 'textures/base_trim/sfltrim5a'], (60, 47, 40), (72, 58, 48)), '_y': (['textures/base_trim/a_sfltrim5_d01', 'textures/base_trim/a_sfltrim5_d03'], (196, 144, 18), (104, 78, 26)), '_yd': (['textures/base_trim/a_sfltrim5_d02'], (156, 114, 14), (92, 70, 24))}, rusty=1.6),
    'sfltrim2': dict(make=('base21', 'sfltrim2'), bare=.2, size=(64, 8), res=1024, cuts=[(1, 16), (1, 32), (1, 48)], looks={'': (['textures/base_trim/sfltrim2'], (60, 48, 41), (72, 60, 50)), '1': (['textures/base_trim/sfltrim1'], (66, 64, 61), (78, 75, 71))}, rusty=1.6),
    'tltrim': dict(make=('base21', 'tltrim'), bare=.2, size=(32, 8), res=1024, cuts=[(1, 16)], looks={'': (['textures/base_light/tltrim'], (66, 54, 46), (74, 60, 50)), 'rim': (['textures/base_light/trimlightrim', 'textures/base_light/trimlightrim_d'], (84, 83, 79), (92, 91, 88))}, rusty=1.4),
    'servertex1': dict(make=('base20', 'servertex1'), zones=z_servertex1, stain=.2, bare=.1, size=(192, 96), cuts=[(1, 48), (1, 96), (1, 144), (2, 48)], accent=(214, 214, 208), looks={'': (['textures/object/servertex1'], (158, 154, 144), (100, 98, 92))}, rusty=.3),
    'outfactory14': dict(make=('base17', 'outfactory14'), zones=z_outfactory14, bare=.15, size=(128, 16), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': (['textures/outside/outfactory14'], (94, 66, 54), (108, 104, 100))}, rusty=1.6),
    'sopanel15': dict(make=('base15', 'sopanel15'), bare=.2, size=(32, 128), res=1024, cuts=[(2, 32), (2, 64), (2, 96)], looks={'': ([BW+'sopanel15'], (122, 126, 120), (176, 176, 164))}, rusty=.6),
    'striplight3': dict(make=('base15', 'striplight3'), entities=True, bare=.15, size=(64, 32), res=1024, cuts=[(1, 32)], looks={'': (['textures/base_light/striplight3'], (78, 84, 80), (100, 100, 100)), 'delta1': (['textures/base_light/striplight3_delta1'], (78, 84, 80), (100, 100, 100))}, rusty=.6,
        lamp=(180, 180, 178), glow=(1, 1, 1), glowing={'': 'parm0\n\t\tgreen\tparm1\n\t\tblue\tparm2', 'delta1': 'parm0 * global0\n\t\tgreen\tparm1 * global0\n\t\tblue\tparm2 * global0'}),
    'rfwallpanel02': dict(make=('base15', 'rfwallpanel02'), zones=z_rfwallpanel02, bare=.08, size=(128, 128), cuts=grid(128, 128, 64), looks={'': (['textures/washroom/rfwallpanel02'], (160, 163, 164), (84, 88, 92))}, rusty=.15),
    'edge3': dict(make=('beams', 'edge3'), size=(128, 8), res=1024, cuts=[(1, 32), (1, 64), (1, 96)], looks={'': ([MC+'mchangar3'], (206, 122, 62), (120, 112, 100))}, rusty=2.4)}
# treads of stairs in five sizes, the engine takes the one that fits (keyword "step"). They need their own file: an engine
# without that keyword would take them for walls. The same goes for the ceilings, whose pictures are on many floors too.
# a second design of the same name would silently take the place of the first, also in the packs that are out already
_tree = ast.parse(open(__file__).read()).body; _names = [t.name for t in _tree if isinstance(t, ast.FunctionDef)]+[n.value for t in _tree if isinstance(t, ast.Assign) and getattr(t.targets[0], 'id', '') == 'PANELS' for n in t.value.keys]
assert len(_names) == len(set(_names)), sorted(n for n in set(_names) if _names.count(n) > 1)
for w, d in ((56, 12), (76, 12), (64, 16), (96, 16), (128, 16)):
    PANELS['step%d' % w] = dict(make=('beams', 'step%d' % w), size=(w, d), res=2048 if w > 80 else 1024, step=True, cuts=[(1, w*.25), (1, w*.5), (1, w*.75)], rusty=3, looks={
        '': ([BW+'sopanel23'], (100, 104, 104), (112, 112, 108)), '_g': ([BF+'tecstairstepgrn'], (84, 92, 86), (106, 108, 102)),
        '_d': ([BF+'tecstairstepdirt'], (66, 63, 58), (84, 80, 72)), '_s': ([BF+'tecstairstep'], (88, 92, 96), (110, 110, 106)),
        '_c': ([BF+'coldstairs'], (62, 68, 58), (112, 112, 102)), '_r': ([BF+'a_coldstairs_02_fin', BF+'a_coldstairs_04_fin'], (74, 70, 66), (92, 88, 84))})
import stone
# brick and block walls, carved by stone.py
for n, pictures in dict(cbrick2={'': [HE+'cbrick2'], 'b': [HE+'cbrick2b']}, bricks1a={'': [HE+'bricks1a']}, sbricks1={'': [CA+'sbricks1'], 'a': [CA+'sbricks1a'], '4': [CA+'sbricks4']}, sbricks2={'': [CA+'sbricks2'], 'a': [CA+'sbricks2a']}, sbricks3={'': [CA+'sbricks3']}, sbricks5={'': [CA+'sbricks5']}, stone1={'': [HE+'stone1']}, hellblocks={'': ['textures/rock/zbtest']}, rockslabs={'': [HE+'rockfloor']}, rubblewall={'': [CA+'rubble3'], 'b': [CA+'rubble'], 'hell': [HE+'sharprock2', HE+'sharprock2noshadow']}, qfloor={'': [HE+'qfloor']}, slabfloor={'': ['textures/base_floor/textest']}, cbrick2c={'': [HE+'cbrick2c']}, tembrick1={'': [CA+'tembrick1crum'], 's': [CA+'tembrick2smoo']}, tembrick2={'': [CA+'tembrick2']}, concslab={'': [BF+'conc_panel02']}).items():
    PANELS[n] = dict(make=('stone', n), size=stone.STONE[n]['size'], rusty=0, looks={v: (m, None, None) for v, m in pictures.items()})
props.PROPS.clear()
# Second pass: designs painted by the calm look of skin.py, which needs the scanned detail maps (D3R_SCANS).
SECOND = tuple('''
lfwall5 floorgrate pipeholes gotsilvercol1 pipeflange ribs enwall19 coffer lfwall13g superpipes lfwall2 lfwall2l mcity1 r2panel2 enwall12 mcityc13
cavgrate1 lfwall13f outfactory11 floortiles lfwall15 enwall8a3 girder deckplates lfwall27a enwall13 outfactory15 enwall7 cavfgirder1 treadplate
steslashtrim flatplate1d lfwall27b pipeworn skpanel20 grate4 lfwall4 lfwall26 lfwall14g4 sgirder2 enwall18 stetrim2 enwall9 deckplate wafer louvrewall'''.split())
for n, p in PANELS.items():
    p.setdefault('size', (64, 128)); w, h = p['size']; L = p['looks']
    if n in SECOND or os.environ.get('D3R_CALM'): p['calm'] = True
    props.PROPS[n] = dict(path='models/mapobjects/d3r/%s.lwo' % n, make=p.get('make', ('walls', n)), size=p.get('res', 2048), rusty=p['rusty'], solid=[((-1, 1, 1), (0, 2, 2))], cuts=p.get('cuts', [(2, h*.25), (2, h*.5), (2, h*.75)]), old=None, zones=p.get('zones'), look=dict(stain=p.get('stain', .4), **{k: p[k] for k in ('bare', 'accent', 'relief', 'impacts', 'floor', 'edges', 'calm', 'film') if k in p}) if 'bare' in p or 'calm' in p else None, tile=tuple(map(int, p['size'])) if p.get('make', ' ')[0] == 'base' else None,
        skins={v: 'skins/d3r/'+n+v if v else None for v in L}, paint={v: l[1] for v, l in L.items()}, frame={v: l[2] for v, l in L.items()}, decals=p.get('decals', []), sharp=65, **{k: p[k] for k in ('lamp', 'glow', 'normals') if k in p})

def decls():
    mtr = skin = ''
    for n, p in PANELS.items():
        for v in p['looks']:
            mtr += 'd3r_models/city/%s%s\n{\n\tnoDisplacement\n%s\tbumpmap\td3r_models/city/%s_n.tga\n\tdiffusemap\td3r_models/city/%s%s_d.tga\n\tpbrMap\td3r_models/city/%s_orm.tga\n%s}\n\n' % (n, v, p.get('keys', ''), n, n, v, n, '\t{\n\t\tblend\tadd\n\t\tmap\td3r_models/city/%s_glow.tga\n\t\trgb\t%s\n\t}\n' % (n, p['glowing'][v]) if v in p.get('glowing', ()) else '')
            if v: skin += 'skin skins/d3r/%s%s\n{\n\td3r_models/city/%s\td3r_models/city/%s%s\n}\n\n' % (n, v, n, n, v)
    for d, t in (('materials', mtr), ('skins', skin)):
        os.makedirs('mod/'+d, exist_ok=True); open('mod/%s/00_d3r_panels.%s' % (d, 'mtr' if d == 'materials' else 'skin'), 'w', newline='\n').write('// D3R models: wall panels, written by tools/models/panels/make_panels.py\n\n'+t)

# Finished designs whose pictures also lie on curved walls: the big shaft of EnPro, cave arches, round halls. They bend there and
# stay as they are on flat walls. An engine without `bend` leaves the curved places flat.
CURVED = ('reactortrim3', 'corrugated05', 'lfwall13g', 'lfwall13f', 'lfwall27b', 'lfwall3a', 'lfwall2', 'mchangar7', 'minwall8', 'sopanel28a', 'reactorwalla3', 'reactorwall1a3',
    'enwall19', 'enwall7', 'enwall8a3', 'ribs', 'outfactory1', 'outfactory11', 'outfactory15', 'redsky2', 'sbricks1', 'sbricks2', 'sbricks3', 'sbricks5', 'tembrick1', 'tembrick2')
def options(n, p, new):
    """what the engine has to know about a design besides its size"""
    if p.get('step'): return '\tstep\t1\n\tentities\t1\n'
    if new: return '\tceiling\t1\n'
    o = '\tentities\t1\n' if p.get('entities') or p.get('bend') else ''
    if p.get('bend') or n in CURVED: o = '\tbend\t1\n'+o
    if any(any(ch.isalpha() for ch in d[0]) for d in p.get('decals', ())): o += '\tlettering\t1\n'
    return o
def definition(picture, n, p, v, new=False): return '%s {\n\tmodel\t%s\n%s\tsize\t%g %g\n%s}\n' % (picture, props.PROPS[n]['path'], '\tskin\t%s\n' % props.PROPS[n]['skins'][v] if v else '', *p['size'], options(n, p, new))
def placements(folder):
    for name, new in (('d3r', False), ('d3r_steps', True)):
        with open('%s/%s.txt' % (folder, name), 'w', newline='\n') as f:
            f.write('// D3R models: %s, written by tools/models/panels/make_panels.py\n' % ('treads on the steps of stairs, and ceilings' if new else 'panels in place of flat wall pictures'))
            for n, p in PANELS.items():
                for v, (pictures, _, _) in p['looks'].items():
                    if bool(p.get('step') or p.get('ceiling')) == new: f.writelines(definition(m, n, p, v, new) for m in pictures)

def main():
    if len(sys.argv) < 2: sys.exit(__doc__)
    if sys.argv[1] == '--step': return getattr(stone if sys.argv[3] in stone.STONE else props, sys.argv[2])(sys.argv[3], int(sys.argv[4]))
    work = os.path.abspath(sys.argv[1]); scale = sys.argv[2] if len(sys.argv) > 2 else '1'
    if work.startswith(os.path.dirname(HERE)): sys.exit('choose a work folder outside the repository')
    os.makedirs(work+'/mod/wallpanels', exist_ok=True); os.chdir(work)
    from concurrent.futures import ThreadPoolExecutor
    def one(n):
        for step in ('bake', 'texture'): subprocess.run([sys.executable, os.path.abspath(__file__), '--step', step, n, scale], check=True)
    with ThreadPoolExecutor(int(os.environ.get('JOBS', 2))) as pool: list(pool.map(one, sys.argv[3:] or PANELS))
    decls()
    placements('mod/wallpanels')

if __name__ == '__main__': main()
