#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""
menu.py - remasters the main menu and the in-game pause menu for 1080p and above, on the player's own copy
of the game. Doom 3 lays its menus out on a 640x480 grid with 4:3 pictures and 12 pixel letters.

  pictures   every menu picture, cursor and scrollbar x4 (Real-ESRGAN); star fields are drawn again, star by star
  letters    the 12 and 24 point font pictures x4, made from the 48 point letters of the same font. The .dat
             files with the spacing stay the game's, so no text in any gui moves
  Mars       a round planet instead of a polygon, its surface x4
  layout     mainmenu.gui and msg.gui fill the whole screen: buttons and lists keep their unstretched 4:3 area
             in the middle, sky, grid and frame run on to the edges (any aspect ratio, docs/GUIs.md)

Resurrection of Evil is included when it is installed. Its menu goes into the pack as guis/d3xp/mainmenu.gui,
where the engine looks for it (idSessionLocal::Init); an engine without that shows Doom 3's menu there.

    py -3 -m pip install numpy "pillow>=11.2" onnx onnxruntime-directml
    py -3 menu.py --game "D:/GOGGames/DOOM 3" --work F:/d3r_work

writes <game>/D3R/zz_d3r_menu.pk4. To start a change: pictures() decides how each picture is made, FRAME
lists the frame parts that run on to the sides, wide_menu() edits the guis.

The result is made from id Software's files: never commit it or upload it (docs/Licensing.md).
"""

import argparse
import glob
import io
import os
import re
import struct
import sys
import zipfile

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import esrgan

SCALE = 4
STARS = ("stars", "wink", "winktest", "winktest2")      # points of light on black
PAD = '"gui::cstHorPad"'        # width of the area left and right of the 4:3 menu in gui units, set by the engine


# --- the game's files ------------------------------------------------------------------------------------

class Game:
    """the game's own pk4 archives; later archives and folders win, like in the engine"""

    def __init__(self, *folders):
        self.files = {}
        for folder in folders:
            for path in sorted(glob.glob(os.path.join(folder, "pak*.pk4"))):
                self.add(path)

    def add(self, path):
        z = zipfile.ZipFile(path)
        for i in z.infolist():
            if i.file_size:
                self.files[i.filename.lower()] = (z, i)

    def names(self, pattern):
        return sorted(n for n in self.files if re.fullmatch(pattern, n))

    def read(self, name):
        z, i = self.files[name.lower()]
        return z.read(i)

    def image(self, name):
        return np.asarray(Image.open(io.BytesIO(self.read(name))).convert("RGBA")).astype(np.float32) / 255


def tga(a):
    out = io.BytesIO()
    a = (np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)
    Image.fromarray(a).save(out, format="TGA", compression="tga_rle")
    return out.getvalue()


# --- pictures ----------------------------------------------------------------------------------------------

def extend(a, n):
    """n more pixels on every side. Menu shapes are cut off at the border of their picture, so a line that
    crosses the border has to go on in its own direction: repeating the last row would bend a slanted one."""
    def rows(a):
        def slant(first, second):
            def error(s):
                d = np.roll(second, s, 0) - first
                return float(np.abs(d[2:-2]).sum()) + 1e-3 * abs(s)
            return min((-1, 0, 1), key=error)
        def shifted(row, s):
            index = np.clip(np.arange(len(row)) - s, 0, len(row) - 1)
            return row[index]
        top, bottom = slant(a[0], a[1]), slant(a[-1], a[-2])
        return np.concatenate([[shifted(a[0], top * k) for k in range(n, 0, -1)], a,
                               [shifted(a[-1], bottom * k) for k in range(1, n + 1)]])
    a = rows(a)
    return rows(a.transpose(1, 0, 2)).transpose(1, 0, 2)


def upscale(net, a):
    """x4 of an RGBA picture; colour and opacity go through the network separately"""
    n = 8
    big = extend(a, n)
    def run(rgb):
        return net.upscale(rgb, wrap=False)[n * SCALE:-n * SCALE, n * SCALE:-n * SCALE]
    alpha = a[..., 3:]
    if np.ptp(alpha) > 0:
        # the network may sharpen an edge but not add specks: stay within what the original has around here
        around = np.stack([np.roll(extend(alpha, 1), (y, x), (0, 1))[1:-1, 1:-1] for y in (-1, 0, 1) for x in (-1, 0, 1)])
        lo, hi = (np.kron(f(around, 0)[..., 0], np.ones((SCALE, SCALE)))[..., None] for f in (np.min, np.max))
        alpha = np.clip(run(np.repeat(big[..., 3:], 3, 2)).mean(2, keepdims=True), lo, hi)
    else:
        alpha = np.full((a.shape[0] * SCALE, a.shape[1] * SCALE, 1), alpha.flat[0])
    if np.ptp(a[..., :3], axis=(0, 1)).max() > 0:
        rgb = run(big[..., :3])
    else:
        rgb = np.broadcast_to(a[0, 0, :3], alpha.shape[:2] + (3,))
    return np.concatenate([rgb, alpha], 2)


