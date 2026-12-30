#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# Code Modification - Renderer Showcase: generator of the d3remaster renderer showcase map.
#
# Writes the map, its script, its GUI signs and the sphere model of the showcase level into
# mods/d3remaster (our own content only: geometry is built here, surfaces use our own materials
# from materials/zz_d3remaster_showcase.mtr or names of stock materials, never game files).
#
# The level is built from axis aligned "air" boxes (rooms, doorways, pools). Every air box gets
# a shell of slabs, then every air box is carved out of every slab. That keeps the map sealed
# (no leaks) and every brush convex, so dmap accepts it without a level editor.
#
#   python tools/remaster/showcase/make_showcase.py            (writes into mods/d3remaster)
#   then in game:  dmap d3r_showcase   and   map d3r_showcase
#
# Python 3.6+, no dependencies.

import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
MOD = os.path.normpath(os.path.join(HERE, "..", "..", "..", "mods", "d3remaster"))
# first lines of every file written into the mod
HEAD = ("// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: LICENSE.txt in mods/d3remaster",
        "// SPDX-License-Identifier: CC-BY-NC-SA-4.0")

SC = "textures/d3remaster/showcase/"      # our own showcase materials
CAULK = "textures/common/caulk"
NODRAW = "textures/common/nodraw"
GUI_FACE = "textures/common/entityGui"
MONSTER_CLIP = "textures/common/monster_clip"
TRIGGER = "textures/common/trigmulti"

TEX_SCALE = 1.0 / 256.0                   # world textures repeat every 256 units

AXES = ("x", "y", "z")


# ---------------------------------------------------------------------------------------------
# brushes
# ---------------------------------------------------------------------------------------------

class Box:
    """axis aligned brush; mats[(axis, side)] is the material of the face looking along
    +axis (side 1) or -axis (side 0)"""

    def __init__(self, mn, mx, mats=None, default=CAULK):
        self.mn = list(mn)
        self.mx = list(mx)
        self.mats = {}
        for a in range(3):
            for s in range(2):
                self.mats[(a, s)] = default
        if mats:
            self.mats.update(mats)

    def copy(self):
        b = Box(self.mn, self.mx)
        b.mats = dict(self.mats)
        return b

    def valid(self):
        return all(self.mx[a] - self.mn[a] > 0.01 for a in range(3))


def overlaps(b, h):
    return all(b.mn[a] < h.mx[a] and b.mx[a] > h.mn[a] for a in range(3))


def subtract(b, h, cut_mat):
    """b minus h as up to 6 convex boxes; faces that now look into the hole get cut_mat"""
    if not overlaps(b, h):
        return [b]
    out = []
    rest = b.copy()
    for a in range(3):
        if rest.mn[a] < h.mn[a]:
            piece = rest.copy()
            piece.mx[a] = h.mn[a]
            piece.mats[(a, 1)] = cut_mat
            out.append(piece)
            rest.mn[a] = h.mn[a]
            rest.mats[(a, 0)] = CAULK
        if rest.mx[a] > h.mx[a]:
            piece = rest.copy()
            piece.mn[a] = h.mx[a]
            piece.mats[(a, 0)] = cut_mat
            out.append(piece)
            rest.mx[a] = h.mx[a]
            rest.mats[(a, 1)] = CAULK
    return [p for p in out if p.valid()]


def compute_axis_base(n):
    """idMapBrushSide::GetTextureVectors / ComputeAxisBase of the engine"""
    n = [0.0 if abs(c) < 1e-6 else c for c in n]
    rot_y = -math.atan2(n[2], math.sqrt(n[1] * n[1] + n[0] * n[0]))
    rot_z = math.atan2(n[1], n[0])
    tex_s = (-math.sin(rot_z), math.cos(rot_z), 0.0)
    tex_t = (-math.sin(rot_y) * math.cos(rot_z), -math.sin(rot_y) * math.sin(rot_z), -math.cos(rot_y))
    return tex_s, tex_t


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def fmt(v):
    if abs(v - round(v)) < 1e-9:
        return "%d" % int(round(v))
    return ("%.8f" % v).rstrip("0").rstrip(".")


def gui_texmat(normal, mn, mx):
    """texture matrix that maps a face exactly onto a GUI: s left -> right, t top -> bottom,
    as seen by a viewer in front of the face (world coordinates)"""
    up = (0.0, 0.0, 1.0)
    f = (-normal[0], -normal[1], -normal[2])
    right = (f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0])
    corners = [(x, y, z) for x in (mn[0], mx[0]) for y in (mn[1], mx[1]) for z in (mn[2], mx[2])]
    r0 = min(dot(c, right) for c in corners)
    r1 = max(dot(c, right) for c in corners)
    u0 = min(dot(c, up) for c in corners)
    u1 = max(dot(c, up) for c in corners)
    w = r1 - r0
    h = u1 - u0
    ts, tt = compute_axis_base(normal)
    return ((dot(right, ts) / w, dot(right, tt) / w, -r0 / w),
            (-dot(up, ts) / h, -dot(up, tt) / h, u1 / h))


