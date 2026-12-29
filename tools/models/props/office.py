# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Things on and around desks: laptop, telephone, handheld computer and office chair. They face the original's own way (-y)."""
from kit import *
X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1)

def rr(x0, y0, x1, y1, r, n=5):
    """rectangle with round corners"""
    r = min(r, (x1-x0)/2-1e-3, (y1-y0)/2-1e-3); out = []
    for cx, cy, a in ((x1-r, y1-r, 0), (x0+r, y1-r, 90), (x0+r, y0+r, 180), (x1-r, y0+r, 270)): out += [(cx+r*math.cos(math.radians(a+90*i/n)), cy+r*math.sin(math.radians(a+90*i/n))) for i in range(n+1)]
    return out

def slab(name, q, z0, z1, mat, e=.1, seg=2):
    """outline standing on z0 with round upper and lower edges"""
    return bevel(loft(name, [[(x, y, z) for x, y in q] for z in (z0, z1)], mat), e, seg, 40)

def frame_at(o, x, y):
    """matrix that puts local x, y (and their normal) at o"""
    x, y = Vector(x).normalized(), Vector(y).normalized(); n = x.cross(y); M = Matrix.Identity(4)
    for r in range(3): M[r][0], M[r][1], M[r][2], M[r][3] = x[r], y[r], n[r], o[r]
    return M

def key(x, y, w, d, z, h=.2, mat='frame'):
    """one key with a dished look: narrower at the top"""
    q = lambda a: rr(x-w/2+a, y-d/2+a, x+w/2-a, y+d/2-a, .07, 2)
    return loft('key', [[(u, v, z) for u, v in q(0)], [(u, v, z+h*.7) for u, v in q(.03)], [(u, v, z+h) for u, v in q(.09)]], mat)

