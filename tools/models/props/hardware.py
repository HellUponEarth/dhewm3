# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Lab and plant hardware: monitor with keyboard, X-ray boards, server rack, HydroCon tank, holding arm, turnstile, scrubber, pump."""
from fixtures import *
UPY = (0, 1, 0)
def turned(objs, a, ax='Z', at=(0, 0, 0)): return moved(flat(objs), T(*at) @ R(a, ax))
def glass_tube(m, c, axis, r, a, b, n=24, arc_=(0, 360)):
    """a game glass round an axis (0 = x, 2 = z) from a to b, seen from outside"""
    for k in range(n):
        t0, t1 = [math.radians(arc_[0]+(arc_[1]-arc_[0])*i/n) for i in (k, k+1)]
        p = (lambda t, h: (h, c[0]+r*math.cos(t), c[1]+r*math.sin(t))) if axis == 0 else (lambda t, h: (c[0]+r*math.cos(t), c[1]+r*math.sin(t), h)); u0, u1 = k/n*4, (k+1)/n*4
        yield (m, p(t0, a), p(t1, a), p(t1, b), p(t0, b), ((u0, 0), (u1, 0), (u1, 2), (u0, 2)))

# --- monitor of the CPU complex: a tube with a side display, a drive box and a folding keyboard -----------------------------------------
def cpu_monitor():
    P = []; q = rr(-11, -15.6, 21.2, 19, 1.6); b = Fy(q, .5, 7, 'paint', 0); cut(b, Fy(rr(-7.8, -11, 18, 13.4, 1.2), -2, 4.4, 'dark', 0)); P += [bevel(b, .35, 3, 30), Fy(rr(-8.6, -11.8, 18.8, 14.2, 1), 4, 5.4, 'dark', .1), Fy(rr(-7.4, -10.6, 17.6, 13, 1), 2.6, 4.2, 'screen', .3, 3)]
    P += [loft('shell', [[(x, y, z) for x, z in ccw(rr(-11+d, -15.4+d, 21.2-d, 18.8-d, 1.6))][::-1] for y, d in ((6.6, .3), (11.6, .6), (14, 4.6), (14.7, 7))], 'frame')]
    P += [Fy(rr(-6.6+k*2.2, 15.6, -5+k*2.2, 16.6, .3), .1, 1, 'dark', .08) for k in range(8)]+[Fy(rr(12.4, 15.4, 18, 17, .3), .1, 1, 'accent', .08), disc((-9.2, .6, -13.6), OUTY, .5, .3, 'lamp', .05, 12)]+[bolt((x, .5, z), OUTY, .4, .25, 'steel', 'socket') for x, z in ((-9.6, 17.6), (19.8, 17.6), (19.8, -14.2))]
    # back: cross ribs, vents, plug
    P += moved([Fy(rr(-9, -.9, 9, .9, .6), 13.4, 15.2, 'paint', .2)], T(5, 0, 1.6) @ R(45, 'Y'))+moved([Fy(rr(-9, -.9, 9, .9, .6), 13.4, 15.2, 'paint', .2)], T(5, 0, 1.6) @ R(-45, 'Y'))+[disc((5, 14.4, 1.6), UPY, 2.6, 1.2, 'dark', .2, 28)]+[Fy(rr(0+k*2, 10.6, 1.2+k*2, 12.6, .4), 13, 14.6, 'dark', .1) for k in range(6)]+[Fy(rr(1.6, -11.6, 8.4, -9.6, .4), 13, 14.6, 'dark', .1)]
    # drive box on the right
    P += [Fy(rr(22.4, -12, 32.1, 17, 1), 4.7, 12.9, 'frame', .4, 3), W(rr(6, -8, 11, 8, .6), 20.6, 23, 'dark', .2)]+[Fy(rr(23.6, z, 31, z+6.4, .6), 3.9, 5.6, 'paint', .25) for z in (8.6, 1, -10.8)]+[Fy(rr(24.6, z+3.8, 30, z+5, .3), 3.5, 4.4, 'dark', .1) for z in (8.6, 1, -10.8)]+[disc((29.6, 4, z+1.8), OUTY, .5, .3, 'lamp', .05, 12) for z in (8.6, 1)]+[Fy(rr(24.4, -3.4, 30.2, -.4, .3), 4.3, 5, 'dark', .1)]+[Fy(rr(24.8, -3+k*.9, 29.8, -2.6+k*.9, .15), 4, 4.6, 'steel', .04) for k in range(3)]+[W(rr(6, -8, 11, 13, .6), 31.8, 32.5, 'paint', .2)]
    # keyboard flap on its hinge
    f = T(5.2, -.3, -13.4) @ Matrix.Rotation(math.radians(40), 4, 'X'); P += moved([Hz(rr(-12, -7.2, 12.4, 0, .6), -1.5, -.3, 'paint', .25), Hz(rr(-11, -6.4, 11.4, -.8, .4), -.5, -.1, 'dark', .08)]+[Hz(rr(-10.6+k*1.55+(j*.3), -6+j*1.3, -9.25+k*1.55+(j*.3), -4.9+j*1.3, .2), -.3, .28, 'frame', .1) for k in range(13) for j in range(4)], f)+[bevel(cyl('hinge', (-6, .2, -14.4), X, .9, 22, 20, 'steel'), .1, 1)]
    # flat display on an arm to the left
    s = T(-20.8, -7.9, -1) @ R(35.8, 'Z'); P += moved([Fy(rr(-14, -11, 13.6, 11, .9), -1.6, 1.4, 'paint', .35, 3), Fy(rr(-12.4, -9.4, 11.6, 9.6, .5), -1.9, -1, 'dark', .1), Fy(rr(-11.8, -8.8, 11, 9, .4), -2.0, -1.2, 'screen', .08), Fy(rr(-10, -7, 10, 7, .8), 1.2, 1.9, 'frame', .2)]+[Fy(rr(-7, -5+k*2, 7, -4+k*2, .4), 1.8, 2.2, 'dark', .08) for k in range(6)]+[disc((12.6, -1.7, -10.1), OUTY, .4, .3, 'lamp', .05, 12)], s)+[bevel(cyl('hinge', (-9.7, 1.4, z), Z, 1.3, 5, 20, 'steel'), .15, 1) for z in (-9, 4)]
    return join('smallguimonitor', flat(P))
CMON = [((-11.1, .5, -15.7), (32.1, 14, 19.1)), ([(-9.2, .5), (-11.1, 3.2), (-33.7, -13.6), (-31.7, -16.3)], -11.9, 9.9) if 0 else ('column', ccw([(-9.2, .5), (-11.1, 3.2), (-33.7, -13.6), (-31.7, -16.3)]), -11.9, 9.9)]

# --- boards for X-ray pictures: half, x > 0. The pane is unlit milk glass, as in the original --------------------------------------------
def xray(h):
    """146 wide light box; h = upper edge of the pane"""
    P = []; w = 72.2; b = Fy([(0, 2), (w-.4, 2), (w-.4, h), (0, h)], -10.6, .3, 'frame', 0); P += [bevel(b, .4, 2, 30)]
    P += [Fy([(-2, 6.4), (66.6, 6.4), (66.6, h-4), (-2, h-4)], -11, -9, 'lamp', .1)]+[Fy(q, y, -9, 'paint', .4, 3) for y, q in zip((-12.6, -12.2, -12.6), ([(-2, 2), (w, 2), (w, 7), (-2, 7)], [(66, 2), (w, 2), (w, h), (66, h)], [(-2, h-4.6), (w, h-4.6), (w, h), (-2, h)]))]+[Fy(rect(x-.35, 7, x+.35, h-4.6), -11.5, -10.4, 'steel', .1) for x in (.1, 33)]
    # lower lip and header
    P += [Wx([(.3, -7.9), (-5, -7.9), (-5, -2.7), (-10.9, -2.5), (-16.9, -.7), (-16.9, .4), (-12.4, 3.4), (.3, 3.4)], -2, 69.9, 'paint', .4, 3), Wx([(-16.4, -.1), (-16.4, 1.4), (-15.8, 1.4), (-15.2, .3)], -2, 68, 'steel', .1)]
    P += [Wx([(.3, h-.6), (-12.6, h-.6), (-17.4, h+3.3), (-17.4, h+8.6), (-6, h+12), (.3, h+12)], -2, w+.3, 'paint', .5, 3), Wx([(.3, h+5), (-17.8, h+5), (-17.8, h+10), (0, h+16.6)], -2, 24, 'frame', .5, 3), Wx([(-17.9, h+4.4), (-17.9, h+8), (-16, h+8), (-16, h+4.4)], 28, 66, 'dark', .15)]
    P += [Wx([(-18.3, h+5), (-18.3, h+7.4), (-17, h+7.4), (-17, h+5)], x, x+5, 'steel' if k % 3 else 'accent', .15) for k, x in enumerate(np.arange(30, 64, 7))]+[Wx([(-18.2, h+6), (-18.2, h+9), (-17, h+9.4), (-17, h+6)], x, x+3, 'dark', .15) for x in (2, 7, 12, 17)]
    # clips that hold the films, screws, cable glands on the ends
    P += [q for x in (8, 24, 41, 57) for q in (Fy(rr(x-2.4, h-8, x+2.4, h-3.6, .5), -13.6, -12.2, 'steel', .15), Fy(rr(x-1.5, h-9.4, x+1.5, h-7, .5), -13.1, -11.4, 'rubber', .15))]+[bolt((69, -12.6, z), OUTY, .8, .5, 'steel', 'socket') for z in np.linspace(9, h-6, 3 if h < 80 else 5)]+[bolt((x, -12.6, 4.6), OUTY, .7, .45, 'steel', 'socket') for x in (6, 22, 38, 54)]
    P += [W(rr(-9, 14, -2, 26, 1), w-.4, w+.6, 'dark', .2), sweep(smooth([(w+.2, -5.4, 16), (w+1.2, -4, 10), (w-.6, -2, 4), (w-3, -2, -4)], 20), .7, 'rubber', n=12)]+[Fy([(4, 14), (62, 14), (62, h-14), (4, h-14)], .1, .3, 'dark', .1)]
    return halfx(join('xrayboard', flat(P)))
