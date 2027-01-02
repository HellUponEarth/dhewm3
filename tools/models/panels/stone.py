# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Brick and block walls. They are not put together from parts like the metal ones: a height map is carved by rules, the
mesh follows it as closely as its triangle budget allows, and the normal map holds the rest.

Everything repeats at the picture's edges, so the walls run on from one copy to the next without a seam. No game data is read.
"""
import os
import numpy as np
from scipy.ndimage import gaussian_filter, map_coordinates, maximum_filter
from scipy.spatial import Delaunay
from PIL import Image
from skin import lin, ss, srgb

DEEP = 1.35   # joints lie this far behind the faces, in game units

def grid(size, res):
    """points of the picture: y to the right, z up, both in game units; the first row is the top"""
    w, h = size; n = res*h//w; return np.meshgrid((np.arange(res)+.5)*w/res, h-(np.arange(n)+.5)*h/n)

def noise(size, shape, cell, seed, octaves=4, gain=.5):
    """soft noise that repeats, 0..1 with its middle at .5; cell = width and height of its largest spots in game units"""
    rng = np.random.default_rng(seed); r = 0; a = 1; s = 0; cell = np.broadcast_to(cell, 2).astype(float)
    for k in range(octaves):
        ny, nx = max(2, round(size[1]/cell[1]*2**k)), max(2, round(size[0]/cell[0]*2**k))
        if max(ny/shape[0], nx/shape[1]) > .6: break
        v, u = np.meshgrid((np.arange(shape[0])+.5)*ny/shape[0], (np.arange(shape[1])+.5)*nx/shape[1], indexing='ij')
        r = r+a*map_coordinates(rng.random((ny, nx)), (v, u), order=1 if k > 4 else 3, mode='grid-wrap'); s += a; a *= gain
    return (r/s).astype('f4')

def blocks(size, Y, Z, rows, columns, shift):
    """for every point: distance to the nearest joint, the number of its block, and its place inside the block (-1..1)"""
    w, h = size; bh = h/rows; bw = w/columns; r = np.floor((h-Z)/bh).astype(int) % rows; x = (Y-np.asarray(shift)[r]*w) % w
    c = np.floor(x/bw).astype(int); u = x/bw-c; v = (h-Z)/bh % 1
    return np.minimum(np.minimum(u, 1-u)*bw, np.minimum(v, 1-v)*bh), r*columns+c, u*2-1, 1-v*2

def paving(size, Y, Z, count, seed):
    """the same as blocks() for flagstones without rows: every point belongs to the nearest of some scattered middles"""
    w, h = size; rng = np.random.default_rng(seed+500); n = int(np.sqrt(count)); g = np.stack(np.meshgrid(np.arange(n), np.arange(n)), -1).reshape(-1, 2)
    p = (g+.5+rng.uniform(-.42, .42, g.shape))*(w/n, h/n); near = np.full(Y.shape, 1e9, 'f4'); second = near.copy(); num = np.zeros(Y.shape, int); at = np.zeros(Y.shape+(2,), 'f4'); other = at.copy()
    for k, (y, z) in enumerate(p):
        for a in (-w, 0, w):
            for b in (-h, 0, h):
                q = np.stack((Y-y-a, Z-z-b), -1).astype('f4'); e = np.hypot(q[..., 0], q[..., 1]); first = e < near; mid = ~first & (e < second)
                other = np.where(first[..., None], at, np.where(mid[..., None], q, other)); second = np.where(first, near, np.where(mid, e, second)); num = np.where(first, k, num); at = np.where(first[..., None], q, at); near = np.where(first, e, near)
    gap = np.hypot(*np.moveaxis(at-other, -1, 0)); d = (second**2-near**2)/np.maximum(2*gap, 1e-3)   # distance to the line between the two nearest middles
    return d, num, np.clip(at[..., 0]*2*n/w, -1, 1), np.clip(at[..., 1]*2*n/h, -1, 1)

def slabs(size, Y, Z, plan, columns, rows):
    """the same as blocks() for a drawn plan of rectangles (x0, y0, x1, y1), y down as in a drawing; they may run over the picture's edges.
    The place inside a slab grows only near its sides, over half a block of a picture with so many columns and rows"""
    w, h = size; D = h-Z; d = np.full(Y.shape, -1e9, 'f4'); num = np.zeros(Y.shape, int); u = np.zeros(Y.shape, 'f4'); v = u.copy()
    for k, (x0, y0, x1, y1) in enumerate(plan):
        for a in (-w, 0, w):
            for b in (-h, 0, h):
                l, r, t, f = Y-x0-a, x1+a-Y, D-y0-b, y1+b-D; e = np.minimum(np.minimum(l, r), np.minimum(t, f)); m = e > d
                d = np.where(m, e, d); num = np.where(m, k, num); side = lambda p, q, n: np.where(p < q, -1, 1)*np.clip(1-np.minimum(p, q)*2*n, 0, 1); u = np.where(m, side(l, r, columns/w), u); v = np.where(m, side(f, t, rows/h), v)
    return np.maximum(d, 0), num, u, v

def skeleton(Y, Z, y, z):
    """height of half a body set into the wall at y, z: skull, spine and ribs; 0 where there is none"""
    u, v = Y-y, Z-z; H = np.zeros(Y.shape, 'f4'); ball = lambda a, b, ra, rb, t: t*np.sqrt(np.clip(1-((u-a)/ra)**2-((v-b)/rb)**2, 0, 1))
    def bone(pts, wide, tall):   # a round bar along points, thinner at its end
        n = len(pts)-1; out = np.zeros(Y.shape, 'f4')
        for k in range(n):
            (ax, az), (bx, bz) = pts[k], pts[k+1]; e = (bx-ax, bz-az); t = np.clip(((u-ax)*e[0]+(v-az)*e[1])/(e[0]**2+e[1]**2), 0, 1); w = wide*(1-.45*(k+t)/n)
            out = np.maximum(out, tall*np.sqrt(np.clip(1-((u-ax-t*e[0])**2+(v-az-t*e[1])**2)/w**2, 0, 1)))
        return out
    spine = [(8-24*t, 2-9*t+3*np.sin(t*3)) for t in np.linspace(0, 1, 9)]
    for a, b in spine: H = np.maximum(H, ball(a, b, 1.5, 1.25, .75))
    for k, (a, b) in enumerate(spine[1:7]):
        for m in (1, -1): L = 8.5-abs(k-2)*1.1; H = np.maximum(H, bone([(a-3.2*np.sin(t*2.2), b+m*L*np.sin(t*1.35)) for t in np.linspace(0, 1, 7)], .85, .62))
    H = np.maximum(H, bone([(9, 2), (13, 7), (6, 11.5)], 1.2, .7)); H = np.maximum(H, bone([(9, 2), (11, -5), (19, -9)], 1.2, .7))
    H = np.maximum(H, np.maximum(ball(15.5, 5.5, 4.6, 4.9, 1.25), ball(17, 1.2, 2.9, 3.0, 1.0)))   # skull and jaw
    for a, b, q in ((14.6, 4.2, 1.25), (18.3, 4.6, 1.15), (16.7, 2.0, .6)): H = H-.95*ss(q, q*.55, np.hypot(u-a, v-b))
    return H

def veins(S, size, n, seed):
    """n cracks that wander, fork and run out, 0-1; the picture still tiles"""
    from PIL import Image, ImageDraw
    k = 2; h, w = S; s = k*w/size[0]; im = Image.new('L', (w*k, h*k)); g = ImageDraw.Draw(im); rng = np.random.default_rng(seed+7)
    def run(x, y, a, left, wide):
        lean = 0
        while left > 0:
            step = rng.uniform(.5, 1.8); lean = lean*.7+rng.normal(0, .28); b = a+lean+rng.normal(0, .35); q = (x+step*np.cos(b), y+step*np.sin(b)); t = max(1, round(wide*s*min(1, left/14)*rng.uniform(.6, 1.2)))
            for i in (-w*k, 0, w*k):
                for j in (-h*k, 0, h*k): g.line((x*s+i, y*s+j, q[0]*s+i, q[1]*s+j), fill=255, width=t)
            x, y = q; left -= step
            if left > 8 and rng.random() < .045: run(x, y, a+rng.choice((-1, 1))*rng.uniform(.5, 1.1), left*rng.uniform(.3, .7), wide*.7)
    for _ in range(n): run(rng.uniform(0, size[0]), rng.uniform(0, size[1]), rng.uniform(0, 6.28), rng.uniform(22, 58), rng.uniform(.16, .3))
    return gaussian_filter(np.asarray(im.resize((w, h), Image.BOX), 'f4')/255, .5, mode='wrap')

def carve(size, res, seed, rows, columns, shift, rough, chips, joint, crag=0.0, stud=0.0, body=None, flags=False, plan=None, cracks=0, pits=0.0, wander=0.0):
    """height map in game units, 0 = the wall's surface; and the maps the colours need"""
    Y, Z = grid(size, res); S = Y.shape; w, h = size; N = lambda cell, k, o=4, g=.5: noise(size, S, cell, seed*100+k, o, g)
    wob = (N(9, 1)-.5)*1.5*rough; warp = lambda a, k: (N(14, k)-.5)*rough*1.2
    y, z = (Y+warp(Y, 2)) % w, h-(h-Z+warp(Z, 3)) % h
    if wander: y, z = (y+(N(34, 21, 2)-.5)*wander) % w, h-(h-z+(N(34, 22, 2)-.5)*wander) % h   # stones nobody squared: their joints run crooked
    d, num, u, v = slabs(size, y, z, plan, columns, rows) if plan else paving(size, y, z, rows*columns, seed) if flags else blocks(size, y, z, rows, columns, shift); rng = np.random.default_rng(seed); count = len(plan) if plan else rows*columns
    pick = lambda lo, hi: rng.uniform(lo, hi, count)[num]
    face = pick(-.22, .12)*(.4+rough)+(pick(-.12, .12)*u+pick(-.1, .1)*v)*(.4+rough)   # no two blocks sit quite the same
    # broken places: they start at the edges, eat into the face in steps and leave a coarse surface
    big, mid, fine = N(22, 4, 5), N(6, 5, 5), N(1.6, 6, 4)
    near = ss(9, 0, d); amount = chips*pick(.55, 1.3); bite = np.clip((big-.5)*2.2+(mid-.5)*.9+near*.42*amount-.62+.22*amount+.10*rough, 0, .5)
    step = np.floor(bite*9+(mid-.5)*1.2)/9; broken = ss(.0, .05, bite); loss = np.where(bite > 0, .6*bite+.75*np.clip(step, 0, .5), 0)*1.9*(.35+rough)
    relief = (mid-.5)*.8+(fine-.5)*.34; pores = ss(.70, .82, N(.9, 7, 3))*.05
    # hairline cracks: where two soft fields are equal
    line = np.abs(N(30, 8, 5)-.5); crack = ss(.012, .0, line)*ss(.52, .66, N(26, 9, 2))*(pick(0, 1) > .45)   # not every block has them, and they end at its joints
    if cracks: crack = veins(S, size, cracks, seed)
    if pits: pores = pores+pits*ss(.60, .74, N(2.2, 17, 3))*ss(.42, .6, N(17, 18, 3))
    if crag:   # weathered faces: hollows and ridges at three sizes, with sharp crests
        ridge = lambda cell, k: 1-2*np.abs(N(cell, k, 4, .55)-.5)*2.2
        relief = relief+crag*((N(13, 12, 5, .6)-.5)*1.5+(ridge(7, 13)-.55)*.42+(ridge(2.2, 14)-.55)*.24); pores = pores+crag*ss(.55, .72, N(1.5, 15, 3))*.12*ss(.4, .6, big)
        broken = np.maximum(broken, crag*ss(.42, .62, N(18, 16, 4)))
    H = face-(.16+.3*rough)*ss(3.2, .3, d)**2-(.55*rough)*ss(5, 0, np.hypot(np.maximum(0, 5-np.minimum(1-np.abs(u), 1)*size[0]/columns/2), np.maximum(0, 5-(1-np.abs(v))*size[1]/rows/2))*-1+7)-loss*chips+relief*(broken*(.55*rough+.1)+.16*rough+.03)-pores-crack*.22
    edge = d+(mid-.5)*1.2*rough+(fine-.5)*.35; lip = ss(joint*.45, joint*1.25+.35, edge); mortar = -DEEP+(N(3, 10)-.5)*.5+(fine-.5)*.2
    H = mortar+(np.maximum(H, mortar+.05)-mortar)*lip
    if body: b = skeleton(Y, Z, *body); H = H-.55*ss(19, 11, np.hypot((Y-body[0])*.75, (Z-body[1])*1.45))*lip+b*(.9+.25*(fine-.5))
    iron = np.zeros(S, 'f4')
    if stud:   # an iron stud on a washer in the middle of every block
        e = np.hypot(u*w/columns/2, v*h/rows/2); iron = ss(stud+.06, stud-.06, e); H = H+(-.12+.17*ss(stud, stud-.18, e)+.42*np.sqrt(np.clip(1-(e/(stud*.62))**2, 0, 1))-H)*iron
    return dict(H=np.clip(H, -1.9, 1.0 if body else .45).astype('f4'), iron=iron, lip=lip, broken=broken*lip, crack=crack, num=num, big=big, mid=mid, fine=fine, d=d, Y=Y, Z=Z, N=N, rng=rng, count=count)