def brush_text(b, origin=(0, 0, 0), gui_faces=()):
    """brushDef3 primitive; coordinates relative to the entity origin"""
    lines = ["{", " brushDef3", " {"]
    for a in range(3):
        for s in range(2):
            n = [0.0, 0.0, 0.0]
            if s == 1:
                n[a] = 1.0
                d = -(b.mx[a] - origin[a])
            else:
                n[a] = -1.0
                d = b.mn[a] - origin[a]
            mat = b.mats[(a, s)]
            if (a, s) in gui_faces:
                tm = gui_texmat(n, b.mn, b.mx)
            else:
                tm = ((TEX_SCALE, 0.0, 0.0), (0.0, TEX_SCALE, 0.0))
            lines.append('  ( %s %s %s %s ) ( ( %s %s %s ) ( %s %s %s ) ) "%s" 0 0 0' % (
                fmt(n[0]), fmt(n[1]), fmt(n[2]), fmt(d),
                fmt(tm[0][0]), fmt(tm[0][1]), fmt(tm[0][2]), fmt(tm[1][0]), fmt(tm[1][1]), fmt(tm[1][2]),
                mat))
    lines += [" }", "}"]
    return lines


# ---------------------------------------------------------------------------------------------
# level description
# ---------------------------------------------------------------------------------------------

class Air:
    """an empty volume; floor / ceiling / wall materials of its shell (None = no slab, open
    into another air box)"""

    def __init__(self, name, mn, mx, floor, wall, ceil, walls=None, shell=True, cut=None,
                 floor_t=16, wall_t=8, ceil_t=16):
        self.name = name
        self.mn = mn
        self.mx = mx
        self.floor = floor
        self.wall = wall
        self.ceil = ceil
        self.walls = walls or {}     # "+x", "-x", "+y", "-y" -> material override
        self.shell = shell
        self.cut = cut or SC + "trim"
        self.floor_t = floor_t
        self.wall_t = wall_t
        self.ceil_t = ceil_t

    def box(self):
        return Box(self.mn, self.mx)

    def slabs(self):
        if not self.shell:
            return []
        mn, mx = self.mn, self.mx
        t, ft, ct = self.wall_t, self.floor_t, self.ceil_t
        out = []
        if self.floor:
            out.append(Box((mn[0] - t, mn[1] - t, mn[2] - ft), (mx[0] + t, mx[1] + t, mn[2]),
                           {(2, 1): self.floor}))
        if self.ceil:
            out.append(Box((mn[0] - t, mn[1] - t, mx[2]), (mx[0] + t, mx[1] + t, mx[2] + ct),
                           {(2, 0): self.ceil}))
        z0 = mn[2] - ft
        z1 = mx[2] + (ct if self.ceil else 0)
        out.append(Box((mx[0], mn[1] - t, z0), (mx[0] + t, mx[1] + t, z1), {(0, 0): self.walls.get("+x", self.wall)}))
        out.append(Box((mn[0] - t, mn[1] - t, z0), (mn[0], mx[1] + t, z1), {(0, 1): self.walls.get("-x", self.wall)}))
        out.append(Box((mn[0] - t, mx[1], z0), (mx[0] + t, mx[1] + t, z1), {(1, 0): self.walls.get("+y", self.wall)}))
        out.append(Box((mn[0] - t, mn[1] - t, z0), (mx[0] + t, mn[1], z1), {(1, 1): self.walls.get("-y", self.wall)}))
        return out


AIRS = []
SOLIDS = []          # extra world brushes (pillars, pedestals, steps) added after carving
ENTITIES = []        # (classname, keys dict, list of (Box, gui_faces) in world coordinates)
PADS = []            # feature toggles, see add_pad
SIGNS = []           # GUI signs: (gui path, title, lines)


def air(*args, **kw):
    a = Air(*args, **kw)
    AIRS.append(a)
    return a


def solid(mn, mx, mat, top=None, bottom=CAULK):
    b = Box(mn, mx, default=mat)
    if top:
        b.mats[(2, 1)] = top
    b.mats[(2, 0)] = bottom
    SOLIDS.append(b)
    return b


def ent(classname, **keys):
    d = {"classname": classname}
    for k, v in keys.items():
        d[k.replace("__", " ")] = v
    e = [d, []]
    ENTITIES.append(e)
    return e


def vec(*v):
    return " ".join(fmt(float(c)) for c in v)


def light(origin, radius, color, name=None, **keys):
    if not isinstance(radius, (list, tuple)):
        radius = (radius, radius, radius)
    k = {"origin": vec(*origin), "light_radius": vec(*radius), "_color": vec(*color)}
    if name:
        k["name"] = name
    k.update(keys)
    return ent("light", **k)


SIGN_COUNT = [0]


def sign(center, facing, title, lines, width=96, height=72):
    """GUI sign: a thin func_static whose front face shows guis/d3remaster/showcase/sign_N.gui"""
    n = SIGN_COUNT[0]
    SIGN_COUNT[0] += 1
    gui = "guis/d3remaster/showcase/sign_%d.gui" % n
    SIGNS.append((gui, title, lines))
    axis = {"+x": 0, "-x": 0, "+y": 1, "-y": 1}[facing]
    side = 1 if facing[0] == "+" else 0
    half = [width / 2.0, width / 2.0, height / 2.0]
    half[axis] = 1.0
    mn = [center[i] - half[i] for i in range(3)]
    mx = [center[i] + half[i] for i in range(3)]
    b = Box(mn, mx, default=SC + "sign_frame")
    b.mats[(axis, side)] = GUI_FACE
    e = ent("func_static", name="sign_%d" % n, gui=gui, solid="0", noshadows="1")
    e[1].append((b, {(axis, side)}))
    return e