def xray_tall(): return xray(114.2)
def xray_low(): return xray(51.2)
XRAY = lambda h: [((-72.4, -12.6, 2), (72.4, .3, h)), ([(.3, -7.9), (-5, -7.9), (-16.9, -.7), (-16.9, .7), (-12.6, 3), (.3, 3)], -70, 70), ([(.3, h), (-12.6, h), (-17.4, h+3.3), (-17.4, h+9), (.3, h+14)], -72.4, 72.4)]
XTALL, XLOW = XRAY(114.2), XRAY(51.2)

# --- handheld data linker ---------------------------------------------------------------------------------------------------------------
def data_linker():
    """33 x 8 x 23: two battery grips under a head with a sunk display"""
    P = [Hz(rr(-16, -4.1, -3.4, 3.6, 1.5), .3, 12, 'frame', .35, 3), Hz(rr(3.4, -4.1, 16, 3.6, 1.5), .3, 12, 'frame', .35, 3), Hz(rr(-5, -3.1, 5, 2.6, .5), .2, 12, 'dark', .25)]
    P += [Hz(rr(x0-.15, -4.25, x1+.15, 3.75, 1.5), z, z+.7, 'dark', .15) for x0, x1 in ((-16, -3.4), (3.4, 16)) for z in (1.6, 10.2)]+[Fy(rr(x0+k*1.9, 3.4, x0+1+k*1.9, 9.2, .4), s*4.0-(.25 if s < 0 else .5), s*4.0+(.5 if s < 0 else .0), 'dark', .1) for x0 in (-14.4, 5) for k in range(6) for s in (-1,)]+[Fy(rr(x0+k*1.9, 3.4, x0+1+k*1.9, 9.2, .4), 3.2, 3.85, 'dark', .1) for x0 in (-14.4, 5) for k in range(6)]
    P += [Fy(rr(-3, 6, 3, 8, .3), -3.6, -2.6, 'accent', .15), Fy(rr(-3, 6, 3, 8, .3), 2.2, 3.1, 'accent', .15), Fy(rr(-2.4, 1.6, 2.4, 4.4, .3), -3.4, -2.8, 'steel', .12), Fy(rr(-2.4, 1.6, 2.4, 4.4, .3), 2.3, 2.9, 'steel', .12)]
    head = [(-16.4, 11.4), (16.2, 11.4), (16.2, 17.4), (13.4, 19.6), (7.4, 19.6), (3, 22.5), (-15, 22.5), (-16.4, 21)]; h = Fy(head, -4.2, 3.9, 'paint', 0); cut(h, Fy(rr(-13.5, 12.6, -2, 21.6, .5), -9, .1, 'dark', 0)); P += [bevel(h, .35, 3, 30), Fy(rr(-13.9, 12.3, -1.6, 21.9, .5), -.3, .4, 'dark', .05)]
    P += [Fy(rr(.4, 13, 14.6, 16.6, .6), -4.7, -3.9, 'frame', .2)]+[Fy(rr(1.2+k*2.2, 13.8, 2.8+k*2.2, 15.8, .3), -5, -4.5, 'dark' if k % 2 else 'steel', .1) for k in range(6)]+[Fy(rr(.6, 18, 5.4, 20.4, .4), -4.6, -4, 'dark', .1), disc((8.4, -4.2, 18), OUTY, .5, .4, 'lamp', .06, 12)]
    P += [Fy(rr(-13, 13.4, 4, 20.6, 1), 3.7, 4.3, 'frame', .2)]+[Fy(rr(-12+k*1.8, 14.6, -11+k*1.8, 19.4, .4), 4.1, 4.5, 'dark', .08) for k in range(8)]+[bolt((x, s*4.05, z), (0, s, 0), .35, .2, 'steel', 'socket') for s in (-1, 1) for x, z in ((-15.4, 12.4), (15.2, 12.4), (15.2, 17))]
    P += [Hz(rr(-13+k*3, -1.4, -11+k*3, 1.4, .4), 22.3, 22.9, 'dark', .1) for k in range(5)]+[lathe([(.01, 19), (.8, 19), (.8, 21.4), (.5, 21.8), (.5, 22.6), (.01, 22.6)], (11.6, 0, 0), Z, 'rubber', .08, 20)]
    return join('datalinker', flat(P))
def data_screen(): yield ('entitygui', (-12.6, -3.7, 16.6), (-2.4, -3.7, 16.6), (-2.4, -.7, 20.9), (-12.6, -.7, 20.9))
DLINK = [((-16, -4.2, 0), (16, 3.9, 11.4)), ([(-16.4, 11.4), (16.2, 11.4), (16.2, 17.4), (13, 19.6), (7, 19.6), (3, 22.5), (-16.4, 22.5)], -4.2, 3.9, 'y') if 0 else ((-16.4, -4.2, 11.4), (16.2, 3.9, 21))]

# --- curved cladding of the steel column ------------------------------------------------------------------------------------------------
OUTER = smooth([(-15.5, -32.1), (-1.5, -28.1), (8.5, -16.1), (14.5, 3.9), (16.5, 31.9)], 30)
def cladding(h):
    """a curved plate: battens over its edges, stamped grooves, slotted fixings"""
    def off(d): return [(x+n[0]*d, y+n[1]*d) for (x, y), n in zip(OUTER, normals2(OUTER))]
    def sheet(a, b, z0, z1, m, e, i=0, j=None): j = len(OUTER) if j is None else j; return Hz([*off(a)[i:j], *off(b)[i:j][::-1]], z0, z1, m, e)
    n = len(OUTER); P = [sheet(0, -3.6, -h+.4, h-.4, 'paint', .35)]+[sheet(.55, -.6, -h+1.4, h-1.4, 'frame', .25, *r) for r in ((1, 5), (n-5, n-1))]
    zs = np.linspace(-h+h*.22, h-h*.22, 4 if h > 40 else 2)
    def at_(k, z, d=.5): (x, y), q = OUTER[k], normals2(OUTER)[k]; return T(x+q[0]*d, y+q[1]*d, z) @ Matrix.Rotation(math.atan2(q[1], q[0])+math.pi/2, 4, 'Z')
    P += [o for k in (3, n-4) for z in zs for o in moved([Fy(rr(-2.6, -.6, 2.6, .6, .5), -.3, .3, 'dark', .1), bolt((-1.3, -.2, 0), OUTY, .5, .35, 'steel', 'hex'), bolt((1.3, -.2, 0), OUTY, .5, .35, 'steel', 'hex')], at_(k, z))]
    P += [sheet(.28, -.5, z-.5, z+.5, 'paint', .2, 6, n-6) for z in (np.linspace(-h+7, h-7, 9) if h > 40 else (-h+4, h-4))]+[sheet(.3, -4, z0, z1, 'frame', .25) for z0, z1 in ((-h-.0, -h+1.6), (h-1.6, h))]
    if h < 40: P += [o for k in (8, 11, n-12, n-9) for z in np.linspace(-9, 9, 5) for o in moved([bolt((0, 0, 0), OUTY, .9, .6, 'steel', 'hex')], at_(k, z, .1))]
    return join('stecolpanel', flat(P))
def normals2(p):
    r = []
    for i in range(len(p)): a, b = p[max(0, i-1)], p[min(len(p)-1, i+1)]; l = math.hypot(b[0]-a[0], b[1]-a[1]); r.append(((b[1]-a[1])/l, -(b[0]-a[0])/l))
    return r
def clad_tall(): return cladding(64)
def clad_low(): return cladding(16)
CLAD = lambda h: [('column', ccw(q), -h, h) for q in ([(-16.5, -28.3), (-15.5, -32.1), (-1.5, -28.1), (-3.6, -24.8)], [(-3.6, -24.8), (-1.5, -28.1), (8.5, -16.1), (5, -14.2)], [(5, -14.2), (8.5, -16.1), (14.5, 3.9), (10.6, 4.6)], [(10.6, 4.6), (14.5, 3.9), (16.5, 31.9), (12.6, 32.1)])]
CTALL, CLOW = CLAD(64), CLAD(16)