def rubble(size, res, seed, chunks, high=1.0):
    """same maps as carve(), for bare rock and rubble without joints: soft hills, sharp ridges and broken stones lying on them"""
    Y, Z = grid(size, res); S = Y.shape; w, h = size; N = lambda cell, k, o=4, g=.5: noise(size, S, cell, seed*100+k, o, g); rng = np.random.default_rng(seed)
    ridge = lambda cell, k: 1-2*np.abs(N(cell, k, 4, .55)-.5)*2.2; big, mid, fine = N(34, 4, 5), N(6, 5, 5), N(1.6, 6, 4)
    H = -.75+high*((N(44, 1, 3)-.5)*3.0+(ridge(23, 2)-.55)*.6+(N(9, 3, 5, .6)-.5)*1.0+(N(3, 7, 4)-.5)*.3)+(fine-.5)*.14; num = np.zeros(S, int); edge = np.zeros(S, 'f4')
    for k in range(chunks):
        cy, cz, r = rng.uniform(0, w), rng.uniform(0, h), 1.2+6.5*rng.random()**2.6; a, b = (Y-cy+w/2) % w-w/2, (Z-cz+h/2) % h-h/2; n = rng.integers(5, 9); squash = rng.uniform(.62, 1); turn = rng.uniform(0, 3.1); a, b = (a*np.cos(turn)+b*np.sin(turn))/squash, b*np.cos(turn)-a*np.sin(turn); t = np.sort(rng.uniform(0, 2*np.pi/n*.6, n)+np.arange(n)*2*np.pi/n)
        m = np.max([a*np.cos(q)+b*np.sin(q)-r*rng.uniform(.6, 1) for q in t], 0)+(mid-.5)*min(2.2, r*.45)+(fine-.5)*.5; top = rng.uniform(.5, 1.0)*min(1, .3+r/7)+(a*rng.uniform(-.9, .9)+b*rng.uniform(-.9, .9))/r*.5; low = H[(np.hypot(a, b) < 1)].mean()
        e = low+top*np.sqrt(np.clip(-m*.8, 0, 1))+(fine-.5)*.14+(mid-.5)*.35; on = (m < 0) & (e > H); H = np.where(on, e, H); num = np.where(on, k+1, num); edge = np.maximum(edge*(m > 1), ss(1.2, 0, np.abs(m))*(m < 1))
    return dict(H=np.clip(H, -1.9, .45).astype('f4'), iron=np.zeros(S, 'f4'), lip=np.ones(S, 'f4'), broken=ss(.42, .62, N(18, 16, 4)).astype('f4'), crack=edge*.35, num=num, big=big, mid=mid, fine=fine, d=np.full(S, 20., 'f4'), Y=Y, Z=Z, N=N, rng=rng, count=chunks+1)

