# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Reads skeletons from the player's own copy of Doom 3, for models that must move with the game's animations.

build.py --game DIR passes the folder on in the environment, because every step runs in its own process.
"""
import functools, glob, os, sys, zipfile
import md5

@functools.lru_cache(None)
def packs():
    root = os.environ.get('D3R_GAME', ''); found = sorted(glob.glob(os.path.join(glob.escape(root), 'base', 'pak*.pk4'))) if root else []
    if not found: sys.exit('this prop moves with an animation of the game: give the folder of your Doom 3 with --game "D:/GOGGames/DOOM 3"')
    addon = sorted(glob.glob(os.path.join(glob.escape(root), 'd3xp', 'pak*.pk4')))   # Resurrection of Evil, for what only it has
    return [zipfile.ZipFile(p) for p in found[::-1]+addon[::-1]]   # later packs replace files of earlier ones

def mesh(path):
    """a .md5mesh of the game: its joints and surfaces"""
    for z in packs():
        for n in z.namelist():
            if n.lower() == path: return md5.Mesh(text=z.read(n).decode('latin-1'))
    sys.exit('%s is not in the game\'s pak files' % path)

def flashes(m):
    """the muzzle flashes of a weapon, as surfaces for md5.Mesh.write: flat pictures that sit on its joints"""
    return [(s['shader'], m.skin(s), s['vert'][:, :2], s['tri'], m.dense_weights(s)) for s in m.surfs if 'mflash' in s['shader'].lower()]
