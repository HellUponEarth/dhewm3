#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Builds the high detail Mars City props: python3 build.py WORKDIR [scale] [prop ...] [--game DIR]

WORKDIR must lie outside the repository; scale divides the texture sizes (4 = quick test). Without props it builds all.
Needs Python packages bpy, numpy, scipy and pillow. The files end up in WORKDIR/mod.
Props that move with the game's animations (chair2, pda, the weapons, swinglight_long, storagecabinet) take their joints from the player's own
copy of Doom 3: DIR is the folder that holds base. Nothing else of the game is read.
"""
import importlib, os, subprocess, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.dirname(HERE), os.path.join(os.path.dirname(HERE), 'monster')]
D = 'models/mapobjects/doors/'; GUI, GUI2, GLOW, LOCK = 'textures/common/entitygui', 'textures/common/entitygui2', D+'mcitydoorframeglow', D+'doorlocklightg'
SLATE, SAND = (62, 70, 80), (122, 116, 100)

def lights(small):
    """the panels that the game draws: sign glow, lock lights, screens, as (material, x0, x1, y, z0, z1, uv v0)"""
    for y in (-1, 1):
        yield GLOW, -14.1, 13.5, y*6.42, 116, 124.5, 0
        yield LOCK, -43.1, -34.8, y*6.2, 81.6, 88.6, .5
        if small:
            for z in (50.2, 66.2, 82.2): yield LOCK, 35.5, 38.8, y*6.2, z, z+1.1, .5
        else: yield (GUI if y < 0 else GUI2), 39.8, 53.3, y*6.5, 60, 72.2, 0

FILE = 'models/mapobjects/filecabinet1'; CRATE = 'models/mapobjects/shipping_crates/shipping_crates'
CRATE_SKINS = {'': None}
CRATE_PAINT = {'': (92, 91, 70)}

def print_crate(z0, z1):
    """lettering on the four sides"""
    o, w, top = (206, 132, 44), (170, 170, 160), z1-8
    for s in ('+x', '-x'): yield from [('UAC', s, -11.5, top-5, 6.4, o), ('4109', s, 12, top-4.6, 5.4, o), ('TOP SECRET', s, -4.4, top-14.4, 3.8, o), ('HANDLE WITH CARE', s, 10.6, top-20.6, 1.3, w), ('MAX LOAD 1200 KG', s, 10.6, top-23, 1.3, w), ('WARNING', s, -1.6, z0+13.4, 2.3, o)]
    for s in ('+y', '-y'): yield from [('UAC', s, 0, top-5, 6.4, o), ('SECURITY', s, 0, top-14, 4.2, o), ('CLEARANCE 6', s, 0, top-19.6, 3.4, o), ('WARNING', s, -1.6, z0+13.4, 2.3, o)]

CHAIR = 'models/mapobjects/chairs/modchair/'
FLARES = {'textures/sfx/flare': (.93, .82, .38), 'textures/sfx/flare2': (.45, .59, .86), 'textures/sfx/flare3': (.45, .59, .86), 'textures/sfx/flare_cv': (.2, .4, .9), 'textures/sfx/flare_cv2': (.2, .4, .9)}   # colour of the glow around the rack's screens
FEET = lambda x, y: [([(y+s*a, z) for a, z in ((2, 4), (12, 0), (12, 1), (2, 5))][::s], x-2, x+2) for s in (1, -1)]

DBOX, DSM, JAR, FILL = 'models/mapobjects/lab/diamondbox/diamondbox', 'models/mapobjects/lab/diamondbox/diamondbox_sm', 'models/mapobjects/lab/plasticjar2/plasticjar2', 'models/mapobjects/filler/'
DRUM, ITEM = 'models/mapobjects/fuel_barrel/exp_barrel', 'models/items/'
JAR1 = 'models/mapobjects/lab/plasticjar1/plasticjar1'; DELSOLID = [((-2, -40, 0), (2, 48, 128)), ([(-48, 32), (-40, 16), (-40, 104), (-48, 96)], -2, 2)]
Y1, K1, BLK = (214, 196, 40), (22, 22, 22), '\u2588'
PANEL = 'models/mapobjects/d3r/'
JUMBO = D+'jumbodoor/jumbodoor'
HANGAR = dict(size=2048, turn=True, rusty=1.6, skins={'': None}, old=None, paint={'': (50, 68, 84)}, frame=(84, 88, 88), lamp=(206, 210, 206), look=dict(accent=(168, 172, 168)))
DESK = dict(skins={'': None}, old=None, paint={'': (84, 86, 90)}, frame=(108, 110, 110), lamp=(176, 180, 168), look=dict(accent=(206, 118, 32), plain=3))
WALL = dict(rusty=1.1, solid=[((-1, 1, 1), (0, 2, 2))], skins={'': None}, old=None)
STRIP = ['textures/base_light/striplight2'+x for x in ('_ed', '_ed_noshadow', '_break', '_dirty', '_dirty_break')]
ALARMS = (('BUS A/UNDERVOLT', 'BUS B/UNDERVOLT', 'XFMR 1/TEMP HIGH', 'XFMR 2/TEMP HIGH', 'BKR 52-1/TRIP', 'BKR 52-2/TRIP', 'GROUND/FAULT'), ('BUS C/UNDERVOLT', 'BUS D/UNDERVOLT', 'BATTERY/LOW', 'CHARGER/FAIL', 'FAN 1/STOPPED', 'FAN 2/STOPPED', 'SPARE/-'), ('PUMP/PRESSURE', 'COOLANT/LOW', 'FEEDER 3/OVERLOAD', 'FEEDER 4/OVERLOAD', 'DOOR/OPEN', 'TEST/LAMPS', '/'))
SKM = 'models/mapobjects/skmachines/'
AIRLOCK = dict(size=2048, rusty=1.8, skins={'': None}, old=None, paint={'': (168, 118, 26)}, frame=(84, 84, 72), lamp=(214, 206, 178), glow=(.5, .46, .36), look=dict(accent=(44, 52, 40)))
DR2 = dict(size=2048, rusty=1.7, mirror=True, old=D+'techdoor2/techdr2lft', skins={'': None, **{'_'+k: 'skins/techdr2lft_'+k for k in ('red', 'reddirt', 'mcu', 'cop')}, '_so': 'skins/sotechdr2lft'}, paint={'': (48, 64, 78), '_red': (112, 32, 24), '_reddirt': (88, 40, 28), '_mcu': (72, 82, 56), '_cop': (104, 74, 46), '_so': (92, 88, 66)}, frame=(86, 87, 87), lamp=(124, 122, 108), look=dict(accent=(178, 128, 26)))
def label(z, at=0):
    """warning label on the jar's front: yellow blocks with print on top"""
    return [(BLK*4, '-y', at, z, 3.1, Y1), ('CAUTION', '-y', at-.5, z+.85, .62, K1), ('LABOR B', '-y', at-.4, z+.1, .5, K1), ('MARS CITY 04-1187', '-y', at, z-.55, .3, K1), ('KEEP CONTAINER CLOSED', '-y', at, z-.95, .24, K1)]

UTIL = 'models/mapobjects/utility/'
BINTEXT = [('PRESS', s, k*-14.5, 14.0, 2.4, (150, 154, 150)) for s, k in (('+x', 1), ('-x', -1))]+[('WASTE', '-y', 0, 4.4, 1.3, (150, 154, 150))]
def RED_PLATES(*a): import delta; return delta.red_plates(*a)
def HAZARD(*a): import cabin; return cabin.hazard(*a)
def STRIPES(*a): import delta; return delta.stripes(*a)

INK, PALE, ORANGE = (24, 24, 24), (196, 196, 190), (206, 116, 44)
def hazard(v, P, pc):
    """black diagonal stripes above and below the airlock door's lettering. The game turns this leaf over, so the lettering is upside down here"""
    x, y, z = P.T; run = 89.6*np.arctan2(-x, y); on = (np.hypot(x, y) > 88.5) & (run > 30.5) & (run < 74) & (np.abs(z) > 14.2) & (np.abs(z) < 20) & (np.modf((run+z)/7+50)[0] < .5)
    return np.where(on[:, None], np.array([.012, .012, .012], 'f4'), pc)
def laptop_print():
    """letters on the keys, in the places that office.laptop() gives them, and the name on the lid"""
    for k, (n, row) in enumerate(((14, 'EFFFFFFFFFFFFF'), (14, '`1234567890-=<'), (13, '>QWERTYUIOP[]'), (12, '^ASDFGHJKL;#'), (11, '^ZXCVBNM,.^'))):
        if k: yield from ((c, '+z', -8.0+(i+.5)*10.9/n-.16, 2.86-k*.92-.25, .3, PALE) for i, c in enumerate(row))
    for k, row in enumerate(('789', '456', '123')): yield from ((c, '+z', 3.86+i*.82, 2.86-(k+2)*.92-.25, .3, PALE) for i, c in enumerate(row))
    yield from (('UAC', '+y', 0, 19.9, 1.9, ORANGE), ('FIELD UNIT 023', '+y', 0, 11.4, .6, ORANGE), ('PROPERTY OF UNION AEROSPACE CORP', '+y', 0, 10.4, .3, PALE))
def phone_print():
    """digits and line names on the telephone's keys"""
    for r, row in enumerate(('123', '456', '789', '*0#')): yield from ((c, '+z', -6.25+i*1.55, -.36-r*1.42, .62, INK) for i, c in enumerate(row))
    yield from ((t, '+z', -.15, .06-r*1.27, .4, INK) for r, t in ((0, 'HOLD'), (4, 'MUTE')))
    yield from (('MARS CITY', '+z', -6.0, -6.85, .4, PALE), ('EXT 4117', '+z', 5.9, -6.9, .42, PALE))
# things that people hold or sit on: the game's file whose joints they take, then how our model fits on them: turn, move, scale, gui, joints of the parts.
# Move None: on the last joint. Joints and muzzle flashes come from the player's copy of the game, game.py
HELD_CHAIR = ('models/md5/props/soft_desk_chair2.md5mesh', [[1, 0, 0], [0, 0, 1], [0, -1, 0]], (-.1601, .8, -1.2411), 1.04134, None)
HELD_PDA = [('models/md5/items/pda_world/worldpda.md5mesh', [[-.60832, .37545, .69928], [.72757, .61585, .30228], [-.31716, .69265, -.6478]], (2.5021, -1.7128, 6.8392), .61626, GUI2),
            ('models/md5/chars/receptionist/marscity/receptioncin1_smallpda.md5mesh', [[.36367, .90552, .21859], [.88543, -.40893, .22088], [.2894, .11322, -.95049]], None, .8, GUI2)]
HELD_MG = ('models/md5/weapons/machinegun_world/worldmachinegun.md5mesh', [[.14803, -.83894, .52371], [.87401, .35878, .32769], [-.46281, .40922, .78635]], (9.0539, -19.5152, 46.7469), .84949, None, (1,))
HELD_PISTOL = ('models/md5/weapons/pistol_world/worldpistol.md5mesh', [[.89079, -.23152, .39102], [.07237, .92178, .38091], [-.44862, -.31101, .83786]], (9.9384, -19.1448, 45.8507), .90115, None, (2,))
HELD_SHOTGUN = ('models/md5/weapons/shotgun_world/worldshotgun.md5mesh', [[.00754, .92628, .37676], [-.95848, -.1007, .26677], [.28505, -.36313, .88706]], (16.3211, -20.8872, 45.8331), 1.1025, None, (1, 5, ((-2, 4.2, 3.2), (2, 10.9, 6.94))))

