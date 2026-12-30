# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The curved corridor of the CPU complex, in pieces: floor, trim, walls, ceiling and light frames.
Every piece is built straight, (u along the corridor, k outward, z), and then bent along the level's curve, so that neighbours meet exactly.
The corridor turns a quarter circle, t = 0 to 1; the pieces of the second half are the mirror image of the first (x and y swapped)."""
from recycling import *

def curve(t, k):
    """the level's own curve: a quadratic patch from (-128, k) over (k, k) to (k, -128)"""
    a, b, c = (1-t)**2, 2*t*(1-t), t*t; return -128*a+k*(b+c), k*(a+b)-128*c
def length(k, t0, t1): return 1.62*(k+128)*(t1-t0)
def bend(parts, L, t0, t1, step=3.5):
    n = max(6, int(L/step)); objs = flat(parts)
    for o in objs:
        bm = bmesh.new(); bm.from_mesh(o.data); xs = [v.co.x for v in bm.verts]; lo, hi = min(xs), max(xs)
        for i in range(1, n):
            x = L*i/n
            if lo+.05 < x < hi-.05: bmesh.ops.bisect_plane(bm, geom=bm.verts[:]+bm.edges[:]+bm.faces[:], plane_co=(x, 0, 0), plane_no=(1, 0, 0), dist=1e-5)
        for v in bm.verts: v.co.x, v.co.y = curve(t0+(t1-t0)*v.co.x/L, v.co.y)
        bm.to_mesh(o.data); bm.free()
    return objs
def slots(o, pts, w, h, up, depth=9):
    """rows of short slots through a plate; up: the direction the plate looks, 'z' or 'k'"""
    c = [(Hz(rr(u-w/2, v-h/2, u+w/2, v+h/2, w*.45), -depth+z, depth+z, 'dark', 0) if up == 'z' else Fy(rr(u-w/2, z-h/2, u+w/2, z+h/2, w*.45), v-depth, v+depth, 'dark', 0)) for u, v, z in pts]; cut(o, join('slots', c)); return o
def grid(u0, u1, v0, v1, nu, nv): return [(u0+(u1-u0)*(i+.5*(j % 2))/(nu-.5), v0+(v1-v0)*j/max(1, nv-1)) for j in range(nv) for i in range(nu)]

