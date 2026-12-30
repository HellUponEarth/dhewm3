# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Litter of offices and canteens: burger and its box, a crushed can, loose sheets, an open binder, two boxes, a small computer."""
from benchtop import *
import goods, small, depot

# --- burger box: a folded shell of thin card ---------------------------------------------------------------------------------------
def shell_half(up, dy=0, turn=False, mat='paint'):
    """tray of card, 7 wide at its floor, 8 at the rim, 2.2 high; the lid is the same upside down"""
    ring = lambda w, z, r: [(x, y+dy, z) for x, y in rr(-w, -w, w, w, r, 5)]; R = [ring(3.35, .02, .45), ring(3.5, .1, .5), ring(3.95, 2.02, .55), ring(4.12, 2.08, .6), ring(4.12, 2.2, .6), ring(3.86, 2.2, .5), ring(3.42, .24, .42), ring(3.3, .16, .4)]
    o = loft('half', R, mat); o = bevel(o, .02, 1, 35)
    if up: o = moved([o], Matrix.Translation((0, 0, 4.42)) @ Matrix.Rotation(math.pi, 4, 'X'))[0]
    return o
def burger_box_closed():
    P = [shell_half(False, mat='frame'), shell_half(True)]; P += [B(-1.5, -4.32, 1.75, 1.5, -4.0, 2.75, 'paint', .06), B(-1.2, 4.0, 1.9, 1.2, 4.2, 2.5, 'frame', .05)]
    P += [H(rr(-2.9, -2.9, 2.9, 2.9, .5, 5), 4.36, 4.45, 'paint', .03), lathe([(.01, 0), (2.7, 0), (2.7, .03), (2.6, .06), (.01, .06)], (0, 0, 4.42), Z, 'lamp', .01, 72)]
    return join('burgerboxclose', flat(P))
def burger_box_open():
    P = [shell_half(False, mat='frame'), shell_half(False, 8.1, mat='paint'), B(-3.4, 3.95, 2.06, 3.4, 4.2, 2.16, 'frame', .02), B(-1.4, 12.0, 1.9, 1.4, 12.5, 2.16, 'paint', .04)]
    P += [leaf_of(lambda u, v: (u*5.6-2.8+.2*math.sin(v*5), -2.7+v*5.2+.3*math.sin(u*6), .46+.2*math.sin(u*10+v*4)*math.sin(v*9+u*4)+.9*max(0, abs(u*2-1)-.6)**1.5), 26, 26, mat='lamp')]
    return join('burgerboxopen', flat(P))
def box_print(v, P, pc):
    """a star on the lid, a check list and a warning on the sides"""
    x, y, z = P.T; r = np.hypot(x, y); a = np.arctan2(y, x); top = z > 4.4; pc = pc.copy(); star = r < 1.25/(1.45+np.cos(5*(a-math.pi/2)))**.9*1.05
    pc[top & (((r > 2.25) & (r < 2.45)) | ((r > 1.5) & (r < 1.62)))] = (.36, .03, .02); pc[top & star] = (.62, .36, .05); pc[top & star & (r < .35)] = (.05, .12, .35)
    s = (y > 3.4) & (z < 2) & (z > .2); row = np.floor((1.75-z)/.3); f = np.modf((1.75-z)/.3)[0]; w = np.modf(np.abs(np.sin(np.floor((9-x)*4)*12.9+row*78.2)*43758.5))[0]
    ink = s & (row >= 1) & (row < 5) & (f > .25) & (f < .75) & (((x < 1.7) & (x > -1.2+.3*row) & (w > .25)) | ((np.abs(x-2.2) < .14) & ((np.abs(x-2.2) > .08) | (np.abs(f-.5) > .16)))); pc[ink] = (.03, .03, .03); return pc
BBOXC = [((-4.1, -4.1, 0), (4.1, 4.1, 4.5))]; BBOXO = [((-4.1, -4.1, 0), (4.1, 12.2, 2.2))]