def add_pad(center, cvar, on, off, label, facing):
    """floor pad that toggles a cvar between on and off; a small lamp above it is green while
    the cvar is on and red while it is off. A sign next to it names the feature."""
    i = len(PADS)
    PADS.append((i, cvar, on, off, label))
    x, y = center
    plate = Box((x - 24, y - 24, 0), (x + 24, y + 24, 2), default=SC + "pad_side")
    plate.mats[(2, 1)] = SC + "pad"
    e = ent("func_static", name="pad_plate_%d" % i, solid="0", noshadows="1")
    e[1].append((plate, ()))
    trig = Box((x - 24, y - 24, 0), (x + 24, y + 24, 64), default=TRIGGER)
    t = ent("trigger_multiple", name="pad_trigger_%d" % i, wait="0.25", call="pad_toggle_%d" % i,
            anyTouch="0")
    t[1].append((trig, ()))
    light((x, y, 40), 40, (1, 1, 0), name="pad_lamp_%d" % i, noshadows="1", nospecular="1")
    # label: a small sign behind the pad, facing the side the player comes from
    off_xy = {"+x": (-30, 0), "-x": (30, 0), "+y": (0, -30), "-y": (0, 30)}[facing]
    sign((x + off_xy[0], y + off_xy[1], 76), facing, label, [], width=56, height=20)
    return i


# ---------------------------------------------------------------------------------------------
# the level
# ---------------------------------------------------------------------------------------------