# file: module, function, argument, texture size, how rusty, collision boxes, extra panels, materials {variant: original names}, colours
COM = 'models/mapobjects/com/modconsole'
CONSOLE = dict(rusty=1.15, solid=[((-32, -4, 0), (32, 24, 32)), ((-32, -24, 28), (32, -4, 32)), ([(-4, 32), (24, 32), (24, 56), (14, 56), (4, 36)], -32, 32)], skins={'': None}, old=None, paint={'': (66, 74, 82)}, frame=(98, 104, 108), lamp=(110, 160, 164), glow=(.09, .36, .40), look=dict(accent=(168, 72, 20)))
WASH = 'models/mapobjects/washroom/'
PROPS = {
    'mcitydoor': dict(path=D+'mcitydoor.lwo', make=('city_doors', 'leaf'), size=2048, rusty=1.15, turn=True, mirror=True, solid=[((-32, -1.9, 0), (32, 1.9, 112))],
        cuts=[(1, 18.6), (2, 33), (2, 97), (2, 60)], skins={'': None, '_hangar': 'skins/mcitydoor_hangar'}, old=D+'mcitydoortex', paint={'': SLATE, '_hangar': (120, 84, 36)}, frame={'': (140, 148, 134), '_hangar': (104, 104, 98)}),
    'mcitydoorframegui': dict(path=D+'mcitydoorframegui.lwo', make=('city_doors', 'frame', True), size=2048, rusty=1.05, turn=True, mirror=True, solid=[((-48, -6, 0), (-32, 6, 128)), ((32, -6, 0), (64, 6, 128)), ((-32, -6, 112), (32, 6, 128))],
        cuts=[(1, -32), (1, 32), (2, 53.4), (2, 107.4)], panels=list(lights(False)), skins={'': None, '_hangar': 'skins/mcitydoorframe_hangar'}, old=D+'mcitydoorframetex', paint={'': SAND, '_hangar': (120, 84, 36)}, frame={'': (130, 136, 136), '_hangar': (100, 100, 94)}),
    'mcitydoorframe': dict(path=D+'mcitydoorframe.lwo', make=('city_doors', 'frame', False), size=2048, rusty=1.05, turn=True, mirror=True, solid=[((-48, -6, 0), (-32, 6, 128)), ((32, -6, 0), (48, 6, 128)), ((-32, -6, 112), (32, 6, 128))],
        cuts=[(1, -32), (1, 32), (2, 53.4), (2, 107.4)], panels=list(lights(True)), skins={'': None, '_hangar': 'skins/mcitydoorframe_hangar'}, old=D+'mcitydoorframetex', paint={'': SAND, '_hangar': (120, 84, 36)}, frame={'': (130, 136, 136), '_hangar': (100, 100, 94)}),
    'filecabinet1': dict(path='models/mapobjects/lab/filecabinet1/filecabinet1.lwo', make=('storage', 'cabinet'), size=2048, rusty=1.3, turn=True, solid=[((-11, -13.5, -1), (11, 14.5, 70.5))],
        skins={'': None, 'whi': 'skins/filecabinet1whi'}, old=FILE, paint={'': (98, 97, 78), 'whi': (150, 150, 140)}, frame=(110, 112, 108), decals=[('%d-%s' % (k*17+31, c), '+x', 0, 15.3+15*k, 1.1, (30, 30, 30)) for k, c in enumerate('DCBA')]),
    'shipping_crates': dict(path=CRATE+'.lwo', make=('storage', 'crate', True), size=2048, rusty=1.35, solid=[(32, 9, 0, 84.6)], skins=CRATE_SKINS, old=CRATE, paint=CRATE_PAINT, frame=(92, 98, 98), decals=list(print_crate(21.4, 84.6))),
    'shipping_crates2': dict(path=CRATE+'2.lwo', make=('storage', 'crate', False), size=2048, rusty=1.35, solid=[(32, 9, 0, 63.6)], skins=CRATE_SKINS, old=CRATE, paint=CRATE_PAINT, frame=(92, 98, 98), decals=list(print_crate(.1, 63.6))),
    'modseat': dict(path=CHAIR+'modseat.lwo', make=('seating', 'seat'), size=2048, rusty=1.1, solid=[((-16, -16, 17.8), (14, 6.3, 20.6)), ([(6.3, 17.8), (15.1, 39.8), (12.0, 40.8), (3.4, 20.1)], -16, 14), ([(15.1, 39.8), (16.5, 47.8), (13.4, 48.8), (12.0, 40.8)], -16, 14), ((-17, -2, 13.8), (15, 2, 17.8))],
        skins={'': None}, old=None, paint={'': (62, 70, 77)}, frame=(98, 104, 108)),
    'modarm': dict(path=CHAIR+'modarm.lwo', make=('seating', 'arm'), size=1024, rusty=1.1, solid=[((-2, -12, 26), (2, 12, 28)), ((-2, -2, 4), (2, 2, 26))]+FEET(0, 0), skins={'': None}, old=None, paint={'': (62, 70, 77)}, frame=(98, 104, 108)),
    'modtable': dict(path=CHAIR+'modtable.lwo', make=('seating', 'table'), size=1024, rusty=1.0, solid=[((-7.1, -15, 17.8), (7.1, 15, 20.1)), ((-8, -2, 13.8), (8, 2, 17.8)), ((-2, -2, 4), (2, 2, 13.8))]+FEET(0, 0), skins={'': None}, old=None, paint={'': (126, 131, 124)}, frame=(98, 104, 108)),
    'modcorner': dict(path=CHAIR+'modcorner.lwo', make=('seating', 'corner'), size=2048, rusty=1.0, solid=[((-22.1, -15, 17.8), (24, 15, 20.1)), ((-6, -31, 17.8), (24, -15, 20.1)), ((-23, -2, 13.8), (11, 2, 17.8)), ((7, -32, 13.8), (11, -2, 17.8)), ((-17, -2, 4), (-13, 2, 13.8)), ((7, -26, 4), (11, -22, 13.8)), ((-3, -26, 0), (21, -22, 4))]+FEET(-15, 0),
        skins={'': None}, old=None, paint={'': (126, 131, 124)}, frame=(98, 104, 108)),
    'comrack2': dict(path='models/mapobjects/cpu/comrack2.lwo', make=('machines', 'rack'), size=2048, rusty=1.0, turn=True, solid=[((-12, -19, 0), (12, 18, 94))], skins={'': None}, old=None, paint={'': (112, 108, 99)}, frame=(72, 78, 84),
        panels=[('textures/gui/remap1', -8.6, -3.7, -18.47, 39.5, 42.4, 0), ('textures/gui/remap2', -8.6, -3.7, -18.47, 32.9, 35.8, 0), ('textures/gui/remap3', -8.2, -.9, -18.47, 24.3, 28.8, 0),
                ('textures/sfx/flare', -8.6, -3.7, -18.67, 39.5, 42.4, 0), ('textures/sfx/flare2', -8.6, -3.7, -18.67, 32.9, 35.8, 0), ('textures/sfx/flare3', -8.2, -.9, -18.67, 24.3, 28.8, 0)],
        decals=[('CORE %02d' % 7, '+x', 6.1, 85.6, 1.0, (190, 150, 60)), ('HIGH VOLTAGE', '+y', 0, 27, 1.6, (190, 150, 60)), ('HIGH VOLTAGE', '-y', 0, 27, 1.6, (190, 150, 60))]),
    'diamondbox': dict(path=DBOX+'.lwo', make=('small', 'box'), size=2048, rusty=1.3, solid=[((-17.3, -25.7, 0), (17.3, 25.7, 34.7))], skins={'': None, '_red': 'skins/diamondbox_red', '_green': 'skins/diamondbox_green'}, old=DBOX+'tex',
        paint={'': (138, 78, 30), '_red': (104, 34, 24), '_green': (52, 74, 52)}, frame=(84, 88, 92), decals=[(t, s, a, z, h, (206, 198, 178)) for s in ('+x', '-x') for t, a, z, h in (('UAC', 0, 25.6, 2.2), ('FRAGILE', 0, 9.2, 1.3))]),
    'diamondbox_sm': dict(zoom=1.4, path=DSM+'.lwo', make=('small', 'box_small'), size=1024, rusty=1.3, solid=[((-12, -17.8, 0), (12, 17.8, 24))], skins={'': None, '_red': 'skins/diamondbox_sm_red', '_grn': 'skins/diamondbox_sm_grn', '_dirt': 'skins/diamondbox_sm_dirt'}, old=DSM,
        paint={'': (112, 86, 28), '_red': (104, 34, 24), '_grn': (52, 74, 52), '_dirt': (92, 60, 26)}, frame=(84, 88, 92), decals=[(t, s, a, z, h, (206, 198, 178)) for s in ('+x', '-x') for t, a, z, h in (('UAC', 0, 17.7, 1.5), ('FRAGILE', 0, 6.4, .9))]),
    'plasticjar2': dict(zoom=4, path=JAR+'.lwo', make=('small', 'jar'), size=1024, rusty=.6, plastic=True, solid=[(4, 1, 0, 12)], old=JAR, skins={'': None, 'b': 'skins/plasticjar2b', 'c': 'skins/plasticjar2c', 'o': 'skins/plasticjar2o', 'r': 'skins/plasticjar2r', 'w': 'skins/plasticjar2w'},
        paint={'': (166, 166, 159), 'b': (81, 62, 35), 'c': (184, 104, 35), 'o': (168, 168, 160), 'r': (138, 143, 143), 'w': (42, 77, 138)}, frame={'': (190, 190, 190), 'b': (56, 56, 57), 'c': (58, 57, 57), 'o': (190, 96, 47), 'r': (190, 46, 47), 'w': (32, 34, 126)}, decals=label(4.2)),
    'mkeyboard': dict(zoom=3, path=FILL+'mkeyboard.lwo', make=('small', 'keyboard'), size=2048, rusty=.9, plastic=True, solid=[([(-7, 0), (5.8, 0), (5.4, 3.4), (-7, .7)], -12.9, 12.9)], old=FILL+'mkeyboard', skins={'': None, '2': 'skins/mkeyboard2'}, paint={'': (90, 88, 70), '2': (30, 30, 31)}, frame={'': (24, 78, 82), '2': (96, 98, 100)}, lamp=(70, 190, 80), decals=[]),
    'cola1': dict(zoom=5, path=FILL+'cola1.lwo', make=('small', 'can'), size=1024, rusty=.25, solid=[(1.88, .6, 0, 6.6)], skins={'': None}, old=None, paint={'': (150, 14, 12)}, frame=(150, 150, 150), decals=[(t, s, 0, z, h, c) for s in ('+x', '-x', '+y', '-y') for t, z, h, c in (('ROBO', 3.9, .6, (232, 228, 220)), ('diet', 4.75, .42, (232, 214, 170)), (BLK*6, 3.05, .16, (232, 228, 220)), ('10 OZ', 1.6, .3, (232, 228, 220)))]),
    'foamcup': dict(zoom=6, path=FILL+'foamcup.lwo', make=('small', 'cup'), size=512, rusty=.4, plastic=True, solid=[(1.5, .5, 0, 3.7)], skins={'': None}, old=None, paint={'': (200, 198, 190)}, frame=(200, 198, 190), lamp=(206, 202, 192)),
    'emerlight1': dict(zoom=2, path='models/mapobjects/lights/emerlight1/emerlight1.lwo', make=('small', 'light'), size=1024, rusty=1.2, solid=[((-7.6, -10, -4.8), (7.6, 0, 6)), ((-19, -8.6, -5.9), (-9, 0, 4)), ((9.6, -9, -5.9), (19.2, 0, 4.5))], skins={'': None}, old=None, paint={'': (62, 70, 77)}, frame=(112, 114, 116), lamp=(104, 10, 6), glow=(.8, .2, .05),
        quads=[('textures/sfx/flare_cv', (14.7, -7.1, -1.5), (15.1, -7.0, -1.4), (15.1, -7.2, -1.0), (14.7, -7.3, -1.1)), ('textures/sfx/flare_cv2', (-14.3, -7.2, -1.5), (-13.9, -7.3, -1.5), (-13.9, -7.4, -1.1), (-14.3, -7.3, -1.1))], decals=[('EXIT POWER', '-y', 0, 2.2, .62, (200, 160, 40))]),
    'mcitydoor2l': dict(path=D+'mcitydoor2l.lwo', make=('gates', 'left'), size=2048, rusty=1.35, turn=True, mirror=True, solid=[((-56.3, -10, 0), (-10.6, 10, 119.4)), ((-10.6, -6, 0), (1.8, 6, 119.4))], cuts=[(2, 60)],
        panels=[(LOCK, -19.6, -15.1, y*10.15, 46, 49.3, .5) for y in (-1, 1)]+[(GUI, -27.5, -13.8, 10.2, 60.8, 73.3, 0), (GUI2, -27.5, -13.8, -10.2, 60.8, 73.3, 0)], skins={'': None, '_hangar': 'skins/mcitydoor2_hangar'}, old=D+'mcitydoor2tex',
        paint={'': (62, 69, 77), '_hangar': (40, 46, 50)}, frame={'': (126, 130, 120), '_hangar': (68, 68, 68)}, lamp=(196, 192, 182)),
    'mcitydoor2r': dict(path=D+'mcitydoor2r.lwo', make=('gates', 'right'), size=2048, rusty=1.35, turn=True, mirror=True, solid=[((2.6, -10, 0), (56.3, 10, 119.5)), ((-.4, 7, 0), (2.6, 10, 119.5)), ((-.4, -10, 0), (2.6, -7, 119.5))], cuts=[(2, 60)],
        skins={'': None, '_hangar': 'skins/mcitydoor2_hangar'}, old=D+'mcitydoor2tex', paint={'': (62, 69, 77), '_hangar': (40, 46, 50)}, frame={'': (126, 130, 120), '_hangar': (68, 68, 68)}),
    'mcdoor2frame': dict(path=D+'mcdoor2frame.lwo', make=('gates', 'frame'), size=2048, rusty=1.35, turn=True, mirror=True, cuts=[(2, 47.2), (2, 84.2)], skins={'': None, '_hangar': 'skins/mcitydoorframe_hangar'}, old=D+'mcitydoorframetex_white',
        solid=[((-64, -18, 119), (64, 18, 128))]+[((s*60-4, y-4, 0), (s*60+4, y+4, 119)) for s in (-1, 1) for y in (-14, 14)]+[((s*63.6-.4, -10, 0), (s*63.6+.4, 10, 119)) for s in (-1, 1)],
        panels=[(GLOW, -24.7, 24.1, y*18.3, 121.6, 126.9, 0) for y in (-1, 1)], quads=[(LOCK, *[(-s*55.9, s*b, z) for b, z in ((a, 31.9), (a+1.8, 31.9), (a+1.8, 39.8), (a, 39.8))]) for s in (-1, 1) for a in (13.3, -15.1)],
        paint={'': (76, 88, 66), '_hangar': (112, 104, 74)}, frame={'': (140, 144, 142), '_hangar': (100, 100, 94)}),
    'deskcomp': dict(zoom=2.5, path='models/mapobjects/mcity/deskcomp/deskcomp.lwo', make=('desk', 'computer'), size=1024, rusty=.6, plastic=True, solid=[([(-7.7, 0), (8, 0), (3.9, 13.9), (-5.2, 24.5)], -13.2, 13.2)], skins={'': None}, old=None, paint={'': (30, 42, 54)}, frame=(74, 82, 94), lamp=(20, 60, 20), glow=(0, .9, .05),
        panels=[], quads=[(GUI, (-13.1, -8.4, 5.5), (13.1, -8.4, 5.5), (13.1, -5.4, 24.1), (-13.1, -5.4, 24.1))]),
    'swinglight1b': dict(zoom=2, path='models/mapobjects/swinglights/swinglight1b.lwo', make=('desk', 'tube'), size=1024, rusty=1.3, solid=[((-2, -57, -77.5), (2, -4, -73.5))], skins={'': None}, old=None, paint={'': (120, 120, 116)}, frame=(118, 120, 118), glow=(1, .96, .86),
        quads=[('textures/sfx/flare', (-.3, -16, -78.1), (.3, -16, -78.1), (.3, -48, -78.1), (-.3, -48, -78.1))]),
    'laptop': dict(zoom=3, path=FILL+'laptop.lwo', make=('office', 'laptop'), size=2048, rusty=.8, plastic=True, solid=[([(-9.6, 4), (6, 4), (8.8, 26.6), (-9.6, 5.8)], -12, 12)], skins={'': None}, old=None, paint={'': (104, 104, 100)}, frame=(86, 88, 90), lamp=(30, 150, 60), glow=(.05, .8, .2),
        quads=[(GUI, (-10.6, 5.1, 6.8), (10.6, 5.1, 6.8), (10.6, 7.3, 24.4), (-10.6, 7.3, 24.4))], decals=list(laptop_print())),
    'phone': dict(zoom=3, path=FILL+'phone.ase', make=('office', 'phone'), size=1024, rusty=.8, plastic=True, solid=[([(-7.8, .3), (7.8, .3), (7.8, 7), (5.2, 8.6), (-7.4, 2)], -8.9, 8.9)], skins={'': None}, old=None, paint={'': (92, 95, 98)}, frame=(84, 87, 91), lamp=(206, 204, 196), decals=list(phone_print())),
    'chair2': dict(zoom=1.5, path='models/mapobjects/base/chairs/chair2.ase', make=('office', 'chair'), size=2048, rusty=.7, solid=[((-12.7, -13.9, 0), (12.7, 14.8, 19.2)), ((-9.6, 6, 19.2), (9.6, 14.8, 43.8))], skins={'': None}, old=None, paint={'': (44, 45, 47)}, frame=(112, 114, 116), lamp=(128, 142, 126), soft=True, held=[HELD_CHAIR]),
    'pda_world': dict(zoom=5, path='models/items/pda/pda_world.lwo', make=('office', 'tablet'), size=1024, rusty=.8, plastic=True, solid=[((-4.9, -7.6, 0), (4.9, 6.8, 2.4))], skins={'': None}, old=None, paint={'': (112, 108, 92)}, frame=(62, 68, 80), lamp=(190, 188, 178),
        quads=[(GUI, (-3.5, -2.7, 1.44), (3.5, -2.7, 1.44), (3.5, 5.1, 1.44), (-3.5, 5.1, 1.44))], decals=[('UAC', '+z', -3.0+.9, 5.75, .3, INK), ('PERSONAL DATA ASSISTANT', '+z', -.05, -3.63, .17, INK)], held=HELD_PDA),
    'sodamachine': dict(path=FILL+'sodamachine.lwo', make=('vending', 'soda'), size=2048, rusty=1.1, solid=[((-19, -15, 0), (20, 15, 85))], skins={'': None, 'sq': 'skins/sodamachinesq'}, old=None, paint={'': (108, 20, 14), 'sq': (52, 100, 22)}, frame=(78, 80, 82), lamp=(214, 210, 200), glow=(.35, .32, .26), quads=('vending', 'soda_panels'),
        decals=[('EXACT CHANGE', '-y', 13.7, 65.75, .5, PALE), ('PUSH', '-y', -5.8, 17.3, .7, PALE), ('NO STEP', '-y', -6, 9.7, .4, PALE)]),
    'snackmachine': dict(path=FILL+'snackmachine.lwo', make=('vending', 'snacks'), size=2048, rusty=1.05, solid=[((-26.9, -13, 0), (26.9, 21.8, 98)), ((-18, -21.5, 12), (18, -13, 98)), ((-21, 21.8, 0), (21, 29, 95)), ((-7.7, -28, 30), (7.7, -21.5, 47))], skins={'': None}, old=None, paint={'': (44, 66, 90)}, frame=(96, 98, 98), lamp=(178, 180, 172), quads=('vending', 'snack_panels'),
        decals=[('PUSH', '-y', 0, 19.4, 1.0, PALE), ('UAC', '+y', 0, 80, 5, (70, 72, 74)), ('MARS CITY CATERING', '+y', 0, 76, 1.2, (70, 72, 74)), ('5 CR', '-y', 14.5, 41, 1.6, PALE)]),
    'infokiosk2': dict(path='models/mapobjects/kiosk/infokiosk2.lwo', make=('vending', 'terminal'), size=2048, rusty=1.1, solid=[((-19, -17, 0), (19, 13.5, 92)), ((-17, -25.5, 38), (17, -17, 53))], skins={'': None}, old=None, paint={'': (108, 104, 78)}, frame=(92, 98, 104), lamp=(160, 190, 200), glow=(.10, .45, .55), quads=('vending', 'terminal_panels'),
        decals=[('UAC', '+x', -4, 57.5, 3, PALE), ('UAC', '-x', 4, 57.5, 3, PALE), ('CAUTION', '+x', -2, 36, 1.5, ORANGE), ('CAUTION', '-x', 2, 36, 1.5, ORANGE), ('INSERT ID', '-y', 11.4, 46.9, .5, INK)]),
    'deltakiosk': dict(path='models/mapobjects/deltakiosk/deltakiosk.lwo', make=('vending', 'booth'), size=2048, rusty=1.0, solid=[([(-1, 0), (21.8, 0), (21.8, 102), (-1, 102)], -1, 21.8), ([(-21.8, 0), (-1, 0), (-1, 102), (-21.8, 102)], 9, 21.8), ([(9, 0), (21.8, 0), (21.8, 102), (9, 102)], -21.8, -1)], skins={'': None}, old=None, paint={'': (62, 84, 104)}, frame=(84, 88, 92), lamp=(120, 170, 200), glow=(.12, .42, .75), quads=('vending', 'booth_panels'),
        decals=[('UAC PUBLIC INFORMATION', s, a, 36.2, 1.5, PALE) for s, a in (('+x', 0), ('+y', 0))]),
    'toolchest': dict(path=FILL+'toolchest.lwo', make=('vending', 'toolchest'), size=2048, rusty=1.6, solid=[((-20.6, -10.2, 0), (20.6, 10.6, 69.6))], skins={'': None}, old=None, paint={'': (104, 25, 20)}, frame=(88, 90, 90), lamp=(196, 190, 170),
        decals=[('MAINTENANCE', '+x', 1, 60, 3, PALE), ('MAINTENANCE', '-x', -1, 60, 3, PALE), ('07', '+x', 1, 53, 6, PALE), ('07', '-x', -1, 53, 6, PALE)]),
    'bsink': dict(zoom=1.6, path=WASH+'bsink.ase', make=('washroom', 'sink'), size=2048, rusty=.9, plastic=True, solid=[((-12.3, -26.5, 17), (12.3, 0, 22.6)), ((-8, -20, 9.4), (8, -2, 17)), ((-4.7, -13.6, 0), (4.7, 0, 9.4))], skins={'': None}, old=None, paint={'': (186, 185, 178)}, frame=(96, 98, 98), lamp=(30, 70, 130),
        look=dict(accent=(140, 24, 16), gloss=.16, stains=[((0, -9.5, 18), (2.6, 2.6, 5.5), (92, 66, 34), .75), ((0, -13, 12.9), (4.6, 4.0, 1.7), (74, 52, 28), .8), ((0, -4, 22.6), (6.5, 2.4, .8), (104, 82, 50), .5)])),
    'toilet': dict(zoom=1.3, path=WASH+'toilet.ase', make=('washroom', 'toilet'), size=2048, rusty=1.0, plastic=True, solid=[((2, -11, 0), (36, 11, 13)), ((8, -14, 13), (41, 14, 27.2)), ((0, -9.6, 0), (9.7, 9.6, 26))], skins={'': None}, old=None, paint={'': (180, 179, 171)}, frame=(138, 138, 132), lamp=(44, 66, 58),
        look=dict(accent=(34, 82, 116), gloss=.17, lamprough=.06, stains=[((23.5, 0, 15.5), (8.5, 6.6, 5.5), (88, 62, 32), .8), ((14, 0, 22), (3.4, 3, 6), (92, 70, 40), .6), ((19, 0, 0), (19, 13, 2.6), (62, 52, 38), .6)])),
    'urinal2': dict(zoom=1.5, path=WASH+'urinal2.ase', make=('washroom', 'urinal'), size=2048, rusty=1.0, plastic=True, solid=[((-8.4, -11, 2), (8.4, 0, 37)), ((-7, -19, 9), (7, -11, 16))], skins={'': None}, old=None, paint={'': (182, 181, 174)}, frame=(98, 100, 100), lamp=(30, 74, 54),
        look=dict(accent=(34, 82, 116), gloss=.17, lamprough=.5, cleanlamp=True, stains=[((0, -9.5, 10), (5.2, 6.5, 3.4), (96, 72, 30), .85), ((0, -3.2, 19), (2.4, 2.6, 10), (112, 88, 46), .6)])),
    'soap': dict(zoom=4, path=WASH+'soap.ase', make=('washroom', 'soap'), size=1024, rusty=.9, plastic=True, solid=[((-2.9, -5.1, 0), (2.9, 0, 8.8))], skins={'': None}, old=None, paint={'': (44, 142, 132)}, frame=(98, 100, 98), lamp=(196, 200, 190), look=dict(gloss=.3), decals=[('SOAP', '-y', 0, 4.35, .5, (206, 222, 214))]),
    'dryer': dict(zoom=2, path=WASH+'dryer.ase', make=('washroom', 'dryer'), size=1024, rusty=1.2, solid=[((-8.9, -9.1, 0), (9.1, 0, 11.1)), ((-7.7, -11.1, .5), (-3.5, -9.1, 4.6))], skins={'': None}, old=None, paint={'': (172, 168, 154)}, frame=(110, 112, 110), lamp=(60, 170, 80), glow=(.05, .6, .12), look=dict(accent=(168, 116, 24), stains=[((4, -8.8, 2.4), (4, 2, 3), (110, 64, 30), .5)]),
        decals=[('PUSH', '-y', -4.8, 8.6, .55, (52, 60, 58)), ('AIR-VAC 9', '-y', 1.8, 9.1, .45, (52, 60, 58))]),
    'tp': dict(zoom=3, path=WASH+'tp.ase', make=('washroom', 'paper'), size=1024, rusty=1.3, solid=[((-9.8, -7.9, 0), (9.8, 0, 9))], skins={'': None}, old=None, paint={'': (186, 182, 168)}, frame=(98, 104, 112), soft=True, look=dict(gloss=.9, stains=[((-5, -7.5, 2.5), (1.6, 2, 1.2), (120, 96, 62), .4)])),
    'clamp': dict(zoom=2, path=WASH+'clamp.ase', make=('washroom', 'clamp'), size=512, rusty=1.5, solid=[((-4.1, -2.6, 0), (4.1, .1, 3)), ((-1.6, -7.9, 0), (1.6, -2.6, 3))], skins={'': None}, old=None, paint={'': (70, 72, 74)}, frame=(82, 86, 88)),
    'trashcan01': dict(zoom=1.6, path=WASH+'trashcan01.ase', make=('washroom', 'bin'), size=2048, rusty=1.0, plastic=True, solid=[(8.4, 2.6, 0, 21.6)], skins={'': None}, old=None, paint={'': (50, 66, 68)}, frame=(80, 84, 84), lamp=(170, 164, 148),
        look=dict(accent=(150, 38, 26), lamprough=.9, stains=[((3, -2, 19), (2.4, 3, 2.5), (104, 72, 38), .7), ((-4, 3, 18), (2, 2, 2), (88, 60, 34), .6)])),
    'mop': dict(zoom=1.6, path=WASH+'mop.lwo', make=('washroom', 'mop'), size=2048, rusty=1.0, solid=[((-2.4, -2.4, 0), (3.2, 3.6, 71))], skins={'': None}, old=None, paint={'': (164, 158, 138)}, frame=(100, 102, 100), soft=True, look=dict(accent=(116, 16, 12), stains=[((0, 0, .5), (6, 6, 3.4), (84, 72, 50), .75)])),
    'mopbucket': dict(zoom=1.3, path=WASH+'mopbucket.lwo', make=('washroom', 'bucket'), size=2048, rusty=1.0, plastic=True, solid=[((-7.6, -10.1, 0), (10.8, 11, 25.9))], skins={'': None}, old=None, paint={'': (168, 138, 72)}, frame=(98, 98, 94), lamp=(74, 68, 52),
        look=dict(lamprough=.06, stains=[((1.6, 0, 3), (11, 12, 2.6), (70, 56, 36), .6), ((1.6, 0, 7), (7.4, 8.4, 4), (84, 70, 46), .7), ((7, 9, 20), (1.6, 3, 4), (96, 58, 32), .6)]), decals=[(t, s, 0, z, h, (34, 30, 24)) for s in ('+x', '-x') for t, z, h in (('\u26a0', 10.2, 4.6), ('WET FLOOR', 6.4, .9))]),
    'modconsole1': dict(path=COM+'1.lwo', make=('consoles', 'console1'), size=2048, quads=('consoles', 'screens1'), **CONSOLE),
    'modconsole2': dict(path=COM+'2.lwo', make=('consoles', 'console2'), size=2048, **CONSOLE),
    'modconsole5': dict(path=COM+'5.lwo', make=('consoles', 'console5'), size=2048, **CONSOLE),
    'modconsole4': dict(path=COM+'4.lwo', make=('consoles', 'console4'), size=4096, quads=('consoles', 'screens4'), **dict(CONSOLE, solid=[((-64, 18, 24), (-20, 64, 56)), ((-64, 36, 0), (-14, 64, 24)), ((-14, 24, 0), (12, 60, 56)), ((-20, 6, 24), (14, 30, 34)), ((12, 12, 0), (34, 34, 56)), ((25, -14, 0), (58, 12, 56)), ((36, -64, 0), (64, -12, 56)), ((14, -64, 24), (38, -14, 36))])),
    'compcart': dict(path='models/mapobjects/lab/compcart/compcart.lwo', make=('consoles', 'cart'), size=2048, rusty=1.2, solid=[((-20.4, -10.6, -3.5), (20.2, 10, 38)), ([(-10.6, 38), (9.8, 38), (9.8, 51), (4.6, 51)], -20.4, 20.2)], quads=('consoles', 'screens_cart'),
        skins={'': None}, old=None, paint={'': (112, 106, 80)}, frame=(98, 104, 108), lamp=(96, 150, 150), glow=(.08, .34, .36), look=dict(accent=(150, 44, 18)), decals=[('MIXOM 7', '-y', -6.5, 13.6, 1.3, (44, 42, 34)), ('UAC', '+x', 0, 25, 3.0, (44, 42, 34)), ('UAC', '-x', 0, 25, 3.0, (44, 42, 34))]),
    'newfridge': dict(path='models/mapobjects/lab/newfridge/newfridge.lwo', make=('furniture', 'fridge'), size=2048, rusty=1.0, plastic=True, solid=[((-20.3, -9.6, 0), (19.1, 29.6, 82.5))], skins={'': None}, old=None, paint={'': (178, 186, 194)}, frame=(112, 118, 124), lamp=(196, 200, 196), look=dict(gloss=.3), decals=[('REFRIGERATED STORAGE', '-y', 0, 62.55, .66, INK), ('KEEP CLOSED', '-y', -10, 45.6, .75, INK), ('UAC', '+y', 0, 74.6, 3.2, (70, 72, 74))]),
    'tablecart2': dict(zoom=1.3, path='models/mapobjects/lab/tablecart2/tablecart2.lwo', make=('furniture', 'small_cart'), size=2048, rusty=1.35, solid=[((-14.3, -15, -.5), (14.3, 15.1, 45.1))], skins={'': None}, old=None, paint={'': (86, 92, 78)}, frame=(138, 136, 128), lamp=(190, 182, 152)),
    'hangingmonitor': dict(zoom=1.2, path='models/mapobjects/monitors/hangingmonitor.lwo', make=('furniture', 'hang_monitor'), size=2048, rusty=1.2, solid=[((-23.3, -23.2, -30), (23.3, 26.7, 27.8))], skins={'': None}, old=None, paint={'': (122, 124, 106)}, frame=(98, 104, 106), lamp=(180, 180, 160), look=dict(accent=(176, 138, 24)), quads=('furniture', 'hang_screen')),
    'flatmonitor': dict(zoom=1.2, path='models/mapobjects/guiobjects/flatmonitor/flatmonitor.lwo', make=('furniture', 'flat_monitor'), size=2048, rusty=1.1, solid=[((-32, -4.1, -24), (32, 4.1, 24))], skins={'': None}, old=None, paint={'': (74, 80, 84)}, frame=(100, 104, 106), lamp=(120, 190, 120), look=dict(accent=(176, 82, 24)), quads=('furniture', 'flat_screen')),
    'gunrackcomp': dict(path='models/mapobjects/storagecab/gunrack/gunrackcomp.lwo', make=('furniture', 'rack'), size=2048, rusty=1.5, solid=[((-31, -8, 0), (-27, 8, 74)), ((27, -8, 0), (31, 8, 74)), ((-27, -7.8, 0), (27, 2, 5.7)), ([(-1.5, 4.4), (0, 2), (7.6, 35.1), (5.7, 35.6)], -27, 27), ((-27, -7.8, 38), (27, 2, 41.7)), ([(-1.5, 40.4), (0, 38), (4, 55.5), (2.1, 56)], -27, 27), ((-27, -7.8, 56), (27, 2, 59.7)), ([(-1.5, 58.4), (0, 56), (4, 73.5), (2.1, 74)], -27, 27)], skins={'': None}, old=None, paint={'': (70, 76, 62)}, frame=(80, 84, 84), look=dict(accent=(186, 134, 40))),
    'kitchenchair': dict(zoom=1.6, path='models/mapobjects/chairs/kitchenchair/kitchenchair.lwo', make=('furniture', 'kitchen_chair'), size=2048, rusty=.8, solid=[((-12.1, -14.6, 0), (12.1, 14.8, 44))], skins={'': None}, old=None, paint={'': (158, 160, 154)}, frame=(112, 114, 116), soft=True, look=dict(gloss=.55)),
    'ktable': dict(path=FILL+'ktable.lwo', make=('furniture', 'table'), size=2048, rusty=1.0, plastic=True, solid=[('tapered', [(13, 13, 0), (30, 29.6, 32.7), (30, 29.6, 35)])], skins={'': None}, old=None, paint={'': (142, 138, 124)}, frame=(88, 90, 92), look=dict(gloss=.38, stains=[((-14, -12, 35), (3.2, 3.2, 1), (96, 66, 36), .35), ((12, 9, 35), (5, 3.6, 1), (88, 62, 36), .25)])),
    'ceilingturret1a': dict(path='models/mapobjects/turrets/ceilingturret1a.lwo', make=('furniture', 'turret_gun'), size=2048, rusty=1.2, solid=[((-30, -10, -32), (27.2, 10, 7.2)), ((-88, -5, -20), (-30, 5, -10))], skins={'': None}, old=None, paint={'': (84, 90, 96)}, frame=(66, 68, 72), lamp=(200, 206, 210), look=dict(accent=(196, 92, 18))),
    'ceilingturret1b': dict(zoom=1.6, path='models/mapobjects/turrets/ceilingturret1b.lwo', make=('furniture', 'turret_mount'), size=1024, rusty=1.2, solid=[((-19.7, -11.2, 3), (16.7, 11.2, 15.3))], skins={'': None}, old=None, paint={'': (84, 90, 96)}, frame=(66, 68, 72), look=dict(accent=(196, 92, 18))),
    'storagecabinet': dict(path='models/md5/environments/storagecabinet.md5mesh', make=('furniture', 'locker'), rig=('furniture', 'shutter'), size=2048, rusty=1.5, skins={'': None}, old=None, paint={'': (62, 68, 60)}, frame=(78, 82, 82), lamp=(210, 150, 40), look=dict(accent=(176, 118, 30)), decals=[('UAC', '-y', 34, 88.2, 1.6, PALE), ('ARMS LOCKER', '+y', 0, 70, 3.2, (96, 98, 88))]),
    'w_machinegun': dict(zoom=3, path='models/weapons/machinegun/w_machinegun.lwo', make=('weapons', 'machinegun'), size=2048, rusty=.8, solid=[((-1.7, -12.6, 0), (1.7, 15.3, 15.6))], skins={'': None}, old=None, paint={'': (82, 82, 44)}, frame=(98, 92, 98), lamp=(200, 206, 196), look=dict(accent=(150, 26, 20)), held=[HELD_MG], decals=[('UAC', '+x', 9.4, 11.25, .6, INK)]),
    'w_pistol': dict(zoom=5, path='models/weapons/pistol/w_pistol.lwo', make=('weapons', 'pistol'), size=1024, rusty=.6, solid=[((-6.1, -1.1, 0), (7.4, 1.1, 9))], skins={'': None}, old=None, paint={'': (62, 64, 66)}, frame=(84, 86, 88), lamp=(98, 54, 28), look=dict(accent=(170, 30, 20), cleanlamp=True), held=[HELD_PISTOL]),
    'w_shotgun2': dict(zoom=3, path='models/weapons/shotgun/w_shotgun2.lwo', make=('weapons', 'shotgun'), size=2048, rusty=1.0, solid=[((-1.4, -10.8, 0), (1.4, 17.5, 9))], skins={'': None}, old=None, paint={'': (62, 58, 52)}, frame=(84, 80, 76), held=[HELD_SHOTGUN]),
    'deldoor1': dict(path=D+'deldoor1/deldoor1.lwo', make=('lift', 'leaf'), size=2048, rusty=1.35, solid=DELSOLID, skins={'': None}, old=None, paint={'': (62, 74, 77)}, frame=(80, 86, 86), lamp=(156, 156, 150), look=dict(accent=(142, 36, 20)), decals=[(t, s, y, z, h, c) for s in ('+x', '-x') for t, y, z, h, c in (('CAUTION', -6.2, 37.4, 1.7, K1), ('SLIDING DOOR', -5.4, 34.4, .9, K1), ('KEEP CLEAR', -4.6, 32.4, .9, K1), ('SECTOR ACCESS', 13.2, 78, 1.5, K1), ('07', -16.3, 80, 6, K1))]),
    'deldoor1win': dict(path=D+'deldoor1/deldoor1win.lwo', make=('lift', 'leaf_windows'), size=2048, rusty=1.35, solid=DELSOLID, skins={'': None}, old=None, paint={'': (62, 74, 77)}, frame=(80, 86, 86), look=dict(accent=(142, 36, 20))),
    'deldoor1frm': dict(path=D+'deldoor1/deldoor1frm.lwo', make=('lift', 'frame'), size=2048, rusty=1.3, mirror=True, cuts=[(2, 128)], solid=[((-16, 48, 0), (16, 64, 160)), ((-16, -64, 0), (16, -48, 160)), ((2, 40, 0), (8, 48, 128)), ((-8, 40, 0), (-2, 48, 128)), ((2, -48, 0), (8, -40, 128)), ((-8, -48, 0), (-2, -40, 128))]+[((-16, -48, 136), (16, 48, 160)), ((-8, -48, 128), (8, 48, 136))], skins={'': None}, old=None,
        quads=('lift', 'lights'), paint={'': (72, 74, 78)}, frame=(146, 146, 134), look=dict(accent=(142, 36, 20))),
    'medkit_large': dict(zoom=3, path='models/items/medkit/medkit_large.lwo', make=('supplies', 'medkit_large'), size=1024, rusty=.5, plastic=True, solid=[((-6.3, -6.2, 0), (6.3, 4.8, 18.4))], skins={'': None}, old=None, paint={'': (176, 178, 176)}, frame=(58, 60, 62), quads=('supplies', 'large_light'), look=dict(accent=(140, 10, 8)), decals=[('MEDICAL', '-y', -3.3, 11.2, .6, (60, 62, 62))]),
    'medkit_small': dict(zoom=3, path='models/items/medkit/medkit_small.lwo', make=('supplies', 'medkit_small'), size=1024, rusty=.5, plastic=True, solid=[((-6.5, -6.7, 0), (6.5, 5.8, 7.6))], skins={'': None}, old=None, paint={'': (176, 178, 176)}, frame=(58, 60, 62), quads=('supplies', 'small_light'), look=dict(accent=(140, 10, 8)), decals=[('FIRST AID', '-y', -2.2, 2.4, .6, (60, 62, 62))]),
    'plasticjar1': dict(zoom=4, path=JAR1+'.lwo', make=('supplies', 'jar'), size=1024, rusty=.5, plastic=True, solid=[(2.9, 1.2, 0, 9)], old=JAR1, skins={'': None, 'b': 'skins/plasticjar1b', 'g': 'skins/plasticjar1g', 'y': 'skins/plasticjar1y'}, paint={'': (186, 84, 36), 'b': (44, 76, 128), 'g': (58, 108, 52), 'y': (178, 146, 38)}, frame=(184, 182, 170), lamp=(206, 204, 196), decals=[(t, s, 0, z, h, K1) for s in ('+y', '-y', '+x') for t, z, h in (('SPECIMEN', 3.55, .5), ('HANDLE WITH CARE', 2.95, .22), (BLK*9, 2.35, .16), (BLK*7, 1.95, .16))]),
    'binder3': dict(zoom=3, path=FILL+'binder3.ase', make=('supplies', 'binder'), size=1024, rusty=.4, plastic=True, solid=[((-5.5, -7.5, .1), (6.3, 7.5, 4.2))], skins={'': None}, old=None, paint={'': (158, 160, 152)}, frame=(96, 98, 98), lamp=(198, 192, 174), look=dict(accent=(150, 60, 30)), decals=[('UAC RECORDS', '-x', -2, 2.1, .7, K1)]),
    'techdrpanel1': dict(zoom=2, path='models/mapobjects/guiobjects/techdrpanel1/techdrpanel1.lwo', make=('wallgear', 'panel'), size=1024, rusty=1.2, solid=[((-13.5, -1.5, -11.5), (12.5, 8, 11.4))], skins={'': None}, old=None, paint={'': (58, 62, 66)}, frame=(84, 88, 90), lamp=(170, 180, 170), quads=('wallgear', 'panel_lit')),
    'heater': dict(path='models/mapobjects/cpu/heater.lwo', make=('wallgear', 'heater'), size=2048, rusty=1.3, solid=[((-55, -9.5, -25.5), (55, .3, 26)), ((-17.5, -11.6, -4), (42.5, -9.5, 24.6))], old='models/mapobjects/cpu/heater', skins={'': None, '_y': 'skins/heater_y'}, paint={'': (50, 65, 69), '_y': (134, 108, 46)}, frame=(112, 118, 116), lamp=(186, 188, 180), look=dict(accent=(176, 112, 28))),
    'heater2': dict(path='models/mapobjects/cpu/heater2.lwo', make=('wallgear', 'heater2'), size=2048, rusty=.9, solid=[((-56, -9, -22), (56, .2, 1)), ((-49, -4, -24.2), (49, .2, -22))], old='models/mapobjects/cpu/heater2', skins={'': None, '_y': 'skins/heater2_y'}, paint={'': (168, 172, 168), '_y': (146, 118, 52)}, frame=(98, 104, 106), lamp=(196, 196, 186)),
    'pullhandle': dict(zoom=2.5, path='models/mapobjects/cpu/pullhandle.lwo', make=('wallgear', 'handle'), size=1024, rusty=1.2, solid=[((-7, -3.8, -13.3), (7.2, 0, 13.5))], skins={'': None}, old=None, paint={'': (188, 112, 22)}, frame=(98, 102, 102), lamp=(200, 202, 194), look=dict(accent=(140, 26, 14)), decals=[('PULL', '-y', 0, 6.05, .34, K1)]),
    'clip_small': dict(zoom=4, path='models/items/clip_ammo/clip_small.lwo', make=('supplies', 'clip'), size=1024, rusty=.6, solid=[((-2.2, -11, 0), (2.3, 11, 4.3))], skins={'': None}, old=None, paint={'': (62, 64, 46)}, frame=(56, 56, 58), look=dict(accent=(150, 104, 44))),
    'grenade': dict(zoom=3, path='models/items/grenade_ammo/grenade.lwo', make=('supplies', 'grenades'), size=1024, rusty=.6, solid=[((-7.1, -7.1, .1), (7.1, 7.1, 12))], skins={'': None}, old=None, paint={'': (38, 46, 26)}, frame=(44, 46, 45), look=dict(accent=(172, 132, 14))),
    'cone': dict(zoom=2, path=FILL+'cone.ase', make=('supplies', 'cone'), size=1024, rusty=.6, plastic=True, solid=[([(-7.9, -.1), (7.9, -.1), (7.9, 1.4), (2.4, 22.4), (-2.4, 22.4), (-7.9, 1.4)], -7.9, 7.9)], skins={'': None}, old=None, paint={'': (226, 104, 30)}, frame=(80, 80, 80), lamp=(206, 206, 200), look=dict(gloss=.6)),
    'marquee': dict(path='models/mapobjects/signs/marquee/marquee.lwo', make=('wallgear', 'marquee'), size=2048, rusty=1.2, solid=[((-64, -12, -13.5), (64, 0, 13))], skins={'': None}, old=None, paint={'': (54, 58, 64)}, frame=(88, 92, 96), look=dict(accent=(170, 90, 24)), quads=('wallgear', 'sign_screen')),
    'comrack': dict(zoom=1.2, path='models/mapobjects/cpu/comrack.lwo', make=('wallgear', 'comrack'), size=2048, rusty=1.0, solid=[((-11.8, -13.8, 0), (11.8, 14.2, 94))], skins={'': None}, old=None, paint={'': (148, 152, 148)}, frame=(158, 162, 158), lamp=(214, 140, 44), glow=(.9, .5, .12), look=dict(accent=(150, 44, 24))),
    'swinglight_long': dict(path='', make=('wallgear', 'long_light'), rig=('wallgear', 'lamp_rig'), size=2048, rusty=.8, skins={'': None}, old=None, paint={'': (172, 174, 168)}, frame=(150, 152, 148)),
    'monitor': dict(zoom=2.5, path=FILL+'monitor.ase', make=('wallgear', 'desk_monitor'), size=1024, rusty=.5, plastic=True, solid=[((-9.3, -4.7, 0), (9.2, 4.3, 19.6))], skins={'': None}, old=None, paint={'': (44, 58, 82)}, frame=(104, 106, 106), lamp=(190, 194, 190), look=dict(accent=(170, 24, 18)), quads=('wallgear', 'desk_picture')),
    'monitorflip': dict(zoom=2.5, path=FILL+'monitorflip.lwo', make=('wallgear', 'desk_monitor', True), size=1024, rusty=.5, plastic=True, solid=[((-9.2, -4.7, 0), (9.3, 4.3, 19.6))], skins={'': None}, old=None, paint={'': (44, 58, 82)}, frame=(104, 106, 106), lamp=(190, 194, 190), look=dict(accent=(170, 24, 18)), quads=('wallgear', 'desk_screen')),
    'controlmonitor': dict(zoom=.8, path='models/mapobjects/monitors/controlmonitor.lwo', make=('wallgear', 'control_monitor'), size=4096, rusty=.75, solid=[((-104, -20, -50), (-37, 29, 0)), ((-37.6, -28, -59.6), (76, 29.5, 0)), ((76, -16, -50), (102, 29, 0))], skins={'': None}, old=None, paint={'': (126, 131, 134)}, frame=(178, 177, 164), look=dict(accent=(190, 120, 26)),
        quads=('wallgear', 'cluster_screens'), decals=[('UAC', '-y', -54.5, -20, 5.5, (196, 198, 194)), ('X', '+y', -59, -24, 20, (120, 124, 126))]),
    # ammunition, armour and barrels
    'exp_barrel': dict(path=DRUM+'.lwo', make=('pickups', 'barrel'), size=2048, rusty=2.3, solid=[(17.6, 10.3, 0, 48)], old=DRUM, skins={'': None, '_red': 'skins/exp_barrel_red', '_blue': 'skins/exp_barrel_blue', '_white': 'skins/exp_barrel_white'}, paint={'': (158, 122, 34), '_red': (116, 30, 22), '_blue': (44, 72, 112), '_white': (168, 166, 156)}, frame=(92, 94, 96), lamp=(196, 192, 180), look=dict(accent=(204, 72, 20), print=1), decals=[('DANGER', '-x', 0, 32.05, 2.3, (236, 232, 220)), ('FLAMMABLE', '-x', 0, 28.1, 1.9, (24, 24, 24)), ('FLAMMABLE', '+x', 0, 7.9, 1.5, (150, 24, 14)), ('KEEP FIRE AWAY', '+x', 0, 6.0, .9, (24, 24, 24))]),
    'armor_shard': dict(zoom=4, path=ITEM+'armor/armor_shard.lwo', make=('pickups', 'shard'), size=1024, rusty=.4, solid=[((-1.2, -4, 0), (1.2, 2.8, 12.5))], skins={'': None}, old=None, paint={'': (52, 92, 112)}, frame=(132, 134, 136), lamp=(190, 26, 12), glow=(.95, .10, .04)),
    'clip_large': dict(zoom=3, path=ITEM+'clip_ammo/clip_large.lwo', make=('pickups', 'clips'), size=1024, rusty=.6, solid=[((-4.9, -11, 0), (4.9, 11, 4.4))], skins={'': None}, old=None, paint={'': (62, 66, 40)}, frame=(88, 90, 90), lamp=(112, 104, 48), look=dict(accent=(176, 124, 52), lamprough=.75)),
    'shells_small': dict(zoom=3, path=ITEM+'shells_ammo/shells_small.lwo', make=('pickups', 'shells_small'), size=1024, rusty=.6, solid=[((-3.7, -6.8, 0), (3.7, 7.7, 10))], skins={'': None}, old=None, paint={'': (72, 76, 52)}, frame=(110, 112, 116), lamp=(176, 132, 62), look=dict(accent=(150, 26, 18)), decals=[('12 GAUGE', '-y', 0, 4.5, 1.0, (200, 196, 180)), ('SHELLS', '+x', 4.9, 6.4, .9, (200, 196, 180)), ('SHELLS', '-x', -4.9, 6.4, .9, (200, 196, 180))]),
    'shells_large': dict(zoom=2.5, path=ITEM+'shells_ammo/shells_large.lwo', make=('pickups', 'shells_large'), size=1024, rusty=.8, solid=[((-7.8, -10, 0), (7.8, 10, 12.8))], skins={'': None}, old=None, paint={'': (70, 78, 46)}, frame=(168, 158, 140), lamp=(176, 132, 62), look=dict(accent=(150, 26, 18)), decals=[('12 GAUGE', s, a, 10.3, 1.5, K1) for s, a in (('+x', -4.6), ('-x', 4.6))]),
    'belt': dict(zoom=2, path=ITEM+'belt_ammo/belt.lwo', make=('pickups', 'belt'), size=1024, rusty=.8, solid=[((-7.6, -12.9, 0), (7.6, 10.6, 21.8))], skins={'': None}, old=None, paint={'': (70, 76, 48)}, frame=(110, 114, 96), lamp=(158, 116, 58), look=dict(accent=(190, 104, 24))),
    'bullet_small': dict(zoom=4, path=ITEM+'bullet_ammo/bullet_small.lwo', make=('pickups', 'bullets_small'), size=512, rusty=.5, solid=[((-4, -2.4, 0), (3.3, 2.4, 14.6))], skins={'': None}, old=None, paint={'': (62, 64, 66)}, frame=(70, 72, 74), lamp=(184, 126, 52), look=dict(lamprough=.32)),
    'bullet_large': dict(zoom=2.5, path=ITEM+'bullet_ammo/bullet_large.lwo', make=('pickups', 'bullets_large'), size=1024, rusty=.9, solid=[((-4.6, -12.5, 0), (4.6, 10.7, 17.7))], skins={'': None}, old=None, paint={'': (98, 98, 58)}, frame=(120, 122, 116), lamp=(176, 170, 146), decals=[('9MM', '+y', 0, 5.4, 1.5, K1), ('BALL', '+y', 0, 3.4, 1.0, K1)]+[('200 RDS', s, a, 11.5, 1.1, (196, 190, 168)) for s, a in (('+x', 4.6), ('-x', -4.6))]),
    'rocket_large': dict(zoom=2.5, path=ITEM+'rocket_ammo/rocket_large.lwo', make=('pickups', 'rockets_large'), size=1024, rusty=.7, solid=[((-11.3, -5.8, 0), (11.3, 5.8, 16.4))], skins={'': None}, old=None, paint={'': (92, 90, 66)}, frame=(116, 116, 108), lamp=(146, 134, 100), look=dict(accent=(150, 26, 18))),
    'rocket_small': dict(zoom=3, path=ITEM+'rocket_ammo/rocket_small.lwo', make=('pickups', 'rockets_small'), size=1024, rusty=.7, solid=[((-3.1, -10.4, 0), (3.1, 10.2, 16.4))], skins={'': None}, old=None, paint={'': (92, 90, 66)}, frame=(116, 116, 108), lamp=(146, 134, 100), look=dict(accent=(150, 26, 18))),
    'cells_small': dict(zoom=3, path=ITEM+'cell_ammo/cells_small.lwo', make=('pickups', 'cell'), size=1024, rusty=.5, solid=[((-8.8, -4.6, 0), (8.4, 4.6, 9.9))], skins={'': None}, old=None, paint={'': (72, 74, 76)}, frame=(92, 88, 80), lamp=(60, 130, 160), glow=(.10, .52, .68), look=dict(accent=(172, 74, 22))),
    'cells_large': dict(zoom=1.5, path=ITEM+'cell_ammo/cells_large.lwo', make=('pickups', 'cells'), size=1024, rusty=.9, solid=[((-13.6, -6.5, 0), (13, 6.5, 12)), ((13, -6.5, 10.6), (21.2, 6.5, 36.8))], skins={'': None}, old=None, paint={'': (118, 58, 32)}, frame=(98, 94, 86), lamp=(60, 130, 160), glow=(.10, .52, .68), look=dict(accent=(172, 74, 22))),
    # Mars City Underground
    'skcube': dict(path=SKM+'skcube.lwo', make=('underground', 'air_plant'), size=4096, rusty=2.0, solid=[((-25.8, -24.3, -2.4), (25.8, 25.8, 121.2))], old=SKM+'skcube', skins={'': None, **{'_'+k: 'skins/'+k for k in ('skcubered', 'skcubeyellow', 'skcubegreen', 'skcubeblue', 'skcubedirtred', 'skcubedirtgreen', 'a_skcube_03', 'a_skcube_04', 'a_skcube_05')}},
        paint={'': (120, 130, 124), '_skcubered': (124, 34, 24), '_skcubeyellow': (168, 122, 30), '_skcubegreen': (62, 82, 48), '_skcubeblue': (44, 66, 92), '_skcubedirtred': (98, 66, 52), '_skcubedirtgreen': (74, 78, 58), '_a_skcube_03': (104, 100, 82), '_a_skcube_04': (84, 78, 66), '_a_skcube_05': (74, 80, 84)}, frame=(76, 80, 82), lamp=(118, 116, 100), look=dict(accent=(150, 74, 22)),
        decals=[('UAC', '-y', -8.6, 112.1, 3.6, (222, 128, 36)), ('6836', '-y', -15.7, 68.7, 5.0, (222, 128, 36)), ('UPTAKE', '+y', 1.0, 61.0, 2.6, (206, 120, 34)), ('PULL', '-y', 0, 75.6, .9, (30, 30, 30))]+[('SERVICE', s, 0, 104.9, 1.5, (34, 36, 36)) for s in ('+x', '-x')]),
    'airlockcomp': dict(path='models/mapobjects/airlock/airlockcomp.lwo', make=('airlock', 'quarter'), size=4096, rusty=1.7, mirror='quarter', skins={'': None}, old=None, paint={'': (134, 131, 104)}, frame=(80, 82, 68), lamp=(214, 206, 178), glow=(.5, .46, .36), look=dict(accent=(48, 58, 42), plain=9),
        solid=[b for s in (1, -1) for b in ([tuple(tuple(sorted((s*p, s*q))[i] if k == 0 else (lo, hi)[i][k] for k in range(3)) for i in (0, 1)) for p, q, lo, hi in (
            (64, 88, (0, -93, -64), (0, 93, 128)), (64, 70, (0, -112, -64), (0, 112, 64)), (64, 88, (0, -112, 64), (0, 112, 128)), (53.6, 64, (0, -28, -64), (0, 28, 128)), (59, 64, (0, -34, -64), (0, 34, 128)), (56, 64, (0, -112, 80), (0, 112, 128)), (46, 56, (0, -112, 92), (0, 112, 128)))])]
        +[((-46, -112, 97), (46, 112, 128)), ((-17, -112, 90), (17, 112, 97)), ((-46, -28, 90), (46, 28, 97))]+[((-w, min(s*a, s*b), 64), (w, max(s*a, s*b), 128)) for s in (1, -1) for w, a, b in ((98.6, 112, 129), (88, 129, 146), (72, 146, 163), (50, 163, 178), (26, 178, 189))]),
    'airlockdoor': dict(path='models/mapobjects/airlock/airlockdoor.lwo', make=('airlock', 'leaf'), size=4096, rusty=1.9, skins={'': None}, old=None, paint={'': (168, 118, 26)}, frame=(84, 84, 72), lamp=(196, 132, 30), look=dict(accent=(44, 52, 40)), zones=hazard, decals=[(t, '@-89.6', -53, z, h, (10, 10, 10)) for t, z, h in (('AIRLOCK', 4.2, 8.0), ('PRESSURIZATION HAZARD', -4.2, 2.55), ('CHECK SEALS AND GAUGES', -8.6, 2.45))], solid=[('column', [(-r*np.sin(a), r*np.cos(a)) for r, a in ((78.4, u), (89.6, u), (89.6, v), (78.4, v))], -64, 64) for k in range(5) for u, v in ((k*.2864, (k+1)*.2864),)]+[((-19, 68, -64), (0, 79, 64))]),
    'airlockbrace': dict(AIRLOCK, path='models/mapobjects/airlock/airlockbrace.lwo', make=('airlock', 'brace'), solid=[((0, -76, -15.6), (3, -14, 15.6)), ((0, -14, -17), (5.5, 0, 17))]),
    'airlockvertlock': dict(AIRLOCK, path='models/mapobjects/airlock/airlockvertlock.lwo', make=('airlock', 'bolt_lock'), size=1024, solid=[((-6, 68, 0), (6, 77, 18))]),
    'airlockdoorgui': dict(AIRLOCK, path='models/mapobjects/airlock/airlockdoorgui.lwo', make=('airlock', 'door_panel'), paint={'': (134, 131, 104)}, look=dict(accent=(128, 34, 22)), solid=[('column', [(-24, -3), (-1, -3), (-1, 5), (-24, 4)], -21, 21), ('column', [(-45, -12), (-24, -3), (-24, 4), (-45, -6)], -21, 21), ('column', [(-66, -31), (-45, -12), (-45, -6), (-67, -24)], -15, 15)], quads=[(GUI, (-4.67, 4.24, -7.36), (-20.04, 4.24, -7.36), (-20.04, 4.24, 7.59), (-4.67, 4.24, 7.59))]),
    'airlockhallgui': dict(AIRLOCK, path='models/mapobjects/airlock/airlockhallgui.lwo', make=('airlock', 'wall_panel'), size=1024, paint={'': (134, 131, 104)}, look=dict(accent=(128, 34, 22)), solid=[((-5, -13, -13), (4.4, 13, 13))], quads=[(GUI, (4.72, -9.01, -8.69), (4.72, 9.48, -8.69), (4.72, 9.48, 5.38), (4.72, -9.01, 5.38))]),
    'techdr2lft': dict(DR2, path=D+'techdoor2/techdr2lft.lwo', make=('underground', 'left_leaf'), solid=[([(-64, 0), (-10, 0), (-10, 39), (10, 69), (10, 119.9), (-64, 119.9)], -2, 2)]),
    'techdr2rt': dict(DR2, path=D+'techdoor2/techdr2rt.lwo', make=('underground', 'right_leaf'), solid=[([(-10, 0), (64, 0), (64, 119.9), (10, 119.9), (10, 69), (-10, 39)], -2, 2)]),
    'techdr2frame': dict(path=D+'techdoor2/techdr2frame.lwo', make=('underground', 'kink_frame'), size=2048, rusty=1.3, mirror=True, old=D+'techdoor2/techdr2frame', skins={'': None, **{'_'+k: 'skins/techdr2frame_'+k for k in ('red', 'mcu', 'grease', 'cop')}, '_so': 'skins/sotechdr2frame'}, solid=[((-16, -64, 0), (16, -56, 128)), ((-16, 56, 0), (16, 64, 128)), ((-16, -56, 120), (16, 56, 128))], paint={v: (70, 72, 74) for v in ('', '_red', '_mcu', '_grease', '_cop', '_so')}, frame={'': (96, 98, 100), '_red': (104, 52, 40), '_mcu': (112, 116, 116), '_grease': (78, 74, 66), '_cop': (108, 84, 60), '_so': (100, 98, 88)}, lamp=(232, 222, 190)),
    # flat pictures on level walls that become models, see neo/renderer/WallPanels.h; panel = the picture's names and the size of the model
    'elec_box1': dict(WALL, zoom=1.6, path=PANEL+'elec_box1.lwo', make=('boxes', 'switch_box'), size=1024, panel=(['textures/object/elec_box1'], 28, 52), paint={'': (112, 116, 118)}, frame=(108, 112, 114), lamp=(196, 194, 182), glow=(0, 0, 0), look=dict(accent=(176, 62, 14), print=1, lamps=[((0, 9, 38), (9, 13, 43), (190, 84, 24), (.95, .34, .06))]),
        decals=[('480 V', '+x', 22.05, 42.7, 1.1, (24, 22, 20)), ('CHROMALEC', '+x', 22.2, 4.2, 1.0, (206, 206, 200)), ('MOTOR STARTER  TYPE 7', '+x', 22.2, 3.0, .5, (170, 170, 164)), ('ON', '+x', 21.6, 29.9, .9, (30, 30, 30)), ('OFF', '+x', 14.6, 36.8, .8, (30, 30, 30)), ('CB 1', '+x', 5.0, 38.4, .7, (30, 30, 30)), ('CB 2', '+x', 5.0, 30.4, .7, (30, 30, 30))]),
    'elec_box3': dict(WALL, zoom=1.3, path=PANEL+'elec_box3.lwo', make=('boxes', 'alarm_box'), size=2048, panel=(['textures/object/elec_box3'], 64, 64), paint={'': (132, 122, 112)}, frame=(116, 110, 104), lamp=(202, 198, 182), glow=(.022, .021, .017),
        look=dict(accent=(140, 22, 14), print=1, lamps=[((0, 0, 33), (9, 64, 43), (190, 24, 12), (.95, .08, .03)), ((0, 0, 24), (9, 64, 31), (30, 150, 80), (.05, .75, .30)), ((0, 22, 44.5), (9, 34.8, 49.6), (214, 140, 80), (.30, .14, .05))]),
        decals=[(t, '+x', 12.55+k*6.35, 57.2-r*4.75+o, .72, (34, 32, 30)) for r, row in enumerate(ALARMS) for k, tile in enumerate(row) for o, t in zip((.6, -.6), tile.split('/'))]+[('UAC', '+x', 51.8, 7.6, 4.2, (150, 146, 138)), ('POWER DISTRIBUTION', '+x', 51.8, 4.3, .8, (150, 146, 138)), ('MAINS', '+x', 31.6, 61.5, .8, (220, 216, 206))]+[('%d KV' % v, '+x', y, 32.3, .7, (28, 28, 28)) for v, y in zip((4, 4, 12, 12, 33, 33), (6.4, 16.0, 25.9, 37.4, 47.4, 57.1))]+[('BUS %s' % c, '+x', y, 16.15, .7, (28, 28, 28)) for c, y in zip('ABCD', (6.6, 16.6, 26.5, 37.8))]),
    # Hangar doors: four leaves and their frame. The leaves must be baked first, the frame carries copies of them
    'jumbodoortop': dict(HANGAR, path=JUMBO+'top.lwo', make=('hangar', 'top'), mirror='turned', solid=('hangar', 'SOLID_TOP'), decals=[('MAINTENANCE', '+x', 0, 4.4, 1.5, (40, 44, 46))]),
    'jumbodoorbottom': dict(HANGAR, path=JUMBO+'bottom.lwo', make=('hangar', 'bottom'), mirror='turned', solid=('hangar', 'SOLID_BOTTOM'), decals=[('UAC TM 433', '+x', 0, -3.6, 3.4, (186, 190, 190)), ('REGULATIONS REQUIRE', '+x', 0, -7.0, 1.5, (170, 174, 174)), ('USE OF CODE 3 CLEARANCE', '+x', 0, -9.2, 1.5, (170, 174, 174))]),
    'jumbodoorside': dict(HANGAR, path=JUMBO+'side1.lwo', twin=JUMBO+'side2.lwo', make=('hangar', 'side'), mirror=True, solid=('hangar', 'SOLID_SIDE')),
    'jumbodoorfrm': dict(HANGAR, path=JUMBO+'frm.lwo', make=('hangar', 'frame'), size=4096, mirror='quarter', solid=('hangar', 'SOLID_FRAME'), quads=('hangar', 'tubes'), more=('hangar', 'closed_doors'), old='textures/base_door/jumbofrm', skins={'': None, '_hangar': 'skins/jumbofrm_hangar'}, paint={'': (96, 96, 92), '_hangar': (164, 76, 26)}, frame={'': (70, 72, 72), '_hangar': (84, 62, 48)}, look=dict(accent=(150, 154, 152), plain=6)),
    # closed: nothing is removed, light shines through from behind. The fourth panel value turns it, in degrees per second
    'fan_housing': dict(WALL, late=True, path=PANEL+'fan_housing.lwo', make=('fans', 'housing'), size=1024, closed=True, panel=(['textures/decals/fanvent'], 26, 26), rusty=1.5, paint={'': (92, 84, 58)}, frame=(78, 80, 78), look={}),
    'fan_blades': dict(WALL, path=PANEL+'fan_blades.lwo', make=('fans', 'blades'), size=1024, closed=True, panel=(['textures/object/fanspin'], 22, 22, 45), rusty=1.5, paint={'': (88, 90, 84)}, frame=(78, 80, 78), look={}),
    'hangarlamp1': dict(path='models/mapobjects/hangar/hangarlamp1.lwo', make=('hangar', 'lamp'), size=2048, rusty=1.7, solid=[((-48, -17, -10), (48, 17, 0)), ((-28, -1, 0), (29.4, 1, 56.6))], skins={'': None}, old=None, quads=('hangar', 'lamp_tube'), paint={'': (74, 86, 92)}, frame=(122, 122, 114), lamp=(214, 214, 204), look=dict(accent=(178, 104, 28))),
    # the security checkpoint, the reception and the common area
    'bioscanner': dict(path='models/mapobjects/mcity/bioscanner/bioscanner.lwo', make=('checkpoint', 'scanner'), size=4096, rusty=.8, mirror=True, skins={'': None}, old=None, quads=('checkpoint', 'screens'), solid=('checkpoint', 'SOLID'), paint={'': (182, 176, 148)}, frame=(62, 60, 58), lamp=(190, 26, 18), glow=(.6, .035, .02), look=dict(accent=(92, 106, 74), plain=6)),
    'gendesk1': dict(path='models/mapobjects/tables/gendesk/gendesk1.lwo', make=('lounge', 'desk_wide'), size=2048, rusty=.9, mirror=True, solid=('lounge', 'SOLID_WIDE'), **DESK),
    'gendesk2': dict(path='models/mapobjects/tables/gendesk/gendesk2.lwo', make=('lounge', 'desk_small'), size=2048, rusty=.9, mirror=True, solid=('lounge', 'SOLID_SMALL'), **DESK),
    # bodies of the reception's desks. They are part of the levels, so they are placed by hand: level, origin, angle, cleared box, entity
    'desk_front': dict(path=PANEL+'desk_front.lwo', make=('lounge', 'reception'), size=2048, rusty=.9, mirror=True, solid=[((-1, -1, 1), (1, 1, 2))], place=[('mars_city1', (-924, -1344, 132), -90, (-948, -1408, 132, -900, -1280, 168)), ('mars_city2', (0, 0, -20), -90, (-24, -64, -20, 24, 64, 16), 'func_static_52975')], **DESK),
    'desk_wide': dict(path=PANEL+'desk_wide.lwo', make=('lounge', 'body_wide'), size=2048, rusty=.9, mirror=True, solid=[((-1, -1, 1), (1, 1, 2))], place=[(m, (-1058, -1200, 132), 0, (-1120, -1222, 132, -996, -1178, 166)) for m in ('mars_city1', 'mars_city2')], **DESK),
    'desk_small': dict(path=PANEL+'desk_small.lwo', make=('lounge', 'body_small'), size=2048, rusty=.9, mirror=True, solid=[((-1, -1, 1), (1, 1, 2))], place=[(m, (-982, -1428, 132), 180, (-1012, -1450, 132, -952, -1406, 166)) for m in ('mars_city1', 'mars_city2')], **DESK),
    'bubbler2': dict(zoom=2.5, path='models/mapobjects/lab/bubbler2/bubbler2.lwo', make=('lounge', 'fountain'), size=2048, rusty=1.1, solid=[((-8.5, 3.7, .5), (8.5, 5.6, 19.4)), ((-9, -6.2, -12.5), (9, 5.6, .6)), ((-7.4, -4.8, -19), (7.4, 5.6, -12.5))], skins={'': None}, old=None, paint={'': (38, 50, 74)}, frame=(96, 98, 98), look=dict(accent=(150, 152, 148)), decals=[('PUSH', '-y', 0, -3.05, .5, (176, 178, 176))]),
    'skoverhang': dict(path=SKM+'skoverhang.lwo', unlit=SKM+'skoverhang2.lwo', make=('service', 'arm'), turn=-1, size=4096, rusty=1.7, mirror=True, skins={'': None}, old=None, quads=('service', 'tubes'), solid=('service', 'SOLID'), paint={'': (34, 70, 76)}, frame=(82, 88, 94), lamp=(196, 194, 182), look=dict(accent=(196, 92, 34), plain=2)),
    'pipe_joint': dict(WALL, path=PANEL+'pipe_joint.lwo', make=('pipework', 'joint'), size=1024, closed=True, pipe=(['textures/object/tecpipe3grn'], 10, 4, 24), rusty=2.0, solid=[((-1, -1, -1), (1, 1, 1))], paint={'': (72, 82, 78)}, frame=(82, 74, 70), look=dict(accent=(150, 132, 60))),
    'pipe_cap': dict(WALL, path=PANEL+'pipe_cap.lwo', make=('pipework', 'cap'), size=1024, closed=True, panel=(['textures/decals/pipecap2a'], 28, 28), rusty=1.8, paint={'': (72, 82, 78)}, frame=(80, 82, 82), look=dict(accent=(150, 132, 60))),
    'striplight2': dict(WALL, path=PANEL+'striplight2.lwo', make=('boxes', 'ceiling_light'), size=1024, panel=(STRIP, 64, 24), rusty=1.25, paint={'': (52, 62, 58)}, frame=(74, 80, 78), lamp=(214, 208, 188), glow=(.92, .90, .80), look=dict(broken=(1, 1, 1), hole=(31, 12.5, 11)), decals=[('TK 107', '+x', 25, 22.0, 1.1, (150, 152, 144)), ('NO.', '+x', 54, 22.0, 1.0, (150, 152, 144))]),
    # ---- parts of most levels ----
    'tecknob2': dict(zoom=2.5, path=UTIL+'tecknob2/tecknob2.lwo', make=('station', 'valve_small'), size=1024, rusty=1.3, solid=[((-6, -6, 0), (6, 6, 19.8))], skins={'': None, '_dirt': 'skins/tecknob2dirt'}, old=None, paint={'': (74, 80, 82), '_dirt': (70, 58, 46)}, frame=(62, 66, 68), lamp=(150, 154, 146), look=dict(accent=(150, 40, 24)), decals=[('PRS 06', '-y', .1, 14.05, .8, (20, 20, 20))]),
    'tecknob1': dict(zoom=1.8, path=UTIL+'tecknob1/tecknob1.lwo', make=('station', 'valve_big'), size=2048, rusty=1.25, solid=[((-12, -12, 0), (12, 12, 31.4)), ((-14.6, -6.2, 0), (14.6, 6.2, 10.4))], skins={'': None, '_yel': 'skins/tecknob1yel'}, old=None, paint={'': (100, 108, 108), '_yel': (150, 74, 18)}, frame=(84, 90, 90), lamp=(150, 154, 150), look=dict(accent=(150, 40, 24)), decals=[(t, s, 0, z, h, c) for s in ('-y', '+y') for t, z, h, c in (('MIXOM', 15.0, .5, (30, 30, 30)), )]),
    'cagelight': dict(zoom=3, path='models/mapobjects/lights/cagelight/cagelight.lwo', make=('station', 'cage_lamp'), size=1024, rusty=1.2, noshadow=True, solid=[((-4, -4, -12.6), (4, 4, 0))], skins={'': None}, old=None, paint={'': (72, 80, 82)}, frame=(80, 86, 88), lamp=(222, 222, 214), glow=(.95, .93, .86), quads=('station', 'cage_flare')),
    'healthgui': dict(zoom=1.6, path='models/mapobjects/healthgui/healthgui.lwo', make=('station', 'health'), size=2048, rusty=.75, solid=[((-15.8, -20.8, -30.2), (15.8, 0, 24.1)), ((-15.8, -25.8, -6), (15.8, -20.8, 12)), ((-18.2, -20, -3.2), (18.2, -6, 10.8))], skins={'': None, '_dirty': 'skins/healthguidirty'}, old=None, paint={'': (186, 186, 182), '_dirty': (104, 98, 84)}, frame=(128, 128, 118), lamp=(206, 206, 200), look=dict(accent=(170, 12, 10), print=1, blank=1), quads=('station', 'health_screen'),
        decals=[('HEALTH', '-y', 0, 6.6, 5.6, (176, 10, 8)), ('STATION', '-y', 0, -.2, 1.7, (222, 222, 216)), ('UAC', '-y', 0, 17.2, 2.2, (176, 10, 8))]+[(t, s, k*y, z, h, c) for s, k in (('+x', 1), ('-x', -1)) for t, y, z, h, c in (('MIXOM', -8.7, -15.4, 1.0, (222, 222, 216)), ('MEDICAL UNIT', -8.7, -17.7, .7, K1), ('SERVICE EVERY 90 DAYS', -8.7, -19.2, .45, K1), ('USE ONE PATIENT AT A TIME', -8.7, -20.2, .4, K1), ('DO NOT OPEN HOUSING', -8.7, -21.2, .45, K1), ('NO. 0417-22-A', -8.7, -24.6, .55, K1))]),
    'inhaler': dict(path=UTIL+'inhaler/inhaler.lwo', make=('station', 'cleaner'), size=2048, rusty=1.1, solid=[((-24, -30.5, 0), (24, 24, 34)), ((-12, 24, 0), (12, 31, 34)), ([(-14, 34), (-24.8, 71), (-24.8, 98), (-4.6, 116), (14.5, 117.7), (29.8, 112), (29.8, 34)], -18, 18), ((-22.9, -14, 34), (22.9, 14.5, 112))], skins={'': None, '_red': 'skins/inhaler_red'}, old=None, paint={'': (54, 57, 60), '_red': (74, 26, 24)}, frame=(84, 88, 92), lamp=(196, 196, 190), look=dict(accent=(180, 16, 10)),
        decals=[('UAC 03', '+y', 0, 25.6, 1.9, (190, 190, 186)), ('CAUTION', '-y', 0, 76.6, .9, (190, 190, 186)), ('AIR UNIT', '-y', 0, 68.2, 1.6, (150, 152, 150))]),
    'vent': dict(zoom=1.3, path=UTIL+'vent/vent.lwo', make=('station', 'hood'), size=2048, rusty=1.35, solid=[((-26, -16, -26), (26, 0, 24)), ((-24, -34, -27), (24, -16, 6))], skins={'': None}, old=None, paint={'': (72, 78, 80)}, frame=(62, 66, 68)),
    'binplug_c': dict(zoom=1.6, path=UTIL+'binplug/binplug_c.lwo', make=('station', 'press'), size=2048, rusty=1.2, solid=[([(0, -16), (0, 30.7), (-17.4, 30.7), (-39.7, 5.4), (-39.7, -18.4), (-22.4, -30.2), (-14.8, -30.6)], -13.6, 13.6)], skins={'': None}, old=None, paint={'': (58, 64, 64)}, frame=(80, 86, 86), lamp=(120, 140, 130), look=dict(accent=(140, 40, 24)), decals=BINTEXT),
    'binplug_o': dict(zoom=1.6, path=UTIL+'binplug/binplug_o.lwo', make=('station', 'press_open'), size=2048, rusty=1.2, solid=[([(0, -16), (0, 30.7), (-17.4, 30.7), (-39.7, 5.4), (-39.7, -5), (-18, -14)], -13.6, 13.6), ([(-4, -20), (-14, -10), (-36, -34), (-24, -40), (-6, -30)], -11, 11)], skins={'': None}, old=None, paint={'': (58, 64, 64)}, frame=(80, 86, 86), lamp=(120, 140, 130), look=dict(accent=(140, 40, 24)), decals=BINTEXT),
    'emerlight': dict(zoom=3, path='models/mapobjects/base/misc/emerlight.ase', make=('station', 'twin_lamp'), size=1024, rusty=.8, solid=[((-6.2, -3.1, -6.6), (6.2, 3.6, 3.1)), ((-8, -5, 4), (8, 2, 10))], skins={'': None}, old=None, paint={'': (188, 184, 150)}, frame=(116, 116, 108), lamp=(222, 222, 210), look=dict(accent=(150, 30, 20)), decals=[('EMERGENCY', '-y', -2.3, -3.55, .55, (200, 200, 180)), ('TEST', '-y', 2.4, -4.6, .4, K1)]),
    # ---- Delta Labs doors ----
    'deldoor2lf': dict(path=D+'deldoor2/deldoor2lf.lwo', make=('delta', 'wide_left'), size=2048, rusty=1.6, solid=[((-2, 4, 0), (2, 64, 128)), ([(4, 16), (4, 104), (-4, 96), (-4, 32)], -2, 2)], skins={'': None}, old=None, zones=RED_PLATES, paint={'': (86, 98, 94)}, frame=(84, 90, 88), lamp=(176, 174, 166), look=dict(accent=(196, 146, 20), print=1), decals=[(t, s, k*26.4, z, h, K1) for s, k in (('+x', 1), ('-x', -1)) for t, z, h in (('CAUTION', 34.9, 2.4), ('AUTOMATIC DOOR', 31.8, 1.1), ('STAND CLEAR', 29.6, 1.1))]+[('SECTOR 4', s, k*32, 77, 4.4, (52, 56, 56)) for s, k in (('+x', 1), ('-x', -1))]),
    'deldoor2rt': dict(path=D+'deldoor2/deldoor2rt.lwo', make=('delta', 'wide_right'), size=2048, rusty=1.6, solid=[((-2, -64, 0), (2, -4, 128)), ((-2, -4, 0), (2, 4, 16)), ((-2, -4, 104), (2, 4, 128))], skins={'': None}, old=None, zones=RED_PLATES, paint={'': (86, 98, 94)}, frame=(84, 90, 88), lamp=(176, 174, 166), look=dict(accent=(196, 146, 20), print=1), decals=[('D-04', s, k*-38, 81, 6, (52, 56, 56)) for s, k in (('+x', 1), ('-x', -1))]),
    'deldoor2frm': dict(path=D+'deldoor2/deldoor2frm.lwo', make=('delta', 'wide_frame'), size=4096, rusty=1.2, mirror=True, cuts=[(2, 128)], solid=[((-16, 64, 0), (16, 96, 160)), ((-16, -96, 0), (16, -64, 160)), ((-16, -64, 136), (16, 64, 160)), ((-8, -64, 128), (8, 64, 136))]+[((a, b, 0), (a+6, b+8, 128)) for a in (2, -8) for b in (56, -64)], skins={'': None}, old=None, paint={'': (92, 91, 92)}, frame=(80, 81, 82), lamp=(170, 168, 160), look=dict(accent=(160, 154, 130), plain=2), quads=('delta', 'wide_lights')),
    'warfoot': dict(path='models/mapobjects/delta1/warfoot/warfoot.lwo', make=('delta', 'girder_foot'), size=2048, rusty=1.7, solid=[((-26, -16, 0), (2, 16, 40)), ((-14, -16, 40), (14, 16, 72)), ((-2, -16, 72), (26, 16, 104))], skins={'': None}, old=None, zones=STRIPES, paint={'': (182, 132, 14)}, frame=(78, 66, 54)),
    'delelevlf': dict(path=D+'delelev/delelevlf.lwo', make=('delta', 'lift_left'), size=2048, rusty=1.35, solid=[((-64, -4, 0), (0, 0, 128))], skins={'': None, '_pale': 'skins/a_delelev1_d03'}, old=None, paint={'': (80, 88, 90), '_pale': (150, 158, 156)}, frame=(78, 80, 78), lamp=(196, 194, 184), look=dict(accent=(206, 104, 24))),
    'delelevrt': dict(path=D+'delelev/delelevrt.lwo', make=('delta', 'lift_right'), size=2048, rusty=1.35, solid=[((0, -4, 0), (64, 0, 128))], skins={'': None, '_pale': 'skins/a_delelev1_d03'}, old=None, paint={'': (80, 88, 90), '_pale': (150, 158, 156)}, frame=(78, 80, 78), lamp=(196, 194, 184), look=dict(accent=(206, 104, 24)), decals=[('UAC', s, k*44, 6.2, 2.4, (190, 190, 184)) for s, k in (('-y', 1), ('+y', -1))]),
    'elevator_door': dict(path='models/mapobjects/elevators/elevator_door.lwo', make=('delta', 'lock_leaf'), size=2048, rusty=.95, solid=[((-44, 0, 0), (0, 4, 128))], skins={'': None, '_dirty': 'skins/elevator_door_dirty'}, old=None, paint={'': (92, 100, 98), '_dirty': (90, 78, 64)}, frame=(64, 69, 73), lamp=(140, 146, 128), look=dict(accent=(214, 116, 24)), decals=[('LEVEL ACCESS', s, k*-24, 112.6, 1.6, (150, 154, 150)) for s, k in (('-y', 1), ('+y', -1))]),
    'smalldoor': dict(path=D+'smalldoor.lwo', make=('delta', 'doorway'), size=2048, rusty=2.4, mirror=True, solid=('delta', 'DOORWAY'), skins={'': None, '_02': 'skins/a_smalldoor_02'}, old=None, paint={'': (92, 88, 86), '_02': (62, 88, 96)}, frame={'': (78, 79, 80), '_02': (54, 72, 78)}, lamp=(150, 156, 150), look=dict(accent={'': (116, 118, 112), '_02': (186, 74, 26)}, plain=2), quads=('delta', 'doorway_lights')),
    'smalldoor2': dict(path=D+'smalldoor2.lwo', make=('delta', 'doorway_low'), size=2048, rusty=2.4, mirror=True, solid=('delta', 'DOORWAY'), skins={'': None, '_04': 'skins/a_smalldoor_04'}, old=None, paint={'': (92, 88, 86), '_04': (44, 66, 42)}, frame={'': (78, 79, 80), '_04': (58, 56, 44)}, lamp=(150, 156, 150), look=dict(accent={'': (116, 118, 112), '_04': (186, 74, 26)}, plain=2), quads=('delta', 'doorway_low_lights')),
    'techdrpanel1rust': dict(zoom=2, path='models/mapobjects/guiobjects/techdrpanel1/techdrpanel1rust.lwo', make=('wallgear', 'panel'), size=1024, rusty=2.0, solid=[((-13.5, -1.5, -11.5), (12.5, 8, 11.4))], skins={'': None}, old=None, paint={'': (78, 56, 38)}, frame=(80, 68, 56), lamp=(150, 140, 120), quads=('wallgear', 'panel_lit')),
    'airdoor': dict(path=D+'airlockdoor/separates/airdoor.lwo', make=('cabin', 'leaf'), size=2048, rusty=1.2, mirror=True, solid=('cabin', 'LEAF'), skins={'': None, '_enpro': 'skins/airlockdoor'}, old=None, paint={'': (172, 164, 154), '_enpro': (66, 64, 55)}, frame=(80, 80, 80), lamp=(190, 188, 178), look=dict(accent={'': (196, 92, 16), '_enpro': (110, 62, 24)}, plain=2)),
    'airdoorfrm': dict(path=D+'airlockdoor/separates/airdoorfrm.lwo', make=('cabin', 'frame'), size=4096, rusty=1.3, mirror=True, solid=('cabin', 'FRAME'), skins={'': None, '_enpro': 'skins/airlockdoor'}, old=None, zones=HAZARD, paint={'': (116, 114, 108), '_enpro': (62, 62, 58)}, frame=(78, 78, 79), lamp=(176, 174, 164), look=dict(accent={'': (196, 92, 16), '_enpro': (110, 62, 24)}, plain=2), quads=('cabin', 'frame_lights')),
    'airdoormaster': dict(path=D+'airlockdoor/airdoormaster.lwo', make=('cabin', 'master'), size=4096, rusty=1.25, mirror=True, solid=('cabin', 'MASTER'), skins={'': None, '_enpro': 'skins/airlockdoor'}, old=None, zones=HAZARD, paint={'': (172, 164, 154), '_enpro': (66, 64, 55)}, frame=(78, 78, 79), lamp=(180, 178, 168), look=dict(accent={'': (196, 92, 16), '_enpro': (110, 62, 24)}, plain=2), quads=('cabin', 'frame_lights')),
    'shelf': dict(path='models/mapobjects/shelf/shelf.lwo', make=('cabin', 'shelf'), size=2048, rusty=.7, solid=('cabin', 'SHELF'), skins={'': None}, old=None, paint={'': (112, 118, 118)}, frame=(88, 92, 94), lamp=(176, 172, 156), look=dict(kept=.3)),
    'elevguistand': dict(zoom=1.3, path='models/mapobjects/com/elevguistand/elevguistand.lwo', make=('cabin', 'stand'), size=2048, rusty=1.1, solid=[((-21.9, 0, -10.8), (21.9, 16, 4)), ((-7, 6.8, 4), (7, 13.7, 33)), ([(7, 28), (15, 28), (15, 54), (7.5, 54)], -13.4, 13.4), ([(3.4, 37.5), (9.6, 60.7), (13.4, 59.4), (7.4, 36.6)], -14, 14)], skins={'': None}, old=None, paint={'': (72, 74, 70)}, frame=(60, 61, 58), lamp=(170, 172, 160), look=dict(accent=(150, 40, 24), blank=1), quads=('cabin', 'stand_screen')),
    'modconsole3': dict(zoom=1.3, path='models/mapobjects/com/modconsole3.lwo', make=('cabin', 'console_corner'), size=2048, rusty=1.05, solid=('cabin', 'CORNER'), skins={'': None, '_dirt': 'skins/modconsole3dirt', '_burn': 'skins/modconsole3burn'}, old=None, paint={'': (54, 64, 74), '_dirt': (62, 56, 46), '_burn': (28, 26, 25)}, frame={'': (66, 67, 69), '_dirt': (62, 56, 48), '_burn': (30, 28, 27)}, lamp=(150, 156, 150), look=dict(accent=(150, 44, 24))),
    'elevator': dict(path='models/mapobjects/elevators/elevator.lwo', make=('lifts', 'cabin'), size=4096, rusty=1.15, mirror=True, solid=('lifts', 'CABIN'), skins={'': None, '_green': 'skins/elevator_green', '_cop': 'skins/elevator_cop'}, old=None, paint={'': (110, 118, 116), '_green': (112, 120, 116), '_cop': (78, 71, 64)}, frame=(72, 75, 78), lamp=(176, 176, 158), look=dict(accent={'': (132, 98, 14), '_green': (62, 84, 40), '_cop': (104, 74, 36)}, plain=2, blank=1), quads=('lifts', 'cabin_screens')),
    'cpudesk1': dict(path='models/mapobjects/cpu/cpudesk1.lwo', make=('lifts', 'desk'), size=4096, rusty=.7, solid=('lifts', 'DESK'), skins={'': None, '_grey': 'skins/cpudesk1a'}, old=None, paint={'': (98, 62, 58), '_grey': (56, 57, 58)}, frame=(74, 76, 82), lamp=(150, 154, 154), look=dict(accent=(170, 60, 30), blank=1), quads=('lifts', 'desk_screens'), decals=[('CPUDESK 1', '+y', 2, 30.5, 5.2, (130, 134, 136))]),
}