# ---- a temple wall: blocks, a frieze of carved slabs, signs, half circles of writing and pilasters
def sign(d, x, y, r, rng, w, kind=None):
    """a made-up sign: a few strokes and rings that hang together"""
    at = lambda a, k: (x+k*r*np.cos(a), y+k*r*np.sin(a)); kind = rng.integers(8) if kind is None else kind; q = rng.uniform(0, 6.28); ring = lambda cx, cy, k, a=0, b=360: d.arc((cx-k, cy-k, cx+k, cy+k), a, b, fill=255, width=w)
    line = lambda *p: d.line(p, fill=255, width=w, joint='curve')
    if kind == 0: ring(x, y, r*.62); [line(at(q+k*2.094, .35), at(q+k*2.094, 1)) for k in range(3)]; ring(*at(q+1.05, .62), r*.24)
    elif kind == 1: ring(x, y-r*.3, r*.5, 140, 420); line((x-r*.1, y+r*.18), (x-r*.7, y+r*.9), (x+r*.75, y+r*.7)); ring(x+r*.7, y-r*.75, r*.2)
    elif kind == 2: line((x-r*.7, y-r*.9), (x+r*.1, y), (x-r*.6, y+r*.9)); line((x+r*.7, y-r*.9), (x+r*.1, y), (x+r*.7, y+r*.6)); ring(x+r*.1, y, r*.3)
    elif kind == 3: line((x, y-r), (x, y+r)); ring(x, y-r*.25, r*.5, 180, 360); ring(x, y+r*.35, r*.55, 0, 180); line((x-r*.8, y+r*.35), (x-r*.45, y+r*.35)); line((x+r*.45, y-r*.25), (x+r*.85, y-r*.55))
    elif kind == 4: ring(x, y, r*.72, 30, 300); line((x-r*.95, y+r*.8), (x+r*.95, y-r*.8)); line((x-r*.1, y-r*.35), (x+r*.35, y+r*.4)); ring(x-r*.15, y-r*.3, r*.2)
    elif kind == 5: line((x-r*.8, y-r*.6), (x-r*.1, y-r*.9), (x-r*.3, y+r*.2), (x+r*.6, y-r*.1), (x+r*.2, y+r*.95)); ring(x-r*.55, y+r*.6, r*.28)
    elif kind == 6: ring(x, y+r*.25, r*.6, 180, 360); line((x-r*.6, y+r*.25), (x-r*.6, y+r)); line((x+r*.6, y+r*.25), (x+r*.6, y+r)); line((x, y-r), (x, y+r*.6)); line((x-r*.4, y-r*.7), (x+r*.4, y-r*.7))
    else: line(*[at(q+k*2.094, .95) for k in (0, 1, 2, 0)]); line(at(q+3.14, 1), at(q, .2)); ring(*at(q, .2), r*.22)

