#!/usr/bin/env python3
"""Keeps the finished D3R textures as .png beside the extracted originals, for later work by hand.

    python export.py --game "D:/Games/DOOM 3" --work F:/d3r_work --assets F:/D3-Assets --redrawn F:/d3r_work/redrawn

--assets is the folder with "Index - textures.csv", which says where every original lies. The new pictures go to
<assets>/Remade/Textures in the same folders. Nothing outside of that folder is written. Every .png is read back and
compared with its source before it gets its name, so a stopped run just goes on where it was.
"""
import argparse, collections, csv, os, shutil, subprocess, sys, time
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image

import d3r

GUIDE = """REMADE DOOM 3 TEXTURES (D3R)

The folders are the same as those of the originals in "Doom 3\\Textures" and "Resurrection of Evil\\Textures".
All pictures are .png at full size. Open them in GIMP.

  name_d     colour, with the light and shadow taken out
  name_n     normal map. Green points DOWN (DirectX style). Blender wants it up: invert the green channel there.
  name_orm   red = ambient occlusion, green = roughness, blue = metal
  no ending  a picture without a surface: sign, screen, decal, light shape. It has the name of the original.
  name_lit   the colour with the original light still in it, for the few materials without these maps
  name_c     a decal that adds light. Its empty areas have to stay pure black.

Colours that share one normal map have it only once. The column "Normal map" of the index says where.
A second version of a name (name_2_d) belongs to a material that uses the same colour with other maps.

"Index - remade textures.csv" lists every file, its size, the original it was made from, the file the game reads, and
how it was made: "AI upscale" or "redrawn" (drawn new).

When exporting a PNG with transparency from GIMP, tick "Save color values from transparent pixels".
Keep the names and folders, so an edited picture can go back into the game. The game itself reads .tga.
"Materials" holds the game's material files that use these textures.

These are made from id Software's art, for private use.
"""


def game_runs():
    if os.name != "nt":
        return False
    t = subprocess.run(["tasklist", "/fo", "csv", "/nh", "/fi", "imagename eq dhewm3.exe"], capture_output=True, text=True).stdout
    return "dhewm3.exe" in t.lower()


def be_quiet():
    if os.name == "nt":
        import ctypes
        ctypes.windll.kernel32.SetPriorityClass(ctypes.c_void_p(-1), 0x40)      # idle priority


