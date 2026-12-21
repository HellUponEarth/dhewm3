#!/usr/bin/env python3
# Code Modification - Gore Textures: turns the gore source images (painted on black, made for this
# project) into the game textures in mods/d3remaster/textures/d3remaster/gore:
#
#   splat_floor1..4    floor / wall splats (the 2 x 2 "Floor_Splat_Set")
#   splat_drop1..4     small impact splats of single drops (last row of the droplet sheet)
#   drop               a falling drop, for the drip and spurt particles
#   drops              the falling drops of the droplet sheet as a 12 frame strip
#   ceiling            a ceiling stain with hanging beads ("Ceiling_Drop_Source")
#   wallrun            blood running down a wall ("Wall_run_drip_decal")
#   spray              an arterial spray ("Limb_Spurt_Arterial_Spray")
#   wet_d / wet_local  tiling wet blood and its normal map ("Tilable_Wet_Blood")
#   stump_human / stump_demon   severed limb caps ("Wound_Stump_Cap_*")
#
# Decals (splats, ceiling, wall run) use the game's blood decal blend, dst * (1 - src): the image is
# 1 - (how much each colour of the surface is let through), so black means "no change" and the decal
# fades out to nothing. Particles are RGBA for "blend blend". The colour of a pixel is taken without
# the black background (divided by its coverage), the coverage becomes alpha.
#
# usage: python make_gore_textures.py <folder with the source images> [<output folder>]

import os
import sys

import numpy as np
from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_OUT = os.path.join(HERE, "..", "..", "mods", "d3remaster", "textures", "d3remaster", "gore")


def load(folder, stem):
    for ext in (".png", ".jpeg", ".jpg", ".tga"):
        p = os.path.join(folder, stem + ext)
        if os.path.exists(p):
            return np.asarray(Image.open(p).convert("RGB")).astype(np.float32) / 255.0
    sys.exit("make_gore_textures: %s.* missing in %s" % (stem, folder))


def coverage(rgb, floor=0.03, full=0.22):
    """alpha from a picture on black: the brightest channel above the background noise"""
    m = rgb.max(axis=2)
    return np.clip((m - floor) / (full - floor), 0.0, 1.0) ** 0.85


def crop(rgb, alpha_floor=0.02, pad=0.06, square=True):
    """the part of an image that has something in it, with a margin"""
    a = coverage(rgb)
    ys, xs = np.where(a > alpha_floor)
    if len(xs) == 0:
        return rgb
    y0, y1, x0, x1 = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
    h, w = y1 - y0, x1 - x0
    if square:
        s = max(h, w)
        cy, cx = (y0 + y1) // 2, (x0 + x1) // 2
        h = w = s
        y0, x0 = cy - s // 2, cx - s // 2
    m = int(max(h, w) * pad)
    out = np.zeros((h + 2 * m, w + 2 * m, 3), np.float32)
    sy0, sx0 = max(0, y0 - m), max(0, x0 - m)
    sy1, sx1 = min(rgb.shape[0], y0 + h + m), min(rgb.shape[1], x0 + w + m)
    out[sy0 - (y0 - m):sy1 - (y0 - m), sx0 - (x0 - m):sx1 - (x0 - m)] = rgb[sy0:sy1, sx0:sx1]
    return out


def resize(rgb, w, h):
    im = Image.fromarray(np.clip(rgb * 255 + 0.5, 0, 255).astype(np.uint8))
    return np.asarray(im.resize((w, h), Image.LANCZOS)).astype(np.float32) / 255.0


def pow2(n, cap):
    p = 1
    while p * 2 <= min(n, cap):
        p *= 2
    return p


def fit(rgb, cap):
    """power of two sides (the engine wants them for mipmaps), at most cap"""
    h, w = rgb.shape[:2]
    return resize(rgb, pow2(w, cap), pow2(h, cap))


