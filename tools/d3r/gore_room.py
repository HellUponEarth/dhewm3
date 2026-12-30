#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Builds the gore test room, d3r_gore_room: a bright white hall to show the gore and the ray tracing on video.

    python3 gore_room.py OUT.pk4 [--compiled FOLDER]

Without --compiled the pack holds the sources only: put it into the game and run `dmap d3r_gore_room` once. That writes
the .proc, .cm and .aas files into the save folder's maps; hand that folder to --compiled and the pack is ready to play.

Everything here is described by code: the level is made of boxes of air (rooms, openings, recesses). Each room gets a
shell, and then all air is cut out of all shells. So the level has no leaks and every brush is convex.

Where to start a change:
    BAYS        the monsters, what stands on the signs, the buttons
    build()     rooms, lamps, the ray tracing room
    script()    what the buttons do
The names of id's textures, monsters and weapons are used, but no file of the game is in the pack.
"""
import argparse
import math
import os
import zipfile

MAP = 'd3r_gore_room'
HEAD = ('// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: CC BY-NC-SA 4.0\n'
        '// SPDX-License-Identifier: CC-BY-NC-SA-4.0\n'
        '// Made by tools/d3r/gore_room.py: change that, not this file.\n')

OWN = 'textures/d3r/goreroom/'
TILE = OWN + 'tile'                         # id's or D3R's white medical tile (materials()): blood shows best on it
CAULK = 'textures/common/caulk'
GUI_FACE = 'textures/common/entityGui'
TILE_SIZE = 128.0                           # units until a wall texture repeats

HALL_X, HALL_Y, HALL_Z = 960, 448, 256      # half length, half width, height
BAY_W, PILLAR_W, PILLAR_D, PILLAR_H = 320, 64, 96, 152
SPOT_Y = 350                                # where the monsters stand: a hand's breadth off the wall catches the spray

# ----------------------------------------------------------------------------------------------------------------------
# What there is to see. Every bay: title, two lines of help, and its buttons: (label, [(class, dx, dy), ...]).
# The monsters of the first button are there when the level starts.
# ----------------------------------------------------------------------------------------------------------------------
BAYS = [
    ('bullets', 'BULLETS', ['Pistol, machine gun, chaingun: small holes.', 'One shot in the head kills a zombie.'],
     [('ZOMBIE', [('monster_zombie_labcoat_skinny', 0, 0)]), ('SOLDIER', [('monster_zsec_pistol', 0, 0)])]),
    ('shotgun', 'SHOTGUN', ['Every pellet counts: go close, then far.', 'Aim at arm, leg, belly or face.'],
     [('ZOMBIE', [('monster_zombie_maint', 0, 0)]), ('IMP', [('monster_demon_imp', 0, 0)])]),
    ('cutting', 'CHAINSAW AND SCALPEL', ['Cuts go exactly where the blade goes.', 'Scalpel: left mouse cuts, right mouse pulls.'],
     [('IMP', [('monster_demon_imp', 0, 0)]), ('ZOMBIE', [('monster_zombie_tshirt_bald', 0, 0)]), ('SCALPEL', None)]),
    ('rockets', 'EXPLOSIONS', ['A rocket blows bodies apart.', 'Keep your distance.'],
     [('GROUP', [('monster_zombie_maint', -70, 20), ('monster_zombie_labcoat_skinny', 0, -30),
                 ('monster_zombie_tshirt_bald', 70, 20)]), ('HELL KNIGHT', [('monster_demon_hellknight', 0, 0)])]),
    ('guts', 'GUTS AND ORGANS', ['Shotgun into the belly, then wait.', 'Organs slip out and stay.'],
     [('FAT ZOMBIE', [('monster_zombie_fat', 0, 0)]), ('PINKY', [('monster_demon_pinky', 0, -20)])]),
    ('green', 'BURNS AND GREEN BLOOD', ['Plasma burns, it hardly bleeds.', 'Spiders bleed green.'],
     [('COMMANDO', [('monster_zombie_commando', 0, 0)]), ('SPIDERS', [('monster_demon_trite', -50, 0),
                                                                      ('monster_demon_trite', 50, 0)])]),
]
# Standing monsters: the script object of their def, and a copy of it that never wakes up (script() below)
STILL = ['monster_zombie', 'monster_zombie_security_pistol', 'monster_demon_imp', 'monster_demon_hellknight',
         'monster_demon_pinky', 'monster_zombie_commando_tentacle', 'monster_demon_trite']
OBJECT_OF = {'monster_zsec_pistol': 'monster_zombie_security_pistol', 'monster_demon_imp': 'monster_demon_imp',
             'monster_demon_hellknight': 'monster_demon_hellknight', 'monster_demon_pinky': 'monster_demon_pinky',
             'monster_zombie_commando': 'monster_zombie_commando_tentacle', 'monster_demon_trite': 'monster_demon_trite'}
LIVE = [('ZOMBIE', ['monster_zombie_maint']), ('IMP', ['monster_demon_imp']), ('PINKY', ['monster_demon_pinky']),
        ('COMMANDO', ['monster_zombie_commando']),
        ('5 ZOMBIES', ['monster_zombie_maint', 'monster_zombie_labcoat_skinny', 'monster_zombie_tshirt_bald',
                       'monster_zombie_suit_skinny', 'monster_zombie_fat'])]
MAX_LIVE = 10


# ----------------------------------------------------------------------------------------------------------------------
# Brushes: boxes along the axes. mats[(axis, side)] is the material of a face, side 1 looks along +axis.
# ----------------------------------------------------------------------------------------------------------------------
class Box:
    def __init__(self, mn, mx, mat=CAULK, **faces):
        self.mn, self.mx = list(mn), list(mx)
        self.mats = {(a, s): mat for a in range(3) for s in range(2)}
        for name, m in faces.items():       # east=, west=, north=, south=, top=, bottom=
            self.mats[{'east': (0, 1), 'west': (0, 0), 'north': (1, 1), 'south': (1, 0), 'top': (2, 1), 'bottom': (2, 0)}[name]] = m

    def copy(self):
        b = Box(self.mn, self.mx)
        b.mats = dict(self.mats)
        return b


def subtract(b, h, mat):
    """b without h as up to six boxes; the faces that now look into h get mat"""
    if not all(b.mn[a] < h.mx[a] and b.mx[a] > h.mn[a] for a in range(3)):
        return [b]
    out, rest = [], b.copy()
    for a in range(3):
        if rest.mn[a] < h.mn[a]:
            p = rest.copy()
            p.mx[a], p.mats[(a, 1)] = h.mn[a], mat
            out.append(p)
            rest.mn[a], rest.mats[(a, 0)] = h.mn[a], CAULK
        if rest.mx[a] > h.mx[a]:
            p = rest.copy()
            p.mn[a], p.mats[(a, 0)] = h.mx[a], mat
            out.append(p)
            rest.mx[a], rest.mats[(a, 1)] = h.mx[a], CAULK
    return out


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def num(v):
    return ('%.8f' % v).rstrip('0').rstrip('.') if abs(v - round(v)) > 1e-9 else '%d' % round(v)


def vec(*v):
    return ' '.join(num(float(c)) for c in v)


def axis_base(n):
    """the engine's ComputeAxisBase: the directions in which a brush face counts its texture"""
    ry, rz = -math.atan2(n[2], math.hypot(n[1], n[0])), math.atan2(n[1], n[0])
    return ((-math.sin(rz), math.cos(rz), 0.0),
            (-math.sin(ry) * math.cos(rz), -math.sin(ry) * math.sin(rz), -math.cos(ry)))


