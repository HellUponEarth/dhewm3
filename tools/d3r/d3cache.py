# Code Modification - Remaster Image Cache
"""
d3cache.py - builds the engine's compressed image cache (imagecache/*.dds) for the d3remaster mod
without starting the game.

Why: the engine compresses every upscaled texture again on each level load unless it finds a cache
file (Image_load.cpp, image_cacheCompressed). Building that cache with the engine meant starting the
game for several minutes; the installer does it here instead, in the format the engine accepts from
tools (docs/VulkanRenderer.md, "Image cache files written by tools"):

  * one file per image name as the materials write it (image programs included), named like
    idImage::ImageProgramStringToCompressedFileName without its "dds/";
  * a DDS file with a full mip chain made like R_MipMap (2x2 box, truncated), DXT1 for opaque and
    specular images, DXT5 for images with alpha, and normal maps as RXGB DXT5 (red moved to alpha);
  * dwReserved1: [0] 'D3IC', [2] the texture depth, [6] 'TOOL'.

Image programs (heightmap, addnormals, smoothnormals, add, scale, invertAlpha, invertColor,
makeIntensity, makeAlpha) are evaluated like Image_program.cpp. Images the engine keeps uncompressed
(highquality, uncompressed, displacement maps), clamped-to-zero images, cube maps and anything this
can't evaluate get no cache file: their sources stay in the mod.

Block compression uses Pillow's BC1 / BC3 encoder (Pillow 11.2 or newer).
"""

import io
import os
import re
import struct
import sys
import time
import zlib

import numpy as np

TD_SPECULAR, TD_DIFFUSE, TD_DEFAULT, TD_BUMP, TD_HIGH_QUALITY = 0, 1, 2, 3, 4
DEPTH_OF_BLEND = {"diffusemap": TD_DIFFUSE, "bumpmap": TD_BUMP, "specularmap": TD_SPECULAR}
NORMAL_FUNCS = ("heightmap", "addnormals", "smoothnormals")
ONE_ARG_FUNCS = ("smoothnormals", "invertalpha", "invertcolor", "makeintensity", "makealpha")
TEXT_EXTS = (".gui", ".def", ".skin", ".prt", ".script", ".fx", ".pda", ".lipsync", ".sndshd")


def fourcc(s):
    return s[0] | (s[1] << 8) | (s[2] << 16) | (s[3] << 24)


D3IC = fourcc(b"D3IC")
TOOL = fourcc(b"TOOL")


# --- the engine's lexer and image program names ------------------------------------------------

def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


NAME_START = re.compile(r"[A-Za-z_/\\:.]")
NAME_CHARS = re.compile(r"[A-Za-z0-9_/\\:.]*")
NUMBER = re.compile(r"[0-9]*\.?[0-9]+(?:[eE][-+]?[0-9]+)?|[0-9]+\.?")


def lex(text):
    """tokens like idLexer with LEXFL_ALLOWPATHNAMES: names may hold / \\ : . but not '-'"""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c.isspace():
            i += 1
        elif c == '"':
            j = text.find('"', i + 1)
            j = n if j < 0 else j
            out.append(text[i + 1:j])
            i = j + 1
        elif c.isdigit() or ( c == "." and i + 1 < n and text[i + 1].isdigit() ):
            m = NUMBER.match(text, i)
            out.append(m.group(0))
            i = m.end()
        elif NAME_START.match(c):
            m = NAME_CHARS.match(text, i + 1)
            out.append(text[i:m.end()])
            i = m.end()
        else:
            out.append(c)
            i += 1
    return out


class Prog:
    """an image program: a leaf file (func None) or a function with its arguments"""

    def __init__(self, func, args, nums=()):
        self.func, self.args, self.nums = func, args, nums

    def leaves(self):
        if self.func is None:
            return [self.args]
        out = []
        for a in self.args:
            out.extend(a.leaves())
        return out

    def makes_normals(self):
        return self.func in NORMAL_FUNCS or any(a.makes_normals() for a in self.args if isinstance(a, Prog))