def copy(job):
    src, dst = job
    try:
        a = np.asarray(Image.open(src))
        if not (os.path.exists(dst) and os.path.getmtime(dst) >= os.path.getmtime(src)):
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            part = dst + ".part"
            Image.fromarray(a).save(part, format="PNG", compress_level=4)
            if not np.array_equal(a, np.asarray(Image.open(part))):
                raise ValueError("the copy differs")
            os.replace(part, dst)
        return dst, a.shape[1], a.shape[0], None
    except Exception as e:
        return dst, 0, 0, "%s: %s" % (src, e)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True)
    ap.add_argument("--work", required=True, help="the work folder of d3r.py")
    ap.add_argument("--assets", required=True)
    ap.add_argument("--redrawn", help="the folder redraw.py --look wrote: these pictures replace the upscaled ones")
    ap.add_argument("--jobs", type=int, default=6)
    ap.add_argument("--list", action="store_true", help="only say what would be copied")
    a = ap.parse_args()
    out = os.path.join(a.assets, "Remade", "Textures")
    files = os.path.join(a.work, "files")

    rows, folders = {}, collections.defaultdict(collections.Counter)
    with open(os.path.join(a.assets, "Index - textures.csv"), encoding="utf-8-sig", newline="") as f:
        for r in csv.DictReader(f):
            p = r["Original file in the game"].lower()
            here = r["File here"].replace("Textures\\", "", 1)
            rows[os.path.splitext(p)[0]] = (r["Game"], r["Type"], here, r["File here"])
            folders[os.path.dirname(p)][(r["Game"], r["Type"], here.rpartition("\\")[0])] += 1

    fs = d3r.GameFS(a.game, ["base", "d3xp"])
    img = d3r.Images(fs, files)
    texts = d3r.merge_roe(fs)
    sets, extra, cutouts, new = d3r.plan(fs, img, texts)
    normal = {rel: s.n for s in sets for rel in (s.d, s.orm)}
    source = {}     # made file -> the original picture it comes from
    for s in sets:
        first = s.dprog.leaves()[0]
        for rel in (s.d, s.orm) + ((s.n,) if s.own_n else ()):
            source.setdefault(rel, first)
    for prog, rel, _ in list(extra) + list(cutouts):
        source.setdefault(rel, prog.leaves()[0])
    for rel, _ in d3r.plain_images(fs, img, {**texts, **new}):
        source.setdefault(os.path.splitext(rel)[0] + ".tga", rel)

    found = {}
    for root, how in ((files, "AI upscale"), (a.redrawn, "redrawn")):
        for d, _, names in os.walk(root or ""):
            for n in names:
                if n.endswith((".tga", ".png")):
                    p = os.path.join(d, n)
                    found[os.path.splitext(os.path.relpath(p, root))[0].replace("\\", "/") + ".tga"] = (p, how)
    jobs, info, unknown = [], {}, []
    for rel, (p, how) in sorted(found.items()):
        if rel not in source:
            unknown.append(rel)
            continue
        key = os.path.splitext(source[rel].lower().replace("\\", "/"))[0]
        name = os.path.splitext(os.path.basename(rel))[0]
        if key in rows:
            game, kind, here, original = rows[key]
            folder = here.rpartition("\\")[0]
            if not rel.startswith(d3r.SET_DIR):
                name = os.path.splitext(here.rpartition("\\")[2])[0]
        else:
            around = folders.get(os.path.dirname(key))
            game, kind, folder = around.most_common(1)[0][0] if around else ("Doom 3", "Other", "Doom 3\\Other\\" + os.path.dirname(key).replace("/", "\\"))
            original = ""
        dst = os.path.join(out, *folder.split("\\"), name + ".png")
        if dst.lower() in info and not rel.startswith(d3r.SET_DIR):
            # some materials show the same colour without a PBR surface: that picture keeps the light painted in it
            dst = dst[:-4] + "_lit.png"
        if dst.lower() in info:
            sys.exit("two pictures for %s: %s and %s" % (dst, rel, info[dst.lower()][5]))
        info[dst.lower()] = [game, kind, os.path.relpath(dst, out), how, original, rel]
        jobs.append((p, dst))
    missing = [r for r in source if r not in found]
    print("%d pictures to keep, %d without an original in the index, %d planned but not made, %d made but used by nothing" % (
        len(jobs), sum(not i[4] for i in info.values()), len(missing), len(unknown)))
    print("not made:", missing[:10], "\nused by nothing:", unknown[:10])
    if a.list:
        for p, dst in jobs[::len(jobs) // 25]:
            print("  ", info[dst.lower()])
        return

    sizes, failed, start = {}, [], time.time()
    with ProcessPoolExecutor(a.jobs, initializer=be_quiet) as pool:
        for i in range(0, len(jobs), 60):
            while game_runs():
                time.sleep(20)
            for dst, w, h, error in pool.map(copy, jobs[i:i + 60]):
                sizes[dst] = (w, h)
                if error:
                    failed.append(error)
            n = min(i + 60, len(jobs))
            print("%d/%d, %.0f min left" % (n, len(jobs), (time.time() - start) / n * (len(jobs) - n) / 60), flush=True)
    with open(os.path.join(out, "Index - remade textures.csv"), "w", encoding="utf-8-sig", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Game", "Type", "File here", "How it was made", "Original", "File in the game", "Width", "Height", "Normal map"])
        here = {i[5]: i[2] for i in info.values()}
        for _, dst in jobs:
            i = info[dst.lower()]
            w.writerow(i + list(sizes[dst]) + [here.get(normal.get(i[5]), "")])
    with open(os.path.join(out, "Guide.txt"), "w", encoding="utf-8", newline="\r\n") as f:
        f.write(GUIDE)
    shutil.copytree(os.path.join(files, "materials"), os.path.join(out, "Materials"), dirs_exist_ok=True)
    print("FAILED %d" % len(failed), *failed[:40], sep="\n")
    sys.exit(bool(failed))


if __name__ == "__main__":
    main()