def screen_matrix(n, mn, mx):
    """texture matrix that puts one whole picture, a GUI, onto a wall face"""
    up, f = (0.0, 0.0, 1.0), (-n[0], -n[1], 0.0)
    right = (f[1], -f[0], 0.0)
    r = sorted(dot((x, y, 0), right) for x in (mn[0], mx[0]) for y in (mn[1], mx[1]))
    w, h, (ts, tt) = r[-1] - r[0], mx[2] - mn[2], axis_base(n)
    return ((dot(right, ts) / w, dot(right, tt) / w, -r[0] / w), (-dot(up, ts) / h, -dot(up, tt) / h, mx[2] / h))


def brush(b, origin=(0, 0, 0)):
    out = ['{', 'brushDef3', '{']
    for (a, s), mat in sorted(b.mats.items()):
        n = [0.0, 0.0, 0.0]
        n[a] = 1.0 if s else -1.0
        d = -(b.mx[a] - origin[a]) if s else b.mn[a] - origin[a]
        if mat == GUI_FACE:
            m = screen_matrix(n, b.mn, b.mx)        # world coordinates: the engine adds the origin itself (GetTextureVectors)
        else:
            m = ((1 / TILE_SIZE, 0, 0), (0, 1 / TILE_SIZE, 0))
        out.append('( %s %s ) ( ( %s ) ( %s ) ) "%s" 0 0 0' % (vec(*n), num(d), vec(*m[0]), vec(*m[1]), mat))
    return out + ['}', '}']


