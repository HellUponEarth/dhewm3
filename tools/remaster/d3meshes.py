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
# Doom 3's meshes go into <game>/d3remaster/zzz_d3remaster_meshes.pk4; <game>/d3remaster_roe gets its
# own zzz_d3remaster_meshes.pk4 with the Doom 3 meshes and Resurrection of Evil's (that mod does not
# read the Doom 3 mod's folder). "zzz_" loads after the remaster's own pk4s, and the installer, which
# rebuilds the zz_d3remaster_* pk4s, leaves it alone. Each step is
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


def pack(trees, pk4, own):
    # the glow texture is a .tga, which the mod folder's .gitignore keeps out of the repository:
    # make it (and its material) if it is missing instead of leaving it out of the pk4
    if own and not os.path.exists(os.path.join(MOD_SRC, "textures", "d3remaster", "eyes", "glow.tga")):
        run("d3eyes.py", "--assets", MOD_SRC)
    tmp = pk4 + ".tmp"
    n = 0
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
        files = {}
        for tree in trees:  # a later tree wins
            for root, _, names in os.walk(tree):
                for f in names:
                    if f.lower().endswith((".md5mesh", ".stumps")):
                        src = os.path.join(root, f)
                        files[os.path.relpath(src, tree).replace("\\", "/")] = src
        for rel in sorted(files):
            z.write(files[rel], rel)
            n += 1
        if own:
            for rel in OWN_FILES:
                s = os.path.join(MOD_SRC, rel)
                if os.path.exists(s):
                    z.write(s, rel)
                    n += 1
                else:
                    print("WARNING: %s missing, not in the pk4" % s)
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
    d3 = build(a, "doom3")
    roe = build(a, "roe")
    for mod, trees in (("d3remaster", [d3]), ("d3remaster_roe", [d3, roe])):
        trees = [t for t in trees if t]
        mod_dir = os.path.join(a.game, mod)
        if not trees or not os.path.isdir(mod_dir):
            print("%s: nothing to install or folder missing" % mod_dir)
            continue
        pack(trees, os.path.join(mod_dir, "zzz_d3remaster_meshes.pk4"), True)


if __name__ == "__main__":
    main()