def parse_program(toks, i):
    """mirrors R_ParseImageProgram_r: returns (canonical name, Prog or None if unsupported, next index)"""
    buf = []

    def append(t):
        buf.append((" " if buf else "") + t)

    def match(i, t):
        if i < len(toks) and toks[i] == t:
            buf.append(t)
            return i + 1, True
        return i, False

    def rec(i):
        if i >= len(toks):
            return None, i
        t = toks[i]
        append(t)
        i += 1
        f = t.lower()
        if f in ("heightmap", "addnormals", "add", "scale") + ONE_ARG_FUNCS:
            i, ok = match(i, "(")
            if not ok:
                return None, i
            a, i = rec(i)
            args, nums = [a], []
            if f in ("addnormals", "add"):
                i, ok = match(i, ",")
                b, i = rec(i)
                args.append(b)
            elif f == "heightmap":
                i, ok = match(i, ",")
                if i < len(toks):
                    append(toks[i])
                    nums.append(toks[i])
                    i += 1
            elif f == "scale":
                for _k in range(4):
                    i, ok = match(i, ",")
                    if i < len(toks):
                        append(toks[i])
                        nums.append(toks[i])
                        i += 1
            i, ok = match(i, ")")
            bad = not ok or any(x is None for x in args)
            try:
                nums = [float(x) for x in nums]
            except ValueError:
                bad = True      # "-1" is two tokens for the engine, which then reads 0: not cached
            return (None if bad else Prog(f, args, nums)), i
        if not NAME_START.match(t[:1] or " "):
            return None, i
        return Prog(None, t), i

    prog, j = rec(i)
    return "".join(buf), prog, j


def engine_image_name(name):
    """what idImageManager::ImageFromFile keeps as the image's name"""
    return name.replace(".tga", "").replace("\\", "/")


def _md4(data):
    """MD4 (RFC 1320); hashlib's md4 is missing on OpenSSL 3 builds"""
    def f(x, y, z): return (x & y) | (~x & z)
    def g(x, y, z): return (x & y) | (x & z) | (y & z)
    def h(x, y, z): return x ^ y ^ z
    def rol(v, n): v &= 0xffffffff; return ((v << n) | (v >> (32 - n))) & 0xffffffff
    msg = bytearray(data)
    bits = (len(msg) * 8) & 0xffffffffffffffff
    msg.append(0x80)
    while len(msg) % 64 != 56:
        msg.append(0)
    msg += struct.pack("<Q", bits)
    a, b, c, d = 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476
    for off in range(0, len(msg), 64):
        x = struct.unpack("<16I", bytes(msg[off:off + 64]))
        aa, bb, cc, dd = a, b, c, d
        for i, k in enumerate((0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15)):
            sh = (3, 7, 11, 19)[i % 4]
            if i % 4 == 0: a = rol(a + f(b, c, d) + x[k], sh)
            elif i % 4 == 1: d = rol(d + f(a, b, c) + x[k], sh)
            elif i % 4 == 2: c = rol(c + f(d, a, b) + x[k], sh)
            else: b = rol(b + f(c, d, a) + x[k], sh)
        for i, k in enumerate((0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15)):
            sh = (3, 5, 9, 13)[i % 4]
            if i % 4 == 0: a = rol(a + g(b, c, d) + x[k] + 0x5a827999, sh)
            elif i % 4 == 1: d = rol(d + g(a, b, c) + x[k] + 0x5a827999, sh)
            elif i % 4 == 2: c = rol(c + g(d, a, b) + x[k] + 0x5a827999, sh)
            else: b = rol(b + g(c, d, a) + x[k] + 0x5a827999, sh)
        for i, k in enumerate((0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15)):
            sh = (3, 9, 11, 15)[i % 4]
            if i % 4 == 0: a = rol(a + h(b, c, d) + x[k] + 0x6ed9eba1, sh)
            elif i % 4 == 1: d = rol(d + h(a, b, c) + x[k] + 0x6ed9eba1, sh)
            elif i % 4 == 2: c = rol(c + h(d, a, b) + x[k] + 0x6ed9eba1, sh)
            else: b = rol(b + h(c, d, a) + x[k] + 0x6ed9eba1, sh)
        a, b, c, d = [(v + w) & 0xffffffff for v, w in ((a, aa), (b, bb), (c, cc), (d, dd))]
    return struct.pack("<4I", a, b, c, d)