# --- door leaf of Mars City with two window openings ------------------------------------------------------------------------------------
def window_leaf():
    f = lambda q, d0, d1, m, e=.15, s=2: Fy(q, -d0, -d1, m, e, s); BIG = [(-26.5, 39.2), (-9.6, 39.2), (18, 66.8), (18, 102.2), (14, 108), (-25.7, 108), (-26.5, 107.2)]; TRI = [(-8, 8), (16.2, 8), (18, 9.8), (18, 35), (-8, 9.2)]
    b = f(rect(-32, 0, 32, 112), 0, 1.6, 'paint', 0); holes = [f(q, -1, 9, 'dark', 0) for q in (BIG, TRI)]; cut(b, *holes); P = [bevel(b, .25, 3, 30)]
    for q, a, c in ((BIG, 2.4, 0), (TRI, 1.8, 0)): o = f(inset(q, -a), .9, 1.9, 'frame', 0); cut(o, f(inset(q, .5), -1, 9, 'dark', 0)); P.append(bevel(o, .2, 2, 30)); o = f(inset(q, .1), .1, 1.2, 'rubber', 0); cut(o, f(inset(q, .9), -1, 9, 'dark', 0)); P.append(o)
    A = Vector((-12, 38)); d = Vector((1, 1)).normalized(); n = Vector((d.y, -d.x)); bar = lambda s0, s1, v0, v1: [tuple(A+d*s+n*v) for s, v in ((s0, v0), (s1, v0), (s1, v1), (s0, v1))]
    P += [f(bar(3, 36, 5.6, 7.4), 1.4, 1.98, 'steel', .15), f(bar(3, 36, 10, 11), 1.4, 1.9, 'dark', .1)]+[f(bar(6+k*4, 8+k*4, 13.6, 19), 1.4, 1.9, 'dark', .15) for k in range(6)]
    P += [f(rr(21, 40, 31, 58, 1), 1.3, 1.95, 'frame', .2), f(rr(23, 43, 26, 55, .8), 1.7, 2.0, 'dark', .1), f(rr(27.4, 47, 29.8, 52, .4), 1.8, 1.99, 'steel', .08), f(rr(-30, 22, -13, 26, .5), 1.4, 1.95, 'steel', .15), f(rr(-29, 4, -13, 12, 1), 1.3, 1.9, 'dark', .15)]+[f(rr(-27.6, 5+k*1.7, -14.4, 5.8+k*1.7, .3), 1.8, 1.99, 'frame', .08) for k in range(4)]
    P += [f(rr(-31, 14, -11, 20, .6), 1.4, 1.85, 'paint', .15), f(rr(21.6, 66, 30.6, 104, .8), 1.4, 1.85, 'paint', .15), f(rr(23.4, 70, 28.8, 74, .5), 1.7, 1.97, 'accent', .1), f(rr(21.6, 6, 30.6, 36, .8), 1.4, 1.85, 'paint', .15), f(rr(24, 78, 28, 100, .8), 1.7, 1.95, 'dark', .1)]+[bolt((x, -1.55, z), OUTY, .5, .3, 'steel', 'socket') for x, z in ((-29.6, 34), (-29.6, 60), (-29.6, 84), (-29.6, 108.4), (29.4, 2.4), (29.4, 38), (29.4, 62), (29.4, 108.6), (0, 2.6), (-20, 36), (-2, 110.2), (12, 42), (2, 32))]
    return join('mcitydoor_glass', both(P, 0))
GLEAF = [((-32, -2, 0), (32, 2, 8)), ((-32, -2, 0), (-26.5, 2, 112)), ((18, -2, 0), (32, 2, 112)), ((-32, -2, 107.5), (32, 2, 112)), ([(-32, 8), (-8, 8), (18, 34), (18, 67), (-9.6, 39.2), (-32, 39.2)], -2, 2, 'y') if 0 else ((-32, -2, 8), (-8, 2, 39))]

# --- HydroCon: tank, its ring and its plug -----------------------------------------------------------------------------------------------
def plug():
    l = lambda p, m, e=.4, n=48: lathe(p, (0, 0, 0), Z, m, e, n)
    P = [l([(.01, 0), (22, 0), (23.2, 1.4), (23.2, 26), (.01, 26)], 'frame'), l([(.01, 25), (22.4, 25), (22.4, 44), (.01, 44)], 'steel', .2), l([(.01, 43), (23.2, 43), (23.2, 60), (.01, 60)], 'paint'), l([(.01, 59.4), (22.6, 59.4), (22.6, 61.4), (.01, 61.4)], 'rubber', .1), l([(.01, 61), (23.2, 61), (23.2, 84.6), (16.7, 91.7), (9, 91.7), (.01, 92)], 'accent', .6), l([(.01, 91), (7.8, 91), (7.8, 109.8), (5, 113.3), (.01, 113.3)], 'steel', .5, 36), l([(7.6, 92), (10.6, 92), (10.6, 94.4), (7.6, 95.4)], 'dark', .3, 36), l([(7.4, 101), (8.3, 101.3), (8.3, 102.7), (7.4, 103)], 'rubber', .1, 36)]
    P += [l([(22, z), (23.7, z+.2), (23.7, z+1.8), (22, z+2)], 'dark', .2) for z in (24.4, 42.4)]+[bolt((22.9*math.cos(a), 22.9*math.sin(a), z), (math.cos(a), math.sin(a), 0), 1, .7, 'steel', 'hex') for a in round_(8, math.pi/8) for z in (69, 80)]+[bolt((13.4*math.cos(a), 13.4*math.sin(a), 91.6), Z, 1, .7, 'steel', 'hex') for a in round_(6)]
    P += [o for a in range(0, 360, 60) for o in turned([Wx(rr(-3.6, 5, 3.6, 20, 1), 22.6, 23.7, 'dark', .25), Wx(rr(-2.4, 7, 2.4, 9, .5), 23.4, 24.1, 'steel', .15)]+[Wx(rr(-2.4, 11+k*2.6, 2.4, 12.4+k*2.6, .5), 23.4, 24, 'frame', .12) for k in range(3)], a+30)]+[o for a in (0, 180) for o in turned([Wx(rr(-3, 27.6, 3, 41, .6), 22, 23.5, 'dark', .2)], a)]+[o for a in range(0, 360, 90) for o in turned([Wx(rr(-1.2, 46, 1.2, 57, .8), 22.8, 23.9, 'frame', .2)], a+45)]
    return join('hydroconplug', flat(P))
def plug_stripes(v, P, pc):
    x, y, z = P.T; on = np.modf((np.arctan2(y, x)*23.2+z)/9.11+20)[0] < .5; pc = pc.copy(); pc[on] = (.018, .017, .014); return pc
PLUG = [('column', [(23.2*math.cos(a), 23.2*math.sin(a)) for a in round_(12)], 0, 88), ('column', [(7.8*math.cos(a), 7.8*math.sin(a)) for a in round_(8)], 88, 113)]
def plug_ring():
    P = [ring(23.8, 27.6, 0, 11.6, 'paint', .6, 72), ring(24.4, 28, 2, 3.2, 'frame', .2, 72), ring(24.4, 28, 8.6, 9.8, 'frame', .2, 72), ring(23.4, 25, 4.6, 7, 'rubber', .2, 72)]+[bolt((27.7*math.cos(a), 27.7*math.sin(a), 5.9), (math.cos(a), math.sin(a), 0), 1, .6, 'steel', 'hex') for a in round_(12, math.pi/12)]
    for s in (0, 180):
        Q = [arc([(23.8, 11), (27.6, 11), (27.6, 74.4), (26, 76.6), (23.8, 76.6)], -22, 22, 'dark', .5, 3, 10), arc([(27, 14), (28.2, 14), (28.2, 72), (27, 72)], -17, -7, 'frame', .25, 2, 4), arc([(27, 14), (28.2, 14), (28.2, 72), (27, 72)], 7, 17, 'frame', .25, 2, 4), arc([(26.6, 1), (28.6, 1), (28.6, 16), (26.6, 16)], -25, 25, 'accent', .4, 3, 12)]+[Wx(rr(-2, 18+k*6, 2, 21+k*6, .6), 26.6, 28, 'steel', .2) for k in range(9)]+[o for a in (-20, 20) for o in turned([bolt((28.6, 0, 6), OX, .9, .6, 'steel', 'hex'), bolt((28.6, 0, 12.4), OX, .9, .6, 'steel', 'hex')], a)]
        P += turned(Q, s)
    return join('hydroconring', flat(P))