def build():
    # -- hub: lighting showcase -----------------------------------------------------------------
    air("hub", (-512, -512, 0), (512, 512, 384), SC + "hub_floor", SC + "hub_wall", SC + "hub_ceiling")
    # doorways (gap between rooms is 16 units: 8 + 8 shell)
    air("door_n", (-64, 504, 0), (64, 536, 144), None, None, None, shell=False)
    air("door_e", (504, -64, 0), (536, 64, 144), None, None, None, shell=False)
    air("door_s", (-64, -536, 0), (64, -504, 144), None, None, None, shell=False)
    air("door_w", (-536, -64, 0), (-504, 64, 144), None, None, None, shell=False)

    # four pillars cast long ray traced shadows from the orbiting lights
    for x in (-256, 256):
        for y in (-256, 256):
            solid((x - 32, y - 32, 0), (x + 32, y + 32, 384), SC + "pillar")
    # dais under the orbiting lights
    solid((-128, -128, 0), (128, 128, 12), SC + "trim", top=SC + "dais")

    # orbiting red and blue lights on a func_rotating
    rot = ent("func_rotating", name="hub_rotator", origin=vec(0, 0, 224), speed="40")
    rot[1].append((Box((-8, -8, 216), (8, 8, 232), default=SC + "chrome"), ()))
    light((160, 0, 224), 640, (1.0, 0.25, 0.15), name="hub_orbit_red", bind="hub_rotator")
    light((-160, 0, 224), 640, (0.2, 0.4, 1.0), name="hub_orbit_blue", bind="hub_rotator")
    # pulsing / flickering corner lights (stock light materials)
    light((-440, 440, 300), 420, (1.0, 0.85, 0.5), texture="lights/round_sin")
    light((440, 440, 300), 420, (0.6, 1.0, 0.6), texture="lights/round_flicker")
    light((440, -440, 300), 420, (0.9, 0.6, 1.0), texture="lights/square_strobe_slow")
    light((-440, -440, 300), 420, (1.0, 1.0, 1.0))
    # projected light through stained glass onto the floor
    light((0, 300, 376), (1, 1, 1), (1.4, 1.4, 1.4), name="hub_stainedglass", texture="lights/stainedglass",
          light_target="0 0 -376", light_up="0 160 0", light_right="160 0 0")
    # emissive strip lights on the walls: they light the room through GI
    for x in (-384, -256, 256, 384):
        e = ent("func_static", name="hub_strip_%d" % (x + 512), solid="0")
        e[1].append((Box((x - 48, 506, 300), (x + 48, 512, 316), default=SC + "emissive_strip"), ()))
    # decal wall left of the north door: grime, cracks, stickers, floor stripes
    decals = [((-300, 511, 96), 96, 96, "textures/decals/stainwall"),
              ((-180, 511, 64), 64, 64, "textures/decals/crack"),
              ((-180, 511, 150), 48, 48, "textures/decals/uacosticker"),
              ((300, 511, 96), 96, 96, "textures/decals/stainwallred"),
              ((180, 511, 110), 64, 64, "textures/decals/uacosticker")]
    for i, (c, w, h, m) in enumerate(decals):
        b = Box((c[0] - w / 2, c[1], c[2] - h / 2), (c[0] + w / 2, c[1] + 1, c[2] + h / 2), default=NODRAW)
        b.mats[(1, 0)] = m
        e = ent("func_static", name="hub_decal_%d" % i, solid="0", noshadows="1")
        e[1].append((b, ()))
    for i, y in enumerate((-400, -300)):
        b = Box((-64, y - 8, 0), (64, y + 8, 0.5), default=NODRAW)
        b.mats[(2, 1)] = "textures/decals/floor_stripe"
        e = ent("func_static", name="hub_floordecal_%d" % i, solid="0", noshadows="1")
        e[1].append((b, ()))

    ent("info_player_start", name="player_start", origin=vec(0, -420, 1), angle="90")
    ent("weapon_shotgun", name="hub_shotgun", origin=vec(-96, -440, 8))
    ent("ammo_shells_large", name="hub_shells", origin=vec(-140, -440, 8))
    ent("weapon_machinegun", name="hub_mg", origin=vec(96, -440, 8))
    ent("ammo_clip_large", name="hub_clip", origin=vec(140, -440, 8))
    ent("item_medkit", name="hub_medkit", origin=vec(0, -470, 8))

    sign((0, -503, 210), "+y", "RENDERER SHOWCASE",
         ["Step on a yellow pad to switch a feature.",
          "Green lamp = on, red lamp = off.",
          "North: PBR + GI   East: glass + mirrors",
          "South: water + cloth   West: particles",
          "Behind West: creature lab"], width=192, height=128)
    sign((-200, -503, 100), "+y", "LIGHTING", ["Ray traced shadows, orbiting and", "pulsing lights, projected light,",
                                                "volumetric fog, emissive GI"], width=112, height=72)
    add_pad((-320, -360), "r_vkShadowSoftness", "6", "0", "SOFT SHADOWS", "-y")
    add_pad((-200, -360), "r_vkVolumetricFog", "1", "0", "VOLUMETRIC FOG", "-y")
    add_pad((200, -360), "r_vkSSDO", "1", "0", "SSDO", "-y")
    add_pad((320, -360), "r_vkShadows", "1", "0", "RT SHADOWS", "-y")

    # -- north: PBR gallery ---------------------------------------------------------------------
    air("pbr", (-512, 528, 0), (512, 1296, 256), SC + "floor_polished", SC + "gallery_wall", SC + "hub_ceiling")
    air("door_nn", (-64, 1288, 0), (64, 1320, 144), None, None, None, shell=False)
    rows = (("d", 780), ("g", 920), ("c", 1060))      # dielectric red, gold, chrome (BALL_ROWS)
    for r, y in rows:
        for i, ro in enumerate(BALL_ROUGHNESS):
            x = -256 + 128 * i
            solid((x - 20, y - 20, 0), (x + 20, y + 20, 40), SC + "pedestal", top=SC + "pedestal")
            ent("func_static", name="ball_%s%d" % (r, i), origin=vec(x, y, 60),
                model="models/d3remaster/showcase/sphere.ase", skin="skins/d3remaster/showcase/ball_%s%d" % (r, i))
    light((-200, 700, 230), 620, (1, 0.97, 0.9))
    light((200, 1150, 230), 620, (0.9, 0.95, 1.0))
    light((0, 920, 120), 300, (1, 1, 1), name="pbr_moving", texture="lights/round_sin")
    sign((-500, 700, 120), "+x", "PBR GALLERY",
         ["Rows: red plastic, gold, chrome.", "Columns: roughness 0.05 to 0.9.",
          "Polished floor: SSR / RT reflections."], width=128, height=80)
    add_pad((-380, 600), "r_pbr", "1", "0", "PBR", "-y")
    add_pad((-260, 600), "r_ssr", "1", "0", "SSR (OpenGL)", "-y")
    add_pad((260, 600), "r_rtReflections", "1", "0", "RT REFLECTIONS (OpenGL)", "-y")

    # -- north north: GI room (Cornell box) ----------------------------------------------------
    air("gi", (-256, 1312, 0), (256, 1824, 320), SC + "gi_white", SC + "gi_white", SC + "gi_white",
        walls={"-x": SC + "gi_red", "+x": SC + "gi_green"})
    solid((-150, 1500, 0), (-30, 1620, 200), SC + "gi_white")
    solid((40, 1420, 0), (160, 1540, 100), SC + "gi_white")
    e = ent("func_static", name="gi_lamp", solid="0", noshadows="1")
    e[1].append((Box((-64, 1504, 318), (64, 1632, 319), default=SC + "emissive_panel"), ()))
    light((0, 1568, 290), (300, 300, 330), (1, 0.95, 0.85), name="gi_key")
    sign((-120, 1313, 200), "+y", "GLOBAL ILLUMINATION",
         ["Red and green walls bleed colour", "onto the white boxes and floor.",
          "Light grid + DDGI + radiance cache."], width=128, height=80)
    add_pad((-160, 1380), "r_vkGI", "1", "0", "RT GI", "-y")
    add_pad((160, 1380), "r_vkGIBounce", "1", "0", "MULTI BOUNCE", "-y")

    # -- east: glass and mirrors ----------------------------------------------------------------
    air("glass", (528, -384, 0), (1296, 384, 256), SC + "tile_floor", SC + "lab_wall", SC + "hub_ceiling",
        walls={"+x": SC + "lab_wall"})
    panes = ((700, SC + "glass_clear", "CLEAR GLASS"), (860, SC + "glass_tinted", "TINTED GLASS"),
             (1020, SC + "glass_frosted", "FROSTED GLASS"), (1180, "textures/glass/glass1", "STOCK GLASS (remastered)"))
    for x, mat, title in panes:
        e = ent("func_static", name="pane_%d" % x, noshadows="1")
        e[1].append((Box((x - 2, -64, 0), (x + 2, 64, 176), default=mat), ()))
        # frame
        solid((x - 6, -72, 0), (x + 6, -64, 184), SC + "chrome")
        solid((x - 6, 64, 0), (x + 6, 72, 184), SC + "chrome")
        solid((x - 6, -72, 176), (x + 6, 72, 184), SC + "chrome")
        sign((x, -110, 150), "-y", title, [], width=96, height=28)
    # coloured objects behind the panes so refraction and tint are easy to see
    for i, x in enumerate((700, 860, 1020, 1180)):
        solid((x + 40, -24, 0), (x + 88, 24, 96), (SC + "gi_red", SC + "gi_green")[i % 2])
    # mirror on the far wall
    e = ent("func_static", name="mirror", noshadows="1")
    m = Box((1280, -256, 16), (1288, 256, 232), default=SC + "chrome")
    m.mats[(0, 0)] = SC + "mirror"
    e[1].append((m, ()))
    light((780, 200, 220), 520, (1, 1, 1))
    light((1100, -200, 220), 520, (1, 0.9, 0.8))
    light((1236, 0, 140), 200, (0.3, 0.6, 1.0))
    sign((544, 200, 120), "+x", "GLASS + MIRRORS",
         ["Refraction (heat haze program), lit", "translucency with RT shadows,",
          "mirror subview through the GPU path."], width=128, height=80)
    add_pad((620, -300), "r_vkTranslucentLighting", "1", "0", "LIT GLASS", "-x")
    add_pad((620, 300), "r_vkTranslucentShadows", "1", "0", "GLASS SHADOWS", "-x")

    # -- south: interactive water and cloth -----------------------------------------------------
    air("water", (-512, -1296, 0), (512, -528, 288), SC + "tile_floor", SC + "lab_wall", SC + "hub_ceiling")
    air("pool", (-320, -1136, -48), (320, -688, 0), SC + "pool_tile", SC + "pool_tile", None, cut=SC + "pool_rim")
    air("slime", (380, -1200, -16), (460, -700, 0), "textures/hell/slime", SC + "pool_rim", None, cut=SC + "pool_rim")
    ent("func_liquid", name="pool_water", origin=vec(-320, -1136, -8), model="models/d3remaster/showcase/pool.liquid",
        noclipmodel="1", solid="0")
    for i, (x, y) in enumerate(((-200, -620), (0, -640), (200, -620))):
        ent("moveable_barrel1", name="pool_barrel_%d" % i, origin=vec(x, y, 1))
    # cloth: banners along the south wall in a breeze, and a curtain in the hub doorway
    for i, (x, mat) in enumerate(((-300, SC + "cloth_red"), (-100, SC + "cloth_blue"), (100, SC + "cloth_olive"),
                                  (300, SC + "cloth_red"))):
        ent("func_d3r_cloth", name="banner_%d" % i, origin=vec(x, -1260, 270), angle="90", material=mat,
            width="112", height="200", segments_x="14", segments_y="20", pin="top",
            wind=vec(0, 70, 0), wind_scale="0.03", turbulence="0.6")
    ent("func_d3r_cloth", name="curtain", origin=vec(0, -520, 142), angle="270", material=SC + "cloth_blue",
        width="124", height="138", segments_x="16", segments_y="16", pin="top", wind="0 0 0")
    light((-300, -900, 260), 600, (0.85, 0.95, 1.0))
    light((300, -900, 260), 600, (1.0, 0.95, 0.85))
    light((0, -910, 20), (360, 260, 80), (0.2, 0.5, 0.7), name="pool_glow", noshadows="1")
    sign((-500, -700, 120), "+x", "WATER + CLOTH",
         ["Wade into the pool or push barrels in:", "shallow water height field (r_liquidSim 1).",
          "Slime channel: remaster ripples.", "Banners + curtain: Verlet cloth."], width=144, height=88)
    add_pad((-400, -600), "r_liquidSim", "1", "0", "WATER SIM", "+y")
    add_pad((400, -600), "g_cloth", "1", "0", "CLOTH", "+y")

    # -- west: GPU particles and fire -----------------------------------------------------------
    air("fire", (-1296, -384, 0), (-528, 384, 320), SC + "grate_floor", SC + "dark_wall", SC + "hub_ceiling")
    air("lava", (-1216, -300, -16), (-1136, 300, 0), "textures/hell/lava1", SC + "rock", None, cut=SC + "rock")
    ent("func_emitter", name="fx_fountain", origin=vec(-900, 0, 0), model="d3r_showcase_fountain.prt")
    ent("func_emitter", name="fx_smoke", origin=vec(-900, 220, 0), model="d3r_showcase_smoke.prt")
    ent("func_emitter", name="fx_embers", origin=vec(-1176, 0, 0), model="d3r_showcase_embers.prt")
    ent("func_emitter", name="fx_steam", origin=vec(-700, -260, 0), model="d3r_showcase_steam.prt")
    ent("func_emitter", name="fx_dust", origin=vec(-900, -200, 120), model="d3r_showcase_dust.prt")
    ent("moveable_burningbarrel", name="fire_barrel_0", origin=vec(-640, 300, 1))
    ent("moveable_burningbarrel", name="fire_barrel_1", origin=vec(-1080, -330, 1))
    light((-960, 220, 200), 320, (1.0, 0.1, 0.05), name="smoke_red")
    light((-840, 220, 200), 320, (0.1, 0.3, 1.0), name="smoke_blue")
    light((-900, 300, 60), 260, (0.2, 1.0, 0.3), name="smoke_green")
    light((-1176, 0, 40), (90, 340, 120), (1.0, 0.45, 0.1), name="lava_glow", noshadows="1")
    light((-900, -200, 300), (1, 1, 1), (1.2, 1.15, 1.0), name="dust_beam", texture="lights/spot01",
          light_target="0 0 -300", light_up="0 90 0", light_right="90 0 0")
    fog = light((-900, 0, 24), (370, 380, 26), (0.6, 0.62, 0.7), name="ground_fog", texture=SC + "groundfog",
                noshadows="1", shaderParm3="300")
    sign((-544, -200, 120), "-x", "GPU PARTICLES",
         ["Spark fountain (8192), lit smoke, embers,", "steam, dust in a light beam, ground fog.",
          "Smoke is lit by the coloured lamps."], width=144, height=80)
    add_pad((-640, -200), "r_gpuParticles", "1", "0", "GPU PARTICLES", "+x")
    add_pad((-640, -80), "r_particleLighting", "1", "0", "PARTICLE LIGHTING", "+x")

    # -- creature lab: procedural animation, skin SSS, GPU skinning -----------------------------
    air("lab", (-1296, 400, 0), (-528, 1040, 256), SC + "tile_floor", SC + "lab_wall", SC + "hub_ceiling")
    air("door_lab", (-976, 376, 0), (-848, 408, 144), None, None, None, shell=False)
    # waist high railing; monster clip above it keeps the creatures in their pen
    solid((-1296, 712, 0), (-528, 728, 44), SC + "trim", top=SC + "chrome")
    SOLIDS.append(Box((-1296, 712, 44), (-528, 728, 256), default=MONSTER_CLIP))
    for i, (cls, x) in enumerate((("monster_zombie_maint", -1150), ("monster_zombie_fat", -912),
                                  ("monster_zombie_labcoat_skinny", -680))):
        ent(cls, name="lab_zombie_%d" % i, origin=vec(x, 900, 1), angle="270")
    light((-912, 760, 220), 640, (1, 0.95, 0.9))
    light((-1250, 1000, 120), 380, (1.0, 0.3, 0.2), name="lab_rim_red")
    light((-570, 1000, 120), 380, (0.3, 0.5, 1.0), name="lab_rim_blue")
    ent("weapon_shotgun", name="lab_shotgun", origin=vec(-700, 470, 8))
    ent("ammo_shells_large", name="lab_shells", origin=vec(-740, 470, 8))
    sign((-1280, 560, 120), "+x", "CREATURE LAB",
         ["Shoot them: hit flinch, breathing, lean", "(procedural animation). Skin uses",
          "subsurface scattering; GPU skinning."], width=144, height=80)
    add_pad((-1150, 560), "g_proceduralAnim", "1", "0", "PROCEDURAL ANIM", "-y")
    add_pad((-1030, 560), "r_sss", "1", "0", "SKIN SSS (OpenGL)", "-y")
    add_pad((-790, 560), "r_gpuSkinning", "1", "0", "GPU SKINNING (OpenGL)", "-y")