def md4_block_checksum(data):
    """idlib MD4_BlockChecksum: the four 32-bit words of the MD4 digest XORed together"""
    w = struct.unpack("<4I", _md4(data))
    return w[0] ^ w[1] ^ w[2] ^ w[3]


# Code Modification - Image Name Overflow: mirrors the engine (PR 90): a name longer than
# MAX_IMAGE_NAME - 1 - 4 - 7 = 244 characters with its "dds/" is cut to 235 and ends in "~" and the
# 8 hex digits of MD4_BlockChecksum of the whole program string.
CACHE_NAME_MAX_BASE = 256 - 1 - 4 - 7


def cache_file_name(img_name):
    """idImage::ImageProgramStringToCompressedFileName without "dds/", plus .dds"""
    out = list("dds/")
    depth = 0
    for c in img_name:
        if c in "/\\(":
            if depth < 4:
                out.append("/")
                depth += 1
            else:
                out.append(" ")
        elif c in "<>:|\".":
            out.append("_")
        elif c == " " and out and out[-1] == "/":
            pass
        elif c in "),":
            pass
        else:
            out.append(c)
    name = "".join(out)
    if len(name) > CACHE_NAME_MAX_BASE:
        name = name[:CACHE_NAME_MAX_BASE - 9] + "~%08x" % md4_block_checksum(img_name.encode("latin-1", "replace"))
    return name[4:] + ".dds"
# End of Code Modification - Image Name Overflow


# --- the materials: which image names the engine loads, and how -----------------------------------

class Use:
    def __init__(self):
        self.depths = set()
        self.cacheable = True
        self.prog = None


def scan_materials(texts):
    """texts: {path: text} of every material file the game sees; returns {image name: Use} and the set of
    leaf names used in a way that is never cached (they must stay loose)"""
    uses = {}
    loose = set()

    def note(name, prog, depth, cacheable):
        name = engine_image_name(name)
        u = uses.setdefault(name.lower(), Use())
        u.name = name
        if prog is None or not cacheable:
            u.cacheable = False
        else:
            u.prog = prog
        u.depths.add(depth)

    for text in texts.values():
        toks = lex(strip_comments(text))
        i, n = 0, len(toks)
        while i < n:
            # a material: name { body }, at the top level; "table" decls are skipped like the rest
            if toks[i] == "{":
                j, level = i, 0
                while j < n:
                    if toks[j] == "{":
                        level += 1
                    elif toks[j] == "}":
                        level -= 1
                        if level == 0:
                            break
                    j += 1
                scan_body(toks[i + 1:j], note, loose)
                i = j + 1
            else:
                i += 1
    return uses, loose