def stars(a):
    """Every star again as a small round point with its own colour. Blown up, a star of one pixel is a
    blurred square."""
    h, w = a.shape[:2]
    rgb = a[..., :3]
    light = rgb.max(2)
    peak = np.all([light >= np.roll(light, (y, x), (0, 1)) for y in (-1, 0, 1) for x in (-1, 0, 1)], 0) & (light > 0.03)
    # plateaus: keep one pixel of two equal neighbours
    for y, x in ((0, 1), (1, 0), (1, 1), (1, -1)):
        peak &= ~(np.roll(peak, (y, x), (0, 1)) & (np.roll(light, (y, x), (0, 1)) == light))
    out = np.zeros((h * SCALE, w * SCALE, 3), np.float32)
    grid = np.arange(-8, 9)
    for y, x in zip(*np.nonzero(peak)):
        # position between the pixels, and the light of the whole star
        ys, xs = np.ix_([(y - 1) % h, y, (y + 1) % h], [(x - 1) % w, x, (x + 1) % w])
        part = light[ys, xs]
        cy = y + 0.5 + (part.sum(1) * (-1, 0, 1)).sum() / part.sum()
        cx = x + 0.5 + (part.sum(0) * (-1, 0, 1)).sum() / part.sum()
        iy, ix = int(cy * SCALE), int(cx * SCALE)
        sigma = 1.6 + 0.8 * light[y, x]      # any smaller and it gets lost at 1080p
        dot = np.exp(-0.5 * ((grid + iy + 0.5 - cy * SCALE)[:, None] ** 2 + (grid + ix + 0.5 - cx * SCALE)[None] ** 2) / sigma ** 2)
        energy = rgb[ys, xs].sum((0, 1)) * SCALE * SCALE / (2 * np.pi * sigma ** 2)
        energy *= min(1.0, 1.6 * light[y, x] / max(energy.max(), 1e-6))     # brighter centre, but no lamp
        yy, xx = np.ix_((iy + grid) % (h * SCALE), (ix + grid) % (w * SCALE))
        out[yy, xx] = np.maximum(out[yy, xx], dot[..., None] * energy)
    alpha = np.asarray(Image.fromarray(a[..., 3]).resize((w * SCALE, h * SCALE), Image.BICUBIC))[..., None]
    return np.concatenate([out, alpha], 2)


def pictures(game, net, done):
    files = {}
    for name in game.names(r"guis/assets/mainmenu/[^/]+\.tga|ui/assets/(guicursor_|scrollbar)[^/]+\.tga"):
        if name in done:
            continue
        a = game.image(name)
        base = os.path.basename(name)[:-4]
        if base in STARS:
            files[name] = tga(stars(a))
        elif max(a.shape[:2]) <= 256:
            files[name] = tga(upscale(net, a))
        print("picture", name, flush=True)
    return files


# --- letters ---------------------------------------------------------------------------------------------------

GLYPH = struct.Struct("<7i4fi32s")


def read_font(data):
    """[(top, skip, width, height, s, t, picture)] of the 256 letters of a fontImage_NN.dat"""
    out = []
    for i in range(256):
        g = GLYPH.unpack_from(data, i * GLYPH.size)
        picture = g[12].split(b"\0")[0].decode("latin-1").split("/")[-1].lower()
        out.append((g[1], g[4], g[5], g[6], g[7], g[8], picture))
    return out


