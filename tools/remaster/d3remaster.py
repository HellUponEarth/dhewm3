#!/usr/bin/env python3
# Code Modification - Remaster Texture Tool
"""
d3remaster.py - gently upscales the textures of YOUR OWN Doom 3 installation and generates
PBR (ambient occlusion / roughness / metalness) maps for every lit material, so the
engine's SSR, reflection probes and ray traced reflections (r_pbr 1) see real surface data.

Everything is derived from the game data you own and written into a separate mod folder on
your machine. Nothing from id Software's game data is part of this repository. The generated
folder as a whole is for your own use: it also holds full copies of game files (materials,
default.cfg, pda.gui, map reworks, subtitle transcripts). To share the mod, --release packs only
the remastered textures plus our own files, and players run --install (install_d3remaster.bat)
to build the rest from their own copy of the game. See docs/Licensing.md.

Usage (Windows example):
    py -3 d3remaster.py --game "C:/Games/Doom 3/base"
    writes the mod folder "C:/Games/Doom 3/d3remaster" (--out to choose another place), merging
    our own content from mods/d3remaster in this repository with the files generated from your
    copy. Start the game with  +set fs_game d3remaster  or pick "Doom 3 Remastered" in the
    launcher.

Needs Python 3.8+, numpy and Pillow (py -3 -m pip install numpy pillow), and for the AI upscaler
onnx and onnxruntime-directml (install_d3remaster.bat installs all of them).

Upscaling ("gentle"):
  * colour / specular maps: Lanczos resampling, a light unsharp mask and a small amount of
    synthesized fine detail whose strength follows the local contrast of the original, so flat
    areas stay flat and only already detailed areas gain grain at the new resolution;
  * an AI upscaler built into the tool (esrgan.py: Real-ESRGAN, BSD-3, weights downloaded on the
    first run, run on the GPU with onnxruntime-directml) whose result is blended with the Lanczos
    image (--ai-blend) so it can't change the look of the art; without onnxruntime it is skipped;
  * normal maps are resampled as vectors, get extra fine detail from the colour map's high
    frequencies and are renormalized (AI upscalers would damage normals, so they never see them);
  * alpha channels are resampled on their own, so alpha tested grates keep their edges.

PBR derivation (per pixel, per material):
  * a material class from surfaceparms (metal, stone, flesh, wood, glass, liquid, ...) or the
    path, giving a roughness range and whether the surface can be metal;
  * roughness from the specular map's brightness inside that range, plus normal map variance;
  * metalness only for metal classes, where the specular map is bright (painted / rusty parts
    with a dull specular map stay dielectric);
  * ambient occlusion from a height field integrated out of the normal map (cavities).

Displacement height maps (for the engine's compute tessellation, r_vkTessellation 1):
  * one grey height map per colour map ("<colour map>_disp.tga", at most --disp-size pixels), made
    after upscaling: the material's own height map (the heightmap() image of its bump map) when it
    has one, mixed with a height field integrated out of the upscaled normal map; without either,
    the colour map's fine detail (dark = deep);
  * normalized so mid grey is the original surface; the material gets "displacementMap" and
    "displacementParms <depth> 0.5" with a depth in world units from its class (--disp-scale).
"""

import argparse
import concurrent.futures
import csv
import gc
import hashlib
import io
import os
import re
import shutil
import subprocess
import sys
import time
import tempfile
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import d3pack    # Code Modification - Remaster Packing

try:
    import numpy as np
    from PIL import Image
except ImportError:
    sys.exit("d3remaster: needs numpy and Pillow  ->  python -m pip install numpy pillow")

VERSION = "1.18"

# ---------------------------------------------------------------------------------------------
# Virtual file system: pk4 archives in alphabetical order, later ones win, loose files win last
# (the same order the engine searches one game directory in)
# ---------------------------------------------------------------------------------------------


class GameFS:
    def __init__(self, base_dirs):
        self.files = {}          # lower case path -> (kind, container, member name)
        self.zips = {}
        self.origin = {}         # lower case path -> index of the --game folder it comes from
        for index, base in enumerate(base_dirs):
            if not os.path.isdir(base):
                sys.exit("d3remaster: '%s' is not a folder" % base)
            paks = sorted(f for f in os.listdir(base) if f.lower().endswith(".pk4"))
            for pak in paks:
                path = os.path.join(base, pak)
                try:
                    z = zipfile.ZipFile(path)
                except zipfile.BadZipFile:
                    print("warning: skipping damaged archive", path)
                    continue
                self.zips[path] = z
                for info in z.infolist():
                    if not info.is_dir():
                        key = info.filename.replace("\\", "/").lower()
                        self.files[key] = ("zip", path, info.filename)
                        self.origin[key] = index
            for root, _dirs, names in os.walk(base):
                for n in names:
                    if n.lower().endswith(".pk4"):
                        continue
                    full = os.path.join(root, n)
                    rel = os.path.relpath(full, base).replace("\\", "/").lower()
                    self.files[rel] = ("file", full, None)
                    self.origin[rel] = index

    def exists(self, path):
        return path.lower() in self.files

    def read(self, path):
        e = self.files.get(path.lower())
        if e is None:
            return None
        if e[0] == "zip":
            return self.zips[e[1]].read(e[2])
        with open(e[1], "rb") as f:
            return f.read()

    def list(self, prefix, ext):
        prefix = prefix.lower()
        return sorted(p for p in self.files if p.startswith(prefix) and p.endswith(ext))


# ---------------------------------------------------------------------------------------------
# Material parsing (keeps byte offsets so the original text can be copied untouched)
# ---------------------------------------------------------------------------------------------

TOKEN_RE = re.compile(r'"[^"\n]*"|[{}()]|,|[^\s{}(),"]+')


def strip_comments_keep_offsets(text):
    """replaces comments with spaces so offsets stay valid"""
    out = list(text)
    i, n = 0, len(text)
    while i < n:
        if text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            for k in range(i, j):
                out[k] = " "
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            for k in range(i, j):
                if out[k] != "\n":
                    out[k] = " "
            i = j
        elif text[i] == '"':
            j = text.find('"', i + 1)
            i = n if j < 0 else j + 1
        else:
            i += 1
    return "".join(out)


def tokens(text):
    for m in TOKEN_RE.finditer(text):
        t = m.group(0)
        if t.startswith('"'):
            t = t[1:-1]
        yield t, m.start(), m.end()


IMAGE_FUNCS = {"heightmap", "addnormals", "smoothnormals", "add", "scale", "invertalpha",
               "invertcolor", "makeintensity", "makealpha", "downsize"}
LIT_KEYS = {"diffusemap": "diffuse", "bumpmap": "bump", "specularmap": "specular"}
SURFACE_PARMS = {"metal", "stone", "flesh", "wood", "cardboard", "liquid", "glass", "plastic",
                 "ricochet", "surftype10", "surftype11", "surftype12", "surftype13", "surftype14",
                 "surftype15"}
STAGE_TEX_OPTIONS = {"map", "cubemap", "cameracubemap", "videomap", "soundmap", "remoteRenderMap",
                     "mirrorRenderMap", "xrayRenderMap", "fragmentMap"}


class ImageExpr:
    """an image program: either a file name or a function of image programs"""

    def __init__(self, text, leaves):
        self.text = text
        self.leaves = leaves     # [(name, role)] role: 'normal', 'height' or None


def parse_image_program(toks, i):
    """parses an image program starting at toks[i]; returns (ImageExpr, next index)"""
    leaves = []
    start = toks[i][1]

    def expr(i, role):
        name = toks[i][0]
        if name.lower() in IMAGE_FUNCS and i + 1 < len(toks) and toks[i + 1][0] == "(":
            fn = name.lower()
            i += 2
            argn = 0
            while i < len(toks) and toks[i][0] != ")":
                if toks[i][0] == ",":
                    i += 1
                    argn += 1
                    continue
                # numeric arguments (heightmap scale, scale factors) are not images
                if re.match(r"^-?[0-9.]+$", toks[i][0]):
                    i += 1
                    continue
                sub_role = role
                if fn == "heightmap" and argn == 0:
                    sub_role = "height"
                elif fn in ("addnormals", "smoothnormals"):
                    sub_role = "normal" if role != "height" else role
                i = expr(i, sub_role)
            return i + 1
        leaves.append((name, role))
        return i + 1

    j = expr(i, None)
    end = toks[j - 1][2]
    return ImageExpr(None, leaves), j, start, end


class Material:
    def __init__(self, name, file, body_open, body_close):
        self.name = name
        self.file = file
        self.body_open = body_open      # offset just after '{'
        self.body_close = body_close
        self.diffuse = None             # ImageExpr
        self.bump = None
        self.specular = None
        self.surface = None
        self.translucent = False
        self.has_pbr = False
        self.images = []                # all (name, role) used by any stage


def parse_materials(text, filename):
    clean = strip_comments_keep_offsets(text)
    toks = list(tokens(clean))
    mats = []
    i, n = 0, len(toks)
    while i < n:
        t = toks[i][0]
        # "table name { ... }" and other decl types inside material files
        if t.lower() == "table":
            i = skip_braces(toks, i + 2)
            continue
        if t.lower() == "material" and i + 1 < n:
            i += 1
            t = toks[i][0]
        if t in "{}(),":
            i += 1
            continue
        name = t
        if i + 1 < n and toks[i + 1][0] == "{":
            open_idx = i + 1
            close_idx = skip_braces(toks, open_idx) - 1
            m = Material(name.lower(), filename, toks[open_idx][2], toks[close_idx][1])
            parse_material_body(m, toks[open_idx + 1:close_idx])
            mats.append(m)
            i = close_idx + 1
        else:
            i += 1
    return mats


def skip_braces(toks, i):
    """toks[i] is '{' (or the token before it); returns the index after the matching '}'"""
    while i < len(toks) and toks[i][0] != "{":
        i += 1
    depth = 0
    while i < len(toks):
        if toks[i][0] == "{":
            depth += 1
        elif toks[i][0] == "}":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return i


def parse_material_body(m, toks):
    i, n = 0, len(toks)
    depth = 0
    stage_blend = None
    stage_map = None
    while i < n:
        t = toks[i][0]
        tl = t.lower()
        if t == "{":
            depth += 1
            stage_blend, stage_map = None, None
            i += 1
            continue
        if t == "}":
            if depth == 1 and stage_blend in LIT_KEYS and stage_map is not None:
                setattr(m, LIT_KEYS[stage_blend], stage_map)
            if stage_map is not None:
                m.images.extend(stage_map.leaves)
            depth -= 1
            i += 1
            continue
        if depth == 0:
            if tl in LIT_KEYS and i + 1 < n:
                expr, i, _s, _e = parse_image_program(toks, i + 1)
                if getattr(m, LIT_KEYS[tl]) is None:
                    setattr(m, LIT_KEYS[tl], expr)
                m.images.extend(expr.leaves)
                continue
            if tl in SURFACE_PARMS and i > 0 and toks[i - 1][0].lower() == "surfaceparm":
                m.surface = tl
            if tl == "translucent":
                m.translucent = True
            if tl in ("pbrmap", "pbrparms"):
                m.has_pbr = True
            i += 1
            continue
        # inside a stage
        if tl == "blend" and i + 1 < n:
            stage_blend = toks[i + 1][0].lower()
            i += 2
            continue
        if tl == "map" and i + 1 < n:
            stage_map, i, _s, _e = parse_image_program(toks, i + 1)
            continue
        i += 1


# ---------------------------------------------------------------------------------------------
# Image helpers
# ---------------------------------------------------------------------------------------------


def resolve_image(fs, name):
    """the file the engine would load for an image name (tga, then jpg, then the dds copy)"""
    base = name.lower().replace("\\", "/")
    root, ext = os.path.splitext(base)
    if not ext:
        ext = ".tga"
    for cand in (root + ext, root + ".tga", root + ".jpg", "dds/" + root + ".dds"):
        if fs.exists(cand):
            return cand, root + (ext if ext in (".tga", ".jpg") else ".tga")
    return None, None


def load_image(fs, path):
    data = fs.read(path)
    if data is None:
        return None
    try:
        im = Image.open(io.BytesIO(data))
        im.load()
    except Exception as e:  # damaged or unsupported files are reported and skipped
        print("warning: can't read %s (%s)" % (path, e))
        return None
    if im.mode not in ("RGB", "RGBA"):
        im = im.convert("RGBA" if "A" in im.getbands() else "RGB")
    return np.asarray(im).astype(np.float32) / 255.0


def save_tga(path, arr):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    arr = np.clip(arr * 255.0 + 0.5, 0, 255).astype(np.uint8)
    mode = "RGBA" if arr.shape[2] == 4 else "RGB"
    # write and rename, so an interrupted run never leaves a half written file that a rerun
    # would take as finished
    tmp = "%s.%d.part" % (path, os.getpid())
    Image.fromarray(arr, mode).save(tmp, format="TGA", compression="tga_rle")
    os.replace(tmp, path)


def gaussian(arr, sigma):
    """separable gaussian blur with wrap around (textures tile)"""
    if sigma <= 0:
        return arr
    r = max(1, int(sigma * 3 + 0.5))
    x = np.arange(-r, r + 1, dtype=np.float32)
    k = np.exp(-(x * x) / (2 * sigma * sigma))
    k /= k.sum()
    out = arr
    for axis in (0, 1):
        acc = np.zeros_like(out)
        for off, w in zip(range(-r, r + 1), k):
            acc += np.roll(out, off, axis=axis) * w
        out = acc
    return out


def resize(arr, w, h):
    chans = []
    for c in range(arr.shape[2]):
        im = Image.fromarray(arr[:, :, c].astype(np.float32), "F")
        chans.append(np.asarray(im.resize((w, h), Image.LANCZOS), dtype=np.float32))
    return np.stack(chans, axis=2)


def luminance(rgb):
    return rgb[:, :, 0] * 0.2126 + rgb[:, :, 1] * 0.7152 + rgb[:, :, 2] * 0.0722


def seeded_rng(name):
    return np.random.default_rng(int(hashlib.md5(name.encode()).hexdigest()[:8], 16))


def band_noise(rng, h, w, sigma):
    """tileable fine grain: white noise minus its blur"""
    n = rng.standard_normal((h, w, 1)).astype(np.float32)
    return n - gaussian(n, sigma)


# ---------------------------------------------------------------------------------------------
# Upscaling
# ---------------------------------------------------------------------------------------------