def laptop():
    """24 x 18 x 21, rugged field laptop with the lid open; the screen is drawn by the game"""
    P = []; body = [(-10.6, -9), (10.6, -9), (12, -8), (12, 5), (-12, 5), (-12, -8)]
    P.append(slab('base', body, 4.2, 5.2, 'frame', .22, 3)); b = loft('deck', [[(x*.992, y*.992-.02, z) for x, y in body] for z in (5.26, 5.8)], 'dark')
    cut(b, *[loft('c', [[(x, y, z) for x, y in rr(*r, .15)] for z in (5.62, 7)], 'dark') for r in ((-8.1, -2.2, 3.0, 3.2), (3.5, -2.2, 6.9, 3.2))], loft('c', [[(x, y, z) for x, y in rr(-2.0, -7.0, 1.6, -5.2, .12)] for z in (5.7, 7)], 'dark'))
    P.append(bevel(b, .12, 2, 40)); rows = [(14, .77), (14, .77), (13, .82), (12, .87), (11, .92)]
    for k, (n, w) in enumerate(rows):
        for i in range(n): P.append(key(-8.0+(i+.5)*(10.9/n), 2.72-k*.92-(.25 if k else 0), 10.9/n-.09, (.62 if not k else .8), 5.64))
    for x0, x1 in ((-8.0, -6.9), (-6.8, -5.7), (-5.6, -.7), (-.6, .5), (.6, 1.7), (1.8, 2.9)): P.append(key((x0+x1)/2, -1.82, x1-x0-.09, .62, 5.64))
    for i in range(4):
        for k in range(6): P.append(key(3.98+i*.82, 2.72-k*.92-(.25 if k and k < 6 else 0)+(.3 if k == 5 else 0), .73, .6 if k in (0, 5) else .8, 5.64, .2, 'accent' if (i, k) == (3, 0) else 'frame'))
    palm = loft('palm', [[(x, y, z) for x, y in rr(-4.6, -8.3, 4.2, -3.4, .35)] for z in (5.6, 5.92)], 'frame'); cut(palm, loft('c', [[(x, y, z) for x, y in rr(-2.0, -7.0, 1.6, -5.2, .12)] for z in (5.8, 7)], 'dark')); P.append(bevel(palm, .07, 2, 40))
    P.append(slab('pad', rr(-1.92, -6.92, 1.52, -5.28, .1), 5.72, 5.84, 'dark', .03, 1)); P += [slab('btn', rr(x-.55, y-.18, x+.55, y+.18, .08), 5.85, 6.02, 'accent', .04, 1) for x in (-3.4, 3.0) for y in (-7.4, -4.2)]
    for x in (-8.6, 7.9):
        P.append(bevel(cyl('ring', (x, -5.8, 5.6), Z, 1.55, .32, 40, 'steel'), .08, 2)); P.append(cyl('cone', (x, -5.8, 5.9), Z, 1.3, .06, 40, 'dark', 1.1)); P += [cyl('hole', (x+r*math.cos(a), -5.8+r*math.sin(a), 5.92), Z, .1, .07, 8, 'frame') for r, n in ((.45, 6), (.9, 12)) for a in [2*math.pi*i/n for i in range(n)]]
    P.append(slab('strip', rr(-1.4, 3.55, 1.4, 3.8, .1), 5.76, 5.88, 'lamp', .03, 1))
    # corner bumpers, front latch, ports, feet
    for s in (-1, 1): P.append(bevel(loft('bump', [[(s*x, y, z) for x, y in ((9.6, -9.25), (10.75, -9.25), (12.25, -8.15), (12.25, -5.6), (11.6, -5.6), (11.6, -7.7), (10.4, -8.7), (9.6, -8.7))] for z in (4.05, 5.6)], 'rubber'), .14, 2, 30)); P += [slab('port', rr(-.5, -.18, .5, .18, .05), 0, .1, 'dark', .02, 1)]; P[-1].data.transform(frame_at((s*12.02, -2-s, 4.75), (0, s, 0), Z))
    P.append(slab('latch', rr(-1.4, -9.2, 1.4, -8.9, .1), 4.5, 5.4, 'steel', .06, 2)); P += [slab('foot', rr(x-1, y-.5, x+1, y+.5, .3), 4.0, 4.25, 'rubber', .05, 1) for x in (-9, 9) for y in (-7, 3)]
    for s in (-1, 1): P.append(bevel(cyl('hinge', (s*7.2, 5.15, 5.75), X, .72, s*3.4, 28, 'steel'), .1, 2)); P.append(bevel(cyl('cap', (s*10.75, 5.15, 5.75), X, .82, s*1.1, 28, 'rubber'), .12, 2))
    P.append(bevel(cyl('barrel', (-7.1, 5.15, 5.75), X, .6, 14.2, 28, 'dark'), .06, 1))
    # the lid, flat: x across, y up the glass, z towards the viewer; the game's screen lies at z = 0
    D = []; o = (0, 5.12, 6.8); M = frame_at(o, X, (0, 2.2, 17.6)); Q = lambda a, y0, y1, r: rr(-a, y0, a, y1, r)
    f = loft('bezel', [[(x, y, z) for x, y in [(-11.95, -.6), (11.95, -.6), (11.95, 17.5), (10.6, 18.65), (-10.6, 18.65), (-11.95, 17.5)]] for z in (-.75, .22)], 'dark'); cut(f, loft('c', [[(x, y, z) for x, y in rect(-10.62, -.02, 10.62, 17.75)] for z in (-.12, 1)], 'dark')); D.append(bevel(f, .12, 2, 30))
    back = loft('back', [[(x*k, 9+(y-9)*k, z) for x, y in [(-11.9, -.5), (11.9, -.5), (11.9, 17.4), (10.55, 18.6), (-10.55, 18.6), (-11.9, 17.4)]] for k, z in ((.93, -1.5), (1, -1.2), (1, -.8))], 'frame')
    cut(back, loft('c', [[(x, y, z) for x, y in rect(-9.4, 1.6, 9.4, 16.4, 2.2)] for z in (-3, -1.34)], 'dark')); D.append(bevel(back, .1, 2, 24)); D.append(slab('shield', rect(-9.0, 2.0, 9.0, 16.0, 2.1), -1.62, -1.3, 'paint', .1, 2))
    for x, y in ((-1.7, 10.2), (1.7, 10.2), (0, 7.3)): D.append(bevel(cyl('disc', (x, y, -1.6), (0, 0, -1), 1.55, .14, 40, 'dark'), .06, 2))
    for s in (-1, 1): D.append(bevel(loft('guard', [[(s*x, y, z) for x, y in ((10.8, 15.2), (12.1, 15.2), (12.1, 17.55), (10.8, 18.7))] for z in (-1.6, .1)], 'rubber'), .16, 2, 30)); D += [bolt((s*10.2, y, -1.5), (0, 0, -1), .2, .1, kind='sock') for y in (2, 9)]
    D.append(cyl('cam', (0, 18.2, .2), Z, .16, .08, 16, 'lamp')); P += moved(D, M)
    return join('laptop', P)