def letters(game, net):
    """The menus use the 12 point letters nearly everywhere, 27 pixels high on a 1080p screen. The same letters
    exist at 48 points: draw those into the cells of the small ones, at four times the size."""
    files = {}
    for dat in game.names(r"fonts/.*fontimage_48\.dat"):
        folder = dat.rsplit("/", 1)[0]
        large = read_font(game.read(dat))
        sheets, twice = {}, {}
        def letter(g, factor):
            top, skip, w, h, s, t, picture = g
            if picture not in sheets:
                sheets[picture] = game.image(folder + "/" + picture)[..., 3]
            sheet = sheets[picture]
            if factor == 2:
                if picture not in twice:
                    big = net.upscale(np.repeat(sheet[..., None], 3, 2), wrap=False).mean(2)
                    twice[picture] = np.clip(big.reshape(sheet.shape[0] * 2, 2, -1, 2).mean((1, 3)), 0, 1)
                sheet = twice[picture]
            y, x = int(round(t * sheet.shape[0])), int(round(s * sheet.shape[1]))
            return sheet[y:y + h * factor, x:x + w * factor]
        for points in (12, 24):
            small = read_font(game.read("%s/fontimage_%d.dat" % (folder, points)))
            factor = SCALE * points // 48       # size of the new letters against the 48 point ones
            unit = 48 // points
            pages = {}
            for g, big in zip(small, large):
                top, skip, w, h, s, t, picture = g
                name = folder + "/" + picture
                if not w or not h or name not in game.files:
                    continue
                if name not in pages:
                    a = game.image(name)
                    pages[name] = np.zeros((a.shape[0] * SCALE, a.shape[1] * SCALE), np.float32)
                page = pages[name]
                source = letter(big, factor) if big[2] and big[3] else np.zeros((0, 0))
                y0, x0 = int(round(t * page.shape[0])), int(round(s * page.shape[1]))
                cell = page[y0:y0 + h * SCALE, x0:x0 + w * SCALE]
                # same base line; the rounded spacing of the small letter leaves room on both sides
                dy = int(round((top * unit - big[0]) * factor))
                dx = max(0, int(round((skip * unit - big[1]) * factor / 2)))
                sy, dy = max(0, -dy), max(0, dy)
                part = source[sy:sy + cell.shape[0] - dy, :max(0, cell.shape[1] - dx)]
                cell[dy:dy + part.shape[0], dx:dx + part.shape[1]] = part
            for name, page in pages.items():
                files[name] = tga(np.dstack([np.ones(page.shape + (3,), np.float32), page]))
            print("letters", folder, points, flush=True)
    return files


# --- Mars -----------------------------------------------------------------------------------------------------

MARS = "models/wipes/planet2.lwo"

MARS_MATERIALS = """// The planet of the main menu, made by tools/d3r/menu.py
models/wipes/d3r_mars
{
	noselfShadow
	noshadows
	diffusemap	models/wipes/d3r_mars.tga
	bumpmap		models/wipes/d3r_mars_local.tga
}

models/wipes/d3r_dust
{
	noselfShadow
	translucent
	noshadows
	{
		blend	diffusemap
		map		models/wipes/dust.tga
		scale	1, 1
		translate	time * -0.012 , time * 0
	}
	{
		blend	diffusemap
		map		models/wipes/dust.tga
		scale	-1, 1
		translate	time * -0.009 , time * 0
	}
}
"""


def index(n):
    return struct.pack(">H", n) if n < 0xff00 else struct.pack(">I", n | 0xff000000)