class Upscaler:
    def __init__(self, args):
        self.scale = args.scale
        self.detail = args.detail
        self.sharpen = args.sharpen
        self.ai_exe = args.ai_upscaler
        self.ai_onnx = args.ai_onnx
        self.ai_device = args.ai_device
        self.ai_tile = args.ai_tile
        self.ai_blend = args.ai_blend
        self.ai_models = args.ai_models
        self.ai_model = args.ai_model
        self.max_size = args.max_size
        self.ai_missed = False      # Code Modification - Remaster AI Recovery: made without AI

    def target_size(self, h, w):
        s = self.scale
        while s > 1 and max(h, w) * s > self.max_size:
            s //= 2
        return h * s, w * s

    def ai(self, rgb, th, tw):
        """4x AI upscale resized to the target; None when there is no AI upscaler"""
        if self.ai_onnx:
            return self.ai_builtin(rgb, th, tw)
        if not self.ai_exe:
            return None
        # Textures tile: the network would treat the image border as an edge and leave a seam, so it
        # sees the image with a wrapped margin that is cut off again afterwards.
        h, w = rgb.shape[:2]
        pad = min(16, h // 2, w // 2)
        padded = np.pad(rgb, ((pad, pad), (pad, pad), (0, 0)), mode="wrap") if pad > 0 else rgb
        with tempfile.TemporaryDirectory() as tmp:
            src = os.path.join(tmp, "in.png")
            dst = os.path.join(tmp, "out.png")
            Image.fromarray(np.clip(padded * 255 + 0.5, 0, 255).astype(np.uint8), "RGB").save(src)
            cmd = [self.ai_exe, "-i", src, "-o", dst, "-s", "4", "-f", "png"]
            if self.ai_models:
                cmd += ["-m", self.ai_models, "-n", self.ai_model]
            try:
                subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                out = np.asarray(Image.open(dst).convert("RGB")).astype(np.float32) / 255.0
                if pad > 0:
                    out = out[pad * 4:pad * 4 + h * 4, pad * 4:pad * 4 + w * 4]
            except (OSError, subprocess.CalledProcessError) as e:
                print("warning: AI upscaler failed (%s), using Lanczos only" % e)
                self.ai_exe = None
                return None
        return resize(out, tw, th)

    # Code Modification - Remaster AI Recovery: a GPU failure (most often Windows resetting the
    # driver because one tile ran past its 2 second limit, DXGI_ERROR_DEVICE_HUNG 887A0006) used to
    # turn the AI off for the rest of the run. Now the session is dropped, a new one is made with
    # half the tile size (shorter GPU work per call) after a pause for the driver to recover, and the
    # same texture is tried again. Only a texture that fails every try is made without AI, and the
    # job reports it (ai_missed), so the next run makes it again. AI_GIVE_UP failed textures in a row
    # mean the GPU can't run it at all: then this worker stops trying.
    def ai_builtin(self, rgb, th, tw):
        """Real-ESRGAN run by esrgan.py; one onnxruntime session per worker process"""
        global _ai_session, _ai_tile, _ai_fail_streak
        if _ai_fail_streak >= AI_GIVE_UP:
            self.ai_missed = True
            return None
        if _ai_tile is None:
            _ai_tile = self.ai_tile
        for attempt in range(AI_TRIES):
            try:
                if _ai_session is None:
                    import esrgan
                    _ai_session = esrgan.Upscaler4x(self.ai_onnx, tile=_ai_tile, device=self.ai_device)
                out = _ai_session.upscale(rgb, wrap=True)
                _ai_fail_streak = 0
                return resize(np.clip(out, 0.0, 1.0), tw, th)
            except Exception as e:
                _ai_session = None
                gc.collect()        # releases the broken device before a new session asks for one
                _ai_tile = max(AI_MIN_TILE, _ai_tile // 2)
                print("warning: AI upscaler failed (%s); new GPU session with %d pixel tiles in %d s (try %d of %d)"
                      % (str(e).strip()[:300], _ai_tile, AI_RETRY_PAUSE * (attempt + 1), attempt + 1, AI_TRIES))
                time.sleep(AI_RETRY_PAUSE * (attempt + 1))
        _ai_fail_streak += 1
        if _ai_fail_streak >= AI_GIVE_UP:
            print("warning: the AI upscaler failed on %d textures in a row: this worker goes on without it; "
                  "run the tool again later to redo those textures" % AI_GIVE_UP)
        self.ai_missed = True
        return None
    # End of Code Modification - Remaster AI Recovery

    def color(self, arr, name, grain=1.0):
        h, w = arr.shape[:2]
        th, tw = self.target_size(h, w)
        if (th, tw) == (h, w):
            return arr
        rgb = arr[:, :, :3]
        up = resize(rgb, tw, th)
        ai = self.ai(rgb, th, tw)
        if ai is not None:
            up = up * (1.0 - self.ai_blend) + ai * self.ai_blend
        # light unsharp mask at the new resolution: Lanczos alone looks soft
        if self.sharpen > 0:
            up = up + (up - gaussian(up, 1.0)) * self.sharpen
        # new fine detail where the original already had detail (local contrast)
        if self.detail > 0 and grain > 0:
            lum = luminance(rgb)[:, :, None]
            contrast = np.sqrt(np.maximum(gaussian(lum * lum, 1.5) - gaussian(lum, 1.5) ** 2, 0.0))
            contrast = resize(contrast, tw, th)
            g = band_noise(seeded_rng(name), th, tw, 0.8)
            up = up * (1.0 + g * contrast * (self.detail * grain * 2.0))
        out = [np.clip(up, 0.0, 1.0)]
        if arr.shape[2] == 4:
            out.append(np.clip(resize(arr[:, :, 3:4], tw, th), 0.0, 1.0))
        return np.concatenate(out, axis=2)

    def normal(self, arr, name, detail_source=None):
        h, w = arr.shape[:2]
        th, tw = self.target_size(h, w)
        if (th, tw) == (h, w):
            return arr
        n = arr[:, :, :3] * 2.0 - 1.0
        up = resize(n, tw, th)
        # extra fine bumps from the colour map's high frequencies (cavities are usually darker)
        if detail_source is not None and self.detail > 0:
            lum = luminance(resize(detail_source[:, :, :3], tw, th))
            hp = lum - gaussian(lum[:, :, None], 1.5)[:, :, 0]
            gx = (np.roll(hp, -1, 1) - np.roll(hp, 1, 1)) * 0.5
            gy = (np.roll(hp, -1, 0) - np.roll(hp, 1, 0)) * 0.5
            k = self.detail * 4.0
            up[:, :, 0] -= gx * k
            up[:, :, 1] += gy * k     # Doom 3 normal maps: green points up in texture space
        length = np.sqrt(np.maximum((up ** 2).sum(axis=2, keepdims=True), 1e-8))
        out = [up / length * 0.5 + 0.5]
        if arr.shape[2] == 4:
            out.append(np.clip(resize(arr[:, :, 3:4], tw, th), 0.0, 1.0))
        return np.concatenate(out, axis=2)

    def height(self, arr):
        h, w = arr.shape[:2]
        th, tw = self.target_size(h, w)
        if (th, tw) == (h, w):
            return arr
        return np.clip(resize(arr, tw, th), 0.0, 1.0)


# ---------------------------------------------------------------------------------------------
# PBR derivation
# ---------------------------------------------------------------------------------------------

# Code Modification - Remaster PBR Reference: measured values from physicallybased.info
# (https://physicallybased.info, API v2, data of 2026-11-03, CC0 1.0 Universal: free to embed).
# name: (metalness, roughness). The database gives the clean, smooth state of a substance; Doom 3's
# surfaces are worn, so each material class runs from a measured "glossy" substance (bright parts
# of the specular map) to a measured "dull" one (dark parts: rust, grime, raw stone).
PBR_REFERENCE = {
    "Asphalt (Fresh)":    (0.0, 0.5),
    "Blackboard":         (0.0, 0.9),
    "Blood (Oxygenated)": (0.0, 0.0),
    "Bone":               (0.0, 0.9),
    "Brick":              (0.0, 1.0),
    "Cardboard":          (0.0, 0.5),
    "Cast Iron":          (1.0, 0.3),
    "Concrete":           (0.0, 0.5),
    "Glass (Soda-lime)":  (0.0, 0.0),
    "Gray Card":          (0.0, 0.9),
    "Ketchup":            (0.0, 0.1),
    "Plastic (PVC)":      (0.0, 0.0),
    "Rust":               (0.0, 1.0),
    "Salt":               (0.0, 0.2),
    "Sand":               (0.0, 1.0),
    "Skin II":            (0.0, 0.5),
    "Stainless Steel":    (1.0, 0.0),
    "Tire":               (0.0, 0.7),
    "Toilet Paper":       (0.0, 1.0),
    "Water":              (0.0, 0.0),
}
# Measured roughness 0 is a perfect mirror (polished metal, still water, clean glass). The engine's
# GGX lighting turns that into single bright pixels, and no surface in the game is polished:
# glossy ends are kept at or above these values.
PBR_MIN_ROUGHNESS = {"metal": 0.3, "liquid": 0.02, "glass": 0.02, "plastic": 0.2, "flesh": 0.15}

# class: (glossy substance, dull substance); metal classes take the glossy substance's metalness
PBR_CLASS_SOURCES = {
    "metal":     ("Cast Iron", "Rust"),             # machined / cast metal .. rusted
    "ricochet":  ("Cast Iron", "Rust"),
    "stone":     ("Concrete", "Brick"),             # poured concrete .. brick, raw rock, sand
    "flesh":     ("Blood (Oxygenated)", "Skin II"), # wet gore .. dry skin
    "wood":      ("Cardboard", "Toilet Paper"),     # no wood entry: the nearest cellulose fibres
    "cardboard": ("Cardboard", "Toilet Paper"),
    "liquid":    ("Water", "Ketchup"),              # water .. thick, slimy liquid
    "glass":     ("Glass (Soda-lime)", "Salt"),     # clear glass .. frosted
    "plastic":   ("Plastic (PVC)", "Tire"),         # hard plastic .. rubber
    "generic":   ("Asphalt (Fresh)", "Gray Card"),  # painted / coated panels .. matte paint
}


def _class_from_reference(cls):
    gloss_name, dull_name = PBR_CLASS_SOURCES[cls]
    metal, gloss = PBR_REFERENCE[gloss_name]
    _m, dull = PBR_REFERENCE[dull_name]
    gloss = max(gloss, PBR_MIN_ROUGHNESS.get(cls, 0.0))
    return (metal >= 0.5, max(dull, gloss), gloss)


# class: (can be metal, roughness of the dullest part, roughness of the glossiest part)
CLASSES = {cls: _class_from_reference(cls) for cls in PBR_CLASS_SOURCES}
# End of Code Modification - Remaster PBR Reference
PATH_HINTS = [
    ("metal", ("metal", "steel", "pipe", "grate", "grill", "chrome", "iron", "panel", "vent", "tech", "rail")),
    ("stone", ("rock", "stone", "concrete", "cement", "brick", "mars", "sand", "dirt", "hell")),
    ("flesh", ("flesh", "gore", "blood", "skin", "guts", "meat", "monster", "zombie", "imp")),
    ("glass", ("glass", "window")),
    ("liquid", ("water", "liquid", "slime", "lava")),
    ("wood", ("wood",)),
    ("plastic", ("plastic", "rubber")),
]


def classify(m):
    if m.surface in CLASSES:
        return m.surface
    path = m.name
    for cls, words in PATH_HINTS:
        if any(w in path for w in words):
            return cls
    return "generic"


def height_from_normals(n):
    """integrates a normal map into a height field (Frankot-Chellappa, tiling)"""
    nz = np.maximum(n[:, :, 2], 0.1)
    p = -n[:, :, 0] / nz
    q = n[:, :, 1] / nz
    h, w = p.shape
    wx = np.fft.fftfreq(w) * 2 * np.pi
    wy = np.fft.fftfreq(h) * 2 * np.pi
    WX, WY = np.meshgrid(wx, wy)
    denom = WX ** 2 + WY ** 2
    denom[0, 0] = 1.0
    Z = (-1j * WX * np.fft.fft2(p) - 1j * WY * np.fft.fft2(q)) / denom
    Z[0, 0] = 0
    return np.real(np.fft.ifft2(Z)).astype(np.float32)


# Code Modification - Displacement Tessellation: height maps for the engine's displacement
# class: world units between the lowest and the highest point of a displaced surface
DISP_DEPTH = {
    "metal": 1.5, "ricochet": 1.5, "stone": 4.0, "flesh": 2.0, "wood": 2.0, "cardboard": 1.0,
    "plastic": 1.0, "generic": 2.5,
}

# Code Modification - Model Displacement: depth for animated models, and the time (UTC seconds)
# the atlas masking was added: model height maps older than that are made again.
DISP_MODEL_DEPTH = 0.75
DISP_MODEL_EPOCH = 1797724200.0
# Code Modification - Hipoly Meshes: monsters whose mesh in the meshes pk4 (zzz_*.pk4, made by
# d3meshes.py / d3hipoly.py) is subdivided and already displaced by the normal map's height get
# only this much more from the engine, so the bumps are not doubled
DISP_HIPOLY_DEPTH = 0.25
HIPOLY_VERT_RATIO = 2.0     # a mesh with this many times the game's vertices is a hipoly mesh
# End of Code Modification - Hipoly Meshes
# End of Code Modification - Model Displacement


def normalize_height(h):
    """centres a height field on its median and spreads it over 0..1 (robust to outliers)"""
    med = float(np.median(h))
    lo, hi = np.percentile(h, 1.0), np.percentile(h, 99.0)
    span = max(abs(hi - med), abs(med - lo), 1e-5)
    return np.clip(0.5 + (h - med) / (2.0 * span), 0.0, 1.0).astype(np.float32)


def make_height(diffuse, normal, height, size, atlas=False):
    """returns an H x W float height map (0..1, 0.5 = the surface) at most size pixels wide"""
    ref = next(a for a in (diffuse, normal, height) if a is not None)
    h, w = ref.shape[:2]
    s = min(1.0, float(size) / max(h, w))
    th, tw = max(4, int(round(h * s))), max(4, int(round(w * s)))
    parts = []
    if normal is not None:
        n = resize(normal[:, :, :3] * 2.0 - 1.0, tw, th)
        # Code Modification - Model Displacement: model textures are UV atlases with empty areas
        # (black or invalid normals, black colour) between the islands; their slopes would leak
        # into the integrated heights as large lumps, so they are made flat first.
        if atlas:
            length = np.sqrt(np.sum(n * n, axis=2))
            empty = (length < 0.5) | (n[:, :, 2] < 0.05)
            if diffuse is not None:
                empty |= luminance(resize(diffuse[:, :, :3], tw, th)) < 0.01
            n = n.copy()
            n[empty] = (0.0, 0.0, 1.0)
        # End of Code Modification - Model Displacement
        z = height_from_normals(n)
        # the integration drifts at low frequencies (tiling seams, slanted normal maps): keep the
        # shapes up to about an eighth of the texture
        z = z - gaussian(z[:, :, None], max(2.0, tw / 8.0))[:, :, 0]
        parts.append((normalize_height(z), 0.4 if height is not None else 1.0))
    if height is not None:
        parts.append((normalize_height(luminance(resize(height[:, :, :3], tw, th))), 0.6))
    if not parts:
        # only a colour map: its fine detail, dark = deep, at half strength (least reliable source)
        lum = luminance(resize(diffuse[:, :, :3], tw, th))
        hp = lum - gaussian(lum[:, :, None], max(2.0, tw / 32.0))[:, :, 0]
        parts.append((0.5 + (normalize_height(hp) - 0.5) * 0.5, 1.0))
    total = sum(wt for _, wt in parts)
    out = sum(p * wt for p, wt in parts) / total
    # a light blur: the tessellation samples one texel per vertex and would show single pixel spikes
    out = gaussian(out[:, :, None], 0.7)[:, :, 0]
    return np.clip(out, 0.0, 1.0)
# End of Code Modification - Displacement Tessellation


def make_orm(cls, diffuse, normal, specular, args):
    """returns an H x W x 3 float array: ambient occlusion, roughness, metalness"""
    ref = diffuse if diffuse is not None else (normal if normal is not None else specular)
    h, w = ref.shape[:2]
    can_metal, rough_dull, rough_gloss = CLASSES[cls]

    if specular is not None:
        spec = luminance(resize(specular[:, :, :3], w, h) if specular.shape[:2] != (h, w) else specular[:, :, :3])
        spec = np.clip(spec, 0.0, 1.0)
    else:
        spec = np.full((h, w), 0.1, np.float32)
    gloss = np.power(spec, 0.6)
    rough = rough_dull + (rough_gloss - rough_dull) * gloss

    ao = np.ones((h, w), np.float32)
    if normal is not None:
        n = normal[:, :, :3] * 2.0 - 1.0
        if n.shape[:2] != (h, w):
            n = resize(n, w, h)
        # bumpy at the pixel scale = rougher (normal variance, like Toksvig)
        nz = np.clip(n[:, :, 2] / np.maximum(np.sqrt((n ** 2).sum(axis=2)), 1e-4), 0.0, 1.0)
        variance = 1.0 - gaussian(nz[:, :, None], 1.0)[:, :, 0]
        rough = rough + np.clip(variance * 0.5, 0.0, 0.15)
        # cavities: below the local average height
        height = height_from_normals(n)
        span = max(float(height.max() - height.min()), 1e-4)
        height /= span
        cavity = gaussian(height[:, :, None], max(2.0, w / 128.0))[:, :, 0] - height
        ao = np.clip(1.0 - np.maximum(cavity, 0.0) * args.ao_strength * 4.0, 0.55, 1.0)

    metal = np.zeros((h, w), np.float32)
    if can_metal:
        # bright specular = bare metal; dull specular (paint, rust, grime) stays dielectric
        metal = np.clip((spec - 0.12) / 0.25, 0.0, 1.0)
        metal = metal * metal * (3.0 - 2.0 * metal)
        if diffuse is not None:
            d = diffuse[:, :, :3]
            rust = np.clip((d[:, :, 0] - d[:, :, 2]) * 3.0 - 0.3, 0.0, 1.0) * (1.0 - gloss)
            metal *= 1.0 - rust
            rough = np.maximum(rough, rust * 0.8)
            # The PBR model takes a metal's colour from the colour map, but Doom 3 keeps a metal's
            # brightness in the specular map and paints the colour map dark: such pixels would turn
            # into near black mirrors. Where the colour map is dark they stay a glossy dielectric.
            dl = luminance(d)
            bright = np.clip((dl - 0.08) / 0.22, 0.0, 1.0)
            metal *= bright * bright * (3.0 - 2.0 * bright)

    return np.stack([ao, np.clip(rough, 0.02, 1.0), metal], axis=2)


# ---------------------------------------------------------------------------------------------
# Jobs
# ---------------------------------------------------------------------------------------------


def job_upscale(task):
    """one image: task = (game dirs, source path, output path, role, detail source, args)"""
    fs_dirs, src, dst, role, detail_src, args = task
    fs = worker_fs(fs_dirs)
    arr = load_image(fs, src)
    if arr is None:
        return src, "unreadable"
    up = Upscaler(args)
    name = dst.lower()
    if role == "normal":
        detail = load_image(fs, detail_src) if detail_src else None
        out = up.normal(arr, name, detail)
    elif role == "height":
        out = up.height(arr)
    elif role == "specular":
        out = up.color(arr, name, grain=0.5)
    elif role == "skip":
        out = arr
    else:
        out = up.color(arr, name)
    save_tga(dst, out)
    return src, "ok %dx%d -> %dx%d%s" % (arr.shape[1], arr.shape[0], out.shape[1], out.shape[0],
                                         " (no AI)" if up.ai_missed else "")


def job_pbr(task):
    """one material: task = (game dirs, out dir, material name, class, diffuse, normal, specular, orm path, args)"""
    fs_dirs, out_dir, name, cls, dpath, npath, spath, orm_rel, args = task
    fs = worker_fs(fs_dirs)

    # prefer the upscaled images so the ORM map has the same resolution as the colour map

    def load(path, rel):
        if rel:
            up = os.path.join(out_dir, rel)
            if os.path.exists(up):
                try:
                    return np.asarray(Image.open(up).convert("RGBA")).astype(np.float32) / 255.0
                except Exception:
                    # damaged by an interrupted older run: set aside so the next run redoes it
                    os.replace(up, up + ".bad")
        return load_image(fs, path) if path else None

    d = load(dpath[0], dpath[1]) if dpath else None
    n = load(npath[0], npath[1]) if npath else None
    s = load(spath[0], spath[1]) if spath else None
    if d is None and n is None and s is None:
        return name, "no images"
    orm = make_orm(cls, d, n, s, args)
    # Code Modification - Remaster Memory: ORM maps are capped at --orm-size; at the colour map's
    # 4x size they cost gigabytes of video memory for little visible gain (roughness, metal and
    # cavities change slowly across a surface).
    oh, ow = orm.shape[:2]
    if max(oh, ow) > args.orm_size:
        sc = float(args.orm_size) / max(oh, ow)
        orm = np.clip(resize(orm, max(1, int(round(ow * sc))), max(1, int(round(oh * sc)))), 0.0, 1.0)
    # End of Code Modification - Remaster Memory
    save_tga(os.path.join(out_dir, orm_rel), orm)
    return name, "ok"


# Code Modification - Displacement Tessellation
def job_height(task):
    """one height map: task = (game dirs, out dir, material name, diffuse, normal, height, disp path, args)"""
    fs_dirs, out_dir, name, dpath, npath, hpath, disp_rel, args = task
    fs = worker_fs(fs_dirs)

    # the upscaled images when they exist, so the heights follow the upscaled detail
    def load(pr):
        if not pr:
            return None
        path, rel = pr
        if rel:
            up = os.path.join(out_dir, rel)
            if os.path.exists(up):
                try:
                    return np.asarray(Image.open(up).convert("RGB")).astype(np.float32) / 255.0
                except Exception:
                    pass
        return load_image(fs, path)

    d, n, hm = load(dpath), load(npath), load(hpath)
    if d is None and n is None and hm is None:
        return name, "no images"
    height = make_height(d, n, hm, args.disp_size, atlas=disp_rel.startswith("models/"))    # Code Modification - Model Displacement
    save_tga(os.path.join(out_dir, disp_rel), np.repeat(height[:, :, None], 3, axis=2))
    return name, "ok"
# End of Code Modification - Displacement Tessellation


_worker_fs = {}
_ai_session = None  # esrgan.Upscaler4x of this worker process
# Code Modification - Remaster AI Recovery
_ai_tile = None         # tile size of this worker, halved after each GPU failure
_ai_fail_streak = 0     # textures in a row that failed every try
AI_TRIES = 3
AI_RETRY_PAUSE = 5      # seconds, times the try number
AI_MIN_TILE = 64
AI_GIVE_UP = 5
NOAI_LIST = "d3remaster_noai.txt"   # textures made without AI while the AI was on: redone next run
# End of Code Modification - Remaster AI Recovery


def worker_fs(dirs):
    key = tuple(dirs)
    if key not in _worker_fs:
        _worker_fs[key] = GameFS(dirs)
    return _worker_fs[key]


def first_leaf(expr, want_role=None):
    if expr is None:
        return None
    for name, role in expr.leaves:
        if want_role is None or role == want_role or (want_role == "normal" and role is None):
            return name
    return None


# ---------------------------------------------------------------------------------------------
# Glass: the translucent "glass" materials get one stage running glprogs/d3remaster_glass.vfp
# (our own program in mods/d3remaster): refraction of the scene behind, Fresnel reflection of
# the material's environment cube map, its colour map as a tint, its additive map as grime and
# frosted edges made from the game's own frost decal. No new textures are drawn.
# ---------------------------------------------------------------------------------------------

# anything that already renders to or reads the screen, or changes per entity state in ways a
# single stage can't follow, keeps its original stages
GLASS_SKIP_TOKENS = {"mirrorrendermap", "remoterendermap", "xrayrendermap", "_currentrender", "program",
                     "vertexprogram", "fragmentprogram", "megatexture", "videomap", "soundmap", "guisurf",
                     "if", "decal_macro", "polygonoffset", "mirror", "portalsky"}
# id's big windows already refract with a heat haze stage: those are rebuilt too, the stage's
# normal map is kept and their smudge mask (a maskcolor stage) becomes the reflection mask
GLASS_HAZE_TOKENS = {"_currentrender", "program", "vertexprogram", "fragmentprogram"}
GLASS_TINT_BLENDS = {"diffusemap", "filter", "modulate", "blend", "gl_dst_color"}
GLASS_FROST = "textures/decals/frosty"
GLASS_DEFAULT_ENV = "env/gen1"


class GlassPlan:
    def __init__(self):
        self.remove = []        # (start, end) offsets in the material body
        self.tint = None        # image program text
        self.tint_scale = 1.0
        self.overlay = None
        self.bump = None
        self.env = None
        self.refl_mask = None   # image whose alpha scales the reflection
        self.frost = True


def plan_glass(m, text):
    """returns a GlassPlan when the material is translucent glass we can rebuild, else None"""
    if not m.name.startswith(("textures/", "models/")) or m.name.startswith("textures/decals/"):
        return None
    body = text[m.body_open:m.body_close]
    clean = strip_comments_keep_offsets(body)
    toks = list(tokens(clean))
    low = [t[0].lower() for t in toks]
    skip = GLASS_SKIP_TOKENS.intersection(low)
    if skip:
        programs = [low[k + 1] for k, t in enumerate(low[:-1]) if t in ("program", "fragmentprogram", "vertexprogram")]
        if not skip <= GLASS_HAZE_TOKENS or not programs or not all("heathaze" in p for p in programs):
            return None
    plan = GlassPlan()
    # on models and crystals the texture tiles don't follow the shape: no frosted edges there
    if m.name.startswith("models/") or "crystal" in m.name:
        plan.frost = False
    top = set()
    depth = 0
    i, n = 0, len(toks)
    stage_start = None
    blend = imgexpr = cube = None
    scale = 1.0
    while i < n:
        t = low[i]
        if t == "{":
            depth += 1
            if depth == 1:
                stage_start = toks[i][1]
                blend = imgexpr = cube = haze_normal = None
                mask = False
                scale = 1.0
            i += 1
            continue
        if t == "}":
            if depth == 1:
                plan.remove.append((stage_start, toks[i][2]))
                if haze_normal:
                    plan.bump = plan.bump or haze_normal
                elif mask:
                    # "maskcolor / map makealpha(x)": the alpha of x masks the reflection
                    if imgexpr and plan.refl_mask is None:
                        plan.refl_mask = imgexpr
                elif cube:
                    plan.env = plan.env or cube
                elif imgexpr and blend == "add":
                    plan.overlay = plan.overlay or imgexpr
                elif imgexpr and (blend in GLASS_TINT_BLENDS or blend is None):
                    if plan.tint is None:
                        plan.tint, plan.tint_scale = imgexpr, scale
                elif imgexpr and blend == "bumpmap":
                    plan.bump = plan.bump or imgexpr
            depth -= 1
            i += 1
            continue
        if depth == 0:
            top.add(t)
            if t in LIT_KEYS and i + 1 < n:
                _e, j, st, en = parse_image_program(toks, i + 1)
                expr = body[st:en]
                if t == "diffusemap" and plan.tint is None:
                    plan.tint = expr
                elif t == "bumpmap":
                    plan.bump = plan.bump or expr
                plan.remove.append((toks[i][1], en))
                i = j
                continue
            i += 1
            continue
        # inside a stage
        if t == "blend" and i + 1 < n:
            blend = low[i + 1]
            i += 2
            continue
        if t == "map" and i + 1 < n:
            _e, j, st, en = parse_image_program(toks, i + 1)
            imgexpr = body[st:en]
            i = j
            continue
        if t == "cubemap" and i + 1 < n:
            cube = toks[i + 1][0]
            i += 2
            continue
        if t == "maskcolor":
            mask = True
        if t == "fragmentmap" and i + 2 < n and toks[i + 1][0] == "1":
            k = i + 2
            while k < n and low[k] in ("cubemap", "cameracubemap", "nearest", "linear", "clamp", "noclamp",
                                       "zeroclamp", "alphazeroclamp", "forcehighquality", "uncompressed",
                                       "highquality", "nopicmip"):
                k += 1
            _e, j, st, en = parse_image_program(toks, k)
            haze_normal = body[st:en]
            i = j
            continue
        if t == "scale" and i + 3 < n and low[i + 2] == ",":
            try:
                a, b = float(toks[i + 1][0]), float(toks[i + 3][0])
                scale = (a + b) * 0.5
            except ValueError:
                pass
            i += 4
            continue
        i += 1
    if "glass" not in top or "translucent" not in top:
        return None
    return plan


def glass_tint_gain(fs, expr, cache):
    """the tint is normalized so its average brightness is about 0.85: dark colour maps that
    were drawn as lit diffuse would otherwise turn the pane into sunglasses"""
    if not expr:
        return 1.0
    leaf = expr
    m = re.search(r"[A-Za-z0-9_/\\.-]+\.(tga|jpg)|[A-Za-z0-9_/\\.-]+$", expr.strip())
    if "(" in expr:
        inner = [t for t in re.split(r"[(),\s]+", expr) if t and t.lower() not in IMAGE_FUNCS
                 and not re.match(r"^-?[0-9.]+$", t)]
        leaf = inner[0] if inner else None
    elif m:
        leaf = m.group(0)
    if not leaf:
        return 1.0
    key = leaf.lower()
    if key not in cache:
        gain = 1.0
        src, _rel = resolve_image(fs, leaf)
        img = load_image(fs, src) if src else None
        if img is not None:
            avg = float(luminance(img[:, :, :3]).mean())
            gain = min(3.0, max(1.0, 0.85 / max(avg, 1e-3)))
        cache[key] = gain
    return cache[key]


def glass_normal(fs, expr, cache):
    """a normal map expression for the glass stage: id's heat haze glass sometimes uses a grey
    smudge image as its "normal map", which is turned into a real one with heightmap()"""
    if "(" in expr:
        return expr
    key = expr.lower()
    if key not in cache:
        grey = False
        src, _rel = resolve_image(fs, expr)
        img = load_image(fs, src) if src else None
        if img is not None and img.shape[2] >= 3:
            grey = float(np.abs(img[:, :, 0] - img[:, :, 2]).mean()) < 0.01
        cache[key] = "heightmap(%s, 1)" % expr if grey else expr    # Code Modification - Glass Look: 1 (was 3), smudges are faint
    return cache[key]


def glass_body(m, text, plan, gain, args):
    body = text[m.body_open:m.body_close]
    for st, en in sorted(plan.remove, reverse=True):
        body = body[:st] + body[en:]
    body = re.sub(r"\n[ \t]*\n(?:[ \t]*\n)+", "\n\n", body).rstrip() + "\n"
    frost = args.glass_frost if plan.frost else 0.0
    if plan.bump:
        # wrapped so the image is loaded on its own: the bumpmap copy of the same file is
        # stored swizzled for the interaction programs
        normal, nstrength = "forceHighQuality scale(%s, 1, 1, 1, 1)" % plan.bump, 1.0
    else:
        normal, nstrength = "_white", 0.0
    return body + (
        "\n\t// d3remaster glass: refraction, Fresnel reflection and frosted edges (glprogs/d3remaster_glass.vfp)\n"
        "\t{\n"
        "\t\tprogram\t\td3remaster_glass.vfp\n"
        "\t\tvertexParm\t0\t%g, %g, %g, %g\n"
        "\t\tvertexParm\t1\t%g, %g, %g, %g\n"
        "\t\tvertexParm\t2\tparm0, parm1, parm2, %g\n"
        "\t\tvertexParm\t3\t%.3f, %g, %g, %g\n"
        "\t\tfragmentMap\t0\t_currentRender\n"
        "\t\tfragmentMap\t1\t%s\n"
        "\t\tfragmentMap\t2\t%s\n"
        "\t\tfragmentMap\t3\t%s\n"
        "\t\tfragmentMap\t4\t_currentRenderBlur\n"
        "\t\tfragmentMap\t5\tcubeMap %s\n"
        "\t\tfragmentMap\t6\t%s\n"
        "\t\tfragmentMap\t7\t%s\n"
        "\t}\n" % (
            plan.tint_scale, nstrength, args.glass_frost_width, frost,
            args.glass_refraction, args.glass_frost_blur, 0.04, args.glass_reflection,
            args.glass_tint if plan.tint else 0.0,
            gain, args.glass_grime if plan.overlay else 0.0, 1.0, 0.35,
            normal, plan.tint or "_white", GLASS_FROST,
            plan.env or GLASS_DEFAULT_ENV, plan.overlay or "_black", plan.refl_mask or "_white"))


# ---------------------------------------------------------------------------------------------
# Liquids: lava, slime, goo, blood and water keep their own material (lit, opaque, its own
# scrolling art) and get a "postProcessOverlay" drawn on top that reads them back rippled by the
# engine's world ripple field (_liquidRipples: entities moving through the liquid, with
# r_liquidSim 1), flowing with two drifting layers of the game's heat haze normal map, with a
# Fresnel reflection. Their PBR roughness is set low so SSR / RT reflections see them as wet.
# ---------------------------------------------------------------------------------------------

LIQUID_NAME_RE = re.compile(r"lava|slime|water|goo(?!d)|gizpool|nuke|radiogoop|sludge|toxic|acid|blood_?pool")
# rock / lava transitions, stains, vents, lights and effect textures are not a liquid surface
LIQUID_SKIP_RE = re.compile(r"blend|cracked|trim|lfwall|warprock|stain|vent|light|splash|bump|particle|decal")
LIQUID_SKIP_TOKENS = {"mirrorrendermap", "remoterendermap", "xrayrendermap", "_currentrender", "program",
                      "vertexprogram", "fragmentprogram", "guisurf", "postprocessoverlay", "portalsky"}
# kind: flow scale (per world unit), flow strength, scroll u / v per second, distortion, ripple strength,
#       F0, reflection strength, reflection colour, crest glow, PBR roughness
LIQUID_KINDS = {
    "lava":  (1 / 256.0, 0.06, 0.010, 0.004, 0.6, 0.7, 0.02, 0.15, (1.0, 0.8, 0.6), 0.35, 0.35),
    "slime": (1 / 192.0, 0.08, 0.020, 0.010, 1.0, 1.0, 0.04, 0.50, (0.8, 1.0, 0.8), 0.10, 0.12),
    "blood": (1 / 160.0, 0.05, 0.010, 0.006, 0.8, 1.0, 0.04, 0.60, (1.0, 0.75, 0.75), 0.05, 0.15),
    "water": (1 / 128.0, 0.07, 0.030, 0.020, 1.2, 1.2, 0.02, 0.90, (0.85, 0.9, 1.0), 0.0, 0.05),
}
LIQUID_FLOW_NORMAL = "textures/sfx/vp1"
LIQUID_SUFFIX = "__d3rliquid"


BURN_MAP = "models/monsters/imp/imp_dis.tga"
BURN_STAGES = """
	{	// d3remaster: burn-away like the demons (shader parm 7 = time of death, g_burnAllEnemies)
		if	parm7
		blend	gl_zero, gl_one
		map	%s
		alphaTest	0.05 + 0.3 * (time - parm7)
	}
	{	// d3remaster: the glowing burn edge
		if	parm7
		privatePolygonOffset	-1
		blend	gl_one, gl_zero
		map	%s
		alphaTest	0.3 * (time - parm7)
	}
""" % (BURN_MAP, BURN_MAP)


def burn_material_names(fs):
    """Materials the enemy meshes and skins use outside models/monsters/: zombie heads, the
    soldiers' heads and helmets."""
    names = set()
    for prefix in ("models/md5/monsters/", "models/md5/characters/npcs/zheads/", "models/md5/heads/"):
        for path in fs.list(prefix, ".md5mesh"):
            data = fs.read(path) or b""
            for m in re.finditer(rb'shader\s+"([^"]+)"', data):
                names.add(m.group(1).decode("latin-1").lower())
    for path in fs.list("skins/", ".skin"):
        text = (fs.read(path) or b"").decode("latin-1")
        for m in re.finditer(r'skin\s+\S*monsters\S*\s*\{([^}]*)\}', text, re.I):
            for tok in re.findall(r'"?([A-Za-z0-9_/\\.]+)"?', m.group(1)):
                names.add(tok.replace("\\", "/").lower())
    return names


# Code Modification - Model Displacement
def animated_material_names(fs):
    """Materials of every md5 (animated) mesh and the skins that replace them: characters,
    monsters, view weapons."""
    names = set()
    for path in fs.list("models/md5/", ".md5mesh"):
        data = fs.read(path) or b""
        for m in re.finditer(rb'shader\s+"([^"]+)"', data):
            names.add(m.group(1).decode("latin-1").lower())
    for path in fs.list("skins/", ".skin"):
        text = (fs.read(path) or b"").decode("latin-1")
        for m in re.finditer(r'skin\s+\S+\s*\{([^}]*)\}', text, re.I):
            for tok in re.findall(r'"?([A-Za-z0-9_/\\.]+)"?', m.group(1)):
                names.add(tok.replace("\\", "/").lower())
    return names
# End of Code Modification - Model Displacement


# Code Modification - Hipoly Meshes
def md5_vert_count(data):
    return sum(int(n) for n in re.findall(rb"numverts\s+(\d+)", data))


def hipoly_material_names(fs, folders):
    """materials of the md5 meshes in the mod's zzz_*.pk4 files that have far more vertices than
    the game's own mesh of the same path (stump-only copies keep the game's vertex count)"""
    names = set()
    for folder in folders:
        if not folder or not os.path.isdir(folder):
            continue
        for n in sorted(os.listdir(folder)):
            if not (n.lower().startswith("zzz_") and n.lower().endswith(".pk4")):
                continue
            try:
                z = zipfile.ZipFile(os.path.join(folder, n))
            except (OSError, zipfile.BadZipFile):
                continue
            with z:
                for info in z.infolist():
                    path = info.filename.replace("\\", "/").lower()
                    if not path.endswith(".md5mesh"):
                        continue
                    data = z.read(info)
                    stock = fs.read(path) or b""
                    if not stock or md5_vert_count(data) < HIPOLY_VERT_RATIO * md5_vert_count(stock):
                        continue
                    for m in re.finditer(rb'shader\s+"([^"]+)"', data):
                        names.add(m.group(1).decode("latin-1").lower())
    # entity skins (zombie variants, imp and hell knight skins) swap those materials at run time:
    # their replacements are drawn on the same hipoly surfaces
    if names:
        for path in fs.list("skins/", ".skin"):
            text = (fs.read(path) or b"").decode("latin-1")
            for m in re.finditer(r'skin\s+\S+\s*\{([^}]*)\}', text, re.I):
                body = m.group(1)
                body = re.sub(r'\bmodel\s+\S+', '', body, flags=re.I)
                toks = [t.replace("\\", "/").lower() for t in re.findall(r'"?([A-Za-z0-9_/\\.]+)"?', body)]
                for a, b in zip(toks[0::2], toks[1::2]):
                    if a in names:
                        names.add(b)
    return names
# End of Code Modification - Hipoly Meshes


# Code Modification - Wet Blood Decals: the levels' own blood decals become lit, wet decals like the
# d3remaster gore (user, 2026-12-21: blood placed in the maps was still drawn unlit). The Vulkan
# renderer blends a decal with a diffusemap stage into the G-buffer, so a material with diffuse
# (coverage in alpha), bump and specular stages and a pbrParms roughness takes the room's light and
# reflections. Only single-stage unlit blood decals are rebuilt; the image comes from the player's
# own copy of the game.
WET_DECAL_RE = re.compile(r"blood|splat")
WET_DECAL_SKIP_RE = re.compile(r"glow")
WET_DECAL_DIR = "textures/d3remaster/wetdecals/"
WET_DECAL_SPEC = "textures/d3remaster/gore/wet_s.tga"     # in base/zz_d3remaster_gore.pk4
WET_DECAL_ROUGHNESS = 0.15
WET_STAGE_KEYS = {"clamp", "zeroclamp", "alphazeroclamp", "vertexcolor", "inversevertexcolor", "colored"}
WET_BLENDS = {("gl_zero", "gl_one_minus_src_color"): "inverse", ("gl_dst_color", "gl_zero"): "filter",
              ("filter",): "filter", ("blend",): "alpha", ("gl_src_alpha", "gl_one_minus_src_alpha"): "alpha"}


def plan_wet_decal(m, text):
    """(stage kind, image name, top level text, stage lines to keep) for a level's unlit blood decal
    we can rebuild as a lit one, else None"""
    name = m.name
    if not name.startswith("textures/decals") or m.diffuse or m.has_pbr:
        return None
    leaf = name.rsplit("/", 1)[-1]
    if not WET_DECAL_RE.search(leaf) or WET_DECAL_SKIP_RE.search(leaf):
        return None
    body = strip_comments_keep_offsets(text[m.body_open:m.body_close])
    if not re.search(r"\b(decal_macro|polygonoffset)\b|\bsort\s+decal\b", body, re.I):
        return None
    # the top level text and the one stage, by braces
    top, stages, depth, start = [], [], 0, 0
    for k, ch in enumerate(body):
        if ch == "{":
            if depth == 0:
                top.append(body[start:k])
                start = k + 1
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                stages.append(body[start:k])
                start = k + 1
            elif depth < 0:
                return None
    top.append(body[start:])
    if len(stages) != 1 or depth != 0:
        return None
    blend = image = None
    keep = []
    for line in stages[0].splitlines():
        words = line.split()
        if not words:
            continue
        key = words[0].lower()
        if key == "blend":
            blend = tuple(w.lower() for w in " ".join(words[1:]).replace(",", " ").split())
        elif key == "map" and len(words) >= 2:
            image = words[1].strip('"')
            extra = [w.lower() for w in words[2:]]
            if any(w not in WET_STAGE_KEYS for w in extra):
                return None
            keep.extend(extra)
        elif key in WET_STAGE_KEYS and len(words) == 1:
            keep.append(key)
        elif key in ("rgb", "rgba"):
            # the decal's fade: on a lit decal it has to scale the coverage (alpha) too
            keep.append("rgba " + " ".join(words[1:]))
        else:
            return None
    kind = WET_BLENDS.get(blend or ())
    if kind is None or not image:
        return None
    top_text = " ".join(" ".join(top).split())
    # a bare "sort" right before the stage brace (some id decals): it would take the next keyword
    top_text = re.sub(r"\bsort\s*$", "", top_text, flags=re.I).strip()
    return kind, image, top_text, keep


def wet_decal_maps(rgba, kind):
    """(diffuse RGBA, normal RGB) from a blood decal image drawn with the given blend"""
    rgb = rgba[:, :, :3]
    if kind == "inverse":           # dst * (1 - src): the image is how much is taken away
        a = rgb.max(axis=2)
    elif kind == "filter":          # dst * src: the image is what is let through
        a = 1.0 - rgb.min(axis=2)
    else:
        a = rgba[:, :, 3] if rgba.shape[2] == 4 else rgb.max(axis=2)
    a = np.clip(a, 0.0, 1.0)
    # fresh blood: deep red, darker where it is thick
    albedo = np.stack([0.30 - 0.14 * a, 0.012 + 0.0 * a, 0.012 + 0.0 * a], axis=2)
    diffuse = np.concatenate([albedo, a[:, :, None]], axis=2)
    h = a.shape[0]
    height = gaussian(a, max(1.0, h / 160.0))
    gy, gx = np.gradient(height)
    strength = h / 48.0
    n = np.stack([-gx * strength, gy * strength, np.ones_like(height)], axis=2)
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    return diffuse, n * 0.5 + 0.5


def wet_decal_body(m, plan, rel):
    kind, image, top, keep = plan
    clamp = next((t for t in keep if t in ("clamp", "zeroclamp", "alphazeroclamp")), "")
    colour = [t for t in keep if t not in ("clamp", "zeroclamp", "alphazeroclamp")]
    out = ["\n\t// d3remaster: lit wet blood (was an unlit %s decal of %s)\n" % (kind, image)]
    # "translucent" would keep the lit stages from being drawn as a lit decal: coverage is the
    # diffuse alpha now
    top = re.sub(r"\btranslucent\b", "", top, flags=re.I)
    # the top level keywords one per line (qer_editorimage skips the rest of its line)
    top = re.sub(r"\s+(?=(?:qer_editorimage|description|nonsolid|noimpact|decal_macro|noshadows|"
                 r"polygonoffset|sort|decalinfo|discrete|noselfshadow|twosided|surfaceparm|"
                 r"guisurf|deform|blood|flesh|metal|stone)\b)", "\n\t", " " + top, flags=re.I)
    out.append("\t" + top.strip() + "\n")
    if not re.search(r"\b(decal_macro|polygonoffset)\b", top, re.I):
        out.append("\tpolygonOffset 1\n")      # the renderer takes decals with a polygon offset as lit decals
    out.append("\tpbrParms %.2f 0\n" % WET_DECAL_ROUGHNESS)
    out.append("\t{\n\t\tblend diffusemap\n\t\tmap %s_d.tga%s\n%s\t}\n" % (
        rel, (" " + clamp) if clamp else "", "".join("\t\t%s\n" % t for t in colour)))
    out.append("\t{\n\t\tblend bumpmap\n\t\tmap %s_n.tga%s\n\t}\n" % (rel, (" " + clamp) if clamp else ""))
    out.append("\t{\n\t\tblend specularmap\n\t\tmap %s\n%s\t}\n" % (
        WET_DECAL_SPEC, "".join("\t\t%s\n" % t for t in colour)))
    return "".join(out)
# End of Code Modification - Wet Blood Decals


def plan_liquid(m, text):
    """returns (kind, env cube) for a liquid surface material we can overlay, else None"""
    name = m.name
    if not name.startswith(("textures/", "models/")) or name.startswith(
            ("textures/decals/", "textures/particles/", "models/monsters/", "models/characters/")):
        return None
    body = text[m.body_open:m.body_close]
    toks = list(tokens(strip_comments_keep_offsets(body)))
    low = [t[0].lower() for t in toks]
    if LIQUID_SKIP_TOKENS.intersection(low):
        return None
    # the overlay draws the undeformed triangles: only "deform turbulent" (texture coordinates) is fine
    for k, t in enumerate(low[:-1]):
        if t == "deform" and low[k + 1] != "turbulent":
            return None
    leaf = name.rsplit("/", 1)[-1]
    # rock with a little lava in it would ripple the rock too
    if "rock" in leaf and not leaf.startswith("lava"):
        return None
    by_name = LIQUID_NAME_RE.search(leaf) and not LIQUID_SKIP_RE.search(leaf)
    surface = "liquid" in low and not LIQUID_SKIP_RE.search(leaf)
    if not (by_name or surface):
        return None
    if "lava" in leaf:
        kind = "lava"
    elif "blood" in leaf:
        kind = "blood"
    elif re.search(r"slime|goo|gizpool|nuke|radiogoop|sludge|toxic|acid", leaf):
        kind = "slime"
    else:
        kind = "water"
    env = None
    for k, t in enumerate(low[:-1]):
        if t == "cubemap":
            env = toks[k + 1][0]
            break
    return kind, env


def liquid_overlay(name, kind, env):
    fs_, fl, su, sv, dist, rip, f0, refl, col, glow, _rough = LIQUID_KINDS[kind]
    return (
        "%s%s\n"
        "{\n"
        "\t// d3remaster %s overlay: ripples (_liquidRipples), flow and Fresnel reflection (glprogs/d3remaster_liquid.vfp)\n"
        "\tnoshadows\n"
        "\tnonsolid\n"
        "\tnoimpact\n"
        "\t{\n"
        "\t\tprogram\t\td3remaster_liquid.vfp\n"
        "\t\tvertexParm\t0\t%g, %g, time * %g, time * %g\n"
        "\t\tvertexParm\t1\t%g, %g, %g, %g\n"
        "\t\tvertexParm\t2\t%g, %g, %g, %g\n"
        "\t\tfragmentMap\t0\t_currentRender\n"
        "\t\tfragmentMap\t1\t_liquidRipples\n"
        "\t\tfragmentMap\t2\tforceHighQuality scale(%s, 1, 1, 1, 1)\n"
        "\t\tfragmentMap\t3\tcubeMap %s\n"
        "\t}\n"
        "}\n\n" % (name, LIQUID_SUFFIX, kind, fs_, fl, su, sv, dist, rip, f0, refl,
                   col[0], col[1], col[2], glow, LIQUID_FLOW_NORMAL, env or GLASS_DEFAULT_ENV))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--game", required=True, action="append",
                    help="game data folder (e.g. 'Doom 3/base'); repeat for an expansion after base")
    ap.add_argument("--out", default=None, help="output mod folder (default: d3remaster next to the first --game folder)")
    ap.add_argument("--mod-source", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "mods", "d3remaster"),
                    help="our own mod content to merge in (default: mods/d3remaster of this repository)")
    ap.add_argument("--scale", type=int, default=4, choices=(1, 2, 4), help="upscale factor (default 4)")
    ap.add_argument("--max-size", type=int, default=4096, help="largest output texture side")
    ap.add_argument("--detail", type=float, default=0.06, help="strength of synthesized fine detail (0 = none)")
    ap.add_argument("--sharpen", type=float, default=0.35, help="unsharp mask amount after resampling")
    ap.add_argument("--ai-model", default="x4plus",
                    help="built-in AI model: x4plus (best) or general (about 10x faster); with --ai-upscaler the "
                         "model name passed to that program (-n)")
    ap.add_argument("--ai-blend", type=float, default=0.5, help="share of the AI result in colour maps (0..1)")
    ap.add_argument("--ai-device", default="gpu", choices=("gpu", "cpu", "auto"),
                    help="where the built-in AI runs; cpu works everywhere but takes days for the whole game")
    ap.add_argument("--ai-jobs", type=int, default=2, help="worker processes while the AI upscales (each holds a GPU session)")
    ap.add_argument("--ai-tile", type=int, default=128,
                    help="AI tile size in source pixels: smaller is shorter GPU work per call (Windows resets the "
                         "driver after 2 s) and less GPU memory; halved automatically after a GPU failure")
    ap.add_argument("--ai-cache", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "models"),
                    help="folder for the downloaded AI weights and the generated network")
    ap.add_argument("--ai-upscaler", default=None,
                    help="use an external Real-ESRGAN ncnn-vulkan program (e.g. upscayl-bin.exe) instead of the built-in one")
    ap.add_argument("--ai-models", default=None, help="model folder of --ai-upscaler (-m)")
    ap.add_argument("--no-ai", action="store_true", help="Lanczos and synthesized detail only")
    ap.add_argument("--ao-strength", type=float, default=1.0, help="strength of the cavity occlusion")
    ap.add_argument("--prefixes", default="textures/,models/,particles/",
                    help="comma separated image folders to upscale (guis and fonts stay pixel exact)")
    ap.add_argument("--no-upscale", action="store_true", help="only generate PBR maps and materials")
    ap.add_argument("--no-pbr", action="store_true", help="only upscale")
    ap.add_argument("--no-glass", action="store_true", help="keep the original glass materials")
    # Code Modification - Glass Look: 0.2 (was 1.0). Full strength through the glass bump maps bent the view
    # like a warped plastic sheet (user, 2026-12-21); window glass is flat and only bends it a little.
    ap.add_argument("--glass-refraction", type=float, default=0.2, help="how strongly glass bends the view (0 = none)")
    ap.add_argument("--glass-frost", type=float, default=0.85, help="strength of the frosted edges (0 = none)")
    ap.add_argument("--glass-frost-width", type=float, default=0.12, help="width of the frosted edge, share of a texture tile")
    ap.add_argument("--glass-frost-blur", type=float, default=1.5, help="blur of the view through the frost (engine side: r_currentRenderBlur)")
    ap.add_argument("--glass-reflection", type=float, default=1.0, help="strength of the Fresnel reflection")
    ap.add_argument("--glass-tint", type=float, default=0.6, help="how much the colour map tints the glass")
    ap.add_argument("--glass-grime", type=float, default=0.5, help="strength of additive streak / grime maps")
    ap.add_argument("--no-liquids", action="store_true", help="keep the original lava, slime and water materials")
    ap.add_argument("--no-wet-decals", action="store_true", help="keep the levels' blood decals unlit")    # Code Modification - Wet Blood Decals
    # Code Modification - Displacement Tessellation
    ap.add_argument("--no-displacement", action="store_true", help="no height maps for the engine's displacement")
    ap.add_argument("--disp-scale", type=float, default=1.0, help="scale of the displacement depth of every material")
    ap.add_argument("--disp-size", type=int, default=1024, help="largest height map side")
    ap.add_argument("--orm-size", type=int, default=1024, help="largest ORM (PBR) map side")    # Code Modification - Remaster Memory
    # End of Code Modification - Displacement Tessellation
    ap.add_argument("--no-burn", action="store_true", help="don't give zombies and soldiers the demons' burn-away stages")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    ap.add_argument("--force", action="store_true", help="redo images that already exist in --out")
    # Code Modification - Remaster Release: the mod is shared as textures plus our own files only;
    # everything that is a copy of the game's files is made on the player's PC from their own copy.
    ap.add_argument("--release", default=None, metavar="ZIP",
                    help="after generating, pack a release: the generated images and our own files (tool, mod source, "
                         "licenses), without the copies of the game's files (materials, cfg, gui, maps, subtitles)")
    ap.add_argument("--install", action="store_true",
                    help="player side of a release: keep the shipped images and make the rest from the player's game")
    # End of Code Modification - Remaster Release
    # Code Modification - Remaster Packing: the last step writes the engine's compressed image cache
    # itself (d3cache.py, no game launch) and packs the mod into pk4s (d3pack.py), so levels load in
    # seconds instead of re-compressing ~20 GB of tga files.
    ap.add_argument("--no-pack", action="store_true",
                    help="leave the mod as loose files (no image cache, no pk4s)")
    ap.add_argument("--unpack", action="store_true",
                    help="only move the packed loose files back into the mod folder and remove its pk4s")
    # End of Code Modification - Remaster Packing
    # Code Modification - Remaster Installer: a clean build, and Resurrection of Evil as a second
    # mod folder that shares the Doom 3 one (see run_roe_shared below)
    ap.add_argument("--clean", action="store_true",
                    help="delete the mod folder and its work folders (<mod>_sources, <mod>_cache) first")
    ap.add_argument("--shared-mod", default=None, metavar="FOLDER",
                    help="expansion build: the finished mod of the first --game folder; only what comes from the "
                         "later --game folders is made, the shared mod's pk4s are hard linked in")
    # End of Code Modification - Remaster Installer
    args = ap.parse_args()
    if args.install:
        args.no_upscale = True      # Code Modification - Remaster Release: the release brings the images
    find_ai_upscaler(args)

    if not args.out:
        args.out = os.path.join(os.path.dirname(os.path.abspath(args.game[0])), "d3remaster")
    out_dir = os.path.abspath(args.out)
    for g in args.game:
        if os.path.abspath(g) == out_dir:
            sys.exit("d3remaster: --out must be a separate folder, not the game data folder")
    # Code Modification - Remaster Installer: --clean starts from nothing; the folders are only
    # removed when they look like ours (a d3remaster state file or pk4), never a game folder
    if args.clean:
        clean_mod(out_dir)
    # End of Code Modification - Remaster Installer
    os.makedirs(out_dir, exist_ok=True)
    # Code Modification - Remaster Packing: generation works on the loose files, so the ones a
    # previous run packed come back first (nothing is redone) and the old pk4s are removed.
    d3pack.unpack_mod(out_dir)
    if args.unpack:
        return
    # End of Code Modification - Remaster Packing
    fs = GameFS(args.game)
    print("d3remaster %s: %d files in the game data -> %s" % (VERSION, len(fs.files), out_dir))
    # Code Modification - Remaster Installer: in an expansion build, files of the first --game
    # folder (Doom 3's base) are already in the shared mod: own(path) says what this build makes
    shared = os.path.abspath(args.shared_mod) if args.shared_mod else None
    if shared and len(args.game) < 2:
        sys.exit("d3remaster: --shared-mod needs the expansion as a second --game folder")

    def own(path):
        return not shared or fs.origin.get((path or "").lower(), 0) > 0
    # End of Code Modification - Remaster Installer
    mod_src = os.path.abspath(args.mod_source)
    if os.path.isdir(mod_src):
        install_mod_source(mod_src, out_dir)
        # Code Modification - Gore Textures
        if not shared:
            write_base_gore_pk4(mod_src, os.path.abspath(args.game[0]))
        # End of Code Modification - Gore Textures
        # Code Modification - Remaster Installer: the launcher's mod list tells the two apart
        if shared:
            with open(os.path.join(out_dir, "description.txt"), "w") as f:
                f.write("Doom 3 Remastered: Resurrection of Evil")
        # End of Code Modification - Remaster Installer
        apply_map_patches(fs, os.path.join(mod_src, "patches", "maps"), out_dir, own)
        write_vt_builds(os.path.join(mod_src, "vt"), out_dir)
    else:
        print("note: no mod source folder at %s, only generated files are written" % mod_src)

    # --- materials -----------------------------------------------------------------------
    texts = {}
    materials = []
    for path in fs.list("materials/", ".mtr"):
        raw = fs.read(path)
        text = raw.decode("latin-1")
        texts[path] = text
        materials.extend(parse_materials(text, path))
    # Code Modification - Remaster PBR Coverage: model surfaces that name a texture with no material
    implicit_text = implicit_materials(fs, set(m.name.lower() for m in materials))
    if implicit_text:
        texts[IMPLICIT_MTR] = implicit_text
        materials.extend(parse_materials(implicit_text, IMPLICIT_MTR))
    # End of Code Modification - Remaster PBR Coverage
    lit = [m for m in materials if (m.diffuse or m.bump or m.specular) and not m.has_pbr]
    print("%d materials, %d lit" % (len(materials), len(lit)))

    # --- images and the role they are used in --------------------------------------------
    prefixes = tuple(p.strip().lower() for p in args.prefixes.split(",") if p.strip())
    roles = {}            # image name -> role
    detail_for = {}       # normal map -> colour map of the same material

    def note(name, role):
        if name and roles.get(name.lower()) in (None, "color"):
            roles[name.lower()] = role

    for m in materials:
        for name, role in m.images:
            note(name, role or "color")
        for expr, kind in ((m.diffuse, "color"), (m.specular, "specular")):
            if expr:
                for name, role in expr.leaves:
                    note(name, role or kind)
        if m.bump:
            for name, role in m.bump.leaves:
                note(name, role or "normal")
            nl = first_leaf(m.bump, "normal")
            dl = first_leaf(m.diffuse)
            if nl and dl:
                detail_for.setdefault(nl.lower(), dl.lower())

    # a run with another --scale than the last one redoes the images (and their ORM maps): outputs
    # older than the moment the scale changed are stale. Kept in a file so a resumed run keeps going.
    upscaler = "lanczos"
    if args.ai_onnx:
        upscaler = "esrgan-%s%d" % (args.ai_model, round(args.ai_blend * 100))
    elif args.ai_upscaler:
        upscaler = "%s%d" % (args.ai_model if args.ai_models else "ai", round(args.ai_blend * 100))
    # Code Modification - Remaster Release: an install keeps whatever images the release shipped
    stale_before = 0.0 if args.install else scale_epoch(out_dir, "x%d+%s" % (args.scale, upscaler))
    # End of Code Modification - Remaster Release

    def current(path):
        return os.path.exists(path) and not args.force and os.path.getmtime(path) >= stale_before

    # Code Modification - Remaster Memory: ORM maps made before --orm-size are redone when larger
    def orm_current(path):
        if not current(path):
            return False
        try:
            with Image.open(path) as im:
                return max(im.size) <= args.orm_size
        except Exception:
            return False
    # End of Code Modification - Remaster Memory

    # Code Modification - Remaster AI Recovery: textures an earlier run made without AI
    noai_path = os.path.join(out_dir, NOAI_LIST)
    noai = set()
    if os.path.exists(noai_path):
        with open(noai_path) as f:
            noai = set(line.strip().lower() for line in f if line.strip())
    # End of Code Modification - Remaster AI Recovery
    tasks = []
    resolved = {}
    for name, role in sorted(roles.items()):
        src, rel = resolve_image(fs, name)
        if not src:
            continue
        resolved[name] = (src, rel)
        if args.no_upscale or not rel.startswith(prefixes) or not own(src):
            continue
        dst = os.path.join(out_dir, rel)
        if current(dst) and not ( args.ai_onnx and rel.lower() in noai ):    # Code Modification - Remaster AI Recovery
            continue
        dsrc = None
        if role == "normal" and name in detail_for:
            dsrc = resolve_image(fs, detail_for[name])[0]
        tasks.append((args.game, src, dst, role, dsrc, args))

    if tasks:
        jobs = min(args.jobs, max(1, args.ai_jobs)) if args.ai_onnx else args.jobs
        print("upscaling %d images x%d with %d jobs ..." % (len(tasks), args.scale, jobs))
        statuses = run(job_upscale, tasks, jobs)
        # Code Modification - Remaster AI Recovery: keep the list of what still lacks the AI
        if args.ai_onnx:
            for task, status in zip(tasks, statuses):
                rel = os.path.relpath(task[2], out_dir).replace("\\", "/").lower()
                if status.endswith("(no AI)"):
                    noai.add(rel)
                elif status.startswith("ok"):
                    noai.discard(rel)
            if noai:
                print("note: %d textures were made without the AI upscaler; the next run makes them again" % len(noai))
        # End of Code Modification - Remaster AI Recovery
    # Code Modification - Remaster AI Recovery
    if noai or os.path.exists(noai_path):
        with open(noai_path, "w") as f:
            f.write("".join(sorted(r + "\n" for r in noai)))
    # End of Code Modification - Remaster AI Recovery

    # --- PBR maps and material files ---------------------------------------------------------
    # --- glass ------------------------------------------------------------------------------
    glass_edits = {}      # material file -> [(start, end, text)]
    glass_names = set()
    if not args.no_glass:
        gains = {}
        normals = {}
        args.glass_frost_width = max(args.glass_frost_width, 0.001)
        for m in materials:
            plan = plan_glass(m, texts[m.file])
            if not plan:
                continue
            gain = glass_tint_gain(fs, plan.tint, gains)
            if plan.bump:
                plan.bump = glass_normal(fs, plan.bump, normals)
            glass_edits.setdefault(m.file, []).append(
                (m.body_open, m.body_close, glass_body(m, texts[m.file], plan, gain, args)))
            glass_names.add(m.name)
        print("%d glass materials rebuilt (refraction, Fresnel reflection, frosted edges)" % len(glass_names))

    # --- burn away ------------------------------------------------------------------------
    # The demons burn away after death through two material stages switched on by shader parm 7
    # (the time of death); zombies and soldiers have none, so with g_burnAllEnemies they would just
    # vanish. Their materials get the imp's stages, with the imp's noise map, which suits any skin.
    burn_count = 0
    if not args.no_burn and fs.exists(BURN_MAP):
        burn_mats = burn_material_names(fs)
        for m in materials:
            if m.name in glass_names or m.translucent or not m.diffuse:
                continue
            low = m.name.lower()
            if not ( low.startswith("models/monsters/") or low in burn_mats ):
                continue
            body = texts[m.file][m.body_open:m.body_close]
            if "parm7" in body.lower():
                continue      # burns already, or uses parm 7 for something else
            glass_edits.setdefault(m.file, []).append((m.body_open, m.body_open, BURN_STAGES))
            burn_count += 1
        print("%d monster materials got burn-away stages" % burn_count)

    # --- liquids ---------------------------------------------------------------------------
    liquid_names = {}     # material name -> kind
    liquid_text = []
    if not args.no_liquids:
        for m in materials:
            if m.name in glass_names:
                continue
            plan = plan_liquid(m, texts[m.file])
            if not plan:
                continue
            kind, env = plan
            liquid_names[m.name] = kind
            rough = LIQUID_KINDS[kind][-1]
            glass_edits.setdefault(m.file, []).append((m.body_open, m.body_open,
                "\n\tpostProcessOverlay %s%s\t// d3remaster: %s ripples and reflections\n\tpbrParms %.2f 0.00\n"
                % (m.name, LIQUID_SUFFIX, kind, rough)))
            liquid_text.append(liquid_overlay(m.name, kind, env))
        counts = {}
        for k in liquid_names.values():
            counts[k] = counts.get(k, 0) + 1
        print("%d liquid materials got ripple / reflection overlays (%s)" % (
            len(liquid_names), ", ".join("%d %s" % (n, k) for k, n in sorted(counts.items())) or "none"))

    # Code Modification - Wet Blood Decals
    wet_count = 0
    if not args.no_wet_decals:
        for m in materials:
            if m.name in glass_names or m.name in liquid_names:
                continue
            plan = plan_wet_decal(m, texts[m.file])
            if not plan:
                continue
            path, _rel = resolve_image(fs, plan[1])
            if not path:
                continue
            rel = WET_DECAL_DIR + re.sub(r"[^a-z0-9_]+", "_", m.name)
            dpath = os.path.join(out_dir, rel + "_d.tga")
            npath = os.path.join(out_dir, rel + "_n.tga")
            if not shared_has(shared, rel + "_d.tga") and not (current(dpath) and current(npath)):
                # the upscaled copy of this run when there is one, else the game's own image
                up = os.path.join(out_dir, _rel) if _rel else None
                img = None
                if up and os.path.exists(up):
                    try:
                        with Image.open(up) as im:
                            img = np.asarray(im.convert("RGBA" if "A" in im.getbands() else "RGB")).astype(np.float32) / 255.0
                    except Exception:
                        img = None
                if img is None:
                    img = load_image(fs, path)
                if img is None:
                    continue
                diffuse, normal = wet_decal_maps(img, plan[0])
                save_tga(dpath, diffuse)
                save_tga(npath, normal)
            glass_edits.setdefault(m.file, []).append((m.body_open, m.body_close, wet_decal_body(m, plan, rel)))
            wet_count += 1
        print("%d blood decals of the levels made lit and wet" % wet_count)
    # End of Code Modification - Wet Blood Decals

    if not args.no_pbr:
        report = []
        pbr_tasks = []
        inserts = {}      # material file -> [(offset, text)]
        orm_queued = set()
        for m in lit:
            cls = classify(m)
            dl = first_leaf(m.diffuse)
            nl = first_leaf(m.bump, "normal")
            sl = first_leaf(m.specular)
            dpath = resolved.get(dl.lower()) if dl else None
            npath = resolved.get(nl.lower()) if nl else None
            spath = resolved.get(sl.lower()) if sl else None
            if dpath:
                orm_rel = os.path.splitext(dpath[1])[0] + "_orm.tga"
                line = "\n\tpbrMap %s\t// d3remaster: %s\n" % (orm_rel, cls)
                # materials sharing a colour map share its ORM map: generate it once
                if orm_rel not in orm_queued and not orm_current(os.path.join(out_dir, orm_rel)) \
                        and not shared_has(shared, orm_rel):
                    orm_queued.add(orm_rel)
                    pbr_tasks.append((args.game, out_dir, m.name, cls, dpath, npath, spath, orm_rel, args))
            elif m.name in liquid_names:
                line = ""     # the liquid insert carries pbrParms
            else:
                # no colour map to put a texture on: class constants
                _can_metal, dull, gloss = CLASSES[cls]
                line = "\n\tpbrParms %.2f %.2f\t// d3remaster: %s\n" % ((dull + gloss) * 0.5, 1.0 if _can_metal else 0.0, cls)
            if m.name in glass_names:
                report.append((m.name, m.file, "glass", dl or "", nl or "", sl or "", "glass shader"))
                continue
            if m.name in liquid_names:
                cls = liquid_names[m.name]
            if line:
                inserts.setdefault(m.file, []).append((m.body_open, line))
            report.append((m.name, m.file, cls, dl or "", nl or "", sl or "", "map" if dpath else "parms"))

        if pbr_tasks:
            print("generating %d PBR maps ..." % len(pbr_tasks))
            run(job_pbr, pbr_tasks, args.jobs)

        for path, ins in inserts.items():
            for off, line in ins:
                glass_edits.setdefault(path, []).append((off, off, line))

        with open(os.path.join(out_dir, "d3remaster_report.csv"), "w", newline="") as f:
            wr = csv.writer(f)
            wr.writerow(["material", "file", "class", "diffuse", "normal", "specular", "pbr"])
            wr.writerows(report)
        print("%d materials got PBR data (report: d3remaster_report.csv)" % len(report))

    # Code Modification - Displacement Tessellation: a height map per colour map of every opaque lit
    # material, generated after the upscaling above so it follows the new detail
    if not args.no_displacement:
        disp_tasks = []
        disp_queued = set()
        animated = animated_material_names(fs)    # Code Modification - Model Displacement
        hipoly = hipoly_material_names(fs, (out_dir, shared))    # Code Modification - Hipoly Meshes
        if hipoly:
            print("%d materials are on hipoly meshes: displacement depth %.2f" % (len(hipoly), DISP_HIPOLY_DEPTH))
        count = 0
        for m in lit:
            if m.translucent or m.name in glass_names or m.name in liquid_names:
                continue
            dl = first_leaf(m.diffuse)
            nl = first_leaf(m.bump, "normal")
            hl = first_leaf(m.bump, "height")
            dpath = resolved.get(dl.lower()) if dl else None
            if not dpath:
                continue
            npath = resolved.get(nl.lower()) if nl else None
            hpath = resolved.get(hl.lower()) if hl else None
            cls = classify(m)
            depth = DISP_DEPTH.get(cls, DISP_DEPTH["generic"]) * args.disp_scale
            # Code Modification - Model Displacement: characters, monsters and other animated models
            # (a head is about 12 units tall) and flesh on models get a much smaller depth than walls.
            if m.name.lower() in animated or ( m.name.startswith("models/") and cls == "flesh" ):
                depth = min(depth, DISP_MODEL_DEPTH * args.disp_scale)
            # End of Code Modification - Model Displacement
            if m.name.lower() in hipoly:    # Code Modification - Hipoly Meshes
                depth = min(depth, DISP_HIPOLY_DEPTH * args.disp_scale)
            if depth <= 0:
                continue
            disp_rel = os.path.splitext(dpath[1])[0] + "_disp.tga"
            disp_path = os.path.join(out_dir, disp_rel)
            # Code Modification - Model Displacement: model height maps from before the atlas masking are redone
            model_stale = disp_rel.startswith("models/") and os.path.exists(disp_path) and \
                os.path.getmtime(disp_path) < DISP_MODEL_EPOCH and not args.install
            # End of Code Modification - Model Displacement
            if disp_rel not in disp_queued and (model_stale or not current(disp_path)) and not shared_has(shared, disp_rel):
                disp_queued.add(disp_rel)
                disp_tasks.append((args.game, out_dir, m.name, dpath, npath, hpath, disp_rel, args))
            line = "\n\tdisplacementMap %s\n\tdisplacementParms %.2f 0.5\t// d3remaster: %s\n" % (disp_rel, depth, cls)
            glass_edits.setdefault(m.file, []).append((m.body_open, m.body_open, line))
            count += 1
        if disp_tasks:
            print("generating %d displacement height maps ..." % len(disp_tasks))
            run(job_height, disp_tasks, args.jobs)
        print("%d materials got displacement height maps (engine: r_vkTessellation 1)" % count)
    # End of Code Modification - Displacement Tessellation

    # material copies: PBR lines inserted, glass materials rebuilt
    for path, edits in glass_edits.items():
        if not own(path):
            continue    # Code Modification - Remaster Installer: the shared mod has this copy
        text = texts[path]
        for st, en, new in sorted(edits, key=lambda e: (e[0], e[1]), reverse=True):
            text = text[:st] + new + text[en:]
        dst = os.path.join(out_dir, path)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        tmp = "%s.%d.part" % (dst, os.getpid())
        with open(tmp, "w", encoding="latin-1", newline="") as f:
            f.write("// d3remaster %s: copy of the original with pbrMap / pbrParms added and glass rebuilt\n" % VERSION)
            f.write(text)
        os.replace(tmp, dst)

    liquid_path = os.path.join(out_dir, "materials", "zz_d3remaster_liquids.mtr")
    if liquid_text:
        os.makedirs(os.path.dirname(liquid_path), exist_ok=True)
        with open(liquid_path, "w", encoding="latin-1", newline="") as f:
            f.write("// d3remaster %s: overlays of the liquid materials, drawn by postProcessOverlay\n\n" % VERSION)
            f.writelines(liquid_text)
    elif os.path.exists(liquid_path):
        os.remove(liquid_path)

    # Settings come in two kinds. remaster.cfg (run by the mod's autoexec.cfg at every start) only
    # holds what the generated data needs. Everything the player may change in the options is a
    # default in the mod's default.cfg, which the engine runs before the player's own dhewm.cfg,
    # so a choice made in the menu (the gore slider, head bob, HUD) sticks.
    with open(os.path.join(out_dir, "remaster.cfg"), "w") as f:
        f.write("// written by d3remaster: exec remaster.cfg (what the generated data needs)\n")
        f.write("seta r_pbr 1\n")
        # written out so the current gore budgets replace values an older version left archived
        f.write("seta g_goreSprayCount 30\n")
        f.write("seta g_goreCeilingDrips 1\n")
        f.write("seta g_goreCeilingSplash 0.6\n")
        f.write("seta g_goreWoundDripRate 3\n")
        f.write("seta g_goreMaxDrops 1536\n")
        f.write("seta g_goreMaxDecalsPerFrame 64\n")
        f.write("// interactive water: func_liquid and the ripples of lava, slime and water\n")
        f.write("seta r_liquidSim 1\n")
        f.write("seta r_liquidRipples 1\n")
        # Code Modification - Displacement Tessellation: the height maps above give walls real depth
        if not args.no_displacement:
            f.write("// real geometric depth from the generated height maps (compute tessellation)\n")
            f.write("seta r_vkTessellation 1\n")
        # End of Code Modification - Displacement Tessellation
        f.write("// the original .dds copies in the game data would hide the upscaled .tga files\n")
        f.write("seta image_usePrecompressedTextures 0\n")
        # Code Modification - Remaster Memory: the 4x textures need block compression to fit in
        # video memory; older setups left image_useCompression 0 in autoexec.cfg.
        f.write("seta image_useCompression 1\n")
        # normal maps as RXGB in BC3, the engine default the Vulkan shaders read (1 = plain BC3
        # without the channel swap, 0 = uncompressed: older setups left 0 in autoexec.cfg)
        f.write("seta image_useNormalCompression 2\n")
        # End of Code Modification - Remaster Memory
    write_mod_default_cfg(fs, out_dir)
    add_pda_map_button(fs, out_dir)
    add_remaster_menu_options(fs, out_dir)    # Code Modification - Remaster Menu Options
    keep_player_autoexec(args.game, out_dir)
    with open(os.path.join(out_dir, "README_NOT_FOR_DISTRIBUTION.txt"), "w") as f:
        f.write("Generated by d3remaster from your own copy of the game.\n"
                "This folder holds copies of the game's own files: keep it for your own use and do\n"
                "not upload it as it is. To share the mod, run the tool with --release <zip>, which\n"
                "packs only the remastered textures and our own files (see docs/Licensing.md).\n")
    print("done: start the game with +set fs_game %s (or pick it in the launcher)" % os.path.basename(out_dir))
    if args.release:
        build_release(args, out_dir)    # Code Modification - Remaster Release
    # Code Modification - Remaster Packing: after the release, which reads the loose images
    if not args.no_pack:
        d3pack.pack_mod(args, out_dir, fs)
    # End of Code Modification - Remaster Packing
    if shared:
        link_shared_pk4s(shared, out_dir)    # Code Modification - Remaster Installer


