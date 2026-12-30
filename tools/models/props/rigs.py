# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Things that hang from ropes: the work lights high up in the hangar of Mars City.
The rig is drawn upright, u to the right, v up and n towards the viewer, and then turned to its place in the level."""
from reactor import *

RIG = Matrix.Translation((-60, 345, 0)) @ Matrix.Rotation(math.radians(34.8), 4, 'Z') @ Matrix(((1, 0, 0, 0), (0, -.395, -.918, 5.9), (0, .918, -.395, 924.7), (0, 0, 0, 1)))
def tray(u0, u1, q, mat, e=1, segs=3): return Wx(ccw([(v, n) for v, n in q]), u0, u1, mat, e, segs)      # section (v, n) along u
def work_light():
    Bx = lambda u0, v0, u1, v1, n0, n1, m, r=1.4, e=.5: Hz(rr(u0, v0, u1, v1, r), n0, n1, m, e, 3); P = []
    # ladder frame: two square tubes, rungs, a mesh panel at one end
    for v in (17, -17): P += [Wx(rr(v-1.8, -1.8, v+1.8, 1.8, .6), -128.6, 106.4, 'frame', .4, 3)]+[Wx(rr(v-2.5, -2.5, v+2.5, 2.5, .9), u-3, u+3, 'steel', .5, 3) for u in (-126, 103.4)]
    P += [Bx(u-1.3, -16.4, u+1.3, 16.4, -1.2, 1.2, 'frame', .4) for u in (-65, -53.2, 103)]
    P += [Bx(-126, -15.4, -66.4, -12.8, -1, 1, 'steel', .3), Bx(-126, 12.8, -66.4, 15.4, -1, 1, 'steel', .3), Bx(-126, -14, -123.4, 14, -1, 1, 'steel', .3), Bx(-68.8, -14, -66.4, 14, -1, 1, 'steel', .3)]
    for s in (1, -1):
        for k in range(-20, 21):
            c = -96+k*4.6; a, b = c-s*13.6, c+s*13.6; t0, t1 = 0, 1; lo, hi = -124.4, -67.6                  # wire from (a, -13.6) to (b, 13.6), clipped to the frame
            f = lambda x: (x-a)/(b-a); t = sorted((f(lo), f(hi))); t0, t1 = max(0, t[0]), min(1, t[1])
            if t1-t0 > .05: P.append(sweep([(a+(b-a)*t0, -13.6+27.2*t0, s*.25), (a+(b-a)*t1, -13.6+27.2*t1, s*.25)], .42, 'steel', n=6))
    P += [Bx(-119, 5.4, -101, 12, .6, 1.6, 'paint', .8, .3)]+[bolt((u, 8.7, 1.5), Z, .6, .4, 'steel', 'hex') for u in (-117.3, -102.7)]
    # long lamp: housing, reflector, glass comes from the level's own light material, hood with cheeks
    body = tray(-37.6, 55.4, [(21.4, -9.2), (21.4, 11.4), (3.4, 11.4), (-10.8, 3), (-10.8, -9.2)], 'paint', 0); cut(body, tray(-25, 44, [(13.6, 9.6), (13.6, 30), (-20, 30), (-7, 4.4), (3.8, 10.2)], 'dark', 0)); P.append(bevel(body, 1.3, 4, 30))
    P += [tray(-24.6, 43.6, [(13, 9.4), (13, 11), (3.6, 10.8), (-5.8, 5.4), (-5.2, 4), (3.4, 9.2)], 'steel', .2), tray(-25.4, 44.4, [(12, 11), (13.6, 12.2), (10.6, 22.4), (9.2, 21.8)], 'frame', .5)]
    P += [tray(u, u+1.1, [(12.6, 11), (9.6, 21.6), (-2.6, 12), (-5.6, 7), (2.6, 11)], 'frame', .3) for u in (-24.4, 42.4)]
    P += [Bx(-34+j*3.6, -5, -32+j*3.6, 14, 10.6, 12.2, 'dark', .8, .4) for j in range(2)]+[tray(u, u+4, [(22.4, -10.2), (22.4, 12.3), (3.6, 12.3), (-11.8, 3.4), (-11.8, -10.2)], 'frame', .8) for u in (-29.6, 47.6)]
    P += [Fy(rr(-14, -6, 34, 6, 2), 20.6, 22.6, 'dark', .6, 3)]+[Fy(rr(-10+j*8, -4.6, -5+j*8, 4.6, 1.6), 21.6, 23.4, 'paint', .6, 3) for j in range(6)]
    P += [Bx(-20, -4, 38, 14, -10.6, -8.6, 'frame', 2, .6), Bx(-12, 1, 6, 9, -11.6, -10, 'dark', 1.2, .4)]+[bolt((u, v, -10.4), (0, 0, -1), .9, .7, 'steel', 'hex') for u in (-17.6, 35.6) for v in (-1.6, 11.6)]
    # short lamp, set lower
    b2 = tray(57.9, 94.5, [(9.4, -9.2), (9.4, 11.4), (-8.4, 11.4), (-22.8, 2.8), (-22.8, -9.2)], 'paint', 0); cut(b2, Hz(rr(69.6, -11.4, 92, 6.4, 1.6), 9.4, 30, 'dark', 0)); P.append(bevel(b2, 1.3, 4, 30))
    P += [Bx(70, -11, 91.6, 6, 8.6, 11.3, 'steel', 1.2, .3)]+[Bx(60.6, v, 66.6, v+2.4, 10.6, 12, 'dark', .8, .4) for v in (-6, -1.4, 3.2)]
    fr = Hz(rr(68, -13, 93.6, 8, 2.4), 10.6, 13, 'frame', 0); cut(fr, Hz(rr(70.6, -10.4, 91, 5.4, 1.4), 5, 20, 'dark', 0)); P += [bevel(fr, .5, 3, 30)]+[bolt((u, v, 13), Z, .8, .6, 'steel', 'hex') for u in (69.4, 92.2) for v in (-11.6, 6.6)]
    P += [Bx(63, -21, 90, -7, -10.4, -8.6, 'frame', 1.6, .5), Bx(55, -8, 58.6, 8, -5, 5, 'dark', 1, .4)]
    # hangers that hold both housings on the frame
    P += [Bx(u-2.4, v-3.4, u+2.4, v+3.4, -3.4, 3.4, 'steel', .8) for u, v in ((-34, 17), (51, 17), (64, -17), (90, -17), (-34, -15), (51, -15))]
    # two small red warning lamps under the lower tube
    for u in (-40, 44.8): P += [Bx(u-1, -21, u+1, -17, -3, -1, 'frame', .4, .3), Hz(rr(u-4, -27.8, u+4, -19.8, 1.6), -5.4, -.5, 'frame', .7, 3), Hz(rr(u-3, -26.8, u+3, -20.8, 1), -1, -.05, 'accent', .3, 2)]
    P = moved(flat(P), RIG)
    # ropes and slack cables, in the level's own axes
    M_ = Matrix.Translation((-60, 345, 0)) @ Matrix.Rotation(math.radians(34.8), 4, 'Z'); W = []
    for q in (((-347, -9.2, 990.6), (-276, -3.8, 965.7), (-207, -.4, 950.6), (-126, -.9, 940.4)), ((-348.4, 5.8, 955.7), (-276.8, 10.6, 932), (-207.4, 13.8, 918), (-126, 12.6, 909)), ((102, -.9, 940.4), (198, -7, 950.3), (281.2, -16.2, 965.2), (366.6, -27.4, 990.1)), ((102, 12.6, 909), (199.8, 7, 917.4), (283.2, -1.7, 931.1), (369.2, -12.7, 954.8))): W.append(sweep(smooth([Vector(p) for p in q], 26), 1.25, 'dark', n=10))
    for q, r in ((((-46, 13.4, 909), (-20, 15, 906.4), (10, 17, 900), (38, 19, 897.4), (62, 20, 899), (80, 20, 904)), 1.3), (((-46, 13, 907.6), (-14, 14, 906), (16, 15, 901.6), (40, 16, 900), (60, 17, 903.5)), 1)): W.append(sweep(smooth([Vector(p) for p in q], 40), r, 'rubber', n=12))
    return join('marquee', P+moved(W, M_))
def at(*q): return [tuple(RIG @ Vector(p)) for p in q]
_L, _R = 'textures/base_light/striplight3', 'textures/sfx/hangar_redflareblink'
def work_light_glass(): return [(_L, *at((-23, 3.4, 11.9), (42, 3.4, 11.9), (42, 12.5, 11.9), (-23, 12.5, 11.9)), (0, .5), (1, .5), (1, 1), (0, 1)), (_L, *at((-23, -5.5, 6.7), (42, -5.5, 6.7), (42, 3.4, 11.9), (-23, 3.4, 11.9)), (0, 0), (1, 0), (1, .5), (0, .5)),
    (_L, *at((72, -8.8, 12), (89.6, -8.8, 12), (89.6, 4.2, 12), (72, 4.2, 12)))]+[(_R, *at((u-3.1, -26.9, .1), (u+3.1, -26.9, .1), (u+3.1, -20.6, .1), (u-3.1, -20.6, .1))) for u in (-40, 44.8)]
WORK_LIGHT = [((-95, 318, 905), (20, 400, 948))]
