# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Spider webs in the corners of ceilings: strands drawn into a picture of our own, on sheets that sag between the walls."""
import math, os, random
import numpy as np

NAME, PATH = 'd3r_models/city/web', 'models/mapobjects/webs/corner_ceiling.lwo'
MATERIAL = NAME+'\n{\n\tnoSelfShadow\n\tnoShadows\n\tnonsolid\n\ttwosided\n\ttranslucent\n\tnoDisplacement\n\tdiffusemap\t'+NAME+'_d.tga\n}\n\n'
EDGE = ((.02, .01), (.98, .01), (.5, .99))   # the sheet in the picture; the strip u 0 to .16, v .9 to 1 holds single strands

def picture(size=2048):
    from PIL import Image, ImageDraw, ImageFilter
    rnd = random.Random(7); n = size*2; layers = []
    lerp = lambda a, b, t: (a[0]+(b[0]-a[0])*t, a[1]+(b[1]-a[1])*t); px = lambda p: (p[0]*n, (1-p[1])*n)
    def layer(draw, blur, gain):
        im = Image.new('L', (n, n)); draw(ImageDraw.Draw(im)); im = im.resize((size, size), Image.LANCZOS); layers.append(np.asarray(im.filter(ImageFilter.GaussianBlur(blur)) if blur else im, 'f4')*gain/255)
    def strand(d, a, b, sag, w, v):
        c = lerp(a, b, .5); m = (.5, .3); s = (c[0]+(m[0]-c[0])*sag, c[1]+(m[1]-c[1])*sag); d.line([px((((1-t)**2*a[0]+2*t*(1-t)*s[0]+t*t*b[0]), ((1-t)**2*a[1]+2*t*(1-t)*s[1]+t*t*b[1]))) for t in (i/40 for i in range(41))], fill=v, width=w, joint='curve')
    def on_edge(k, t): return lerp(EDGE[k], EDGE[(k+1) % 3], t)
    def pair():
        k = rnd.randrange(3); return on_edge(k, rnd.random()), on_edge((k+1) % 3, rnd.random())
    cables = [(pair(), rnd.uniform(.15, .75), rnd.choice((3, 4, 6))) for _ in range(40)]
    layer(lambda d: [strand(d, *p, s, w, 255) for p, s, w in cables], 0, .45); layer(lambda d: [strand(d, *p, s, w+4, 255) for p, s, w in cables], 9, .16)
    layer(lambda d: [strand(d, *pair(), rnd.uniform(-.1, .8), rnd.choice((2, 2, 3)), rnd.randint(90, 230)) for _ in range(640)], 0, .5)
    def ladders(d):   # short threads between two neighbouring cables
        for _ in range(170):
            a, b = pair(); w = rnd.uniform(.01, .05); t0 = rnd.random()*.7
            for i in range(rnd.randint(6, 20)): t = t0+i*.014; p = lerp(a, b, t); q = lerp((a[0]+w, a[1]+w*.4), (b[0]+w*.3, b[1]-w*.2), t+.006); strand(d, p, q, rnd.uniform(0, .05), 2, 190)
    layer(ladders, 0, .42)
    def dust(d):
        for _ in range(2600):
            a, b = pair(); p = lerp(a, b, rnd.random()); r = rnd.uniform(1, 4.5)*(1 if rnd.random() < .97 else 3); x, y = px(p); d.ellipse((x-r, y-r, x+r, y+r), fill=rnd.randint(80, 255))
    layer(dust, .8, .6)
    def cloth(d):
        for _ in range(70): a, b = pair(); p = lerp(a, b, rnd.uniform(.2, .8)); q, r = (lerp(p, on_edge(rnd.randrange(3), rnd.random()), rnd.uniform(.1, .45)) for _ in (0, 1)); d.polygon([px(p), px(q), px(r)], fill=rnd.randint(40, 200))
    layer(cloth, 26, .3); out = sum(layers)
    v, u = np.mgrid[0:size, 0:size]/size; v = 1-v; A, B, C = (np.array(e) for e in EDGE)   # fade at the edges, gone outside
    dist = np.minimum.reduce([((q[0]-p[0])*(v-p[1])-(q[1]-p[1])*(u-p[0]))/math.dist(p, q) for p, q in ((A, B), (B, C), (C, A))]); wave = .012*np.sin(u*41+3*np.sin(v*23))+.008*np.sin(v*97+u*31); out *= np.clip((dist+wave)/.05, 0, 1)**.7
    h, w = int(size*.1), int(size*.16); y = (np.arange(h)-h/2)[:, None]/size*1000; x = np.arange(w)[None]/w; out[:h, :w] = .75*np.exp(-((y-2.2*np.sin(x*9))/1.5)**2)*(.6+.4*np.sin(x*57)**2)*np.clip(np.minimum(x, 1-x)*12, 0, 1)
    return Image.fromarray((np.clip(out, 0, 1)[..., None]*np.array([.80, .77, .70])*175).astype('u1'))