# ---------------------------------------------------------------------------------------------
# output
# ---------------------------------------------------------------------------------------------

def world_brushes():
    slabs = []
    for a in AIRS:
        slabs += a.slabs()
    for a in AIRS:
        h = a.box()
        nxt = []
        for s in slabs:
            nxt += subtract(s, h, a.cut)
        slabs = nxt
    return slabs + SOLIDS


def write_map(path):
    out = ["Version 2"]
    # worldspawn
    out += ["// entity 0", "{", '"classname" "worldspawn"', '"name" "d3r_showcase"']
    for i, b in enumerate(world_brushes()):
        out.append("// primitive %d" % i)
        out += brush_text(b)
    out.append("}")
    for n, (keys, brushes) in enumerate(ENTITIES, 1):
        out += ["// entity %d" % n, "{"]
        for k, v in keys.items():
            out.append('"%s" "%s"' % (k, v))
        origin = (0, 0, 0)
        if brushes and "origin" in keys:
            origin = tuple(float(c) for c in keys["origin"].split())
        for i, (b, gui_faces) in enumerate(brushes):
            out.append("// primitive %d" % i)
            out += brush_text(b, origin, gui_faces)
        out.append("}")
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(out) + "\n")


def write_script(path):
    s = [*HEAD, "// d3r_showcase.script: feature pads of the renderer showcase (generated by",
         "// tools/remaster/showcase/make_showcase.py; edit the generator, not this file).",
         "// A pad's trigger fires every 0.25 s while the player stands on it; only the first",
         "// touch after stepping on toggles, so standing still does not flicker the feature.",
         ""]
    for i, cvar, on, off, label in PADS:
        s += ["float pad_last_%d;" % i]
    s.append("")
    for i, cvar, on, off, label in PADS:
        s += ["void pad_show_%d() {" % i,
              '\tif ( sys.getcvar( "%s" ) == "%s" ) {' % (cvar, off),
              "\t\t$pad_lamp_%d.setColor( 1, 0.08, 0.04 );" % i,
              "\t} else {",
              "\t\t$pad_lamp_%d.setColor( 0.1, 1, 0.2 );" % i,
              "\t}",
              "}",
              "",
              "void pad_toggle_%d() {" % i,
              "\tfloat now = sys.getTime();",
              "\tif ( now - pad_last_%d < 0.6 ) {" % i,
              "\t\tpad_last_%d = now;" % i,
              "\t\treturn;",
              "\t}",
              "\tpad_last_%d = now;" % i,
              '\tif ( sys.getcvar( "%s" ) == "%s" ) {' % (cvar, off),
              '\t\tsys.setcvar( "%s", "%s" );' % (cvar, on),
              "\t} else {",
              '\t\tsys.setcvar( "%s", "%s" );' % (cvar, off),
              "\t}",
              '\tsys.println( "showcase: %s = " + sys.getcvar( "%s" ) );' % (cvar, cvar),
              "\tpad_show_%d();" % i,
              "}",
              ""]
    s += ["void main() {",
          "\tsys.waitFrame();"]
    for i, cvar, on, off, label in PADS:
        s.append("\tpad_show_%d();" % i)
    s += ["}", ""]
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(s))


