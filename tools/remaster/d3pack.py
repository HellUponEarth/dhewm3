# Code Modification - Remaster Packing
"""
d3pack.py - the last step of d3remaster.py: packs the generated mod folder into .pk4 files with a
block compressed image cache, so the game loads it fast and it takes a fraction of the disk space.

Why: the mod's upscaled textures are about 20 GB of uncompressed .tga files. Every level load
decoded, mipmapped and compressed them again (about a minute instead of seven seconds). The engine's
image cache (buildImageCache, image_cacheCompressed) does that work once and keeps the result as
plain DXT1 / DXT5 .dds files; a cache file is used even when its source image is gone.

Steps:
 1. The engine is started once with fs_savepath = <mod>_cache and runs buildImageCache, which writes
    <mod>_cache/<mod>/imagecache/*.dds and imagecache/uncached.txt (the images it could not cache:
    uncompressed ones, cube maps, failures). Files already cached and still newer than their
    sources are kept, so a later run only redoes what changed. It needs a window (Vulkan).
 2. imagecache/ goes into zz_<mod>_imgcache_NN.pk4 (stored: .dds blocks don't deflate well and are
    read faster as they are), the rest of the mod into zz_<mod>_data_NN.pk4 (deflated), each pk4
    under 2 GB. Source images that are fully cached are left out. Loose files at the top of the mod
    folder (description.txt, the .cfg files, the tool's state and report files) stay loose.
 3. The packed loose files are MOVED (not deleted) to <mod>_sources next to the mod folder. Every
    run of d3remaster.py moves them back first (unpack_mod), so generation sees all its files and
    nothing is redone; --unpack does only that.
 4. The engine loads a map (--pack-verify-map) with a fresh save path and only the pk4s; any image
    it reports as missing is moved back as a loose file.
"""

import os
import re
import shutil
import subprocess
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


# --- the engine ------------------------------------------------------------------------------

def find_engine(args, game_root, tool_dir):
    """--engine, then the path remembered in engine.txt, then D3REMASTER_ENGINE, then next to the game"""
    remembered = os.path.join(tool_dir, "engine.txt")
    candidates = []
    if args.engine:
        if not os.path.isfile(args.engine):
            print("pack: --engine %s doesn't exist, looking elsewhere" % args.engine)
        candidates.append(args.engine)
    if os.path.exists(remembered):
        with open(remembered, encoding="utf-8") as f:
            candidates.append(f.read().strip())
    if os.environ.get("D3REMASTER_ENGINE"):
        candidates.append(os.environ["D3REMASTER_ENGINE"])
    for name in ("dhewm3.exe", "dhewm3"):
        candidates.append(os.path.join(game_root, name))
    for c in candidates:
        if c and os.path.isfile(c):
            if args.engine and os.path.abspath(c) == os.path.abspath(args.engine):
                with open(remembered, "w", encoding="utf-8") as f:
                    f.write(os.path.abspath(c) + "\n")
            return os.path.abspath(c)
    return None


def engine_log_path():
    """dhewm3 writes its console output to Documents/My Games/dhewm3/dhewm3log.txt on Windows"""
    if sys.platform == "win32":
        try:
            import ctypes
            buf = ctypes.create_unicode_buffer(260)
            ctypes.windll.shell32.SHGetFolderPathW(None, 5, None, 0, buf)     # CSIDL_PERSONAL
            docs = buf.value
        except Exception:
            docs = os.path.join(os.path.expanduser("~"), "Documents")
        return os.path.join(docs, "My Games", "dhewm3", "dhewm3log.txt")
    return os.path.join(os.path.expanduser("~"), ".local", "share", "dhewm3", "dhewm3log.txt")


