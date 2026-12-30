"""
papers.py - the papers of Doom 3's offices, drawn from nothing for redraw.py: notice board, whiteboard, wall calendar,
desk papers and a letter. The originals are 64 to 256 pixels for a whole board, so their writing never was more than
grey smears. Every word and drawing here is our own; only the layout (which sheet hangs where) follows the game.

Each function returns a Surface: color, height in pixels, roughness and metal, all of the same size.
To change a text: it stands in the function that draws the sheet. Look at the result with

    py -3 redraw.py --game "D:/GOGGames/DOOM 3" --look <folder>
"""

import hashlib
import os
import urllib.request
from collections import namedtuple

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage as ndi

Surface = namedtuple("Surface", "color height rough metal")

# free fonts (SIL Open Font License, Apache 2.0), fetched once; only their printed letters end up in the pictures
FONT_URL = "https://raw.githubusercontent.com/google/fonts/main/"
FONTS = {
    "text": ("ofl/barlow/Barlow-Regular.ttf", "95aa02c7c43096e0dd44d787ba6216864a67157e402adab59b35572e0c1577ea"),
    "bold": ("ofl/barlow/Barlow-Bold.ttf", "84e6a4d61e7c3e21f3c50ea6a4f7e5303a3467864c038be6ea3759bab8d547f9"),
    "head": ("ofl/barlowcondensed/BarlowCondensed-SemiBold.ttf", "7b619d14bc2327509a9ef32b0890f709626f7ecc9ff61191c2a4314c5499d2d9"),
    "hand": ("ofl/kalam/Kalam-Regular.ttf", "57cecb63d4608019371954274ae1d8c397764debd5b19d4a33c1efa4dc923c0b"),
    "pen": ("ofl/patrickhand/PatrickHand-Regular.ttf", "0f173b3e6cb6d1af25babf7f0057c5ac4ee11f9992b0469bb817e967ef4ad0fc"),
    "marker": ("apache/permanentmarker/PermanentMarker-Regular.ttf", "28f82c8a7943cb8e9d599f8554da1d4fc75dbcf69b9885ad6c0611d20c6946c5"),
    "mono": ("ofl/sharetechmono/ShareTechMono-Regular.ttf", "9ceab1f87414829af259c0f537573ae03ef7dd3147c0b27a36a1a0beb6732677"),
}
FONT_DIR = [None]       # set by get_fonts


def get_fonts(folder):
    os.makedirs(folder, exist_ok=True)
    for url, sha in FONTS.values():
        p = os.path.join(folder, os.path.basename(url))
        if not os.path.exists(p):
            with urllib.request.urlopen(FONT_URL + url, timeout=60) as r:
                data = r.read()
            if hashlib.sha256(data).hexdigest() != sha:
                raise SystemExit("%s is not the font this tool was written for" % url)
            with open(p, "wb") as f:
                f.write(data)
    FONT_DIR[0] = folder


def noise(h, w, cell, rng, octaves=4):
    out, total = np.zeros((h, w), np.float32), 0.0
    for o in range(octaves):
        n = max(2, round(h * 2 ** o / cell)), max(2, round(w * 2 ** o / cell))
        if n[0] > h or n[1] > w:
            break
        g = Image.fromarray(rng.random(n).astype(np.float32)).resize((w, h), Image.BICUBIC)
        out += np.asarray(g) * 0.55 ** o
        total += 0.55 ** o
    return out / total - 0.5


