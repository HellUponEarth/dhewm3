#!/usr/bin/env python3
# Code Modification - D3R Texture Remaster
"""
d3r.py - builds the D3R mod: Doom 3's and Resurrection of Evil's textures at four times the size, as PBR
materials. It works on the player's own copy of the game and writes only into the mod folder; nothing
it makes may go into the repository or be uploaded (docs/Licensing.md).

  1. extract: reads every texture the game shows from the pk4 archives of base and d3xp;
  2. upscale all of them x4 (Real-ESRGAN on the GPU, esrgan.py), corrected so that scaling the result down
     gives the original again;
  3. take the painted-in light and occlusion out of the colour maps;
  4. make the normal, occlusion, roughness and metallic maps. Where the game has a normal map (baked from
     id's detailed models) it is upscaled and gets finer detail; where it has none, one is made;
  5. pack occlusion / roughness / metal into one ORM texture (red, green, blue);
  6. write the material files again, under their own names so they override the game's, using the new maps;
  7. compress the textures and pack everything into pk4 archives in the D3R folder.

    py -3 d3r.py --game "D:/GOGGames/DOOM 3"                 the whole mod
    py -3 d3r.py --game ... --only base_wall/lfwall5 --no-pack    a sample

An interrupted run continues where it stopped. The unpacked textures stay in --work (about ten times the
size of the mod); delete that folder to start over.
"""

import argparse
import collections
import concurrent.futures
import hashlib
import io
import os
import re
import sys
import threading
import zlib
import time
import zipfile

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import d3cache
import maps as M

SET_DIR = "d3r/"        # the new PBR textures live apart from the upscaled originals
LIT = ("diffusemap", "bumpmap", "specularmap")
IMAGE_FUNCS = {"heightmap", "addnormals", "smoothnormals", "add", "scale", "invertalpha",
               "invertcolor", "makeintensity", "makealpha", "downsize"}
SURFACES = set(M.CLASSES)
PATH_HINTS = (
    ("metal", ("metal", "steel", "pipe", "grate", "grill", "chrome", "iron", "panel", "vent", "tech", "rail",
               "base_", "enpro", "recyc", "weapons")),
    ("stone", ("rock", "stone", "concrete", "cement", "brick", "mars", "sand", "dirt", "hell", "caves")),
    ("flesh", ("flesh", "gore", "blood", "skin", "guts", "meat", "monster", "zombie", "characters")),
    ("glass", ("glass", "window")), ("liquid", ("water", "liquid", "slime", "lava")),
    ("wood", ("wood",)), ("plastic", ("plastic", "rubber")),
)
# pictures with a lamp's glow painted across them, picked by eye
LAMP_BANDS = ("textures/mcity/mchangar2", "textures/mcity/mchangar3", "textures/mcity/mchangar15")
# small print the network can only guess at, drawn again: picture -> (text, left, top, right, bottom) in 0..1
LETTERING = {"textures/decals/military_logo": ("UNION AEROSPACE", 0.177, 0.8285, 0.8165, 0.8605)}
SMOOTH = ("lights/", "env/", "fonts/", "fogs/")     # soft gradients and glyphs: no network, it adds false edges


# --- step 1: the game's files ---------------------------------------------------------------------------

class GameFS:
    """the pk4 archives of base, then d3xp; later archives win, like in the engine. Other mods' archives
    (zz_*) and loose files are left out: this remasters the game, not what was added to it."""

    def __init__(self, game, folders):
        self.files, self.zips, self.lock = {}, {}, threading.Lock()
        self.by_folder = {}
        for folder in folders:
            d = os.path.join(game, folder)
            seen = self.by_folder.setdefault(folder, {})
            for pak in sorted(os.listdir(d)):
                if not re.match(r"(pak|game)\d+\.pk4$", pak.lower()):
                    continue
                path = os.path.join(d, pak)
                z = self.zips[path] = zipfile.ZipFile(path)
                for i in z.infolist():
                    if not i.is_dir():
                        key = i.filename.replace("\\", "/").lower()
                        seen[key] = self.files[key] = ("zip", path, i.filename)

    def read_entry(self, e):
        with self.lock:
            return self.zips[e[1]].read(e[2])

    def read(self, path):
        e = self.files.get(path.lower())
        return self.read_entry(e) if e else None


# --- step 6, first half: reading materials ------------------------------------------------------------------

TOKEN = re.compile(r'"[^"\n]*"|[{}(),]|[^\s{}(),"]+')


def blank_comments(text):
    """comments become spaces, so offsets into the original text stay valid"""
    return re.sub(r'"[^"\n]*"|//[^\n]*|/\*.*?\*/',
                  lambda m: m[0] if m[0][0] == '"' else re.sub(r"[^\n]", " ", m[0]), text, flags=re.S)


class Stage:
    def __init__(self, start):
        self.start, self.end = start, 0
        self.blend, self.map = None, None       # map: (start, end) of the image program
        self.words = []