def maze(d, x0, y0, x1, y1, c, rng, w):
    """short walls between the cells of a small grid, with gaps, bounded by an outline"""
    nx, ny = max(1, round((x1-x0)/c)), max(1, round((y1-y0)/c)); X = np.linspace(x0, x1, nx+1); Y = np.linspace(y0, y1, ny+1)
    for i in range(nx):
        for j in range(1, ny):
            if rng.random() < .62: d.line((X[i], Y[j], X[i+1], Y[j]), fill=255, width=w)
    for i in range(1, nx):
        for j in range(ny):
            if rng.random() < .4: d.line((X[i], Y[j], X[i], Y[j+1]), fill=255, width=w)

def slab(d, x0, y0, x1, y1, s, rng):
    """tall relief with round ends: a ring at each end and bands of hatching, bars and mazes between them"""
    w = max(2, round(.62*s)); R = (x1-x0)/2; cx = (x0+x1)/2; d.rounded_rectangle((x0, y0, x1, y1), R, outline=255, width=w)
    for y in (y0+R, y1-R): d.ellipse((cx-R*.55, y-R*.55, cx+R*.55, y+R*.55), outline=255, width=w)
    y = y0+2*R; end = y1-2*R; n = rng.integers(3, 5); cuts = np.linspace(y, end, n+1); cuts[1:-1] += rng.uniform(-.12, .12, n-1)*(end-y)/n; last = -1
    for a, b in zip(cuts, cuts[1:]):
        d.line((x0, a, x1, a), fill=255, width=w); k = last
        while k == last: k = rng.integers(5)
        last = k; b -= w*.5
        if k == 0: [d.line((x0+w, t, x1-w, t), fill=255, width=w) for t in np.arange(a+1.35*s, b-.5*s, 1.35*s)]
        elif k == 1: [d.line((t, a, t, b), fill=255, width=w) for t in np.linspace(x0, x1, 6)[1:-1]]
        elif k == 2:
            for t in np.arange(a-2*R, b, 1.7*s):   # slanted bars, cut off at the band's edges
                p, q = max(t, a), min(t+2*R, b)
                if q > p: d.line((x0+(p-t), p, x0+(q-t), q), fill=255, width=w)
        elif k == 3: maze(d, x0, a, x1, b, 1.7*s, rng, w)
        else: m = (a+b)/2; [d.polygon([(cx, m-e), (cx+e, m), (cx, m+e), (cx-e, m)], outline=255, width=w) for e in (R*.8, R*.35)]
    d.line((x0, end, x1, end), fill=255, width=w)