def phone():
    """17.8 x 15.8 x 8.5 desk telephone: keypad and tilted display on the left, handset on the right"""
    P = []; side = [(-7.4, .5), (-7.4, 1.7), (-6.6, 2.4), (1.7, 4.2), (7.2, 4.2), (7.8, 3.4), (7.8, .5)]
    P.append(bevel(plate('left', side, -8.7, 2.5, 'frame'), .3, 3, 24)); b = plate('right', [(-7.8, .5), (-7.8, 1.9), (-6.6, 2.6), (3.2, 4.2), (4.6, 4.2), (4.7, .5)], 2.7, 8.8, 'frame'); bevel(b, .3, 3, 24)
    cut(b, *[bevel(loft('c', [[(x, y, z) for x, y in rr(4.1, y0, 7.7, y1, .7)] for z in (h, 8)], 'dark'), .02, 1) for y0, y1, h in ((-6.3, -3.4, 2.0), (1.0, 3.9, 3.0))]); P.append(b)
    P.append(slab('foot', rr(-8.2, -6.9, 8.3, 4.3, .8), .28, .62, 'rubber', .08, 1))
    S = frame_at((-3.35, -6.2, 2.42), X, (0, 8.3, 1.8)); D = [slab('panel', rr(-4.3, .1, 5.0, 7.9, .5), 0, .22, 'dark', .08, 2)]
    for r in range(4):
        for c in range(3): D.append(key(-2.9+c*1.55, 6.2-r*1.45, 1.35, 1.0, .2, .34, 'lamp'))
    for r in range(5): D.append(key(3.2, 6.6-r*1.3, 1.9, .95, .2, .3, 'accent' if r in (1, 2, 3) else 'lamp'))
    D += [key(-2.4+c*2.2, .7, 1.8, .6, .2, .26, 'frame') for c in range(2)]; P += moved(D, S)
    # display housing, tilted to the user
    h = plate('hood', [(1.6, 3.8), (2.4, 4.4), (5.2, 8.5), (6.3, 8.5), (7.9, 6.3), (7.9, 3.4)], -8.8, 2.4, 'frame'); P.append(bevel(h, .32, 3, 24)); n = Vector((0, -4.1, 2.8)).normalized(); T = frame_at(Vector((-3.2, 2.4, 4.4))+n*.0, X, (0, 2.8, 4.1))
    f = loft('lip', [[(x, y, z) for x, y in rr(-5.0, .45, 5.0, 4.75, .4)] for z in (-.1, .16)], 'dark'); cut(f, loft('c', [[(x, y, z) for x, y in rr(-4.5, .9, 4.5, 4.3, .2)] for z in (.02, 1)], 'dark')); P += moved([bevel(f, .06, 2), slab('lcd', rr(-4.4, 1.0, 4.4, 4.2, .15), 0, .06, 'screen', .02, 1)], T)
    # handset: two cups and a curved grip
    prof = [(-6.4, 3.1), (-3.0, 3.9), (.2, 4.75), (3.4, 5.3)]; rings = []
    for t in range(25):
        u = t/24; y = -6.7+u*10.7; z = 3.15+2.35*u+.95*math.sin(math.pi*u); e = abs(2*u-1); w = 1.75+.35*e**6; d = .72+.55*max(0, e-.55)/.45
        if t in (0, 24): w *= .82; d *= .7
        rings.append([(5.9+w*math.copysign(abs(math.cos(a))**.55, math.cos(a)), y, z-d*.35+d*math.copysign(abs(math.sin(a))**.6, math.sin(a))) for a in [2*math.pi*i/28 for i in range(28)]])
    g = loft('grip', rings, 'paint'); P.append(bevel(g, .12, 2, 40)); P += [bevel(cyl('cup', (5.9, y, z), (0, .18, -1), 1.35, 1.1, 32, 'dark'), .12, 2) for y, z in ((-4.9, 3.2), (2.5, 5.1))]
    P.append(hose('cord', [(5.9, -6.5, 2.95), (5.9, -7.7, 2.7), (5.2, -8.4, 1.5), (3.6, -8.5, .95), (1.8, -8.3, .95), (.9, -7.2, 1.0)], .2, 'rubber', 16, 8)); P.append(slab('led', rr(1.0, -6.9, 2.1, -6.5, .1), 2.3, 2.46, 'lamp', .03, 1))
    for k in range(5): P.append(plate('vent', [(5.4+k*.38, 8.42-.02), (5.56+k*.1, 8.42)] and rect(3.6+k*.5, 3.3, 3.8+k*.5, 5.0), -8.92, -8.7, 'dark'))
    return join('phone', P)