# ---------------------------------------------------------------------------------------------
# Our own mod content (mods/d3remaster): copied as is, map patches applied, MegaTexture lists
# ---------------------------------------------------------------------------------------------

MOD_SOURCE_SKIP = {"readme.md", ".gitignore", ".keep"}

# Code Modification - Gore Textures: our own blood textures also go into the standard game (the user
# asked for them there too): they are packed into <Doom 3>/base/zz_d3remaster_gore.pk4 instead of the
# mod folder. The mod still sees them, because base is searched under every mod; one copy keeps
# the materials from being defined twice.
GORE_PK4 = "zz_d3remaster_gore.pk4"


def is_gore_file(rel):
    rel = rel.replace("\\", "/").lower()
    return rel.startswith("textures/d3remaster/gore/") or os.path.basename(rel) in (
        "zz_d3remaster_gore.mtr", "zz_d3remaster_gore.prt")


def write_base_gore_pk4(src, base_dir):
    entries = []
    for root, _dirs, names in os.walk(src):
        for n in names:
            rel = os.path.relpath(os.path.join(root, n), src).replace("\\", "/")
            if is_gore_file(rel):
                entries.append((rel.lower(), os.path.join(root, n)))
    if not entries:
        return
    dst = os.path.join(base_dir, GORE_PK4)
    tmp = dst + ".part"
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
        for arc, path in sorted(entries):
            z.write(path, arc)
    # a running game (or Explorer's preview) holds the pk4 open on Windows: retry for a few seconds,
    # then go on with the rest of the build instead of stopping it; an identical pk4 needs no swap
    for attempt in range(10):
        try:
            os.replace(tmp, dst)
            break
        except PermissionError:
            if os.path.exists(dst) and _same_pk4(tmp, dst):
                os.remove(tmp)
                print("%s is in use but already up to date" % dst)
                return
            time.sleep(1.0)
    else:
        print("warning: %s is in use (is Doom 3 running?); the new gore files are left in %s. "
              "Close the game and run the installer again to put them in place." % (dst, tmp))
        return
    print("%d gore files of our own -> %s (standard game and mods)" % (len(entries), dst))