def scan_body(toks, note, loose):
    # a global zeroclamp makes it the default repeat of the stages (trpDefault)
    zero_default, level = False, 0
    for t in toks:
        level += 1 if t == "{" else -1 if t == "}" else 0
        if level == 0 and t.lower() == "zeroclamp":
            zero_default = True
    depth = 0
    i, n = 0, len(toks)
    stage = None
    while i < n:
        t = toks[i]
        tl = t.lower()
        if t == "{":
            depth += 1
            if depth == 1:
                stage = {"blend": None, "maps": [], "hq": False, "zero": zero_default, "special": False}
            i += 1
            continue
        if t == "}":
            if depth == 1 and stage is not None:
                td = DEPTH_OF_BLEND.get(stage["blend"], TD_DEFAULT)
                for name, prog in stage["maps"]:
                    ok = not ( stage["hq"] or stage["zero"] or stage["special"] )
                    note(name, prog, TD_HIGH_QUALITY if stage["hq"] else td, ok)
                    if not ok and prog is not None:
                        loose.update(l.lower() for l in prog.leaves())
                stage = None
            depth -= 1
            i += 1
            continue
        if depth == 0:
            if tl in DEPTH_OF_BLEND:
                name, prog, i = parse_program(toks, i + 1)
                note(name, prog, DEPTH_OF_BLEND[tl], not zero_default)
                continue
            if tl == "pbrmap":
                # linear ORM data, compressed like a specular map (image_compressORM 1, the default)
                name, prog, i = parse_program(toks, i + 1)
                note(name, prog, TD_SPECULAR, True)
                continue
            if tl in ("qer_editorimage", "editorimage"):
                i += 2      # only the editors load it
                continue
            if tl in ("displacementmap", "lightfalloffimage", "subsurfacemap"):
                name, prog, i = parse_program(toks, i + 1)
                if prog is not None:
                    loose.update(l.lower() for l in prog.leaves())
                else:
                    loose.add(engine_image_name(name).lower())
                continue
            i += 1
            continue
        if depth == 1 and stage is not None:
            if tl == "blend" and i + 1 < n:
                stage["blend"] = toks[i + 1].lower()
                i += 2
                continue
            if tl == "map" and i + 1 < n:
                name, prog, i = parse_program(toks, i + 1)
                stage["maps"].append((name, prog))
                continue
            if tl in ("cubemap", "cameracubemap", "videomap", "soundmap", "fragmentmap"):
                stage["special"] = True
                if tl in ("cubemap", "cameracubemap"):
                    name, prog, i = parse_program(toks, i + 1)
                    loose.add(engine_image_name(name).lower())
                    continue
            if tl in ("highquality", "uncompressed", "forcehighquality"):
                stage["hq"] = True
            if tl in ("zeroclamp", "alphazeroclamp"):
                stage["zero"] = True
            if tl in ("clamp", "noclamp"):
                stage["zero"] = False
        else:
            # program stages (fragmentMap N images inside nested blocks) and the like: keep their images
            if NAME_START.match(t[:1] or " ") and "/" in t:
                loose.add(engine_image_name(t).lower())
        i += 1


# --- evaluating image programs (Image_program.cpp) -------------------------------------------------

def to_byte(x):
    # (byte)(float) in the engine truncates; the values are in 0..255 here
    return np.clip(np.floor(x), 0, 255).astype(np.uint8)


def dropsample(a, h, w):
    ys = (np.arange(h) * a.shape[0]) // h
    xs = (np.arange(w) * a.shape[1]) // w
    return a[ys][:, xs]


def normalize(v):
    l = np.sqrt((v * v).sum(axis=-1, keepdims=True))
    return v / np.maximum(l, 1e-12)


def heightmap(pic, scale):
    scale = scale / 256.0
    d = (pic[..., 0].astype(np.int32) + pic[..., 1] + pic[..., 2]) // 3
    d2 = np.roll(d, -1, axis=1)
    d3 = np.roll(d, -1, axis=0)
    d4 = np.roll(d3, -1, axis=1)
    one = np.ones(d.shape, np.float32)
    v1 = normalize(np.stack([-(d2 - d) * scale, -(d3 - d) * scale, one], -1).astype(np.float32))
    v2 = normalize(np.stack([-(d4 - d3) * scale, (d - d3) * scale, one], -1).astype(np.float32))
    v = normalize(v1 + v2)
    out = np.empty(pic.shape, np.uint8)
    out[..., :3] = to_byte(v * 127 + 128)
    out[..., 3] = 255
    return out


def addnormals(p1, p2):
    if p2.shape[:2] != p1.shape[:2]:
        p2 = dropsample(p2, p1.shape[0], p1.shape[1])
    n = (p1[..., :3].astype(np.float32) - 128) / 127.0
    l2 = (n * n).sum(-1)
    short = l2 < 1.0
    n[..., 2] = np.where(short, np.sqrt(np.maximum(0.0, 1.0 - n[..., 0] ** 2 - n[..., 1] ** 2)), n[..., 2])
    n[..., 0] += (p2[..., 0].astype(np.float32) - 128) / 127.0
    n[..., 1] += (p2[..., 1].astype(np.float32) - 128) / 127.0
    n = normalize(n)
    out = np.empty(p1.shape, np.uint8)
    out[..., :3] = to_byte(n * 127 + 128)
    out[..., 3] = 255
    return out


def smoothnormals(pic):
    rgb = pic[..., :3].astype(np.int32)
    skip = ((rgb == 0).all(-1)) | ((rgb == 128).all(-1))
    v = np.where(skip[..., None], 0, rgb - 128).astype(np.float32)
    acc = np.zeros(v.shape, np.float32)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            acc += np.roll(np.roll(v, -dy, axis=0), -dx, axis=1)
    acc = normalize(acc)
    out = pic.copy()
    out[..., :3] = to_byte(128 + 127 * acc)
    return out