def tablet():
    """9.8 x 14.5 x 2.5 handheld computer: rubber grips at -y, label and ribs on the back; the screen is drawn by the game"""
    P = []; body = [(-4.75, -5.6), (-4.55, 1.8), (-4.7, 5.6), (-4.1, 6.65), (3.2, 6.65), (4.05, 5.7), (4.35, 1.8), (4.55, -5.6), (3.4, -7.1), (-3.6, -7.1)]
    lo = lambda k, z: [(x*k, (y+.2)*k-.2, z) for x, y in body]; s = loft('shell', [lo(.90, .02), lo(.985, .22), lo(1, .5), lo(1, 1.02), lo(.985, 1.2)], 'frame'); cut(s, loft('c', [[(x, y, z) for x, y in rr(-3.0, -3.6, 2.8, 5.9, .4)] for z in (-1, .16)], 'dark')); P.append(bevel(s, .08, 2, 24))
    f = loft('face', [lo(.965, 1.1), lo(.965, 1.38), lo(.945, 1.5)], 'paint'); cut(f, loft('c', [[(x, y, z) for x, y in rect(-3.52, -2.72, 3.52, 5.12)] for z in (1.36, 3)], 'dark')); P.append(bevel(f, .05, 2, 24))
    P.append(slab('plate', rr(-2.9, -3.5, 2.7, 5.8, .35), .1, .3, 'dark', .04, 1)); P.append(slab('label', rr(-1.0, .2, .9, 4.6, .1), .03, .15, 'lamp', .02, 1)); P += [bolt((x, y, .1), (0, 0, -1), .14, .08, kind='sock') for x in (-2.4, 2.2) for y in (-3.0, 5.3)]
    # the raised hand rest with dial and buttons
    r = loft('rest', [[(x, y, z) for x, y in rr(-3.9+a, -7.35+a, 3.8-a, -2.95-a, 1.3)] for z, a in ((.7, 0), (1.95, .05), (2.3, .4))], 'paint'); cut(r, cyl('c', (-.05, -5.2, 2.1), Z, 1.28, 1, 40, 'dark')); P.append(bevel(r, .1, 2, 30))
    P.append(bevel(cyl('dial', (-.05, -5.2, 2.05), Z, 1.12, .36, 40, 'accent'), .1, 3)); P.append(bevel(cyl('ring', (-.05, -5.2, 2.08), Z, .62, .4, 32, 'steel'), .05, 2)); P += [cyl('dot', (-.05+.88*math.cos(a), -5.2+.88*math.sin(a), 2.38), Z, .1, .06, 12, 'dark') for a in [math.pi*(.5+k*.4) for k in range(5)]]
    P += [bevel(cyl('btn', (s*2.3-.05+s*(.35 if abs(j) else 0), -5.2+j*.95, 2.2), Z, .2, .2, 16, 'dark'), .04, 1) for s in (-1, 1) for j in (-1, 0, 1)]; P.append(slab('slot', rr(-2.6, -3.22, 1.8, -3.0, .05), 1.45, 1.56, 'dark', .02, 1))
    # rubber grips with ribs down both sides, over the lower corners
    for q in (-1, 1):
        g = loft('grip', [[(q*x-.08, y, z) for x, y in ((3.1, -7.55), (4.0, -7.45), (4.85, -6.6), (4.95, -5.6), (4.62, -3.4), (4.0, -3.2), (3.9, -5.6), (3.0, -6.5))] for z in (.3, 2.25)], 'rubber'); P.append(bevel(g, .28, 3, 30))
        for k in range(11): P.append(slab('rib', rr(-.32, -.11, .32, .11, .08, 3), 0, .2, 'rubber', .05, 1)); P[-1].data.transform(frame_at((q*4.62-.08+q*(.18 if k < 4 else -.02), -5.9+k*.42, .95), Z, (0, q, 0)))
        P.append(slab('side', rr(-.35, -1.5, .35, 1.5, .1), 0, .12, 'dark', .04, 1)); P[-1].data.transform(frame_at((q*4.5-.06, 1.2, .72), Z, (0, q, 0)))
        P.append(slab('btn2', rr(-.16, -.4, .16, .4, .08), 0, .2, 'steel', .04, 1)); P[-1].data.transform(frame_at((q*4.52-.06, 3.8, .8), Z, (0, q, 0)))
    P.append(bevel(cyl('stub', (3.1, 5.9, 1.0), (0, 1, 0), .36, .92, 20, 'rubber', .3), .06, 2)); P += [slab('led', rr(x-.16, 5.6, x+.16, 5.8, .08), 1.42, 1.54, m, .02, 1) for x, m in ((-3.0, 'lamp'), (-2.5, 'accent'))]
    for k in range(9): P.append(slab('grille', rr(.6+k*.24, 5.4, .72+k*.24, 5.85, .05), 1.42, 1.52, 'dark', .01, 1))
    return join('pda', P)

