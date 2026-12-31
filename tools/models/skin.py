# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# Texture maker: turns the geometry maps of bake.py into colour, normal and ORM (R occlusion, G roughness, B metal) maps
import numpy as np, sys, os, zlib
from scipy.ndimage import distance_transform_edt
from PIL import Image, ImageDraw, ImageFont
FONT = 'DejaVuSans-Bold.ttf'
G = np.random.default_rng(7).random((32, 32, 32)).astype('f4'); G = np.pad(G, ((0, 1),)*3, mode='wrap')
TILE = None   # (width, height) of a wall that repeats: the wear then runs on from one copy to the next
def noise(p, f, off=0.0):
    if TILE: return noise_tiled(p, f, off)
    q = p*np.asarray(f, 'f4')+off; i = np.floor(q); t = q-i; t = t*t*(3-2*t); i = i.astype('i4') & 31
    x, y, z = i[:, 0], i[:, 1], i[:, 2]; a, b, c = t[:, 0], t[:, 1], t[:, 2]
    r = 0
    for dx in (0, 1):
        for dy in (0, 1):
            w = (a if dx else 1-a)*(b if dy else 1-b); r = r + w*(G[x+dx, y+dy, z]*(1-c)+G[x+dx, y+dy, z+1]*c)
    return r
def noise_tiled(p, f, off):
    f = np.broadcast_to(np.asarray(f, 'f4'), 3); r = 0; axes = []
    for k, size in enumerate((None,)+TILE):
        n = size and max(1, int(round(f[k]*size))); q = p[:, k]*(n/size if n else f[k]); i = np.floor(q).astype('i4'); t = q-i; o = int(off*(3+k))
        axes.append((((i % n if n else i)+o) & 31, (((i+1) % n if n else i+1)+o) & 31, t*t*(3-2*t)))
    for a, wa in ((axes[0][0], 1-axes[0][2]), (axes[0][1], axes[0][2])):
        for b, wb in ((axes[1][0], 1-axes[1][2]), (axes[1][1], axes[1][2])): r = r+wa*wb*(G[a, b, axes[2][0]]*(1-axes[2][2])+G[a, b, axes[2][1]]*axes[2][2])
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
def scan(name, P, N, unit, size=None):
    """A scanned detail map (0..1, tileable), projected along the main direction of each point's normal. unit: about how many game
    units one copy covers; it is adjusted so that whole copies fit on a wall that repeats. The scans are the user's own files, never
    in the repository: D3R_SCANS names their folder. None without them."""
    if name not in SCANS:
        f = os.path.join(os.environ.get('D3R_SCANS', ''), name+'.jpg')
        SCANS[name] = np.asarray(Image.open(f).convert('L'), 'f4')/255 if os.path.exists(f) else None
    a = SCANS[name]
    if a is None: return None
    n = a.shape[0]; per = [unit]+[t/max(1, round(t/unit)) if t else unit for t in (size or (None, None))]
    k = np.abs(N).argmax(1); u = np.where(k == 1, P[:, 0]/per[0], P[:, 1]/per[1]); v = np.where(k == 2, P[:, 0]/per[0], P[:, 2]/per[2])
    # bilinear, the map repeats
    u, v = (u % 1)*n, (v % 1)*n; i, j = u.astype('i4'), v.astype('i4'); fu, fv = (u-i).astype('f4'), (v-j).astype('f4'); i %= n; j %= n; i1, j1 = (i+1) % n, (j+1) % n
    return (a[j, i]*(1-fu)+a[j, i1]*fu)*(1-fv)+(a[j1, i]*(1-fu)+a[j1, i1]*fu)*fv

PAINT = {'': (142, 106, 46), '_blu': (72, 90, 104), '_red': (108, 28, 22), '_grn': (58, 82, 48), '_mcu': (68, 72, 38), '_cop': (64, 66, 68), 'so': (118, 112, 100)}