def temple(size, res, seed, rough, chips):
    """same maps as carve(), from a drawn plan. Units are game units, y down as in a drawing"""
    from PIL import ImageDraw
    from scipy.ndimage import distance_transform_edt
    Y, Z = grid(size, res); S = Y.shape; w, h = size; s = res/w; N = lambda cell, k, o=4, g=.5: noise(size, S, cell, seed*100+k, o, g); rng = np.random.default_rng(seed)
    def layer(): im = Image.new('L', (S[1], S[0])); return im, ImageDraw.Draw(im)
    stones, D = Image.new('I', (S[1], S[0])), None; D = ImageDraw.Draw(stones); level = [0.]; box = []
    def stone(x0, y0, x1, y1, top): level.append(top); box.append((x0, y0, x1, y1)); D.rectangle((x0*s, y0*s, x1*s-1, y1*s-1), fill=len(level)-1)
    raised, up = layer(); cut, down = layer(); line = lambda k: max(1, round(k*s))
    sides = ((0, 113), (143, 256)); columns = [x for x in range(0, 112, 16)]+[x for x in range(144, 256, 16)]
    for a, b in sides:
        for x0, x1 in ((a, (a+b)/2), ((a+b)/2, b)): stone(x0, 0, x1, 64, rng.uniform(-.15, .05))
        stone(a, 64, b, 112, 0); stone(a, 128, b, 192, 0); a, b = a+3.5, b-3.5; stone(a, 132.5, b, 188, -.75)
        cx = (a+b)/2; R = 48; y = 188   # half circle of writing around a dark sun
        for k, r in enumerate((R, R-3.4, R-7, R-10.6, R-21, R-31)): down.arc(((cx-r)*s, (y-r)*s, (cx+r)*s, (y+r)*s), 180, 360, fill=255 if k == 0 else 190, width=line(.9 if k == 0 else .45))
        down.pieslice(((cx-13)*s, (y-13)*s, (cx+13)*s, (y+13)*s), 180, 360, fill=255)
        for r0, r1, n in ((R, R-3.4, 13), (R-3.4, R-7, 19), (R-7, R-10.6, 15)):
            for t in rng.uniform(3.2, 6.2, n): c, e = np.cos(t), np.sin(t); down.line(((cx+r0*c)*s, (y+r0*e)*s, (cx+r1*c)*s, (y+r1*e)*s), fill=220, width=line(rng.choice((.45, .45, 1.8))))
        for r, n in ((R-14, 30), (R-17.8, 27), (R-24.4, 22), (R-28, 19)):
            for t in np.linspace(3.25, 6.17, n): sign(down, (cx+r*np.cos(t))*s, (y+r*np.sin(t))*s, 1.25*s, rng, line(.34))
        for t in (3.93, 5.5):
            x, z = cx+R*np.cos(t), y+R*np.sin(t); down.ellipse(((x-5.6)*s, (z-5.6)*s, (x+5.6)*s, (z+5.6)*s), fill=0, outline=255, width=line(.8)); sign(down, x*s, z*s, 3.2*s, rng, line(.7))
    for x, kind in zip(columns, rng.permutation([k % 8 for k in range(14)])):
        stone(x+2, 68, x+14, 108.6, -1.0); slab(up, (x+3.4)*s, 69.4*s, (x+12.6)*s, 107.2*s, s, rng); stone(x, 112, x+16, 128, rng.uniform(-.25, 0)); sign(down, (x+8)*s, 120*s, 4.9*s, rng, line(.95), kind)
    for x0, x1 in ((113, 128), (128, 143)):
        for y in range(0, 192, 8): stone(x0, y, x1, y+8, -.45)
    for k in range(16):
        x = 16*k; stone(x, 192, x+16, 256, 0); stone(x+4, 197, x+12, 204, -.45)
        if k not in (0, 7, 8, 15): stone(x+5, 211, x+11, 252, -.7); maze(up, (x+6)*s, 212.4*s, (x+10)*s, 250.6*s, 1.35*s, rng, line(.55))
    num = np.asarray(stones); lev = np.array(level, 'f4')[num]; wrap = np.pad(num, 1, mode='wrap'); edge = np.zeros(S, bool)
    for a in (wrap[1:-1, 2:], wrap[1:-1, :-2], wrap[2:, 1:-1], wrap[:-2, 1:-1]): edge |= a != num
    inner = np.isin(num, [i+1 for i, b in enumerate(box) if level[i+1] <= -.44 and not (113 <= b[0] < 143)])   # sunken fields have walls, no joints
    pad = int(8*s); d = (distance_transform_edt(~np.pad(edge, pad, mode='wrap'))[pad:-pad, pad:-pad]/s).astype('f4'); near = gaussian_filter(inner.astype('f4'), 1.2*s, mode='wrap')
    big, mid, fine = N(22, 4, 5), N(6, 5, 5), N(1.6, 6, 4); bite = np.clip((big-.5)*2.2+(mid-.5)*.9+ss(6, 0, d)*.42*chips-.72+.2*chips, 0, .5); broken = ss(0, .05, bite)
    line_ = np.abs(N(38, 8, 5)-.5); crack = ss(.010, .0, line_)*ss(.58, .68, N(34, 9, 2)); wear = ss(.62, .5, N(17, 24, 5))   # the carving is worn off in places
    soft = lambda im, r: gaussian_filter(np.asarray(im, 'f4')/255, r*s); carved, relief = soft(cut, .12), soft(raised, .12)
    joint = ss(.22, .62, d+(mid-.5)*.5*rough)*(1-near)+near; joint = np.clip(joint, 0, 1)
    H = gaussian_filter(lev, .16*s, mode='wrap')-(.16+.2*rough)*ss(1.6, .1, d)**2*(1-near)+(big-.5)*.3*rough+(mid-.5)*.28*rough+(fine-.5)*.1-bite*1.5*rough-crack*.2+relief*.8*(.35+.65*wear)-carved*.75*(.4+.6*wear)
    H = -1.5+(H+1.5)*joint
    return dict(H=np.clip(H, -1.9, .6).astype('f4'), iron=np.zeros(S, 'f4'), lip=joint, broken=broken, crack=np.clip(crack+carved*.55, 0, 1), num=num, big=big, mid=mid, fine=fine, d=d, Y=Y, Z=Z, N=N, rng=rng, count=len(level), sunk=near)