def pad(name, cx, cy, cz, half, thick, M, mat='paint', bulge=.5, split=True):
    """cushion: soft rounded pillow, wider than deep, with welt and centre groove; local z is its face"""
    a, b, p = half; P = []; N = 56; R = 9; ring = []
    for i in range(R+1):
        t = i/R; k = math.cos(t*math.pi/2)**.42 if i < R else .0; h = thick*(math.sin(t*math.pi/2)**.75)
        ring.append((k, h))
    pts = lambda k, z, dish: [(cx+a*k*math.copysign(abs(math.cos(u))**(2/p), math.cos(u)), cy+b*k*math.copysign(abs(math.sin(u))**(2/p), math.sin(u)), cz+z-dish*(1-k*k)) for u in [2*math.pi*j/N for j in range(N)]]
    top = [pts(max(k, .03), h, bulge) for k, h in ring]; bottom = [pts(k, -h, 0) for k, h in ((.55, thick*.55), (.86, thick*.5), (.97, thick*.25))]
    o = loft(name, bottom+top, mat)
    P.append(bevel(o, .05, 1, 60)); P.append(loft('welt', [pts(1.0, z, 0) for z in (-.32,)]+[pts(1.018, -.12, 0), pts(1.018, .12, 0)]+[pts(1.0, .32, 0)], 'rubber'))
    if split:
        def top_at(x, y):   # height of the cushion's face
            k = min(1, (abs(x/a)**p+abs(y/b)**p)**(1/p)); c = k**(1/.42); return thick*max(0, 1-c*c)**.375-bulge*(1-k*k)
        for s in (-1, 1): P.append(hose('seam', [(cx+s*a*.36, cy+b*v, cz+top_at(a*.36, b*v)+.02) for v in [-.9+.15*i for i in range(13)]], .1, 'rubber', 5, 2))
        for v in (-.33, .33): P.append(hose('seam', [(cx+a*u, cy+b*v, cz+top_at(a*u, b*v)+.02) for u in [-.36+.09*i for i in range(9)]], .08, 'rubber', 5, 2))
    return moved(P, M)