class Sheet:
    """one piece of paper to print and write on. Sizes are in pixels of the finished picture; it is drawn twice as
    large"""
    K = 2

    def __init__(self, w, h, tint=(226, 224, 212), seed=0):
        self.w, self.h, self.rng = w, h, np.random.default_rng(seed)
        self.im = Image.new("RGB", (w * self.K, h * self.K), tint)
        self.d = ImageDraw.Draw(self.im)

    def font(self, name, size):
        return ImageFont.truetype(os.path.join(FONT_DIR[0], os.path.basename(FONTS[name][0])), int(size * self.K))

    def text(self, x, y, s, size=20, font="text", ink=(38, 38, 44), anchor="la", width=None, gap=1.28):
        """writes lines at x, y and returns the y below them; with width the text is broken into lines"""
        f, y = self.font(font, size), float(y)
        lines = []
        for part in s.split("\n"):
            line = ""
            for word in part.split(" "):
                if width and line and f.getlength(line + " " + word) > width * self.K:
                    lines.append(line)
                    line = word
                else:
                    line = (line + " " + word) if line else word
            lines.append(line)
        for line in lines:
            shake = self.rng.normal(0, size * 0.05, 2) if font in ("hand", "pen", "marker") else (0.0, 0.0)
            self.d.text(((x + shake[0]) * self.K, (y + shake[1]) * self.K), line, fill=ink, font=f, anchor=anchor)
            y += size * gap
        return y

    def box(self, x0, y0, x1, y1, fill=None, line=None, t=2, r=0):
        k = self.K
        self.d.rounded_rectangle([x0 * k, y0 * k, x1 * k, y1 * k], r * k, fill, line, max(1, int(t * k)))

    def line(self, pts, ink=(38, 38, 44), t=2, shaky=0.0):
        k = self.K
        if shaky:       # a line drawn by hand: bent a little, with round ends
            out = []
            for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
                n = max(2, int(np.hypot(x1 - x0, y1 - y0) / 14))
                bend = np.cumsum(self.rng.normal(0, shaky * 0.35, (n + 1, 2)), 0)
                s = np.linspace(0, 1, n + 1)[:, None]
                bend -= bend[:1] * (1 - s) + bend[-1:] * s
                out += [tuple(p) for p in np.array([x0, y0]) * (1 - s) + np.array([x1, y1]) * s + bend]
            pts = out
        self.d.line([(x * k, y * k) for x, y in pts], fill=ink, width=max(1, int(t * k)), joint="curve")

    def ring(self, x, y, rx, ry, ink, t=3, a0=0, a1=360, fill=None):
        k = self.K
        b = [(x - rx) * k, (y - ry) * k, (x + rx) * k, (y + ry) * k]
        if a1 - a0 >= 360:
            self.d.ellipse(b, fill, ink, int(t * k))
        else:
            self.d.arc(b, a0, a1, ink, int(t * k))

    def bars(self, x0, y0, x1, y1, ink=(30, 30, 34), along=True):
        """a bar code"""
        p = x0 if along else y0
        while p < (x1 if along else y1) - 3:
            a, b = self.rng.choice([1.5, 1.5, 3, 5]), self.rng.choice([1.5, 2.5, 4])
            self.box(*((p, y0, p + a, y1) if along else (x0, p, x1, p + a)), fill=ink)
            p += a + b

    def table(self, x, y, widths, rows, size=18, row=28, head=(70, 84, 104), ink=(38, 38, 44)):
        w = sum(widths)
        self.box(x, y, x + w, y + row, fill=head)
        for i, cells in enumerate(rows):
            cx = x
            for c, cw in zip(cells, widths):
                self.text(cx + 7, y + row * i + row / 2, c, size, "bold" if i == 0 else "text", (240, 240, 236) if i == 0 else ink, "lm")
                cx += cw
            self.line([(x, y + row * (i + 1)), (x + w, y + row * (i + 1))], (140, 142, 140), 1)
        cx = x
        for cw in [0] + list(widths):
            cx += cw
            self.line([(cx, y), (cx, y + row * len(rows))], (140, 142, 140), 1)
        return y + row * len(rows)

    def finish(self, dirt=0.05, crease=0):
        """the printed sheet with the grain, folds and thumb marks of used paper; (color 0..1, height)"""
        a = np.asarray(self.im.resize((self.w, self.h), Image.LANCZOS), np.float32) / 255.0
        rng, h, w = self.rng, self.h, self.w
        fold = np.zeros((h, w), np.float32)
        y, x = np.mgrid[0:h, 0:w].astype(np.float32)
        for i in range(crease):
            at, ang = rng.uniform(0.3, 0.7), rng.normal(0, 0.03) + (np.pi / 2 if i % 2 else 0)
            d = (y - h * at) * np.cos(ang) + (x - w * at) * np.sin(ang)
            fold += np.exp(-(d / 1.6) ** 2) * (0.55 + noise(h, w, 24, rng, 2))
        cloud, grain = noise(h, w, max(h, w) / 3, rng, 5), rng.normal(0, 1, (h, w)).astype(np.float32)
        edge = np.minimum(np.minimum(x, w - 1 - x), np.minimum(y, h - 1 - y))
        shade = 1.0 + dirt * 1.8 * cloud + 0.008 * grain - 0.10 * np.exp(-edge / 5.0) + 0.09 * fold
        tan = np.clip(dirt * (cloud * 2.2 + 0.7 * np.exp(-edge / 30.0)), 0, 1)[..., None] * np.array([0.1, 0.35, 0.9], np.float32)
        return np.clip(a * shade[..., None] * (1.0 - tan), 0.0, 1.0), 0.6 * cloud - 0.8 * fold


class Board:
    """a wall or desk that sheets lie on"""

    def __init__(self, color, height, rough, metal=None):
        self.c, self.z, self.r = color.astype(np.float32), height.astype(np.float32), rough.astype(np.float32)
        self.m = np.zeros_like(self.z) if metal is None else metal

    def put(self, sheet, corners, curl=5.0, thick=2.0, rough=0.72, **k):
        """lays a sheet with its corners (left top, right top, right bottom, left bottom) at these points"""
        col, z = sheet.finish(**k)
        H, W = self.z.shape
        # the map from the board to the sheet, from its four corners
        A, b = [], []
        for (x, y), (u, v) in zip(corners, ((0, 0), (sheet.w, 0), (sheet.w, sheet.h), (0, sheet.h))):
            A += [[x, y, 1, 0, 0, 0, -u * x, -u * y], [0, 0, 0, x, y, 1, -v * x, -v * y]]
            b += [u, v]
        q = np.append(np.linalg.solve(np.array(A, float), np.array(b, float)), 1.0)
        xs, ys = [c[0] for c in corners], [c[1] for c in corners]
        x0, x1, y0, y1 = max(0, int(min(xs)) - 14), min(W, int(max(xs)) + 15), max(0, int(min(ys)) - 14), min(H, int(max(ys)) + 15)
        y, x = np.mgrid[y0:y1, x0:x1].astype(np.float32) + 0.5
        g = q[6] * x + q[7] * y + q[8]
        u, v = (q[0] * x + q[1] * y + q[2]) / g, (q[3] * x + q[4] * y + q[5]) / g
        inside = np.minimum(np.minimum(u, sheet.w - u), np.minimum(v, sheet.h - v))
        a = np.clip(inside + 0.5, 0.0, 1.0)[..., None]
        at = [v - 0.5, u - 0.5]
        new = np.stack([ndi.map_coordinates(col[..., i], at, order=1, mode="nearest") for i in range(3)], -1)
        # corners without a pin come off the wall
        lift = np.minimum(np.hypot(u, sheet.h - v), np.hypot(sheet.w - u, sheet.h - v))
        rise = thick + curl * np.exp(-(lift / (0.22 * sheet.w)) ** 2) + ndi.map_coordinates(z, at, order=1, mode="nearest")
        s = (slice(y0, y1), slice(x0, x1))
        # the dark line of dust under the sheet's edge
        dust = 1.0 - 0.38 * np.exp(-np.maximum(-inside, 0.0) / 4.0) * (inside < 0.5)
        self.c[s] = self.c[s] * dust[..., None] * (1 - a) + new * a
        base = ndi.uniform_filter(self.z[s], 9)
        self.z[s] = self.z[s] * (1 - a[..., 0]) + (base + rise) * a[..., 0]
        self.r[s] = self.r[s] * (1 - a[..., 0]) + rough * a[..., 0]

    def pin(self, x, y, color, r=11.0):
        y0, x0 = int(y - 2 * r), int(x - 2 * r)
        s = (slice(max(0, y0), y0 + int(4 * r)), slice(max(0, x0), x0 + int(4 * r)))
        yy, xx = np.mgrid[s].astype(np.float32) + 0.5
        d = np.hypot(xx - x, yy - y)
        a = np.clip(r - d + 0.5, 0, 1)
        cap = np.clip(r * 0.56 - d + 0.5, 0, 1)
        near = 1.0 - 0.4 * np.exp(-np.maximum(d - r, 0) / 4.0) * (1 - a)
        col = np.array(color, np.float32) / 255.0 * (0.72 + 0.28 * cap)[..., None]
        self.c[s] = self.c[s] * near[..., None] * (1 - a[..., None]) + col * a[..., None]
        self.z[s] = self.z[s] + a * (5.0 + 5.0 * np.sqrt(np.clip(1 - (d / r) ** 2, 0, 1)) + 4.0 * cap)
        self.r[s] = self.r[s] * (1 - a) + 0.32 * a

    def surface(self):
        return Surface(np.clip(self.c, 0, 1), self.z, np.clip(self.r, 0, 1), self.m)