def _same_pk4(a, b):
    """same files with the same contents (CRCs), whatever the zip timestamps"""
    try:
        with zipfile.ZipFile(a) as za, zipfile.ZipFile(b) as zb:
            return sorted((i.filename, i.CRC) for i in za.infolist()) == sorted((i.filename, i.CRC) for i in zb.infolist())
    except (OSError, zipfile.BadZipFile):
        return False
# End of Code Modification - Gore Textures


def install_mod_source(src, out_dir):
    copied = 0
    for root, dirs, names in os.walk(src):
        rel_root = os.path.relpath(root, src).replace("\\", "/")
        if rel_root.split("/")[0] in ("patches", "vt"):
            continue      # inputs of the steps below, not game files
        for n in names:
            if n.lower() in MOD_SOURCE_SKIP:
                continue
            rel = os.path.normpath(os.path.join(rel_root, n))
            # Code Modification - Gore Textures: these live in base (write_base_gore_pk4)
            if is_gore_file(rel):
                stale = os.path.join(out_dir, rel.lower())
                if os.path.exists(stale):
                    os.remove(stale)      # left by tool 1.15
                continue
            # End of Code Modification - Gore Textures
            dst = os.path.join(out_dir, rel.lower())
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copy2(os.path.join(root, n), dst)
            copied += 1
    print("installed %d files of our own mod content" % copied)