# props that some level or item of Doom 3 or Resurrection of Evil uses as a thing that falls and rolls (idMoveable, idBarrel, idMoveableItem ...)
MOVEABLE = """medkit_large pda_world chair2 kitchenchair mcitydoor cola1 cone foamcup ktable laptop mkeyboard monitor monitorflip phone exp_barrel compcart diamondbox diamondbox_sm
filecabinet1 plasticjar1 plasticjar2 tablecart2 deskcomp hangingmonitor mop mopbucket trashcan01 w_machinegun w_pistol w_shotgun2""".split()

def check_moveables():
    """stops the build when a moveable prop has a collision shape that the engine refuses, which keeps the whole level from loading"""
    import lwo
    paths = {os.path.splitext(os.path.basename(p['path']))[0]: p for p in PROPS.values()}; missing = [n for n in MOVEABLE if n not in paths]; assert not missing, missing
    for n in MOVEABLE:
        size = lwo.hull_size(paths[n]['solid']); assert all(a <= b for a, b in zip(size, (32, 32, 16))), '%s: collision shape has %d points, %d edges, %d faces; a moveable may have 32, 32 and 16' % ((n,)+size)

def solids(p):
    """collision shapes, or (module, name of the list) for long ones"""
    q = p['solid']; return getattr(importlib.import_module(q[0]), q[1]) if isinstance(q[0], str) and len(q) == 2 else q