def framed(h, w, inner, inner_rough, border, rng, frame=(172, 174, 158), metal=0.0, high=26.0):
    """a board in a frame: color, height, roughness"""
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    edge = np.minimum(np.minimum(x, w - 1 - x), np.minimum(y, h - 1 - y))
    f = np.clip(border - edge + 0.5, 0, 1)
    worn = noise(h, w, 60, rng, 6)
    scratch = np.clip(noise(h, w, 9, rng, 3) * 6 - 1.6, 0, 1) * np.clip(worn * 6, 0, 1)
    fc = np.array(frame, np.float32) / 255.0 * (1.0 + 0.16 * worn - 0.35 * scratch)[..., None]
    gap = 1.0 - 0.5 * np.exp(-np.maximum(edge - border, 0) / 7.0)
    c = inner * gap[..., None] * (1 - f[..., None]) + fc * f[..., None]
    # rounded on top, steep on the inside
    z = high * np.sqrt(np.clip(1 - ((edge - border * 0.5) / (border * 0.56)) ** 2, 0, 1)) * f
    r = inner_rough * (1 - f) + (0.5 + 0.3 * worn + 0.2 * scratch) * f
    return Board(c, ndi.gaussian_filter(z, 1.5), r, metal * f)


# --- the notice board --------------------------------------------------------------------------------------------