def mesh(H, size, limit, tolerance=.05):
    """triangles that follow the height map: starts with the picture's edges, then adds the points that are furthest off.
    Opposite edges get the same points, so two copies meet exactly."""
    w, h = size; n, m = H.shape; pad = np.pad(H, 1, mode='wrap')   # the map's points are the middles of its texels
    at = lambda y, z: map_coordinates(pad, ((h-np.asarray(z))/h*n+.5, np.asarray(y)/w*m+.5), order=1)
    def profile(f, L):   # the few points an edge needs
        t = np.linspace(0, L, int(L*4)+1); v = f(t); keep = {0, len(t)-1}; todo = [(0, len(t)-1)]
        while todo:
            a, b = todo.pop()
            if b-a < 2: continue
            e = np.abs(v[a:b+1]-np.interp(t[a:b+1], (t[a], t[b]), (v[a], v[b]))); k = a+int(e.argmax())
            if e.max() > .09: keep.add(k); todo += [(a, k), (k, b)]
        return t[sorted(keep)]
    zs = profile(lambda t: at(0*t, t), h); ys = profile(lambda t: at(t, 0*t), w)
    P = np.array([(0, z) for z in zs]+[(w, z) for z in zs]+[(y, 0) for y in ys[1:-1]]+[(y, h) for y in ys[1:-1]], 'f8'); V = at(*P.T)
    gy, gz = np.meshgrid(np.arange(.5, w, .5), np.arange(.5, h, .5)); G = at(gy, gz)
    while True:
        T = Delaunay(P); q = np.stack([gy.ravel(), gz.ravel()], 1); s = T.find_simplex(q); X = T.transform[s]; b = np.einsum('ijk,ik->ij', X[:, :2], q-X[:, 2]); b = np.c_[b, 1-b.sum(1)]
        E = np.abs((V[T.simplices[s]]*b).sum(1)-G.ravel()).reshape(G.shape); left = limit-len(P)
        if left <= 0 or E.max() < tolerance: break
        top = (E == maximum_filter(E, 5)) & (E > max(tolerance, E.max()*.35)); k = np.flatnonzero(top.ravel()); k = k[np.argsort(-E.ravel()[k])][:max(1, min(left, 120))]
        P = np.concatenate([P, q[k]]); V = np.concatenate([V, G.ravel()[k]])
    t = T.simplices; a, b, c = P[t[:, 0]], P[t[:, 1]], P[t[:, 2]]; area = (b[:, 0]-a[:, 0])*(c[:, 1]-a[:, 1])-(b[:, 1]-a[:, 1])*(c[:, 0]-a[:, 0])
    t = np.where((area < 0)[:, None], t[:, ::-1], t)[np.abs(area) > 1e-7]; print('INFO', len(t), 'triangles, largest error %.2f, average %.3f' % (E.max(), E.mean()))
    return np.stack([V, P[:, 0], P[:, 1]], 1), np.stack([P[:, 0]/w, P[:, 1]/h], 1), t

def surface(c, size, colours, wet=0.0, rough=.86, cloudy=0.0):
    """textures from the carving. colours: name -> dict(face, joint, stain, amount, runs, moss)"""
    H = c['H']; px = size[0]/H.shape[1]; N = c['N']; dy = (np.roll(H, -1, 1)-np.roll(H, 1, 1))/2/px; dz = (np.roll(H, -1, 0)-np.roll(H, 1, 0))/2/px
    grain = N(.5, 20, 2)-.5; g1 = (np.roll(grain, -1, 1)-np.roll(grain, 1, 1))*.35; g2 = (np.roll(grain, -1, 0)-np.roll(grain, 1, 0))*.35
    n = np.stack([-(dy+g1), -(dz+g2), np.ones_like(H)], -1); n[..., :2] = np.clip(n[..., :2], -2.2, 2.2); n /= np.linalg.norm(n, axis=-1, keepdims=True)   # green points down, as the engine reads it
    ao = 1
    for r, k in ((.35, .9), (1.2, .55), (3.5, .28)): ao = ao*np.clip(1-k*np.clip(gaussian_filter(H, r/px, mode='wrap')-H, 0, 1.2), .12, 1)
    out = {'_n': n*.5+.5}; streak = N((7, 70), 21, 6, .6); cloud = N(40, 22, 5); spots = N(5, 23, 5); tint = np.random.default_rng(5).uniform(-1, 1, (c['count'], 2)); high = np.clip(H-gaussian_filter(H, .8/px, mode='wrap'), -.2, .2)
    damp = ss(.48, .7, streak*.45+cloud*.55)*wet; r = np.clip(rough+(c['mid']-.5)*.2+(c['fine']-.5)*.12-damp*.45+(1-c['lip'])*.06-.25*c['iron'], .25, 1)
    out['_orm'] = np.stack([ao, r, .7*c['iron']], -1)
    for v, k in colours.items():
        a = np.broadcast_to(lin(*k['face']), H.shape+(3,)).copy(); t = tint[c['num']]; a *= (1+.20*t[..., :1])*(1+np.array([.07, 0, -.09])*t[..., 1:])
        a *= np.clip(1+(cloud-.5)*(.42+2.6*cloudy)+(c['mid']-.5)*(.34+1.3*cloudy), .25, 2)[..., None]*np.clip(1+cloudy*4*high, .3, 1.8)[..., None]*(.80+.4*c['fine'])[..., None]*(1+grain*.5)[..., None]
        def lay(colour, m): a[:] = a+(np.asarray(lin(*colour))-a)*np.clip(m, 0, 1)[..., None]
        a *= (1+.30*c['broken']*(c['fine']+.4))[..., None]   # fresh stone under the weathered face is lighter
        lay(k['stain'], ss(.52, .66, spots*.55+cloud*.45)*k.get('amount', .5)*(.5+c['fine'])); lay([x*.35 for x in k['face']], ss(.46, .74, streak*.7+cloud*.3)*(.45+1.1*c['fine'])*k.get('runs', .5)*.9)
        if 'moss' in k: lay(k['moss'], ss(.5, .62, cloud*.5+spots*.5)*ss(.9, .3, ao)*.8+ss(.56, .7, N(12, 24, 5))*.45)
        if 'sunk' in k: lay(k['sunk'], c['sunk']*.6)
        lay(k['joint'], (1-c['lip'])*.8); a *= (1-.7*c['crack'])[..., None]*np.clip(1+high*2.4, .5, 1.5)[..., None]*(.45+.55*ao)[..., None]*(1-.35*damp)[..., None]
        if c['iron'].any(): lay([x*(.8+.4*q) for x, q in zip((74, 60, 48), (.6, .5, .4))], c['iron']*(.8+.2*c['fine']))
        if 'mean' in k: a *= lin(*k['mean'])/a.reshape(-1, 3).mean(0)
        out[v+'_d'] = srgb(np.clip(a, 0, 1))
    return out