# --- floor -------------------------------------------------------------------------------------------------------------------------------------
def floor(t0, k0, seed=0):
    k1 = k0+64; L = length(k0+32, t0, t0+.25); P = [Hz(rr(0, k0, L, k1, .01), -112, -97.6, 'dark', 0)]; w = L/2
    for i in range(2):
        for j in range(2):
            u, v = w*i, k0+32*j; p = Hz(rr(u+.7, v+.7, u+w-.7, v+31.3, 2.2), -99, -96, 'paint', 0)
            special = (i, j) == (seed % 2, seed//2 % 2)
            # one plate of four is a grating, the others are plain with two finger slots
            if special: slots(p, [(a, b, -96) for a, b in grid(u+6, u+w-6, v+6, v+26, max(3, int((w-12)/3.4)), 6)], 1.7, 2.8, 'z')
            else: slots(p, [(u+w/2, v+4.2, -96), (u+w/2, v+27.8, -96)], 8.6, 1.5, 'z')
            P += [bevel(p, .5, 3, 30)]+[disc((u+a, v+b, -96.25), Z, 1.15, .4, 'steel', .12, 20) for a in (4, w-4) for b in (4, 28)]
            if not special: P += [Hz(rr(u+w*.18, v+b-1.6, u+w*.82, v+b+1.6, 1.2), -96.3, -95.82, 'frame', .15, 2) for b in (11, 21)]
    P += [Hz(rr(-.0, k0+31.6, L, k0+32.4, .1), -98.4, -96.9, 'steel', .1)]
    return bend(P, L, t0, t0+.25)
def floor_1a(): return join('hall_floor1', floor(0, 32, 0))
def floor_1b(): return join('hall_floor1b', floor(0, -32, 3))
def floor_2a(): return join('hall_floor2', floor(.25, -32, 2))
def floor_3a(): return join('hall_floor3a', floor(.25, 32, 1))
def trim(k0, k1, t0, t1):
    L = length((k0+k1)/2, t0, t1); n = max(2, round(L/34)); w = L/n; P = [Hz(rr(0, k0, L, k1, .01), -100, -98.4, 'dark', 0)]
    for i in range(n):
        p = Hz(rr(w*i+.4, k0+.2, w*(i+1)-.4, k1-.2, .8), -99.6, -96, 'paint', 0)
        if i % 2 == 0: slots(p, [(a, b, -96) for a, b in grid(w*i+6, w*(i+1)-6, k0+5, k1-5, 7, 3)], 1.3, 2.2, 'z')
        P += [bevel(p, .35, 2, 30)]+([bolt((w*i+a, k, -96.05), Z, .9, .35, 'steel', 'hex') for a in (4, w-4) for k in (k0+3, k1-3)] if i % 2 else [])
    return bend(P, L, t0, t1)
def trim_1(): return join('hall_floortrim1', trim(96, 112, 0, .5))
def trim_3(): return join('hall_floortrim3', trim(-48, -32, 0, 1))

# --- walls ------------------------------------------------------------------------------------------------------------------------------------------
def skirt(L, a, b, s):
    """sloping foot of the wall from (k = a, z = -96) up to (b, -80); s: the side the wall stands on"""
    n = max(2, round(L/40)); w = L/n; P = []
    for i in range(n):
        q = [(a, -96), (b, -80), (b+s*4, -80), (b+s*4, -96)]; P += [Wx(ccw(q), w*i+.3, w*(i+1)-.3, 'paint', .5, 3)]
        if i % 2 == 0: P += [Wx(ccw([(a+(b-a)*f-s*.5, -96+16*f+.5) for f in (.28, .72)]+[(a+(b-a)*f+s*1, -96+16*f-1) for f in (.72, .28)]), w*i+7, w*(i+1)-7, 'dark', .3, 2)]
    return P
def wall_out():
    """two modules: a broad shield between dark blocks, a striped strip below"""
    L = length(128, 0, .5); w = L/2; P = [Fy(rr(0, -80, L, 32, .01), 130.6, 133, 'dark', 0)]+skirt(L, 112, 128, 1); F = lambda q, a, b, m, e=.5, g=3: Fy(q, a, b, m, e, g)
    for i in range(2):
        c = w*(i+.5)
        sh = F([(c-22, 6), (c+22, 6), (c+27, -4), (c+27, -34), (c+20, -42), (c+16, -54), (c-16, -54), (c-20, -42), (c-27, -34), (c-27, -4)], 127.4, 132, 'paint', 0); cut(sh, F(rr(c-5, -34, c+5, 3, 4), 120, 130.4, 'dark', 0)); P += [bevel(sh, .9, 3, 30)]
        P += [F(rr(c-3, -30, c+3, -6, 2.6), 128.6, 131, 'frame', .5), F(rr(c-14, -51, c+14, -45, 1), 126.9, 128, 'frame', .3)]
        for s in (1, -1):
            X = lambda a, z0, b, z1, r=2: rr(min(c+s*a, c+s*b), z0, max(c+s*a, c+s*b), z1, r)
            P += [F(X(30, -30, w/2-.8, 5), 128.6, 132, 'paint', .8), F(X(24, -54, w/2-.8, -34), 129.2, 132, 'frame', .8), F(X(9, 9, w/2-.8, 30.6), 129, 132, 'frame', .8)]
            P += [bolt((c+s*a, 128.6, z), (0, -1, 0), .9, .6, 'steel', 'hex') for a in (33, w/2-4) for z in (-27, 2)]
        P += [F(rr(c-7.4, 9, c+7.4, 30.6, 2), 128, 132, 'paint', .7)]
        g = F(rr(c+14, 14, c+w/2-6, 25, 1.4), 128.5, 130, 'paint', 0) if i == 0 else None
        if g: slots(g, [(a, 128.4, z) for a, z in grid(c+17, c+w/2-9.4, 16.6, 22.6, 9, 3)], 1.1, 1.7, 'k'); P += [bevel(g, .25, 2, 30)]
        P += [F(rr(c-w/2+.8, -76, c+w/2-.8, -57, 2), 128.4, 132, 'frame', .7)]
        P += [F([(c+a, -73), (c+a+4.6, -73), (c+a+9, -60), (c+a+4.4, -60)], 127.9, 128.8, 'accent', .15, 2) for a in np.arange(-38, 28, 9.4)]
    P += [sweep([(u, 127.6, 31) for u in np.linspace(.2, L-.2, 40)], 1.2, 'steel', n=14)]
    return join('hall_wall1', bend(P, L, 0, .5))
def wall_in():
    """inner side of the bend: tall smooth plates with one band of slots at half height"""
    L = length(-64, 0, 1); n = 3; w = L/n; P = [Fy(rr(0, -80, L, 32, .01), -68, -66.6, 'dark', 0)]+skirt(L, -48, -64, -1); F = lambda q, a, b, m, e=.5, g=3: Fy(q, a, b, m, e, g)
    for i in range(n):
        a, b = w*i+.5, w*(i+1)-.5; P += [F(rr(a, 0, b, 31.4, 1.4), -67.4, -64, 'paint', .7), F(rr(a, -79, b, -36, 1.4), -67.4, -64.2, 'frame', .7), F(rr(a, -34.6, b, -30.6, .8), -67, -63.2, 'steel', .5), F(rr(a, -5.6, b, -1.6, .8), -67, -63.2, 'steel', .5)]
        p = F(rr(a, -29, b, -7.2, 1), -67, -64.8, 'frame', 0); slots(p, [(u, -65, z) for u, z in grid(a+4, b-4, -25.4, -10.8, 9, 5)], 1.4, 2.2, 'k'); P += [bevel(p, .3, 2, 30)]
        P += [bolt((u, -64.1, z), (0, 1, 0), .8, .5, 'steel', 'hex') for u in (a+3.4, b-3.4) for z in (4, 27.6)]
        P += [F(rr(a+5, -72, b-5, -48, 2), -64.8, -63.5, 'paint', .5)] if i != 1 else [F(rr(a+7, -60, b-7, -52, .8), -64.6, -63.7, 'accent', .2)]
    return join('hall_wall3', bend(P, L, 0, 1))

# --- ceiling ----------------------------------------------------------------------------------------------------------------------------------------
def vault(L, n, s, o, ends):
    """s = 1: outer side. o: (k, z) of the slope's lower edge. The plates lie on a slope 62.5 long that rises to the light"""
    w = L/n; d = Vector((-s*.768, .64)); q = Vector((-s*.64, -.768)); P = [Wx(ccw(ends), 0, L, 'dark', 0)]; S = []
    H = lambda p, a, b, m, e=.5, g=3: Hz(p, a, b, m, e, g)
    for i in range(n):
        a, b = w*i+.5, w*(i+1)-.5; c = (a+b)/2
        S += [H(rr(a, .6, b, 20, 1.6), -.6, 1.8, 'paint', .7), H(rr(a, 40, b, 61.6, 1.6), -.6, 1.8, 'paint', .7), H(rr(a-.5, 21.4, b+.5, 38.6, .01), -.4, .5, 'frame', .2)]
        # row of round ports in the sunken band, an open ring over one of the plates
        S += [o_ for u in np.linspace(a+7, b-7, max(3, int(w/13))) if i % 2 == 0 or abs(u-c) > 15 for o_ in (moved([ring(1.7, 3.1, .3, 1.4, 'steel', .25, 32)], T(u, 30, 0))[0], disc((u, 30, .3), Z, 1.8, .5, 'dark', .1, 24))]
        if i % 2: S += [moved([ring(9.6, 13.4, 1.0, 3.2, 'paint', .7, 72)], T(c, 30, 0) @ Matrix.Diagonal((1, 1.22, 1, 1)))[0], H(rr(c-9.6, 28.4, c+9.6, 31.6, .8), .4, 2.4, 'frame', .5), disc((c, 40, 1.6), Z, 2.6, .8, 'steel', .3, 32)]
        S += [H(rr(u-2, 10-4.6, u+2, 10+4.6, .8), 1.4, 2.4, 'frame', .35) for u in ((a+8, b-8) if i % 2 else (c,))]+[bolt((u, v, 1.8), Z, .85, .6, 'steel', 'hex') for u in (a+3, b-3) for v in (3.4, 58.6)]
    M = Matrix(((1, 0, 0, 0), (0, d.x, q.x, o[0]), (0, d.y, q.y, o[1]), (0, 0, 0, 1)))
    if M.determinant() < 0: M = M @ Matrix(((-1, 0, 0, L), (0, 1, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1)))
    P += moved(S, M)
    # soffit over the wall and the upright strip beside the light
    for i in range(n): a, b = w*i+.4, w*(i+1)-.4; k0, k1 = sorted((o[0]+s*1.2, o[0]+s*23.6)); P += [Hz(rr(a, k0, b, k1, 1.2), 30.8, 33, 'frame', .6, 3)]
    e, f = Vector((o[0]-s*48, 72)), Vector((o[0]-s*56, 88)); g = Vector((-s*.9, -.45)); P += [Wx(ccw([tuple(e+g*1), tuple(f+g*1), tuple(f-g*1.5), tuple(e-g*1.5)]), 0, L, 'paint', .5, 3)]
    return P
def ceiling_1(): L = length(80, 0, .5); return join('hall_ceiling1', bend(vault(L, 3, 1, (104, 32), [(128, 32.6), (104, 32.6), (56, 72.6), (48, 88), (57, 88), (128, 41)]), L, 0, .5))
def ceiling_3(): L = length(-16, 0, 1); return join('hall_ceiling3', bend(vault(L, 3, -1, (-40, 32), [(-64, 32.6), (-40, 32.6), (8, 72.6), (16, 88), (7, 88), (-64, 41)]), L, 0, 1))
def light_frame(t0):
    """frame of a ceiling light 32 wide; the game draws the glowing panel"""
    L = length(32, t0, t0+.25); P = [Hz(rr(0, 14.6, L, 49.4, .01), 88.4, 91, 'dark', 0)]+[Hz(rr(0, a, L, b, .5), 86.2, 89, 'frame', .5, 3) for a, b in ((15.2, 18), (46, 48.8))]
    P += [Hz(rr(max(0, u-1.1), 16, min(L, u+1.1), 48, .5), 86.4, 89, 'frame', .5, 3) for u in (1.1, L/2, L-1.1)]+[bolt((u, k, 86.2), (0, 0, -1), .7, .4, 'steel', 'hex') for u in (6, L/2-6, L/2+6, L-6) for k in (16.6, 47.4)]
    return bend(P, L, t0, t0+.25)
def light_1(): return join('hall_light1', light_frame(0))
def light_2(): return join('hall_light2', light_frame(.25))
def light_quads(t0, n=10):
    for i in range(n):
        a, b = t0+.25*i/n, t0+.25*(i+1)/n; p = lambda t, k: (*curve(t, k), 88); u0, u1 = 2*i/n, 2*(i+1)/n
        yield 'textures/base_light/snpanel15light', p(a, 48), p(b, 48), p(b, 16), p(a, 16), ((u0, 0), (u1, 0), (u1, 1), (u0, 1))
def glow_1(): yield from light_quads(0)
def glow_2(): yield from light_quads(.25)
def strip_(t0, t1, k0, k1, z0, z1, n): return [('column', [curve(t, k)[:2] for t, k in ((a, k0), (a, k1), (b, k1), (b, k0))], z0, z1) for a, b in ((t0+(t1-t0)*i/n, t0+(t1-t0)*(i+1)/n) for i in range(n))]
SF1, SF1B, SF2, SF3 = strip_(0, .25, 32, 96, -112, -96, 2), strip_(0, .25, -32, 32, -112, -96, 2), strip_(.25, .5, -32, 32, -112, -96, 2), strip_(.25, .5, 32, 96, -112, -96, 2)
ST1, ST3, SW1, SW3 = strip_(0, .5, 96, 112, -100, -96, 4), strip_(0, 1, -48, -32, -100, -96, 6), strip_(0, .5, 128, 133, -80, 32, 4), strip_(0, 1, -68, -64, -80, 32, 6)
SC1, SC3 = strip_(0, .5, 80, 128, 40, 60, 3), strip_(0, 1, -64, -16, 40, 60, 4); SL1, SL2 = strip_(0, .25, 16, 48, 88, 91, 2), strip_(.25, .5, 16, 48, 88, 91, 2)