def make(name, res, src=None, variants=('',), out='tex', paint=PAINT, frame=(122, 124, 128), rusty=None, decals=(), plastic=False, lamp=(236, 222, 190), zoom=1, glow=(.8, .64, .4), soft=False, look=None, zones=None, tile=None):
    """paint: colour per variant; frame: colour of the structure, one for all or per variant; decals: (text, side, across, z, height, colour) printed on the paint, side = +x -x +y -y, or +z with z = the place along y; rusty: amount of rust and dirt, 1 = the tech door's leaf; plastic: no rust and no bare metal; zoom: above 1 for small things, makes the wear finer; soft: the paint slot is woven cloth, the lamp slot moulded plastic"""
    global TILE
    d = src or 'maps%d' % res; L = lambda k: np.load('%s/%s_%s.npy' % (d, name, k))
    ID = L('id'); ok = ID > .5; idx = np.flatnonzero(ok.ravel()); g = lambda a: a.reshape(-1, *a.shape[2:])[idx]
    mid = np.rint(g(ID)).astype('i4')-1; P = g(L('pos')).astype('f4'); N = g(L('nrm')).astype('f4'); ao = g(L('ao')).astype('f4'); cav = g(L('cav')).astype('f4'); edge = g(L('edge')).astype('f4')
    x, y, z = P.T; TILE = tile
    leaf = name == 'techdr1rt'
    real = P; P = P*zoom; x, y, z = P.T   # the wear below is made for things the size of a door
    big = fbm(P, .06, 4, 3); mid_n = fbm(P, .35, 4, 11); fine = fbm(P, 1.6, 3, 23); grain = noise(P, 9., 31)*.6+noise(P, 17., 5)*.4
    streak = fbm(P, .4 if (look or {}).get('floor') else (.9, .9, .035), 4, 41)   # nothing runs down on a floor
    blot = fbm(P, .16, 5, 57)
    # scratches: ridges of strongly stretched noise in turned directions
    scr = 0; TILE = None   # their directions are turned, so they cannot repeat
    for k, (a, f) in enumerate(((.35, 3.2), (-.5, 2.6), (1.25, 3.0))):
        c, s = np.cos(a), np.sin(a); q = np.stack([x*.3, (y*c+z*s)*.09, (-y*s+z*c)*f], 1); n = fbm(q, 1., 2, 70+9*k); gate = ss(.56, .68, fbm(P, .22, 2, 90+k)); scr = np.maximum(scr, gate*(1-ss(.0, .022, np.abs(n-.5))))
    convex = ss(.02, .5, 1-edge)*(look or {}).get('edges', 1)                       # 1 on outer edges
    crev = 1-ss(.35, .95, cav)                         # 1 in corners
    low = ss(34, 2, z)*(not tile); hand = np.exp(-((z-52)/14)**2)*(not tile)
    is_ = {n: mid == i for i, n in enumerate(('paint', 'frame', 'dark', 'steel', 'rubber', 'lamp', 'accent', 'screen'))}
    painted = is_['frame'] | is_['dark'] | is_['accent'] | (is_['paint'] & (not soft))
    # chips: edges first, then impacts, more near the floor and at hand height
    wear = convex*(.62+.5*mid_n+.25*low+.12*hand)+ss(.64, .80, blot+.10*low)*.5*ss(.45, .6, fine)*(look or {}).get('impacts', 1)   # impacts=0: only the edges are chipped
    wear = wear-.22*is_['accent']   # small coloured signs must stay readable
    chip = ss(.60, .68, wear+(fine-.5)*.62)*painted; halo = ss(.50, .68, wear+(fine-.5)*.5)*painted
    rust = ss(.57, .80, blot*.62+streak*.38+.10*low+.10*crev+(ss(28, 42, y)*.16 if leaf else 0))*(.35+.65*ss(.4, .6, fine))
    k = rusty if rusty is not None else 1 if leaf else .55; rust = np.clip(rust*k, 0, 1)
    grime = np.clip(crev*.75+(1-ss(.25, .9, ao))*.45+ss(.5, .8, streak)*.35+low*.25*ss(.4, .6, mid_n), 0, 1)*(.55+.45*mid_n*2*.8)
    grime = np.clip(grime*(1 if rusty is None else .75+.35*rusty), 0, .92)
    if plastic: chip, halo, rust = chip*0, halo*0, rust*0; scr = scr*.3; grime = grime*.8   # nothing to rust, and no metal under the paint
    calm = bool(look and look.get('calm'))   # 70 % unbroken paint: wear only where things touch, rust and dirt only where water stands, and the roughness carries the material
    if calm:
        corner = np.clip(crev*.9+(1-ss(.3, .85, ao))*.5, 0, 1); near = np.clip(corner+convex*.5, 0, 1); spot = ss(.60, .74, blot)*ss(.5, .62, mid_n)
        wear = convex*(.50+.55*mid_n)+spot*.25*look.get('impacts', 1)-.22*is_['accent']; chip = ss(.62, .70, wear+(fine-.5)*.55)*painted; halo = ss(.54, .70, wear+(fine-.5)*.45)*painted
        rust = np.clip(rust*(.12+1.1*near)+k*.8*ss(.55, .8, corner*(.4+mid_n))*ss(.42, .6, fine), 0, 1); grime = np.clip(corner*.95*(.55+mid_n)+look.get('film', .16)*ss(.45, .7, big*.6+mid_n*.4), 0, .85)
        rub = scan('Scratched_Metal_uh4obimc_2K_Mask', real, N, 32, tile); nick = scan('Scratched_Metal_uh4obekc_2K_Mask', real, N, 32, tile); film = scan('Dirt_vdepcicc_2K_Roughness', real, N, 64, tile); brushed = scan('Dirty_Metal_rmmodbdp_2K_Roughness', real, N, 32, tile)
        if rub is None: raise SystemExit('the calm look needs the scanned detail maps: set D3R_SCANS')
        flaked = scan('Rust_tedvffec_2K_Roughness', real, N, 48, tile); where = ss(.57, .72, fbm(P, .045, 3, 77+zlib.crc32(name.encode()) % 97)*.8+mid_n*.2+near*.06)*min(1., k/1.5)*look.get('worn', 1)*painted   # a few places where the paint is gone, with rust around them
        patch = where*ss(.50, .72, flaked+(fine-.5)*.25); rust = np.maximum(rust, patch*.95); chip = np.maximum(chip, patch*ss(.55, .70, fine)*ss(.3, .7, where)); below = ss(.1, .5, where)*ss(.40, .62, streak)*(~is_['steel'])
        some = ss(.50, .66, blot*.5+mid_n*.5); rub = np.clip(rub*1.4, 0, 1)*(.15+.85*some); nick = np.clip(nick*1.5, 0, 1); scr = np.clip(rub*.55+nick*.5*some, 0, 1)
    F = np.zeros((len(idx), 3), 'f4')
    # base materials
    rough = np.full(len(idx), .5, 'f4'); metal = np.zeros(len(idx), 'f4'); base = np.zeros((len(idx), 3), 'f4')
    def put(n, c, r, m): k = is_[n]; base[k] = c; rough[k] = r; metal[k] = m
    put('frame', lin(*(frame if not isinstance(frame, dict) else frame[variants[0]])), .40, .8); put('dark', lin(80, 82, 86), .44, .65); put('steel', lin(168, 168, 166), .34, 1); put('rubber', lin(27, 27, 28), .72, 0)
    put('lamp', lin(*lamp), .35, 0); put('accent', lin(150, 40, 16), .42, 0); put('screen', lin(8, 16, 17), .12, 0)
    if plastic: metal[~is_['steel']] = 0
    look = look or {}   # accent: colour of the small coloured parts; gloss: roughness of the paint, for porcelain; print: the lettering also goes on light and coloured plates; floor: the piece lies flat; edges: how worn the edges are; stains: (centre, radii, colour, strength) on paint and lamp parts
    if 'accent' in look: base[is_['accent']] = lin(*look['accent'])
    if 'bare' in look: metal[is_['paint']] = look['bare']; rough[is_['paint']] = .40   # rolled steel with a thin worn coat: how much of it shines like metal
    if 'gloss' in look: rough[is_['paint']] = look['gloss']; grime = grime*np.where(is_['paint'], .6, 1)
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
        scrl = np.where(w < .45, bars, on)*k*1.0
    metalc = mix(np.broadcast_to(lin(120, 119, 117), F.shape).copy(), lin(70, 66, 62), ss(.4, .7, mid_n)); rustc = mix(np.broadcast_to(lin(92, 48, 24), F.shape).copy(), lin(48, 28, 19), ss(.35, .65, fine)); dirt = lin(24, 21, 18)
    tone = (.84+.34*big)*(.93+.14*grain)
    if calm: tone = (.78+.44*ss(.25, .75, big))*(1+(film-.5)*.40+(brushed-.5)*.16)*(.985+.03*grain)*(1-.10*ss(.52, .7, blot))*(1-.30*below)
    elif 'stain' in look:   # old walls: cloudy patches, runs down from the edges, a darker film where dirt settles
        tone = tone*(1+look['stain']*((big-.5)*1.5+(mid_n-.5)*1.1+(fine-.5)*.55-.55*ss(.5, .72, streak)-.4*ss(.52, .7, blot)))
        rough = rough+look['stain']*((mid_n-.5)*.35+.2*ss(.5, .72, streak)); tone = np.maximum(tone, .15)
    res_ = {}
    def full(a, fill):
        o = np.empty((res*res,)+a.shape[1:], 'f4'); o[:] = fill; o[idx] = a; return o.reshape(res, res, *a.shape[1:])
    pad = distance_transform_edt(~ok, return_distances=False, return_indices=True)
    spread = lambda a: a[pad[0], pad[1]]
    # grey-coated parts look a little worn where hands rub
    r = rough + (mid_n-.5)*.22 + (grain-.5)*.07; r = r+(.40-r)*(convex*.5); r = mix(r, .36+.25*fine, chip); r = mix(r, .82, np.clip(rust*painted+rust*.5*is_['steel'], 0, 1)); r = mix(r, .78, grime*.75); r = np.where(is_['screen'], .13+.25*grime, r); r = mix(r, .33, scr*.5*painted)
    if calm:
        r = rough+(film-.5)*.42+(brushed-.5)*.55+(mid_n-.5)*.10+(grain-.5)*.03; r = mix(r, .34+.2*fine, chip); r = mix(r, .84, rust); r = mix(r, .80, grime*.8); r = np.where(is_['screen'], .13+.25*grime, r); r = mix(r, r-.14, scr*painted); r = np.clip(r, .22, .92)
    for m_, _ in stain: r = mix(r, .7, m_*.8)
    m = metal*(1-rust*.7)*(1-grime*.55); m = mix(m, 1., chip*(1-rust*.8)*(1-grime*.5)); 
    aom = np.clip(ao**.9*(.45+.55*cav), 0, 1)
    os.makedirs(out, exist_ok=True)
    save = lambda a, n: Image.fromarray(np.clip(a*255+.5, 0, 255).astype('u1')).save('%s/%s' % (out, n), compress_level=1)
    save(spread(full(np.stack([aom, np.clip(r, .08, 1), np.clip(m, 0, 1)], 1), 0)), name+'_orm.png')
    # height in game units: paint film, chips, scratches, cast grain
    h = (grain-.5)*np.where(is_['dark'], .018, np.where(is_['rubber'], .012, .006))+(fine-.5)*.02*painted - chip*.045 - scr*.02 + rust*(fine-.5)*.09*painted - ss(.60, .8, blot)*.05*painted + weave*.035*zoom
    if calm: h = (grain-.5)*.0025+(fine-.5)*.006*painted-chip*.035-scr*.006+rust*(fine-.5)*.06*painted+weave*.035*zoom   # subtle: no sandblasted metal
    if 'relief' in look: h = h+np.where(is_['paint'], look['relief'](real), 0)*zoom   # own fine relief in units, for what is too small to model
    P = real; x, y, z = P.T; H = spread(full(h/zoom, 0)); px = np.median(np.linalg.norm(np.diff(L('pos'), axis=1)[ok[:, 1:] & ok[:, :-1]], axis=1)); print('INFO', name, 'units per texel %.4f' % px)
    dc = np.zeros_like(H); dr = np.zeros_like(H); dc[:, 1:-1] = (H[:, 2:]-H[:, :-2])/2/px; dr[1:-1] = (H[2:]-H[:-2])/2/px
    n = np.stack([-dc, -dr, np.ones_like(H)], -1); n[..., :2] = np.clip(n[..., :2]*.8, -.9, .9); n /= np.linalg.norm(n, axis=-1, keepdims=True); save(n*.5+.5, name+'_n.png')   # green points down the image, as the engine reads it
    save(spread(full(np.where(is_['lamp'], 1., 0)[:, None]*(glow(real) if callable(glow) else np.array(glow, 'f4'))+scrl[:, None]*np.array([.12, .62, .55], 'f4'), 0)), name+'_glow.png')
    prints = []
    for text, side, at, zc, high, colour in decals:   # screen printed lettering, read from the outside
        k = 'xyz'.index(side[1]); s = 1 if side[0] == '+' else -1; run = (y if k == 0 else -x if k == 1 else x)*s; up = y if k == 2 else z; on = painted | is_['lamp']*(k == 2 or 'print' in look); f = ImageFont.truetype(FONT, 160); b = f.getbbox(text); im = Image.new('L', (b[2]-b[0]+8, b[3]-b[1]+8)); ImageDraw.Draw(im).text((4-b[0], 4-b[1]), text, font=f, fill=255)
        a = np.asarray(im).astype('f4')/255; px_ = high/im.height; u = (run-at)/px_*1.12+im.width/2; w = (zc-up)/px_+im.height/2; inb = (N[:, k]*s > .8) & (u > 0) & (u < im.width-1) & (w > 0) & (w < im.height-1) & on & (~is_['accent'] | ('print' in look)); m_ = np.zeros_like(x); m_[inb] = a[w[inb].astype(int), u[inb].astype(int)]; prints.append((m_, lin(*colour)))
    for v in variants:
        c = base.copy(); pc = lin(*paint[v]); k = is_['paint']; c[k] = pc if zones is None else zones(v, real[k], pc)   # zones(variant, points, paint colour): several paint areas on one part, linear colours
        if isinstance(frame, dict): c[is_['frame']] = lin(*frame[v])
        lite = pc*.35+lin(150, 150, 146)*.4 if v else pc*.38
        c = np.where(band[:, None], mix(np.broadcast_to(pc*.42, c.shape).copy(), pc*1.05 if not v else lite, np.where(y > 9.5, stripes, arrow)), c)
        for m_, colour in prints: c = mix(c, np.broadcast_to(colour, c.shape).copy(), m_*(.82+.18*fine))
        c = c*tone[:, None]*(1-.35*is_['paint']*(1-weave) if soft else 1)[:, None] if soft else c*tone[:, None]
        c = mix(c, c*.62, halo*(1-chip)*painted); c = mix(c, metalc, chip); c = mix(c, metalc*.8, scr*(.22 if calm else .6*ss(.4, .55, mid_n))*painted); c = mix(c, rustc, rust*np.where(painted, .85, .35)*~is_['rubber']); c = mix(c, dirt, grime*np.where(is_['lamp'] | is_['screen'], .3, .72)); 
        for m_, colour in stain: c = mix(c, np.broadcast_to(colour, c.shape)*(.7+.6*fine[:, None]), m_)
        dust = ss(.55, 1, N[:, 2])*.25+low*.10; c = mix(c, lin(72, 62, 50), dust*ss(.35, .65, mid_n))
        if calm: c = mix(c, c*lin(214, 178, 140)*1.25, where*.40*(1-chip))   # rusty water has run over the paint there
        if calm: c = np.clip(c, .0016, .69)   # .02 to .85 in sRGB
        save(srgb(spread(full(c, 0))), name+v+'_d.png')
if __name__ == '__main__': make(sys.argv[1], int(sys.argv[2]), variants=sys.argv[3].split(',') if len(sys.argv) > 3 else ('',))