RINGS = [('column', [(27.6*math.cos(a), 27.6*math.sin(a)), (27.6*math.cos(b), 27.6*math.sin(b)), (23.8*math.cos(b), 23.8*math.sin(b)), (23.8*math.cos(a), 23.8*math.sin(a))], 0, 11.6) for k in range(12) for a, b in [(k*math.pi/6, (k+1)*math.pi/6)]]+[((min(s*23.8, s*27.6), -10.6, 11), (max(s*23.8, s*27.6), 10.6, 76.6)) for s in (1, -1)]
def tank():
    """72 wide, 150 deep, 203 high: machine block with a green glass cylinder in front; half, x > 0"""
    P = []; C = (0, -37); half_round = lambda r, y1, n=20: [(r*math.cos(a), C[1]+r*math.sin(a)) for a in np.linspace(-math.pi/2, 0, n)]+[(r, y1), (0, y1)]
    # block: white shell with a dark back
    P += [Hz([(0, -10.4), (31.7, -10.4), (35.2, 7.6), (35.2, 80), (0, 80)], 58, 202.8, 'paint', .7, 3), Hz([(0, 78), (34, 78), (34, 83.3), (0, 83.3)], 22.6, 202, 'frame', .5), Hz([(0, -8), (35.4, -8), (35.4, 80), (0, 80)], 22.4, 57.4, 'frame', .7, 3), Hz([(0, -2), (30, -2), (31, 6), (31, 76), (0, 76)], 13.8, 23, 'dark', .5)]
    # cap over the tank, collars at both ends, sump
    P += [Hz(half_round(32.6, -8), 162.6, 203, 'frame', .8, 3), Hz(half_round(33.1, -9), 169, 171.4, 'dark', .3), Hz(half_round(33.1, -9), 192, 195, 'paint', .4), Hz(half_round(28.6, -9), 158.6, 163, 'dark', .5)]
    low = lambda r, z: [(x, y, z) for x, y in half_round(r, -4)]; P += [bevel(loft('sump', [low(r, z) for r, z in ((20, 13), (26.4, 17), (30, 23), (31.6, 31), (31.6, 46), (31, 55.6), (28.6, 60.8), (10, 61))], 'frame'), .4, 2, 25), Hz(half_round(32.4, -9), 34, 39, 'paint', .4), bevel(loft('bowl', [low(r, z) for r, z in ((24, 15.4), (28.4, 19.6), (31.9, 26.6), (32.1, 31.6), (30, 31.8))], 'paint'), .3, 2, 25), Hz(half_round(29.2, -9), 60, 63.4, 'dark', .4)]
    P += [lathe([(.01, 0), (20.8, 0), (31, 0), (33, 2.4), (33, 6), (30.8, 9), (24, 12.4), (.01, 12.4)], (0, 0, 0), Z, 'accent', .5, 64), lathe([(.01, 11), (29, 11), (29, 14.4), (.01, 14.4)], (0, 0, 0), Z, 'dark', .4, 64)]
    # things inside the glass: stem with discs and a feed pipe
    P += [lathe([(.01, 60), (6, 60), (6, 66), (3, 70), (3, 150), (6, 154), (6, 164), (.01, 164)], (0, -37, 0), Z, 'steel', .4, 28)]+[lathe([(2.6, z), (11.6, z), (11.6, z+1.6), (2.6, z+2.4)], (0, -37, 0), Z, 'dark', .3, 36) for z in range(78, 146, 14)]+[sweep([(15, -28, 60), (15, -28, 162)], 1.5, 'steel', n=14)]
    # inner wall behind the glass: manifold
    P += [Fy(rr(-4, 70, 22, 152, 2), -13, -10, 'dark', .5)]+[Fy(rr(-4, 74+k*16, 18, 85+k*16, 1.6), -14.4, -12, 'frame', .4) for k in range(5)]+[Hz([(26, -18), (31.4, -18), (33, -8), (26, -8)], 62, 162, 'frame', .5)]+[Hz([(25.4, -19), (32.2, -19), (33.6, -8), (25.4, -8)], z, z+5, 'steel', .4) for z in (66, 90, 114, 138, 156)]
    # side: dial, scale, handle bay, vents
    w = lambda q, d0, d1, m, e=.3: Wx(q, d0, d1, m, e)
    P += [w([(6, 62), (18, 62), (18, 72), (9.4, 72), (9.4, 86), (4, 92), (-2, 90), (-6, 86), (-6, 62)], 33.6, 36, 'frame', .5), disc((35.8, 2, 80), OX, 4, 1, 'dark', .3, 32)]
    P += [w([(38, 92), (79, 92), (79, 163), (56, 163), (56, 150), (38, 140)], 34.6, 35.9, 'dark', .4), disc((35.4, 58, 118), OX, 20.4, 1.6, 'frame', .5, 64), disc((36.8, 58, 118), OX, 17, .8, 'dark', .3, 64), disc((37.3, 58, 118), OX, 12, .9, 'paint', .3, 48)]+turned([Wx(rr(-3.4, -14.6, 3.4, 14.6, 1.6), 37.8, 40.2, 'frame', .6)], -38, 'X', (0, 58, 118))+[disc((40, 58, 118), OX, 3, .9, 'steel', .3, 6)]+[bolt((36.9, 58+18.8*math.cos(a), 118+18.8*math.sin(a)), OX, .8, .6, 'steel', 'hex') for a in round_(8, .4)]
    P += [w([(40, 142), (47, 142), (50, 146), (76, 146), (78, 148), (78, 160), (40, 160), (37, 157), (37, 145)], 35, 36.8, 'accent', .5), disc((36.6, 45, 151), OX, 6.4, .9, 'dark', .3, 40), disc((37.4, 45, 151), OX, 4, .5, 'steel', .2, 32)]+[w(rr(56+k*4.4, 149.4, 58.6+k*4.4, 156.6, .8), 36.4, 37.2, 'dark', .15) for k in range(4)]
    P += [w(rr(23, 125, 26, 191, .8), 34.8, 35.8, 'dark', .2), w(rr(27.4, 125, 33, 191, .6), 34.8, 35.7, 'paint', .2)]+[w([(27.8, 128+k*7.8), (32.6, 131.4+k*7.8), (32.6, 135+k*7.8), (27.8, 131.6+k*7.8)], 35.4, 36, 'accent', .1) for k in range(8)]
    P += [w(rr(52, 172, 55, 188, 1), 34.8, 35.7, 'dark', .2), w(rr(60, 166, 79, 200, 1.6), 34.6, 35.9, 'paint', .4), w(rr(8, 166, 20, 200, 1.6), 33.6, 35.6, 'paint', .4)]+turned([Wx(rr(-1.4, -4, 1.4, 4, .6), 34.6, 35.8, 'dark', .15)], 30, 'X', (0, 28, 84))+turned([Wx(rr(-1.4, -4, 1.4, 4, .6), 34.6, 35.8, 'dark', .15)], 90, 'X', (0, 52, 72))
    P += [w(rr(48, 29, 72, 53, 2), 34.8, 36.6, 'dark', .4), w(rr(51, 32, 69, 50, 1.4), 36, 37, 'paint', .4), w(rr(0, 26, 40, 44, 2), 34.8, 36.2, 'dark', .4)]+[w([(8+k*8, 30), (11.4+k*8, 30), (15.4+k*8, 40), (12+k*8, 40)], 35.8, 36.8, 'frame', .25) for k in range(3)]+[disc((35.2, 36, 50.6), OX, 3.6, 1, 'steel', .3, 32)]+[bolt((35.6, y, z), OX, .9, .6, 'steel', 'hex') for y, z in ((44, 25.6), (76, 25.6), (76, 55), (44, 55), (-4, 26), (-4, 54), (12, 62.6), (74, 86), (74, 64), (36, 196), (12, 120))]
    P += [bolt((32.6*math.cos(a), -37+32.6*math.sin(a), 182), (math.cos(a), math.sin(a), 0), 1, .7, 'steel', 'hex') for a in np.linspace(-math.pi/2+.2, -.05, 4)]+[Fy(rr(-2, 172, 13, 188, 2), -70.6, -66, 'dark', .5), Fy(rr(-2, 175, 10, 185, 1.4), -71.2, -69, 'steel', .3)]+[Fy(rr(3+k*8, 30, 8.4+k*8, 190, 1.4), 82.6, 84, 'dark', .3) for k in range(4)]
    P += [Hz(rr(4+k*8, 6, 9+k*8, 70, 1.6), 202.4, 203.6, 'dark', .3) for k in range(4)]+[sweep(smooth([(30, -20, 196), (34.4, -6, 190), (36, 4, 160), (36.2, 6, 110), (35, 8, 92)], 30), 1.5, 'rubber', n=14)]
    return halfx(join('hydrocon', flat(P)))
def tank_glass(): yield from glass_tube('textures/sfx/chiglass1blue', (0, -37), 2, 26.2, 58, 164, 32)
TANK = [('column', ccw([(-35.4, -10.6), (35.4, -10.6), (35.4, 83.4), (-35.4, 83.4)]), 13.8, 203), *[('column', ccw([(32.4*math.cos(a), -37+32.4*math.sin(a)) for a in np.linspace(-math.pi, 0, 9)]+[(33, -9), (-33, -9)]), z0, z1) for z0, z1 in ((14, 203),)], ('column', [(33*math.cos(a), 33*math.sin(a)) for a in round_(12)], 0, 14)]

