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
from PIL import Image, ImageDraw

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


def calm_colors(rgb, wrap=True):
    """Some 2004 pictures were cut to 256 colours, which left single blue and magenta pixels in their rust. Nobody
    saw them at that size, but the network draws each one as a coloured blot. Takes the hue of such pixels from
    their neighbours (3 x 3 median) and keeps every pixel's brightness, so no detail is lost."""
    Y = lum(rgb)
    h, w = Y.shape

    def median(a):
        p = np.pad(a, 1, "wrap" if wrap else "edge")
        return np.median(np.stack([p[i:i + h, j:j + w] for i in range(3) for j in range(3)]), 0)

    r, b = rgb[..., 0] - Y, rgb[..., 2] - Y
    mr, mb = median(r), median(b)
    noise = (np.abs(r - mr) + np.abs(b - mb)).mean() / max(float(Y.mean()), 0.03)
    if noise < 0.05:
        return rgb
    return np.clip(np.stack([Y + mr, Y - (mr * 0.2126 + mb * 0.0722) / 0.7152, Y + mb], -1), 0.0, 1.0).astype(np.float32)


def bleed(rgb, solid, wrap=True):
    """spreads the solid parts' colour into the cut-away parts. Doom 3 left those black, and at x4 the black
    came back as a dark rim around every pipe and grate"""
    out, m = rgb * solid[..., None], solid.astype(np.float32)
    fill, have = out.copy(), m.copy()
    for sigma in (0.7, 1.5, 4.0, 12.0, 40.0):
        w = blur(m, sigma, wrap)
        c = blur(out, sigma, wrap) / np.maximum(w, 1e-4)[..., None]
        new = (have < 0.5) & (w > 0.02)
        fill[new], have[new] = np.clip(c[new], 0.0, 1.0), 1.0
    return np.where(solid[..., None], rgb, fill)


# --- step 2b: small originals ------------------------------------------------------------------------------

TARGET = 1024