def noteboard():
    S = 2048
    rng = np.random.default_rng(11)
    P = lambda *q: [(x * S / 490.0, y * S / 490.0) for x, y in q]
    # cork: pressed grains of different browns
    seeds = rng.random((S // 7, S // 7)).astype(np.float32)
    y, x = np.mgrid[0:S, 0:S].astype(np.float32)
    wy, wx = noise(S, S, 16, rng, 2) * 13, noise(S, S, 16, rng, 2) * 13
    grain = seeds[((y + wy) / 7).astype(int) % seeds.shape[0], ((x + wx) / 7).astype(int) % seeds.shape[1]] - 0.5
    pits = np.clip(noise(S, S, 11, rng, 3) * 5 - 1.1, 0, 1)
    cloud = noise(S, S, 500, rng, 4)
    cork = np.array([168, 124, 66], np.float32) / 255 * (1 + 0.24 * grain + 0.28 * cloud - 0.42 * pits)[..., None]
    # where an older notice kept the light off
    (x0, y0), (x1, y1) = P((170, 50), (278, 193))
    old = np.clip(np.minimum(np.minimum(x - x0, x1 - x), np.minimum(y - y0, y1 - y)) / 3, 0, 1)[..., None]
    cork = cork * (1 - old * np.array([0.13, 0.19, 0.28], np.float32))
    for _ in range(70):     # holes of old pins
        px, py = rng.uniform(90, S - 90, 2)
        cork *= 1 - 0.75 * np.exp(-((x[0] - px) / 2.4) ** 2)[None, :, None] * np.exp(-((y[:, 0] - py) / 2.4) ** 2)[:, None, None]
    b = framed(S, S, cork, 0.92 + 0.05 * grain, 66, rng)
    b.z += (2.2 * grain - 3.5 * pits) * (b.z < 1)

    s = Sheet(468, 344, (190, 206, 218), 1)
    s.box(0, 0, 468, 62, fill=(54, 84, 122))
    s.text(234, 32, "LOST", 46, "head", (236, 240, 240), "mm")
    s.box(28, 86, 176, 250, fill=(224, 228, 226), line=(90, 104, 118), t=2)
    s.box(60, 132, 128, 216, fill=(48, 86, 140), r=8)
    s.ring(130, 172, 22, 26, (48, 86, 140), 8)
    s.box(60, 132, 128, 142, fill=(30, 52, 88), r=4)
    y1 = s.text(196, 84, "Blue mug.\nChip on the rim.", 28, "bold", (34, 44, 62))
    s.text(196, y1 + 8, "Last seen in the kitchen on Tuesday. It was my father's. No questions asked.", 22, width=250)
    s.text(28, 292, "Reward: my dessert for a week. Bunk 14", 25, "pen", (30, 44, 130))
    b.put(s, P((35, 58), (147, 55), (148, 137), (38, 140)))

    s = Sheet(452, 624, (212, 220, 222), 2)
    s.text(226, 74, "WATER NOTICE", 44, "head", (40, 82, 128), "mm")
    s.line([(40, 96), (412, 96)], (40, 82, 128), 4)
    y1 = s.text(40, 116, "The main tank is being cleaned. Please fill your bottles before the times below.", 23, width=372)
    y1 = s.table(40, y1 + 16, [130, 121, 121], [("Deck", "Off", "On"), ("Kitchen", "06:00", "07:30"), ("Bunks", "09:00", "11:00"), ("Labs", "13:00", "16:30"), ("Hangar", "18:00", "19:00")], 22, 38, (40, 82, 128))
    y1 = s.text(40, y1 + 20, "If the water looks brown, let it run for a minute. If it still looks brown, call us.", 23, width=372)
    s.text(40, y1 + 12, "It is ALWAYS brown", 34, "marker", (172, 34, 30))
    s.box(0, 594, 452, 624, fill=(40, 82, 128))
    b.put(s, P((38, 158), (145, 155), (146, 306), (38, 308)))

    s = Sheet(560, 748, (216, 224, 206), 3)
    s.box(36, 34, 524, 98, fill=(44, 104, 70))
    s.text(280, 67, "NIGHT SHIFT ROTA", 46, "head", (236, 242, 232), "mm")
    y1 = s.table(36, 118, [98, 130, 130, 130], [("Night", "Airlock", "Pumps", "Desk"), ("Mon", "Okafor", "Lind", "Reyes"), ("Tue", "Lind", "Haas", "Okafor"), ("Wed", "Reyes", "Okafor", "Haas"), ("Thu", "Haas", "Reyes", "Lind"), ("Fri", "Okafor", "Lind", "Reyes"), ("Sat", "nobody?", "Haas", "Okafor")], 25, 44, (44, 104, 70))
    y1 = s.text(36, y1 + 18, "Never go down to the lower decks alone. Sign the book when you leave and when you come back.", 25, width=488)
    s.text(36, y1 + 8, "Haas didn't sign. Has anyone seen him?", 28, "hand", (28, 40, 128))
    for i, t in enumerate(("LAMP", "RADIO", "MASK")):
        cx = 118 + i * 162
        s.ring(cx, 646, 32, 32, (44, 104, 70), 5)
        s.line([(cx - 14, 646), (cx - 4, 658), (cx + 16, 632)], (44, 104, 70), 6)
        s.text(cx, 692, t, 22, "bold", (44, 104, 70), "mm")
    s.box(0, 720, 560, 748, fill=(44, 104, 70))
    b.put(s, P((155, 200), (290, 195), (290, 378), (158, 380)), crease=1)

    s = Sheet(586, 722, (222, 220, 206), 4)
    s.box(44, 44, 542, 678, line=(120, 116, 104), t=7)
    s.box(58, 58, 528, 664, line=(120, 116, 104), t=2)
    s.text(293, 122, "CERTIFICATE", 62, "head", (70, 64, 54), "mm")
    s.text(293, 176, "OF SAFETY", 34, "head", (70, 64, 54), "mm")
    s.text(293, 240, "This deck has worked", 30, anchor="mm")
    s.text(293, 322, "212", 104, "bold", (110, 102, 88), "mm")
    s.line([(190, 346), (400, 300)], (176, 30, 26), 9, 3)
    s.text(440, 306, "3", 92, "marker", (176, 30, 26), "mm")
    s.text(293, 412, "days without an accident.", 30, anchor="mm")
    s.text(293, 462, "Thank you for looking after each other.", 26, anchor="mm")
    s.line([(110, 574), (270, 574)], (60, 60, 60), 2)
    s.line([(320, 574), (480, 574)], (60, 60, 60), 2)
    s.text(190, 556, "M. Varga", 36, "hand", (26, 34, 110), "mm")
    s.text(400, 556, "T. Lind", 36, "hand", (26, 34, 110), "mm")
    s.text(190, 594, "Deck officer", 20, anchor="mm")
    s.text(400, 594, "Safety", 20, anchor="mm")
    b.put(s, P((285, 45), (425, 42), (425, 215), (285, 218)))

    s = Sheet(592, 736, (220, 216, 204), 5)
    s.box(26, 26, 566, 710, line=(150, 108, 88), t=26)
    s.text(296, 112, "MOVIE NIGHT", 70, "head", (120, 52, 36), "mm")
    s.text(296, 172, "Thursday, 20:00, canteen", 32, "bold", anchor="mm")
    s.box(166, 206, 426, 380, fill=(44, 40, 42), r=6)
    s.ring(296, 268, 40, 40, (212, 196, 150), 4, fill=(212, 196, 150))      # a moon over a house
    s.d.polygon([(q[0] * s.K, q[1] * s.K) for q in ((180, 372), (180, 330), (232, 296), (284, 330), (284, 344), (412, 352), (412, 372))], (16, 14, 18))
    s.box(222, 336, 240, 354, fill=(212, 170, 70))
    s.text(296, 420, "THE HOUSE ON THE RIDGE", 34, "head", (60, 46, 42), "mm")
    s.text(76, 452, "Bring your own chair and a blanket: the heating is off again after ten.\nPopcorn is real this time. We checked.", 26, width=440)
    s.text(76, 604, "can we PLEASE watch\nsomething happy", 34, "pen", (30, 44, 130), gap=1.05)
    b.put(s, P((316, 248), (455, 232), (466, 405), (328, 425)), curl=9)

    red, green, blue, yellow = (178, 30, 26), (24, 104, 62), (32, 52, 150), (206, 160, 30)
    for q, c in (((43, 65), blue), ((139, 64), yellow), ((95, 163), green), ((92, 299), green), ((163, 208), blue), ((282, 203), red),
                 ((293, 53), green), ((417, 51), green), ((387, 250), green), ((398, 407), red), ((222, 440), yellow), ((236, 447), red)):
        b.pin(q[0] * S / 490, q[1] * S / 490, c)
    return b.surface()


# --- the whiteboard ----------------------------------------------------------------------------------------------

def whiteboard():
    W, H = 4096, 2048
    rng = np.random.default_rng(21)
    k = W / 490.0
    P = lambda *q: [(x * k, y * k) for x, y in q]
    s = Sheet(W // 2, H // 2, (212, 214, 216), 21)       # drawn at 4096 through its double size
    black, blue, red, green = (34, 36, 44), (32, 58, 150), (176, 34, 32), (28, 112, 66)
    s.text(70, 58, "BEFORE THE NEXT SHIP LANDS", 54, "marker", blue)
    s.line([(70, 128), (840, 122)], blue, 5, 3)
    y = 150
    for done, t in ((1, "Pump 3 leaks again: new seal, then test it at half speed"), (1, "Count the spare lamps. Count them twice"), (0, "Door 7 opens by itself at night. WHY"), (0, "Ask the lab what they need so much power for"), (0, "Move the crates away from the fire exit"), (0, "Find out who draws on this board")):
        s.box(74, y + 12, 104, y + 42, line=black, t=4)
        if done:
            s.line([(78, y + 26), (90, y + 40), (116, y + 4)], green, 6, 1)
        s.text(126, y, t, 38, "hand", black)
        y += 60
    # a pump with its pipes
    s.ring(540, 730, 86, 86, blue, 6)
    for a in range(0, 360, 60):
        s.line([(540, 730), (540 + 68 * np.cos(np.radians(a + 12)), 730 + 68 * np.sin(np.radians(a + 12)))], blue, 6, 2)
    s.ring(540, 730, 16, 16, blue, 5)
    s.line([(340, 700), (456, 700)], black, 6, 2)
    s.line([(340, 760), (458, 760)], black, 6, 2)
    s.line([(620, 690), (760, 690), (760, 610)], black, 6, 2)
    s.line([(624, 752), (820, 752), (820, 610)], black, 6, 2)
    s.box(716, 540, 864, 612, line=black, t=6)
    s.text(790, 576, "TANK", 36, "marker", black, "mm")
    s.text(344, 640, "from well", 32, "pen", black)
    s.line([(360, 730), (426, 730)], red, 6, 1)
    s.line([(418, 716), (428, 730), (418, 744)], red, 6, 1)
    s.line([(716, 838), (632, 790)], red, 5, 3)
    s.line([(654, 788), (630, 789), (642, 810)], red, 5, 1)
    s.text(724, 818, "LEAKS", 40, "marker", red)
    s.text(724, 868, "4 l an hour", 32, "pen", red)
    # a graph of the power used
    s.line([(1010, 560), (1010, 860), (1450, 860)], black, 6, 2)
    s.line([(1010, 800), (1070, 790), (1130, 802), (1190, 780), (1250, 770), (1300, 720), (1350, 640), (1400, 520)], red, 7, 3)
    s.text(1024, 876, "Mon   Tue   Wed   Thu   Fri   Sat", 32, "pen", black)
    s.text(960, 500, "power", 34, "pen", black)
    s.text(1180, 560, "what is\nthis??", 40, "marker", red, gap=1.05)
    s.text(1160, 180, "Day crew 5\nNight crew 4\nMissing 1", 42, "hand", black)
    s.ring(1250, 312, 134, 34, red, 5)
    color = np.asarray(s.im, np.float32) / 255.0
    # writing that was wiped off, and the film it leaves
    ghost = Sheet(W // 2, H // 2, (255, 255, 255), 22)
    for x, y, t in ((900, 380, "14 + 9 = 23 crates"), (120, 560, "DO NOT WIPE"), (980, 60, "ask Haas"), (820, 905, "pressure 0.8 / 0.7 / 0.4")):
        ghost.text(x, y, t, 60, "marker", (90, 96, 120))
    g = 1.0 - np.asarray(ghost.im.convert("L"), np.float32) / 255.0
    smear = ndi.uniform_filter1d(ndi.gaussian_filter(g, 5), 170, axis=1)
    film = np.clip(noise(H, W, 700, rng, 4) + 0.25, 0, 1)
    swipe = np.asarray(Image.fromarray(rng.random((H // 6, 9)).astype(np.float32)).resize((W, H), Image.BICUBIC)) - 0.5
    color *= (1 - 0.13 * ndi.gaussian_filter(g, 2) - 0.12 * smear - 0.05 * film - 0.035 * swipe * film)[..., None] * np.array([1, 1, 0.995], np.float32)
    b = framed(H, W, color, 0.20 + 0.25 * film + 0.06 * swipe, 0.012 * W, rng, (178, 182, 186), 0.85, 30.0)

    f = Sheet(952, 960, (224, 224, 218), 23)        # the plan at the top right
    f.text(476, 62, "LOWER DECKS, LEVEL 2", 50, "head", (52, 56, 66), "mm")
    ink = (70, 84, 116)
    for x0, y0, x1, y1, t in ((90, 140, 330, 330, "PUMPS"), (330, 180, 560, 290, ""), (560, 120, 860, 400, "STORE"), (420, 290, 500, 560, ""), (120, 420, 420, 640, "OLD LAB"), (500, 480, 850, 700, "POWER"), (420, 560, 500, 800, ""), (300, 740, 640, 880, "LIFT")):
        f.box(x0, y0, x1, y1, line=ink, t=5)
        f.text((x0 + x1) / 2, (y0 + y1) / 2, t, 34, "head", ink, "mm")
    f.line([(150, 450), (390, 610)], red, 9, 4)
    f.line([(390, 450), (150, 610)], red, 9, 4)
    f.text(130, 655, "closed since March", 36, "pen", red)
    f.text(66, 912, "Sheet 4 of 9", 26, "mono", ink)
    b.put(f, P((367, 9), (480, 9), (480, 121), (367, 121)), crease=2, curl=8)

    f = Sheet(356, 498, (226, 218, 196), 24)
    f.box(0, 0, 356, 96, fill=(168, 38, 32))
    f.text(178, 58, "WASH YOUR HANDS", 42, "head", (240, 234, 220), "mm")
    f.d.ellipse([120 * 2, 170 * 2, 236 * 2, 300 * 2], (64, 112, 164))
    f.d.polygon([(178 * 2, 112 * 2), (128 * 2, 206 * 2), (228 * 2, 206 * 2)], (64, 112, 164))
    f.text(178, 336, "The red dust is not food.", 28, "bold", anchor="mm")
    f.text(178, 372, "20 seconds, with soap,\nevery single time.", 26, anchor="ma")
    f.bars(120, 450, 236, 480)
    b.put(f, P((34, 175), (77, 173), (78, 231), (35, 232)))

    note = (228, 208, 104)
    f = Sheet(332, 280, note, 25)
    f.text(28, 26, "Lunch at 12?\nCanteen, back\ntable", 50, "pen", (36, 48, 120), gap=1.08)
    b.put(f, P((370, 147), (408, 138), (414, 170), (377, 178)), curl=16)
    f = Sheet(320, 380, (222, 222, 214), 26)
    f.text(160, 54, "PHONE LIST", 42, "head", anchor="mm")
    f.table(22, 78, [180, 96], [("Who", "Ext."), ("Front desk", "100"), ("Doctor", "117"), ("Hangar", "204"), ("Pumps", "230"), ("Lights", "231"), ("Labs", "none")], 25, 38)
    b.put(f, P((437, 129), (475, 129), (475, 173), (437, 173)))
    f = Sheet(424, 320, (224, 222, 212), 27)
    f.text(24, 20, "Parts to order", 40, "head")
    f.text(24, 72, "2 seals, 40 mm\n1 door motor\n6 lamps\n12 lamps", 34, "hand", (30, 40, 110), gap=1.2)
    f.bars(290, 90, 396, 190)
    f.line([(24, 212), (130, 204)], (30, 40, 110), 4, 2)
    b.put(f, P((406, 185), (457, 192), (451, 229), (401, 222)))
    for q, c in (((372, 15), (178, 30, 26)), ((474, 15), (32, 52, 150)), ((55, 176), (24, 104, 62)), ((456, 131.5), (206, 160, 30)), ((450, 195), (178, 30, 26))):
        b.pin(q[0] * k, q[1] * k, c, 15)
    return b.surface()


# --- the wall calendar -------------------------------------------------------------------------------------------

def calendar():
    S = 2048
    s = Sheet(S, S, (222, 220, 208), 31)
    navy, ink, pen, red = (34, 40, 62), (60, 62, 72), (30, 44, 130), (176, 32, 28)
    s.box(0, 0, S, 118, fill=navy)
    for x in range(64, S, 96):      # the wire it hangs on
        s.ring(x, 84, 13, 13, (16, 18, 26), 3, fill=(16, 18, 26))
        s.line([(x, 8), (x, 80)], (168, 172, 176), 9)
    s.text(70, 128, "NOVEMBER", 112, "head", navy)
    s.text(S - 70, 128, "2145", 112, "head", (150, 48, 40), "ra")
    x0, y0, cw, ch = 56, 340, 276.5, 322
    s.box(x0, 268, x0 + 7 * cw, 336, fill=navy)
    for i, d in enumerate(("MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN")):
        s.text(x0 + (i + 0.5) * cw, 302, d, 46, "head", (232, 232, 224), "mm")
    # 1 November 2145 is a Monday
    notes = {2: "pump test", 4: "movie\nnight", 6: "laundry", 9: "call home", 11: "movie\nnight", 12: "no water\n9 to 11", 18: "movie\nnight", 20: "Lind's\nbirthday", 24: "dentist :(", 26: "lamps\narrive?", 30: "HOME!!"}
    for r in range(5):
        for c in range(7):
            n, x, y = r * 7 + c + 1, x0 + c * cw, y0 + r * ch
            if n > 30:
                continue
            s.box(x, y, x + cw, y + ch, line=(150, 150, 146), t=3, fill=(212, 210, 200) if c > 4 else None)
            s.text(x + 18, y + 8, str(n), 66, "bold", (150, 48, 40) if c == 6 else ink)
            if n in notes:
                s.text(x + 30, y + 112, notes[n], 58, "pen", red if n == 30 else pen, gap=0.98)
            if n < 15:
                s.line([(x + 34, y + 40), (x + cw - 34, y + ch - 36)], (64, 66, 80), 8, 5)
    s.ring(x0 + 0.5 * cw, y0 + 2.6 * ch, 130, 112, red, 9)
    s.text(x0 + 46, y0 + 2 * ch + 140, "new\nmarines", 46, "marker", red, gap=1.0)
    y = y0 + 4 * ch + 40
    s.text(x0 + 2 * cw + 40, y, "Things you can still look forward to:", 44, "bold", navy)
    s.text(x0 + 2 * cw + 40, y + 62, "The sun rises at 06:14, sets at 18:52. The canteen has fruit on Fridays. The next ship home leaves on the 30th.", 42, width=5 * cw - 90)
    s.text(S - 70, S - 46, "Printed on recycled paper. Everything here is recycled.", 28, "text", (120, 120, 116), "rm")
    c, z = s.finish(0.05, 1)
    y = np.mgrid[0:S, 0:S][0].astype(np.float32)
    z = z * 2 + 5.0 * np.exp(-((y - 122) / 14.0) ** 2)
    rough = 0.62 + 0.10 * noise(S, S, 200, s.rng, 4)
    return Surface(c, z, rough, np.zeros((S, S), np.float32))


# --- desk papers: four pages in one picture, each lies on a desk by itself ----------------------------------------------

BODY = ("Pump 3 lost pressure twice this week, both times shortly after midnight. The seals were new. We found nothing in the pipe, but the water tasted of iron for an hour.",
        "The night crew reports knocking in the wall behind the store. It stops when somebody answers. Please do not answer it.",
        "Dust in the air is back to normal after the filters were changed. Two of the old filters were torn from the inside.",
        "We ask for four more lamps for the lower corridor and for a second person on every walk down there.",
        "The samples were moved to the cold room at 14:20. All twelve boxes were counted, signed for and locked in. In the morning there were eleven.",
        "Sleep is the main complaint. Nine out of ten people describe the same dream. The doctor would like to see everyone before Friday.")
AGED = (206, 200, 180)
INK = (52, 50, 50)


def bars_chart(s, x, y, rows, width, colors, size=22):
    for i, (label, *vals) in enumerate(rows):
        top = y + i * (len(vals) * 17 + 16)
        s.text(x + 74, top + len(vals) * 8, label, size, "text", INK, "rm")
        for j, v in enumerate(vals):
            s.box(x + 84, top + j * 17, x + 84 + v * width, top + j * 17 + 15, fill=colors[j])
    s.line([(x + 84, y - 12), (x + 84, y + len(rows) * (len(rows[0]) * 17)), (x + 84 + width, y + len(rows) * (len(rows[0]) * 17))], INK, 2)


def page(kind, seed):
    N = 1024
    s = Sheet(N, N, AGED, seed)
    T = lambda x, y, i, w, size=25: s.text(x, y, BODY[i], size, ink=INK, width=w)
    if kind == "report":
        s.box(590, 40, 964, 92, fill=(74, 104, 134))
        s.text(777, 67, "WEEKLY REPORT 46", 36, "head", (226, 226, 214), "mm")
        s.text(64, 60, "Water and air", 54, "head", INK)
        y = T(64, 140, 0, 900)
        y = T(64, y + 16, 1, 900)
        y = T(64, y + 16, 2, 900)
        s.box(64, 560, 480, 960, fill=(38, 62, 92))
        for i in range(9):      # a cave the survey found, as lines of height
            pts = [(272 + (180 - i * 19) * np.cos(a) * (1 + 0.16 * np.sin(3 * a + i * 0.35)), 760 + (170 - i * 18) * np.sin(a) * (1 + 0.14 * np.cos(2 * a - i * 0.4))) for a in np.linspace(0, 2 * np.pi, 90)]
            s.line(pts, (96 + i * 13, 146 + i * 9, 186 + i * 6), 3)
        s.text(80, 928, "Cave below the pumps, 60 m wide", 21, "mono", (206, 220, 228))
        s.table(520, 566, [220, 110, 110], [("Reading", "Mon", "Fri"), ("Pressure", "0.81", "0.44"), ("Iron", "0.2", "3.9"), ("Dust", "12", "11"), ("Noise", "31", "78"), ("Lamps", "40", "28")], 25, 46)
        T(520, 860, 3, 440, 24)
    elif kind == "samples":
        s.box(610, 36, 964, 88, fill=(178, 134, 62))
        s.text(787, 63, "SAMPLE SHEET", 36, "head", (44, 38, 26), "mm")
        s.box(64, 110, 270, 410, line=INK, t=8)
        s.text(167, 140, "KEEP\nCOLD\nKEEP\nCLOSED", 46, "head", INK, "ma", gap=1.3)
        s.box(420, 110, 650, 430, fill=(142, 122, 108))
        s.d.polygon([(q[0] * 2, q[1] * 2) for q in ((520, 140), (580, 180), (590, 270), (552, 400), (510, 390), (478, 280), (486, 180))], (92, 62, 46))
        s.line([(528, 170), (546, 250), (532, 370)], (60, 38, 30), 4, 4)
        s.box(690, 110, 964, 430, fill=(36, 94, 72))
        for r in range(6):
            s.ring(827, 270, 22 + r * 19, 22 + r * 19, (90 + r * 6, 178 - r * 10, 140 - r * 6), 3)
        s.ring(850, 250, 12, 12, (226, 240, 220), 3, fill=(226, 240, 220))
        s.text(420, 440, "Box 12, stone", 24, "mono", INK)
        s.text(690, 440, "Under the lens", 24, "mono", INK)
        s.bars(84, 460, 250, 930, INK, along=False)
        y = T(320, 510, 4, 300, 25)
        T(320, y + 20, 2, 300, 25)
        y = T(670, 510, 5, 294, 25)
        s.text(670, y + 20, "Who has\nthe 12th box?", 50, "pen", (30, 44, 130), gap=1.05)
    elif kind in ("yellow", "red", "blue", "green"):
        tab = {"yellow": (186, 152, 34), "red": (142, 34, 28), "blue": (36, 52, 122), "green": (30, 98, 82)}[kind]
        s.box(0, 8, 104, N - 8, fill=tab, r=40)
        s.box(0, 60, 60, N - 8, fill=tab)
        name = {"yellow": "FOOD AND STORES", "red": "INCIDENTS", "blue": "CREW FILES", "green": "POWER AND LIGHT"}[kind]
        im = Image.new("L", (560 * 2, 80 * 2), 0)
        ImageDraw.Draw(im).text((560, 80), name, fill=255, font=s.font("head", 58), anchor="mm")
        im = im.rotate(90, expand=True)
        s.im.paste((228, 222, 204), (14 * 2, 60 * 2), im)
        s.box(20, 690, 84, 980, fill=(218, 212, 194))
        s.bars(28, 700, 76, 970, INK, along=False)
        if kind == "yellow":
            s.text(150, 40, "What is left in the store", 48, "head", INK)
            bars_chart(s, 150, 130, [("Rice", 0.35), ("Beans", 0.18), ("Fruit", 0.52), ("Coffee", 0.82), ("Soup", 0.97)], 420, [(74, 80, 132)])
            s.ring(840, 170, 92, 92, (132, 92, 60), 8, fill=(172, 124, 84))
            s.ring(818, 150, 16, 12, (116, 74, 50), 5, fill=(116, 74, 50))
            s.ring(866, 194, 20, 13, (116, 74, 50), 5, fill=(116, 74, 50))
            s.text(840, 286, "Bread, day 1", 24, "mono", INK, "mm")
            y = s.table(150, 400, [260, 160, 160, 220], [("Item", "Boxes", "Days", "Order"), ("Rice", "14", "31", "yes"), ("Beans", "7", "16", "yes"), ("Fruit", "21", "24", "no"), ("Coffee", "33", "9", "YES!")], 27, 48)
            y = s.text(150, y + 30, "Somebody takes food at night. We do not mind, but please write it down, so that we know how much to order. Six tins of soup went missing on Sunday, and the lock was not broken.", 27, ink=INK, width=810)
            s.text(150, y + 20, "it wasn't me", 44, "hand", (30, 44, 130))
            s.bars(700, 900, 960, 960, INK)
        elif kind == "red":
            s.text(964, 40, "INCIDENTS PER MONTH", 48, "head", INK, "ra")
            s.box(150, 116, 964, 540, fill=(192, 188, 176))
            bars_chart(s, 180, 146, [("June", 0.10, 0.12), ("July", 0.18, 0.10), ("Aug", 0.22, 0.30), ("Sept", 0.46, 0.55), ("Oct", 0.88, 0.97)], 640, [(84, 132, 92), (150, 44, 32)])
            s.box(690, 160, 716, 180, fill=(84, 132, 92))
            s.text(726, 170, "day", 25, anchor="lm", ink=INK)
            s.box(800, 160, 826, 180, fill=(150, 44, 32))
            s.text(836, 170, "night", 25, anchor="lm", ink=INK)
            y = T(150, 576, 1, 480, 26)
            T(150, y + 16, 3, 480, 26)
            s.box(690, 580, 964, 960, line=INK, t=9)
            s.text(827, 610, "SEEN\nSOMETHING?\nTELL US.\nDO NOT\nFOLLOW IT.", 50, "head", (142, 34, 28), "ma", gap=1.3)
        elif kind == "blue":
            s.text(150, 40, "Crew, deck 4", 52, "head", INK)
            y = s.table(150, 120, [210, 180, 200, 220], [("Name", "Work", "Bunk", "Seen by"), ("Okafor", "airlock", "11", "doctor"), ("Lind", "pumps", "12", "doctor"), ("Reyes", "desk", "9", "doctor"), ("Haas", "pumps", "14", "nobody"), ("Varga", "officer", "2", "doctor")], 28, 52)
            y = T(150, y + 34, 5, 390, 27)
            T(574, 466, 4, 390, 27)
            s.text(150, 860, "Haas: bed not slept in since Tuesday", 40, "hand", (30, 44, 130))
        else:
            s.text(150, 40, "Where the power goes", 52, "head", INK)
            bars_chart(s, 170, 140, [("Air", 0.42, 0.44), ("Heat", 0.36, 0.30), ("Light", 0.22, 0.12), ("Labs", 0.30, 0.98)], 520, [(120, 140, 126), (30, 98, 82)])
            s.text(720, 170, "last year", 28, ink=(96, 116, 102))
            s.text(720, 206, "this year", 28, "bold", (30, 98, 82))
            y = s.text(150, 440, "The labs now use more than all other decks together. Nobody has told us what for. When we switched them off for the test, the lights in the corridor stayed on for eleven minutes.", 28, ink=INK, width=520)
            T(150, y + 24, 3, 520, 28)
            s.box(720, 440, 964, 960, line=INK, t=7)
            for i in range(6):
                s.box(742, 466 + i * 82, 942, 526 + i * 82, fill=(178, 174, 158), line=INK, t=2)
                s.text(758, 496 + i * 82, "Fuse %d" % (i + 1), 28, "mono", INK, "lm")
                s.text(930, 496 + i * 82, "ok" if i != 3 else "HOT", 28, "bold", INK if i != 3 else (150, 40, 30), "rm")
    elif kind == "memo":
        s.text(64, 50, "To everyone on deck 4", 52, "head", INK)
        y = T(64, 132, 0, 896, 28)
        y = T(64, y + 18, 3, 896, 28)
        y = s.table(64, y + 34, [240, 214, 214, 228], [("Door", "Opens", "Shuts", "Key"), ("Store", "07:00", "19:00", "desk"), ("Pumps", "08:00", "16:00", "Lind"), ("Old lab", "never", "always", "lost"), ("Lift", "06:00", "22:00", "desk")], 28, 52)
        T(64, y + 34, 1, 896, 28)
    else:       # forms
        s.box(610, 40, 964, 98, fill=INK)
        s.text(787, 70, "FORM 22", 40, "head", AGED, "mm")
        s.box(64, 110, 270, 480, line=INK, t=7)
        s.text(167, 140, "FILL IN\nBEFORE\nYOU GO\nDOWN", 46, "head", INK, "ma", gap=1.35)
        for i, (a, v) in enumerate((("Name", "R. Haas"), ("Time down", "23:40"), ("Lamp no.", "17"), ("With", "alone"), ("Time back", ""))):
            s.text(320, 146 + i * 70, a, 29, ink=INK)
            s.line([(480, 182 + i * 70), (964, 182 + i * 70)], INK, 2)
            s.text(500, 134 + i * 70, v, 46, "hand", (30, 44, 130))
        y = T(64, 540, 1, 420, 27)
        T(64, y + 18, 2, 420, 27)
        T(536, 540, 4, 428, 27)
    return s.finish(0.09, 1)


def pages(kinds, seed):
    """four pages, side by side: left top, right top, left bottom, right bottom"""
    parts = [page(k, seed + i) for i, k in enumerate(kinds)]
    join = lambda i: np.concatenate([np.concatenate([parts[0][i], parts[1][i]], 1), np.concatenate([parts[2][i], parts[3][i]], 1)], 0)
    c, z = join(0), join(1)
    return Surface(c, z * 2.0, np.full(z.shape, 0.74, np.float32) + 0.04 * z, np.zeros_like(z))


def letter():
    s = Sheet(1024, 1024, (204, 204, 202), 51)
    ink = (54, 54, 60)
    s.text(150, 120, "14 November 2145", 24, "mono", ink)
    s.text(150, 176, "Dear Anna,", 30, "text", ink)
    y = s.text(150, 224, "Thank you for the photos. I put the one with the dog above my bunk. Everybody here wants to know her name.", 27, ink=ink, width=724)
    y = s.text(150, y + 16, "Work is fine. We are short of people, so the shifts are long, and the lamps in the lower corridor keep going out. Some of the others say they hear voices down there. I tell them it is the pumps. It is a large, old place, and it makes noises like any other house.", 27, ink=ink, width=724)
    y = s.text(150, y + 16, "They finally let me book the ship on the 30th. Two more weeks. Keep some of the good coffee for me, and do not start the cake without me.", 27, ink=ink, width=724)
    y = s.text(150, y + 16, "If this letter is late, do not worry. The post here is slow, and lately they read everything first.", 27, ink=ink, width=724)
    s.text(150, y + 30, "All my love,", 27, ink=ink)
    s.text(170, y + 62, "Robert", 78, "hand", (28, 36, 104))
    c, z = s.finish(0.05, 2)
    return Surface(c, z * 2.0, np.full(z.shape, 0.76, np.float32), np.zeros_like(z))


# texture set of d3r.py: how it is made, whether it has its own normal map
PAPERS = {
    "d3r/textures/object/noteboard": (noteboard, True),
    "d3r/textures/object/whiteboard": (whiteboard, True),
    "d3r/textures/object/calendar1": (calendar, True),
    "d3r/textures/object/paperdec1": (lambda: pages(("report", "samples", "yellow", "red"), 41), False),
    "d3r/textures/object/paperdec2": (lambda: pages(("memo", "form", "blue", "green"), 45), False),
    "d3r/models/mapobjects/filler/paper1": (letter, True),
}
SAME = {"d3r/textures/object/paperdec2": ("d3r/textures/object/paperdec2_2",)}     # d3r.py's second set, for the crumpled one
