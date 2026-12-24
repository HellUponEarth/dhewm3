# Code Modification - D3R Texture Remaster
"""
maps.py - the image math of the D3R texture remaster: x4 upscaling that stays true to the original,
removing the light and shadow painted into the colour maps, and building the normal, occlusion,
roughness and metallic maps.

All images are float32 arrays, H x W x C, 0..1. Normal maps follow the engine's convention: x points
right and green points DOWN the image (the way R_HeightmapToNormalMap writes them; id's own _local maps
agree, which was checked by testing which sign makes them integrate to a surface).
"""

import numpy as np
from PIL import Image

SCALE = 4


# --- basics --------------------------------------------------------------------------------------------

def lum(rgb):
    return rgb[..., 0] * 0.2126 + rgb[..., 1] * 0.7152 + rgb[..., 2] * 0.0722


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def blur(a, sigma, wrap=True):
    """gaussian blur of an H x W (x C) array; done in the frequency domain, so any radius costs the same"""
    if sigma <= 0:
        return a
    if a.ndim == 3:
        return np.stack([blur(a[..., c], sigma, wrap) for c in range(a.shape[2])], -1)
    h, w = a.shape
    if not wrap:
        py, px = min(h, int(sigma * 3) + 1), min(w, int(sigma * 3) + 1)
        return blur(np.pad(a, ((py, py), (px, px)), "symmetric"), sigma)[py:py + h, px:px + w]
    fy = np.fft.fftfreq(h)[:, None]
    fx = np.fft.rfftfreq(w)[None]
    g = np.exp(-2.0 * (np.pi * sigma) ** 2 * (fx * fx + fy * fy))
    return np.fft.irfft2(np.fft.rfft2(a) * g, s=(h, w)).astype(np.float32)