def round_planet(data, names):
    """A LightWave sphere with every triangle cut into 16 whose corners lie on the sphere, so its outline is a
    circle. names: new names of its surfaces."""
    chunks, i = [], 12
    while i < len(data):
        size = struct.unpack(">I", data[i + 4:i + 8])[0]
        chunks.append((data[i:i + 4], data[i + 8:i + 8 + size]))
        i += 8 + size + (size & 1)
    one = dict(chunks)

    def numbers(c, at, count):
        """count indices of variable length, and the position after them"""
        out = []
        for _ in range(count):
            wide = c[at] == 0xff
            out.append(struct.unpack(">I", c[at:at + 4])[0] & 0xffffff if wide else struct.unpack(">H", c[at:at + 2])[0])
            at += 4 if wide else 2
        return out, at

    points = np.frombuffer(one[b"PNTS"], ">f4").reshape(-1, 3).astype(np.float64)
    tags = [s for s in one[b"TAGS"].split(b"\0") if s]
    faces, at = [], 4
    while at < len(one[b"POLS"]):
        n = struct.unpack(">H", one[b"POLS"][at:at + 2])[0] & 1023
        f, at = numbers(one[b"POLS"], at + 2, n)
        faces.append(f)
    surface, at = {}, 4
    while at < len(one[b"PTAG"]):
        (face,), at = numbers(one[b"PTAG"], at, 1)
        surface[face] = struct.unpack(">H", one[b"PTAG"][at:at + 2])[0]
        at += 2
    uv = {}
    for kind, c in chunks:
        if kind == b"VMAD" and c[:4] == b"TXUV":
            at = 6 + (c.index(b"\0", 6) - 6 + 2 & ~1)
            while at < len(c):
                (point, face), at = numbers(c, at, 2)
                uv[face, point] = struct.unpack(">2f", c[at:at + 8])
                at += 8

    centre = (points.min(0) + points.max(0)) / 2
    corners = np.array([[np.r_[points[v] - centre, uv[f, v]] for v in face] for f, face in enumerate(faces)])
    owner = np.array([surface[f] for f in range(len(faces))])
    # one radius for each sphere: Mars and the dust above it
    radius = {s: np.median(np.linalg.norm(corners[owner == s][..., :3], axis=2)) for s in set(owner)}
    for _ in range(2):
        a, b, c = corners[:, 0], corners[:, 1], corners[:, 2]
        ab, bc, ca = (a + b) / 2, (b + c) / 2, (c + a) / 2
        corners = np.concatenate([np.stack(t, 1) for t in ((a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca))])
        owner = np.tile(owner, 4)
    length = np.linalg.norm(corners[..., :3], axis=2, keepdims=True)
    corners[..., :3] *= np.array([radius[s] for s in owner])[:, None, None] / length

    flat = np.c_[np.repeat(owner, 3), corners.reshape(-1, 5)]
    _, first, which = np.unique(flat.round(4), axis=0, return_index=True, return_inverse=True)
    which = which.reshape(-1, 3)
    place, coords = flat[first, 1:4] + centre, flat[first, 4:6]

    def chunk(name, body):
        return name + struct.pack(">I", len(body)) + body + b"\0" * (len(body) & 1)

    def text(s):
        return s + b"\0" * (2 - len(s) % 2)

    new = [names.get(s, s) for s in tags]
    out = [chunk(b"TAGS", b"".join(map(text, new))), chunk(b"LAYR", one[b"LAYR"]),
           chunk(b"PNTS", place.astype(">f4").tobytes()),
           chunk(b"VMAP", b"TXUV\0\2" + text(b"uv") + b"".join(index(i) + struct.pack(">2f", *c) for i, c in enumerate(coords))),
           chunk(b"POLS", b"FACE" + b"".join(b"\0\3" + b"".join(map(index, f)) for f in which)),
           chunk(b"PTAG", b"SURF" + b"".join(index(i) + struct.pack(">H", s) for i, s in enumerate(owner)))]
    for kind, c in chunks:
        if kind == b"SURF":
            name = c[:c.index(b"\0")]
            out.append(chunk(b"SURF", text(names.get(name, name)) + c[len(text(name)):]))
    body = b"LWO2" + b"".join(out)
    return b"FORM" + struct.pack(">I", len(body)) + body


def normals(height, strength):
    """like the engine's heightmap(), but from heights finer than the 256 steps of a picture"""
    x = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / 2 * strength
    y = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / 2 * strength
    n = np.stack([-x, -y, np.ones_like(x)], 2)
    return n / np.linalg.norm(n, axis=2, keepdims=True) * 0.5 + 0.5


def mars(game, net):
    colour = net.upscale(game.image("models/wipes/hst_mars.tga")[..., :3], wrap=True)
    height = net.upscale(game.image("models/wipes/hst_mars_h.tga")[..., :3], wrap=True).mean(2)
    # id's strength is 6 for a difference between neighbours, which are now SCALE times closer
    return {
        "models/wipes/d3r_mars.lwo": round_planet(game.read(MARS), {
            b"models/wipes/hst_mars.tga": b"models/wipes/d3r_mars", b"models/wipes/dust.tga": b"models/wipes/d3r_dust"}),
        "models/wipes/d3r_mars.tga": tga(colour),
        "models/wipes/d3r_mars_local.tga": tga(normals(height, 6 * SCALE)),
        "materials/zz_d3r_menu.mtr": MARS_MATERIALS.replace("\n", "\r\n").encode(),
    }


# --- layout -------------------------------------------------------------------------------------------------