# ----------------------------------------------------------------------------------------------------------------------
# The level
# ----------------------------------------------------------------------------------------------------------------------
class Level:
    def __init__(self):
        self.airs, self.solids, self.ents, self.guis = [], [], [], {}

    def air(self, mn, mx, shell=16, floor=TILE, ceiling=OWN + 'white', cut=TILE, **walls):
        """an empty box. shell 0 = an opening between two rooms, it has no walls of its own"""
        self.airs.append((Box(mn, mx), cut))
        if not shell:
            return
        lo, hi = [c - shell for c in mn], [c + shell for c in mx]
        w = {k: walls.get(k, TILE) for k in ('east', 'west', 'north', 'south')}
        self.solids += [('shell', Box((lo[0], lo[1], lo[2]), (hi[0], hi[1], mn[2]), top=floor)),
                        ('shell', Box((lo[0], lo[1], mx[2]), (hi[0], hi[1], hi[2]), bottom=ceiling)),
                        # no wall reaches into another one: two faces in one place would flicker where an opening cuts them
                        ('shell', Box((mx[0], mn[1], mn[2]), (hi[0], mx[1], mx[2]), west=w['east'])),
                        ('shell', Box((lo[0], mn[1], mn[2]), (mn[0], mx[1], mx[2]), east=w['west'])),
                        ('shell', Box((lo[0], mx[1], mn[2]), (hi[0], hi[1], mx[2]), south=w['north'])),
                        ('shell', Box((lo[0], lo[1], mn[2]), (hi[0], mn[1], mx[2]), north=w['south']))]

    def solid(self, mn, mx, mat=TILE, **faces):
        self.solids.append(('solid', Box(mn, mx, mat, **faces)))

    def ent(self, classname, *brushes, **keys):
        self.ents.append((dict({'classname': classname, 'name': '%s_%d' % (classname, len(self.ents))}, **keys), brushes))

    def lamp(self, at, radius, color, fixture=(48, 16), **keys):
        """a lamp under the ceiling with a glowing panel above it"""
        self.ent('light', origin=vec(*at), light_radius=vec(*radius), _color=vec(*color), **keys)
        if fixture:
            x, y, z = at
            self.ent('func_static', Box((x - fixture[0], y - fixture[1], z + 10), (x + fixture[0], y + fixture[1], z + 14),
                                        OWN + 'frame', bottom=OWN + 'glow'), solid='0', noshadows='1')

    def screen(self, name, gui, mn, mx, side):
        """a flat box whose face to that side shows a GUI"""
        self.guis['guis/d3r/goreroom/%s.gui' % name] = gui
        self.ent('func_static', Box(mn, mx, OWN + 'frame', **{side: GUI_FACE}), name='gr_gui_' + name,
                 gui='guis/d3r/goreroom/%s.gui' % name, noshadows='1')

    def text(self):
        world = [b for kind, b in self.solids if kind == 'shell']
        for hole, mat in self.airs:
            world = [p for b in world for p in subtract(b, hole, mat)]
        world += [b for kind, b in self.solids if kind == 'solid']
        # "noscares": the horror director keeps its hands off the lamps and the monsters
        out = ['Version 2', '{', '"classname" "worldspawn"', '"noscares" "1"']
        for b in world:
            out += brush(b)
        out.append('}')
        for keys, brushes in self.ents:
            out.append('{')
            out += ['"%s" "%s"' % kv for kv in keys.items()]
            if brushes and 'origin' not in keys:        # a brush entity turns and moves around its origin
                b = brushes[0]
                keys['origin'] = vec(*[(b.mn[i] + b.mx[i]) / 2 for i in range(3)])
                out.append('"origin" "%s"' % keys['origin'])
            if brushes:
                out.append('"model" "%s"' % keys['name'])
            for b in brushes:
                out += brush(b, [float(c) for c in keys['origin'].split()])
            out.append('}')
        return '\n'.join(out) + '\n'


