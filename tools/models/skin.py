# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# Texture maker: turns the geometry maps of bake.py into colour, normal and ORM (R occlusion, G roughness, B metal) maps
import numpy as np, sys, os, zlib
from scipy.ndimage import distance_transform_edt
from PIL import Image, ImageDraw, ImageFont
FONT = 'DejaVuSans-Bold.ttf'
G = np.random.default_rng(7).random((32, 32, 32)).astype('f4'); G = np.pad(G, ((0, 1),)*3, mode='wrap')
def noise(p, f, off=0.0):
    q = p*np.asarray(f, 'f4')+off; i = np.floor(q); t = q-i; t = t*t*(3-2*t); i = i.astype('i4') & 31
    x, y, z = i[:, 0], i[:, 1], i[:, 2]; a, b, c = t[:, 0], t[:, 1], t[:, 2]
    r = 0
    for dx in (0, 1):
        for dy in (0, 1):
            w = (a if dx else 1-a)*(b if dy else 1-b); r = r + w*(G[x+dx, y+dy, z]*(1-c)+G[x+dx, y+dy, z+1]*c)
    return r
def fbm(p, f, n=4, off=0.0, gain=.5):
    r = 0; a = 1; s = 0
    for k in range(n): r = r+a*noise(p, np.asarray(f, 'f4')*2**k, off+k*7.3); s += a; a *= gain
    return r/s
def ss(a, b, x): t = np.clip((x-a)/(b-a), 0, 1); return t*t*(3-2*t)
def mix(a, b, m): return a+(b-a)*m[:, None] if np.ndim(a) > 1 or np.ndim(b) >= 1 and np.ndim(b) != 0 and np.size(b) == 3 else a+(b-a)*m
def srgb(c): return np.where(c <= .0031308, c*12.92, 1.055*np.maximum(c, 1e-6)**(1/2.4)-.055)
def lin(*c): c = np.array(c, 'f4')/255; return np.where(c <= .04045, c/12.92, ((c+.055)/1.055)**2.4).astype('f4')

SCANS = {}
def scan(name, P, N, unit):
    """A scanned detail map (0..1, it repeats), laid on along the main direction of each point's normal, unit = how many units one copy covers.
    The scans are the user's own files, never in the repository: D3R_SCANS names their folder. None without them."""
    if name not in SCANS:
        f = os.path.join(os.environ.get('D3R_SCANS') or '/nowhere', name+'.jpg'); SCANS[name] = np.asarray(Image.open(f).convert('L'), 'f4')/255 if os.path.exists(f) else None
    a = SCANS[name]
    if a is None: return None
    n = a.shape[0]; k = np.abs(N).argmax(1); u = np.where(k == 0, P[:, 1], P[:, 0])/unit; v = np.where(k == 2, P[:, 1], P[:, 2])/unit
    u, v = (u % 1)*n, (v % 1)*n; i, j = u.astype('i4'), v.astype('i4'); fu, fv = (u-i).astype('f4'), (v-j).astype('f4'); i %= n; j %= n; i1, j1 = (i+1) % n, (j+1) % n
    return (a[j, i]*(1-fu)+a[j, i1]*fu)*(1-fv)+(a[j1, i]*(1-fu)+a[j1, i1]*fu)*fv

PAINT = {'': (142, 106, 46), '_blu': (72, 90, 104), '_red': (108, 28, 22), '_grn': (58, 82, 48), '_mcu': (68, 72, 38), '_cop': (64, 66, 68), 'so': (118, 112, 100)}