class Material:
    def __init__(self, name, path, body):
        self.name, self.path, self.body = name, path, body
        self.stages, self.words, self.surface = [], [], None


def image_end(t, i):
    """index after the image program that starts at token i"""
    if t[i][0].lower() in IMAGE_FUNCS and i + 1 < len(t) and t[i + 1][0] == "(":
        depth = 0
        for j in range(i + 1, len(t)):
            depth += (t[j][0] == "(") - (t[j][0] == ")")
            if depth == 0:
                return j + 1
    return i + 1


def parse(text, path):
    t = [(m[0].strip('"'), m.start(), m.end()) for m in TOKEN.finditer(blank_comments(text))]
    out, i, n = [], 0, len(t)
    while i < n:
        if i + 1 >= n or t[i + 1][0] != "{" or t[i][0] in "{}(),":
            if t[i][0] == "{":      # a table or something else with a body
                d = 0
                while i < n:
                    d += (t[i][0] == "{") - (t[i][0] == "}")
                    i += 1
                    if d == 0:
                        break
                continue
            i += 1
            continue
        table = i > 0 and t[i - 1][0].lower() == "table"
        m = Material(t[i][0].lower().replace("\\", "/"), path, t[i + 1][2])
        i, depth, stage = i + 2, 1, None
        while i < n and depth:
            w, s, e = t[i]
            wl = w.lower()
            if w == "{":
                depth += 1
                if depth == 2:
                    stage = Stage(s)
            elif w == "}":
                depth -= 1
                if depth == 1 and stage:
                    stage.end = e
                    m.stages.append(stage)
                    stage = None
            elif depth == 1:
                m.words.append(wl)
                if wl in LIT and i + 1 < n:
                    j = image_end(t, i + 1)
                    st = Stage(s)
                    st.blend, st.map, st.end = wl, (t[i + 1][1], t[j - 1][2]), t[j - 1][2]
                    m.stages.append(st)
                    i = j
                    continue
                if wl in SURFACES and wl not in ("generic",) and m.surface is None:
                    m.surface = wl
            elif depth == 2:
                stage.words.append(wl)
                if wl == "blend" and i + 1 < n:
                    stage.blend = t[i + 1][0].lower()
                    i += 2
                    continue
                if wl == "map" and i + 1 < n:
                    j = image_end(t, i + 1)
                    stage.map = (t[i + 1][1], t[j - 1][2])
                    i = j
                    continue
            i += 1
        if not table:
            out.append(m)
    return out


def classify(m):
    if "/ice/" in m.name:       # a metal panel under ice shows the ice, which would shine like chrome
        return "plastic"
    if m.surface:
        return m.surface
    for cls, words in PATH_HINTS:
        if any(w in m.name for w in words):
            return cls
    return "generic"


# --- images -------------------------------------------------------------------------------------------------