HUNK_RE = re.compile(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@")


def apply_unified_diff(original_lines, patch_text):
    """applies a unified diff; hunks must match exactly (raises ValueError otherwise)"""
    out = []
    pos = 0
    lines = patch_text.splitlines()
    i = 0
    while i < len(lines):
        m = HUNK_RE.match(lines[i])
        if not m:
            i += 1
            continue
        start = int(m.group(1)) - 1
        if m.group(2) == "0":
            start += 1
        if start < pos:
            raise ValueError("overlapping hunks")
        out.extend(original_lines[pos:start])
        pos = start
        i += 1
        while i < len(lines) and not lines[i].startswith("@@"):
            l = lines[i]
            if l.startswith(("diff ", "index ")):
                break     # next file of a multi file patch
            if l.startswith("\\"):
                i += 1
                continue
            tag, body = (l[:1], l[1:]) if l else (" ", "")
            if tag in (" ", "-"):
                if pos >= len(original_lines) or original_lines[pos].rstrip("\r\n") != body.rstrip("\r\n"):
                    raise ValueError("context mismatch at line %d" % (pos + 1))
                if tag == " ":
                    out.append(original_lines[pos])
                pos += 1
            elif tag == "+":
                out.append(body + "\n")
            i += 1
    out.extend(original_lines[pos:])
    return out


def apply_map_patches(fs, patch_dir, out_dir, own=lambda path: True):
    if not os.path.isdir(patch_dir):
        return
    for root, _dirs, names in os.walk(patch_dir):
        for n in sorted(names):
            if not n.lower().endswith(".patch"):
                continue
            rel = os.path.relpath(os.path.join(root, n), patch_dir).replace("\\", "/")
            map_rel = "maps/" + rel[:-len(".patch")].lower() + ".map"
            if fs.exists(map_rel) and not own(map_rel):
                continue    # Code Modification - Remaster Installer: the shared mod has it
            data = fs.read(map_rel)
            if data is None:
                print("warning: %s: the game has no %s" % (rel, map_rel))
                continue
            with open(os.path.join(root, n), encoding="latin-1") as f:
                patch = f.read()
            try:
                result = apply_unified_diff(data.decode("latin-1").splitlines(True), patch)
            except ValueError as e:
                print("warning: %s does not apply to your %s (%s)" % (rel, map_rel, e))
                continue
            dst = os.path.join(out_dir, map_rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, "w", encoding="latin-1", newline="") as f:
                f.writelines(result)
            print("reworked %s: run 'dmap %s' in game to compile it" % (map_rel, map_rel[5:-4]))


# Code Modification - Remaster PBR Coverage
# Surfaces of the game's maps and models that name a texture for which no material exists (found by
# reading every .proc, .md5mesh, .lwo and .ase of Doom 3 and Resurrection of Evil). The engine gives
# such a name an implicit unlit material ("blend blend" with the image), so these parts were drawn
# full bright, without lighting, shadows or PBR. They get a lit material with the maps that sit next
# to the texture. Names left out on purpose: the flashlight's beam, bulb and flare, which are glows.
IMPLICIT_MTR = "materials/zz_d3remaster_implicit.mtr"
IMPLICIT_LIT = (
    "models/characters/player_character/body/belt2",
    "models/characters/player_character/helmet/helmet3",
    "models/mapobjects/lab/tablecart1/tablecart1a",
    "models/mapobjects/swinglights/work/swinglighttex2",
    "models/monsters/hunter_berzerk/berzerker2_heart",
    "textures/object/tecpipe2sil_d",
)


def implicit_materials(fs, defined):
    def first(cands):
        for c in cands:
            if resolve_image(fs, c)[0]:
                return c
        return None

    out = []
    for name in IMPLICIT_LIT:
        if name in defined or not resolve_image(fs, name)[0]:
            continue
        stem = name[:-2] if name.endswith("_d") else name
        bump = first((name + "_local", stem + "_local", name + "_l", stem + "_l"))
        spec = first((name + "_s", stem + "_s"))
        out.append("%s\n{\n\tdiffusemap\t%s\n" % (name, name))
        if bump:
            out.append("\tbumpmap\t\t%s\n" % bump)
        if spec:
            out.append("\tspecularmap\t%s\n" % spec)
        out.append("}\n\n")
    if not out:
        return ""
    return "// d3remaster: lit materials for surfaces that had none (the engine drew them unlit)\n\n" + "".join(out)
# End of Code Modification - Remaster PBR Coverage


# Code Modification - Remaster Installer
def clean_mod(out_dir):
    """--clean: removes the mod folder and its work folders. The mod folder is only removed when it
    looks like one this tool made (its state file, report, remaster.cfg or pk4s inside), so a
    mistyped --out can't wipe something else."""
    mod = os.path.basename(out_dir.rstrip("\\/")).lower()

    def ours(path):
        if not os.path.isdir(path):
            return False
        names = [n.lower() for n in os.listdir(path)]
        return not names or any(n.startswith(("d3remaster_", "zz_%s_" % mod)) or n in ("remaster.cfg", mod)
                                for n in names)

    for path in (out_dir, d3pack.sources_dir(out_dir), d3pack.cache_save_dir(out_dir)):
        if os.path.isdir(path):
            # the work folders carry our suffixes in their names; the mod folder is checked
            if path == out_dir and not ours(path):
                sys.exit("d3remaster: --clean: %s does not look like a d3remaster folder, not removed" % path)
            print("clean: removing %s" % path)
            shutil.rmtree(path)


def shared_has(shared, rel):
    """an expansion build takes a generated file from the shared (Doom 3) mod when it has it"""
    if not shared:
        return False
    return any(os.path.exists(os.path.join(d, rel)) for d in (shared, d3pack.sources_dir(shared)))


def link_shared_pk4s(shared, out_dir):
    """Resurrection of Evil runs with fs_game_base d3xp, so the engine searches base, d3xp and the
    expansion mod, never the Doom 3 mod folder. Its pk4s are hard linked into the expansion mod
    (same files on disk, no extra space; a copy where links can't be made). Their names sort before
    the expansion's own pk4s (zz_d3remaster_data < zz_d3remaster_roe_...), so the expansion's
    versions of shared files win."""
    mod = os.path.basename(shared.rstrip("\\/")).lower()
    own_prefix = "zz_%s_" % os.path.basename(out_dir.rstrip("\\/")).lower()
    for n in os.listdir(out_dir):
        low = n.lower()
        if low.startswith("zz_%s_" % mod) and low.endswith(".pk4") and not low.startswith(own_prefix):
            os.remove(os.path.join(out_dir, n))
    linked = copied = 0
    for n in sorted(os.listdir(shared)):
        low = n.lower()
        if not ( low.startswith("zz_%s_" % mod) and low.endswith(".pk4") ):
            continue
        a, b = os.path.join(shared, n), os.path.join(out_dir, n)
        try:
            os.link(a, b)
            linked += 1
        except OSError:
            shutil.copy2(a, b)
            copied += 1
    print("shared: %d pk4s of %s linked in%s" % (linked + copied, shared, (" (%d copied)" % copied) if copied else ""))
# End of Code Modification - Remaster Installer


REMASTER_DEFAULTS = """
// ---- d3remaster defaults (the options menu can change all of these; your choices are kept) ----
// gameplay: a shotgun that deserves the name
seta g_shotgunDamageScale 2.5
seta g_shotgunSpreadScale 0.65
// gore: Game options > Gore Amount (0 off, 1 standard, 2 = 2x, 3 = 4x, 4 = 8x, 5 = 16x)
seta g_gore 1
// brutal deaths: limbs come off, every dead enemy burns away like the demons
seta g_dismember 1
// limb damage: limbs come off living enemies and fly off bleeding, head and legs kill, guts spill
seta g_limbDamage 1
// explosions that kill burst enemies into a red mist with their limbs and guts flying
seta g_goreExplode 1
seta g_burnAllEnemies 1
seta g_keepCorpses 1
// survival: magazines 1.5x smaller, a narrower flashlight beam, darker fill light
seta g_clipSizeScale 0.6667
seta g_flashlightConeScale 0.7
seta g_ambientLightScale 0.65
// survival balance: enemies hit twice as hard (the harder skills scale on top of that), a pistol
// that rewards placed shots. Ammo is halved by the exploration scales below, not here.
seta g_ammoPickupScale 1
seta g_enemyDamageScale 2
seta g_pistolDamageScale 1.5
seta g_headshotScale 2
seta g_headshotKill 1
seta r_vkProjectileLightShadows 1
// exploration: the main path and dead enemies give half the ammo, health and armour; lockers,
// storage cabinets and gun racks give double. Game Options > Default Resources (g_defaultResources 1)
// brings back the original amounts. Every PDA or video found adds 2
// maximum health (up to 50) and heals 10, health stations hold half and need the area's PDA,
// late levels are leaner still and the bosses tougher.
seta g_defaultResources 0
seta g_pathSupplyScale 0.5
seta g_stashSupplyScale 2
seta g_enemyDropScale 0.5
seta g_lateGameSupplyScale 0.75
seta g_logMaxHealthBonus 2
seta g_logHealBonus 10
seta g_healthStationScale 0.5
seta g_healthStationNeedsPDA 1
seta g_bossHealthScale 1.5
// modern comfort: widescreen HUD, gentle head bob, hitmarker, subtitles, map screen, gamepad
seta hud_anchor 1
seta g_headBob 2
seta g_hitmarker 1
seta g_subtitles 1
seta com_skipIntroVideos 1
seta joy_rumble 1
seta g_aimAssist 0.5
bind m toggleMap
"""


PDA_MAP_BUTTON = """
	// d3remaster: opens the level map over the PDA (game command "pdaMap"; the map key works too)
	windowDef D3RMapButton {
		rect	8, 4, 112, 22
		backcolor	0.05, 0.2, 0.22, 0.75
		bordersize	1
		bordercolor	0.6, 1, 1, 0.6
		text	"MAP  [M]"
		textscale	0.25
		textalign	1
		textaligny	-2
		forecolor	0.6, 1, 1, 1
		font	"fonts/an"
		onMouseEnter {
			set "backcolor" "0.1 0.45 0.5 0.9" ;
		}
		onMouseExit {
			set "backcolor" "0.05 0.2 0.22 0.75" ;
		}
		onAction {
			set "cmd" "pdaMap" ;
		}
	}
"""


def add_pda_map_button(fs, out_dir):
    """The PDA has no tabs: a Map button goes on top of it (top left corner). The game's pda.gui
    is copied with the button added just before the desktop window's closing brace."""
    original = (fs.read("guis/pda.gui") or b"").decode("latin-1")
    end = original.rstrip().rfind("}")
    if end < 0 or "D3RMapButton" in original:
        return
    dst = os.path.join(out_dir, "guis", "pda.gui")
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(dst, "w", encoding="latin-1", newline="") as f:
        f.write(original[:end] + PDA_MAP_BUTTON.replace("\n", "\r\n" if "\r\n" in original else "\n") + original[end:])


# Code Modification - Remaster Menu Options: the remaster's options live in the game's own Options
# menu (main menu and the in-game Esc menu are the same mainmenu.gui): a Default Resources tick box on
# the Game page, and "REMASTER >" / "EFFECTS >" buttons that turn the Game and System pages into extra
# pages of options. The game's own controls on the page are hidden while those pages show. The F10
# settings menu keeps the same options for the standard game, whose menu file is not changed.
BOOL = ("Off;On", "0;1")
REMASTER_GAME_PAGES = [
    ("GORE", [
        ("Gore Amount", "g_gore", "choice", ("Off;Standard;2X;4X;8X;16X", "0;1;2;3;4;5")),
        ("Realistic Blood Textures", "g_goreTextures", "choice", BOOL),
        ("Wet Lit Blood", "g_goreWetBlood", "choice", BOOL),
        ("Dismemberment", "g_dismember", "choice", BOOL),
        ("Limb Damage", "g_limbDamage", "choice", BOOL),
        ("Limb Toughness", "g_limbHealth", "slider", (0.1, 2.0, 0.1)),
        ("Explosions Burst Enemies", "g_goreExplode", "choice", BOOL),
        ("Corpses Stay", "g_keepCorpses", "choice", BOOL),
        ("Enemy Damage", "g_enemyDamageScale", "slider", (0.5, 4.0, 0.25)),
        ("Boss Health", "g_bossHealthScale", "slider", (0.5, 4.0, 0.25)),
        ("Headshots Kill Humans", "g_headshotKill", "choice", BOOL),
        ("Hitmarker", "g_hitmarker", "choice", BOOL),
        ("Weapon Field of View", "r_weaponFov", "slider", (0, 120, 5)),
    ]),
    ("SUPPLIES", [
        ("Default Resources", "g_defaultResources", "choice", BOOL),
        ("Ammo from Pickups", "g_ammoPickupScale", "slider", (0.0, 2.0, 0.25)),
        ("Supplies on the Main Path", "g_pathSupplyScale", "slider", (0.0, 2.0, 0.25)),
        ("Supplies in Lockers", "g_stashSupplyScale", "slider", (0.0, 4.0, 0.25)),
        ("Supplies Dropped by Enemies", "g_enemyDropScale", "slider", (0.0, 2.0, 0.25)),
        ("Late Levels Factor", "g_lateGameSupplyScale", "slider", (0.0, 2.0, 0.25)),
        ("Max Health per PDA", "g_logMaxHealthBonus", "slider", (0, 10, 1)),
        ("Health per PDA", "g_logHealBonus", "slider", (0, 50, 5)),
        ("Health Station Charge", "g_healthStationScale", "slider", (0.0, 2.0, 0.25)),
        ("Stations Need the PDA", "g_healthStationNeedsPDA", "choice", BOOL),
    ]),
    ("HUD", [
        ("Head Bob", "g_headBob", "choice", ("Off;Original;Gentle", "0;1;2")),
        ("Widescreen HUD", "hud_anchor", "choice", BOOL),
        ("HUD Scale", "hud_scale", "slider", (0.5, 2.0, 0.1)),
        ("HUD Safe Area", "hud_safeArea", "slider", (0.0, 0.15, 0.01)),
        ("Subtitles", "g_subtitles", "choice", BOOL),
        ("Subtitle Size", "g_subtitleScale", "slider", (0.5, 2.0, 0.1)),
        ("Map Screen Opacity", "g_mapOpacity", "slider", (0.2, 1.0, 0.1)),
        ("Skip Intro Videos", "com_skipIntroVideos", "choice", BOOL),
        ("Aim Assist (gamepad)", "g_aimAssist", "slider", (0.0, 1.0, 0.1)),
        ("Rumble Strength", "joy_rumble", "slider", (0.0, 1.0, 0.1)),
    ]),
]
REMASTER_SYSTEM_PAGES = [
    ("LIGHTING", [
        ("Ray Traced Shadows", "r_vkShadows", "choice", BOOL),
        ("Projectile Light Shadows", "r_vkProjectileLightShadows", "choice", BOOL),
        ("Shadow Softness", "r_vkShadowSoftness", "slider", (0.0, 16.0, 1.0)),
        ("Contact Shadows", "r_vkSSDO", "choice", BOOL),
        ("Contact Shadow Strength", "r_vkSSDOStrength", "slider", (0.0, 1.0, 0.1)),
        ("Global Illumination", "r_vkGI", "choice", BOOL),
        ("Path Tracing (expensive)", "r_vkPathTracing", "choice", BOOL),
        ("Volumetric Fog", "r_vkVolumetricFog", "choice", BOOL),
        ("Skin Scattering", "r_sss", "choice", BOOL),
        ("Skin Scattering Strength", "r_sssStrength", "slider", (0.0, 2.0, 0.1)),
        ("Reflections", "r_vkReflections", "choice", BOOL),
        ("Screen Space Reflections", "r_vkSSR", "choice", BOOL),
        ("Ray Traced Reflections", "r_vkReflRT", "choice", BOOL),
        ("PBR Materials (next map)", "r_pbr", "choice", BOOL),
        ("Tessellation", "r_vkTessellation", "choice", BOOL),
        ("Particle Collisions", "r_vkParticleCollisions", "choice", BOOL),
    ]),
    ("POST FX", [
        ("Temporal Anti-Aliasing", "r_vkTAA", "choice", BOOL),
        ("Bloom", "r_vkBloom", "slider", (0.0, 0.6, 0.05)),
        ("Eye Adaptation", "r_vkAutoExposure", "choice", BOOL),
        ("Eye Adaptation Speed", "r_vkExposureSpeed", "slider", (0.5, 3.0, 0.25)),
        ("Motion Blur", "r_vkMotionBlur", "slider", (0.0, 1.5, 0.1)),
        ("Sharpen", "r_vkSharpen", "slider", (0.0, 1.0, 0.1)),
        ("Vignette", "r_vkVignette", "slider", (0.0, 1.0, 0.1)),
        ("Film Grain", "r_vkFilmGrain", "slider", (0.0, 0.2, 0.02)),
        ("Chromatic Aberration", "r_vkChromaticAberration", "slider", (0.0, 1.0, 0.1)),
        ("Dynamic Resolution", "r_vkDynamicResolution", "choice", BOOL),
        ("Variable Rate Shading", "r_vkVRCS", "choice", BOOL),
        ("Async Compute", "r_vkAsyncCompute", "choice", BOOL),
    ]),
]


def _gui_strip_comments(text):
    """the gui text with comments blanked out (same length, so offsets still match)"""
    out = list(text)
    i, n = 0, len(text)
    in_str = False
    while i < n:
        c = text[i]
        if in_str:
            if c == '"':
                in_str = False
            i += 1
            continue
        if c == '"':
            in_str = True
            i += 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            for k in range(i, j):
                out[k] = " "
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            for k in range(i, j):
                if out[k] != "\n":
                    out[k] = " "
            i = j
        else:
            i += 1
    return "".join(out)


def _gui_window(clean, name):
    """(start of the window's body after "{", offset of its closing "}") or None"""
    m = re.search(r"\b(?:windowDef)\s+" + re.escape(name) + r"\s*\{", clean)
    if not m:
        return None
    depth, j = 1, m.end()
    in_str = False
    while j < len(clean) and depth:
        c = clean[j]
        if c == '"':
            in_str = not in_str
        elif not in_str:
            if c == "{":
                depth += 1
            elif c == "}":
                depth -= 1
        j += 1
    return m.end(), j - 1


def _gui_children(clean, body_start, body_end):
    names, depth, k, in_str = [], 0, body_start, False
    while k < body_end:
        c = clean[k]
        if c == '"':
            in_str = not in_str
        elif not in_str:
            if c == "{":
                depth += 1
            elif c == "}":
                depth -= 1
            elif depth == 0:
                m = re.match(r"(?:windowDef|choiceDef|sliderDef|editDef|listDef|bindDef|renderDef|markerDef|fieldDef)\s+(\w+)", clean[k:k + 80])
                if m:
                    names.append(m.group(1))
                    k += m.end()
                    continue
        k += 1
    return names


def _gui_num(v):
    return ("%g" % v)


def _gui_row(prefix, i, y, width, label, cvar, kind, args):
    name = "%s%d" % (prefix, i)
    ctrl_x = width - 100
    rows = ["\t\twindowDef %s {\n\t\t\trect\t20, %d, %d, 16\n" % (name, y, width),
            "\t\t\twindowDef %sL {\n\t\t\t\trect\t0, 0, 8, 16\n\t\t\t\tbackground\t\"gui/mainmenu/select_edge\"\n\t\t\t\tmatcolor\t0, 0, 0, 1\n\t\t\t\tnoevents\t1\n\t\t\t}\n" % name,
            "\t\t\twindowDef %sM {\n\t\t\t\trect\t8, 0, %d, 16\n\t\t\t\tbackground\t\"gui/mainmenu/select_border\"\n\t\t\t\tmatcolor\t0, 0, 0, 1\n\t\t\t\tnoevents\t1\n\t\t\t}\n" % (name, width - 16),
            "\t\t\twindowDef %sR {\n\t\t\t\trect\t%d, 0, 8, 16\n\t\t\t\tbackground\t\"gui/mainmenu/select_angle\"\n\t\t\t\tmatcolor\t0, 0, 0, 1\n\t\t\t\tnoevents\t1\n\t\t\t}\n" % (name, width - 8),
            "\t\t\twindowDef %sTitle {\n\t\t\t\trect\t1, 1, %d, 14\n\t\t\t\ttext\t\"%s\"\n\t\t\t\tfont\t\"fonts/bank\"\n\t\t\t\ttextscale\t0.25\n\t\t\t\ttextalign\t2\n\t\t\t\ttextaligny\t-6\n\t\t\t\tforecolor\t1, 1, 1, 1\n\t\t\t\tnoevents\t1\n\t\t\t}\n" % (name, ctrl_x - 14, label)]
    if kind == "choice":
        choices, values = args
        rows.append("\t\t\tchoiceDef %sPrimary {\n\t\t\t\trect\t%d, 1, 90, 14\n\t\t\t\tchoices\t\"%s\"\n\t\t\t\tvalues\t\"%s\"\n\t\t\t\tcvar\t\"%s\"\n\t\t\t\tchoiceType\t0\n\t\t\t\tfont\t\"fonts/bank\"\n\t\t\t\ttextscale\t0.25\n\t\t\t\ttextalign\t1\n\t\t\t\ttextaligny\t-6\n\t\t\t\tforecolor\t0.6, 0.8, 0.8, 1\n\t\t\t}\n" % (name, ctrl_x, choices, values, cvar))
    else:
        low, high, step = args
        rows.append("\t\t\tsliderDef %sPrimary {\n\t\t\t\trect\t%d, 5, 80, 8\n\t\t\t\tforecolor\t0.8, 1, 1, 1\n\t\t\t\tmatcolor\t1, 1, 1, 1\n\t\t\t\tlow\t%s\n\t\t\t\thigh\t%s\n\t\t\t\tstep\t%s\n\t\t\t\tthumbShader\t\"guis/assets/mainmenu/slider_bar\"\n\t\t\t\tcvar\t\"%s\"\n\t\t\t}\n" % (name, ctrl_x + 5, _gui_num(low), _gui_num(high), _gui_num(step), cvar))
    rows.append("\t\t}\n")
    return "".join(rows)


def _gui_button(name, rect, text, actions):
    return ("\t\twindowDef %s {\n\t\t\trect\t%s\n\t\t\ttext\t\"%s\"\n\t\t\tfont\t\"fonts/bank\"\n\t\t\ttextscale\t0.24\n\t\t\ttextalign\t1\n\t\t\ttextaligny\t-4\n"
            "\t\t\tforecolor\t0.6, 1, 1, 1\n\t\t\tbackcolor\t0.45, 0.55, 0.7, 0.15\n\t\t\tbordersize\t1\n\t\t\tbordercolor\t0.6, 0.8, 1, 0.3\n"
            "\t\t\tonMouseEnter {\n\t\t\t\tset \"forecolor\" \"1 1 1 1\" ;\n\t\t\t\tset \"backcolor\" \"0.55 0.65 0.75 0.4\" ;\n\t\t\t}\n"
            "\t\t\tonMouseExit {\n\t\t\t\tset \"forecolor\" \"0.6 1 1 1\" ;\n\t\t\t\tset \"backcolor\" \"0.45 0.55 0.7 0.15\" ;\n\t\t\t}\n"
            "\t\t\tonAction {\n\t\t\t\tset \"cmd\" \"play guisounds_chirpconnect\" ;\n%s\t\t\t}\n\t\t}\n") % (name, rect, text, "".join("\t\t\t\t%s ;\n" % a for a in actions))


def _gui_pages(prefix, page_width, pages, originals, open_label, row_y0, extra_hidden=()):
    """the extra pages for one options page, and its open button: (text to add inside the page)"""
    hide_orig = ['set "%s::visible" "0"' % n for n in originals]
    show_orig = ['set "%s::visible" "1"' % n for n in originals]
    page_names = ["%sPage%d" % (prefix, i) for i in range(len(pages))]
    out = []
    # tab buttons along the top, plus BACK
    tab_w = 64
    def show_page(k):
        acts = ['set "%s::visible" "%d"' % (pn, 1 if j == k else 0) for j, pn in enumerate(page_names)]
        acts += ['set "%sTab%d::bordercolor" "%s"' % (prefix, j, "1 1 1 0.9" if j == k else "0.6 0.8 1 0.3") for j in range(len(pages))]
        return acts
    out.append("\t\twindowDef %sExtra {\n\t\t\trect\t0, 0, %d, %d\n\t\t\tvisible\t0\n" % (prefix, page_width + 40, row_y0 + 16 * 20 + 10))
    for k, (title, _rows) in enumerate(pages):
        out.append(_gui_button("%sTab%d" % (prefix, k), "%d, 30, %d, 16" % (20 + k * (tab_w + 6), tab_w), title, show_page(k)).replace("\n\t\t", "\n\t\t\t").replace("\t\twindowDef", "\t\t\twindowDef", 1))
    back_acts = ['set "%sExtra::visible" "0"' % prefix, 'set "%sOpen::visible" "1"' % prefix] + show_orig
    out.append(_gui_button("%sBack" % prefix, "%d, 30, 60, 16" % (page_width + 20 - 60), "< BACK", back_acts).replace("\n\t\t", "\n\t\t\t").replace("\t\twindowDef", "\t\t\twindowDef", 1))
    for k, (title, rows) in enumerate(pages):
        out.append("\t\t\twindowDef %s {\n\t\t\t\trect\t0, 0, %d, %d\n\t\t\t\tvisible\t%d\n" % (page_names[k], page_width + 40, row_y0 + 16 * 20 + 10, 1 if k == 0 else 0))
        for i, (label, cvar, kind, args) in enumerate(rows):
            row = _gui_row("%sP%dR" % (prefix, k), i, row_y0 + i * 20, page_width, label, cvar, kind, args)
            out.append(row.replace("\n\t\t", "\n\t\t\t\t").replace("\t\twindowDef", "\t\t\t\twindowDef", 1))
        out.append("\t\t\t}\n")
    out.append("\t\t}\n")
    open_acts = ['set "%sExtra::visible" "1"' % prefix, 'set "%sOpen::visible" "0"' % prefix] + hide_orig + show_page(0)
    out.append(_gui_button("%sOpen" % prefix, "%d, 5, 110, 16" % (page_width + 20 - 110), open_label, open_acts))
    return "".join(out)


def remaster_menu_gui(original):
    """mainmenu.gui with the remaster options added to the Game and System options pages, or None
    when the pages are not found (another mod's menu)."""
    clean = _gui_strip_comments(original)
    inserts = []
    # Game page: the tick box goes in the free row the game left at the top (y 47), the rest on the extra pages
    game = _gui_window(clean, "OptionsGame")
    system = _gui_window(clean, "OptionsSystem")
    if not game or not system or "D3RGame" in original:
        return None
    keep = ("OGTitleText", "OGTitleBar", "OSTitleText", "OSTitleBar")
    game_orig = [n for n in _gui_children(clean, *game) if n not in keep]
    sys_orig = [n for n in _gui_children(clean, *system) if n not in keep]
    tick = _gui_row("D3RGameTick", 0, 47, 300, "Default Resources", "g_defaultResources", "choice", BOOL)
    game_orig.append("D3RGameTick0")
    inserts.append((game[1], tick + _gui_pages("D3RGame", 300, REMASTER_GAME_PAGES, game_orig, "REMASTER >", 50)))
    inserts.append((system[1], _gui_pages("D3RSys", 350, REMASTER_SYSTEM_PAGES, sys_orig, "EFFECTS >", 50)))
    text = original
    for pos, add in sorted(inserts, key=lambda t: -t[0]):
        text = text[:pos] + "\n\t// d3remaster options (tools/remaster/d3remaster.py)\n" + add + text[pos:]
    return text


def add_remaster_menu_options(fs, out_dir):
    """A copy of the game's mainmenu.gui with the remaster options in its Options pages."""
    original = (fs.read("guis/mainmenu.gui") or b"").decode("latin-1")
    if not original:
        return
    text = remaster_menu_gui(original)
    if text is None:
        print("warning: the Options pages were not found in guis/mainmenu.gui; the remaster options stay in F10 only")
        return
    if "\r\n" in original:
        text = text.replace("\r\n", "\n").replace("\n", "\r\n")
    dst = os.path.join(out_dir, "guis", "mainmenu.gui")
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(dst, "w", encoding="latin-1", newline="") as f:
        f.write(text)
# End of Code Modification - Remaster Menu Options


def write_mod_default_cfg(fs, out_dir):
    """The game's own default.cfg (key bindings and all) with the remaster defaults after it. The
    mod's copy hides the one in base, so the original text has to come along."""
    original = (fs.read("default.cfg") or b"").decode("latin-1")
    if not original:
        print("warning: default.cfg not found in the game data; remaster defaults go into remaster.cfg")
        with open(os.path.join(out_dir, "remaster.cfg"), "a") as f:
            f.write(REMASTER_DEFAULTS)
        return
    with open(os.path.join(out_dir, "default.cfg"), "w", encoding="latin-1", newline="") as f:
        f.write(original.rstrip("\r\n") + "\n" + REMASTER_DEFAULTS)


# Code Modification - Remaster Release
RELEASE_IMAGE_EXTS = (".tga", ".png", ".jpg", ".jpeg", ".dds")
RELEASE_TOOL_FILES = ("d3remaster.py", "d3pack.py", "d3cache.py", "esrgan.py", "make_subtitles.py", "run_d3remaster.bat",
                      "install_d3remaster.bat", "README.md", "COPYING.txt")
RELEASE_README = """d3remaster %s - Doom 3 remaster mod

You need your own copy of Doom 3: this release contains none of the game's files.

Install
  1. Extract this archive into your Doom 3 folder (the one with the "base" folder in it).
  2. Double-click d3remaster_tool\\install_d3remaster.bat. It reads your own game files and
     makes the rest of the mod (materials, settings, map reworks, PDA map button, subtitles)
     in the d3remaster folder. Python 3 is needed (winget install Python.Python.3.12).
  3. Start it with d3remaster_tool\\run_d3remaster.bat (it needs our dhewm3: put dhewm3.exe in
     your Doom 3 folder, or its full path into d3remaster_tool\\engine.txt).

Licenses (two separate ones)
  * The engine and game DLL (dhewm3 based) are GPL v3, distributed separately with their source.
  * The tool in d3remaster_tool (*.py, *.bat) is GPL v3: see d3remaster_tool\\COPYING.txt.
  * Our own mod content (d3remaster_tool\\mods\\d3remaster) is CC BY-NC-SA 4.0: see
    d3remaster_tool\\mods\\d3remaster\\LICENSE.txt.
  * The textures in d3remaster are remastered from id Software's Doom 3 art and are shared as a
    Doom 3 mod under id's Doom 3 license terms: non-commercial, for owners of the game only.
    Doom 3 is (c) id Software LLC, a ZeniMax Media company. This mod is not made or endorsed by them.
"""


def release_files(out_dir):
    """(archive path, file) of the generated images: the only generated files a release carries"""
    for root, _dirs, names in os.walk(out_dir):
        rel_root = os.path.relpath(root, out_dir).replace("\\", "/")
        if rel_root.split("/")[0] not in ("textures", "models", "particles", "guis"):
            continue
        for n in names:
            if n.lower().endswith(RELEASE_IMAGE_EXTS):
                yield "d3remaster/" + (n if rel_root == "." else rel_root + "/" + n), os.path.join(root, n)
    scale = os.path.join(out_dir, "d3remaster_scale.txt")
    if os.path.exists(scale):
        yield "d3remaster/d3remaster_scale.txt", scale


def build_release(args, out_dir):
    tool_dir = os.path.dirname(os.path.abspath(__file__))
    mod_src = os.path.abspath(args.mod_source)
    # images that came from our own mod source are shipped once, in d3remaster_tool/mods
    entries = [e for e in release_files(out_dir)
               if not os.path.exists(os.path.join(mod_src, e[0][len("d3remaster/"):]))]
    for name in RELEASE_TOOL_FILES:
        path = os.path.join(tool_dir, name)
        if not os.path.exists(path) and name == "COPYING.txt":
            path = os.path.join(tool_dir, "..", "..", "COPYING.txt")    # repository root
        if os.path.exists(path):
            entries.append(("d3remaster_tool/" + name, path))
        else:
            print("warning: %s missing from the release" % name)
    if os.path.isdir(mod_src):
        for root, _dirs, names in os.walk(mod_src):
            for n in names:
                if n == ".gitignore":
                    continue
                rel = os.path.relpath(os.path.join(root, n), mod_src).replace("\\", "/")
                entries.append(("d3remaster_tool/mods/d3remaster/" + rel, os.path.join(root, n)))
    if not os.path.exists(os.path.join(mod_src, "LICENSE.txt")):
        print("warning: the mod source has no LICENSE.txt")
    zip_path = os.path.abspath(args.release)
    tmp = zip_path + ".part"
    os.makedirs(os.path.dirname(zip_path), exist_ok=True)
    print("packing %d files into %s ..." % (len(entries), zip_path))
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED, compresslevel=6, allowZip64=True) as z:
        z.writestr("README_d3remaster.txt", RELEASE_README % VERSION)
        # Code Modification - Remaster Installer: install_d3remaster.bat adds --install when it
        # finds this file, so a release keeps the textures it ships and skips the AI upscaler
        z.writestr("d3remaster_tool/release.txt", "d3remaster %s release: the textures come with it\n" % VERSION)
        # End of Code Modification - Remaster Installer
        for i, (arc, path) in enumerate(entries):
            z.write(path, arc)
            if i % 1000 == 999:
                print("  %d / %d" % (i + 1, len(entries)))
    os.replace(tmp, zip_path)
    print("release written: %s" % zip_path)