# --- ring clamp arm: half of it, x > 0 --------------------------------------------------------------------------------------------------
def ring_arm():
    P = [arc([(33.3, -8), (34.8, -8), (40, -3.6), (40, 3.6), (34.8, 8), (33.3, 8)], -90, 90, 'paint', .5, 3, 48), arc([(32.7, -5), (34, -5), (34, 5), (32.7, 5)], -90, 90, 'rubber', .3, 2, 48), arc([(39.4, -2.6), (40.5, -2.6), (40.5, 2.6), (39.4, 2.6)], -84, -50, 'dark', .2, 2, 14)]
    P += polar([Wx([(-1.6, -2), (.2, -2), (1.6, 2), (-.2, 2)], 40.1, 40.8, 'steel', .1)], -80)+polar([Wx([(-1.6, -2), (.2, -2), (1.6, 2), (-.2, 2)], 40.1, 40.8, 'steel', .1)], -72)+polar([Wx([(-1.6, -2), (.2, -2), (1.6, 2), (-.2, 2)], 40.1, 40.8, 'steel', .1)], -64)
    P += [o for a in (-36, -8, 20) for o in polar([Hz(rr(34.6, -4.6, 38, 4.6, 1), 5.4, 8.4, 'frame', .35), bolt((36.2, -2.6, 8.3), Z, .8, .5, 'steel', 'hex'), bolt((36.2, 2.6, 8.3), Z, .8, .5, 'steel', 'hex'), Wx(rr(-3, -3, 3, 3, .8), 31.8, 33.6, 'dark', .3)], a)]
    # arm from the ring up to the head
    s = [((24.5, 22, -7.4), (36, 22, -7.4), (36, 22, 7.4), (24.5, 22, 7.4)), ((16.6, 34, -7.6), (29.4, 34, -7.6), (29.4, 34, 7.8), (16.6, 34, 7.8)), ((13.4, 46, -4), (25, 46, -4), (25, 46, 12.4), (13.4, 46, 12.4)), ((12.9, 56, 1.4), (22.6, 56, 1.4), (22.6, 56, 18), (12.9, 56, 18)), ((13, 65, 8), (22.1, 65, 8), (22.1, 65, 24), (13, 65, 24)), ((10.6, 74, 8), (22.1, 74, 8), (22.1, 74, 24), (10.6, 74, 24)), ((14, 84, 11), (20.4, 84, 11), (20.4, 84, 20.6), (14, 84, 20.6))]
    P += [bevel(loft('arm', [q[::-1] for q in s], 'paint'), .9, 3, 25), Wx([(62.8, 12), (64.9, 8), (71.5, 8), (74, 11.5), (74, 20), (71.5, 24), (64.9, 24), (62.8, 20)], -2, 15, 'frame', .5, 3), Wx([(61.8, 13.6), (62.6, 13.6), (62.6, 18.4), (61.8, 18.4)], -2, 9, 'steel', .15)]+[Hz(rr(2+k*3.4, 65.6, 4+k*3.4, 72.4, .7), 23.8, 24.5, 'dark', .15) for k in range(3)]
    P += [Wx([(64, 12.4), (76, 12.4), (76, 19.6), (64, 19.6)], 21.6, 22.8, 'dark', .3), disc((22.6, 67.6, 16), OX, 2.2, .7, 'steel', .2, 24), disc((22.6, 73, 16), OX, 1.2, .6, 'accent', .15, 20), sweep(smooth([(30, 30, 8.6), (26.4, 40, 13), (23.8, 50, 18.6), (21, 60, 24.6)], 24), 1.1, 'rubber', n=12)]+[Hz(rr(16, y, 21, y+2, .5), 0, .1, 'dark', 0) for y in ()]
    # fork: slide rails with orange end plates
    P += [Hz(rr(16, 80, 20, 120, .8), 11.5, 20, 'steel', .5, 3), Wx(rr(84.6, 11.2, 92, 20.3, .6), 15.8, 20.5, 'accent', .3), Wx(rr(95, 14.4, 116, 17, 1), 19.6, 20.6, 'dark', .2), Wx(rr(95, 14.4, 116, 17, 1), 15.4, 16.4, 'dark', .2), Hz(rr(16.8, 96, 19.2, 117, .6), 19.8, 20.5, 'rubber', .15)]+[bolt((20.5, y, z), OX, .55, .4, 'steel', 'hex') for y in (86.4, 90.2) for z in (13.4, 18)]
    return halfx(join('alphaarm', flat(P)))
RARM = [('column', [(40*math.cos(a), 40*math.sin(a)), (40*math.cos(b), 40*math.sin(b)), (33.3*math.cos(b), 33.3*math.sin(b)), (33.3*math.cos(a), 33.3*math.sin(a))], -8, 8) for k in range(12) for a, b in [(k*math.pi/6, (k+1)*math.pi/6)]]+[c for s in (1, -1) for c in (('column', ccw([(s*13, 47), (s*17, 30), (s*31, 28), (s*22, 60), (s*13, 60)]), -6, 16), ((min(s*13, s*22), 56, 8), (max(s*13, s*22), 84, 24)), ((min(s*16, s*20), 84, 11.5), (max(s*16, s*20), 120, 20)))]+[((-13, 62, 8), (13, 74, 24))]

# --- server rack with an open hood ------------------------------------------------------------------------------------------------------
def server_rack():
    """38 x 49 x 90: pale green case, a bay of drives behind a half-height hood, dark plinth"""
    P = [Hz(rr(-18.9, -17.7, 18.9, 24.3, 1.2), .2, 14, 'frame', .4, 3), Hz(rr(-18.4, -17.2, 18.4, 23.8, 1.2), 13.6, 15, 'dark', .1), Hz(rr(-18.9, -17.7, 18.9, 24.2, 1.2), 14.8, 36.6, 'paint', .5, 3)]
    side = [(-22.4, 90), (24.2, 90), (24.2, 36), (-17.7, 36), (-22.4, 45.6)]; P += [Wx(side, *x, 'paint', .4, 3) for x in ((-18.9, -15), (14.9, 18.9))]+[Wx([(-22.4, 90), (24.2, 90), (24.2, 84.6), (-18.6, 84.6), (-22.4, 86)], -16, 16, 'paint', .4), Hz(rr(-16, -14, 16, 24.2, .5), 36, 85.4, 'dark', .1), Wx([(-19.8, 36.2), (-14, 36.2), (-14, 38.6), (-19.4, 38.6)], -15.4, 15.4, 'frame', .25)]
    # drive bays
    for k in range(9): z = 40+k*4.9; P += [Fy(rr(-14.4, z, 3.6, z+4.1, .4), -15.2, -13, 'frame', .2), Fy(rr(-13.6, z+.8, -4, z+3.2, .4), -15.6, -14.6, 'dark', .1), Fy(rr(-3, z+.7, 1, z+1.7, .2), -15.5, -14.6, 'steel', .08), disc((2.4, -15.2, z+2.8), OUTY, .35, .25, 'lamp', .04, 10), disc((1.2, -15.2, z+2.8), OUTY, .35, .25, 'accent', .04, 10)]+[Fy(rr(-13+m*1.5, z+1.2, -12.2+m*1.5, z+2.8, .2), -15.8, -15.2, 'frame', .06) for m in range(6)]
    # hood: folded cover that stands open on the right
    P += [Hz([(3.8, -14), (3.8, -22.4), (6.9, -22.8), (8.4, -25), (14, -25), (15.2, -23), (15.2, -14)], 44, 85.6, 'frame', .4, 3), Fy(rr(8.8, 50, 13.6, 82, 1), -25.7, -24.4, 'dark', .25), Wx(rr(-21, 48, -16, 82, 1), 3.2, 4.2, 'dark', .2)]+[Wx(rr(-20, 50+k*4.6, -17, 53+k*4.6, .5), 2.8, 3.7, 'steel', .15) for k in range(7)]+[Fy(rr(9.6, 52+k*5, 12.8, 54.4+k*5, .5), -26, -25.3, 'frame', .12) for k in range(6)]
    # front door under the bay
    P += [Fy(rr(-17, 16.4, 17, 35, .8), -18.3, -17, 'paint', .3), Fy(rr(-4.4, 24, -3, 29, .4), -18.8, -18, 'dark', .12), Fy(rr(-.4, 24, 1, 29, .4), -18.8, -18, 'dark', .12), Fy(rr(10.6, 26.6, 15.4, 31.4, .4), -18.7, -18, 'steel', .1)]+[bolt((x, -18.3, z), OUTY, .5, .3, 'steel', 'socket') for x in (-15.6, 15.6) for z in (17.8, 33.6)]+[Fy(rr(-16, 3+k*2.4, -3, 4.4+k*2.4, .5), -18.2, -17.2, 'dark', .12) for k in range(4)]
    # sides: label strip, handle, louvres; back: door with vents
    for s in (1, -1):
        o = lambda q, d0, d1, m, e=.2: Wx(q, s*(18.9+d0), s*(18.9+d1), m, e); P += [o(rr(-15.8, 50, 14, 60, .8), -.4, .35, 'frame'), o(rr(-14, 52, 12, 54.6, .4), .2, .55, 'steel', .1), o(rr(-3, 68, -1.6, 82, .4), -.3, .5, 'dark', .12), o(rr(5, 70, 8, 76, .5), -.3, .5, 'dark', .12), o(rr(-15, 17, 21.6, 34, .8), -.4, .35, 'paint'), o(rr(-15, 62.6, 21.6, 86, .8), -.5, .2, 'paint')]+[o(rr(-12+k*3, 20, -10.4+k*3, 31, .6), .1, .6, 'dark', .12) for k in range(11)]+[bolt((s*19.2, y, z), (s, 0, 0), .5, .3, 'steel', 'socket') for y in (-13.6, 20.2) for z in (18.4, 32.6, 64, 84.6)]
    P += [Fy(rr(-15.6, 17, 15.6, 86, 1), 23.8, 25, 'frame', .3)]+[Fy(rr(-13, 20+k*3.2, 13, 21.8+k*3.2, .7), 24.7, 25.3, 'dark', .15) for k in range(20)]+[Fy(rr(-14, 3, -2, 11, .8), 23.8, 24.9, 'dark', .2), Fy(rr(2, 3, 14, 11, .8), 23.8, 24.9, 'dark', .2)]
    return join('serverrack', flat(P))
SRACK = [((-18.9, -17.7, 0), (18.9, 24.3, 36)), ((-18.9, -14.7, 36), (18.9, 24.3, 85)), ((-18.9, -22.4, 85), (18.9, 24.3, 90)), ((3.8, -24.8, 40), (18.9, -14, 85)), ((-18.9, -22.4, 42), (-14.9, -14, 85))]