# --- burger with three bites out of its +y side ------------------------------------------------------------------------------------
BITES = ((1.2, 3.1, 1.55), (3.0, 1.0, 1.5), (-.9, 4.1, 1.35))
def layer(name, prof, r0, wob, mat, n=120, wave=0):
    """slab with an uneven rim, bitten: prof = (part of the radius, height); each layer's bite is a little different, as teeth leave it"""
    R = lambda a: r0+wob*(math.sin(a*3+wob*40)+.6*math.sin(a*7+wob*90))
    o = loft(name, [[(k*R(a)*math.cos(a), k*R(a)*math.sin(a), z+wave*math.sin(a*11)*(k > .8)) for a in round_(n)] for k, z in prof], mat); q = random.Random(name)
    for x, y, r in BITES:
        p = [q.uniform(0, 6.28) for _ in range(3)]; j = q.uniform(-.09, .09)
        o = cut(o, loft('teeth', [[(x+(r+j+.05*math.sin(a*9+p[0]+z)+.025*math.sin(a*23+p[1]+z*3))*math.cos(a), y+(r+j+.05*math.sin(a*9+p[0]+z)+.025*math.sin(a*23+p[1]+z*3))*math.sin(a), z) for a in round_(72)] for z in np.linspace(-.6, 4.7, 9)], mat))
    return moved([o], Matrix.Translation((-.45, 0, 0)))[0]
def burger():
    P = [layer('bottom', [(.02, .02), (.9, .02), (.97, .15), (1, .5), (.99, .85), (.96, .98), (.02, 1)], 3.05, .012, 'paint'), layer('meat', [(.02, .96), (.96, .98), (1, 1.15), (1.01, 1.5), (1, 1.75), (.95, 1.88), (.02, 1.9)], 3.12, .05, 'frame'), layer('cheese', [(.02, 1.84), (1, 1.84), (1.02, 1.9), (1, 1.98), (.02, 2)], 3.2, .09, 'accent', wave=.09)]
    P += [layer('tomato', [(.02, 1.96), (.96, 1.98), (.99, 2.1), (.96, 2.22), (.02, 2.24)], 2.95, .03, 'rubber'), layer('salad', [(.02, 2.18), (.8, 2.2), (.95, 2.24), (1.05, 2.2), (1.05, 2.27), (.9, 2.36), (.02, 2.36)], 3.15, .14, 'lamp', wave=.12)]
    P += [layer('top', [(.02, 2.34), (.94, 2.34), (.99, 2.44), (1, 2.62), (.96, 3.0), (.86, 3.4), (.68, 3.72), (.42, 3.92), (.2, 3.98), (.02, 4)], 3.08, .012, 'paint')]
    r = random.Random(4)
    for _ in range(46):   # sesame, only where the bun is left
        a, k = r.uniform(0, 6.28), r.uniform(.08, .84); R = 3.08; x, y = k*R*math.cos(a), k*R*math.sin(a)
        if any(math.hypot(x-u, y-w) < e+.2 for u, w, e in BITES): continue
        z = float(np.interp(k, [0, .2, .42, .68, .86], [4, 3.98, 3.92, 3.72, 3.4])); t = r.uniform(0, 3.1)
        P.append(loft('seed', [[(x-.45+(e*.13*math.cos(b))*math.cos(t)-(e*.08*math.sin(b))*math.sin(t), y+(e*.13*math.cos(b))*math.sin(t)+(e*.08*math.sin(b))*math.cos(t), z+h) for b in round_(8)] for e, h in ((.7, -.06), (1, .0), (.6, .05))], 'dark'))
    return join('burgereat', flat(P))
def burger_print(v, P, pc):
    """bitten bread is pale and porous, the crust brown on top"""
    x, y, z = P.T; X = x+.45; pc = pc.copy(); bite = np.zeros(len(P), bool)
    for bx, by, R in BITES: bite |= np.abs(np.hypot(X-bx, y-by)-R) < .19
    bread = ((z < .97) | (z > 2.36)) & bite; n = .5+.5*np.sin(x*31+np.sin(y*23)*2)*np.sin(z*37+np.sin(x*19)*2); pc[bread] = (np.array([.62, .5, .3], 'f4')*(.72+.28*n[:, None]))[bread]
    crust = ~bite & (z > 2.5); pc[crust] = pc[crust]*(1.15-.4*np.clip((z[crust]-2.5)/1.5, 0, 1))[:, None]; return pc
BURGER = [((-3.5, -3.1, 0), (2.7, 2.6, 4))]