# The engine draws a menu unstretched in the middle of the screen (r_scaleMenusTo43). What has to fill the
# areas beside it is drawn there with cstNoClipBackground, in the same units: 0 - cstHorPad is the left edge of
# the screen, 640 + cstHorPad the right one. So buttons, lists and the mouse work exactly as before.

# frame parts that end at the edge of the 4:3 area and run on to the edge of the screen: (window, sides)
FRAME = (
    ("BottomLeftAngleBorder", "L", 436, 44), ("BottomTallBorder", "R"), ("MiddleSmallBorder", "R"),
    ("MPBottomSmallBorder", "LR"), ("MPTopSmallBorder", "L"), ("MPTopTallBorder", "R"),
    ("MPMiddleTallBorder", "L"), ("MPMiddleSmallBorder", "R"),
    ("bgBlackTopFill", "LR"), ("bgBlackTop1", "L"), ("bgBlackTop3", "R"),
    ("bgBlackBottomFill", "LR"), ("bgBlackBottom1", "L"), ("bgBlackBottom3", "R"),
    ("CreditsLBorder", "L"),
)
# windows that darken everything below them; scripts show and hide them through their height
COVERS = ("OverwriteSaveGame", "DeleteSaveGame", "AdvancedOptionsWin", "AdvancedNetWin", "ResetDefaultGame",
          "ResetDefaultSystem", "UltraQualityWarning", "NoSurroundSound", "QuitToOS", "QuitToMenu", "BlackFade")