# End of Code Modification - Remaster Release


def keep_player_autoexec(game_dirs, out_dir):
    """the engine execs only the first autoexec.cfg it finds, and the mod's comes first"""
    mod_cfg = os.path.join(out_dir, "autoexec.cfg")
    marker = "// d3remaster: player's own autoexec.cfg from base"
    ours = ""
    if os.path.exists(mod_cfg):
        with open(mod_cfg, encoding="latin-1") as f:
            ours = f.read()
        if marker in ours:
            ours = ours.split(marker + " (end)\n", 1)[-1]
    player = ""
    for g in game_dirs:
        p = os.path.join(g, "autoexec.cfg")
        if os.path.exists(p):
            with open(p, encoding="latin-1") as f:
                player += f.read().rstrip("\n") + "\n"
    if not player:
        return
    with open(mod_cfg, "w", encoding="latin-1") as f:
        f.write(marker + "\n" + player + marker + " (end)\n" + ours)


VT_LAYERS = ("diffuse", "normal", "specular", "orm")


def write_vt_builds(vt_dir, out_dir):
    if not os.path.isdir(vt_dir):
        return
    cmds = []
    for n in sorted(os.listdir(vt_dir)):
        if not n.lower().endswith(".vtlist"):
            continue
        layers = {}
        with open(os.path.join(vt_dir, n)) as f:
            for line in f:
                parts = line.split("//")[0].split()
                if len(parts) == 2 and parts[0].lower() in VT_LAYERS:
                    layers[parts[0].lower()] = parts[1]
        name = "vt/" + os.path.splitext(n)[0].lower()
        cmds.append("vt_build %s %s" % (name, " ".join(layers.get(l, "-") for l in VT_LAYERS)))
    if cmds:
        with open(os.path.join(out_dir, "remaster_vt.cfg"), "w") as f:
            f.write("// written by d3remaster: builds the MegaTextures of the remaster (exec remaster_vt.cfg once)\n")
            f.write("\n".join(cmds) + "\n")
        print("%d MegaTextures listed in remaster_vt.cfg" % len(cmds))