def surfaces():
    """three sheets that sag towards the corner, and strands in front of them"""
    rnd = random.Random(3); P, N, U, T = [], [], [], []
    def sheet(a, b, c, sag, rag, uv, n=14):
        a, b, c = (np.array(x, 'f8') for x in (a, b, c)); base = len(P); idx = {}
        for i in range(n+1):
            for j in range(n+1-i):
                k = n-i-j; s, t, r = i/n, j/n, k/n; p = a*s+b*t+c*r; e = 27*s*t*r; m = 4*(s*t+t*r+r*s)/4*3; p = p*(1-sag*(.55*m+.45*e))+np.array([math.sin(p[1]*.2+rag), math.sin(p[0]*.17+rag), math.cos((p[0]+p[1])*.13+rag)])*1.3*e; idx[i, j] = len(P)
                P.append(np.minimum(p, -.15)); U.append([uv[0][q]*s+uv[1][q]*t+uv[2][q]*r for q in (0, 1)]); N.append((0, 0, 0))
        for i in range(n):
            for j in range(n-i):
                T.append((idx[i, j], idx[i+1, j], idx[i, j+1]))
                if i+j < n-1: T.append((idx[i+1, j], idx[i+1, j+1], idx[i, j+1]))
        q = np.array(P[base:]); g = np.zeros_like(q)
        for t in T:
            if t[0] >= base:
                t = np.array(t)-base; v = np.cross(q[t[1]]-q[t[0]], q[t[2]]-q[t[0]])
                for k in t: g[k] += v
        g /= np.maximum(np.linalg.norm(g, axis=1), 1e-6)[:, None]; g *= np.where(g[:, 2:] > 0, -1, 1)   # they face the room, away from the corner
        N[base:] = [tuple(x) for x in g]
    A, B, C = EDGE
    sheet((0, -116.8, 0), (-118.8, 0, 0), (0, 0, -56.3), .34, 0, (B, A, C)); sheet((0, -84, 0), (-88, 0, 0), (0, 0, -43), .30, 2, (A, B, C)); sheet((0, -58.9, 0), (-59.9, 0, 0), (0, 0, -28.4), .16, 4, (C, B, A), 10)
    for _ in range(16):   # single strands from wall to wall
        a, b = rnd.choice((((0, -rnd.uniform(20, 112), -rnd.uniform(0, 4)), (-rnd.uniform(20, 112), 0, -rnd.uniform(0, 4))), ((0, -rnd.uniform(4, 60), -rnd.uniform(8, 48)), (-rnd.uniform(20, 104), -rnd.uniform(0, 30), 0)), ((-rnd.uniform(4, 60), 0, -rnd.uniform(8, 48)), (-rnd.uniform(0, 30), -rnd.uniform(20, 104), 0)))); a, b = np.array(a), np.array(b); base = len(P); m = 10; sag = rnd.uniform(.02, .10)*np.linalg.norm(b-a)
        for i in range(m+1):
            p = a+(b-a)*i/m-np.array([0, 0, sag*4*(i/m)*(1-i/m)])
            for s in (-1, 1): P.append(np.minimum(p+np.array([0, 0, s*1.3]), -.1)); N.append((-.57, -.57, -.57)); U.append((.16*i/m, .95+s*.045))
        for i in range(m): k = base+2*i; T += [(k, k+2, k+1), (k+1, k+2, k+3)]
    return [(NAME, np.array(P), np.array(N), np.array(U), np.array(T))]

def floor_corner():
    """the web of the ceiling turned over: from the floor up both walls, taller than wide"""
    _, P, N, U, T = surfaces()[0]; k = np.array((.725, .72, -1.85)); N = N/k; return [(NAME, P*k, N/np.maximum(np.linalg.norm(N, axis=1), 1e-6)[:, None], U, T[:, ::-1])]