class Gui:
    """the text of a gui, edited window by window; windows it does not have are left alone"""

    def __init__(self, data):
        self.text = data.decode("latin-1").replace("\r", "")

    def bare(self):
        """the text with its comments blanked out, so every position stays the same"""
        return re.sub(r"//[^\n]*|/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), self.text, flags=re.S)

    def window(self, name):
        """(start, first character of the body, end) or None"""
        bare = self.bare()
        m = re.search(r"\b(?:windowDef|renderDef)\s+%s\s*\{" % name, bare, re.I)
        if not m:
            return None
        depth, i = 1, m.end()
        while depth:
            depth += {"{": 1, "}": -1}.get(bare[i], 0)
            i += 1
        return m.start(), m.end(), i

    def own(self, name, key):
        """value of one of the window's own settings: they stand before its scripts and child windows"""
        w = self.window(name)
        body = self.bare()[w[1]:w[2]]
        body = body[:re.search(r"\b(windowDef|on[A-Z]\w*)\b|\}", body).start()]
        m = re.search(r"^[ \t]*%s\b[ \t]*([^\n]*)" % key, body, re.I | re.M)
        return m and (m.group(1).strip(), w[1] + m.start(1), w[1] + m.end(1))

    def put(self, name, **settings):
        """changes or adds settings of a window"""
        if not self.window(name):
            return
        for key, value in settings.items():
            old = self.own(name, key)
            if old:
                self.text = self.text[:old[1]] + str(value) + self.text[old[2]:]
            else:
                at = self.window(name)[1]
                self.text = "%s\n\t%s\t%s%s" % (self.text[:at], key, value, self.text[at:])

    def insert(self, name, text, after=True):
        w = self.window(name)
        at = w[2] if after else w[0]
        self.text = self.text[:at] + "\n" + text + "\n" + self.text[at:]

    def sides(self, name, sides, y=None, h=None, visible=None):
        """a plain area beside the window in the same colour, which follows when a script changes that colour"""
        if not self.window(name):
            return
        rect = [float(v) for v in self.own(name, "rect")[0].split(",")]
        plain = y is not None
        if not plain:
            y, h = rect[1], rect[3]
        solid = self.own(name, "backcolor")
        kind, colour = ("backcolor", solid) if solid else ("matcolor", self.own(name, "matcolor"))
        picture = None if plain else self.own(name, "background")
        if picture:
            colour = "background\t%s\n\tmatcolor\t%s" % (picture[0], colour[0])
        else:
            colour = "backcolor\t%s" % colour[0]
        if visible is None:
            visible = (self.own(name, "visible") or "1")[0]
        parts = ""
        for s in sides:
            x = "0 - " + PAD if s == "L" else "640"
            parts += "windowDef %sSide%s {\n\trect\t%s, %g, %s, %g\n\t%s\n\tvisible\t%s\n\tnoevents\t1\n\tcstNoClipBackground\t1\n}\n" % (
                name, s, x, y, PAD, h, colour, visible)
        self.insert(name, parts)
        def follow(m):
            key = m.group(2).lower()
            if key == "rect":
                shown = m.group(3).split('"')[1].split()[3] != "0"
                more = ['set "%sSide%s::visible" "%d" ;' % (name, s, shown) for s in sides] if name in COVERS else []
            else:
                to = key if picture or key == "visible" else "backcolor"
                more = ['%s "%sSide%s::%s"%s' % (m.group(1), name, s, to, m.group(3)) for s in sides]
            return "\n".join([m.group(0)] + more)
        self.text = re.sub(r'^[ \t]*(set|transition)[ \t]+"%s::(rect|visible|%s)"([^\n;]*;)' % (name, kind), follow, self.text,
                           flags=re.I | re.M)


def wide_menu(game, planet):
    """mainmenu.gui for any aspect ratio, with planet as its Mars"""
    gui = Gui(game.read("guis/mainmenu.gui"))
    gui.text = gui.text.replace(MARS, planet)
    for w in ("Stars", "Stars1", "Stars2", "Scanlines2", "StartBlackFade", "OuterGlowBar", "MarsHighlight"):
        gui.put(w, cstNoClipBackground=1)
    # the sky is 1024 units wide, a 32:9 screen 1707: twice the width with twice the stars
    for w in ("Stars", "Stars1", "Stars2"):
        if gui.window(w):
            gui.put(w, rect="-712, 0, 2048, 1024", matscalex=2 * float(gui.own(w, "matscalex")[0]))
    def sky(m):
        x, y, w, h = (float(v) for v in m.group(2).split())
        return '"%g %g %g %g"' % (x - w / 2, y, 2 * w, h) if w > 640 else m.group(0)
    gui.text = re.sub(r'^[ \t]*(set|transition)[ \t]+"stars[12]?::rect"[^\n]*', lambda line: re.sub(
        r'(")(-?\d+ -?\d+ \d+ \d+)"', sky, line.group(0)), gui.text, flags=re.I | re.M)

    gui.put("Scanlines2", rect='0 - %s, 0, "gui::cstWidth", 480' % PAD)
    gui.put("StartBlackFade", rect='0 - %s, 0, "gui::cstWidth", 480' % PAD)
    gui.put("OuterGlowBar", rect='0 - (30 + %s), -20, 0 - (60 + "gui::cstWidth"), 520' % PAD)
    # Mars darkens the sky inside its own 4:3 window: do that over the whole screen instead
    if gui.window("MarsRender") and gui.own("MarsRender", "backcolor"):
        dim = gui.own("MarsRender", "backcolor")[0]
        gui.put("MarsRender", backcolor="0, 0, 0, 0")
        gui.insert("MarsRender", 'windowDef MarsDim {\n\trect\t0 - %s, 0, "gui::cstWidth", 480\n\tbackcolor\t%s\n\t'
                   'noevents\t1\n\tcstNoClipBackground\t1\n}' % (PAD, dim), after=False)

    # The grid file belongs to other guis too, so the menu gets its own copy: longer lines, and more of them
    def grid(m):
        g = game.read(m.group(1)).decode("latin-1").replace("\r", "")
        g = re.sub(r"rect[ \t]+0, *(\d+), *640, *1\b", r'cstNoClipBackground\t1\n\t\trect\t0 - %s, \1, "gui::cstWidth", 1' % PAD, g)
        for i in range(40):
            for s, x in (("L", -15 * i), ("R", 645 + 15 * i)):
                g += ("\n\twindowDef GridSide%s%d {\n\t\trect\t%d, 0, 1, 480\n\t\tbackcolor\t0.6, 1, 1, %s\n\t\t"
                      "cstNoClipBackground\t1\n\t}") % (s, i, x, "0.05" if i % 5 == (4 if s == "L" else 3) else "0.025")
        return g
    gui.text = re.sub(r'#include\s+"(guis/test/grid2b\.pd)"', grid, gui.text)

    # the curve in the top right corner belongs into the corner of the screen
    corner = [gui.window(w) for w in ("TopSmallBorder", "TopLargeBorder")]
    if all(corner):
        for w in ("TopSmallBorder", "TopLargeBorder"):
            gui.put(w, cstNoClipBackground=1)
        gui.sides("TopSmallBorder", "L")
        gui.put("TopSmallBorderSideL", rect="0 - 2 * %s, -1, 2 * %s, 16" % (PAD, PAD))
        first, last = gui.window("TopSmallBorder")[0], gui.window("TopLargeBorder")[2]
        gui.text = "%swindowDef TopBorderShift {\n\trect\t%s, 0, 640, 480\n\tnoclip\t1\n\tnoevents\t1\n%s\n}%s" % (
            gui.text[:first], PAD, gui.text[first:last], gui.text[last:])
    for part in FRAME:
        gui.sides(*part)
    # The button at the right edge of the credits. The bottom 6 units of its picture were cut off by the screen;
    # now they have to be left out, or they show at the top while the credits wait above the screen
    gui.text = re.sub(r'transition[ \t]+"CreditsBtnMiddleH::rect"[^\n]*', "", gui.text)     # would cut it back to 4:3
    for w, x, y, wide, high in (("BG", 0, 0, 166, 32), ("H", 1, 3, 164, 26), ("G", 0, 0, 166, 32)):
        gui.put("CreditsBtnMiddle" + w, rect="%d, %d, %d + %s, %d" % (x, y, wide, PAD, 26 - y),
                matscaley=(26 - y) / high, cstNoClipBackground=1)
    for w in COVERS:
        if gui.window(w):
            shown = float(gui.own(w, "rect")[0].split(",")[3]) > 0
            gui.sides(w, "LR", 0, 480, int(shown))
    return gui


def wide_message(game):
    """msg.gui, the box for questions and errors: it darkens the menu behind it, now over the whole screen"""
    gui = Gui(game.read("guis/msg.gui"))
    dim = gui.own("Desktop", "backcolor")[0]
    gui.put("Desktop", backcolor="0, 0, 0, 0")
    gui.insert("MsgBox", 'windowDef Dim {\n\trect\t0 - %s, 0, "gui::cstWidth", 480\n\tbackcolor\t%s\n\tnoevents\t1\n\t'
               'cstNoClipBackground\t1\n}' % (PAD, dim), after=False)
    return gui


# --- the pack ---------------------------------------------------------------------------------------------------

def build(base, both, net):
    """every file of the pack; both: Doom 3 with Resurrection of Evil on top, or None"""
    files = letters(base, net)
    files.update(pictures(base, net, ()))
    files.update(mars(base, net))
    files["guis/mainmenu.gui"] = wide_menu(base, "models/wipes/d3r_mars.lwo").text.encode("latin-1")
    files["guis/msg.gui"] = wide_message(base).text.encode("latin-1")
    if both:
        files.update(pictures(both, net, files))
        files["models/wipes/d3r_mars_roe.lwo"] = round_planet(both.read(MARS), {})
        # D3R serves both games, but each has a menu of its own: the engine looks here first for this one
        gui = wide_menu(both, "models/wipes/d3r_mars_roe.lwo")
        gui.put("OS2Primary", injectResolutions=1)      # the engine's own resolution list, which it ties to the file name
        files["guis/d3xp/mainmenu.gui"] = gui.text.encode("latin-1")
    return files


def main():
    ap = argparse.ArgumentParser(description="remasters the main menu and the pause menu of your own Doom 3")
    ap.add_argument("--game", required=True, help="the Doom 3 folder (the one with base in it)")
    ap.add_argument("--work", required=True, help="folder for the upscaler, needs about 100 MB")
    ap.add_argument("--out", help="the pack to write, default <game>/D3R/zz_d3r_menu.pk4")
    ap.add_argument("--device", choices=("auto", "gpu", "cpu"), default="auto")
    ap.add_argument("--no-roe", action="store_true", help="leave Resurrection of Evil out")
    a = ap.parse_args()
    folder = os.path.join(a.game, "base")
    base = Game(folder)
    if "guis/mainmenu.gui" not in base.files:
        sys.exit("no Doom 3 in " + a.game)
    roe = os.path.join(a.game, "d3xp")
    both = Game(folder, roe) if not a.no_roe and glob.glob(os.path.join(roe, "pak*.pk4")) else None
    net = esrgan.Upscaler4x(esrgan.prepare("x4plus", a.work), tile=128, device=a.device)
    files = build(base, both, net)
    out = a.out or os.path.join(a.game, "D3R", "zz_d3r_menu.pk4")
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with zipfile.ZipFile(out + ".part", "w", zipfile.ZIP_DEFLATED) as z:
        for name in sorted(files):
            z.writestr(name, files[name])
    os.replace(out + ".part", out)
    print("%s: %d files, %.0f MB" % (out, len(files), os.path.getsize(out) / 1e6))


if __name__ == "__main__":
    main()