def save(path, arr, mode):
    blur = mode == "RGB"
    mode = "RGB" if mode == "RGB_NB" else mode
    img = Image.fromarray(np.clip(arr * 255 + 0.5, 0, 255).astype(np.uint8), mode)
    if blur:
        # decals: a light blur takes the grain of the source images out, so pools look wet and
        # smooth instead of rough
        img = img.filter(ImageFilter.GaussianBlur(max(1.0, img.size[0] / 256.0 * 1.2)))
    if path.endswith(".tga"):
        img.save(path, compression="tga_rle")
    else:
        img.save(path, quality=92)
    print("  %s %dx%d" % (os.path.basename(path), img.size[0], img.size[1]))


def decal(rgb):
    """image for blend gl_zero, gl_one_minus_src_color: 1 - transmission"""
    a = coverage(rgb)[:, :, None]
    colour = np.clip(rgb / np.maximum(a, 1e-3), 0.0, 1.0)
    # thick blood lets almost nothing but some red through; thin films more
    transmission = 1.0 - a + a * colour
    return 1.0 - transmission


def blood_grade(colour):
    """Dark arterial red. Particles are drawn unlit (full bright), so the source's light red and
    its near-white highlights read as pink in Doom 3's dark rooms: keep only the shading and put
    it on a dark red, with faint highlights."""
    lum = colour[:, :, :3].mean(axis=2, keepdims=True)
    red = 0.10 + 0.32 * lum
    rest = 0.012 + 0.05 * lum * lum
    return np.concatenate([red, rest, rest], axis=2)


def particle(rgb):
    a = coverage(rgb)[:, :, None]
    colour = blood_grade(np.clip(rgb / np.maximum(a, 1e-3), 0.0, 1.0))
    return np.concatenate([colour, a], axis=2)


# Code Modification - Wet Blood: lit decals (renderer decal pass, PR 90). The splats become real
# surfaces: an RGBA diffuse map (dark red albedo, coverage in alpha), a normal map from the blood's
# thickness and a shared wet specular map; the material's pbrParms makes the surface glossy.
def smooth(arr, radius):
    out = []
    for ch in range(arr.shape[2]):
        img = Image.fromarray(np.clip(arr[:, :, ch] * 255 + 0.5, 0, 255).astype(np.uint8), "L")
        out.append(np.asarray(img.filter(ImageFilter.GaussianBlur(radius))).astype(np.float32) / 255.0)
    return np.stack(out, axis=2)


def wet_decal(out, name, rgb, size):
    rgb = fit(rgb, size)
    rgb = smooth(rgb, max(1.0, size / 256.0 * 1.2))
    a = coverage(rgb)[:, :, None]
    colour = np.clip(rgb / np.maximum(a, 1e-3), 0.0, 1.0)
    lum = colour.mean(axis=2, keepdims=True)
    # albedo of fresh blood: deep red, darker where it pools thick
    albedo = np.concatenate([0.16 + 0.22 * lum, 0.008 + 0.02 * lum, 0.008 + 0.02 * lum], axis=2)
    save(os.path.join(out, name + "_d.tga"), np.concatenate([albedo, a], axis=2), "RGBA")
    height = smooth(a, max(1.5, size / 256.0 * 2.0))[:, :, 0]
    save(os.path.join(out, name + "_n.tga"), normal_map(height, size / 64.0), "RGB_NB")
# End of Code Modification - Wet Blood


def normal_map(height, strength):
    gy, gx = np.gradient(height)
    n = np.stack([-gx * strength, gy * strength, np.ones_like(height)], axis=2)
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    return n * 0.5 + 0.5