def curtain():
    """torn sheets that hang from the ceiling to the foot of a wall, one behind the other, and long loose strands"""
    rnd = random.Random(11); P, N, U, T = [], [], [], []; A, B, C = EDGE; top = [np.array(p, 'f8') for p in ((-66.7, -191.3, 155), (-81.3, -154, 155), (-44.6, -119.3, 155), (-97.5, -117.6, 155), (-175, -100.5, 155), (-231.3, -114.5, 155), (-195.3, -55.9, 155), (-118.4, -89, 155), (-81.3, -103.2, 155))]
    low = [np.array(p, 'f8') for p in ((27, -130.5, 62.6), (7.5, -100.5, 69.5), (1.5, -15.9, 2.7), (-51.1, -4.7, 26), (-101.3, 6, 33.9), (-138.8, 14, 32.1), (-184, 23.5, 13.8), (-179, 9, 89))]
    def sheet(a, b, c, sag, uv, n=16):
        base = len(P); idx = {}; side = np.cross(b-a, c-a); side /= np.linalg.norm(side); side *= 1 if side[2] < 0 else -1; rag = rnd.uniform(0, 6)
        for i in range(n+1):
            for j in range(n+1-i):
                s, t, r = i/n, j/n, (n-i-j)/n; p = a*s+b*t+c*r; e = 27*s*t*r; idx[i, j] = len(P); size = np.linalg.norm(a-c)
                P.append(p+side*sag*size*e+np.array((0, 0, -sag*size*.5*4*s*t))+1.6*e*np.array((math.sin(p[1]*.16+rag), math.sin(p[2]*.13+rag), math.cos(p[0]*.11+rag)))); U.append([uv[0][q]*s+uv[1][q]*t+uv[2][q]*r for q in (0, 1)]); N.append(side)
        for i in range(n):
            for j in range(n-i):
                T.append((idx[i, j], idx[i+1, j], idx[i, j+1]))
                if i+j < n-1: T.append((idx[i+1, j], idx[i+1, j+1], idx[i, j+1]))
        q = np.array(P[base:]); g = np.zeros_like(q)
        for t in T:
            if t[0] >= base:
                t = np.array(t)-base; v = np.cross(q[t[1]]-q[t[0]], q[t[2]]-q[t[0]])
                for k in t: g[k] += v
        g /= np.maximum(np.linalg.norm(g, axis=1), 1e-6)[:, None]; g *= np.where((g@side)[:, None] < 0, -1, 1); N[base:] = [tuple(x) for x in g]
    for a, b, c, sag, uv in ((0, 2, 0, .06, (A, B, C)), (1, 2, 1, .10, (B, A, C)), (2, 8, 2, .12, (A, B, C)), (8, 7, 3, .09, (C, A, B)), (3, 4, 4, .13, (A, C, B)), (7, 6, 5, .08, (B, A, C)), (4, 6, 6, .11, (A, B, C)), (5, 6, 7, .07, (B, C, A))): sheet(top[a], top[b], low[c], sag, uv)
    for a, b, c, sag, uv in ((2, 3, 1, .05, (B, C, A)), (4, 5, 5, .06, (C, B, A))): sheet(low[a], low[b], top[c+2], sag, uv, 12)   # rags that rise from the foot of the wall
    for _ in range(26):
        a = top[rnd.randrange(9)]+np.array((rnd.uniform(-12, 12), rnd.uniform(-12, 12), 0)); b = low[rnd.randrange(8)]*np.array((1, 1, rnd.uniform(.2, 1))); base = len(P); m = 14; sag = rnd.uniform(.03, .14)*np.linalg.norm(b-a)
        for i in range(m+1):
            p = a+(b-a)*i/m-np.array([0, 0, sag*4*(i/m)*(1-i/m)])
            for s in (-1, 1): P.append(p+np.array([0, 0, s*1.5])); N.append((.2, -.95, -.2)); U.append((.16*i/m, .95+s*.045))
        for i in range(m): k = base+2*i; T += [(k, k+2, k+1), (k+1, k+2, k+3)]
    return [(NAME, np.array(P), np.array(N, 'f8'), np.array(U), np.array(T))]

def write():
    """models, picture and material, into the folder mod"""
    import dds, lwo
    os.makedirs(os.path.dirname('mod/'+PATH), exist_ok=True)
    for path, f in ((PATH, surfaces), (PATH.replace('corner_ceiling', 'corner_floor'), floor_corner), (PATH.replace('corner_ceiling', 'square'), curtain)): lwo.write('mod/'+path, f())
    dds.write('mod/'+dds.cache_name(NAME+'_d.tga'), picture(), dds.TD_DIFFUSE); return MATERIAL