# ---- the walls. mean = average colour of the finished picture
STONE = {
    'qfloor': dict(size=(128, 128), carve=dict(seed=103, rows=4, columns=3, shift=(), rough=.42, chips=.6, joint=.4, crag=.12, plan=[
        (0, 88, 53.5, 156.5-28.5), (0, 0, 53.5, 28.5), (53.5, -9, 110.5, 28.5), (110.5, -9, 128, 28.5), (0, 28.5, 45, 46), (45, 28.5, 85, 46), (85, 28.5, 105, 42.5), (85, 42.5, 105, 58), (105, 28.5, 122, 58), (122, 28.5, 128, 46.3), (122, 46.3, 128, 58),
        (0, 46, 35, 88), (35, 46, 85, 88), (85, 58, 128, 99), (53.5, 88, 85, 99), (53.5, 99, 128, 119)]), limit=900, wet=.35, rough=.8, cloudy=.6, colours={
        '': dict(face=(92, 86, 64), joint=(34, 36, 30), stain=(58, 50, 28), amount=.55, runs=.2, moss=(48, 52, 34), mean=(48, 46, 35))}),
    'concslab': dict(size=(64, 64), carve=dict(seed=131, rows=1, columns=1, shift=(0,), rough=.06, chips=.15, joint=.1, cracks=3, pits=.12), limit=360, wet=.3, rough=.86, cloudy=.5, colours={
        '': dict(face=(76, 73, 68), joint=(46, 44, 40), stain=(58, 52, 44), amount=.35, runs=0, mean=(66, 64, 59))}),
    'slabfloor': dict(size=(128, 128), carve=dict(seed=109, rows=2, columns=3, shift=(), rough=.12, chips=.35, joint=.22, cracks=5, pits=.22, plan=[(29, 37.5, 80, 165.5), (80, 37.5, 157, 165.5)]), limit=420, wet=.3, rough=.84, cloudy=.55, colours={
        '': dict(face=(128, 122, 112), joint=(54, 44, 40), stain=(78, 70, 62), amount=.6, runs=.45, mean=(88, 86, 79))}),
    'cbrick2': dict(size=(128, 128), carve=dict(seed=3, rows=4, columns=2, shift=(.25, 0, .25, 0), rough=1.0, chips=1.0, joint=.55, crag=1.0), limit=1700, wet=.9, rough=.78, cloudy=1.0, colours={
        '': dict(face=(84, 82, 66), joint=(40, 38, 28), stain=(74, 56, 32), amount=.55, runs=.4, moss=(50, 56, 30), mean=(52, 49, 35)), 'b': dict(face=(112, 108, 88), joint=(56, 54, 44), stain=(84, 70, 46), amount=.4, runs=.3, moss=(62, 66, 46), mean=(77, 74, 60))}),
    'bricks1a': dict(size=(128, 128), carve=dict(seed=47, rows=4, columns=2, shift=(0, .25, 0, .25), rough=.85, chips=.9, joint=.5, crag=.45, stud=1.9), limit=1500, wet=.6, rough=.84, cloudy=.7, colours={
        '': dict(face=(108, 68, 48), joint=(48, 38, 28), stain=(66, 72, 64), amount=.8, runs=.5, mean=(74, 53, 41))}),
    'sbricks1': dict(size=(128, 128), carve=dict(seed=11, rows=4, columns=2, shift=(0, 0, 0, 0), rough=.42, chips=.75, joint=.45), limit=1100, wet=.25, colours={
        '': dict(face=(140, 88, 54), joint=(84, 66, 52), stain=(62, 32, 18), amount=.6, runs=.85, mean=(110, 68, 40)), 'a': dict(face=(150, 114, 82), joint=(96, 82, 68), stain=(92, 62, 42), amount=.45, runs=.5, mean=(126, 95, 68)),
        '4': dict(face=(86, 42, 14), joint=(40, 22, 12), stain=(36, 10, 4), amount=.7, runs=.85, mean=(62, 30, 10))}),
    'sbricks2': dict(size=(128, 128), carve=dict(seed=23, rows=2, columns=2, shift=(0, 0), rough=.38, chips=.7, joint=.45), limit=1000, wet=.25, colours={
        '': dict(face=(146, 108, 80), joint=(104, 90, 76), stain=(120, 112, 98), amount=.35, runs=.35, mean=(124, 91, 68)), 'a': dict(face=(118, 74, 44), joint=(82, 66, 54), stain=(74, 20, 12), amount=.85, runs=.5, mean=(94, 54, 31))}),
    'sbricks3': dict(size=(256, 32), carve=dict(seed=31, rows=1, columns=1, shift=(0,), rough=.45, chips=.9, joint=.7), limit=700, wet=.25, colours={
        '': dict(face=(150, 114, 84), joint=(92, 78, 64), stain=(112, 58, 32), amount=.5, runs=.35, mean=(134, 103, 76))}),
    'sbricks5': dict(size=(256, 256), carve=dict(seed=91, rows=4, columns=2, shift=(0, 0, 0, 0), rough=.6, chips=.85, joint=.8, crag=.2), limit=2000, wet=.3, cloudy=.5, colours={
        '': dict(face=(88, 60, 32), joint=(34, 25, 16), stain=(54, 48, 44), amount=.7, runs=.7, mean=(60, 42, 25))}),
    'stone1': dict(size=(128, 128), carve=dict(seed=97, rows=6, columns=6, shift=(0,)*6, rough=.75, chips=.55, joint=.5, crag=.35, flags=True), limit=1700, wet=.4, cloudy=.8, colours={
        '': dict(face=(96, 86, 58), joint=(112, 102, 74), stain=(48, 40, 24), amount=.6, runs=.2, mean=(48, 44, 29))}),
    'cbrick2c': dict(size=(128, 128), carve=dict(seed=61, rows=4, columns=2, shift=(.25, 0, .25, 0), rough=.9, chips=.85, joint=.45, crag=.75, body=(62, 48)), limit=1900, wet=.5, rough=.82, cloudy=.7, colours={
        '': dict(face=(104, 102, 86), joint=(58, 54, 42), stain=(98, 74, 48), amount=.5, runs=.4, moss=(66, 74, 48), mean=(84, 81, 67))}),
    'hellblocks': dict(size=(256, 256), carve=dict(seed=127, rows=6, columns=4, shift=(), rough=1.0, chips=.95, joint=1.3, crag=.7, wander=15, plan=[
        (20, -3, 84, 45), (84, -3, 168, 42), (168, -3, 232, 45), (232, -3, 276, 40), (8, 45, 64, 86), (64, 45, 146, 88), (146, 42, 210, 86), (210, 43, 264, 88), (20, 88, 92, 123), (92, 88, 106, 104), (92, 104, 106, 123),
        (106, 88, 168, 123), (168, 86, 240, 121), (240, 88, 276, 122), (-6, 123, 50, 168), (50, 123, 136, 170), (136, 123, 204, 167), (204, 121, 250, 168), (20, 170, 92, 210), (92, 170, 164, 212), (164, 167, 220, 210), (220, 168, 276, 212),
        (-6, 212, 58, 253), (58, 210, 118, 253), (118, 212, 196, 253), (196, 210, 250, 253)]), limit=2600, wet=.35, rough=.86, cloudy=.8, colours={
        '': dict(face=(92, 88, 80), joint=(34, 33, 31), stain=(120, 112, 102), amount=.35, runs=.25, mean=(60, 57, 52))}),
    'rockslabs': dict(size=(128, 128), carve=dict(seed=131, rows=4, columns=3, shift=(), rough=.7, chips=.6, joint=.75, crag=.4, wander=2.5, plan=[tuple(v*.32 for v in q) for q in (
        (-2, -2, 165, 125), (165, -2, 264, 35), (264, -2, 398, 35), (165, 35, 398, 98), (165, 98, 347, 125), (347, 98, 398, 125), (-2, 125, 165, 216), (165, 125, 345, 216), (345, 125, 398, 216), (-2, 216, 142, 270), (142, 216, 264, 270),
        (264, 216, 329, 263), (329, 216, 379, 312), (379, 216, 398, 312), (264, 263, 329, 312), (-2, 270, 106, 398), (106, 270, 264, 398), (264, 312, 398, 398))]), limit=1500, wet=.4, rough=.8, cloudy=.35, colours={
        '': dict(face=(112, 112, 84), joint=(38, 37, 31), stain=(74, 72, 52), amount=.45, runs=.15, mean=(68, 68, 57))}),
    'rubblewall': dict(size=(128, 128), rubble=dict(seed=137, chunks=95), limit=1700, wet=.15, rough=.92, cloudy=.6, colours={
        '': dict(face=(116, 78, 56), joint=(84, 56, 40), stain=(136, 116, 100), amount=.35, runs=.1, mean=(99, 66, 47)), 'b': dict(face=(122, 84, 62), joint=(84, 58, 42), stain=(142, 124, 110), amount=.35, runs=.1, mean=(104, 72, 52)),
        'hell': dict(face=(62, 58, 52), joint=(36, 34, 30), stain=(50, 40, 32), amount=.35, runs=.1, mean=(40, 37, 33))}),
    'tembrick1': dict(size=(128, 128), carve=dict(seed=71, rows=2, columns=1, shift=(0, 0), rough=.5, chips=.8, joint=.5, crag=.12), limit=1000, wet=.2, cloudy=.35, colours={
        '': dict(face=(130, 86, 58), joint=(76, 52, 38), stain=(74, 40, 24), amount=.5, runs=.8, mean=(112, 74, 50)), 's': dict(face=(94, 52, 22), joint=(42, 26, 14), stain=(34, 18, 8), amount=.75, runs=.9, mean=(80, 45, 20))}),
    'tembrick2': dict(size=(256, 256), temple=dict(seed=83, rough=.55, chips=1.0), limit=5200, wet=.2, cloudy=.35, colours={
        '': dict(face=(122, 78, 50), joint=(60, 40, 28), stain=(86, 48, 26), amount=.5, runs=.8, sunk=(104, 62, 32), mean=(108, 68, 42))})}