def cells(rgb, cols, rows):
    h, w = rgb.shape[0] // rows, rgb.shape[1] // cols
    return [[rgb[r * h:(r + 1) * h, c * w:(c + 1) * w] for c in range(cols)] for r in range(rows)]


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__ or "usage: make_gore_textures.py <source folder> [<output folder>]")
    src = sys.argv[1]
    out = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else DEFAULT_OUT)
    os.makedirs(out, exist_ok=True)
    print("gore textures -> %s" % out)

    floor = cells(load(src, "Floor_Splat_Set"), 2, 2)
    for i, c in enumerate([floor[0][0], floor[0][1], floor[1][0], floor[1][1]]):
        save(os.path.join(out, "splat_floor%d.tga" % (i + 1)), fit(decal(crop(c)), 512), "RGB")

    drops = cells(load(src, "Single_Droplet_Sprite_Sheet"), 4, 4)
    for i, c in enumerate(drops[3]):
        save(os.path.join(out, "splat_drop%d.tga" % (i + 1)), fit(decal(crop(c)), 256), "RGB")
    # falling drops: each frame centred in a 64 x 128 cell
    frames = []
    for r in range(3):
        for c in drops[r]:
            p = crop(c, square=False)
            h, w = p.shape[:2]
            s = min(128.0 / h, 64.0 / w) * 0.9
            p = resize(p, max(1, int(w * s)), max(1, int(h * s)))
            cell = np.zeros((128, 64, 3), np.float32)
            y, x = (128 - p.shape[0]) // 2, (64 - p.shape[1]) // 2
            cell[y:y + p.shape[0], x:x + p.shape[1]] = p
            frames.append(cell)
    # upside down: the "aimed" particle puts the top of the image at the leading end, and a falling
    # drop leads with its round end
    save(os.path.join(out, "drop.tga"), particle(frames[11][::-1]), "RGBA")
    strip = np.concatenate(frames + [np.zeros_like(frames[0])] * 4, axis=1)     # 16 frames, 1024 wide
    save(os.path.join(out, "drops.tga"), particle(strip), "RGBA")

    save(os.path.join(out, "ceiling.tga"), fit(decal(crop(load(src, "Ceiling_Drop_Source"))), 1024), "RGB")
    wall = crop(load(src, "Wall_run_drip_decal"), square=False)
    save(os.path.join(out, "wallrun.tga"), fit(decal(wall), 1024), "RGB")
    spray = crop(load(src, "Limb_Spurt_Arterial_Spray"), square=False)
    save(os.path.join(out, "spray.tga"), fit(particle(spray), 1024), "RGBA")

    # Code Modification - Wet Blood: lit versions of the decals
    for i, c in enumerate([floor[0][0], floor[0][1], floor[1][0], floor[1][1]]):
        wet_decal(out, "wet_floor%d" % (i + 1), crop(c), 512)
    for i, c in enumerate(drops[3]):
        wet_decal(out, "wet_drop%d" % (i + 1), crop(c), 256)
    wet_decal(out, "wet_ceiling", crop(load(src, "Ceiling_Drop_Source")), 1024)
    wet_decal(out, "wet_wallrun", wall, 1024)
    # wet sheen: bright, a little red (direct light specular takes this colour)
    save(os.path.join(out, "wet_s.tga"), np.tile(np.array([0.62, 0.42, 0.40], np.float32), (8, 8, 1)), "RGB_NB")
    # End of Code Modification - Wet Blood

    wet = load(src, "Tilable_Wet_Blood")
    save(os.path.join(out, "wet_d.jpg"), wet, "RGB")
    lum = np.asarray(Image.fromarray((wet.mean(axis=2) * 255).astype(np.uint8)).filter(
        ImageFilter.GaussianBlur(1.5))).astype(np.float32) / 255.0
    save(os.path.join(out, "wet_local.jpg"), normal_map(lum, 6.0), "RGB")

    for kind in ("Human", "Demon"):
        cap = load(src, "Wound_Stump_Cap_" + kind)
        save(os.path.join(out, "stump_%s_d.jpg" % kind.lower()), cap, "RGB")
        lum = np.asarray(Image.fromarray((cap.mean(axis=2) * 255).astype(np.uint8)).filter(
            ImageFilter.GaussianBlur(1.0))).astype(np.float32) / 255.0
        save(os.path.join(out, "stump_%s_local.jpg" % kind.lower()), normal_map(lum, 4.0), "RGB")


if __name__ == "__main__":
    main()
# End of Code Modification - Gore Textures