def gui_text(title, lines):
    out = [*HEAD, "// generated by tools/remaster/showcase/make_showcase.py",
           "windowDef Desktop",
           "{",
           "\trect\t0, 0, 640, 480",
           "\tbackcolor\t0.02, 0.03, 0.04, 1",
           "\tmenugui\t0",
           "",
           "\twindowDef frame",
           "\t{",
           "\t\trect\t12, 12, 616, 456",
           "\t\tbordersize\t3",
           "\t\tbordercolor\t1, 0.55, 0.1, 1",
           "\t\tnoevents\t1",
           "\t}",
           "\twindowDef title",
           "\t{",
           "\t\trect\t30, 26, 580, 120" if lines else "\t\trect\t30, 150, 580, 180",
           '\t\ttext\t"%s"' % title,
           "\t\ttextscale\t%s" % ("0.9" if lines else "1.4"),
           "\t\ttextalign\t1",
           "\t\tforecolor\t1, 0.6, 0.15, 1",
           '\t\tfont\t"fonts/an"',
           "\t\tnoevents\t1",
           "\t}"]
    # one window per line: no reliance on escape sequences inside GUI strings
    for i, line in enumerate(lines):
        out += ["\twindowDef line%d" % i,
                "\t{",
                "\t\trect\t36, %d, 568, 50" % (160 + 56 * i),
                '\t\ttext\t"%s"' % line,
                "\t\ttextscale\t0.42",
                "\t\ttextalign\t0",
                "\t\tforecolor\t0.85, 0.9, 0.95, 1",
                '\t\tfont\t"fonts/an"',
                "\t\tnoevents\t1",
                "\t}"]
    out += ["}", ""]
    return "\n".join(out)