def guarded(fn, task):
    """one failing file must not stop thousands of others"""
    try:
        return fn(task)
    except Exception as e:
        return str(task[1] if len(task) > 1 else task), "failed: %s" % e


def find_ai_upscaler(args):
    """sets args.ai_onnx (built-in Real-ESRGAN) or keeps args.ai_upscaler (external program);
    falls back to Lanczos with a note when neither can run"""
    args.ai_onnx = None
    if args.no_ai or args.ai_blend <= 0 or args.no_upscale:
        args.ai_upscaler = None
        return
    if args.ai_upscaler:
        if not os.path.isfile(args.ai_upscaler):
            sys.exit("d3remaster: --ai-upscaler %s not found" % args.ai_upscaler)
        if not args.ai_models:
            models = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(args.ai_upscaler))), "models")
            if os.path.isfile(os.path.join(models, args.ai_model + ".param")):
                args.ai_models = models
        print("AI upscaler: %s (model %s, %d%% of the colour maps)" % (
            args.ai_upscaler, args.ai_model if args.ai_models else "default", round(args.ai_blend * 100)))
        return
    try:
        import esrgan
        if args.ai_model not in esrgan.MODELS:
            sys.exit("d3remaster: --ai-model must be one of %s" % ", ".join(esrgan.MODELS))
        import onnx  # noqa: F401  (needed to build the network)
        import onnxruntime
    except ImportError as e:
        print("note: no AI upscaling (%s). Install it with:  py -3 -m pip install onnx onnxruntime-directml" % e)
        return
    providers = onnxruntime.get_available_providers()
    gpu = [p for p in providers if p in ("DmlExecutionProvider", "CUDAExecutionProvider")]
    if args.ai_device == "gpu" and not gpu:
        print("note: no AI upscaling: onnxruntime has no GPU support here (%s). Install onnxruntime-directml, "
              "or pass --ai-device cpu (very slow)" % ", ".join(providers))
        return
    try:
        args.ai_onnx = esrgan.prepare(args.ai_model, os.path.abspath(args.ai_cache))
        # one test run in this process, so a broken GPU setup shows here and not in every worker
        test = esrgan.Upscaler4x(args.ai_onnx, tile=args.ai_tile, device=args.ai_device)
        test.upscale(np.zeros((8, 8, 3), np.float32))
    except Exception as e:
        print("note: no AI upscaling: %s" % e)
        args.ai_onnx = None
        return
    print("AI upscaler: Real-ESRGAN %s on %s (%d%% of the colour maps)" % (
        args.ai_model, test.provider.replace("ExecutionProvider", ""), round(args.ai_blend * 100)))