def gui(title, lines, buttons):
    """a sign with buttons: (label, script function). Labels may show a value the script sets: gui::name"""
    out = [HEAD, 'windowDef Desktop {', 'rect 0,0,640,480', 'backcolor 0.03,0.035,0.04,1', '']

    def window(name, rect, text, scale, color, align=0, extra=''):
        out.append('windowDef %s { rect %s text %s textscale %s textalign %d forecolor %s font "fonts/an" %s }'
                   % (name, rect, text if text.startswith('"gui::') else '"%s"' % text, scale, align, color, extra or 'noevents 1'))
    out.append('windowDef Bar { rect 0,0,640,84 backcolor 0.45,0.03,0.02,1 noevents 1 }')
    window('Title', '10,16,620,60', title, 0.95 if len(title) < 16 else 0.72, '1,1,1,1', 1)
    for i, line in enumerate(lines):
        window('Line%d' % i, '20,%d,610,44' % (98 + 42 * i), line, 0.5, '0.85,0.88,0.9,1')
    top = 98 + 42 * len(lines) + 8
    rows = (len(buttons) + 1) // 2
    h = min(104, (470 - top) // max(rows, 1) - 8)
    for i, (label, func) in enumerate(buttons):
        wide = i == len(buttons) - 1 and i % 2 == 0
        x, y, w = 20 + 306 * (i % 2), top + (h + 8) * (i // 2), 600 if wide else 294
        out.append('windowDef Button%d { rect %d,%d,%d,%d backcolor 0.12,0.15,0.18,1 bordersize 2 bordercolor 0.5,0.55,0.6,1' % (i, x, y, w, h))
        out.append('  onMouseEnter { set "backcolor" "0.45 0.03 0.02 1" ; }')
        out.append('  onMouseExit { set "backcolor" "0.12 0.15 0.18 1" ; }')
        out.append('  onAction { set "cmd" "runScript %s" ; }' % func)
        window('Label%d' % i, '0,%d,%d,%d' % (h / 2 - 20, w, 44), label, 0.5, '1,1,1,1', 1)
        out.append('}')
    return '\n'.join(out + ['}', ''])


ROOM_BUTTONS = [('gui::slow', 'gr_slow'), ('CLEAN THE ROOM', 'gr_clean')]


def build():
    lv = Level()
    X, Y, Z = HALL_X, HALL_Y, HALL_Z
    lv.air((-X, -Y, 0), (X, Y, Z))
    for x in range(-800, 801, 320):
        lv.lamp((x, 60, Z - 16), (330, 480, 330), LAMP)
        lv.lamp((x, -260, Z - 16), (330, 400, 330), LAMP)
    # lamps don't add up (r_vkLampOverlap 0), so more of them don't make it brighter: these are strong and hang low before
    # the bays, where they light the front of the monsters and throw their shadows on the wall behind
    for i in range(len(BAYS)):
        lv.lamp((-X + BAY_W * i + 190, 70, 180), (330, 540, 360), KEY, fixture=None)
    lv.ent('light', origin=vec(0, -180, 128), light_radius=vec(X + 300, 1200, 600), _color=vec(*FILL), texture='lights/ambientLight', noshadows='1')
    lv.ent('light', origin=vec(X / 2, -Y - 516, 128), light_radius=vec(900, 900, 600), _color=vec(*[c * 0.7 for c in FILL]), texture='lights/ambientLight', noshadows='1')
    lv.ent('light', origin=vec(X + 480, 0, 128), light_radius=vec(700, 1000, 600), _color=vec(*[c * 0.9 for c in FILL]), texture='lights/ambientLight', noshadows='1')

    # the bays along the north wall; the sign with the buttons is on the pillar left of each
    for i, (key, title, lines, buttons) in enumerate(BAYS):
        x = -X + BAY_W * i
        lv.solid((x, Y - PILLAR_D, 0), (x + PILLAR_W, Y, PILLAR_H), OWN + 'grey')
        b = [('gui::scalpel' if spots is None else 'NEW ' + label, 'gr_scalpel' if spots is None else 'gr_%s_%d' % (key, n))
             for n, (label, spots) in enumerate(buttons)]
        lv.screen(key, gui(title, lines, b + ROOM_BUTTONS), (x + 2, Y - PILLAR_D - 2, 38), (x + PILLAR_W - 2, Y - PILLAR_D, 83), 'south')

    # south, left: stairs with a monster on top, so that blood has something to run down, and a low roof to drip from
    lv.air((-X + 96, -Y - 400, 0), (-X + 672, -Y, Z))
    x0, x1 = -X + 96, -X + 672
    for i in range(6):
        lv.solid((x0, -Y - 400, 16 * i), (x1, -Y - 272 + 32 * (6 - i), 16 * (i + 1)))
    lv.solid((x0, -Y - 400, 200), (x1, -Y - 280, Z), TILE)
    lv.lamp((-X + 384, -Y - 60, Z - 16), (400, 480, 360), PEN)
    lv.solid((x0 - 96, -Y, 0), (x0 - 32, -Y + 24, 100), OWN + 'grey')
    lv.screen('stairs', gui('RUNNING BLOOD', ['Blood runs down the stairs and the walls,', 'and drips from the low ceiling.'],
                            [('NEW ZOMBIE', 'gr_stairs_0'), ('NEW IMP', 'gr_stairs_1')] + ROOM_BUTTONS),
              (x0 - 94, -Y + 24, 38), (x0 - 34, -Y + 26, 83), 'north')

    # south, right: the pen, where monsters are awake
    px0, px1 = 0, X
    lv.air((px0, -Y - 1000, 0), (px1, -Y - 16, Z))
    lv.air((px0 + 320, -Y - 16, 0), (px1 - 320, -Y, 176), shell=0)
    for x in (px0 + 240, px1 - 240):
        for y in (-Y - 260, -Y - 740):
            lv.lamp((x, y, Z - 16), (460, 560, 400), PEN)
    for x in (px0 + 260, px1 - 324):
        lv.solid((x, -Y - 640, 0), (x + 64, -Y - 576, 96))      # something to limp around and to throw blood at
    b = [('NEW ' + label if label[0] != '5' else label, 'gr_live_%d' % n) for n, (label, _) in enumerate(LIVE)]
    lv.screen('live', gui('LIVE MONSTERS', ['They fight back. Your health refills itself.', 'Shoot a leg: they limp and crawl.'],
                          b + [('REMOVE ALL', 'gr_live_clear')] + ROOM_BUTTONS),
              (px0 + 230, -Y, 34), (px0 + 302, -Y + 2, 88), 'north')

    # east: the ray tracing room
    ex0, ex1, ez = X + 16, X + 16 + 832, 224
    # plain white walls: on them the eye finds shadows and bounced light, not joints
    plain = {k: OWN + 'white' for k in ('north', 'south', 'east', 'west', 'cut')}
    lv.air((ex0, -Y, 0), (ex1, Y, ez), **plain)
    lv.air((X, -160, 0), (ex0, 160, 176), shell=0)
    # the mirror, straight ahead when you come in
    lv.ent('func_static', Box((ex1 - 4, -176, 8), (ex1, 176, 176), OWN + 'frame'), name='gr_frame')
    lv.ent('func_static', Box((ex1 - 6, -168, 16), (ex1 - 4, 168, 168), OWN + 'frame', west=OWN + 'mirror'), name='gr_mirror')
        # balls from mirror to matte
    for i, name in enumerate(BALLS):
        # beside the mirror, out of its sight: in a reflection metal is black, rays bounce off a mirror only once
        x, y = ex1 - 56, (222 + 82 * (i % 3)) * (1 if i < 3 else -1)
        lv.solid((x - 16, y - 16, 0), (x + 16, y + 16, 36), OWN + 'white')
        lv.ent('func_static', name='gr_ball_%d' % i, origin=vec(x, y, 52), model='models/d3r/goreroom/ball.ase', skin='d3r/goreroom/' + name)
    for x in (190, 600):
        lv.lamp((ex0 + x, 0, ez - 16), (480, 640, 360), DIM)
    # north: bounce light. One white lamp between a red and a green wall; what colours the white box is the light they throw back
    gx0, gx1 = ex0 + 64, ex0 + 384
    lv.air((gx0, Y, 0), (gx1, Y + 32, 200), shell=0, cut=OWN + 'white')       # its own opening: the coloured walls start behind the shell
    lv.air((gx0, Y + 32, 0), (gx1, Y + 288, 200), cut=OWN + 'white', west=OWN + 'red', east=OWN + 'green', north=OWN + 'white', floor=OWN + 'white')
    lv.solid((gx0 - 16, Y - 190, 0), (gx1 + 16, Y - 2, 0.5), OWN + 'polished')      # dark polished floor before it
    lv.solid((gx0 + 56, Y + 130, 0), (gx0 + 136, Y + 210, 128), OWN + 'white')
    lv.solid((gx1 - 136, Y + 70, 0), (gx1 - 56, Y + 150, 64), OWN + 'white')
    lv.lamp((gx0 + 160, Y + 150, 184), (260, 260, 300), (1.7, 1.65, 1.56), fixture=(40, 40))
    # south: soft shadows. A fan and a row of posts between a lamp and a white wall, each post further from the wall
    lv.air((ex0 + 32, -Y - 192, 0), (ex0 + 480, -Y, 200), cut=OWN + 'white', floor=OWN + 'white', south=OWN + 'white', west=OWN + 'white', east=OWN + 'white')
    for i in range(5):
        x, y = ex0 + 72 + 44 * i, -Y - 176 + 30 * i
        lv.solid((x, y, 0), (x + 6, y + 6, 120), OWN + 'frame')
    fx, fy, fz = ex0 + 380, -Y - 110, 104
    lv.ent('func_rotating', Box((fx - 52, fy - 1, fz - 7), (fx + 52, fy + 1, fz + 7), OWN + 'frame'),
           Box((fx - 7, fy - 2, fz - 52), (fx + 7, fy + 2, fz + 52), OWN + 'frame'),
           name='gr_fan', origin=vec(fx, fy, fz), x_axis='0', y_axis='1', speed='30')
    lv.lamp((ex0 + 256, -Y + 150, 150), (480, 520, 360), (1.45, 1.41, 1.35), fixture=None)
    lv.ent('func_static', Box((ex0 + 250, -Y + 158, 146), (ex0 + 262, -Y + 166, 158), OWN + 'glow'), noshadows='1', solid='0')
    lv.screen('rays', gui('RAY TRACING', ['Each button changes the light for', 'six seconds, then it goes back.'],
                          [('gui::shadows', 'gr_rt_shadows'), ('gui::bounce', 'gr_rt_bounce'), ('gui::reflections', 'gr_rt_reflections'),
                           ('gui::all', 'gr_rt_all'), ('NEW ZOMBIE', 'gr_rays_0'), ('CLEAN THE ROOM', 'gr_clean')]),
              (ex0, 184, 36), (ex0 + 2, 256, 90), 'east')

    # never spawned at any difficulty: dmap only writes paths for monsters of the sizes it finds in the map
    for i, cls in enumerate(('monster_zombie_maint', 'monster_demon_pinky', 'monster_demon_hellknight', 'monster_demon_trite')):
        lv.ent(cls, origin=vec(-300 + 100 * i, 0, 1), not_easy='1', not_medium='1', not_hard='1')
    lv.ent('info_player_start', origin=vec(-X + 200, 0, 1), angle='0')
    lv.ent('target_sessionCommand', name='gr_restart', origin=vec(0, 0, 64), command='devmap ' + MAP)
    # Items that hand out their content whenever the script triggers them. "no_respawn" keeps them after the first time;
    # target_give would leave one more item in the level each time.
    lv.ent('d3r_goreroom_weapons', name='gr_weapons', origin=vec(0, 0, 8), no_respawn='1')
    lv.ent('d3r_goreroom_ammo', name='gr_ammo', origin=vec(0, 32, 8), no_respawn='1')
    lv.ent('d3r_goreroom_health', name='gr_health', origin=vec(0, 64, 8), no_respawn='1')
    return lv


LAMP = (1.25, 1.23, 1.19)
KEY = (1.45, 1.43, 1.39)
PEN = (1.45, 1.43, 1.39)
DIM = (1.45, 1.45, 1.47)
FILL = (0.55, 0.55, 0.555)
# name: colour, roughness, metalness
BALLS = {'chrome': ((0.95, 0.95, 0.96), 0.0, 1), 'brushed': ((0.95, 0.95, 0.96), 0.2, 1), 'gold': ((1.0, 0.76, 0.33), 0.08, 1),
         'red': ((0.55, 0.03, 0.02), 0.08, 0), 'black': ((0.02, 0.02, 0.02), 0.0, 0), 'matte': ((0.7, 0.7, 0.7), 0.9, 0)}


def spots_of():
    """(function, slot, origin, angle, monsters) of every button that puts monsters into a bay"""
    for i, (key, _, _, buttons) in enumerate(BAYS):
        x = -HALL_X + BAY_W * i + PILLAR_W + (BAY_W - PILLAR_W) / 2
        for n, (_, spots) in enumerate(buttons):
            if spots:
                yield 'gr_%s_%d' % (key, n), key, 270, [(c, x + dx, SPOT_Y + dy, 1) for c, dx, dy in spots]
    for n, cls in enumerate(('monster_zombie_tshirt_bald', 'monster_demon_imp')):
        yield 'gr_stairs_%d' % n, 'stairs', 90, [(cls, -HALL_X + 384, -HALL_Y - 300, 97)]
    yield 'gr_rays_0', 'rays', 180, [('monster_zombie_labcoat_skinny', HALL_X + 16 + 640, 0, 2)]


def script():
    s = [HEAD, '''
// Monsters that stand still and take it. Pain, wounds and death stay as they are, only the waking up is gone.''']
    for o in STILL:
        s.append('object gr_%s : %s {\n\tvoid wait_for_enemy();\n\tvoid wake_on_enemy();\n\tboolean checkForEnemy( float use_fov );\n};' % (o, o))
        s.append('void gr_%s::wait_for_enemy() {\n\tstopMove();\n\twhile( 1 ) {\n\t\tclearEnemy();\n\t\twaitFrame();\n\t}\n}' % o)
        s.append('void gr_%s::wake_on_enemy() {\n}' % o)
        s.append('boolean gr_%s::checkForEnemy( float use_fov ) {\n\treturn false;\n}\n' % o)
    screens = ['gr_gui_' + k for k in [b[0] for b in BAYS] + ['stairs', 'live', 'rays']]
    s.append('float gr_live_next;\nfloat gr_live_busy;\nfloat gr_rt_busy;\n')
    s.append('''
// A body stays for good (g_keepCorpses), so making room for the next one needs the setting off for a moment.
void gr_remove( string name ) {
	entity old = sys.getEntity( name );
	string keep;
	if ( old ) {
		keep = sys.getcvar( "g_keepCorpses" );
		sys.setcvar( "g_keepCorpses", "0" );
		old.remove();
		sys.setcvar( "g_keepCorpses", keep );
	}
}

void gr_put( string name, string class, string brain, string place, string angle ) {
	sys.setSpawnArg( "name", name );
	sys.setSpawnArg( "origin", place );
	sys.setSpawnArg( "angle", angle );
	if ( brain != "" ) {
		sys.setSpawnArg( "scriptobject", brain );
	}
	sys.spawn( class );
}
''')
    slots = {}
    for _, slot, _, mons in spots_of():
        slots[slot] = max(slots.get(slot, 0), len(mons))
    first = {}
    for func, slot, angle, mons in spots_of():
        first.setdefault(slot, func)
        # a second press before the first one is done would make two entities of one name, and that ends the level
        s.append('%svoid %s() {\n\tif ( gr_busy_%s ) {\n\t\treturn;\n\t}\n\tgr_busy_%s = 1;'
                 % ('float gr_busy_%s;\n' % slot if first[slot] == func else '', func, slot, slot))
        s += ['\tgr_remove( "gr_%s_m%d" );' % (slot, i) for i in range(slots[slot])]
        s.append('\tsys.wait( 0.1 );')
        for i, (cls, x, y, z) in enumerate(mons):
            s.append('\tgr_put( "gr_%s_m%d", "%s", "gr_%s", "%s", "%d" );' % (slot, i, cls, OBJECT_OF.get(cls, 'monster_zombie'), vec(x, y, z), angle))
        s.append('\tgr_busy_%s = 0;\n}\n' % slot)
    # the pen: the oldest one makes room when there are too many
    for n, (_, classes) in enumerate(LIVE):
        s.append('void gr_live_%d() {\n\tif ( gr_live_busy ) {\n\t\treturn;\n\t}\n\tgr_live_busy = 1;' % n)
        for i, cls in enumerate(classes):
            x, y = HALL_X / 2 + (0 if len(classes) == 1 else 130 * (i - 2)), -HALL_Y - 860
            s += ['\tgr_remove( "gr_live_m" + gr_live_next );', '\tsys.wait( 0.1 );',
                  '\tgr_put( "gr_live_m" + gr_live_next, "%s", "", "%s", "90" );' % (cls, vec(x, y, 1)),
                  '\tgr_live_next = gr_live_next + 1;', '\tif ( gr_live_next >= %d ) {\n\t\tgr_live_next = 0;\n\t}' % MAX_LIVE]
        s.append('\tgr_live_busy = 0;\n}\n')
    s.append('void gr_live_clear() {\n\tif ( gr_live_busy ) {\n\t\treturn;\n\t}\n' + '\n'.join('\tgr_remove( "gr_live_m%d" );' % i for i in range(MAX_LIVE)) + '\n}\n')

    def tell(key, text, where=screens):
        return '\n'.join('\t\t$%s.setGuiParm( "%s", "%s" );' % (g, key, text) for g in where)
    s.append('void gr_show_slow() {\n\tif ( sys.getcvar( "timescale" ) == "1" ) {\n%s\n\t} else {\n%s\n\t}\n}\n'
             % (tell('slow', 'SLOW MOTION'), tell('slow', 'NORMAL SPEED')))
    s.append('void gr_slow() {\n\tif ( sys.getcvar( "timescale" ) == "1" ) {\n\t\tsys.setcvar( "timescale", "0.25" );\n\t} else {\n'
             '\t\tsys.setcvar( "timescale", "1" );\n\t}\n\tgr_show_slow();\n}\n')
    s.append('void gr_show_scalpel() {\n\tif ( sys.getcvar( "g_tearMouse" ) == "0" ) {\n%s\n\t} else {\n%s\n\t}\n}\n'
             % (tell('scalpel', 'TAKE SCALPEL', ['gr_gui_cutting']), tell('scalpel', 'PUT IT AWAY', ['gr_gui_cutting'])))
    s.append('void gr_scalpel() {\n\tif ( sys.getcvar( "g_tearMouse" ) == "0" ) {\n\t\tsys.setcvar( "g_tearMouse", "1" );\n\t} else {\n'
             '\t\tsys.setcvar( "g_tearMouse", "0" );\n\t}\n\tgr_show_scalpel();\n}\n')
    # not in the middle of the six seconds: the player's own settings have to come back first
    s.append('void gr_clean() {\n\twhile( gr_rt_busy ) {\n\t\tsys.waitFrame();\n\t}\n\tsys.setcvar( "timescale", "1" );\n\tsys.setcvar( "g_tearMouse", "0" );\n\tsys.trigger( $gr_restart );\n}\n')
    # Ray tracing on and off. The settings are the player's own and get saved, so each one goes back to what it was.
    rt = [('shadows', '2004 SHADOWS', [('r_vkShadowSoftness', '0')]), ('bounce', 'FULL BOUNCE LIGHT', [('r_vkGIIntensity', '1')]),
          ('reflections', 'NO REFLECTIONS', [('r_vkReflections', '0')])]
    # Bounced light goes the other way: at the strength of the game's dark look (0.1, squared) nobody sees it go.
    rt.append(('all', 'NONE OF IT', rt[0][2] + [('r_vkGIIntensity', '0')] + rt[2][2]))
    for key, off, cvars in rt:
        s.append('void gr_rt_%s() {' % key)
        s += ['\tstring old%d = sys.getcvar( "%s" );' % (i, c) for i, (c, _) in enumerate(cvars)]
        s.append('\tif ( gr_rt_busy ) {\n\t\treturn;\n\t}\n\tgr_rt_busy = 1;')
        s += ['\tsys.setcvar( "%s", "%s" );' % c for c in cvars]
        s += [tell(key, 'SIX SECONDS ...', ['gr_gui_rays']), '\tsys.wait( 6 );']
        s += ['\tsys.setcvar( "%s", old%d );' % (c, i) for i, (c, _) in enumerate(cvars)]
        s += [tell(key, off, ['gr_gui_rays']), '\tgr_rt_busy = 0;', '}\n']
    s.append('void main() {\n\tsys.waitFrame();\n\tsys.trigger( $gr_weapons );\n\t$gr_weapons.hide();\n\t$gr_ammo.hide();\n\t$gr_health.hide();\n\tsys.setcvar( "timescale", "1" );\n\tsys.setcvar( "g_tearMouse", "0" );')
    s += [tell(key, off, ['gr_gui_rays']) for key, off, _ in rt]
    s.append('\tgr_show_slow();\n\tgr_show_scalpel();')
    s += ['\tthread %s();\n\tsys.wait( 0.2 );' % f for f in first.values()]
    s.append('\t// health and ammunition refill themselves; ammo comes seldom, because the HUD lists it each time\n\tfloat i;\n\twhile( 1 ) {\n\t\tsys.trigger( $gr_ammo );\n\t\tfor ( i = 0; i < 20; i++ ) {\n\t\t\tsys.trigger( $gr_health );\n\t\t\tsys.wait( 0.5 );\n\t\t}\n\t}\n}\n')
    return '\n'.join(s)


def materials(d3r):
    m = [HEAD]
    # Darker than the original. Walls that are lit whiter than white look burnt, and where the shock wave of a rocket copies
    # the picture such a wall turns into a flat grey patch.
    m.append(TILE + '\n{\n\tqer_editorimage textures/lab/medtile01.tga\n' + (
        '\tpbrMap d3r/textures/lab/medtile01_orm.tga\n\tbumpmap d3r/textures/lab/medtile01_n.tga\n'
        '\t{ blend diffusemap map d3r/textures/lab/medtile01_d.tga color 0.5, 0.5, 0.5, 1 }\n}\n' if d3r else
        '\tbumpmap heightmap( textures/lab/medtile01_b.tga, 3 )\n\tspecularmap textures/lab/medtile01_s.tga\n'
        '\t{ blend diffusemap map textures/lab/medtile01_d.tga color 0.5, 0.5, 0.5, 1 }\n}\n'))

    def mat(name, color, rough, metal, extra=''):
        c = ', '.join('%.2f' % v for v in color)
        shine = ', '.join('%.2f' % (v if metal else 0.25 * (1 - rough)) for v in color)
        m.append('%s\n{\n\tpbrParms %s %s\n%s\tbumpmap _flat\n\t{ blend diffusemap map _white color %s, 1 }\n\t{ blend specularmap map _white color %s, 1 }\n}\n'
                 % (name, rough, metal, extra, c, shine))
    mat(OWN + 'white', (0.5, 0.5, 0.49), 0.8, 0)
    mat(OWN + 'grey', (0.16, 0.16, 0.17), 0.7, 0)
    mat(OWN + 'red', (0.62, 0.05, 0.04), 0.8, 0)
    mat(OWN + 'green', (0.08, 0.45, 0.09), 0.8, 0)
    mat(OWN + 'frame', (0.10, 0.10, 0.11), 0.5, 0)
    mat(OWN + 'polished', (0.03, 0.03, 0.035), 0.03, 0)
    # no "mirror" keyword: that would draw the room a second time. A smooth metal wall makes the renderer trace rays.
    mat(OWN + 'mirror', (0.96, 0.96, 0.96), 0.0, 1)
    m.append(OWN + 'glow\n{\n\tnoshadows\n\tbumpmap _flat\n\tdiffusemap _white\n\t{ blend add map _white rgb 1 }\n}\n')
    mat('models/d3r/goreroom/ball', (0.7, 0.7, 0.7), 0.9, 0, '\tdiscrete\n')
    for name, (color, rough, metal) in BALLS.items():
        mat('models/d3r/goreroom/ball_' + name, color, rough, metal)
    return '\n'.join(m)


def skins():
    return HEAD + '\n'.join('skin d3r/goreroom/%s { models/d3r/goreroom/ball models/d3r/goreroom/ball_%s }' % (n, n) for n in BALLS) + '\n'


def defs():
    weapons = 'weapon_fists,weapon_pistol,weapon_shotgun,weapon_machinegun,weapon_chaingun,weapon_handgrenade,weapon_plasmagun,weapon_rocketlauncher,weapon_bfg,weapon_chainsaw,weapon_flashlight'
    ammo = {'shells': 100, 'bullets': 100, 'rockets': 50, 'cells': 200, 'grenades': 20, 'bfg': 16, 'clip': 200, 'belt': 200}
    return HEAD + '''
entityDef d3r_goreroom_weapons {
	"spawnclass"	"idItem"
	"model"			"models/items/grenade_ammo/grenade.lwo"
	"inv_weapon"	"%s"
}

entityDef d3r_goreroom_health {
	"spawnclass"	"idItem"
	"model"			"models/items/grenade_ammo/grenade.lwo"
	"inv_health"	"100"
	"inv_armor"		"125"
}

entityDef d3r_goreroom_ammo {
	"spawnclass"	"idItem"
	"model"			"models/items/grenade_ammo/grenade.lwo"
%s}
''' % (weapons, ''.join('\t"inv_ammo_%s"\t"%d"\n' % a for a in ammo.items()))


def ball(radius=16.0, seg=48, rings=24, wedge=2):
    """a sphere as an ASE model, wound the way 3ds Max does it. It is cut into wedges of less than 128 triangles that stay
    apart (the material is "discrete"): such small meshes the renderer never simplifies (r_vkLodMinTriangles). A simplified
    ball is drawn a little inside the one that the shadow rays hit, and gets dark spots."""
    o = ['*3DSMAX_ASCIIEXPORT 200', '*MATERIAL_LIST {', '*MATERIAL_COUNT 1', '*MATERIAL 0 {', '*MAP_DIFFUSE {',
         '*BITMAP "//base/models/d3r/goreroom/ball.tga"', '*UVW_U_OFFSET 0', '*UVW_V_OFFSET 0', '*UVW_U_TILING 1', '*UVW_V_TILING 1',
         '}', '}', '}']
    for first in range(0, seg, wedge):
        v, t, f = [], [], []
        for r in range(rings + 1):
            for s in range(first, first + wedge + 1):
                th, ph = math.pi * r / rings, 2 * math.pi * (s % seg) / seg
                v.append((math.sin(th) * math.cos(ph), math.sin(th) * math.sin(ph), math.cos(th)))
                t.append((s / seg, 1 - r / rings))
        for r in range(rings):
            for s in range(wedge):
                a, b = r * (wedge + 1) + s, (r + 1) * (wedge + 1) + s
                f += ([(a, b, a + 1)] if r else []) + ([(a + 1, b, b + 1)] if r < rings - 1 else [])
        o += ['*GEOMOBJECT {', '*NODE_NAME "ball%d"' % first, '*NODE_TM {', '*TM_ROW0 1 0 0', '*TM_ROW1 0 1 0', '*TM_ROW2 0 0 1',
              '*TM_ROW3 0 0 0', '}', '*MESH {', '*TIMEVALUE 0', '*MESH_NUMVERTEX %d' % len(v), '*MESH_NUMFACES %d' % len(f), '*MESH_VERTEX_LIST {']
        o += ['*MESH_VERTEX %d %.4f %.4f %.4f' % (i, *[radius * c for c in p]) for i, p in enumerate(v)]
        o += ['}', '*MESH_FACE_LIST {']
        o += ['*MESH_FACE %d: A: %d B: %d C: %d AB: 1 BC: 1 CA: 1 *MESH_SMOOTHING 1 *MESH_MTLID 0' % (i, *p) for i, p in enumerate(f)]
        o += ['}', '*MESH_NUMTVERTEX %d' % len(t), '*MESH_TVERTLIST {']
        o += ['*MESH_TVERT %d %.4f %.4f 0' % (i, *p) for i, p in enumerate(t)]
        o += ['}', '*MESH_NUMTVFACES %d' % len(f), '*MESH_TFACELIST {'] + ['*MESH_TFACE %d %d %d %d' % (i, *p) for i, p in enumerate(f)]
        o += ['}', '*MESH_NORMALS {']
        for i, p in enumerate(f):
            o.append('*MESH_FACENORMAL %d %.4f %.4f %.4f' % (i, *v[p[0]]))
            o += ['*MESH_VERTEXNORMAL %d %.4f %.4f %.4f' % (k, *v[k]) for k in p]
        o += ['}', '}', '*MATERIAL_REF 0', '}']
    return '\n'.join(o + [''])


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('out')
    a.add_argument('--compiled', help='folder with the .proc, .cm and .aas files that dmap wrote')
    a.add_argument('--d3r', action='store_true', help='take the tile of the D3R texture mod; the pack then belongs into the D3R folder')
    a = a.parse_args()
    lv = build()
    files = {'maps/%s.map' % MAP: lv.text(), 'maps/%s.script' % MAP: script(), 'def/zz_%s.def' % MAP: defs(),
             'materials/zz_%s.mtr' % MAP: materials(a.d3r), 'skins/zz_%s.skin' % MAP: skins(), 'models/d3r/goreroom/ball.ase': ball()}
    files.update(lv.guis)
    if a.compiled:
        for f in sorted(os.listdir(a.compiled)):
            if f.startswith(MAP + '.') and f.rsplit('.', 1)[1] in ('proc', 'cm') or '.aas' in f and f.startswith(MAP + '.'):
                with open(os.path.join(a.compiled, f), 'rb') as h:
                    files['maps/' + f] = h.read()
    with zipfile.ZipFile(a.out, 'w', zipfile.ZIP_DEFLATED) as z:
        for name, data in files.items():
            z.writestr(name, data)
    print('%s: %d files' % (a.out, len(files)))


if __name__ == '__main__':
    main()