def refine(up, original, net, wrap=True, unit=False):
    """A 32 to 128 pixel original is still soft at x4, and nearly half of what the player sees in a level is
    that small. A second pass of the network draws its edges again, up to TARGET pixels, x16 at most."""
    h, w = up.shape[:2]
    k = min(SCALE, TARGET // max(min(h, w), 1), 2 * TARGET // max(h, w))
    if net is None or k < 2 or min(original.shape[:2]) < 8:
        return up
    # the first pass leaves faint ringing, which the second would draw as lines
    big = net(blur(up * 0.5 + 0.5 if unit else up, 0.7, wrap), wrap)
    big = big * 2.0 - 1.0 if unit else big
    big = stay_true(resize(big, w * k, h * k, wrap, Image.BOX), up, wrap, 2)
    return normalize(big) if unit else np.clip(big, 0.0, 1.0)


# strokes of the wide UAC letters in a 1 x 1 box, y down
STROKES = {
    "U": [[(0, 0), (0, .85), (.12, 1), (.88, 1), (1, .85), (1, 0)]], "N": [[(0, 1), (0, 0), (1, 1), (1, 0)]],
    "I": [[(.5, 0), (.5, 1)]], "O": [[(.12, 0), (.88, 0), (1, .15), (1, .85), (.88, 1), (.12, 1), (0, .85), (0, .15), (.12, 0)]],
    "A": [[(0, 1), (.5, 0), (1, 1)], [(.2, .68), (.8, .68)]], "E": [[(1, 0), (0, 0), (0, 1), (1, 1)], [(0, .5), (.9, .5)]],
    "R": [[(0, 1), (0, 0), (.88, 0), (1, .15), (1, .42), (.88, .56), (0, .56)], [(.55, .56), (1, 1)]],
    "S": [[(1, 0), (.12, 0), (0, .12), (0, .38), (.12, .5), (.88, .5), (1, .62), (1, .88), (.88, 1), (0, 1)]],
    "P": [[(0, 1), (0, 0), (.88, 0), (1, .15), (1, .45), (.88, .6), (0, .6)]],
    "C": [[(1, 0), (.12, 0), (0, .15), (0, .85), (.12, 1), (1, 1)]],
}


def lettering(rgb, text, x0, y0, x1, y1):
    """draws one line of print again over a black background, in the colour the old print had"""
    h, w = rgb.shape[:2]
    k = 4
    box = np.array([x0 * w, y0 * h, x1 * w, y1 * h])
    pad = 0.35 * (box[3] - box[1])
    X0, Y0, X1, Y1 = int(box[0] - pad), int(box[1] - pad), int(box[2] + pad), int(box[3] + pad)
    im = Image.new("L", ((X1 - X0) * k, (Y1 - Y0) * k))
    draw = ImageDraw.Draw(im)
    widths = [{"I": 0.25, " ": 0.45}.get(c, 1.0) for c in text]
    unit = (box[2] - box[0]) / (sum(widths) + 0.28 * (len(text) - 1))
    line = 0.17 * (box[3] - box[1])
    x = box[0]
    for c, wide in zip(text, widths):
        for s in STROKES.get(c, []):
            pts = [((x + line / 2 + px * (wide * unit - line) - X0) * k, (box[1] + line / 2 + py * (box[3] - box[1] - line) - Y0) * k) for px, py in s]
            draw.line(pts, fill=255, width=max(1, int(line * k)), joint="curve")
        x += (wide + 0.28) * unit
    m = np.asarray(im.resize((X1 - X0, Y1 - Y0), Image.BOX)).astype(np.float32)[..., None] / 255.0
    old = rgb[Y0:Y1, X0:X1]
    ink = np.percentile(old.reshape(-1, 3), 97, axis=0)
    out = rgb.copy()
    out[Y0:Y1, X0:X1] = ink * m
    return out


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
    L = np.log(np.maximum(lum(rgb), 0.0) + 0.02)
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
    map alone has none. Kept faint: the picture can't tell a chip from printed lettering, and raised print looks
    wrong"""
    L = np.log(np.maximum(lum(rgb), 0.0) + 0.03)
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


def lamp_bands(rgb):
    """Takes out light that was painted as a soft band across a whole tile, like the lamp glow down the middle of
    the hangar walls. Only for pictures chosen by eye: nothing in a picture tells such a glow from painted
    panels, and evening those out ruins them."""
    L = np.log(np.maximum(rgb, 0.0) + 0.02)
    for axis in (0, 1):
        p = np.median(L, axis=axis)
        n = len(p)
        g = np.exp(-2.0 * (np.pi * n / 16.0 * np.fft.rfftfreq(n)) ** 2)
        soft = np.fft.irfft(np.fft.rfft(p, axis=0) * g[:, None], n, axis=0)
        soft -= soft.mean(0)
        L = L - (soft[None] if axis == 0 else soft[:, None]) * 0.9
    out = np.exp(L) - 0.02
    out *= lum(rgb).mean() / max(float(lum(out).mean()), 1e-4)
    return np.clip(out, 0.0, 1.0).astype(np.float32)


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
    Y = lum(rgb)
    L0 = np.log(Y + 0.01)
    size = max(rgb.shape[:2])
    lao = np.log(np.clip(ao, 0.05, 1.0))
    open_ = smoothstep(0.75, 0.95, ao) + 1e-3
    # slots and gaps: much darker than the open surface and deep
    # (a picture that is mostly black, like a pair of glasses on a black sheet, still needs a level above zero)
    typical = max(float(np.median(Y[ao > np.median(ao) - 1e-6])), 0.01)
    hole = smoothstep(0.35 * typical, 0.15 * typical, Y) * smoothstep(0.9, 0.7, ao)
    nx, ny = blur(n[..., 0], 1.0, wrap), blur(n[..., 1], 1.0, wrap)
    curv = np.tanh(nx - np.roll(nx, 2, 1) + ny - np.roll(ny, 2, 0))        # raised edges, where highlights are painted
    feats = [lao, blur(lao, 4.0, wrap), n[..., 0], n[..., 1], n[..., 2], curv]
    sigma = size / 10.0
    keep = 1.0 - hole
    near = np.maximum(blur(keep, sigma, wrap), 1e-3)

    def local(f):
        return f - blur(f * keep, sigma, wrap) / near

    y, X = local(L0), np.stack([local(f) for f in feats], -1)
    step = max(1, size // 256)
    ys, Xs = y[::step, ::step].ravel(), X[::step, ::step].reshape(-1, len(feats))
    ks = keep[::step, ::step].ravel() ** 2
    scale = Xs.std(0) + 1e-4
    Xs = Xs / scale
    w, b = ks, np.zeros(len(feats))
    for _ in range(4):      # robust: lettering and paint must not steer the fit
        A = (Xs * w[:, None]).T @ Xs + np.eye(len(feats)) * 0.02 * len(ys)
        b = np.linalg.solve(A, (Xs * w[:, None]).T @ ys)
        b[:2] = np.maximum(b[:2], 0.0)      # less sky never makes a surface brighter
        b[4] = max(b[4], 0.0)
        r = np.abs(ys - Xs @ b)
        w = ks / (1.0 + (r / (1.5 * np.median(r[ks > 0.5]) + 1e-4)) ** 2) if (ks > 0.5).any() else ks
    fit = np.clip((X / scale) @ b, -1.6, 0.7)
    # what the open surface around a point looks like
    reach = 10.0 * size / 1024.0 + 3.0
    around = blur(L0 * open_, reach, wrap) / np.maximum(blur(open_, reach, wrap), 1e-3)
    L = L0 - fit * strength
    crease = smoothstep(0.92, 0.6, ao)
    L = L + crease * np.maximum(around - L, 0.0) * 0.6 * strength
    # light can only be taken out up to the look of the surroundings: never a crease brighter or a
    # highlight darker than the open surface next to it
    L = np.where(L > L0, np.minimum(L, np.maximum(L0, around)), np.maximum(L, np.minimum(L0, around)))
    # nor more than the shape can have taken away: an open, flat spot next to a crease was never darkened,
    # lifting it would draw a glowing line along every edge
    shaded = -1.2 * np.minimum(lao, 0.0) + 0.7 * np.hypot(n[..., 0], n[..., 1])
    L = np.minimum(L, L0 + shaded)
    L = L0 + (L - L0) * keep

    if tiles:
        # only gradients about as wide as the picture: anything smaller is a stain, soot or rust and stays
        slow = blur(L * keep, size / 3.0, wrap) / np.maximum(blur(keep, size / 3.0, wrap), 1e-3)
        L = L - (slow - slow.mean()) * 0.5 * strength * keep

    gain = np.clip(np.exp(L - L0), 0.4, 4.0)
    # the open surface keeps its brightness, so rooms stay as dark as they were
    w = open_ * keep
    gain *= np.clip((Y * w).sum() / max(float((Y * gain * w).sum()), 1e-4), 0.8, 1.25)
    return np.clip(rgb * gain[..., None], 0.0, 1.0).astype(np.float32)


# --- step 4: what no 2004 texture could hold ----------------------------------------------------------------

def _noise(rng, h, w, sx, sy):
    """tiling noise with features sx by sy pixels wide, unit deviation"""
    fy, fx = np.fft.fftfreq(h)[:, None], np.fft.rfftfreq(w)[None]
    g = np.exp(-2.0 * np.pi ** 2 * ((sx * fx) ** 2 + (sy * fy) ** 2))
    a = np.fft.irfft2(np.fft.rfft2(rng.standard_normal((h, w))) * g, s=(h, w))
    return (a / max(a.std(), 1e-9)).astype(np.float32)


def _scratches(rng, h, w, count):
    """thin tiling scratches, mostly along the surface's long directions like real wear"""
    out = np.zeros((h, w), np.float32)
    for _ in range(count):
        n = int(rng.uniform(0.02, 0.16) * max(h, w))
        a = rng.choice([0.0, np.pi / 2]) + rng.normal(0.0, 0.35)
        s = np.arange(n, dtype=np.float32)
        bend = rng.normal(0.0, 0.0006) * s * s
        x = rng.uniform(0, w) + s * np.cos(a) - bend * np.sin(a)
        y = rng.uniform(0, h) + s * np.sin(a) + bend * np.cos(a)
        depth = rng.uniform(0.25, 1.0) * np.sin(np.pi * (s + 0.5) / max(n, 1)) ** 0.5
        # split between the pixels it passes, so it isn't a staircase
        x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
        fx, fy = x - x0, y - y0
        for dx, dy, q in ((0, 0, (1 - fx) * (1 - fy)), (1, 0, fx * (1 - fy)), (0, 1, (1 - fx) * fy), (1, 1, fx * fy)):
            np.maximum.at(out, ((y0 + dy) % h, (x0 + dx) % w), depth * q)
    return out


def grain(cls, metal, rough, h, w, seed):
    """Fine surface detail, by kind of material: (heights in pixels, colour factor, roughness offset).
    Bare metal is rolled and scratched, stone and rust are pitted, the rest has a faint texture. It averages to
    nothing, so from a distance the surface looks as before."""
    rng = np.random.default_rng(seed)
    fine, pits = _noise(rng, h, w, 0.8, 0.8), _noise(rng, h, w, 2.2, 2.2)
    wide = _noise(rng, h, w, w / 40.0, h / 40.0)
    dull = smoothstep(0.55, 0.85, rough)
    amount = {"stone": 1.6, "metal": 1.0, "ricochet": 1.0, "flesh": 0.4, "glass": 0.0, "liquid": 0.0}.get(cls, 0.7)
    # paint on metal is smooth: pits as deep as in stone make it look like orange peel
    deep = 0.35 if cls in ("metal", "ricochet") else 1.0
    pit = -np.maximum(pits - 1.1, 0.0) * deep * smoothstep(0.6, 0.85, rough)
    hgt = (0.05 * deep * fine + 0.30 * pit) * (0.35 + 0.65 * dull)
    tone = (0.012 * fine + 0.05 * (pit + 0.065)) * (0.35 + 0.65 * dull)
    gloss = 0.035 * wide + 0.015 * fine
    if cls in ("metal", "ricochet"):
        s = _scratches(rng, h, w, int(h * w / 9000))
        bare = 1.0 - 0.6 * dull
        hgt -= 0.45 * s * bare
        tone += 0.08 * (s - s.mean()) * bare
        gloss -= 0.10 * (s - s.mean()) * bare
        gloss += metal * 0.03 * _noise(rng, h, w, 10.0, 0.6)      # rolling marks
    return hgt * amount, 1.0 + tone * amount, gloss * amount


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
        # rust and brown grime are oxide and dirt, dull and never metal, also where they are pale
        rust = smoothstep(0.22, 0.42, blur(warm, 1.0, wrap))
        metal *= 1.0 - np.maximum(paint, rust)
        rough = np.maximum(rough, rust * 0.8)
    return np.clip(rough, 0.03, 1.0).astype(np.float32), metal.astype(np.float32)


def base_color(color, spec, metal, wrap=True):
    """a metal takes its colour from this map, but Doom 3 kept a metal's brightness in the specular map and
    painted the colour map dark: bare metal gets the brightness of both, or it would turn black"""
    if spec is None or metal.max() <= 0.0:
        return color
    m = metal[..., None]
    # the average over a wide area of metal only, so scratches and edge highlights painted into the
    # specular map don't become glowing lines, while dark gun metal still gets a metal's brightness
    size = 32.0 * max(metal.shape) / 512.0
    area = np.maximum(blur(metal, size, wrap), 1e-2)
    level = blur(lum(spec) * metal, size, wrap) / area
    own = np.maximum(blur(lum(color) * metal, size, wrap) / area, 0.02)
    # scaled, not added: stains, soot and scratches keep their full contrast against the metal around them
    lit = color * np.minimum(1.0 + 0.45 * level / own, 4.0)[..., None]
    lit = np.clip(lit, 0.0, 0.7)
    return color * (1.0 - m) + lit * m


def same_brightness(old_color, old_spec, n, color, rough, metal):
    """Doom 3's broad highlight added light to every surface; the PBR one is narrow, so walls and props came out
    15 to 25 percent darker than the game they replace. Lights both versions from many sides, seen from many
    sides, and returns how much brighter the colour map must be for the same average."""
    W = np.array([0.2126, 0.7152, 0.0722], np.float32)

    def small(a):
        return resize(a, 48, 48, True, Image.BOX).reshape(-1, a.shape[-1])

    d = small(old_color) @ W
    s = small(old_spec) @ W if old_spec is not None else np.zeros_like(d)
    nn, c = normalize(small(n)), small(color) @ W
    r, m = small(rough[..., None])[:, 0], small(metal[..., None])[:, 0]
    rng = np.random.default_rng(1)
    v = normalize(rng.standard_normal((160, 3)))
    v[:, 2] = np.abs(v[:, 2])
    was = now = 0.0
    a2 = np.maximum(r, 0.045) ** 4
    for l, e in zip(v[:80], v[80:]):
        if e[2] < 0.25:
            continue
        h = (l + e) / np.linalg.norm(l + e)
        nl, nh, nv = np.maximum(nn @ l, 0.0), np.clip(nn @ h, 0.0, 1.0), np.maximum(np.abs(nn @ e), 1e-4)
        was += ((d + 2.0 * s * np.clip(4.0 * nh - 3.0, 0.0, 1.0) ** 2) * nl).mean()
        ggx = a2 / (nh * nh * (a2 - 1.0) + 1.0) ** 2
        vis = 0.5 / (nl * np.sqrt(nv * nv * (1.0 - a2) + a2) + nv * np.sqrt(nl * nl * (1.0 - a2) + a2) + 1e-5)
        f0 = 0.04 + (c - 0.04) * m
        F = f0 + (1.0 - f0) * (1.0 - e @ h) ** 5
        now += ((c * (1.0 - m) * (1.0 - F) + F * ggx * vis) * nl).mean()
    return float(np.clip(was / max(now, 1e-6), 1.0, 1.35))
# End of Code Modification - D3R Texture Remaster