# --- crushed can -------------------------------------------------------------------------------------------------------------------
def can_crushed():
    """the drink can of the vending machine, kicked in at half height"""
    o = small.can(); bm = bmesh.new(); bm.from_mesh(o.data)
    bmesh.ops.subdivide_edges(bm, edges=[e for e in bm.edges if abs(e.verts[0].co.z-e.verts[1].co.z) > 1.5], cuts=36); bm.to_mesh(o.data); bm.free()
    for p in o.data.vertices:
        x, y, z = p.co; t = max(0, min(1, (z-2.1)/1.7)); s = t*t*(3-2*t); a = -.60*s; pinch = math.exp(-((z-2.95)/.62)**2); side = max(0, -x/1.9)
        x += pinch*(1.55*side**1.4+.16*math.sin(y*4.3+z*3)); y *= 1+.14*pinch; x += .10*math.exp(-((z-4.2)/.7)**2)*math.sin(y*3+1); q = z-2.9
        if s > 0: x, z = x*math.cos(a)+q*math.sin(a), 2.9+q*math.cos(a)-x*math.sin(a)*(1 if q > 0 else s)
        wr = .05*math.sin(math.atan2(y, x)*9+z*5)*math.exp(-((p.co.z-3)/1.2)**2); p.co = (x*(1+wr), y*(1+wr), z)
    lo = min(v.co.z for v in o.data.vertices)
    for p in o.data.vertices: p.co.z -= lo
    return join('cola2', [o])
CAN2 = [((-3, -1.8, 0), (1.9, 1.8, 6.6))]

# --- loose sheets of paper ---------------------------------------------------------------------------------------------------------
O2, U2, V2 = Vector((-.9, -8.95, 0)), Vector((9.3, 5.5, 0)).normalized(), Vector((-5.5, 9.3, 0)).normalized(); FOLD, RF, AF = .3, 1.1, math.radians(57)
def drape(a, b):
    """paper lying on a desk whose edge runs along y = .3; the rest hangs down"""
    p = O2+U2*a+V2*b; d = p.y-FOLD
    if d <= 0: y, z = p.y, .24
    elif d < RF*AF: y, z = FOLD+RF*math.sin(d/RF), .24-RF*(1-math.cos(d/RF))
    else: e = d-RF*AF; y, z = FOLD+RF*math.sin(AF)+e*math.cos(AF), .24-RF*(1-math.cos(AF))-e*math.sin(AF)
    return (p.x, y, z+.05*math.sin(a*.7)*math.sin(b*.5+1)*(d <= 0)+(.06*math.sin(a*.9+b*.3) if d > 1 else 0))