def bake(name, scale):
    from kit import bpy, reset, cull_hidden, unwrap, finish_normals, tris, link, Matrix, MATS
    import ase, lwo
    p = PROPS[name]; res = p['size']//scale; mod, fn, *arg = p['make']; mirror = p.get('mirror'); reset(); o = getattr(importlib.import_module(mod), fn)(*arg)
    dead = 0 if p.get('closed') else cull_hidden(o) if mirror else cull_hidden(o, mirrored=False); unwrap(o, res, max(3, res//512), p.get('cuts', ())); finish_normals(o); S = bpy.context.scene; S.render.engine = 'CYCLES'; S.cycles.use_denoising = False
    print('INFO', name, tris(o)*(4 if mirror == 'quarter' else 2 if mirror else 1), 'triangles, hidden ones removed', dead, flush=True); me = o.data; objs = [o]; os.makedirs('maps', exist_ok=True)
    for x, y in ([(-1, -1)] if mirror == 'turned' else [(-1, 1)] if mirror else [])+([(1, -1), (-1, -1)] if mirror == 'quarter' else []):
        m = link(bpy.data.objects.new('twin', me.copy())); m.data.transform(Matrix.Diagonal((x, y, 1, 1))); objs.append(m)
        if x*y < 0: m.data.flip_normals()
    for x in S.objects: x.hide_render = x not in objs; x.select_set(x is o)
    bpy.context.view_layer.objects.active = o; img = bpy.data.images.new('b', res, res, float_buffer=True, is_data=True)
    def run(kind, samples, dist=None, inside=False):
        S.cycles.samples = samples
        for i, mt in enumerate(me.materials):
            nt = mt.node_tree; nt.nodes.clear(); e = nt.nodes.new('ShaderNodeEmission'); u = nt.nodes.new('ShaderNodeOutputMaterial'); nt.links.new(e.outputs[0], u.inputs[0])
            if kind == 'id': e.inputs[0].default_value = (i+1,)*3+(1,)
            elif dist is None: g = nt.nodes.new('ShaderNodeNewGeometry'); nt.links.new(g.outputs['Position' if kind == 'pos' else 'Normal'], e.inputs[0])
            else: a = nt.nodes.new('ShaderNodeAmbientOcclusion'); a.samples = 16; a.inside = inside; a.inputs['Distance'].default_value = dist; nt.links.new(a.outputs['AO'], e.inputs[0])
            t = nt.nodes.new('ShaderNodeTexImage'); t.image = img; nt.nodes.active = t
        bpy.ops.object.bake(type='EMIT', margin=6, margin_type='EXTEND', use_clear=True); a = np.empty(res*res*4, 'f4'); img.pixels.foreach_get(a); a = a.reshape(res, res, 4)[::-1]
        np.save('maps/%s_%s.npy' % (name, kind), a[..., :3].astype('f4') if kind in ('pos', 'nrm') else a[..., 0].astype('f2'))
    run('id', 1); run('pos', 1); run('nrm', 1); zoom = p.get('zoom', 1); run('ao', 4, 14); run('cav', 2, 1.4/zoom); run('edge', 2, .22/zoom, True)
    # the model file
    me.calc_loop_triangles(); L = len(me.loops); vi = np.empty(L, 'i4'); me.loops.foreach_get('vertex_index', vi); co = np.empty(len(me.vertices)*3, 'f4'); me.vertices.foreach_get('co', co)
    uv = np.empty(L*2, 'f4'); me.uv_layers[0].data.foreach_get('uv', uv); no = np.empty(L*3, 'f4'); me.corner_normals.foreach_get('vector', no); t = np.empty(len(me.loop_triangles)*3, 'i4'); me.loop_triangles.foreach_get('loops', t); t = t.reshape(-1, 3)
    K = np.concatenate([co.reshape(-1, 3)[vi], uv.reshape(-1, 2), no.reshape(-1, 3)], 1); _, first, inv = np.unique(np.round(K*np.array([2000]*3+[16384]*2+[200]*3)).astype('i8'), axis=0, return_index=True, return_inverse=True); K = K[first]; T = inv.ravel()[t]
    T = T[(T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 0] != T[:, 2])]
    np.savez_compressed('maps/%s_mesh.npz' % name, K=K, T=T)
    if mirror == 'turned': M = K.copy(); M[:, [0, 1, 5, 6]] *= -1; T = np.concatenate([T, T+len(K)]); K = np.concatenate([K, M])   # the back is the front turned round, so lettering reads right on both sides
    elif mirror: M = K.copy(); M[:, [0, 5]] *= -1; T = np.concatenate([T, T[:, ::-1]+len(K)]); K = np.concatenate([K, M])
    if mirror == 'quarter': M = K.copy(); M[:, [1, 6]] *= -1; T = np.concatenate([T, T[:, ::-1]+len(K)]); K = np.concatenate([K, M])
    P, N = K[:, :3], K[:, 5:]
    if p.get('turn'): t = p['turn']; P, N = (np.stack([v[:, 1]*t, v[:, 0]*-t, v[:, 2]], 1) for v in (P, N))   # modelled facing +x, the game's doors face -y; -1 = the other way round
    out = [('d3r_models/city/'+name, P, N, K[:, 3:5], T)]
    for mat, x0, x1, y, z0, z1, v0 in p.get('panels', ()):
        c = [(x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)]; w = [(0, v0), (1, v0), (1, 1), (0, 1)]
        if mat in (GUI, GUI2) and y > 0: w = [(1, 0), (0, 0), (0, 1), (1, 1)]
        if y > 0: c, w = c[::-1], w[::-1]
        out.append(lwo.quad(mat, *c, uv=w))
    q = p.get('quads', ()); q = getattr(importlib.import_module(q[0]), q[1])() if len(q) == 2 and isinstance(q[0], str) else q   # (module, function) that lists them
    out += [lwo.quad(*x) for x in q]
    if p.get('more'): out += getattr(importlib.import_module(p['more'][0]), p['more'][1])()
    if p.get('rig'):
        r = getattr(importlib.import_module(p['rig'][0]), p['rig'][1])(out)
        for path, J, surfs in [(p['path'],)+r] if isinstance(r, tuple) else r: os.makedirs(os.path.dirname('mod/'+path), exist_ok=True); rigged('mod/'+path, J, surfs)
        return
    f = 'mod/'+p['path']; os.makedirs(os.path.dirname(f), exist_ok=True); lwo.COLOURS.update(FLARES)
    (ase if f.endswith('.ase') else lwo).write(f, out+[lwo.collision(solids(p))])
    if p.get('unlit'): lwo.write('mod/'+p['unlit'], out[:1]+[lwo.collision(solids(p))])   # the same model without its glowing parts
    if p.get('twin'):   # a mirror image that shares the textures
        c = out+[lwo.collision(solids(p))]; lwo.write('mod/'+p['twin'], [(m, a*np.array([-1, 1, 1]), b*np.array([-1, 1, 1]), u, np.asarray(t)[:, ::-1]) for m, a, b, u, t in c])
    for x in p.get('held', ()): held(x, out)

def rigged(path, joints, surfs):
    """writes a .md5mesh whose parts move on their own joints"""
    import md5
    m = md5.Mesh.__new__(md5.Mesh); m.names, m.parents, m.pos, q = [list(x) for x in zip(*joints)]; m.pos = np.array(m.pos, 'f8'); m.quat = md5.full_quat(np.array(q, 'f8')); m.write(path, surfs, 'tools/models/props/build.py')

def held(place, parts):
    """the same model as .md5mesh on the joints of the game's own, which its animations need. place is one of HELD_ above: turned by R, scaled by k, moved by t, all of it on the last joint, or on joint own[0] and the vertexes inside the box own[2] on joint own[1]"""
    import game
    file, R, t, k, gui, *own = place; own = own[0] if own else None; m = game.mesh(file); t = m.pos[-1] if t is None else np.array(t); surfs = []; path = 'mod/'+file
    for mat, P, N, U, T in parts:
        W = np.zeros((len(P), len(m.names))); W[:, own[0] if own else -1] = 1
        if own and len(own) > 1: q = np.asarray(P); q = ((q > own[2][0]) & (q < own[2][1])).all(1); W[q] = 0; W[q, own[1]] = 1
        surfs.append((gui or mat if 'gui' in mat.lower() else mat, np.asarray(P)@np.array(R).T*k+t, np.stack([U[:, 0], 1-U[:, 1]], 1), np.asarray(T)[:, ::-1], W))   # this format wants clockwise triangles and v pointing down
    os.makedirs(os.path.dirname(path), exist_ok=True); m.write(path, surfs+game.flashes(m), 'tools/models/props/build.py')

def texture(name, scale):
    import dds, skin
    from PIL import Image
    p = PROPS[name]; v = tuple(p['skins']); skin.make(name, p['size']//scale, 'maps', v, 'tex', p['paint'], p['frame'], p['rusty'], p.get('decals', ()), p.get('plastic', False), p.get('lamp', (236, 222, 190)), p.get('zoom', 1), p.get('glow') or (.8, .64, .4), p.get('soft', False), p.get('look') or {}, p.get('zones')); size = 0
    for k, depth in [('_n', dds.TD_BUMP), ('_orm', dds.TD_SPECULAR)]+[(x+'_d', dds.TD_DIFFUSE) for x in v]+([('_broken_d', dds.TD_DIFFUSE)] if (p.get('look') or {}).get('broken') else [])+([('_glow', dds.TD_DIFFUSE)] if p.get('glow') else []): size += dds.write('mod/'+dds.cache_name('d3r_models/city/%s%s.tga' % (name, k)), Image.open('tex/%s%s.png' % (name, k)), depth)
    print('INFO', name, '%.0f MB of video memory' % (size/2**20))

def decls():
    """materials and skins of all props. The first definition of a skin wins, so the game's pairs are repeated."""
    game = {'skins/mcitydoor_hangar': [(D+'mcitydoortex', D+'mcitydoortex_hangar')], 'skins/mcitydoorframe_hangar': [(D+'mcitydoorframetex_white', D+'mcitydoorframetex_hangar'), (D+'mcitydoorframetex', D+'mcitydoorframetex_hangar')], 'skins/mcitydoor2_hangar': [(D+'mcitydoor2tex', D+'mcitydoor2tex_hangar')], 'skins/filecabinet1whi': [(FILE, FILE+'whi')], 'skins/sodamachinesq': [(FILL+'sodamachine'+x, FILL+'sodamachinesq'+x) for x in ('', '_add', '_add2')]}
    for n in ('diamondbox', 'diamondbox_sm', 'plasticjar2', 'mkeyboard', 'plasticjar1', 'heater', 'heater2'): game.update({s: [(PROPS[n]['old'], (PROPS[n]['old'] if n != 'diamondbox' else DBOX+'tex')+v)] for v, s in PROPS[n]['skins'].items() if s})
    game['skins/jumbofrm_hangar'] = [('textures/base_door/jumbofrm', 'textures/base_door/jumbofrm_hangar')]+[('d3r_models/city/hangardoor'+x, 'd3r_models/city/jumbodoor'+x) for x in ('top', 'bottom', 'side')]
    game.update({'skins/exp_barrel'+c: [(DRUM+k, DRUM+k+c) for k in ('', '2', '2a')] for c in ('_red', '_blue', '_white')})
    game.update({'skins/'+k: [(SKM+'skcube', SKM+k), (SKM+'skcube2', SKM+(k+'2' if 'dirt' in k else 'skcube2'))] for k in (s[6:] for s in PROPS['skcube']['skins'].values() if s)})
    for n in ('techdr2lft', 'techdr2frame'): game.update({s: [(D+'techdoor2/'+n, D+'techdoor2/'+s[6:])] for s in PROPS[n]['skins'].values() if s})
    game['skins/a_delelev1_d03'] = [('textures/base_door/delelev1', 'textures/base_door/a_delelev1_d03')]   # levels use this skin on their own surfaces too
    for s in ('green', 'cop', 'cop2', 'cop3'): game['skins/elevator_'+s] = [('models/mapobjects/elevators/elevator', 'models/mapobjects/elevators/elevator_'+s)]+([('textures/sfx/act1glass3', 'textures/sfx/act1glass3_dirt')] if s != 'green' else [])+([('d3r_models/city/elevator', 'd3r_models/city/elevator_cop')] if s in ('cop2', 'cop3') else [])
    game['skins/airlockdoor'] = [('textures/base_door/'+a, 'textures/base_door/'+c) for a, c in (('airwheel', 'airwheel_enpro'), ('deldoorgutter', 'deldoorgutter2_enpro'), ('airdoor', 'airdoor_enpro'), ('airdoorfrm', 'airdoorfrm_enpro'))]
    model = {s: '\tmodel\t%s\n' % PROPS[n]['path'] for n in ('diamondbox', 'diamondbox_sm', 'exp_barrel') for s in PROPS[n]['skins'].values() if s}
    os.makedirs('mod/materials', exist_ok=True); os.makedirs('mod/skins', exist_ok=True); t = ''
    for n, p in PROPS.items():
        for v, s in p['skins'].items():
            t += 'd3r_models/city/%s%s\n{\n%s\tnoDisplacement\n\tbumpmap\td3r_models/city/%s_n.tga\n\tdiffusemap\td3r_models/city/%s%s_d.tga\n\tpbrMap\td3r_models/city/%s_orm.tga\n%s}\n\n' % (n, v, '\tnoShadows\n\tnoSelfShadow\n' if p.get('noshadow') else '', n, n, v, n, '\t{\n\t\tblend\tadd\n\t\tmap\td3r_models/city/%s_glow.tga\n\t\tcolored\n\t}\n' % n if p.get('glow') else '')
            if s: game.setdefault(s, []).append(('d3r_models/city/'+n, 'd3r_models/city/'+n+v))
    # The closed leaves in the hangar's door frame, and the flat picture that they replace: invisible unless a skin says otherwise
    # A skin only swaps materials that draw something, so the hidden doors have a stage that is never on
    t += ''.join('%s\n{\n\ttranslucent\n\tnoShadows\n\tnoImpact\n\tnonsolid\n\t{\n\t\tif ( 0 )\n\t\tblend\tadd\n\t\tmap\t_black\n\t}\n}\n\n' % ('d3r_models/city/hangardoor'+x) for x in ('top', 'bottom', 'side'))+'textures/base_door/jumbodoor_hangar\n{\n\tnoShadows\n}\n\n'
    # Lights that can be shot: shader parameter 7 is set once they are broken
    for n in [n for n, p in PROPS.items() if (p.get('look') or {}).get('broken')]:
        a = 'd3r_models/city/'+n; t = t.replace('\tdiffusemap\t%s_d.tga\n' % a, '\t{\n\t\tif ( parm7 == 0 )\n\t\tblend\tdiffusemap\n\t\tmap\t%s_d.tga\n\t}\n\t{\n\t\tif ( parm7 != 0 )\n\t\tblend\tdiffusemap\n\t\tmap\t%s_broken_d.tga\n\t}\n' % (a, a)).replace('\t\tblend\tadd\n\t\tmap\t%s_glow' % a, '\t\tif ( parm7 == 0 )\n\t\tblend\tadd\n\t\tmap\t%s_glow' % a)
    os.makedirs('mod/wallpanels', exist_ok=True); open('mod/wallpanels/d3r_props.txt', 'w', newline='\n').write('// D3R models: models in place of flat wall pictures, written by tools/models/props/build.py\n'+''.join('%s {\n\tmodel\t%s\n\tsize\t%g %g\n\tentities\t1\n}\n' % (m, p['path'], *p['panel'][1:3]) for p in PROPS.values() if len(p.get('panel') or ()) == 3 and not p.get('late') for m in p['panel'][0]))
    # So do joints on pipes, with the word pipe
    open('mod/wallpanels/d3r_pipes.txt', 'w', newline='\n').write('// D3R models: joints on the pipes of the levels, written by tools/models/props/build.py\n'+''.join('%s {\n\tmodel\t%s\n\tpipe\t%g %g %g\n\tentities\t1\n}\n' % (m, p['path'], *p['pipe'][1:]) for p in PROPS.values() if p.get('pipe') for m in p['pipe'][0]))
    # and furniture that is part of a level
    open('mod/wallpanels/d3r_placed.txt', 'w', newline='\n').write('// D3R models: models in place of furniture that is part of a level, written by tools/models/props/build.py\n'+''.join('maps/game/%s {\n\tmodel\t%s\n\torigin\t%g %g %g\n\tangle\t%g\n\tclear\t%g %g %g  %g %g %g\n%s}\n' % (l[0], p['path'], *l[1], l[2], *l[3], '\tentity\t%s\n' % l[4] if len(l) > 4 else '') for p in PROPS.values() for l in p.get('place', ())))
    # Turning panels need an engine that knows these words, so they have a file of their own. The level's lamp above them gets a
    # plain round picture, because the blades cast the shadows themselves.
    open('mod/wallpanels/d3r_fans.txt', 'w', newline='\n').write('// D3R models: turning fans, written by tools/models/props/build.py\n'+''.join('%s {\n\tmodel\t%s\n\tsize\t%g %g\n\tspin\t%g\n\tlight\tlights/d3r/fan_light\n\tshafts\t0.010\n}\n' % (m, p['path'], *p['panel'][1:]) for p in PROPS.values() if len(p.get('panel') or ()) == 4 for m in p['panel'][0])+''.join('%s {\n\tmodel\t%s\n\tsize\t%g %g\n\tentities\t1\n}\n' % (m, p['path'], *p['panel'][1:3]) for p in PROPS.values() if p.get('late') for m in p['panel'][0]))
    t = t.replace('d3r_models/city/fan_housing\n{\n', 'd3r_models/city/fan_housing\n{\n\tnoShadows\n')+'lights/d3r/fan_light\n{\n\t{\n\t\tforceHighQuality\n\t\tmap\tlights/round.tga\n\t\tred\tparm0 * 2\n\t\tgreen\tparm1 * 2\n\t\tblue\tparm2 * 2\n\t\tzeroClamp\n\t}\n}\n\n'
    open('mod/materials/00_d3r_props.mtr', 'w', newline='\n').write('// D3R models: Mars City props, written by tools/models/props/build.py\n\n'+t)
    open('mod/skins/00_d3r_props.skin', 'w', newline='\n').write(''.join('skin %s\n{\n%s%s}\n\n' % (s, model.get(s, ''), ''.join('\t%s\t%s\n' % x for x in l)) for s, l in game.items()))

def main():
    check_moveables()
    if len(sys.argv) < 2: sys.exit(__doc__)
    if sys.argv[1] == '--step': return globals()[sys.argv[2]](sys.argv[3], int(sys.argv[4]))
    if '--game' in sys.argv: i = sys.argv.index('--game'); os.environ['D3R_GAME'] = os.path.abspath(''.join(sys.argv[i+1:i+2])); del sys.argv[i:i+2]   # the steps inherit it
    if len(sys.argv) < 2: sys.exit(__doc__)
    work = os.path.abspath(sys.argv[1]); scale = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    if work.startswith(os.path.dirname(HERE)): sys.exit('choose a work folder outside the repository')
    if any(PROPS[n].get('held') or PROPS[n].get('rig') for n in sys.argv[3:] or PROPS): import game; game.packs()   # stops here, not after an hour, without the game
    os.makedirs(work, exist_ok=True); os.chdir(work)
    for n in sys.argv[3:] or PROPS:
        for step in ('bake', 'texture'): subprocess.run([sys.executable, os.path.abspath(__file__), '--step', step, n, str(scale)], check=True)
    decls()

if __name__ == '__main__': main()
