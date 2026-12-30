#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Fine surface detail for the pack that rebuild.py makes: pores and creases on skin, weave on cloth, scratches and chipped
edges on armour, hide on monsters.

python detail.py --files zz_d3r_monsters.pk4_files --d3r WORK [--newer WORK2] --out zz_d3r_monsters.pk4 [--only imp] [--jobs 4]

The upscaled textures are smooth up close, because the 2004 pictures never held anything finer. The detail is generated, follows
what the surface is (found from the material's name and its colour and metalness) and goes into the normal map, the colour and the
roughness together, so that it reacts to light instead of looking painted on. Everything gets names of its own under
d3r_models/monsters, so the texture pack can keep improving its pictures without undoing this. --newer names a second work folder
whose pictures are used first. Run it on a fresh rebuild: it refuses a folder it has already treated.
Needs numpy, scipy and pillow.
"""
import argparse, glob, os, re, sys, time, zipfile, zlib
from concurrent.futures import ProcessPoolExecutor
import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import gaussian_filter, map_coordinates
from scipy.spatial import cKDTree
sys.path[:0] = [os.path.dirname(os.path.dirname(os.path.abspath(__file__)))]
import dds

blur = lambda a, s: gaussian_filter(a, s, mode='wrap')
step = lambda a, lo, hi: np.clip((a-lo)/(hi-lo), 0, 1)

def noise(rng, h, w, size):
    """tiling noise with features of about size texels, deviation 1"""
    a = rng.standard_normal((h, w)).astype('f4'); a = blur(a, size/2.5)-blur(a, size/1.2); return a/a.std()

def cells(rng, h, w, size):
    """distance to the border between random cells, 0 on it, in texels: creases of skin and hide"""
    n = max(8, int(h*w/size**2)); p = rng.random((n, 2))*(h, w); p = np.concatenate([p+(i*h, j*w) for i in(-1, 0, 1) for j in(-1, 0, 1)]); p = p[((p > -4*size) & (p < np.array([h, w])+4*size)).all(1)]
    y, x = np.mgrid[:h:2, :w:2].astype('f4'); wob = [noise(rng, h, w, size)[::2, ::2]*size*.18 for _ in range(2)]
    d = cKDTree(p).query(np.stack([y+wob[0], x+wob[1]], -1).reshape(-1, 2), k=2, workers=1)[0]; d = ((d[:, 1]-d[:, 0])/2).reshape(y.shape).astype('f4')
    return np.asarray(Image.fromarray(d).resize((w, h), Image.BICUBIC))

def scratches(rng, h, w, count, longest):
    """thin lines, mostly short, in a few common directions"""
    im = Image.new('L', (w*2, h*2)); dr = ImageDraw.Draw(im); main = rng.random(4)*np.pi
    for _ in range(count):
        a = main[rng.integers(4)]+rng.normal(0, .35); l = longest*rng.random()**3+8; x, y = rng.random(2)*(w*2, h*2); c = rng.normal(0, .12); q = [(x, y)]
        for _ in range(6): x += np.cos(a)*l/3; y += np.sin(a)*l/3; a += c/3; q.append((x, y))
        dr.line(q, fill=int(70+185*rng.random()**2), width=int(rng.choice([1, 1, 1, 2, 3])))
    return np.asarray(im.resize((w, h), Image.LANCZOS)).astype('f4')/255

def kind(name):
    n = name.lower()
    if re.search('sentry|helmet|goggles|_metal|security/|marine/|player/body|player/arm|/weapons/|/armor/|sabaoth|cyberdemon', n): return 'armour'
    if '/mapobjects/' in n: return 'hide' if re.search('corpses|meat|labimp|torso|deadimp|zombie|hellknight|puddle|hanging|goo|mummy|spout', n) else 'bone'
    if re.search('head|hsarge|poppy', n) and '/monsters/' not in n: return 'face'
    if '/characters/' in n or re.search('/zombie/|zsec', n): return 'cloth'
    return 'hide'

def raw(rng, d, orm, name):
    """torn flesh and bare bones. The 2004 pictures are nearly black and leave all brightness to a shine map, which physical materials
    don't have: so the flesh is lifted and wet, and where a skeleton's bones stand proud of the hollows they show through the blood"""
    orm = orm.copy(); h, w = d.shape[:2]; wet = step(d[..., 0]-1.6*np.maximum(d[..., 1], d[..., 2]), 0, .10)
    if not re.search('gibmaster|brain', name):
        d = d**.76
        if '/skeleton/' in name:
            bone = step(blur(orm[..., 0], 2), .55, .88)*np.clip(.42+.28*noise(rng, h, w, w/14)+.10*noise(rng, h, w, w/70), .05, .78); d = d*(1-bone[..., None])+np.array([.57, .47, .38], 'f4')*(.7+.9*d[..., :1])*bone[..., None]; wet *= 1-.45*bone
    orm[..., 1] *= 1-.62*wet; return np.clip(d, 0, 1), orm

def treat(d, orm, nrm, name):
    """colour, ORM (0..1) and the slopes to add to the normal map"""
    h, w = d.shape[:2]; rng = np.random.default_rng(zlib.crc32(name.split('/')[-1].lstrip('d').encode())); k = kind(name); s = w/2048 if k != 'face' else w/1024
    if re.search('/gibs/|/skeleton/|/hound', name): d, orm = raw(rng, d, orm, name)
    lum = d @ np.array([.3, .59, .11], 'f4'); top, low = d.max(2), d.min(2); sat = (top-low)/np.maximum(top, .02); warm = (d[..., 0] >= d[..., 1]) & (d[..., 1] >= d[..., 2]*.94)
    dead = '/zombie' in name or 'zsec' in name; soft = lambda m: blur(m.astype('f4'), 2.5)
    skin = soft(warm & (sat < (.6 if dead else .5)) & (blur(lum, 3) > (.27 if dead else .42))) if k != 'hide' else np.zeros((h, w), 'f4')
    metal = step(orm[..., 2], .25, .6); rest = np.clip(1-skin, 0, 1)
    armour = rest if k == 'armour' else rest*metal; cloth = rest-armour if k == 'cloth' else 0*rest; hide = rest-armour if k == 'hide' else 0*rest; bone = rest-armour if k == 'bone' else 0*rest
    if k == 'face': rest = rest*0; armour = rest; cloth = rest     # what is not skin on a face is hair, eyes and mouth: left alone
    # convex edges and hollows, from the normal map (green down)
    nx, ny = blur(nrm[..., 0], 1.5*s), blur(nrm[..., 1], 1.5*s); bend = (np.gradient(nx, axis=1)+np.gradient(ny, axis=0))/s; edge, pit = np.maximum(bend, 0), np.maximum(-bend, 0)
    big = noise(rng, h, w, 90*s); mid = noise(rng, h, w, 14*s); fine = noise(rng, h, w, 3.2*max(s, .6))
    c = d+(d-blur(d.transpose(2, 0, 1), (0, 3*s, 3*s)).transpose(1, 2, 0))*.6; c = np.clip(c, 0, 1); r, m, ao = orm[..., 1].copy(), orm[..., 2].copy(), orm[..., 0].copy(); H = np.zeros((h, w), 'f4')
    if skin.max() > .1:
        pore = np.maximum(noise(rng, h, w, 6*s)-.9, 0); pore = np.minimum(pore, 1.6); crease = np.exp(-cells(rng, h, w, 10*s)/(1.0*s)); amt = np.clip(.75+.35*big, .25, 1.3)
        H += skin*amt*(-.16*pore-.10*crease+.04*fine)*s; tone = 1-skin*(.10*pore+.055*crease)*amt; c *= tone[..., None]
        flush = skin*np.clip(.6*big+.5*mid, -1.5, 1.5); c *= 1+flush[..., None]*np.array([.012, -.018, -.015], 'f4'); r += skin*(.07*pore+.04*crease-.03*big)
    if cloth.max() > .1:
        y, x = np.mgrid[:h, :w].astype('f4'); p = max(5.2*s, 3.2); u, v = x/p+.05*mid+.5*big, y/p+.05*noise(rng, h, w, 14*s)+.5*noise(rng, h, w, 90*s); over = (np.floor(u)+np.floor(v)) % 2 == 0
        thread = np.where(over, np.abs(np.sin(np.pi*u)), np.abs(np.sin(np.pi*v)))**.7; wear = np.clip(edge*9+.25*big, 0, 1); lines = np.where(over, mid, noise(rng, h, w, 40*s))
        H += cloth*(.55*thread+.08*fine)*max(s, .6); c *= (1-cloth*(.17*(1-thread)-.035*lines-.03*fine))[..., None]; c += (cloth*wear*.07)[..., None]*(c+.08); r += cloth*(.05*(1-thread)+.03*fine); m *= 1-cloth
    if armour.max() > .1:
        scr = scratches(rng, h, w, int(2400*h*w/2048**2), 150*s*2); keep = step(big, -.6, 1.2); scr = scr*(.35+.65*keep); chip = step(np.minimum(edge*5*s**.5, .5)+.17*noise(rng, h, w, 26*s)+.10*mid+.06*fine+.10*big, .54, .74); chip = np.maximum(chip, step(mid+.5*fine+.4*big, 3.0, 3.25))
        bare = np.clip(np.maximum(chip, step(scr, .55, .8)*.8), 0, 1)*armour; steel = np.array([.30, .29, .27], 'f4')*(1+.15*mid[..., None]+.08*fine[..., None]); c = c*(1-bare[..., None]*.75)+steel*bare[..., None]*.75; c += (armour*scr*(1-bare)*.16)[..., None]
        grime = armour*np.clip(step(pit*6*s**.5+.14*mid+.12*big, .15, .7), 0, 1); c = c*(1-grime[..., None]*.50)+np.array([.10, .075, .05], 'f4')*(grime[..., None]*.50)
        m = np.maximum(m*(1-grime*.7), bare*.95); r += armour*(.06*mid*.5+.05*big*.6+.03*fine)-bare*(r-.34)*.8-armour*scr*(1-bare)*.08+grime*.12; H += armour*(-.55*blur(chip, .6)-.5*scr+.05*fine+.05*mid)*s
    if hide.max() > .1:
        a, b = cells(rng, h, w, 30*s), cells(rng, h, w, 11*s); amt = np.clip(.8+.35*big, .3, 1.4); c1, c2 = np.exp(-a/(2.2*s)), np.exp(-b/(1.1*s)); pore = np.minimum(np.maximum(noise(rng, h, w, 5*s)-1, 0), 1.5)
        H += hide*amt*(-.80*c1-.32*c2-.22*pore+.08*fine)*s; c *= (1-hide*amt*(.16*c1+.10*c2+.08*pore))[..., None]; c *= 1+(hide*np.clip(big, -1.5, 1.5))[..., None]*np.array([.035, -.01, -.02], 'f4'); r += hide*(.10*c1+.06*c2-.05*np.clip(big, -1, 1)); ao *= 1-hide*.18*c1
    if bone.max() > .1:   # old bone and carved stone: pits, chipped edges, a few long cracks and dirt in the hollows
        crack = np.exp(-cells(rng, h, w, 150*s)/(1.2*s))*step(big+.5*mid, .1, 1.1); pits = np.minimum(np.maximum(noise(rng, h, w, 7*s)-1.1, 0), 1.6); chips = step(edge*6*s**.5+.20*mid+.08*fine, .45, .85); dirt = step(pit*6*s**.5+.14*mid+.12*big, .15, .8)
        H += bone*(-1.1*crack-.35*pits-.35*blur(chips, .8)+.12*fine+.18*mid)*s; c *= (1-bone*(.45*crack+.14*pits+.035*np.clip(-mid, 0, 2)))[..., None]; c = c*(1+.28*(bone*chips)[..., None]); c = c*(1-.38*(bone*dirt)[..., None])+np.array([.05, .035, .022], 'f4')*(.38*(bone*dirt)[..., None]); r += bone*(.10*crack+.06*pits+.07*dirt+.04*fine-.05*chips); ao *= 1-bone*.35*crack
    slope = np.stack([np.gradient(H, axis=1), np.gradient(H, axis=0)], -1)
    return np.clip(c, 0, 1), np.clip(np.stack([ao, r, m], -1), 0, 1), slope*1.6

def decode(im):
    q = np.asarray(im.convert('RGBA')).astype('f4')
    if im.format == 'DDS': q = q[..., [3, 1, 2]]     # RXGB: dds.py keeps x in the alpha block
    n = q[..., :3]/127.5-1; n[..., 2] = np.sqrt(np.maximum(1-n[..., 0]**2-n[..., 1]**2, .01)); return n

def add(n, slope):
    """green points down the picture, so both slopes tilt the normal the same way"""
    q = np.stack([n[..., 0]/n[..., 2]-slope[..., 0], n[..., 1]/n[..., 2]-slope[..., 1], np.ones(n.shape[:2], 'f4')], -1); return q/np.linalg.norm(q, axis=2, keepdims=True)

def picture(roots, name, size=None):
    for r in roots:
        p = os.path.join(r, 'files', *name.split('/'))+'.tga'
        if os.path.exists(p): im = Image.open(p).convert('RGB'); s = size or (min(im.width, 2048), min(im.height, 2048)); return im if im.size == s else im.resize(s, Image.LANCZOS)

def cut_out(text):
    """pictures whose alpha channel cuts holes into the surface (sights, chains, wings)"""
    return {re.sub(r'\.tga$', '', m[1]) for s in re.findall(r'\{[^{}]*\}', text) if re.search(r'(?i)blend\s+diffusemap', s) and re.search(r'(?i)alphatest', s) and (m := re.search(r'(?i)\bmap\s+(\S+)', s))}

def alpha(roots, name, size):
    for r in roots:
        p = os.path.join(r, 'files', *name.split('/'))+'.tga'
        if os.path.exists(p): im = Image.open(p); return im.getchannel('A').resize(size, Image.LANCZOS) if im.mode == 'RGBA' else None

def job(a):
    files, roots, col, orm, bumps, holes = a; t = time.time(); d = picture(roots, col); o = picture(roots, orm, d.size) if d else None
    if o is None: return col, 'no picture'
    f = lambda im: np.asarray(im).astype('f4')/255; maps = [os.path.join(files, dds.cache_name(b+'.tga')) for b, _ in bumps]; src = picture(roots, col[:-2]+'_n', d.size); ref = decode(src or Image.open(maps[0]))
    if ref.shape[:2] != (d.height, d.width): ref = np.stack([np.asarray(Image.fromarray(ref[..., i]).resize(d.size, Image.BICUBIC)) for i in range(3)], -1)
    c, q, slope = treat(f(d), f(o), ref, col); im8 = lambda x: Image.fromarray((x*255+.5).clip(0, 255).astype('u1')); new = bumps[0][0].rsplit('/', 1)[0]+'/'+'_'.join(col.split('/')[-2:])
    c = im8(c); h = alpha(roots, col, c.size) if holes else None; c.putalpha(h) if h else None
    dds.write(os.path.join(files, dds.cache_name(new+'.tga')), c, dds.TD_DIFFUSE); dds.write(os.path.join(files, dds.cache_name(new[:-2]+'_orm.tga')), im8(q), dds.TD_SPECULAR)
    for (b, to), p in zip(bumps, maps):
        n = decode(Image.open(p)); sl = slope
        if n.shape[:2] != sl.shape[:2]: sl = np.stack([np.asarray(Image.fromarray(sl[..., i]).resize((n.shape[1], n.shape[0]), Image.LANCZOS)) for i in range(2)], -1)
        dds.write(os.path.join(files, dds.cache_name(to+'.tga')), Image.fromarray((add(n, sl)*127.5+128).clip(0, 255).astype('u1')), dds.TD_BUMP)
    return col, '%s, %dx%d, %d normal maps, %.0f s' % (kind(col), *d.size, len(bumps), time.time()-t)

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument('--files', required=True); ap.add_argument('--d3r', required=True); ap.add_argument('--newer'); ap.add_argument('--out')
    ap.add_argument('--only', action='append', default=[]); ap.add_argument('--jobs', type=int, default=4); a = ap.parse_args(); mtr = glob.glob(os.path.join(a.files, 'materials', '00_d3r_*.mtr'))[0]; text = open(mtr).read()
    if 'detail.py' in text: sys.exit('this folder already has the detail')
    roots = [r for r in(a.newer, a.d3r) if r]; todo = {}; out = []; parts = re.split(r'(?m)^(?=models/\S+\n\{)', text)
    for b in parts:
        c = re.search(r'(?i)diffusemap\s+(d3r/\S+?_d)(?:\.tga)?\s', b) or re.search(r'(?i)blend\s+diffusemap\s+map\s+(d3r/\S+?_d)(?:\.tga)?\s', b); o = re.search(r'pbrMap\s+(\S+?_orm)(?:\.tga)?\s', b); n = re.search(r'(d3r_models/(?:monsters|weapons|rest|sets)/\S+?)\.tga', b)
        if c and o and n and (not a.only or any(x in b for x in a.only)):
            new = n[1].rsplit('/', 1)[0]+'/'+'_'.join(c[1].split('/')[-2:]); to = '%s_%s' % (new[:-2], n[1].split('/')[-1]); e = todo.setdefault(c[1], (o[1], {})); e[1][n[1]] = to
            b = b.replace(c[1], new).replace(o[1], new[:-2]+'_orm').replace(n[1]+'.tga', to+'.tga')
        elif b.startswith('models/'): print('left as it is:', b.split('\n')[0])
        out.append(b)
    print(len(todo), 'pictures', flush=True); holes = cut_out(text); jobs = [(a.files, roots, c, o, list(n.items()), c in holes) for c, (o, n) in todo.items()]; bad = 0
    with ProcessPoolExecutor(a.jobs) as ex:
        for i, (c, s) in enumerate(ex.map(job, jobs)): print('%d/%d %s: %s' % (i+1, len(jobs), c, s), flush=True); bad += s == 'no picture'
    if bad: sys.exit('%d pictures are missing: materials not changed' % bad)
    text = '// Fine detail added by detail.py\n'+''.join(out); open(mtr, 'w', newline='\n').write(text)
    if not a.out: return
    used = {dds.cache_name(x.lower()+'.tga').replace(os.sep, '/').lower() for x in re.findall(r'(d3r(?:_models)?/\S+?)(?:\.tga)?(?=[\s,)])', text)}
    with zipfile.ZipFile(a.out, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for d, _, names in os.walk(a.files):
            for x in sorted(names):
                p = os.path.join(d, x); q = os.path.relpath(p, a.files).replace(os.sep, '/')
                if x.endswith('.dds') and q.lower() not in used: continue
                z.write(p, q, zipfile.ZIP_STORED if x.endswith('.dds') else None)
    print('wrote %s, %.0f MB' % (a.out, os.path.getsize(a.out)/2**20))

if __name__ == '__main__': main()