def leaf_of(f, nu, nv, t=.018, mat='paint'):
    bm = bmesh.new(); G = [[[bm.verts.new(tuple(Vector(f(i/nu, j/nv))+Vector((0, 0, s*t)))) for j in range(nv+1)] for i in range(nu+1)] for s in (-1, 1)]; q = lambda g, i, j: (g[i][j], g[i+1][j], g[i+1][j+1], g[i][j+1])
    for i in range(nu):
        for j in range(nv): bm.faces.new(q(G[1], i, j)); bm.faces.new(q(G[0], i, j)[::-1])
    rim = [(i, 0) for i in range(nu)]+[(nu, j) for j in range(nv)]+[(i, nv) for i in range(nu, 0, -1)]+[(0, j) for j in range(nv, 0, -1)]
    for (a, b), (c, d) in zip(rim, rim[1:]+rim[:1]): bm.faces.new((G[0][a][b], G[0][c][d], G[1][c][d], G[1][a][b]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces); return obj('leaf', bm, mat)
def sheet_hanging(): return join('paper2', [leaf_of(lambda u, v: drape(u*10.8, v*14), 30, 64)])
def sheet_lying():
    f = lambda u, v: ((u*2-1)*5.4, (v*2-1)*6.9, .24+.95*max(0, (u*1.1+v-1.35)/.75)**1.8+.035*math.sin(u*7)*math.sin(v*6+1))
    return join('paper3', [leaf_of(f, 36, 44)])
def typed(pc, a, b, on, W, H_, seed, head=True):
    """lines of type on a sheet W x H_ (a to the right, b up), some rows left out, last rows of a paragraph short"""
    row = np.floor((H_-1.1-b)/.27); f = np.modf((H_-1.1-b)/.27)[0]; n = lambda q: np.modf(np.abs(np.sin(q)*43758.5453))[0]; word = n(np.floor((a+row*2.3+seed)*3.7)*12.9898+row*78.233); gap = (n(row*3.7+seed) < .16) | (row < 3 if head else row < 0)
    end = W-1+(n((row+1)*3.7+seed) < .16)*-W*.35; ink = on & (b > 1) & (f > .28) & (f < .7) & ~gap & (word > .2) & (a > 1) & (a < end) & (np.modf(np.abs(a)*11.7+row*.37)[0] > .25)
    if head: ink |= on & (b > H_-1.35) & (b < H_-1) & (a > 1) & (a < W*.5) & (np.modf(np.abs(a)*2.9)[0] > .2)
    pc = pc.copy(); pc[ink] = (.045, .045, .05); return pc
def hanging_print(v, P, pc):
    x, y, z = P.T; d = np.zeros(len(P)); e0 = FOLD+RF*math.sin(AF); z0 = .24-RF*(1-math.cos(AF)); ang = np.clip(np.arctan2(y-FOLD, z-(.24-RF)), 0, AF); d = np.where(y <= FOLD, y-FOLD, np.where(y < e0, ang*RF, RF*AF+np.hypot(y-e0, z-z0)))
    X, Y = x-O2.x, d+FOLD-O2.y; a, b = X*U2.x+Y*U2.y, X*V2.x+Y*V2.y; return typed(pc, a, b, np.ones(len(P), bool), 10.8, 14, 3)
def lying_print(v, P, pc): x, y, z = P.T; return typed(pc, x+5.4, y+6.9, np.ones(len(P), bool), 10.8, 13.8, 8)
PAP2 = [((-8, -9, .1), (8.4, .4, .4))]; PAP3 = [((-5.4, -6.9, .1), (5.4, 6.9, .4))]

def paper_wad():
    """sheet crumpled to a ball: flat facets, sharp ridges"""
    r = random.Random(12); bm = bmesh.new(); bmesh.ops.create_icosphere(bm, subdivisions=6, radius=1); C = [(Vector([r.gauss(0, 1) for _ in range(3)]).normalized(), r.uniform(.80, 1.0)) for _ in range(46)]
    for v in bm.verts:
        d = v.co.normalized(); D = sorted((k/max(.05, d.dot(c)), i) for i, (c, k) in enumerate(C) if d.dot(c) > .05); f = min(1.12, D[0][0]); f -= 1.1*max(0, .07-(D[1][0]-D[0][0]))*(1 if (D[0][1]+D[1][1]) % 3 else -.35); v.co = (d.x*f*2.55, d.y*f*2.7, d.z*f*1.6)
    lo = min(v.co.z for v in bm.verts)
    for v in bm.verts: v.co.z -= lo
    return join('paperwad1', [obj('wad', bm, 'paint')])
WAD = [((-2.4, -2.5, 0), (2.4, 2.5, 3.1))]

# --- binder standing half open -----------------------------------------------------------------------------------------------------
def binder_up():
    """the left cover leans back at x = -5, the right one lies on the table"""
    def slab(top, bot, w, mat, e=.03): return bevel(loft('pages', [[(x, y, z) for x, z in list(top)+list(bot)[::-1]] for y in (-w, w)], mat), e, 1, 30)
    S = lambda pts, n=14: [tuple(Vector(p)[i] for i in (0, 2)) for p in depot.smooth([(x, 0, z) for x, z in pts], n)]
    P = [F(ccw([(-2.75, .62), (-2.45, .72), (-5.05, 12.5), (-5.4, 12.42)]), -7.5, 7.5, 'paint', .06, 2), F(ccw([(-2.75, .5), (2.8, .2), (2.8, .45), (-2.6, .82)]), -7.5, 7.5, 'paint', .06, 2), B(2.75, -7.5, .2, 14.6, 7.5, .45, 'paint', .06, 2)]
    for k in range(6):
        j = (.06, -.04, .09, 0, -.07, .03)[k]; a, b = k/6, (k+.86)/6
        t = lambda f: S([(.45, .72+1.75*f), (2, .6+1.55*f), (4.1, .55+1.05*f), (7.5, .52+.85*f), (11.1+j, .5+.8*f)]); P.append(slab(t(b), t(a), 6.98-abs(j)*.6, 'lamp'))
        u = lambda f: S([(-2.35+1.75*f, 1.0-.2*f), (-2.55+1.3*f, 2.4), (-2.95+.85*f, 4.4), (-3.7+.72*f, 7), (-4.35+.62*f, 9.6+j)]); P.append(slab(u(b), u(a), 6.98-abs(j)*.6, 'lamp'))
    P += [bent('ring', [(-1.2, y, .7), (-1.35, y, 2.4), (-.95, y, 3.35), (.6, y, 3.25), (1.1, y, 2.4), (.95, y, .5)], .14, .5, 'steel', 12, 5) for y in (-4.95, 5.2)]+[F(ccw([(-1.3, .55), (1.1, .42), (1.1, .68), (-1.3, .85)]), -6.4, 6.4, 'steel', .08, 2)]
    P += [B(11, y, h, 11.65, y+1.7, h+.05, m, .01, 1) for y, h, m in ((-5.8, .8, 'accent'), (-2.4, .92, 'frame'), (3, 1.08, 'accent'))]+moved([B(-.05, .8, 0, .05, 2.6, .65, 'frame', .01, 1)], Matrix.Translation((-4.05, 0, 9.4)))
    return join('binder4', flat(P))
def up_print(v, P, pc):
    """page on the table: type; standing page: a photograph above more type"""
    x, y, z = P.T; r = (x > .6) & (x < 11) & (np.abs(y) < 6.9) & (z > .52+np.interp(x, [.5, 2, 4.1, 7.5, 11.1], [1.75, 1.55, 1.05, .88, .8])-.1); pc = typed(pc, y+7, 11.1-x, r, 14, 10.4, 5, False)
    edge = np.interp(z, [.8, 2.4, 4.4, 7, 9.6], [-.6, -1.25, -2.1, -2.98, -3.73]); l = (z > 1.6) & (z < 9.5) & (np.abs(y) < 6.9) & (np.abs(x-edge) < .16); pc = typed(pc, y+7, z-.6, l & ((z < 5.2) | (y > .4)), 14, 9.2, 11, False)
    ph = l & (z > 5.5) & (z < 8.8) & (y > -6) & (y < -.2); pc[ph] = ((.05+.25*np.abs(np.sin(y*3.1+np.sin(z*2.7)*1.4)*np.cos(z*3.3+np.sin(y*4))))[:, None]*np.array([1, .95, .8], 'f4'))[ph]; return pc
BIND4 = [((-2.8, -7.5, .2), (14.6, 7.5, 2.5)), ((-5.4, -7.5, .6), (-1, 7.5, 12.5))]

# --- small office computer ---------------------------------------------------------------------------------------------------------
def small_pc():
    """12 x 24 x 22: arched body, lens in its nose, carrying hump with a cable on top"""
    def arch(y, w, h, k=1.0, z0=.7): return [(x, y, z0+(z-z0)*1.0) for x, z in ccw([(-w, z0+.25), (-w+.3, z0), (w-.3, z0), (w, z0+.25)]+[(w*(abs(math.cos(a))**.62)*(1 if math.cos(a) > 0 else -1), z0+(h-z0)*.62+(h-z0)*.38*abs(math.sin(a))**.8) for a in np.linspace(0, math.pi, 25)])]
    P = [bevel(loft('body', [arch(-10.2, 2.7, 15.8), arch(-9.7, 3.6, 16.8), arch(-7, 5.5, 18.4), arch(-6, 5.75, 18.65), arch(11.4, 5.9, 18.5), arch(12.2, 5.7, 18.3), arch(12.6, 5.3, 17.8)], 'paint'), .08, 2, 28)]
    P += [bevel(loft('band', [arch(y, w, h) for y, w, h in ((-6.4, 5.6, 18.6), (-6.3, 5.95, 18.9), (-5.2, 5.98, 18.92), (-5.1, 5.7, 18.65))], 'frame'), .05, 2, 28), bevel(loft('band', [arch(y, w, h) for y, w, h in ((10.2, 5.7, 18.4), (10.3, 6, 18.8), (11.2, 6, 18.8), (11.3, 5.7, 18.4))], 'frame'), .05, 2, 28)]
    for s in (-1, 1):
        x = lambda a, b: sorted((s*a, s*b)); P += [W(rr(-3.8, 2.2, 9, 12, 1.2), *x(5.6, 6.08), 'paint', .15), W(rr(-3, 3, 8.2, 11.2, .8), *x(5.98, 6.2), 'frame', .06)]+[W(rr(-2.2+k*1.1, 3.8, -1.7+k*1.1, 10.4, .24), *x(6.1, 6.32), 'dark', .06) for k in range(9)]+[bolt((s*6.08, y, z), (s, 0, 0), .28, .16, 'steel', 'socket') for y in (-3.3, 8.5) for z in (2.7, 11.5)]
    # nose: lens, drive slot, buttons
    P += [F(ccw([(-3, 1.6), (3, 1.6), (3.3, 11.4), (2.2, 12), (-2.2, 12), (-3.3, 11.4)]), -11, -9, 'dark', .3), lathe([(.01, 0), (2.3, 0), (2.3, 1.2), (2, 1.6), (1.6, 1.6), (1.5, 1.1), (.01, 1.1)], (0, -9.6, 14), (0, -1, .12), 'frame', .1, 56), lathe([(.01, 1), (1.45, 1), (1.1, 1.35), (.6, 1.5), (.01, 1.55)], (0, -9.6, 14), (0, -1, .12), 'screen', .02, 48)]
    P += [F(rr(-2.3, 8.6, 2.3, 10.6, .3), -11.2, -10.8, 'frame', .08), F(rr(-1.8, 9.4, 1.8, 9.75, .1), -11.3, -11, 'dark', .04), F(rr(-2, 4.6, 2, 6.8, .9), -11.25, -10.8, 'frame', .1), F(rr(-1.4, 5.2, 1.4, 6.2, .45), -11.35, -11, 'dark', .06)]+[disc((x, -10.95, 3), (0, -1, 0), .42, .28, m, .06, 24) for x, m in ((-1.2, 'accent'), (0, 'frame'), (1.2, 'lamp'))]
    # hump and cable
    hump = lambda y, w, z0, z1: [(x, y, z) for x, z in ccw([(-w, z0), (w, z0), (w*.96, z0+(z1-z0)*.5), (w*.7, z1-.3), (w*.3, z1), (-w*.3, z1), (-w*.7, z1-.3), (-w*.96, z0+(z1-z0)*.5)])]
    P += [bevel(loft('hump', [hump(-8.6, 1.2, 17, 18.9), hump(-7.6, 1.9, 17.4, 20.4), hump(-6.6, 2.4, 17.8, 22), hump(2.4, 2.4, 17.8, 22), hump(3.4, 1.9, 17.8, 21.2), hump(4, 1.4, 17.8, 19.4)], 'frame'), .18, 3, 22)]+[H(rr(-1.2, y, 1.2, y+.4, .15), 21.8, 22.15, 'dark', .06) for y in np.arange(-5.4, 1.6, .9)]
    P += [sweep(smooth([(0, 3.4, 19.4), (0, 6, 19.5), (0, 8.4, 19.2), (0, 9.9, 18.3)], 24), .5, 'rubber', n=16)]+[H(rr(x-1.1, y-1.1, x+1.1, y+1.1, .4), .25, .9, 'rubber', .1) for x in (-3.6, 3.6) for y in (-4, 9.4)]
    P += [F(rr(-4, 2, 4, 7, .4), 12.4, 12.85, 'frame', .1)]+[F(rr(-3.2+k*1.7, 2.9, -2+k*1.7, 4.4, .15), 12.7, 13, 'dark', .06) for k in range(4)]+[disc((x, 12.75, 5.7), OY, .35, .25, 'steel', .05, 20) for x in (-2.4, 0, 2.4)]+[F(rr(-3.6, 9, 3.6, 14.6, 1), 12.4, 12.8, 'frame', .1)]+[F(rr(-3, 9.6+k*.9, 3, 10+k*.9, .18), 12.65, 12.95, 'dark', .05) for k in range(5)]
    return join('pc1', flat(P))
SMALLPC = [((-5.9, -11, .5), (5.9, 12.7, 22.1))]

# --- boxes: archive box with a lid, washing powder ---------------------------------------------------------------------------------
def box_archive(): return join('archive', moved(flat(goods.paper_box(.8, 22.6, 16, 11.6, 17.1, 12.5, 18.2, 9)), Matrix.Translation((-.3, 0, 0))))
def box_soap(): return join('soap', flat(goods.carton(10.1, 4.7, -.1, 4.8, 10, 0, 'x')))
AR, SO = (12.6, 18.25, .7, 22.7), (10.2, 4.8, -.1, 4.9); SB4, SB8 = goods.flat_top(AR), goods.flat_top(SO)