# --- parts of the machine room's robots -------------------------------------------------------------------------------------------------
def pivot_plate():
    """flat arm with a bearing at its round end; stripes and bearing look along +y"""
    c, zc = [], 38; out = [(-15.4, -53.8), (15.4, -53.8), (15.4, zc)]+[(15.4*math.cos(a), zc+15.2*math.sin(a)) for a in np.linspace(.12, math.pi-.12, 22)]+[(-15.4, zc)]
    P = [bevel(loft('body', [[(x*k, y, -53.8+(z+53.8)*k2) for x, z in out] for y, k, k2 in ((-2.9, 1, 1), (-1.6, 1, 1), (1.4, .8, .97), (1.7, .74, .955))][::1], 'paint'), .25, 2, 30)]
    P += [disc((0, 1.2, zc), UPY, 9.6, 1.5, 'frame', .35, 56), disc((0, 2.5, zc), UPY, 7.6, .5, 'dark', .2, 48), disc((0, 2.7, zc), UPY, 5, .8, 'steel', .2, 40), disc((0, 3.3, zc), UPY, 2, .5, 'dark', .1, 6)]+[bolt((8.6*math.cos(a), 2.6, zc+8.6*math.sin(a)), UPY, .6, .4) for a in round_(8, .3)]
    P += [Fy(rr(-6.4, -50, 6.4, 22, 1.6), 1.4, 2.0, 'dark', .2), Fy(rr(-3.6, -46, 3.6, 18, 1.4), 1.8, 2.7, 'steel', .3)]+[Fy(rr(s*9-1.7, 12+k*6, s*9+1.7, 14.6+k*6, .6), .9, 2.2, 'accent', .15) for s in (-1, 1) for k in range(3)]+[bolt((s*8.9, 1.5, z), UPY, .7, .5, 'steel', 'hex') for s in (-1, 1) for z in (-48, -30, -12, 4)]
    P += [Fy(rr(-11, -49, 11, 20, 1.6), -3.5, -2.5, 'frame', .3)]+[Fy(rr(-8, -45+k*8, 8, -41+k*8, 1.2), -3.9, -3.2, 'dark', .2) for k in range(8)]+[disc((0, -2.6, zc), OUTY, 8.6, .9, 'dark', .3, 48), Hz(rr(-12.6, -2.4, 12.6, 1, .6), -54.2, -52, 'frame', .3)]
    return join('mac_britapivot', flat(P))
PIVOT = [([(-2.9, -53.8), (1.9, -53.8), (1.9, 38), (-2.9, 38)], -15.4, 15.4), ([(-2.9, 38), (1.9, 38), (1.9, 53), (-2.9, 53)], -10, 10)]
def claw_leg():
    """hanging arm of the big claw: shoulder block, slim beam with a cable loop, foot"""
    q = lambda p, y, m, e=.4, s=2, y0=None: Fy(p, -y if y0 is None else y0, y, m, e, s); P = []
    P += [q([(17.6, 17.6), (17.6, 22.6), (20, 24.6), (34.6, 24.6), (37, 22.4), (37, 16), (40.4, 15), (40.4, -12.8), (37, -13.6), (33.8, -15.6), (22, -15.6), (16, -8), (15.4, 8)], 5.8, 'paint', .8, 3), q([(22.4, -13), (37.6, -13), (37.6, 14.8), (35.6, 17), (22.4, 17)], 6.9, 'frame', .6, 3), q(rr(24.6, -10, 35, 13.6, 1.4), 7.5, 'paint', .4), q([(6.6, 9), (11, 3.4), (11, -3), (6.6, -8), (16, -13), (18, 14)], 3.6, 'frame', .5)]
    P += [q(rr(25.6+k*2.9, -7.4, 27.4+k*2.9, 10.6, .7), 7.9, 'dark', .2) for k in range(3)]+[q([(8, 7.4), (15.4, 13.4), (15, 16), (8.6, 11)], 4.4, 'steel', .4), q([(8, -7), (15.4, -13), (15, -15.6), (8.6, -10.4)], 4.4, 'steel', .4)]+[Hz(rr(20.6, -4, 33.6, 4, 1), 24, 25.2, 'dark', .3)]
    P += [q([(14.6, -14), (33.8, -14), (36.4, -42), (33.1, -49), (33.1, -98), (34.6, -101), (34.6, -108), (16, -108), (11.6, -112), (11.6, -44), (17, -38), (17, -24)], 4.4, 'paint', .8, 3), q([(20, -18), (31.4, -18), (33.6, -42), (30.6, -50), (30.6, -102), (18, -102), (18, -50), (21.4, -38)], 5.2, 'frame', .4), q(rr(21.6, -98, 27.4, -54, 1.4), 5.8, 'dark', .3), bevel(cyl('ram', (24.5, 0, -96), Z, 6.4, 38, 28, 'steel'), .4, 2), bevel(cyl('ram', (24.5, 0, -100), Z, 7.0, 6, 28, 'dark'), .4, 2), bevel(cyl('ram', (24.5, 0, -62), Z, 7.0, 6, 28, 'dark'), .4, 2)]
    P += [sweep(smooth([(18, 0, -16), (10.6, 0, -19), (6.4, 0, -27), (7.4, 0, -35), (13.4, 0, -44)], 30), 1.7, 'rubber', n=18), q(rr(13, -47, 18, -41.4, 1), 2.8, 'steel', .4), q(rr(14.6, -20, 19.6, -14.4, 1), 2.8, 'steel', .4)]+[q(rr(29, z, 32.6, z+4, .7), 5.7, 'accent', .2) for z in (-30, -38)]
    P += [q([(16.6, -107), (30, -107), (38, -114), (38, -124), (41.8, -124), (41.8, -127.4), (37, -127.4), (36.8, -130), (17, -130), (16, -123.6), (16, -112)], 6.6, 'paint', .8, 3), q([(20, -110.6), (29, -110.6), (34.4, -115), (34.4, -126), (20, -126)], 7.5, 'frame', .5), q([(38, -112), (42, -114), (42, -127), (38, -127)], 2.4, 'steel', .4)]+[o for s in (-1, 1) for o in (disc((26.4, s*7.2-(0 if s > 0 else .9), -118.6), UPY, 4.4, .9, 'steel', .25, 32), disc((26.4, s*8-(0 if s > 0 else .6), -118.6), UPY, 2, .6, 'dark', .12, 6), disc((30, s*7.3-(0 if s > 0 else .8), 1.6), UPY, .1, .1, 'dark', 0, 6))]
    P += [bolt((x, s*y, z), (0, s, 0), .8, .6, 'steel', 'hex') for s in (-1, 1) for x, y, z in ((24, 6.8, 15.4), (36, 6.8, 13.6), (36, 6.8, -11.4), (24, 6.8, -11.4), (20.4, 5.1, -52), (28.8, 5.1, -52), (20.4, 5.1, -100), (28.8, 5.1, -100))]
    return join('machineclaw2', flat(P))
CLAWL = [((7.6, -5, -14), (40.5, 5, 24)), ((11.4, -5, -112), (34.8, 5, -14)), ((16, -7.4, -130), (42, 7.4, -107))]
def claw_finger():
    q = lambda p, y, m, e=.3, s=2: Fy(p, -y, y, m, e, s)
    P = [q([(0, -44), (0, -31.8), (27.2, -31.8), (27.2, -40), (23, -44)], 4, 'paint', .7, 3), q([(.4, -42.6), (.4, -33.2), (11.4, -33.2), (14, -36), (14, -39), (11.4, -42.6)], 6.3, 'frame', .6, 3), q(rr(16, -41.4, 24.6, -34, 1), 4.7, 'frame', .3), q([(.2, -46), (.4, -73.4), (7.2, -73.4), (9.8, -44), (.2, -43)], 2.3, 'paint', .5, 3), q([(1.6, -50), (1.8, -70), (5.6, -70), (7.6, -50)], 2.8, 'dark', .25), q([(2.8, -52), (3, -66), (4.8, -66), (6, -52)], 3.1, 'steel', .15)]
    P += [W(rr(-2.8, -40.4, 2.8, -34.4, .8), 26.6, 27.8, 'steel', .3), q([(6.8, -73.2), (7.6, -73.2), (9.6, -54), (8.8, -54)], 1.9, 'rubber', .15), q(rr(17.2, -36.6, 23.4, -35, .4), 5, 'dark', .12), q(rr(17.2, -39.6, 23.4, -38, .4), 5, 'dark', .12)]+[o for s in (-1, 1) for o in (disc((5.4, s*6-(0 if s > 0 else .9), -46), UPY, .1, .1, 'dark', 0, 6), disc((5.8, s*6.1-(0 if s > 0 else .9), -38), UPY, 3, .9, 'steel', .2, 28), disc((5.8, s*6.9-(0 if s > 0 else .5), -38), UPY, 1.3, .5, 'dark', .1, 6))]+[bolt((x, s*4, z), (0, s, 0), .45, .3, 'steel', 'socket') for s in (-1, 1) for x, z in ((25.8, -33.2), (25.8, -39.4))]+[Hz(rr(3, -2, 24, 2, .8), -32.2, -31.4, 'dark', .15)]
    return join('machineclaw5b', flat(P))
CLAWF = [((0, -4.2, -44.2), (27.5, 4.2, -31.6)), ((0, -2.4, -73.5), (8.6, 2.4, -44.2))]

