#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes the picture set of the hangar rock from nothing but noise: colour, normals (green down) and AO/roughness/metal.

  rocktex.py --out D3R_folder [--size 4096]

It repeats seamlessly and covers 240 units (hangar.py), about 17 texels to a unit; the game's own rock has 0.8."""
import argparse, os, sys
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, zoom
from scipy.spatial import cKDTree
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import dds
# name, units one repeat covers, colour of the finished picture (the first line of main draws grey-brown rock)
LOOKS = {'hangar': ('hangarrock', 240., (.40, .335, .315)), 'mars': ('marsrock', 300., (.94, .90, .93))}

def field(n, slope, lo, hi, seed, stretch=1.):
    """seamless noise with waves between lo and hi per repeat, about -1..1"""
    r = np.random.default_rng(seed); f = np.fft.rfft2(r.normal(size=(n, n)).astype('f4')); y = np.fft.fftfreq(n, 1/n)[:, None]/stretch; x = np.fft.rfftfreq(n, 1/n)[None]; k = np.hypot(x, y); g = np.where((k >= lo) & (k <= hi), np.maximum(k, 1e-3)**-slope, 0)
    o = np.fft.irfft2(f*g, (n, n)).astype('f4'); return o/(o.std()*2.2)

def cells(n, count, seed, warp, flat):
    """broken faces: height -1..1, distance to the next crack 0..1, a random number per face"""
    r = np.random.default_rng(seed); ny = max(2, round(count*flat)); g = np.stack(np.meshgrid(np.arange(count), np.arange(ny), indexing='xy'), -1).reshape(-1, 2); s = np.array([count, ny]); c = (g+r.random(g.shape)) % s
    x = (np.arange(n)+.5)/n; X, Y = np.meshgrid(x, x); q = np.stack([(X+warp[0])*count, (Y+warp[1])*ny], -1).reshape(-1, 2) % s; d, i = cKDTree(c, boxsize=s).query(q.astype('f4'), 2, workers=-1); i0 = i[:, 0]
    v = q-c[i0]; v -= np.round(v/s)*s; t = r.normal(size=c.shape)*.75; h = np.clip(r.uniform(-.6, .6, len(c))[i0]+(v*t[i0]).sum(1), -1.2, 1.2); R = lambda a: a.reshape(n, n).astype('f4'); return R(h), R(d[:, 1]-d[:, 0]), R(r.random(len(c))[i0])