def evaluate(prog, load):
    """the RGBA pixels of an image program; load(name) gives a leaf's pixels"""
    f = prog.func
    if f is None:
        return load(prog.args)
    a = evaluate(prog.args[0], load)
    if f == "heightmap":
        return heightmap(a, prog.nums[0])
    if f == "addnormals":
        return addnormals(a, evaluate(prog.args[1], load))
    if f == "smoothnormals":
        return smoothnormals(a)
    if f == "add":
        b = evaluate(prog.args[1], load)
        if b.shape != a.shape:
            b = dropsample(b, a.shape[0], a.shape[1])
        return np.minimum(a.astype(np.int32) + b, 255).astype(np.uint8)
    if f == "scale":
        s = np.array(prog.nums[:4], np.float32)
        return np.clip(np.trunc(a.astype(np.float32) * s), 0, 255).astype(np.uint8)
    a = a.copy()
    if f == "invertalpha":
        a[..., 3] = 255 - a[..., 3]
    elif f == "invertcolor":
        a[..., :3] = 255 - a[..., :3]
    elif f == "makeintensity":
        a[..., 1] = a[..., 2] = a[..., 3] = a[..., 0]
    elif f == "makealpha":
        a[..., 3] = (a[..., 0].astype(np.int32) + a[..., 1] + a[..., 2]) // 3
        a[..., :3] = 255
    return a


# --- the cache file ------------------------------------------------------------------------------------

def mipmap(a):
    """R_MipMap without border preservation: 2x2 (or 2x1) box, truncated"""
    h, w = a.shape[:2]
    a = a.astype(np.uint16)
    if h == 1 or w == 1:
        flat = a.reshape(-1, 4)
        out = (flat[0::2] + flat[1::2]) >> 1
        return out.reshape((1, -1, 4) if h == 1 else (-1, 1, 4)).astype(np.uint8)
    out = (a[0::2, 0::2] + a[0::2, 1::2] + a[1::2, 0::2] + a[1::2, 1::2]) >> 2
    return out.astype(np.uint8)


def encode_levels(pic, bc3):
    from PIL import Image
    data = []
    a = pic
    while True:
        h, w = a.shape[:2]
        data.append(Image.fromarray(np.ascontiguousarray(a), "RGBA").tobytes("bcn", (3 if bc3 else 1,)))
        if w == 1 and h == 1:
            break
        a = mipmap(a)
    return data


def dds_bytes(w, h, levels, bc3, depth):
    hdr = struct.pack("<7I", 124, 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000, h, w, len(levels[0]), 0, len(levels))
    reserved = [0] * 11
    reserved[0], reserved[2], reserved[6] = D3IC, depth, TOOL
    hdr += struct.pack("<11I", *reserved)
    hdr += struct.pack("<8I", 32, 0x4, fourcc(b"DXT5" if bc3 else b"DXT1"), 0, 0, 0, 0, 0)
    hdr += struct.pack("<5I", 0x1000 | 0x400000 | 0x8, 0, 0, 0, 0)
    return b"DDS " + hdr + b"".join(levels)


def is_pow2(n):
    return n > 0 and (n & (n - 1)) == 0


# --- the worker -----------------------------------------------------------------------------------------

_files = None     # {lower path: (kind, container, name)} of the merged game + mod view
_zips = {}


def _init_worker(files):
    global _files
    _files = files


def _read(path):
    e = _files.get(path.lower())
    if e is None:
        return None
    kind, container, name = e
    if kind == "zip":
        import zipfile
        z = _zips.get(container)
        if z is None:
            z = _zips[container] = zipfile.ZipFile(container)
        return z.read(name)
    with open(container, "rb") as f:
        return f.read()


def leaf_path(name):
    """the file R_LoadImage reads for a leaf: name.tga, falling back to name.jpg"""
    root, ext = os.path.splitext(name.replace("\\", "/"))
    if ext.lower() in (".tga", ".jpg", ".png", ""):
        for cand in (root + ".tga", root + ".jpg", root + ".png"):
            if cand.lower() in _files:
                return cand.lower()
        return None
    return name.lower() if name.lower() in _files else None