def resize(a, w, h, wrap=True, method=Image.LANCZOS):
    """resamples each channel; wrap: the image tiles, so the filter sees the opposite edge"""
    if a.ndim == 2:
        return resize(a[..., None], w, h, wrap, method)[..., 0]
    sh, sw = a.shape[:2]
    if (sh, sw) == (h, w):
        return a
    p = 8 if min(sh, sw) >= 8 else 0
    # the border has to be a whole number of pixels on both sides
    px, py = p * max(1, sw // w), p * max(1, sh // h)
    px, py = min(px, sw), min(py, sh)
    qx, qy = int(round(px * w / sw)), int(round(py * h / sh))
    src = np.pad(a, ((py, py), (px, px), (0, 0)), "wrap" if wrap else "symmetric")
    out = [np.asarray(Image.fromarray(src[..., c].astype(np.float32)).resize((w + 2 * qx, h + 2 * qy), method))
           for c in range(a.shape[2])]
    return np.stack(out, -1)[qy:qy + h, qx:qx + w].astype(np.float32)


def normalize(n):
    return n / np.sqrt(np.maximum((n * n).sum(-1, keepdims=True), 1e-8))


# --- step 2: upscaling -----------------------------------------------------------------------------------

def stay_true(up, original, wrap, rounds=3):
    """back projection: corrects an upscaled image until scaling it down again gives the original, so the
    network may add detail but can't move, recolour or invent anything visible at the old size"""
    h, w = original.shape[:2]
    for _ in range(rounds):
        down = resize(up, w, h, wrap, Image.BOX)
        up = up + resize(original - down, up.shape[1], up.shape[0], wrap, Image.BICUBIC)
    return up


def upscale_color(rgb, net, wrap=True):
    h, w = rgb.shape[:2]
    base = resize(rgb, w * SCALE, h * SCALE, wrap)
    if net is None or min(h, w) < 8:
        return np.clip(base, 0.0, 1.0)
    # The network was trained on photos: Doom 3's near black pictures lose detail in it, so they are
    # brightened for the network and darkened again after it.
    gain = float(np.clip(0.75 / max(np.percentile(rgb, 98.0), 1e-3), 1.0, 6.0))
    ai = net(np.clip(rgb * gain, 0.0, 1.0), wrap) / gain
    clipped = (rgb * gain).max(-1, keepdims=True) > 1.0
    if clipped.any():
        m = resize(clipped.astype(np.float32), w * SCALE, h * SCALE, wrap)
        m = np.clip(blur(m, 2.0, wrap) * 2.0, 0.0, 1.0)
        ai = ai * (1.0 - m) + net(rgb, wrap) * m
    return np.clip(stay_true(ai, rgb, wrap), 0.0, 1.0)


def upscale_alpha(a, wrap=True):
    """cut-out masks keep a crisp edge: the smooth x4 edge is steepened around the middle"""
    up = np.clip(resize(a, a.shape[1] * SCALE, a.shape[0] * SCALE, wrap), 0.0, 1.0)
    hard = ((a < 0.1) | (a > 0.9)).mean()
    if hard > 0.8:
        up = np.clip((up - 0.5) * 2.5 + 0.5, 0.0, 1.0)
    return up


def upscale_normal(n01, net, wrap=True):
    """n01: 0..1 encoded normal map. Returns unit vectors at x4."""
    v = n01[..., :3] * 2.0 - 1.0
    empty = (v * v).sum(-1) < 0.25          # unused atlas areas
    v[empty] = (0.0, 0.0, 1.0)
    v = normalize(v)
    h, w = v.shape[:2]
    if net is None or min(h, w) < 8:
        return normalize(resize(v, w * SCALE, h * SCALE, wrap))
    up = net(v * 0.5 + 0.5, wrap) * 2.0 - 1.0
    up = stay_true(up, v, wrap)
    up[..., 2] = np.maximum(up[..., 2], 0.05)
    return normalize(up)


# --- heights and normals -----------------------------------------------------------------------------------

def height_from_normals(n):
    """integrates unit normals into heights in pixels (Frankot-Chellappa, tiling)"""
    z = np.maximum(n[..., 2], 0.15)
    p, q = -n[..., 0] / z, -n[..., 1] / z       # dh/dx, dh/drow
    h, w = p.shape
    fy = np.fft.fftfreq(h)[:, None] * 2 * np.pi
    fx = np.fft.rfftfreq(w)[None] * 2 * np.pi
    d = fx * fx + fy * fy
    d[0, 0] = 1.0
    H = (-1j * fx * np.fft.rfft2(p) - 1j * fy * np.fft.rfft2(q)) / d
    H[0, 0] = 0.0
    return np.fft.irfft2(H, s=(h, w)).astype(np.float32)


def normals_from_height(hgt):
    dx = (np.roll(hgt, -1, 1) - np.roll(hgt, 1, 1)) * 0.5
    dy = (np.roll(hgt, -1, 0) - np.roll(hgt, 1, 0)) * 0.5
    return normalize(np.stack([-dx, -dy, np.ones_like(hgt)], -1)).astype(np.float32)


def add_normals(a, b):
    """detail b on top of a"""
    return normalize(np.stack([a[..., 0] + b[..., 0], a[..., 1] + b[..., 1], a[..., 2]], -1))


def height_from_color(rgb, wrap=True):
    """a guess at the shape for textures that never had a normal map: dark lines and pits are deep. Built
    from several sizes of detail; large ones count less, because large dark areas are paint, not depth."""
    L = np.log(lum(rgb) + 0.02)
    L = L - blur(L, max(L.shape) / 12.0, wrap)
    L = np.tanh(L / (2.5 * L.std() + 1e-4))
    out = np.zeros_like(L)
    prev = L
    for sigma, weight in ((1.0, 0.35), (2.0, 0.7), (4.0, 1.2), (8.0, 1.6), (16.0, 1.6)):
        if sigma * 4 > max(L.shape):
            break
        cur = blur(L, sigma, wrap)
        out += (prev - cur) * weight
        prev = cur
    return out * 2.2


def detail_normals(rgb, strength, wrap=True):
    """the fine grain of the x4 colour map (scratches, pores, chips) as small bumps; x4 of a 2004 normal
    map alone has none"""
    L = np.log(lum(rgb) + 0.03)
    hp = L - blur(L, 3.0, wrap)
    s = max(float(hp.std()), 0.03)
    return normals_from_height(np.tanh(hp / (3.0 * s)) * 3.0 * s * strength)


# --- step 4: occlusion ------------------------------------------------------------------------------------

def occlusion(hgt, radius, dirs=8, wrap=True):
    """how much of the sky each point sees: the highest thing in each direction within radius pixels"""
    if not wrap:
        r = min(int(radius) + 1, min(hgt.shape))
        return occlusion(np.pad(hgt, r, "symmetric"), radius, dirs)[r:-r, r:-r]
    acc = np.zeros_like(hgt)
    steps = np.unique(np.round(np.geomspace(1.0, max(2.0, radius), 9)).astype(int))
    for k in range(dirs):
        a = 2 * np.pi * (k + 0.5) / dirs
        horizon = np.zeros_like(hgt)
        for s in steps:
            dx, dy = int(round(np.cos(a) * s)), int(round(np.sin(a) * s))
            if dx == 0 and dy == 0:
                continue
            slope = (np.roll(hgt, (-dy, -dx), (0, 1)) - hgt) / np.hypot(dx, dy)
            # far things fade out instead of switching off at the radius
            horizon = np.maximum(horizon, slope * (1.0 - 0.7 * s / radius))
        acc += horizon / np.sqrt(1.0 + horizon * horizon)
    return np.clip(1.0 - acc / dirs, 0.0, 1.0)


# --- step 3: taking light and shadow out of the colour map -----------------------------------------------------

def delight(rgb, n, ao, tiles=True, strength=1.0, wrap=True):
    """Removes painted-in light and occlusion. The surface shape is known (normals, occlusion), so the
    part of the picture's brightness that the shape explains is light; what it doesn't explain is the
    material's own colour (paint, rust, lettering) and stays.

    1. fit log brightness = light from above/the side * normal + occlusion + edge highlights + rest;
    2. divide the fitted part out;
    3. lift what is still darker than its surroundings inside creases;
    4. even out slow gradients over the whole tile (only tiling textures, half strength).
    Real holes (black and deep) stay dark: nothing in the engine could darken them again under a lamp."""
    L0 = np.log(lum(rgb) + 0.01)
    size = max(rgb.shape[:2])
    H, W = L0.shape
    lao = np.log(np.clip(ao, 0.05, 1.0))
    curv = np.tanh(blur(ao, 1.5, wrap) * 0 + (blur(n[..., 0], 1.0, wrap) - np.roll(blur(n[..., 0], 1.0, wrap), 2, 1)
                   + blur(n[..., 1], 1.0, wrap) - np.roll(blur(n[..., 1], 1.0, wrap), 2, 0)))   # > 0 on raised edges
    feats = [lao, blur(lao, 4.0, wrap), n[..., 0], n[..., 1], n[..., 2], curv]
    sigma = size / 10.0
    y = L0 - blur(L0, sigma, wrap)
    X = np.stack([f - blur(f, sigma, wrap) for f in feats], -1)
    step = max(1, size // 256)
    ys, Xs = y[::step, ::step].ravel(), X[::step, ::step].reshape(-1, len(feats))
    scale = Xs.std(0) + 1e-4
    Xs = Xs / scale
    w = np.ones_like(ys)
    b = np.zeros(len(feats))
    for _ in range(4):      # robust: lettering and paint must not steer the fit
        A = (Xs * w[:, None]).T @ Xs + np.eye(len(feats)) * 0.02 * len(ys)
        b = np.linalg.solve(A, (Xs * w[:, None]).T @ ys)
        b[:2] = np.maximum(b[:2], 0.0)      # less sky never makes a surface brighter
        b[4] = max(b[4], 0.0)
        r = np.abs(ys - Xs @ b)
        w = 1.0 / (1.0 + (r / (1.5 * np.median(r) + 1e-4)) ** 2)
    fit = (X / scale) @ b
    fit = np.clip(fit, -1.6, 0.7)
    hole = smoothstep(0.035, 0.012, lum(rgb)) * smoothstep(0.75, 0.45, ao)
    L = L0 - fit * strength * (1.0 - hole)

    crease = smoothstep(0.92, 0.6, ao) * (1.0 - hole)
    around = blur(L * ao * ao, 6.0 * size / 1024.0 + 3.0, wrap) / np.maximum(blur(ao * ao, 6.0 * size / 1024.0 + 3.0, wrap), 1e-3)
    L = L + crease * np.maximum(around - L, 0.0) * 0.7 * strength

    if tiles:
        slow = blur(L, size / 6.0, wrap)
        L = L - (slow - slow.mean()) * 0.5 * strength

    gain = (np.exp(L)) / (np.exp(L0))
    out = rgb * np.clip(gain, 0.4, 4.0)[..., None]
    # same average brightness as before: the light left the texture, the room stays as dark
    out *= lum(rgb).mean() / max(float(lum(out).mean()), 1e-4)
    return np.clip(out, 0.0, 1.0).astype(np.float32)


# --- step 4: roughness and metal ---------------------------------------------------------------------------

# class: (can be metal, dullest roughness, glossiest roughness). The ends are measured values from
# physicallybased.info (CC0): cast iron .. rust, concrete .. brick, skin .. wet, PVC .. tire, and so on;
# glossy ends are raised where a perfect mirror would only give single white pixels.
CLASSES = {
    "metal":     (True, 0.85, 0.30), "ricochet":  (True, 0.85, 0.30),
    "stone":     (False, 1.0, 0.55), "flesh":     (False, 0.75, 0.25),
    "wood":      (False, 1.0, 0.55), "cardboard": (False, 1.0, 0.60),
    "liquid":    (False, 0.2, 0.03), "glass":     (False, 0.3, 0.03),
    "plastic":   (False, 0.7, 0.25), "generic":   (False, 0.9, 0.40),
}


def roughness_metal(cls, color, spec, n, wrap=True):
    """color: the de-lit colour map, spec: the x4 specular map or None. Doom 3 kept bare metal bright in the
    specular map: that decides where metal is bare, and how polished."""
    can_metal, dull, gloss = CLASSES.get(cls, CLASSES["generic"])
    L = lum(color)
    if spec is not None:
        s = np.clip(lum(spec), 0.0, 1.0)
    else:
        # no specular map: brighter-than-average, less coloured parts are the worn, shinier ones
        s = np.clip(0.12 + (L - blur(L, 12.0, wrap)) * 0.8, 0.0, 0.5)
    g = np.power(s, 0.6)
    rough = dull + (gloss - dull) * g
    # detail too fine to see far away still scatters light
    rough = rough + np.clip((1.0 - blur(n[..., 2], 1.0, wrap)) * 0.5, 0.0, 0.15)
    metal = np.zeros_like(L)
    if can_metal and spec is not None:
        # a surface is metal or it isn't: decided on areas, not on every painted scratch, with a short
        # transition where wear shows through paint
        k = max(L.shape) / 512.0
        metal = smoothstep(0.16, 0.30, blur(s, 3.0 * k, wrap) * 0.7 + s * 0.3)
        mx, mn = color.max(-1), color.min(-1)
        sat = blur((mx - mn) / np.maximum(mx, 1e-3), 1.0, wrap)
        warm = np.clip((color[..., 0] - color[..., 2]) / np.maximum(mx, 1e-3), 0.0, 1.0)
        paint = smoothstep(0.35, 0.6, sat)          # strong colour = paint or rust, never bare steel
        metal *= 1.0 - paint
        rough = np.maximum(rough, paint * smoothstep(0.3, 0.6, warm) * 0.8)
    return np.clip(rough, 0.03, 1.0).astype(np.float32), metal.astype(np.float32)


def base_color(color, spec, metal, wrap=True):
    """a metal takes its colour from this map, but Doom 3 kept a metal's brightness in the specular map and
    painted the colour map dark: bare metal gets the brightness of both, or it would turn black"""
    if spec is None or metal.max() <= 0.0:
        return color
    m = metal[..., None]
    # the average brightness of the area, so scratches and edge highlights painted into the specular
    # map don't become glowing lines
    lit = np.clip(color + blur(spec, 8.0 * max(metal.shape) / 512.0, wrap) * 0.45, 0.0, 0.7)
    return color * (1.0 - m) + lit * m
# End of Code Modification - D3R Texture Remaster