def main():
    a = argparse.ArgumentParser(); a.add_argument('--out', required=True); a.add_argument('--size', type=int, default=4096); a.add_argument('--look', choices=list(LOOKS)+['sand'], default='hangar'); o = a.parse_args(); n = o.size
    if o.look == 'sand': return sand(o.out, n//2)
    NAME, UNITS, tint = LOOKS[o.look]; NAME = 'd3r_models/city/'+NAME; m = n//2; blur = lambda x, s: gaussian_filter(x, s*n/4096, mode='wrap')
    up = lambda x: np.asarray(Image.fromarray(np.pad(x, 8, mode='wrap')).resize((n+32, n+32), Image.BICUBIC))[16:-16, 16:-16]
    W = [field(m, 1.6, 1, 60, 5+k)*.018 for k in range(2)]; A = [up(x) for x in cells(m, 6, 1, W, 1.7)]; B = [up(x) for x in cells(m, 17, 2, [w*.8 for w in W], 1.8)]; C = [up(x) for x in cells(m, 52, 3, [w*.6 for w in W], 1.6)]
    big, mid, grit = field(n, 1.8, 2, 200, 21, 1.3), field(n, 1.55, 10, 700, 22, 1.2), field(n, .8, 260, 1500, 23); vein = np.exp(-(field(n, 1.7, 2, 260, 24, 1.4)/.028)**2)
    crack = lambda c, w: np.exp(-(np.maximum(c, 0)/w)**2)
    H = 2.6*A[0]+1.5*B[0]+.55*C[0]+2.2*big+1.0*mid+.05*grit-.7*crack(A[1], .02)*(A[2] > .65)-.35*crack(B[1], .03)*(B[2] > .6)-.10*crack(C[1], .05)*(C[2] > .5)      # units
    H = .75*H+.25*blur(H, 3); px = UNITS/n; gx = (np.roll(H, -1, 1)-np.roll(H, 1, 1))/(2*px); gy = (np.roll(H, -1, 0)-np.roll(H, 1, 0))/(2*px); s = .75; N = np.stack([-gx*s, -gy*s, np.ones_like(H)], -1); N /= np.linalg.norm(N, axis=-1, keepdims=True)      # green points down the picture
    hollow = sum(w*np.clip((blur(H, r)-H)/k, 0, 1) for w, r, k in ((.30, 60, 1.6), (.35, 18, .7), (.25, 5, .25))); ridge = np.clip((H-blur(H, 9))/.35, 0, 1); ao = np.clip(1-1.15*hollow, .18, 1)
    lerp = lambda a, b, t: a+(np.asarray(b, 'f4')-a)*t[..., None]; dust = np.clip(.5+.9*field(n, 1.5, 2, 120, 31)+1.1*hollow-.5, 0, 1)
    col = np.broadcast_to(np.array([92, 80, 70], 'f4'), (n, n, 3)); col = lerp(col, [70, 67, 66], np.clip(A[2]*1.1-.2+.5*big, 0, 1)*.8); col = lerp(col, [112, 88, 66], np.clip(B[2]*1.4-.75+.4*mid, 0, 1)*.7); col = col*(1+.16*(C[2]-.5)+.13*mid+.10*grit)[..., None]
    col = lerp(col, [124, 78, 48], dust*.55); col = lerp(col, [150, 140, 128], ridge*.38); col = lerp(col, [150, 138, 122], vein*np.clip(field(n, 1.5, 1, 20, 33)+.1, 0, 1)*.6); fleck = np.clip((field(n, .1, 500, 1500, 35)-1.15)*3, 0, 1); col = lerp(col, [182, 176, 166], fleck*.5); col = col*(.72+.28*ao)[..., None]
    wet = np.clip(field(n, 1.7, 1, 40, 37, .3)*1.2-.55, 0, 1)*(1-dust); rough = np.clip(.88+.06*dust-.08*ridge+.05*mid-.26*wet-.2*fleck, .5, .97); col = col*(1-.30*wet)[..., None]
    if o.look == 'mars': col = lerp(col, [150, 104, 76], np.clip(.3+.8*N[..., 1]+.35*mid, 0, 1)*.4)      # red dust lies on what faces up
    finish(o.out, NAME, H, N, col*np.array(tint, 'f4'), ao, rough)

def finish(out, name, H, N, col, ao, rough):
    P = lambda x: Image.fromarray(np.clip(x+.5, 0, 255).astype('u1')); maps = {'_d': (P(col), dds.TD_DIFFUSE), '_n': (P(N*127+128), dds.TD_BUMP), '_orm': (P(np.stack([ao, rough, np.zeros_like(ao)], -1)*255), dds.TD_SPECULAR)}
    print(name, 'mean colour', col.mean((0, 1)).round(), 'height', H.min().round(1), H.max().round(1)); size = 0
    for k, (im, depth) in maps.items(): size += dds.write(os.path.join(out, dds.cache_name(name+k)), im, depth)
    print('video memory %d MB' % (size/1048576)); w = Image.new('RGB', (3*768, 768)); [w.paste(im.resize((768, 768), Image.LANCZOS), (768*i, 0)) for i, (im, _) in enumerate(maps.values())]; w.save(os.path.join(out, '..', os.path.basename(name)+'.png'))

def sand(out, n, units=160.):
    """red Martian sand: wind ripples, small stones, grain"""
    y, x = np.mgrid[:n, :n]/n; t = 2*np.pi; bend = field(n, 2.2, 1, 9, 51)*.55+field(n, 1.8, 6, 40, 52)*.10; w = np.sin(t*(18*y+3*x+bend*1.6)); ripple = (np.abs(.5+.5*w)**1.6).astype('f4')*np.clip(.65+.6*field(n, 2, 1, 6, 53), .1, 1)
    big, mid, grain = field(n, 2, 1, 12, 54), field(n, 1.4, 12, 200, 55), field(n, .2, 300, 1000, 56); r = np.random.default_rng(57); stones = np.zeros((n, n), 'f4'); shade = np.zeros((n, n), 'f4')
    for _ in range(3200):
        q = 1.2+r.pareto(2.6)*2.2; q = min(q, 17.); k = int(q*1.5)+3; cy, cx = r.integers(0, n, 2); a = np.arange(-k, k+1); yy, xx = np.meshgrid(a, a, indexing='ij'); g = r.random()*t; u, v = xx*np.cos(g)+yy*np.sin(g), (yy*np.cos(g)-xx*np.sin(g))*r.uniform(1.1, 1.7)
        h = np.sqrt(np.clip(1-(u*u+v*v)/q/q, 0, 1))*q*units/n*.9; i = np.ix_((cy+a) % n, (cx+a) % n); m = h > stones[i]; stones[i] = np.maximum(stones[i], h); shade[i] = np.where(m, r.uniform(.25, 1), shade[i])
    H = 1.0*ripple+.5*big+.10*mid+.03*grain; H = np.maximum(H, stones*.9+gaussian_filter(H, 6, mode='wrap')*(stones > 0)); px = units/n; gx = (np.roll(H, -1, 1)-np.roll(H, 1, 1))/(2*px); gy = (np.roll(H, -1, 0)-np.roll(H, 1, 0))/(2*px); N = np.stack([-gx*.8, -gy*.8, np.ones_like(H)], -1); N /= np.linalg.norm(N, axis=-1, keepdims=True)
    hollow = np.clip((gaussian_filter(H, 7, mode='wrap')-H)/.35, 0, 1); ao = np.clip(1-.7*hollow, .3, 1); lerp = lambda a, b, t: a+(np.asarray(b, 'f4')-a)*t[..., None]
    col = np.broadcast_to(np.array([112, 68, 42], 'f4')*.86, (n, n, 3)); col = lerp(col, [80, 47, 31], np.clip(1-ripple*1.4, 0, 1)*.45); col = lerp(col, [118, 77, 49], np.clip(.4+.6*big, 0, 1)*.4); col = col*(1+.10*mid+.10*grain)[..., None]; s = np.clip(stones*4, 0, 1); col = lerp(col, [82, 58, 46], s*.8)*(1-.35*s*(1-shade))[..., None]; col = col*(.75+.25*ao)[..., None]
    finish(out, 'd3r_models/city/marssand', H, N, col, ao, np.clip(.93-.18*s+.04*mid, .5, .98))

if __name__ == '__main__': main()