# --- air scrubber: slanted duct with a hood full of hooks --------------------------------------------------------------------------------
def scrubber():
    """678 long, 156 wide: ribbed octagon duct that climbs along x, hood that opens forward and down"""
    prof = [(math.sin(a), -math.cos(a)) for a in np.linspace(0, 2*math.pi, 32, endpoint=False)]; sq = lambda v, p: math.copysign(abs(v)**p, v)
    def ring_at(b, t, w, k=1, p=.72): c, h = [(b[i]+t[i])/2 for i in (0, 1)], [(t[i]-b[i])/2 for i in (0, 1)]; return [(c[0]+h[0]*sq(z, p)*k, w*k*sq(y, p), c[1]+h[1]*sq(z, p)*k) for y, z in prof]
    duct = lambda x, k=1: ring_at((x+38, -128+.5*x+19), (x-38, 64+.5*x-19), 61, k); P = [loft('duct', [duct(x) for x in (-300, 160)], 'accent')]
    def hoop(x0, x1, k, m, e=1): return bevel(loft('hoop', [duct(x0), duct(x0, k), duct(x1, k), duct(x1)], m, cap=False), e, 2, 30)
    H_ = [((198, -48), (122, 125), 61), ((226, -52), (232, 158), 64), ((252, -63), (330, 163), 70), ((272, -76), (398, 160), 75), ((292, -82), (448, 142), 76), ((306, -84), (468, 104), 74), ((312, -80), (462, 58), 70)]
    P += [bevel(loft('hood', [ring_at(*r) for r in H_], 'frame'), .8, 2, 50)]
    P += [bar_ring([ring_at(*H_[i], k) for k in (1, 1.05)], 5 if i < 5 else 7, m) for i, m in ((1, 'steel'), (3, 'steel'), (5, 'dark'))]
    P += [bar_ring([duct(x), duct(x, 1.07)], 7, 'frame') for x in (-150, -80, -10, 60, 130)]+[bar_ring([duct(x), duct(x, 1.03)], 1.6, 'accent') for x in np.arange(-185, 150, 11.67) if min(abs(x-c) for c in (-150, -80, -10, 60, 130)) > 5]
    P += [bolt(tuple(duct(x, 1.07)[k]), tuple(Vector(duct(x, 1.08)[k])-Vector(duct(x)[k])), 2.6, 2, 'steel', 'hex') for x in (-150, -80, -10, 60, 130) for k in range(2, 32, 4)]
    # mouth: rim, louvres and four rows of hooks. u runs up along the opening, o leads out of it
    A, B_ = Vector((312, 0, -80)), Vector((462, 0, 58)); u = (B_-A).normalized(); o = Vector((-u.z, 0, u.x))*-1; o = o if o.z < 0 else -o; L = (B_-A).length; M4 = Matrix(((u.x, 0, o.x, A.x), (0, 1, 0, 0), (u.z, 0, o.z, A.z), (0, 0, 0, 1)))
    if M4.determinant() < 0: M4 = M4 @ Matrix.Diagonal((1, -1, 1, 1))
    Q = [Hz(rr(4, -66, L-4, 66, 26, 8), -4, 5, 'dark', 1, 2)]; f = Hz(rr(-3, -73, L+3, 73, 30, 8), -6, 12, 'frame', 0); cut(f, Hz(rr(7, -62, L-7, 62, 24, 8), -30, 60, 'dark', 0)); Q.append(bevel(f, 1.6, 3, 30))
    Q += [Hz(rr(L*(.14+.24*k)-2.6, -60, L*(.14+.24*k)+2.6, 60, 1), 4, 13, 'steel', .8) for k in range(4)]+[bolt((L*t, s*67.4, 12), Z, 2.6, 2, 'steel', 'hex') for t in (.2, .4, .6, .8) for s in (-1, 1)]+[Hz(rr(8, -58+k*14.5, L-8, -55+k*14.5, 1), 3, 9, 'frame', .6) for k in range(9)]
    hook = [(-6, 0), (6, 0), (6.4, 20), (10, 40), (16, 56), (14.6, 58), (7, 50), (0, 38), (-4.6, 22)]
    for k in range(4):
        for y in (-41, -20, 20, 41): x = L*(.14+.24*k); Q += [Fy([(x+a, 6+b*(1 if abs(y) < 30 else .82)) for a, b in hook], y-(5.4 if abs(y) < 30 else 4), y+(5.4 if abs(y) < 30 else 4), 'steel', 1, 3), Hz(rr(x-8, y-7.6, x+8, y+7.6, 2), 10, 17, 'dark', 1), bevel(cyl('pin', (x, y-8.4, 15), Y, 2.6, 16.8, 16, 'steel'), .5, 1)]
    P += moved(flat(Q), M4)
    # feed pipe along the top, brackets, hatch on each side
    P += [sweep(smooth([(-190, 0, -34), (0, 0, 74), (120, 0, 134), (200, 0, 170), (280, 0, 176), (330, 20, 164)], 40), 6, 'steel', n=20)]+[Hz(rr(x-6, -14, x+6, 14, 2), 58+.5*x, 80+.5*x, 'frame', 1) for x in (-110, 25, 95)]
    P += [o_ for s in (-1, 1) for o_ in moved([Fy(rr(-26, -22, 26, 22, 5), -4, 3, 'frame', 1.4, 3), Fy(rr(-20, -16, 20, 16, 4), 2, 4.6, 'accent', 1), Fy(rr(-9, -3, 9, 3, 2), 4, 8, 'dark', .8)]+[bolt((x, 3, z), UPY, 2, 1.6, 'steel', 'hex') for x in (-22, 22) for z in (-18, 0, 18)], T(25, s*60, -20+4) @ (R(180, 'Z') if s < 0 else Matrix()) @ R(-26.5*s, 'Y'))]
    o_ = join('airscrubbig', flat(P)); bm = bmesh.new(); bm.from_mesh(o_.data); n = Vector((1, 0, 1)).normalized(); r = bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=(-224, 0, 0), plane_no=-n, dist=.001, clear_outer=True); bm.to_mesh(o_.data); bm.free(); return o_   # the lower end sits against a slanted wall
def bar_ring(rings, w, m):
    """a band that follows a ring of points; w = its width across the ring's plane"""
    a, b = [[Vector(p) for p in r] for r in rings]; c = sum(a, Vector())/len(a); n = (a[4]-c).cross(a[12]-c).normalized(); n = n if n.x > 0 else -n; f = lambda r, s: [tuple(p+n*w/2*s) for p in r]
    bm = bmesh.new(); L = [[bm.verts.new(p) for p in r] for r in (f(a, -1), f(b, -1), f(b, 1), f(a, 1))]; k = len(a)
    for i in range(4):
        for j in range(k): bm.faces.new((L[i][j], L[i][(j+1) % k], L[(i+1) % 4][(j+1) % k], L[(i+1) % 4][j]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:]); return bevel(obj('band', bm, m), min(.8, w*.2), 2, 50)
SCRUB = [([(-63, -40), (0, -75), (63, -40), (63, 40), (0, 75), (-63, 40)], 0, 1)][:0]+[('column', ccw([(x0, -60), (x1, -60), (x1, 60), (x0, 60)]), z0, z1) for x0, x1, z0, z1 in ((-190, -128, -90, -28), (-128, -64, -152, -4), (-64, 0, -140, 28), (0, 64, -112, 60), (64, 128, -80, 92), (128, 192, -48, 124), (192, 256, -56, 160), (256, 320, -78, 164), (320, 384, -40, 162), (384, 450, 20, 150))]

# --- bellows and glass pump of the recycling plant ---------------------------------------------------------------------------------------
def pump():
    P = []; sq = lambda hx, hy, r: rr(-hx, -65.7-hy, hx, -65.7+hy, r, 8); at_ = lambda q, z: [(x, y, z) for x, y in q]
    prof = []; n = 60
    for i in range(n+1): z = -54+108*i/n; k = abs(math.sin((z+54)/36*math.pi))**.6; prof.append((z, 29+12*k, 27+11.4*k))
    P += [bevel(loft('bellows', [at_(sq(a, b, 13), z) for z, a, b in prof], 'accent'), .1, 1, 60)]+[Hz(sq(42, 41, 5), z0, z1, 'frame', 1.2, 3) for z0, z1 in ((-64, -54.4), (54.4, 64))]+[Hz(sq(31.4, 29.4, 12), z-2.4, z+2.4, 'steel', .8) for z in (-18, 18)]
    P += [bolt((sx*37, -65.7+sy*36, z), (0, 0, s), 2.6, 1.8, 'steel', 'hex') for sx in (-1, 1) for sy in (-1, 1) for z, s in ((54.6, -1), (-54.6, 1))]+[sweep([(sx*38.6, -65.7+sy*37.4, -56), (sx*38.6, -65.7+sy*37.4, 56)], 1.7, 'steel', n=14) for sx in (-1, 1) for sy in (-1, 1)]
    C = (0, 64, 0); l = lambda p, m, e=.6, k=56: lathe(p, C, Z, m, e, k)
    P += [l([(.01, -192), (32, -192), (32, -128), (20, -113), (.01, -113)], 'paint', 1.2)]+[l([(31, z), (33.4, z+.4), (33.4, z+4), (31, z+4.4)], 'frame', .5) for z in (-190, -162, -134)]+[o for a in range(0, 360, 45) for o in moved([W(rr(-4, -158, 4, -138, 1.6), 30.6, 32.9, 'dark', .5)], T(0, 64, 0) @ R(a, 'Z'))]
    # frame round the glass: two posts and a back plate, sleeves above and below
    P += [l([(.01, -116), (22, -116), (22, -106), (18, -104), (.01, -104)], 'steel', .7), l([(.01, -46), (18, -46), (22, -42), (22, -34), (.01, -34)], 'steel', .7), l([(3, -106), (3, -44), (.01, -44), (.01, -106)][::-1] if 0 else [(.01, -106), (3, -106), (3, -44), (.01, -44)], 'steel', .3, 24)]+[l([(2.6, z), (11.4, z), (11.4, z+2), (2.6, z+3)], 'dark', .4, 36) for z in (-98, -84, -70, -56)]
    P += [Hz([(sx*14, 50), (sx*18.4, 57), (sx*19, 65), (sx*16.6, 74), (sx*21, 77), (sx*24, 65), (sx*21, 50), (sx*17, 43)], -114, -34, 'accent', .8) for sx in (-1, 1)]+[Hz([(-12, 38), (12, 38), (16, 43), (13, 48), (-13, 48), (-16, 43)], -114, -34, 'accent', .8), Hz([(-7, 82), (7, 82), (8, 88), (-8, 88)], -114, -34, 'accent', .8)]
    P += [l([(.01, -36), (17, -36), (26.6, -28), (26.6, 60), (24, 64), (.01, 64)], 'accent', 1), l([(25, -26), (29, -25), (29, -14), (25, -13)], 'frame', .7), l([(25, 48), (29.4, 49), (29.4, 60), (25, 61)], 'frame', .7)]+[o for a in (0, 120, 240) for o in moved([W(rr(-9, -8, 9, 44, 2), 24, 30, 'frame', 1, 3), W(rr(-6, -4, 6, 40, 1.4), 29, 31, 'dark', .5)]+[W(rr(-4.6, k*8, 4.6, 4+k*8, 1), 30.4, 32, 'steel', .4) for k in range(5)]+[bolt((29.8, y, z), OX, 1.4, 1, 'steel', 'hex') for y in (-7.4, 7.4) for z in (-5.6, 41.6)], T(0, 64, 0) @ R(a+30, 'Z'))]
    P += [bolt((28.8*math.cos(a), 64+28.8*math.sin(a), z), (math.cos(a), math.sin(a), 0), 1.5, 1, 'steel', 'hex') for a in round_(8, .2) for z in (-19.6, 54.6)]+[sweep(fillet([(14, -30, -48), (14, 6, -48), (14, 6, -20), (14, 44, -20)], 10), 4, 'steel', n=18), sweep(fillet([(-14, -30, 30), (-14, 8, 30), (-14, 8, 6), (-14, 44, 6)], 9), 4, 'rubber', n=18)]
    return join('rec1pump1', flat(P))