def make(name, res, src=None, variants=('',), out='tex', paint=PAINT, frame=(122, 124, 128), rusty=None, decals=(), plastic=False, lamp=(236, 222, 190), zoom=1, glow=(.8, .64, .4), soft=False, look=None, zones=None):
    """paint: colour per variant; frame: colour of the structure, one for all or per variant; decals: (text, side, across, z, height, colour) printed on the paint, side = +x -x +y -y, '@radius' for a curved wall, or +z with z = the place along y; rusty: amount of rust and dirt, 1 = the tech door's leaf; plastic: no rust and no bare metal; zoom: above 1 for small things, makes the wear finer; soft: the paint slot is woven cloth, the lamp slot moulded plastic"""
    d = src or 'maps%d' % res; L = lambda k: np.load('%s/%s_%s.npy' % (d, name, k))
    ID = L('id'); ok = ID > .5; idx = np.flatnonzero(ok.ravel()); g = lambda a: a.reshape(-1, *a.shape[2:])[idx]
    mid = np.rint(g(ID)).astype('i4')-1; P = g(L('pos')).astype('f4'); N = g(L('nrm')).astype('f4'); ao = g(L('ao')).astype('f4'); cav = g(L('cav')).astype('f4'); edge = g(L('edge')).astype('f4')
    x, y, z = P.T
    leaf = name == 'techdr1rt'
    real = P; P = P*zoom; x, y, z = P.T   # the wear below is made for things the size of a door
    big = fbm(P, .06, 4, 3); mid_n = fbm(P, .35, 4, 11); fine = fbm(P, 1.6, 3, 23); grain = noise(P, 9., 31)*.6+noise(P, 17., 5)*.4
    streak = fbm(P, (.9, .9, .035), 4, 41); blot = fbm(P, .16, 5, 57)
    # scratches: ridges of strongly stretched noise in turned directions
    scr = 0
    for k, (a, f) in enumerate(((.35, 3.2), (-.5, 2.6), (1.25, 3.0))):
        c, s = np.cos(a), np.sin(a); q = np.stack([x*.3, (y*c+z*s)*.09, (-y*s+z*c)*f], 1); n = fbm(q, 1., 2, 70+9*k); gate = ss(.56, .68, fbm(P, .22, 2, 90+k)); scr = np.maximum(scr, gate*(1-ss(.0, .022, np.abs(n-.5))))
    convex = ss(.02, .5, 1-edge)                       # 1 on outer edges
    crev = 1-ss(.35, .95, cav)                         # 1 in corners
    low = ss(34, 2, z); hand = np.exp(-((z-52)/14)**2)
    is_ = {n: mid == i for i, n in enumerate(('paint', 'frame', 'dark', 'steel', 'rubber', 'lamp', 'accent', 'screen'))}
    painted = is_['frame'] | is_['dark'] | is_['accent'] | (is_['paint'] & (not soft))
    # chips: edges first, then impacts, more near the floor and at hand height
    wear = convex*(.62+.5*mid_n+.25*low+.12*hand)+ss(.64, .80, blot+.10*low)*.5*ss(.45, .6, fine)
    wear = wear-.22*is_['accent']   # small coloured signs must stay readable
    wear = wear-(look or {}).get('kept', 0)   # thin plates count as edges all over: less wear for them
    chip = ss(.60, .68, wear+(fine-.5)*.62)*painted; halo = ss(.50, .68, wear+(fine-.5)*.5)*painted
    rust = ss(.57, .80, blot*.62+streak*.38+.10*low+.10*crev+(ss(28, 42, y)*.16 if leaf else 0))*(.35+.65*ss(.4, .6, fine))
    k = rusty if rusty is not None else 1 if leaf else .55; rust = np.clip(rust*k, 0, 1)
    grime = np.clip(crev*.75+(1-ss(.25, .9, ao))*.45+ss(.5, .8, streak)*.35+low*.25*ss(.4, .6, mid_n), 0, 1)*(.55+.45*mid_n*2*.8)
    grime = np.clip(grime*(1 if rusty is None else .75+.35*rusty), 0, .92)
    quiet = bool((look or {}).get('calm'))   # open plates stay whole: wear, rust and dirt gather at edges, in corners, under runs and near the floor
    if quiet:
        near = np.clip(1.1*crev+.9*ss(.92, .55, ao)+.55*convex+.6*low+.55*ss(.60, .74, streak)*ss(.52, .66, blot), 0, 1); rust = rust*near; grime = grime*(.30+.70*near); scr = scr*(.25+.5*near)
        chip = chip*np.maximum(ss(.12, .45, convex), .8*ss(.74, .80, blot)*ss(.6, .7, fine)); halo = halo*ss(.05, .4, convex)
    film = scan('Dirt_vdepcicc_2K_Roughness', P, N, 64) if quiet else None; real_scans = film is not None   # with the scans the roughness is that of real handled, dusty metal
    if real_scans:
        brushed = scan('Dirty_Metal_rmmodbdp_2K_Roughness', P, N, 32); some = ss(.50, .66, blot*.5+mid_n*.5); rub = np.clip(scan('Scratched_Metal_uh4obimc_2K_Mask', P, N, 32)*1.4, 0, 1)*(.15+.85*some); nick = np.clip(scan('Scratched_Metal_uh4obekc_2K_Mask', P, N, 32)*1.5, 0, 1)*some
        scr = np.clip(rub*.55+nick*.5, 0, 1); old_ = look.get('worn', 0); where = ss(.52-old_, .68-old_, fbm(P, .045, 3, 77+zlib.crc32(name.encode()) % 97)*.8+mid_n*.2+near*.06)*min(1., k/1.5)*(not plastic)*painted   # a few places where the paint is gone, with rust around them
        patch = where*ss(.50, .72, scan('Rust_tedvffec_2K_Roughness', P, N, 48)+(fine-.5)*.25); rust = np.maximum(rust, patch*.95); chip = np.maximum(chip, patch*ss(.55, .70, fine)*ss(.3, .7, where))
    if 'plain' in look: rust = rust*np.min([ss(0, look['plain'], np.abs(c)) for c in (x, y)], axis=0)   # mirrored parts: no rust along the mirror planes, it would show as an ink-blot pattern
    if plastic: chip, halo, rust = chip*0, halo*0, rust*0; scr = scr*.3; grime = grime*.8   # nothing to rust, and no metal under the paint
    F = np.zeros((len(idx), 3), 'f4')
    # base materials
    rough = np.full(len(idx), .5, 'f4'); metal = np.zeros(len(idx), 'f4'); base = np.zeros((len(idx), 3), 'f4')
    def put(n, c, r, m): k = is_[n]; base[k] = c; rough[k] = r; metal[k] = m
    put('frame', lin(*(frame if not isinstance(frame, dict) else frame[variants[0]])), .40, .8); put('dark', lin(80, 82, 86), .44, .65); put('steel', lin(*look.get('steel', (124, 124, 122) if quiet else (168, 168, 166))), .34, 1); put('rubber', lin(*look.get('rubber', (27, 27, 28))), .72, 0)
    put('lamp', lin(*lamp), .35, 0); put('accent', lin(150, 40, 16), .42, 0); put('screen', lin(8, 16, 17), .12, 0)
    if plastic or quiet: metal[~is_['steel']] = 0   # a surface is bare metal or it is not: coated parts reflect like paint
    if quiet: rough[is_['frame']] = .50; rough[is_['dark']] = .56; rough[is_['paint']] = .46
    look = look or {}   # accent: colour of the small coloured parts; gloss: roughness of the paint, for porcelain; print: the lettering also goes on light and coloured plates; stains: (centre, radii, colour, strength) on paint and lamp parts
    lampglow = np.broadcast_to(np.array(glow, 'f4'), base.shape).copy()
    for lo, hi, col, gl in look.get('lamps', ()): k = is_['lamp'] & (real > lo).all(1) & (real < hi).all(1); base[k] = lin(*col); lampglow[k] = gl   # lamps of several colours: lower and upper corner of the box they are in, colour, light
    if 'accent' in look and not isinstance(look['accent'], dict): base[is_['accent']] = lin(*look['accent'])   # a dict: one per variant, below
    if 'gloss' in look: rough[is_['paint']] = look['gloss']; grime = grime*np.where(is_['paint'], .6, 1)
    if 'stone' in look:   # rock or wax in place of painted metal: (dark colour, light colour, roughness, relief in units, detail per unit); with 'warm' it is wax: smooth, hardly any change of colour
        k = is_['paint']; st = look['stone']; wax = 'warm' in look; q = real*np.array([1, 1, .5 if wax else 1.7], 'f4')   # the layers of the rock lie flat
        soft_ = fbm(q, st[4], 3 if wax else 8, 131, .4 if wax else .64); crag = sum(.55**i*(1-np.abs(2*fbm(q, st[4]*1.7*2**i, 2, 151+9*i)-1))**2 for i in range(5)); crag = (crag-crag[k].mean())/(crag[k].std()+1e-6)*.16
        hue = (soft_-soft_[k].mean())/(soft_[k].std()+1e-6)*.2+(0 if wax else crag*.7+(fbm(real, st[4]*22, 3, 171)-.5)*.7)   # about -0.5 .. 0.5
        lay = ((soft_-.5)*(1 if wax else 2.2)+(0 if wax else crag*1.6))*k; metal[k] = 0; rough[k] = np.clip(st[2]+hue[k]*.2, .2, 1); chip, halo, scr, rust = (q*~k for q in (chip, halo, scr, rust)); grime = np.where(k, grime*look.get('sooty', .6), grime)
    if 'lamprough' in look: rough[is_['lamp']] = look['lamprough']
    stain = [(np.clip(ss(1.15, .3, np.linalg.norm((real-np.array(o, 'f4'))/np.array(q, 'f4'), axis=1)+(blot-.5)*1.3+(streak-.5)*.5)*a*(is_['paint'] | is_['lamp'] & (not look.get('cleanlamp'))), 0, 1), lin(*col)) for o, q, col, a in look.get('stains', ())]
    front = np.abs(N[:, 0]) > .75; weave = np.zeros_like(x)
    if soft:   # threads over and under each other, in the two directions along the surface
        a, b = np.where(np.abs(N[:, 2]) > .7, real[:, 0], real[:, 0]), np.where(np.abs(N[:, 2]) > .7, real[:, 1], real[:, 2]); w_ = 2*np.pi/.32; k = is_['paint']; metal[k] = 0; rough[k] = .84
        weave = np.where(k, np.maximum(np.sin(a*w_)*.5+.5, 0)*(np.sin(b*w_/2) > 0)+np.maximum(np.sin(b*w_)*.5+.5, 0)*(np.sin(a*w_/2+1) > 0), 0)*.5
    band = is_['paint'] & front & (z > 43.4) & (z < 53.6) & (y > -5.2) & (y < 26.8) if leaf else np.zeros_like(front)
    stripes = ss(-.04, .04, np.sin((y+z*1.0)*2*np.pi/7.2)*.5) if leaf else 0
    arrow = np.zeros_like(x)
    if leaf:   # chevrons that point at the latch, in the middle band
        for c in (-1.5, 2.2, 5.9): v = y-c-np.abs(z-48.5)*.8; arrow = np.maximum(arrow, ss(-.06, .06, v)*ss(.06, -.06, v-1.7)*(np.abs(z-48.5) < 3.6)*(y < c+5))
    scrl = np.zeros_like(x)
    if is_['screen'].any():
        k = is_['screen']; u = (y+40)/3.8; w = (z-75.2)/5; row = np.floor(w*9); on = (np.modf(np.abs(np.sin(row*12.9+3)*437.5))[0]*.75+.15 > u) & (np.modf(w*9)[0] > .45) & (u > .08) & (w > .06) & (w < .94); bars = (w < .42) & (np.modf(u*8)[0] > .35) & (w < .08+.32*np.modf(np.abs(np.sin(np.floor(u*8)*7.7)*91.7))[0])
        scrl = np.where(w < .45, bars, on)*k*(0. if 'blank' in look else 1.)
        if 'blank' in look: chip, rust, scr, halo = (q*~k for q in (chip, rust, scr, halo)); base[k] = lin(12, 16, 21)   # clean dark glass behind a screen that the game draws
    metalc = mix(np.broadcast_to(lin(120, 119, 117), F.shape).copy(), lin(70, 66, 62), ss(.4, .7, mid_n)); rustc = mix(np.broadcast_to(lin(92, 48, 24), F.shape).copy(), lin(48, 28, 19), ss(.35, .65, fine)); dirt = lin(24, 21, 18)
    tone = (.92+.16*big)*(.985+.03*grain) if quiet else (.84+.34*big)*(.93+.14*grain)
    if real_scans: tone = tone*(1+(film-.5)*.40+(brushed-.5)*.16)
    res_ = {}
    def full(a, fill):
        o = np.empty((res*res,)+a.shape[1:], 'f4'); o[:] = fill; o[idx] = a; return o.reshape(res, res, *a.shape[1:])
    pad = distance_transform_edt(~ok, return_distances=False, return_indices=True)
    spread = lambda a: a[pad[0], pad[1]]
    # grey-coated parts look a little worn where hands rub
    r = rough + ((big-.5)*.20+(mid_n-.5)*.07+(grain-.5)*.02 if quiet else (mid_n-.5)*.22 + (grain-.5)*.07)+((film-.5)*.42+(brushed-.5)*.55 if real_scans else 0); r = r+(.40-r)*(convex*.5); r = mix(r, .36+.25*fine, chip); r = mix(r, .82, np.clip(rust*painted+rust*.5*is_['steel'], 0, 1)); r = mix(r, .78, grime*.75); r = np.where(is_['screen'], .13+.25*grime, r); r = mix(r, r-.14 if real_scans else .33, scr*(1 if real_scans else .5)*painted)
    for m_, _ in stain: r = mix(r, .7, m_*.8)
    if 'burnt' in look: r = mix(r, .86, ss(.62-look['burnt']*.4, .74-look['burnt']*.3, big*.55+mid_n*.45))
    m = metal*(1-rust*.7)*(1-grime*.55); m = mix(m, 1., chip*(1-rust*.8)*(1-grime*.5)); 
    aom = np.clip(ao**.9*(.45+.55*cav), 0, 1)
    os.makedirs(out, exist_ok=True)
    save = lambda a, n: Image.fromarray(np.clip(a*255+.5, 0, 255).astype('u1')).save('%s/%s' % (out, n), compress_level=1)
    save(spread(full(np.stack([aom, np.clip(r, .08, 1), np.clip(m, 0, 1)], 1), 0)), name+'_orm.png')
    # height in game units: paint film, chips, scratches, cast grain
    h = (grain-.5)*np.where(is_['dark'], .018, np.where(is_['rubber'], .012, .006))+(fine-.5)*.02*painted - chip*.045 - scr*.02 + rust*(fine-.5)*.09*painted - ss(.60, .8, blot)*.05*painted + weave*.035*zoom
    if quiet: h = (grain-.5)*np.where(is_['dark'], .006, np.where(is_['rubber'], .008, .001))+(fine-.5)*.003*painted-chip*.045-scr*.012+rust*(fine-.5)*.06*painted+weave*.035*zoom   # the roughness tells what it is made of, the relief stays faint
    if 'stone' in look: h = h*~is_['paint']+lay*st[3]*zoom
    P = real; x, y, z = P.T; H = spread(full(h/zoom, 0)); px = np.median(np.linalg.norm(np.diff(L('pos'), axis=1)[ok[:, 1:] & ok[:, :-1]], axis=1)); print('INFO', name, 'units per texel %.4f' % px)
    dc = np.zeros_like(H); dr = np.zeros_like(H); dc[:, 1:-1] = (H[:, 2:]-H[:, :-2])/2/px; dr[1:-1] = (H[2:]-H[:-2])/2/px
    n = np.stack([-dc, -dr, np.ones_like(H)], -1); n[..., :2] = np.clip(n[..., :2]*.8, -.9, .9); n /= np.linalg.norm(n, axis=-1, keepdims=True); save(n*.5+.5, name+'_n.png')   # green points down the image, as the engine reads it
    prints = []
    for text, side, at, zc, high, colour in decals:   # screen printed lettering, read from the outside
        wrap = side[0] == '@'; k = 0 if wrap else 'xyz'.index(side[1]); s = 1 if side[0] != '-' else -1; run = (y if k == 0 else -x if k == 1 else x)*s; up = y if k == 2 else z; face = N[:, k]*s
        if wrap: rad = float(side[1:]); run = rad*np.arctan2(-x, y); up = z if rad > 0 else -z; face = np.where(np.hypot(x, y) > abs(rad)-.6, (N[:, 0]*x+N[:, 1]*y)/np.maximum(np.hypot(x, y), 1e-3), 0)   # '@radius' = round the outside of an upright cylinder, 'at' measured along the curve from +y; '@-radius' = the same turned upside down, 'at' and z as on the turned part
        on = painted | is_['lamp']*(k == 2 or 'print' in look); f = ImageFont.truetype(FONT, 160); b = f.getbbox(text); im = Image.new('L', (b[2]-b[0]+8, b[3]-b[1]+8)); ImageDraw.Draw(im).text((4-b[0], 4-b[1]), text, font=f, fill=255)
        a = np.asarray(im).astype('f4')/255; px_ = high/im.height; u = (run-at)/px_*1.12+im.width/2; w = (zc-up)/px_+im.height/2; inb = (face > .8) & (u > 0) & (u < im.width-1) & (w > 0) & (w < im.height-1) & on & (~is_['accent'] | ('print' in look)); m_ = np.zeros_like(x); m_[inb] = a[w[inb].astype(int), u[inb].astype(int)]; prints.append((m_, lin(*colour)))
    warm = 0   # wax lit through by its flame: (centre, reach, light)
    if 'warm' in look: o, reach, light = look['warm']; warm = (np.exp(-(np.linalg.norm(real-np.array(o, 'f4'), axis=1)/reach)**2)*(.75+.5*mid_n)*is_['paint'])[:, None]*np.array(light, 'f4')
    shade = np.ones_like(base)   # lettering on a lit plate stays dark against the light
    for m_, colour in prints: shade = mix(shade, np.broadcast_to(np.minimum(colour*2, 1), shade.shape).copy(), m_)
    save(spread(full(np.where(is_['lamp'], 1., 0)[:, None]*lampglow*shade+warm+scrl[:, None]*np.array([.12, .62, .55], 'f4'), 0)), name+'_glow.png')
    for v in variants:
        c = base.copy(); pc = lin(*paint[v]); k = is_['paint']; c[k] = pc if zones is None else zones(v, real[k], np.tile(np.asarray(pc, "f4"), (int(k.sum()), 1)))   # zones(variant, points, paint colour per point): several paint areas on one part, linear colours
        if 'stone' in look:
            for m_, col in ((-hue*(.6 if wax else 2), st[0]), (hue*(.6 if wax else 2), st[1])): c = mix(c, np.broadcast_to(lin(*col), c.shape).copy(), np.clip(m_, 0, 1)*is_['paint'])
        if isinstance(frame, dict): c[is_['frame']] = lin(*frame[v])
        if isinstance(look.get('accent'), dict): c[is_['accent']] = lin(*look['accent'][v])
        lite = pc*.35+lin(150, 150, 146)*.4 if v else pc*.38
        c = np.where(band[:, None], mix(np.broadcast_to(pc*.42, c.shape).copy(), pc*1.05 if not v else lite, np.where(y > 9.5, stripes, arrow)), c)
        for m_, colour in prints: c = mix(c, np.broadcast_to(colour, c.shape).copy(), m_*(.96+.04*fine))
        c = c*tone[:, None]*(1-.35*is_['paint']*(1-weave) if soft else 1)[:, None] if soft else c*tone[:, None]
        c = mix(c, c*.62, halo*(1-chip)*painted); c = mix(c, metalc, chip); c = mix(c, metalc*.8, scr*(.22 if real_scans else .6)*painted*ss(.4, .55, mid_n)); c = mix(c, rustc, rust*np.where(painted, .85, .35)*~is_['rubber']); c = mix(c, dirt, grime*np.where(is_['lamp'] | is_['screen'], .3, .72)); 
        for m_, colour in stain: c = mix(c, np.broadcast_to(colour, c.shape)*(.7+.6*fine[:, None]), m_)
        if 'burnt' in look: c = mix(c, lin(24, 20, 18)*(.7+.6*fine[:, None]), ss(.62-look['burnt']*.4, .74-look['burnt']*.3, big*.55+mid_n*.45)*.92)   # soot of an explosion: patches with bare paint left between them
        # the same prop in a worse state, for the skins of ruined levels: look['wear'] = {variant: dict(rust=, dirt=, soot=, blood=)}, each 0 to 1
        wear = look.get('wear', {}).get(v, {}); solid_ = ~(is_['lamp'] | is_['screen'])
        if 'rust' in wear: k = wear['rust']; c = mix(c, rustc*1.25, ss(.66-k*.36, .78-k*.24, blot*.5+streak*.2+mid_n*.3+.15*crev)*.9*solid_)
        if 'dirt' in wear: k = wear['dirt']; c = mix(c, lin(46, 38, 28)*(.6+.8*fine[:, None]), np.clip(k*(.35+.5*ss(.35, .7, mid_n)+.4*low+.4*crev), 0, .92)*solid_)
        if 'soot' in wear: k = wear['soot']; c = mix(c, lin(22, 18, 16)*(.7+.6*fine[:, None]), ss(.62-k*.4, .74-k*.3, big*.55+mid_n*.45)*.92)
        if 'blood' in wear: k = wear['blood']; c = mix(c, lin(46, 6, 5)*(.3+.9*mid_n[:, None]), ss(.62-k*.3, .70-k*.3, streak*.55+blot*.3+mid_n*.15)*.94)
        dust = ss(.55, 1, N[:, 2])*.25+low*.10; c = mix(c, lin(72, 62, 50), dust*ss(.35, .65, mid_n))
        save(np.clip(srgb(spread(full(c, 0))), .024, .847), name+v+'_d.png')   # no real surface is blacker or whiter
        if look.get('broken'):   # the same lamp shot to pieces: a few grey splinters round a dark hole, for materials that change with a shader parameter
            q = real*np.array(look['broken'], 'f4'); w = (fbm(q, .22, 3, 201)-.5)*7; rad = np.hypot(q[:, 1]-look['hole'][0]*look['broken'][1]+w, q[:, 2]-look['hole'][1]*look['broken'][2]+w*.6); ang = np.arctan2(q[:, 2]-look['hole'][1]*look['broken'][2], q[:, 1]-look['hole'][0]*look['broken'][1]); teeth = np.abs(np.modf(np.abs(ang*2.7+np.sin(ang*5)*.6)+9)[0]-.5)*2
            left = ss(-.3, .3, rad-look['hole'][2]*(.55+.9*teeth)); crack = ss(.05, .0, np.abs(teeth-.06))*left; glass = mix(lin(52, 52, 48)*(.6+.6*mid_n[:, None]), lin(150, 150, 142)[None, :], crack*.7); b = np.where(is_['lamp'][:, None], mix(np.broadcast_to(lin(14, 13, 12), c.shape).copy(), glass, left), c); save(srgb(spread(full(b, 0))), name+v+'_broken_d.png')
if __name__ == '__main__': make(sys.argv[1], int(sys.argv[2]), variants=sys.argv[3].split(',') if len(sys.argv) > 3 else ('',))
