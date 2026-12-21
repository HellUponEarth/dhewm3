#!/usr/bin/env python3
# d3meshes.py - builds the d3remaster monster meshes from the player's own extracted meshes and
# packs them for the mod:
#
#   1. d3hipoly.py   higher polygon meshes from the normal maps
#   2. d3eyes.py     glowing eyes (from the eyes.json table)
#   3. d3stumps.py   limb stump caps and the <mesh>.stumps tables the game reads
#   4. a pk4 with all of it (models/md5/...), plus our own mod content these need (stump, eye and
#      intestine materials, the glow texture, the intestines model, ragdoll and def)
#
# Doom 3's meshes go into <game>/d3remaster/zz_d3remaster_meshes.pk4, Resurrection of Evil's own
# into <game>/d3remaster_roe/zz_d3remaster_meshes_roe.pk4 when that folder exists. Each step is
# written into --work and the next step reads it, so a step can be looked at on its own.
#
# Copyright (C) 2026 the Dhewm3Enhanced contributors. GPL v3 or later, see COPYING.txt.
# The meshes are id Software's data from the player's own copy: the pk4s are for their own use.
#
# usage: d3meshes.py --game "D:/GOGGames/DOOM 3" --meshes <extracted root with doom3/ and roe/>
#                    --work <scratch dir> [--eyes eyes.json] [--levels 2] [--no-hipoly]

import argparse
import os
import shutil
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
MOD_SRC = os.path.join(HERE, "..", "..", "mods", "d3remaster")
# our own content the meshes need, as paths inside the mod
OWN_FILES = [
    "materials/zz_d3remaster_stumps.mtr",
    "materials/zz_d3remaster_eyes.mtr",
    "materials/zz_d3remaster_intestines.mtr",
    "textures/d3remaster/eyes/glow.tga",
    "models/d3remaster/gore/intestines.md5mesh",
    "models/d3remaster/gore/intestines_wriggle.md5anim",
    "models/d3remaster/gore/intestines_spill.md5anim",
    "af/zz_d3remaster_intestines.af",
    "def/zz_d3remaster_intestines.def",
]


def run(script, *args):
    cmd = [sys.executable, os.path.join(HERE, script)] + [str(x) for x in args]
    print(">", " ".join(cmd), flush=True)
    subprocess.check_call(cmd)


def overlay(src, dst):
    """copies the tree src over dst (later steps only hold the meshes they changed)"""
    for root, _, files in os.walk(src):
        for f in files:
            s = os.path.join(root, f)
            d = os.path.join(dst, os.path.relpath(s, src))
            os.makedirs(os.path.dirname(d), exist_ok=True)
            shutil.copy2(s, d)


def build(a, part):
    src = os.path.join(a.meshes, part)
    if not os.path.isdir(src):
        return None
    work = os.path.join(a.work, part)
    # a working copy of the meshes and maps; each step writes the meshes it changes and they are
    # laid over the copy, so the next step reads the full tree (the originals are never touched)
    tree = os.path.join(work, "tree")
    final = os.path.join(work, "final")
    for d in (tree, final):
        if os.path.isdir(d):
            shutil.rmtree(d)
    for root, _, files in os.walk(src):
        for f in files:
            if f.lower().endswith((".md5mesh", ".png")):
                s = os.path.join(root, f)
                d = os.path.join(tree, os.path.relpath(s, src))
                os.makedirs(os.path.dirname(d), exist_ok=True)
                shutil.copy2(s, d)
    steps = []
    if not a.no_hipoly:
        steps.append(("1_hipoly", "d3hipoly.py", ["--game", a.game, "--levels", a.levels, "--only", "md5/monsters"]))
    if a.eyes and os.path.exists(a.eyes):
        steps.append(("2_eyes", "d3eyes.py", ["--table", a.eyes]))
    steps.append(("3_stumps", "d3stumps.py", ["--game", a.game]))
    os.makedirs(final)
    for name, script, args in steps:
        out = os.path.join(work, name)
        if os.path.isdir(out):
            shutil.rmtree(out)
        run(script, *(args + ["--meshes", tree, "--out", out]))
        overlay(out, tree)
        overlay(out, final)
    return final


def pack(tree, pk4, own):
    tmp = pk4 + ".tmp"
    n = 0
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
        for root, _, files in os.walk(tree):
            for f in files:
                if not f.lower().endswith((".md5mesh", ".stumps")):
                    continue
                s = os.path.join(root, f)
                z.write(s, os.path.relpath(s, tree).replace("\\", "/"))
                n += 1
        if own:
            for rel in OWN_FILES:
                s = os.path.join(MOD_SRC, rel)
                if os.path.exists(s):
                    z.write(s, rel)
                    n += 1
    os.replace(tmp, pk4)
    print("%s: %d files" % (pk4, n))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--game", required=True)
    ap.add_argument("--meshes", required=True, help="extracted root with doom3/ and roe/")
    ap.add_argument("--work", required=True)
    ap.add_argument("--eyes", default=os.path.join(HERE, "eyes.json"))
    ap.add_argument("--levels", default="2")
    ap.add_argument("--no-hipoly", action="store_true")
    a = ap.parse_args()
    for part, mod, name, own in (("doom3", "d3remaster", "zz_d3remaster_meshes.pk4", True),
                                 ("roe", "d3remaster_roe", "zz_d3remaster_meshes_roe.pk4", False)):
        tree = build(a, part)
        if tree is None:
            continue
        mod_dir = os.path.join(a.game, mod)
        if not os.path.isdir(mod_dir):
            print("%s missing: %s meshes not installed" % (mod_dir, part))
            continue
        pack(tree, os.path.join(mod_dir, name), own)


if __name__ == "__main__":
    main()
