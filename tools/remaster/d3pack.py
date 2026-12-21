# Code Modification - Remaster Packing
"""
d3pack.py - the last step of d3remaster.py: packs the generated mod folder into .pk4 files with a
block compressed image cache, so the game loads it fast and it takes a fraction of the disk space.

Why: the mod's upscaled textures are about 20 GB of uncompressed .tga files. Every level load
decoded, mipmapped and compressed them again (about a minute instead of seven seconds). The engine's
image cache (buildImageCache, image_cacheCompressed) does that work once and keeps the result as
plain DXT1 / DXT5 .dds files; a cache file is used even when its source image is gone.

Steps:
 1. d3cache.py writes the compressed image cache, imagecache/*.dds, into <mod>_cache next to the
    mod folder, in the format the engine accepts from tools; nothing launches the game. Files that
    are still newer than their sources are kept, so a later run only redoes what changed.
 2. imagecache/ goes into zz_<mod>_imgcache_NN.pk4 (stored: .dds blocks don't deflate well and are
    read faster as they are), the rest of the mod into zz_<mod>_data_NN.pk4 (deflated), each pk4
    under 2 GB. Mod images whose every use has a cache file are left out. Loose files at the top
    of the mod folder (description.txt, the .cfg files, the tool's state and report files) and
    subtitles/ stay loose.
 3. The packed loose files are MOVED (not deleted) to <mod>_sources next to the mod folder. Every
    run of d3remaster.py moves them back first (unpack_mod), so generation sees all its files and
    nothing is redone; --unpack does only that.
"""

import os
import re
import shutil
import sys
import time
import zipfile

PACK_LIMIT = 1900 * 1024 * 1024        # each pk4 below 2 GB (32-bit zip offsets)
PACK_MAX_FILES = 60000                 # and below the 65535 entries of a zip without zip64
IMAGE_EXTS = (".tga", ".png", ".jpg", ".jpeg", ".dds")
# folders that stay loose: subtitles/ is written by make_subtitles.py after this step and holds its
# transcript cache (loose files are searched before the mod's pk4s, so a new .subs file wins)
LOOSE_DIRS = ("subtitles",)


def sources_dir(out_dir):
    return out_dir.rstrip("\\/") + "_sources"


def cache_save_dir(out_dir):
    return out_dir.rstrip("\\/") + "_cache"


def pk4_names(out_dir):
    mod = os.path.basename(out_dir.rstrip("\\/")).lower()
    return [n for n in os.listdir(out_dir)
            if n.lower().startswith("zz_%s_" % mod) and n.lower().endswith(".pk4")]


def unpack_mod(out_dir, quiet=False):
    """moves the packed loose files back into the mod folder and removes the pk4s made by pack_mod"""
    src = sources_dir(out_dir)
    moved = 0
    if os.path.isdir(src):
        for root, _dirs, names in os.walk(src):
            for n in names:
                a = os.path.join(root, n)
                b = os.path.join(out_dir, os.path.relpath(a, src))
                if os.path.exists(b):
                    os.remove(a)        # a newer generated copy is already there
                    continue
                os.makedirs(os.path.dirname(b), exist_ok=True)
                os.replace(a, b)
                moved += 1
        shutil.rmtree(src, ignore_errors=True)
    removed = 0
    if os.path.isdir(out_dir):
        for n in pk4_names(out_dir):
            os.remove(os.path.join(out_dir, n))
            removed += 1
    if not quiet and ( moved or removed ):
        print("unpacked: %d files back in %s, %d pk4 files removed" % (moved, out_dir, removed))
    return moved


# --- packing ---------------------------------------------------------------------------------

def write_pk4s(out_dir, prefix, entries, compression):
    """entries: (archive name, file path); splits at PACK_LIMIT / PACK_MAX_FILES"""
    names = []
    part, size, count, z = 0, 0, 0, None
    tmp = None
    for arc, path in sorted(entries):
        fsize = os.path.getsize(path)
        if z is None or size + fsize > PACK_LIMIT or count >= PACK_MAX_FILES:
            if z is not None:
                z.close()
                os.replace(tmp, tmp[:-5])
            name = "%s_%02d.pk4" % (prefix, part)
            tmp = os.path.join(out_dir, name + ".part")
            z = zipfile.ZipFile(tmp, "w", compression, allowZip64=False)
            names.append(name)
            part, size, count = part + 1, 0, 0
        z.write(path, arc)
        size += fsize
        count += 1
    if z is not None:
        z.close()
        os.replace(tmp, tmp[:-5])
    return names


def pack_mod(args, out_dir, fs):
    import d3cache
    mod = os.path.basename(out_dir.rstrip("\\/"))

    # 1. the image cache, written by d3cache.py
    save = cache_save_dir(out_dir)
    cache_dir = os.path.join(save, mod)
    droppable = d3cache.build_cache(fs, out_dir, cache_dir, max(1, args.jobs))

    # 2. what goes where
    data, cached_sources = [], []
    for root, dirs, names in os.walk(out_dir):
        rel_root = os.path.relpath(root, out_dir)
        if rel_root == ".":
            continue        # files at the top stay loose (description, cfgs, tool state, reports)
        if rel_root.replace("\\", "/").split("/")[0].lower() in LOOSE_DIRS:
            continue
        for n in names:
            path = os.path.join(root, n)
            rel = os.path.relpath(path, out_dir).replace("\\", "/")
            if n.endswith((".part", ".bad")):
                continue
            if rel.lower().startswith("imagecache/"):
                continue    # an image cache the game wrote into the mod folder: the pk4 one replaces it
            if rel.lower() in droppable:
                cached_sources.append((rel, path))
            else:
                data.append((rel, path))
    cache_entries = []
    imagecache = os.path.join(cache_dir, "imagecache")
    for root, _dirs, names in os.walk(imagecache):
        for n in names:
            if n.endswith(".dds"):
                path = os.path.join(root, n)
                cache_entries.append(("imagecache/" + os.path.relpath(path, imagecache).replace("\\", "/"), path))
    print("pack: %d cache files, %d other files, %d source images left out (fully cached)" % (
        len(cache_entries), len(data), len(cached_sources)))

    # 3. the pk4s, then the loose copies go to <mod>_sources
    for n in pk4_names(out_dir):
        os.remove(os.path.join(out_dir, n))
    made = write_pk4s(out_dir, "zz_%s_imgcache" % mod, cache_entries, zipfile.ZIP_STORED)
    made += write_pk4s(out_dir, "zz_%s_data" % mod, data, zipfile.ZIP_DEFLATED)
    src = sources_dir(out_dir)
    for rel, path in data + cached_sources:
        dst = os.path.join(src, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        os.replace(path, dst)
    for root, dirs, names in os.walk(out_dir, topdown=False):
        if root != out_dir and not os.listdir(root):
            os.rmdir(root)
    total = sum(os.path.getsize(os.path.join(out_dir, n)) for n in made)
    print("pack: %s (%.1f GB); the loose files are in %s" % (", ".join(made), total / 1073741824.0, src))
    return True
# End of Code Modification - Remaster Packing