def load_leaf(name):
    from PIL import Image
    p = leaf_path(name)
    if p is None:
        raise ValueError("no file for %s" % name)
    im = Image.open(io.BytesIO(_read(p)))
    im = im.convert("RGBA")
    a = np.asarray(im)
    if not ( is_pow2(a.shape[0]) and is_pow2(a.shape[1]) ):
        # Code Modification - Remaster Image Cache: the engine resamples these when it loads them
        # (R_LoadImage with makePowerOf2), so the cache holds the same resampled picture
        a = engine_pow2(a)
        # End of Code Modification - Remaster Image Cache
    return a


# Code Modification - Remaster Image Cache: non power of two images
MAX_DIMENSION = 4096     # Image_process.cpp


def engine_pow2(a, round_down=True):
    """R_LoadImage's power of two step, bit for bit: sizes go to the power of two below
    (image_roundDown 1, the default) or above, capped at MAX_DIMENSION, and R_ResampleTexture
    averages four samples per output pixel (integer >> 2)."""
    h, w = a.shape[:2]
    sw = 1
    while sw < w:
        sw <<= 1
    sh = 1
    while sh < h:
        sh <<= 1
    if round_down and sw > w:
        sw >>= 1
    if round_down and sh > h:
        sh >>= 1
    ow, oh = min(sw, MAX_DIMENSION), min(sh, MAX_DIMENSION)
    if (ow, oh) == (w, h):
        return a
    fracstep = (w * 0x10000) // ow
    j = np.arange(ow, dtype=np.int64)
    p1 = ((fracstep >> 2) + j * fracstep) >> 16
    p2 = (3 * (fracstep >> 2) + j * fracstep) >> 16
    i = np.arange(oh, dtype=np.float64)
    # the C code computes ( i + 0.25f ) * inheight / outheight in float and truncates
    r1 = ((i.astype(np.float32) + np.float32(0.25)) * np.float32(h) / np.float32(oh)).astype(np.int64)
    r2 = ((i.astype(np.float32) + np.float32(0.75)) * np.float32(h) / np.float32(oh)).astype(np.int64)
    src = a.astype(np.uint32)
    out = (src[r1][:, p1] + src[r1][:, p2] + src[r2][:, p1] + src[r2][:, p2]) >> 2
    return out.astype(np.uint8)
# End of Code Modification - Remaster Image Cache


def build_one(job):
    """job: (image name, Prog, depth, cache path); returns (image name, ok, message)"""
    name, prog, depth, out_path = job
    try:
        pic = evaluate(prog, load_leaf)
        h, w = pic.shape[:2]
        if not ( is_pow2(w) and is_pow2(h) ) or w > 16384 or h > 16384:
            return name, False, "size %dx%d" % (w, h)
        if prog.makes_normals():
            depth = TD_BUMP
        if depth == TD_BUMP:
            bc3 = True
            pic = pic.copy()
            pic[..., 3] = pic[..., 0]       # RXGB: x in alpha, red cleared
            pic[..., 0] = 0
        else:
            alpha = pic[..., 3]
            need_alpha = not ( (alpha == 255).all() or (alpha == 0).all() )
            bc3 = need_alpha and depth != TD_SPECULAR
            if not bc3:
                pic = pic.copy()
                pic[..., 3] = 255           # DXT1 is opaque here: no punch-through blocks
        levels = encode_levels(pic, bc3)
        os.makedirs(os.path.dirname(out_path), exist_ok=True)
        tmp = out_path + ".part"
        with open(tmp, "wb") as f:
            f.write(dds_bytes(w, h, levels, bc3, depth))
        os.replace(tmp, out_path)
        return name, True, ""
    except Exception as e:      # an image we can't build keeps its source
        return name, False, str(e)


# --- the whole cache ------------------------------------------------------------------------------------

def merged_files(fs, out_dir):
    """the game's files with the mod folder on top, as the engine sees them with fs_game"""
    files = dict(fs.files)
    for root, _dirs, names in os.walk(out_dir):
        for n in names:
            if n.lower().endswith((".pk4", ".part")):
                continue
            full = os.path.join(root, n)
            rel = os.path.relpath(full, out_dir).replace("\\", "/").lower()
            files[rel] = ("file", full, None)
    return files