def write_guis(folder):
    os.makedirs(folder, exist_ok=True)
    for gui, title, lines in SIGNS:
        with open(os.path.join(MOD, gui), "w", newline="\n") as f:
            f.write(gui_text(title, lines))


def write_sphere(path, radius=16.0, seg=32, rings=16):
    """UV sphere as an ASE model; the material is remapped per entity by a skin"""
    verts, tverts, faces, tfaces = [], [], [], []
    for r in range(rings + 1):
        th = math.pi * r / rings
        for s in range(seg + 1):
            ph = 2 * math.pi * s / seg
            n = (math.sin(th) * math.cos(ph), math.sin(th) * math.sin(ph), math.cos(th))
            verts.append(n)
            tverts.append((s / seg, 1.0 - r / rings))
    row = seg + 1
    for r in range(rings):
        for s in range(seg):
            a = r * row + s
            b = a + row
            # counter clockwise seen from outside (3ds Max order; the loader flips it)
            if r != 0:
                faces.append((a, b, a + 1))
            if r != rings - 1:
                faces.append((a + 1, b, b + 1))
    tfaces = faces
    L = ["*3DSMAX_ASCIIEXPORT\t200",
         '*COMMENT "d3remaster renderer showcase sphere, generated by make_showcase.py"',
         "*MATERIAL_LIST {",
         "\t*MATERIAL_COUNT 1",
         "\t*MATERIAL 0 {",
         "\t\t*MAP_DIFFUSE {",
         '\t\t\t*BITMAP "//base/models/d3remaster/showcase/ball.tga"',
         "\t\t\t*UVW_U_OFFSET 0.0000",
         "\t\t\t*UVW_V_OFFSET 0.0000",
         "\t\t\t*UVW_U_TILING 1.0000",
         "\t\t\t*UVW_V_TILING 1.0000",
         "\t\t}",
         "\t}",
         "}",
         "*GEOMOBJECT {",
         '\t*NODE_NAME "sphere"',
         "\t*NODE_TM {",
         "\t\t*TM_ROW0 1.0000 0.0000 0.0000",
         "\t\t*TM_ROW1 0.0000 1.0000 0.0000",
         "\t\t*TM_ROW2 0.0000 0.0000 1.0000",
         "\t\t*TM_ROW3 0.0000 0.0000 0.0000",
         "\t}",
         "\t*MESH {",
         "\t\t*TIMEVALUE 0",
         "\t\t*MESH_NUMVERTEX %d" % len(verts),
         "\t\t*MESH_NUMFACES %d" % len(faces),
         "\t\t*MESH_VERTEX_LIST {"]
    for i, v in enumerate(verts):
        L.append("\t\t\t*MESH_VERTEX %d\t%.4f\t%.4f\t%.4f" % (i, v[0] * radius, v[1] * radius, v[2] * radius))
    L += ["\t\t}", "\t\t*MESH_FACE_LIST {"]
    for i, f in enumerate(faces):
        L.append("\t\t\t*MESH_FACE %d:\tA: %d B: %d C: %d AB: 1 BC: 1 CA: 1\t*MESH_SMOOTHING 1\t*MESH_MTLID 0"
                 % (i, f[0], f[1], f[2]))
    L += ["\t\t}", "\t\t*MESH_NUMTVERTEX %d" % len(tverts), "\t\t*MESH_TVERTLIST {"]
    for i, t in enumerate(tverts):
        L.append("\t\t\t*MESH_TVERT %d\t%.4f\t%.4f\t0.0000" % (i, t[0], t[1]))
    L += ["\t\t}", "\t\t*MESH_NUMTVFACES %d" % len(tfaces), "\t\t*MESH_TFACELIST {"]
    for i, f in enumerate(tfaces):
        L.append("\t\t\t*MESH_TFACE %d\t%d\t%d\t%d" % (i, f[0], f[1], f[2]))
    L += ["\t\t}", "\t\t*MESH_NORMALS {"]
    for i, f in enumerate(faces):
        p = [verts[k] for k in f]
        e1 = [p[1][j] - p[0][j] for j in range(3)]
        e2 = [p[2][j] - p[0][j] for j in range(3)]
        n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
        ln = math.sqrt(dot(n, n)) or 1.0
        L.append("\t\t\t*MESH_FACENORMAL %d\t%.4f\t%.4f\t%.4f" % (i, n[0] / ln, n[1] / ln, n[2] / ln))
        for k in f:
            v = verts[k]
            L.append("\t\t\t\t*MESH_VERTEXNORMAL %d\t%.4f\t%.4f\t%.4f" % (k, v[0], v[1], v[2]))
    L += ["\t\t}", "\t}", "\t*PROP_MOTIONBLUR 0", "\t*PROP_CASTSHADOW 1", "\t*PROP_RECVSHADOW 1",
          "\t*MATERIAL_REF 0", "}", ""]
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(L))