def chair():
    """26.6 x 30.4 x 44.2 office chair: five parts from the floor up; faces -y"""
    P = []
    for a, r in ((0, 12.9), (180, 12.9), (90, 14.6), (270, 7.6)):
        a = math.radians(a); d = Vector((math.cos(a), math.sin(a), 0)); n = Vector((-d.y, d.x, 0)); c = Vector((0, .3, 0)); rings = []
        for t, h0, h1, w in ((.12, 2.5, 5.6, 1.75), (.35, 2.3, 4.6, 1.5), (.65, 1.5, 3.3, 1.3), (.9, .7, 2.1, 1.35), (1, .5, 1.5, 1.2)): rings.append([c+d*(r*t)+n*x+Vector((0, 0, z)) for x, z in ((-w, h0), (w, h0), (w, h0+(h1-h0)*.55), (w*.6, h1), (-w*.6, h1), (-w, h0+(h1-h0)*.55))])
        P.append(bevel(loft('leg', rings, 'frame'), .28, 3, 30)); P.append(bevel(cyl('glide', c+d*(r*.92), Z, 1.15, .75, 24, 'rubber', 1.0), .1, 2)); P.append(bevel(loft('tread', [[c+d*(r*t)+n*x+Vector((0, 0, z)) for x, z in ((-.55, h), (.55, h), (.45, h+.16), (-.45, h+.16))] for t, h in ((.3, 4.72), (.66, 3.26), (.88, 2.15))], 'rubber'), .04, 1))
    P.append(bevel(cyl('hub', (0, .3, 1.6), Z, 2.75, 4.4, 36, 'frame', 2.1), .25, 3)); P.append(bevel(cyl('sleeve', (0, .3, 5.9), Z, 1.75, 3.6, 32, 'dark', 1.6), .12, 2)); P.append(bevel(cyl('piston', (0, .3, 9), Z, 1.05, 4, 32, 'steel'), .05, 1)); P += [bevel(cyl('collar', (0, .3, z), Z, 1.98, .35, 32, 'steel'), .08, 1) for z in (6.4, 9.2)]
    # tilt mechanism, lever and knob under the seat
    P.append(bevel(plate('mech', [(-4.4, 12.6), (-3.8, 11.6), (3, 11.0), (8.6, 12.0), (10.6, 14), (10.4, 15.6), (-4.4, 14.6)], -2.7, 2.7, 'dark'), .3, 3, 24)); P.append(bevel(cyl('pivot', (-3.3, 5.4, 13.1), X, 1.15, 6.6, 28, 'steel'), .1, 2)); P.append(bevel(cyl('knob', (3.2, 5.4, 13.1), X, 1.5, 1.3, 12, 'rubber'), .2, 2))
    P.append(hose('lever', [(2.5, -1.4, 13), (6, -1.8, 12.8), (9.4, -2.2, 12.9)], .28, 'steel', 12, 6)); P.append(bevel(cyl('grip', (8.6, -2.1, 12.87), (1, -.12, .03), .5, 2.7, 20, 'rubber', .42), .12, 2))
    P.append(bevel(loft('pan', [[(x, y, z+(.12*max(0, -y-6))*-1) for x, y in rr(-a, -b-.6, a, b-1.0, 4.5, 8)] for z, a, b in ((14.0, 7.5, 9.2), (15.0, 9.6, 11.4), (15.4, 9.6, 11.4))], 'dark'), .15, 2, 40))
    tilt = Matrix.Translation((0, -.9, 16.9)) @ Matrix.Rotation(math.radians(5), 4, 'X'); P += pad('seat', 0, 0, 0, (12.35, 13.3, 2.9), 2.5, tilt, bulge=.7)
    # the spine that carries the back rest
    side = [(9.4, 13.4), (12.2, 14.2), (14.6, 17.4), (15.0, 24), (14.7, 32), (13.4, 38.5), (11.2, 39.5), (11.2, 36), (12.4, 31.4), (12.8, 24.4), (12.2, 18.8), (10.4, 16.4), (8.6, 15.6)]
    sp = plate('spine', side, -2.35, 2.35, 'frame'); cut(sp, *[loft('c', [[(x, y, z) for x, z in rr(-1.15, z0, 1.15, z1, .5)] for y in (14.55 if z0 > 18 else 14.2, 20)], 'dark') for z0, z1 in ((19, 24.6), (25.8, 31.4))]); P.append(bevel(sp, .4, 3, 24))
    P += [bolt((x, 15.0-.02*k, 17.9+15.2*k), (0, 1, .02), .42, .2, kind='sock') for x in (-1.5, 1.5) for k in (0, 1)]; P.append(bevel(cyl('slide', (-3.1, 13.2, 33.6), X, .9, 6.2, 28, 'dark'), .15, 2)); P += [bevel(cyl('turn', (s*3.0, 13.2, 33.6), X, 1.35, s*1.1, 10, 'rubber'), .18, 2) for s in (-1, 1)]
    back = Matrix.Translation((0, 8.6, 37.1)) @ Matrix.Rotation(math.radians(84), 4, 'X'); shell = Matrix.Translation((0, 10.0, 37.1)) @ Matrix.Rotation(math.radians(84), 4, 'X')
    P += pad('rest', 0, 0, 0, (9.6, 6.85, 2.6), 2.4, back, bulge=.75); P += moved([bevel(loft('shell', [[(x*k, y*k, z) for x, y in rr(-8.9, -6.2, 8.9, 6.2, 4, 8)] for k, z in ((.72, -1.5), (.95, -.9), (1, 0))], 'lamp'), .18, 2, 40)], shell)
    return join('chair2', P)