def pump_glass(): yield from glass_tube('textures/sfx/enprotubeglass', (0, 64.6), 2, 17, -106, -44, 28)
PUMP = [((-42, -106.8, -64), (42, -24.6, 64)), ('column', [(31*math.cos(a), 64+31*math.sin(a)) for a in round_(10)], -192, 64)]

# --- turnstile: one half; the other one is the same turned round --------------------------------------------------------------------------
def turnstile():
    """704 across: heavy hub, two arms with glass tubes in a cage, padded ends"""
    # hub: plan with chamfered rim
    q = [(84.5, 12), (84.5, 24.3), (77.7, 27.2), (59.8, 59.8), (32.4, 78.1), (28.3, 84.7)]; plan = q+[(-x, y) for x, y in q[::-1]]; plan = plan+[(-x, -y) for x, y in plan]; plan = ccw(plan); up = lambda d, z: [(x, y, z) for x, y in inset(plan, d)]
    P = [bevel(loft('hub', [up(9, -24), up(2.4, -18), up(0, -9), up(0, 9), up(2.4, 18), up(9, 24)], 'frame'), 1, 2, 25)]
    top = [Hz(inset(plan, 13), 23, 26, 'dark', .8), lathe([(.01, 24), (30, 24), (30, 27.4), (26, 29), (.01, 29)], (0, 0, 0), Z, 'steel', .6, 64), lathe([(.01, 28), (19, 28), (19, 31), (16, 32), (.01, 32)], (0, 0, 0), Z, 'accent', .6, 56), lathe([(.01, 31), (8, 31), (8, 33.6), (.01, 33.6)], (0, 0, 0), Z, 'dark', .4, 6)]+[bolt((24.6*math.cos(a), 24.6*math.sin(a), 28.6), Z, 2, 1.4, 'steel', 'hex') for a in round_(10)]
    for a in (0, 180): top += turned([Hz(rr(34, -10, 66, 10, 3), 25, 28, 'frame', .8, 3)]+[Hz(rr(38+k*6, -7, 41.6+k*6, 7, 1.4), 27.4, 29, 'dark', .4) for k in range(5)]+[Hz([(-10, 40), (10, 40), (14, 60), (8, 70), (-8, 70), (-14, 60)], 25, 27.6, 'frame', .8, 3), Hz(rr(-6, 46, 6, 62, 2), 27, 28.8, 'accent', .5)]+[bolt((x, y, 26), Z, 2, 1.4, 'steel', 'hex') for x, y in ((50, 20), (36, 40), (-36, 40), (-50, 20))], a)
    P += flat(top)+moved(dup(top), R(180, 'X'))
    h = []
    # end cap on +y, slanted side pads
    h += [Fy([(-24, -12), (-17, -19), (17, -19), (24, -12), (24, 12), (17, 19), (-17, 19), (-24, 12)], 82, 87, 'accent', 1.2, 3), Fy([(-17, -8), (-12, -13), (12, -13), (17, -8), (17, 8), (12, 13), (-12, 13), (-17, 8)], 86, 88, 'dark', .5), disc((0, 87.4, 0), UPY, 9, 1.4, 'accent', .5, 48), disc((0, 88.6, 0), UPY, 4, 1, 'steel', .3, 6)]+[bolt((x, 87, z), UPY, 1.6, 1.2, 'steel', 'hex') for x in (-19.6, 19.6) for z in (-9.6, 9.6)]
    for s in (1, -1): h += [o for a, c, w in ((61, (69, 43.5), 15), (34, (46, 69), 13)) for o in moved([Fy(rr(-w, -13, w, 13, 4), -3, 1.6, 'accent' if a == 61 else 'frame', .9, 3), Fy(rr(-w+4, -8, w-4, 8, 2.4), 1, 2.6, 'dark', .5)]+[Fy(rr(-w+6+k*5, -6, -w+8.6+k*5, 6, 1), 2.2, 3.2, 'steel', .3) for k in range(3 if a == 34 else 4)], (Matrix.Diagonal((s, 1, 1, 1))) @ T(*c, 0) @ R(-a, 'Z'))]
    # arm along +x: root, orange sleeve, cage bars, end block
    pr = lambda r: [(r*math.cos(t), r*math.sin(t)) for t in round_(32)]; tube_ = lambda x0, x1, r, m, e=.5: Wx(pr(r), x0, x1, m, e)
    h += [Wx([(-12, -23), (12, -23), (12, 23), (-12, 23)], 82, 92, 'frame', 1.2, 3), bevel(loft('root', [[(x, y*k, z*k2) for y, z in ccw(rr(-12, -20, 12, 20, 4))] for x, k, k2 in ((91, 1, 1), (100, 1, .94), (114, 1, .72), (117, .95, .66))], 'dark'), .6, 2, 30), tube_(114, 146, 12, 'accent', .8), tube_(118, 122, 13.4, 'steel'), tube_(138, 143, 13.2, 'frame'), tube_(143, 148, 11.2, 'dark'), tube_(305, 310, 11.2, 'dark'), tube_(307, 334, 12, 'accent', .8), tube_(311, 316, 13.2, 'frame'), tube_(146, 307, 3, 'steel', 0)]
    h += [o for a in (90, 210, 330) for o in moved([Wx([(9.8+y, z) for y, z in ((-.6, -2.6), (1.6, -2.4), (1.6, 2.4), (-.6, 2.6))], 144, 309, 'accent', .4)]+[bolt((x, 11.4, 0), UPY, 1.1, .8, 'steel', 'hex') for x in (150, 226, 303)], R(a, 'X'))]+[ring_x(x, 9.7, 12, 5, 'frame') for x in (186.5, 226.5, 266.5)]
    end = rr(-25, -12, 25, 12, 8, 6); h += [Wx(end, 330, 352, 'accent', 1.6, 3), Wx(inset(ccw(end), 3), 351, 354, 'rubber', .9, 3), Wx(rr(-25.6, -5, 25.6, 5, 2), 334, 347, 'frame', .8)]+[Wx(rr(-16+k*8, -6, -12+k*8, 6, 1.4), 353.4, 355, 'dark', .4) for k in range(5)]+[Hz(rr(335, -9, 347, 9, 2), 11.6, 13, 'dark', .4), Hz(rr(335, -9, 347, 9, 2), -13, -11.6, 'dark', .4)]
    h = flat(h); P += h+moved(dup(h), R(180, 'Z')); return join('turnstile', flat(P))
def ring_x(x, r0, r1, w, m): return moved([ring(r0, r1, -w/2, w/2, m, .4, 48)], T(x, 0, 0) @ R(90, 'Y'))
def turn_glass():
    for a, b in ((146, 307), (-307, -146)): yield from glass_tube('textures/sfx/chiglass1blue', (0, 0), 0, 9.3, a, b, 20)
TURN = [('column', ccw([(-84.5, -24), (-60, -60), (-28, -84.7), (28, -84.7), (60, -60), (84.5, -24), (84.5, 24), (60, 60), (28, 84.7), (-28, 84.7), (-60, 60), (-84.5, 24)]), -22, 22)]+[c for s in (1, -1) for c in (((min(s*84, s*116), -12, -20), (max(s*84, s*116), 12, 20)), ((min(s*116, s*332), -11, -11), (max(s*116, s*332), 11, 11)), ((min(s*330, s*352), -25, -12), (max(s*330, s*352), 25, 12)))]