def build_cache(fs, out_dir, cache_dir, jobs):
    """writes cache_dir/imagecache/*.dds; returns the set of mod files (lower relative paths) whose every
    use has a cache file, which the mod no longer needs"""
    global _files
    _files = merged_files(fs, out_dir)
    out_norm = os.path.normcase(os.path.abspath(out_dir))

    def is_mod(path):
        e = _files.get(path)
        return e is not None and e[0] == "file" and os.path.normcase(os.path.abspath(e[1])).startswith(out_norm + os.sep)

    texts = {}
    for p in sorted(_files):
        if p.startswith("materials/") and p.endswith(".mtr"):
            texts[p] = _read(p).decode("latin-1")
    uses, loose = scan_materials(texts)

    # images named in guis, defs, skins and particles are loaded under other names or depths: keep them
    for p in _files:
        if p.endswith(TEXT_EXTS):
            for tok in re.findall(r"[A-Za-z0-9_/\\.]+/[A-Za-z0-9_/\\.]+", _read(p).decode("latin-1")):
                loose.add(os.path.splitext(tok.replace("\\", "/").lower())[0])

    todo, cached, failed = [], set(), set()
    leaves_of = {}
    for key, u in uses.items():
        if not u.cacheable or u.prog is None:
            continue
        bump = TD_BUMP in u.depths or u.prog.makes_normals()
        if bump and any(d != TD_BUMP for d in u.depths) and not u.prog.makes_normals():
            continue        # asked for as a normal map and as something else: one file can't serve both
        depth = TD_BUMP if bump else max(u.depths)
        leaves = []
        for l in u.prog.leaves():
            lp = leaf_path(l)
            if lp is None:
                leaves = None
                break
            leaves.append(lp)
        if not leaves or not any(is_mod(lp) for lp in leaves):
            continue        # an image of the original game: not ours to cache
        leaves_of[key] = leaves
        out_path = os.path.join(cache_dir, "imagecache", *cache_file_name(u.name).split("/"))
        newest = max(os.path.getmtime(_files[lp][1]) if _files[lp][0] == "file" else 0 for lp in leaves)
        if os.path.exists(out_path) and os.path.getmtime(out_path) >= newest:
            cached.add(key)
            continue
        todo.append((u.name, u.prog, depth, out_path))

    print("image cache: %d images to compress, %d already done" % (len(todo), len(cached)))
    start = time.time()
    if todo:
        if jobs > 1 and len(todo) > 1:
            import multiprocessing
            with multiprocessing.Pool(jobs, initializer=_init_worker, initargs=(_files,)) as pool:
                done = 0
                for name, ok, msg in pool.imap_unordered(build_one, todo, chunksize=4):
                    done += 1
                    (cached if ok else failed).add(name.lower())
                    if not ok:
                        print("  %s: not cached (%s)" % (name, msg))
                    if done % 250 == 0 or done == len(todo):
                        print("  [%d/%d] %.0f s" % (done, len(todo), time.time() - start))
        else:
            for job in todo:
                name, ok, msg = build_one(job)
                (cached if ok else failed).add(name.lower())
                if not ok:
                    print("  %s: not cached (%s)" % (name, msg))

    # a mod file can go when every image name that reads it has a cache file and nothing else names it
    needed = set(os.path.splitext(x)[0] for x in loose)
    for key, u in uses.items():
        if key not in cached:
            if u.prog is not None:
                needed.update(os.path.splitext(l.replace("\\", "/").lower())[0] for l in u.prog.leaves())
            else:
                needed.add(os.path.splitext(key)[0])
    droppable = set()
    for key in cached:
        for lp in leaves_of.get(key, []):
            if is_mod(lp) and os.path.splitext(lp)[0] not in needed:
                droppable.add(lp)
    print("image cache: %d cached, %d failed, %d mod images now only needed as cache (%.0f s)" % (
        len(cached), len(failed), len(droppable), time.time() - start))
    return droppable
# End of Code Modification - Remaster Image Cache