def scale_epoch(out_dir, key):
    """time before which upscaled images and ORM maps in out_dir were made with another setting
    (key: scale and upscaler)"""
    path = os.path.join(out_dir, "d3remaster_scale.txt")
    old = None
    try:
        with open(path) as f:
            parts = f.read().split()
            old, epoch = parts[0], float(parts[1])
    except (OSError, ValueError, IndexError):
        pass
    if old == key:
        return epoch
    if old is None and os.path.isdir(os.path.join(out_dir, "textures")):
        old = "x2"  # made by a version before 1.4, which upscaled 2x and kept no record
    epoch = time.time() if old is not None else 0.0
    os.makedirs(out_dir, exist_ok=True)
    with open(path, "w") as f:
        f.write("%s %.3f\n" % (key, epoch))
    if old is not None:
        print("upscale changed from %s to %s: images and ORM maps are made again" % (old, key))
    return epoch


def run(fn, tasks, jobs):
    """runs fn on every task; returns the statuses in task order"""
    done = 0
    statuses = []
    if jobs <= 1:
        results = map(lambda t: guarded(fn, t), tasks)
    else:
        pool = concurrent.futures.ProcessPoolExecutor(max_workers=jobs)
        results = pool.map(guarded, [fn] * len(tasks), tasks, chunksize=4)
    for name, status in results:
        statuses.append(status)
        done += 1
        if not status.startswith("ok") or done % 100 == 0 or done == len(tasks):
            print("  [%d/%d] %s: %s" % (done, len(tasks), name, status))
    if jobs > 1:
        pool.shutdown()
    return statuses


if __name__ == "__main__":
    main()
# End of Code Modification - Remaster Texture Tool