class Net:
    """the x4 network, one GPU session shared by all threads. Windows resets the driver when a tile runs
    longer than two seconds: then a new session with half the tile size tries the same picture again."""

    def __init__(self, cache, device, tile, rest=0.0):
        import esrgan
        self.rest = rest
        self.esrgan, self.path = esrgan, esrgan.prepare("x4plus", cache)
        self.device, self.tile, self.lock, self.session = device, tile, threading.Lock(), None
        self.cache = os.path.join(os.path.dirname(cache), "_up")
        os.makedirs(self.cache, exist_ok=True)

    def __call__(self, rgb, wrap):
        """the network's answers are kept: changing how the maps are made doesn't need the GPU again"""
        rgb = np.clip(rgb, 0.0, 1.0).astype(np.float32)
        key = hashlib.md5(rgb.tobytes() + repr((rgb.shape, wrap)).encode()).hexdigest()
        p = os.path.join(self.cache, key[:2], key + ".png")
        if os.path.exists(p):
            return np.asarray(Image.open(p)).astype(np.float32) / 255.0
        out = np.clip(self.infer(rgb, wrap) * 255.0 + 0.5, 0, 255).astype(np.uint8)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        tmp = p + ".%d.part" % threading.get_ident()
        Image.fromarray(out).save(tmp, format="PNG", compress_level=1)
        try:
            os.replace(tmp, p)
        except PermissionError:     # Windows: another thread just saved the same picture and has it open
            if not os.path.exists(p):
                raise
            os.remove(tmp)
        return out.astype(np.float32) / 255.0

    def infer(self, rgb, wrap):
        with self.lock:
            for attempt in range(4):
                try:
                    if self.session is None:
                        self.session = self.esrgan.Upscaler4x(self.path, self.tile, self.device)
                        self.session.rest = self.rest
                        print("AI upscaler: %s, %d pixel tiles" % (self.session.provider, self.tile))
                    return self.session.upscale(rgb.astype(np.float32), wrap=wrap)
                except Exception as e:
                    self.session, self.tile = None, max(64, self.tile // 2)
                    print("AI upscaler failed (%s), trying again" % str(e)[:200])
                    time.sleep(5 * (attempt + 1))
        raise RuntimeError("the AI upscaler failed four times")


class Images:
    def __init__(self, fs, out):
        self.fs, self.out = fs, out
        d3cache._files = fs.files

    def leaf(self, name):
        root = os.path.splitext(name.lower().replace("\\", "/"))[0]
        for ext in (".tga", ".jpg"):
            if root + ext in self.fs.files:
                return root + ext
        return None

    def load(self, name):
        p = self.leaf(name)
        if p is None:
            raise ValueError("no file for " + name)
        return np.asarray(Image.open(io.BytesIO(self.fs.read(p))).convert("RGBA"))

    def program(self, text):
        """(canonical name, evaluator) of an image program, or (name, None) when files are missing"""
        name, prog, _ = d3cache.parse_program(d3cache.lex(text), 0)
        if prog is None or any(self.leaf(l) is None for l in prog.leaves()):
            return name.lower(), None
        return name.lower(), prog

    def evaluate(self, prog):
        return d3cache.evaluate(prog, self.load).astype(np.float32) / 255.0

    def path(self, rel):
        return os.path.join(self.out, *rel.split("/"))

    def save(self, rel, a):
        p = self.path(rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        if not np.isfinite(a).all():
            raise ValueError("invalid values in %s" % rel)      # would be saved as black
        a = np.clip(a * 255.0 + 0.5, 0, 255).astype(np.uint8)
        tmp = "%s.%d.part" % (p, threading.get_ident())
        Image.fromarray(a, "RGBA" if a.shape[2] == 4 else "RGB").save(tmp, format="TGA", compression="tga_rle")
        os.replace(tmp, p)      # a stopped run never leaves half a file

    def done(self, *rels):
        return all(os.path.exists(self.path(r)) for r in rels)


class Set:
    """one PBR texture set: what steps 3 to 5 make for one combination of colour, normal and specular map"""

    def __init__(self, **k):
        self.__dict__.update(k)


def alpha_cut(stage):
    """the alpha a stage hides; -1 (nothing is surely hidden) when an effect moves it, like a dissolving body"""
    i = stage.words.index("alphatest") + 1
    rest = stage.words[i:i + 2]
    try:
        value = float(rest[0])
    except (IndexError, ValueError):
        return -1.0
    return -1.0 if len(rest) > 1 and rest[1] in ("+", "-", "*", "/", "%") else value


def make_set(s, img, net):
    """steps 2 to 5 for one texture set"""
    if img.done(s.d, s.orm) and (not s.own_n or img.done(s.n)):
        return
    wrap = not s.model
    src = img.evaluate(s.dprog)
    if min(src.shape[:2]) >= 32 and not any(w in s.name for w in ("light", "lamp")):      # not small coloured lamps
        src[..., :3] = M.calm_colors(src[..., :3], wrap)
    solid = None
    if s.alpha and 0.0 < (src[..., 3] > s.cut).mean() < 1.0:
        solid = src[..., 3] > s.cut         # what no material shows is free to fill in
        src[..., :3] = M.bleed(src[..., :3], solid, wrap)
    color = M.refine(M.upscale_color(src[..., :3], net, wrap), src, net, wrap)
    H, W = color.shape[:2]

    def fit(a, times=(1, 1)):
        """a map brought to the colour map's size, repeated the way the material repeats it"""
        tx, ty = times
        a = M.resize(a, max(1, W // tx), max(1, H // ty), wrap)
        return M.resize(np.tile(a, (ty, tx, 1)), W, H, wrap)

    if s.nprog is not None:
        n = img.evaluate(s.nprog)[..., :3]
        n = M.refine(M.upscale_normal(n, net, wrap), n, net, wrap, unit=True)
        shape = M.normalize(fit(n, s.aligned or (1, 1)))
        rough_src = shape
        hgt = M.height_from_normals(shape)
        if s.own_n and s.aligned == (1, 1) and n.shape[0] * n.shape[1] < H * W:
            n = shape           # room for the detail below
        n = M.add_normals(n, M.detail_normals(M.resize(color, n.shape[1], n.shape[0], wrap), 0.08, wrap))
    else:
        hgt = M.height_from_color(color, wrap)
        shape = rough_src = M.normals_from_height(hgt)
        n = M.add_normals(shape, M.detail_normals(color, 0.12, wrap))
    if not s.aligned:       # the normal map is scaled differently: it says nothing about this picture
        hgt = np.zeros((H, W), np.float32)
        shape = rough_src = M.normals_from_height(hgt)
    r = max(W, H) / 32.0
    ao = M.occlusion(hgt, r, wrap=wrap) ** 1.3
    spec = old_spec = None
    if s.sprog is not None:
        old_spec = img.evaluate(s.sprog)[..., :3]
        if solid is not None and old_spec.shape[:2] == solid.shape:
            old_spec = M.bleed(old_spec, solid, wrap)
        spec = fit(M.upscale_color(old_spec, net, wrap), s.spec_fits)

    if s.dprog.leaves()[0].startswith(LAMP_BANDS):
        color = M.lamp_bands(color)
    color = M.delight(color, shape, ao, tiles=wrap, wrap=wrap)
    rough, metal = M.roughness_metal(s.cls, color, spec, rough_src, wrap)
    color = M.base_color(color, spec, metal, wrap)
    if spec is not None:
        color = np.clip(color * M.same_brightness(src[..., :3], old_spec, shape, color, rough, metal), 0.0, 1.0)
    # the same picture gets the same detail in every run; shared normal maps leave it out
    hgt, tone, gloss = M.grain(s.cls, metal, rough, H, W, zlib.crc32(s.d.encode()))
    color = np.clip(color * tone[..., None], 0.0, 1.0)
    rough = np.clip(rough + gloss, 0.03, 1.0)
    if s.own_n and n.shape[:2] == (H, W):
        n = M.add_normals(n, M.normals_from_height(hgt))
    if s.alpha:
        color = np.dstack([color, M.resize(M.upscale_alpha(src[..., 3], wrap), W, H, wrap)])
    if s.own_n:
        img.save(s.n, n * 0.5 + 0.5)
    img.save(s.orm, np.dstack([ao, rough, metal]))
    img.save(s.d, color)


def make_normal(job, img, net):
    """the normal map of a material without a PBR surface (decals, glass)"""
    prog, rel, wrap = job
    if not img.done(rel):
        img.save(rel, M.upscale_normal(img.evaluate(prog)[..., :3], net, wrap) * 0.5 + 0.5)


def make_cutout(job, img, net):
    """Doom 3 adds the light of these see-through decals (logos, door numbers) to the wall, so their black background
    never shows. The renderer does the same and leaves out what has no alpha (R_DecalAdds): the color stays as it is,
    fading into black, and the alpha only covers the background for engines that blend with it."""
    prog, rel, wrap = job
    if img.done(rel):
        return
    rgb = M.upscale_color(img.evaluate(prog)[..., :3], net, wrap)
    rgb = M.refine(rgb, img.evaluate(prog)[..., :3], net, wrap)
    leaf = os.path.splitext(img.leaf(prog.leaves()[0]))[0]
    if leaf in LETTERING:
        rgb = M.lettering(rgb, *LETTERING[leaf])
    img.save(rel, added_decal(rgb))


def added_decal(rgb):
    """a decal that adds light, with the alpha it needs: 0 only where there is nothing to add"""
    return np.dstack([rgb, np.clip((rgb.max(-1) - 0.004) / 0.12, 0.0, 1.0)])


def make_plain(job, img, net):
    """step 2 only: pictures that are no surface (screens, decals, particles, lights)"""
    rel, wrap = job
    dst = os.path.splitext(rel)[0] + ".tga"
    if img.done(dst):
        return
    a = img.load(rel).astype(np.float32) / 255.0
    ai = None if rel.startswith(SMOOTH) else net
    # posters, papers and labels are read from up close
    rgb = M.refine(M.upscale_color(a[..., :3], ai, wrap), a, ai, wrap)
    if a[..., 3].min() < 1.0:
        rgb = np.dstack([rgb, M.resize(M.upscale_alpha(a[..., 3], wrap), rgb.shape[1], rgb.shape[0], wrap)])
    img.save(dst, rgb)


# --- step 6, second half: planning and writing materials --------------------------------------------------------

XFORM = ("scale", "centerscale", "translate", "scroll", "rotate", "shear")


def plan(fs, img, texts, only=None):
    """decides what every material becomes. Returns the texture sets, the other normal maps, the see-through
    decals and the new texts"""
    sets, normals, extra, cutouts, used = {}, {}, {}, {}, set()
    new_texts, lit = {}, 0

    def free(rel):
        base, k = rel, 2
        while rel in used:
            rel, k = "%s_%d" % (base, k), k + 1
        used.add(rel)
        return rel

    for path, text in texts.items():
        edits = []
        for m in parse(text, path):
            if only is not None and m.name not in only:
                continue            # keeps the game's own material and pictures
            by = {k: [s for s in m.stages if s.blend == k and s.map] for k in LIT}
            words = set(m.words)
            decal = "decal_macro" in words or "polygonoffset" in words or "/decals/" in m.name
            surface = not (words & {"translucent", "pbrmap", "pbrparms"} or decal or m.name.startswith("textures/glass"))
            model = m.name.startswith("models/")

            def program(st):
                name, prog = img.program(text[st.map[0]:st.map[1]])
                return name, prog

            def transform(st):
                """how a stage lays its picture on the surface; plain "scale a, b" as numbers"""
                body = blank_comments(text[st.start:st.end]).lower()
                ops = re.findall(r"^\s*(%s)\b([^\n]*)" % "|".join(XFORM), body, re.M)
                nums = re.match(r"\s*(-?[\d.]+)\s*,\s*(-?[\d.]+)\s*$", ops[0][1]) if len(ops) == 1 else None
                if ops and ops[0][0] == "scale" and nums:
                    return float(nums[1]), float(nums[2])
                return repr(ops) if ops else (1.0, 1.0)

            def repeats(ds, ns):
                """how often the normal map repeats across the colour map: (x, y), or None when it's no whole number"""
                a, b = transform(ds), transform(ns)
                if isinstance(a, str) or isinstance(b, str):
                    return (1, 1) if a == b else None
                if not all(a) or not all(b):
                    return None
                q = b[0] / a[0], b[1] / a[1]
                return (round(q[0]), round(q[1])) if all(v >= 0.99 and abs(v - round(v)) < 0.01 for v in q) else None

            if words >= {"decal_macro", "translucent"} and "spectrum" not in words and "glass" not in m.name:
                for ds in by["diffusemap"]:
                    dname, dprog = program(ds)
                    if dprog is None or "alphatest" in ds.words or img.evaluate(dprog)[..., 3].min() < 1.0:
                        continue
                    if dname not in cutouts:
                        leaf = os.path.splitext(img.leaf(dprog.leaves()[0]))[0]
                        cutouts[dname] = (dprog, free(SET_DIR + leaf + "_c") + ".tga", False)
                    edits.append((ds.map[0], ds.map[1], cutouts[dname][1]))

            orm = None
            if surface:
                for k, ds in enumerate(by["diffusemap"]):
                    dname, dprog = program(ds)
                    if dprog is None:
                        continue
                    pick = lambda role: by[role][min(k, len(by[role]) - 1)] if by[role] else None
                    ns, ss = pick("bumpmap"), pick("specularmap")
                    nname, nprog = program(ns) if ns else ("", None)
                    sname, sprog = program(ss) if ss else ("", None)
                    aligned = repeats(ds, ns) if ns else (1, 1)
                    spec_fits = ss is not None and repeats(ds, ss)
                    if not spec_fits:
                        sname, sprog = "", None
                    alpha = "alphatest" in ds.words
                    key = (dname, nname, sname, alpha, aligned, spec_fits)
                    s = sets.get(key)
                    if s is None:
                        leaf = os.path.splitext(img.leaf(dprog.leaves()[0]))[0]
                        base = free(SET_DIR + (leaf[:-2] if leaf.endswith("_d") else leaf))
                        own = nprog is None or nname not in normals
                        n = base + "_n.tga" if own else normals[nname]
                        if nprog is not None:
                            normals[nname] = n
                        s = sets[key] = Set(d=base + "_d.tga", n=n, orm=base + "_orm.tga", own_n=own, alpha=alpha, cut=0.5,
                                            dprog=dprog, nprog=nprog, sprog=sprog, cls=classify(m), model=model,
                                            aligned=aligned, spec_fits=spec_fits, name=m.name)
                    if alpha:
                        s.cut = min(s.cut, alpha_cut(ds))
                    edits.append((ds.map[0], ds.map[1], s.d))
                    if orm is None:
                        orm = s
                        lit += 1
                    if ns and nprog is not None:
                        edits.append((ns.map[0], ns.map[1], s.n))
                if orm:
                    line = "\n\tpbrMap\t%s\n" % orm.orm
                    if not by["bumpmap"]:
                        line += "\tbumpmap\t%s\n" % orm.n
                    edits.append((m.body, m.body, line))
                    # the PBR model takes reflections from the ORM and colour maps; a specular map would
                    # only fill video memory
                    edits += [(s.start, s.end, "") for s in by["specularmap"]]
            if not orm:
                # heightmap( image, scale ) would come out four times flatter on an x4 image, so every
                # normal map program is replaced by its finished picture
                for ns in by["bumpmap"]:
                    nname, nprog = program(ns)
                    if nprog is None:
                        continue
                    if nname not in normals:
                        leaf = os.path.splitext(img.leaf(nprog.leaves()[0]))[0]
                        normals[nname] = free(SET_DIR + leaf + "_n") + ".tga"
                        extra[nname] = (nprog, normals[nname], not model)
                    edits.append((ns.map[0], ns.map[1], normals[nname]))
        if edits:
            for a, b, new in sorted(set(edits), key=lambda e: (e[0], e[1]), reverse=True):
                text = text[:a] + new + text[b:]
            new_texts[path] = text
    print("%d materials get a PBR surface, from %d texture sets" % (lit, len(sets)))
    return list(sets.values()), list(extra.values()), list(cutouts.values()), new_texts


REF = re.compile(r"[A-Za-z0-9_\-/\\.]+[/\\][A-Za-z0-9_\-/\\.]+")


# sky boxes, fonts, savegame pictures, inventory icons, menu parts and objective pictures: the engine puts these names
# together, or a level names them, so no material or gui shows that they are needed
NAMED_BY_CODE = ("env/", "fonts/", "guis/assets/autosave/", "guis/assets/hud/", "ui/assets/", "maps/")


def plain_images(fs, img, texts, only=None, pictures=()):
    """every other picture the game shows: named by the new materials, guis, defs, particles or skins"""
    names, materials = {}, set()

    def add(token, wrap):
        # most materials are named like a picture: a def or gui that names one means the material
        p = img.leaf(token)
        if p and not (token.lower().startswith(SET_DIR) or os.path.splitext(token.lower())[0] in materials):
            names[p] = names.get(p, True) and wrap

    parsed = []
    for p, text in texts.items():
        text = re.sub(r"(?im)^\s*((qer_)?editorimage|renderbump(flat)?)\b.*$", "", blank_comments(text))
        parsed += [(m, text) for m in parse(text, p)]
    for m, text in parsed:
        if only is not None and m.name not in only:
            continue
        for w in m.words + [w for s in m.stages for w in s.words + (REF.findall(text[s.map[0]:s.map[1]]) if s.map else [])]:
            if "/" in w or "\\" in w:
                add(w, not w.startswith(("guis/", "models/")))
    materials.update(m.name for m, _ in parsed)
    if only is not None:
        for w in pictures:
            add(w, False)
        return sorted(names.items())
    for p in fs.files:
        if p.endswith((".gui", ".def", ".skin", ".prt", ".script", ".fx", ".pda")):
            for w in REF.findall(fs.read(p).decode("latin-1")):
                add(w, False)
        elif p.startswith(NAMED_BY_CODE) and p.endswith((".tga", ".jpg")):
            names[p] = False
    return sorted(names.items())


def level_materials(fs, level, texts):
    """the names one level uses, followed from its map through definitions, models, skins, particles, scripts and
    guis: (material names, picture names). Everything the player can carry is part of every level."""
    maps = [p for p in fs.files if p.startswith("maps/") and p.endswith("/%s.map" % level.lower())]
    if not maps:
        sys.exit("no level is called %s" % level)
    decls = {}
    for p in fs.files:
        if p.endswith((".def", ".skin", ".prt", ".fx", ".af")):
            w = [m[0].strip('"').lower().replace("\\", "/") for m in TOKEN.finditer(blank_comments(fs.read(p).decode("latin-1")))]
            depth, start = 0, 0
            for i, x in enumerate(w):
                if x == "{":
                    if depth == 0:
                        start = i
                    depth += 1
                elif x == "}":
                    depth -= 1
                    if depth == 0 and start:
                        decls.setdefault(w[start - 1], []).append(w[start:i])
    materials = {m.name for p, text in texts.items() for m in parse(text, p)}
    root = maps[0][:-4]
    todo, seen = {root + ".map", root + ".proc", root + ".script", "player_doommarine"}, set()
    while todo:
        x = todo.pop()
        if x in seen:
            continue
        seen.add(x)
        found = set()
        for d in decls.get(x, []) + decls.get(os.path.splitext(x)[0], []):
            found.update(d)
        if x in fs.files and (x.startswith(root) or x.endswith((".lwo", ".ase", ".md5mesh", ".gui"))):
            data = fs.read(x).decode("latin-1").lower().replace("\\", "/")
            # artists' own disk paths end in the game's folder: //server/doom/base/textures/...
            found.update(r.split("/base/")[-1].lstrip("/") for r in REF.findall(data))
            if x.endswith((".map", ".script")):
                found.update(m[0].strip('"') for m in TOKEN.finditer(data) if not m[0][-1:].isdigit() or m[0][0] == '"')
        found.update(os.path.splitext(f)[0] for f in list(found) if f.endswith((".tga", ".jpg")))
        todo |= found - seen
    return seen & materials, {s for s in seen if "/" in s}


def merge_roe(fs):
    """material files of both games. A file that Resurrection of Evil replaces keeps the Doom 3 materials the
    new version left out, so one mod folder serves both games."""
    texts = {}
    base = fs.by_folder["base"]
    for p in sorted(fs.files):
        if not (p.startswith("materials/") and p.endswith(".mtr")):
            continue
        texts[p] = fs.read(p).decode("latin-1")
        if p in base and base[p] != fs.files[p]:
            have = {m.name for m in parse(texts[p], p)}
            old = fs.read_entry(base[p]).decode("latin-1")
            ms = parse(old, p)
            for m in ms:
                if m.name not in have:
                    depth, e = 1, m.body
                    clean = blank_comments(old)
                    while depth:
                        depth += (clean[e] == "{") - (clean[e] == "}")
                        e += 1
                    texts[p] += "\n%s\n{%s\n" % (m.name, old[m.body:e])
    return texts


# --- step 7: packing ---------------------------------------------------------------------------------------------

NEEDED = """
// D3R: what the remastered textures need
seta r_pbr 1
seta image_usePrecompressedTextures 0	// the game's old compressed copies would hide the new textures
seta image_useCompression 1		// x4 textures only fit in video memory compressed
seta image_useNormalCompression 2
seta image_cacheCompressed 1
seta image_compressORM 1
seta image_downSize 0
seta image_downSizeBump 0
seta image_downSizeSpecular 0
seta image_lodbias 0			// -2 forced textures sharper than the screen can show: shimmer
"""


def write_text_files(game, mod):
    os.makedirs(mod, exist_ok=True)
    with open(os.path.join(mod, "description.txt"), "w") as f:
        f.write("D3R: Doom 3 textures x4 with PBR materials")
    # the engine runs only one autoexec.cfg, the mod's: the player's own lines come first
    own = os.path.join(game, "base", "autoexec.cfg")
    lines = open(own, encoding="latin-1").read() if os.path.exists(own) else ""
    with open(os.path.join(mod, "autoexec.cfg"), "w", encoding="latin-1") as f:
        f.write(lines.rstrip() + "\n" + NEEDED)


RELIEF_SIZE = 512       # what the engine reads a normal map at (r_vkReliefTextureSize)
NO_RELIEF = tuple(SET_DIR + "models/" + d for d in ("weapons/", "md5/", "monsters/", "gibs/", "particles/", "characters/"))


def relief_normals(src, dst, droppable, jobs):
    """The engine makes real geometry for walls and props from the heights in their normal maps, and reads those
    from the picture itself: with nothing but the compressed copy in the pack every wall would be flat."""
    def one(rel):
        a, b = os.path.join(src, rel), os.path.join(dst, rel)
        if os.path.exists(b) and os.path.getmtime(b) >= os.path.getmtime(a):
            return
        im = Image.open(a).convert("RGB")
        k = max(1, min(im.size) // RELIEF_SIZE)
        if k > 1:       # averaged and made unit length again, so slopes stay what they were
            im = Image.fromarray((M.normalize(np.asarray(im.reduce(k)).astype(np.float32) / 127.5 - 1.0) * 127.5 + 128.0)
                                 .clip(0, 255).astype(np.uint8))
        os.makedirs(os.path.dirname(b), exist_ok=True)
        im.save(b + ".part", format="TGA", compression="tga_rle")
        os.replace(b + ".part", b)

    rels = [r for r in droppable if r.startswith(SET_DIR) and r.endswith("_n.tga") and not r.startswith(NO_RELIEF)]
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        list(pool.map(one, rels))
    return [(r, os.path.join(dst, r)) for r in rels]


def pack(fs, work, mod, jobs):
    cache = os.path.join(work, "_cache")
    src = os.path.join(work, "files")
    droppable = d3cache.build_cache(fs, src, cache, jobs)
    # a material has one pbrMap: the ORM texture of a second colour layer is used by nothing
    used = set()
    for d, _, names in os.walk(os.path.join(src, "materials")):
        for n in names:
            with open(os.path.join(d, n), encoding="latin-1") as f:
                used.update(re.findall(r"pbrMap\s+(\S+)", f.read()))
    entries = []
    for root, sub in ((src, ""), (os.path.join(cache, "imagecache"), "imagecache/")):
        for d, _, names in os.walk(root):
            for n in names:
                p = os.path.join(d, n)
                rel = os.path.relpath(p, root).replace("\\", "/")
                unused = sub == "" and rel.endswith("_orm.tga") and rel not in used
                if not n.endswith(".part") and rel.lower() not in droppable and not unused:
                    entries.append((sub + rel, p))
    entries += relief_normals(src, os.path.join(work, "_relief"), droppable, jobs)
    os.makedirs(mod, exist_ok=True)
    for n in os.listdir(mod):
        if re.match(r"d3r_\d+\.pk4$", n):
            os.remove(os.path.join(mod, n))
    part, size, count, z = 0, 0, 0, None
    for rel, p in sorted(entries):
        s = os.path.getsize(p)
        if z is None or size + s > 1900 << 20 or count > 60000:     # the engine's zip limits
            if z:
                z.close()
            z = zipfile.ZipFile(os.path.join(mod, "d3r_%02d.pk4" % part), "w", allowZip64=False)
            part, size, count = part + 1, 0, 0
        # compressed textures are stored as they are: faster to read, and they hardly shrink
        z.write(p, rel, zipfile.ZIP_STORED if rel.endswith(".dds") else zipfile.ZIP_DEFLATED)
        size, count = size + s, count + 1
    if z:
        z.close()
    print("packed %d files into %d pk4 archives in %s" % (len(entries), part, mod))


def run(title, fn, items, img, net, jobs):
    failed, start = [], time.time()
    if not items:
        return failed
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        futures = {pool.submit(fn, i, img, net): i for i in items}
        for k, f in enumerate(concurrent.futures.as_completed(futures), 1):
            if f.exception():
                i = futures[f]
                failed.append("%s: %s" % (getattr(i, "name", i[0] if isinstance(i, tuple) else i), f.exception()))
            if k % 25 == 0 or k == len(items):
                s = time.time() - start
                print("%s %d/%d, %.0f min left" % (title, k, len(items), s / k * (len(items) - k) / 60), flush=True)
    return failed


def main():
    ap = argparse.ArgumentParser(description="builds the D3R texture remaster from your own copy of Doom 3")
    ap.add_argument("--game", required=True, help="the Doom 3 folder (the one with base and d3xp in it)")
    ap.add_argument("--mod", help="the mod folder to write (default: <game>/D3R)")
    ap.add_argument("--work", required=True, help="folder for the unpacked textures, on a disk with room")
    ap.add_argument("--only", action="append", default=[], help="only texture sets whose name contains this (a sample)")
    ap.add_argument("--map", action="append", help="only what this level uses, e.g. mars_city1; repeat it for more levels")
    ap.add_argument("--no-roe", action="store_true", help="leave Resurrection of Evil out")
    ap.add_argument("--no-pack", action="store_true", help="stop after step 6")
    ap.add_argument("--list", action="store_true", help="only count what there is to do")
    ap.add_argument("--device", default="gpu", choices=("gpu", "cpu", "auto"))
    ap.add_argument("--tile", type=int, default=256, help="network tile size; smaller is gentler on the GPU")
    ap.add_argument("--jobs", type=int, default=max(2, (os.cpu_count() or 4) // 2))
    ap.add_argument("--gentle", action="store_true", help="work slowly in the background while a game runs")
    a = ap.parse_args()
    if a.gentle:        # tiny tiles with long pauses: a game waits a few milliseconds at most for the GPU
        a.tile, a.jobs = 64, 1
        try:
            if os.name == "nt":
                import ctypes
                ctypes.windll.kernel32.SetPriorityClass(ctypes.c_void_p(-1), 0x40)      # idle priority
            else:
                os.nice(19)
        except (OSError, AttributeError):
            pass
    mod = a.mod or os.path.join(a.game, "D3R")
    roe = not a.no_roe and os.path.exists(os.path.join(a.game, "d3xp", "pak000.pk4"))
    fs = GameFS(a.game, ["base"] + (["d3xp"] if roe else []))
    files = os.path.join(a.work, "files")
    img = Images(fs, files)
    texts = merge_roe(fs)
    only, pictures = (set(), set()) if a.map else (None, ())
    for level in a.map or ():
        m, p = level_materials(fs, level, texts)
        only, pictures = only | m, pictures | p
        print("%s uses %d materials, %d in all so far" % (level, len(m), len(only)))
    sets, extra, cutouts, new_texts = plan(fs, img, texts, only)
    plain = plain_images(fs, img, {**texts, **new_texts}, only, pictures)
    if a.only:
        hit = lambda s: any(o in s for o in a.only)
        sets, extra, cutouts, plain = [s for s in sets if hit(s.d) or hit(s.name)], [], [], []
        made = {s.n for s in sets if s.own_n}
        for s in sets:
            s.own_n = s.own_n or s.n not in made
    print("%d texture sets, %d other normal maps, %d other pictures" % (len(sets), len(extra), len(plain)))
    if a.list:
        print("no normal map: %d sets, no specular map: %d sets" % (
            sum(s.nprog is None for s in sets), sum(s.sprog is None for s in sets)))
        print(collections.Counter(s.cls for s in sets).most_common())
        return
    net = Net(os.path.join(a.work, "_ai"), a.device, a.tile, 4.0 if a.gentle else 0.0)
    # the sets that make a shared normal map come first, then those that only use it
    failed = run("texture sets", make_set, sets, img, net, a.jobs)
    failed += run("other normal maps", make_normal, extra, img, net, a.jobs)
    failed += run("see-through decals", make_cutout, cutouts, img, net, a.jobs)
    failed += run("other pictures", make_plain, plain, img, net, a.jobs)
    for p, text in new_texts.items():
        dst = img.path(p)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, "w", encoding="latin-1", newline="") as f:
            f.write(text)
    write_text_files(a.game, mod)
    if failed:
        print("%d textures failed; run the tool again to retry them:" % len(failed))
        print("\n".join("  " + x for x in failed[:40]))
        sys.exit(1)     # a pack with holes would show missing textures in the game
    if not a.no_pack:
        pack(fs, a.work, mod, a.jobs)


if __name__ == "__main__":
    main()
# End of Code Modification - D3R Texture Remaster