def run_engine(engine, game_root, mod, save_path, commands, what):
    """starts the engine windowed with the mod and the given console commands, returns its log text"""
    cmd = [engine,
           "+set", "com_launcher", "0",
           "+set", "fs_basepath", game_root,
           "+set", "fs_savepath", save_path,
           "+set", "fs_game", mod,
           "+set", "r_fullscreen", "0",
           "+set", "com_skipIntroVideos", "1",
           "+set", "image_useCompression", "1",
           "+set", "image_useNormalCompression", "2"] + commands + ["+quit"]
    log_path = engine_log_path()
    print("%s: starting %s (a game window opens; leave it alone until it closes) ..." % (what, engine))
    start = time.time()
    proc = subprocess.run(cmd, cwd=os.path.dirname(engine), stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    text = proc.stdout.decode("latin-1", "replace") if proc.stdout else ""
    if os.path.exists(log_path) and os.path.getmtime(log_path) >= start - 1:
        with open(log_path, encoding="latin-1", errors="replace") as f:
            text += f.read()
    print("%s: engine finished after %.0f s (exit code %d)" % (what, time.time() - start, proc.returncode))
    return text


# --- packing ---------------------------------------------------------------------------------

def uncached_stems(cache_dir):
    """every path named in uncached.txt (also inside image programs like heightmap(x, 4)), lower case
    and without extension: source images on these paths are still needed"""
    stems = set()
    path = os.path.join(cache_dir, "uncached.txt")
    if os.path.exists(path):
        with open(path, encoding="latin-1") as f:
            for line in f:
                for tok in re.findall(r"[A-Za-z0-9_./\\-]+", line):
                    if "/" in tok or "\\" in tok:
                        stems.add(os.path.splitext(tok.replace("\\", "/").lower())[0])
    return stems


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


def pack_mod(args, out_dir, game_root, tool_dir):
    mod = os.path.basename(out_dir.rstrip("\\/"))
    if os.path.normcase(os.path.dirname(os.path.abspath(out_dir))) != os.path.normcase(os.path.abspath(game_root)):
        print("pack: the mod folder isn't next to the game's base folder, so the engine can't load it; "
              "the mod stays loose")
        return False
    engine = find_engine(args, game_root, tool_dir)
    if not engine:
        print("pack: no engine found (dhewm3.exe next to the game, or --engine <path> once), the mod stays loose")
        return False

    # 1. the image cache
    save = cache_save_dir(out_dir)
    os.makedirs(save, exist_ok=True)
    log = run_engine(engine, game_root, mod, save, ["+set", "image_cacheCompressed", "1", "+buildImageCache"], "image cache")
    summary = [l for l in log.splitlines() if l.startswith("buildImageCache:")]
    if not summary:
        print("pack: the engine didn't run buildImageCache (an engine build from before the image cache?), "
              "the mod stays loose")
        return False
    print("  " + summary[-1])
    cache_dir = os.path.join(save, mod, "imagecache")
    if not os.path.isdir(cache_dir):
        print("pack: no image cache in %s, the mod stays loose" % cache_dir)
        return False

    # 2. what goes where
    keep = uncached_stems(cache_dir)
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
            if n.lower().endswith(IMAGE_EXTS) and os.path.splitext(rel.lower())[0] not in keep:
                cached_sources.append((rel, path))
            else:
                data.append((rel, path))
    cache_entries = []
    for root, _dirs, names in os.walk(cache_dir):
        for n in names:
            path = os.path.join(root, n)
            cache_entries.append(("imagecache/" + os.path.relpath(path, cache_dir).replace("\\", "/"), path))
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

    # 4. a map load with only the pk4s: missing images come back as loose files
    if args.pack_verify_map and args.pack_verify_map.lower() != "none":
        verify = save.rstrip("\\/") + "_verify"
        shutil.rmtree(verify, ignore_errors=True)
        os.makedirs(verify, exist_ok=True)
        log = run_engine(engine, game_root, mod, verify,
                         ["+set", "image_cacheCompressed", "2", "+map", args.pack_verify_map], "check")
        missing = set()
        for m in re.finditer(r"Couldn't load image:?\s*([^\s\"']+)", log):
            missing.add(os.path.splitext(m.group(1).replace("\\", "/").lower())[0])
        restored = 0
        for rel, _path in cached_sources:
            if os.path.splitext(rel.lower())[0] in missing:
                a, b = os.path.join(src, rel), os.path.join(out_dir, rel)
                os.makedirs(os.path.dirname(b), exist_ok=True)
                os.replace(a, b)
                restored += 1
        shutil.rmtree(verify, ignore_errors=True)
        if "Couldn't load image" not in log:
            print("check: %s loaded without missing images" % args.pack_verify_map)
        else:
            print("check: %d images were missing on %s, %d of them restored as loose files" % (
                len(missing), args.pack_verify_map, restored))
    return True
# End of Code Modification - Remaster Packing