def shape(s, res): return temple(s['size'], res, **s['temple']) if 'temple' in s else rubble(s['size'], res, **s['rubble']) if 'rubble' in s else carve(s['size'], res, **s['carve'])

def bake(name, scale):
    import lwo
    s = STONE[name]; w, h = s['size']; c = shape(s, 2048//scale); f = 'mod/models/mapobjects/d3r/%s.lwo' % name; os.makedirs(os.path.dirname(f), exist_ok=True)
    P, U, T = mesh(gaussian_filter(c['H'], .22/(w/c['H'].shape[1]), mode='wrap'), s['size'], s['limit'])
    # all shading normals point straight out of the wall: the normal map holds the whole surface, not only what the mesh leaves out
    lwo.write(f, [('d3r_models/city/'+name, P, np.tile([1., 0, 0], (len(P), 1)), U, T), lwo.collision([((-1, 1, 1), (0, 2, 2))])])

def texture(name, scale):
    import dds
    s = STONE[name]; c = shape(s, 2048//scale); os.makedirs('tex', exist_ok=True)
    for k, a in surface(c, s['size'], s['colours'], s['wet'], s.get('rough', .86), s.get('cloudy', .25)).items():
        im = Image.fromarray((np.clip(a, 0, 1)*255+.5).astype('u1')); im.save('tex/%s%s.png' % (name, k), compress_level=1); dds.write('mod/'+dds.cache_name('d3r_models/city/%s%s.tga' % (name, k)), im, dds.TD_BUMP if k == '_n' else dds.TD_SPECULAR if k == '_orm' else dds.TD_DIFFUSE)
    Image.new('RGB', (4, 4)).save('tex/%s_glow.png' % name)