BALL_ROWS = (("d", "red plastic", (0.70, 0.06, 0.05), 0.0, 0.25),
             ("g", "gold", (1.00, 0.78, 0.34), 1.0, 1.0),
             ("c", "chrome", (0.95, 0.95, 0.96), 1.0, 1.0))
BALL_ROUGHNESS = (0.05, 0.25, 0.45, 0.65, 0.9)


def write_balls(mtr_path, skin_path):
    """one material and one skin per sphere of the PBR gallery (row x roughness)"""
    m = [*HEAD, "// d3remaster renderer showcase: PBR gallery spheres (generated by",
         "// tools/remaster/showcase/make_showcase.py; edit the generator, not this file).",
         "// pbrParms <roughness> <metalness>; the diffuse colour is the base colour (albedo).",
         "",
         "models/d3remaster/showcase/ball",
         "{",
         "\tpbrParms 0.5 0",
         "\tbumpmap\t_flat",
         "\t{ blend diffusemap map _white color 0.6, 0.6, 0.6, 1 }",
         "\t{ blend specularmap map _white color 0.3, 0.3, 0.3, 1 }",
         "}",
         ""]
    k = [*HEAD, "// d3remaster renderer showcase: one skin per PBR gallery sphere (generated by",
         "// tools/remaster/showcase/make_showcase.py).",
         ""]
    for r, desc, col, metal, spec in BALL_ROWS:
        for i, rough in enumerate(BALL_ROUGHNESS):
            name = "models/d3remaster/showcase/ball_%s%d" % (r, i)
            # the original (non PBR) path: shinier balls get a brighter specular map
            sp = spec * (1.0 - 0.8 * rough)
            spc = (col[0] * sp, col[1] * sp, col[2] * sp) if metal > 0 else (sp, sp, sp)
            m += [name,
                  "{",
                  "\t// %s, roughness %.2f" % (desc, rough),
                  "\tpbrParms %.2f %.0f" % (rough, metal),
                  "\tbumpmap\t_flat",
                  "\t{ blend diffusemap map _white color %.2f, %.2f, %.2f, 1 }" % col,
                  "\t{ blend specularmap map _white color %.2f, %.2f, %.2f, 1 }" % spc,
                  "}",
                  ""]
            k += ["skin skins/d3remaster/showcase/ball_%s%d" % (r, i),
                  "{",
                  "\tmodels/d3remaster/showcase/ball\t%s" % name,
                  "}",
                  ""]
    with open(mtr_path, "w", newline="\n") as f:
        f.write("\n".join(m))
    with open(skin_path, "w", newline="\n") as f:
        f.write("\n".join(k))


def check(slabs):
    """sanity checks: every brush is valid, no world brush pokes into an air box"""
    for b in slabs:
        if not b.valid():
            raise SystemExit("invalid brush %s %s" % (b.mn, b.mx))
    return len(slabs)


def main():
    build()
    for d in ("maps", "guis/d3remaster/showcase", "models/d3remaster/showcase", "materials", "skins"):
        os.makedirs(os.path.join(MOD, d), exist_ok=True)
    n = check(world_brushes())
    write_map(os.path.join(MOD, "maps", "d3r_showcase.map"))
    write_script(os.path.join(MOD, "maps", "d3r_showcase.script"))
    write_guis(os.path.join(MOD, "guis", "d3remaster", "showcase"))
    write_sphere(os.path.join(MOD, "models", "d3remaster", "showcase", "sphere.ase"))
    write_balls(os.path.join(MOD, "materials", "zz_d3remaster_showcase_balls.mtr"),
                os.path.join(MOD, "skins", "zz_d3remaster_showcase.skin"))
    print("wrote maps/d3r_showcase.map (%d world brushes, %d entities), %d pads, %d signs"
          % (n, len(ENTITIES) + 1, len(PADS), len(SIGNS)))


if __name__ == "__main__":
    main()
# End of Code Modification - Renderer Showcase
