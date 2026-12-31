#!/usr/bin/env python3
"""
loading.py - takes the pictures of Doom 3's loading screens again, from the same spots, with this engine and
whatever remade textures and models are installed, and makes the loading screens fill any screen shape.

  shots      starts the game, loads every level once, puts the camera where id's picture was taken and saves a
             screenshot. The game closes itself. About half a minute a level; don't touch mouse or keyboard
  pack       pictures and guis into <game>/D3R/zz_d3r_loading.pk4. The screens that show a painting instead of
             a level (hell) get id's painting x4 (Real-ESRGAN)

    py -3 -m pip install numpy "pillow>=11.2" onnx onnxruntime-directml
    py -3 loading.py shots --game "D:/GOGGames/DOOM 3" --work F:/d3r_work/loading
    py -3 loading.py pack  --game "D:/GOGGames/DOOM 3" --work F:/d3r_work/loading

Levels without a new picture keep id's picture and layout, so a pack can be made from a few levels. --level does
some levels again: shots are kept in <work>/shots until they are replaced.

To start a change: CAMERAS holds the spots, LOOK the settings the pictures are taken with, wide_loading() the
layout. The spots were measured by matching id's pictures against the level geometry.

The result is made from id Software's files: never commit it or upload it (docs/Licensing.md).
"""

import argparse
import glob
import math
import os
import re
import shutil
import subprocess
import sys
import zipfile

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import esrgan
from menu import PAD, Game, Gui, tga, upscale

# Level: eye x y z, pitch, yaw, then the width of the view in degrees on a 4:3 screen (g_fov) and optional console
# commands. id cut the bottom off most pictures to make room for the text; the pitch already makes up for that.
# enpro, delta2a and erebus4 stand a little in front of id's spot: id looked through the back of a flat wall there,
# which can't be seen, but the 3D panel that replaces the wall can.
CAMERAS = {
    "admin": (-61, -656.2, 119.7, 6.86, 89.5, 90.3),
    "alphalabs1": (-522.6, 3473.1, 75.3, 9.12, 147.6, 87.1, "trigger tbbeam", "trigger tbbeamlight", "trigger ep_endEmitter"),
    "alphalabs2": (-2025, 1815.6, -459.4, -1.06, -55.24, 89.9),
    "alphalabs3": (1449.4, -1579.9, -241.4, 4.81, 117.24, 64.9),
    "alphalabs4": (-626.5, -1071.4, -138.2, 3.45, -94.66, 65.2),
    "caverns1": (943, 966, 318, 6.6, -101, 89.6),
    "caverns2": (162.1, -440, -1385.3, 2.09, 25.85, 60, "trigger light_165", "trigger light_221", "trigger light_223", "trigger light_166", "trigger light_168"),
    "comm1": (-106.5, 2517.2, 1022.8, -43.29, 40.49, 74.4),
    "commoutside": (-7574.8, 391.4, 349.8, 16.2, -145.22, 65.1),
    "cpu": (52.7, 168, 66.8, 5.24, -114.41, 90),
    "cpuboss": (-27.5, -2142, 469.6, 10.23, 89.34, 84.5),
    "d3dm1": (417, 84, 594, 56.4, -139.5, 89.8),
    "d3dm2": (230, -291, 261.8, 0.36, 132.76, 89.2),
    "d3dm3": (-254.9, 179.1, 438.2, 25.74, 24.76, 89.9),
    "d3dm4": (-361.6, -400.2, 113.2, 0.18, 127.75, 90),
    "d3dm5": (-1225.4, -157.7, 73.9, 0.13, -140.22, 89.6),
    "delta1": (-1197.2, -2719.5, 71, 3.66, 1.62, 57.5),
    "delta2a": (-114.9, -947.4, -132.8, 2.3, 97.7, 100.8),
    "delta2b": (-88.1, 1427.8, 75.2, 1.03, -49.9, 74.4),
    "delta3": (4993.6, 1411.6, -195.5, 10.09, 92.62, 90.3),
    "delta4": (1669.9, 1624.3, -612.8, 2, -54.38, 60, "remove d4_tele_fx_engulf", "remove d4_tele_fx", "remove d4_cinematic_fx"),
    "delta5": (1140.7, -689.4, -60.1, 4.83, -118.96, 65.3),
    "enpro": (169.1, -1702.1, -3832.6, -57.08, 159.92, 78.1, "remove zombie1"),
    "hellhole": (-35.5, 370.5, 1730.1, 5.48, -73.88, 56, "wait 600"),
    "mars_city2": (-1783.9, -1348.9, 240.4, 0.68, 88.19, 90.3),
    "mc_underground": (103.9, -690.7, 93.1, 5.31, 61.9, 60.1),
    "monorail": (4619.6, 2920.2, 573.7, 16.74, 25.58, 60.1),
    "recycling1": (-1150, 3424, 305, 6, 0, 76),
    "recycling2": (527.4, 1017.5, 136.4, 3.15, 29.86, 59.7),
    "site3": (1272, -1503.5, -690.2, 3.42, 64.28, 69.7),
}
ROE_CAMERAS = {
    "d3ctf1": (851.2, 770.3, 156.6, -30.05, -142.67, 89.3),
    "d3ctf2": (-230.4, -868.3, 97.2, -15.6, 52.46, 90.2),
    "d3ctf3": (1399.3, 686.2, 69.5, -5.52, -49.78, 89.7),
    "d3ctf4": (3069.4, -3942.7, 828.6, 13.05, 90.16, 90),
    "d3xpdm1": (2907.5, -4369.2, -379.6, -0.57, -110.78, 90),
    "d3xpdm2": (-1101.3, -219.1, 216.5, 18.31, 47.38, 90),
    "d3xpdm3": (-58.5, -482.7, 65.9, -6.45, -129.6, 88.8),
    "d3xpdm4": (3500, -300, 60, -10, 160, 97.6),
    "deltax": (3661.6, 2291.3, -765.3, 13.43, 117.87, 93.6, "trigger bj_del3_sl2", 'script "sys.setShaderParm( 0, 1 ); $light_5507.setColor( 2, 0.12, 0.06 ); $light_2735.setColor( 2, 0.12, 0.06 ); $bj_del3_emit1.show(); $del3_skel3.show()"'),
    "erebus2": (-5393.1, 451.1, -265, 22.36, -145.37, 93.5),
    "erebus3": (-2536, 1888, 1052, 15.8, -35.8, 85.2),
    "erebus4": (-141.1, 766.3, 9.2, 13.23, -136.88, 93),
    "erebus5": (-7143.3, -3491.4, -44.3, 22.46, -138.71, 90.2),
    "erebus6": (50.2, 4837.5, 248.3, 3.85, -120.91, 89.5),
    "phobos1": (1712, 737, -934, 21.2, -52.3, 90),
    "phobos2": (449.5, -233, -1011.6, 1.4, -132.77, 90),
    "phobos3": (3442.1, -1542.7, -1096.6, 0.58, 116.68, 89.7),
    "phobos4": (1650.5, 2253.8, -812.5, 24.13, 56.61, 90.3),
}

# Best quality instead of best speed: a picture has all the time in the world. The rest of the look (bloom, colour
# fringes, brightness of the lights, path tracing on or off) is the player's own configuration. s_constantAmplitude: many lamps shine as
# bright as their hum is loud, so without it they are dark in a game without sound.
LOOK = """\
r_aspectRatio -1
r_gamma 1
r_brightness 1
r_vkDynamicResolution 0
r_vkFSR 0
r_vkTAA 1
r_vkGIAuto 0
r_vkGIQuality 3
r_vkGIResolution 1
r_vkReflResolution 1
r_vkHalfResParticles 0
r_vkMotionBlur 0
r_vkDOF 0
r_vkFilmGrain 0
r_screenshotFormat 2
r_swapInterval 1
com_showFPS 0
con_notifyTime 0
g_showHud 0
ui_showGun 0
g_skipViewEffects 1
g_lampFailures 0
r_vkEmbers 0
r_vkPTAuto 0
r_vkPTBounces 2
r_vkPTCandidates 32
r_vkPTSpatialSamples 8
r_vkPTHistoryFrames 128
g_scares 0
s_constantAmplitude 1
"""

SETTLE = 600        # --settle: frames between arriving at a spot and the shot: textures stream in, bounce light and smoke build up
SERIES = 3          # shots of each spot at each exposure, a second apart: many lamps flicker, the brightest one counts
EXPOSURES = (None, 1.5, 2.5, 4, 6.5, 10, 16)    # r_vkExposure: the player's own look first, then brighter. See picture()
STEP = {"recycling1": 6}                # pictures that need another step than the one nearest to id's brightness
PAINTING = 4 / 3    # shape of hell1, a painting instead of a shot (the game never shows the one of generic.gui)
FAR = 1400          # how far bars reach past the right edge of the 4:3 area, enough for a 32:9 screen


# --- taking the pictures -----------------------------------------------------------------------------------

def own_exposure(a, config):
    """console line that brings the player's r_vkExposure back"""
    if "r_vkExposure" in a.extra:
        return "r_vkExposure " + a.extra[a.extra.index("r_vkExposure") + 1]
    if os.path.isfile(config):
        with open(config, encoding="latin-1") as f:
            found = re.search(r'^seta?\s+r_vkExposure\s+"([^"]*)"', f.read(), re.I | re.M)
        if found:
            return "r_vkExposure " + found[1]
    return "reset r_vkExposure"


def level_config(level, camera, after, settle, exposure):
    x, y, z, pitch, yaw, fov = camera[:6]
    place = "setviewpos %g %g %g %g %g 0" % (x, y, z, pitch, yaw)
    lines = ["devmap game/%s%s" % ("mp/" if level.startswith(("d3dm", "d3xpdm", "d3ctf")) else "", level), "wait 60"]
    lines += LOOK.splitlines() + ["g_fov %g" % fov, exposure]
    # noclip, or the marine is pushed out of walls and falls; monsters are removed without leaving a corpse
    lines += ["god", "notarget", "noclip", "killMonsters", place, "wait 60"]
    lines += list(camera[6:])
    # some spots lie in a trigger that moves the player elsewhere after a while, so go back there again and again
    lines += [place, "wait %d" % (settle // 10)] * 10
    for step, value in enumerate(EXPOSURES):
        if value:
            lines += [place, "r_vkExposure %g" % value, "wait %d" % max(5, settle // 10)]
        for i in range(SERIES):
            lines += ["screenshot d3r_loading/%s_%d%d.png" % (level, step, i), "wait %d" % max(1, settle // 10)]
    lines.append(after)
    return "\n".join(lines) + "\n"


def take_shots(a, cameras, mod):
    """one start of the game for all levels of cameras"""
    if not cameras:
        return
    # The game writes its settings back when it closes. It gets a copy to write to, so the player's stay as they are
    config = os.path.join(os.path.abspath(a.work), "config")
    folder = os.path.join(config, mod or "base")
    os.makedirs(folder, exist_ok=True)
    own = os.path.join(a.save, mod or "base", "dhewm.cfg")
    if os.path.isfile(own):
        shutil.copyfile(own, os.path.join(folder, "dhewm.cfg"))
    # one file per level that calls the next one: the console holds only 64 KB of waiting commands
    levels = list(cameras)
    for i, level in enumerate(levels):
        after = "exec d3r_loading_%d.cfg" % (i + 1) if i + 1 < len(levels) else "quit"
        with open(os.path.join(folder, "d3r_loading_%d.cfg" % i), "w") as f:
            f.write(level_config(level, cameras[level], after, a.settle, own_exposure(a, own)))
    out = os.path.join(a.save, mod or "base", "d3r_loading")
    if os.path.isdir(out):
        shutil.rmtree(out)
    # the whole screen by default: Windows cuts a window that is as large as the screen or larger
    screen = (("r_fullscreen", 0), ("r_mode", -1), ("r_customWidth", a.size[0]), ("r_customHeight", a.size[1])) if a.size \
        else (("r_fullscreen", 1), ("r_fullscreenDesktop", 1))
    command = [a.exe, "+set", "fs_basepath", os.path.abspath(a.game), "+set", "fs_savepath", os.path.abspath(a.save),
               "+set", "fs_configpath", config]
    if mod:
        command += ["+set", "fs_game", mod]
    if a.addons:
        command += ["+set", "fs_addons", a.addons]
    for name, value in (("com_launcher", 0), ("com_skipIntro", 1), ("s_noSound", 1)) + screen:
        command += ["+set", name, str(value)]
    command += a.extra + ["+exec", "d3r_loading_0.cfg"]
    print("taking %d pictures, about %d minutes: please leave mouse and keyboard alone" % (len(levels), len(levels) // 2 + 1), flush=True)
    code = subprocess.call(command, cwd=os.path.dirname(os.path.abspath(a.exe)))
    done = os.path.join(a.work, "shots")
    os.makedirs(done, exist_ok=True)
    for path in glob.glob(os.path.join(out, "*.png")):
        shutil.move(path, os.path.join(done, os.path.basename(path)))
    if os.path.isdir(out) and not os.listdir(out):
        os.rmdir(out)
    missing = [l for l in levels if not shots(a, l)]
    print("the game closed with code %d, %d pictures missing%s" % (code, len(missing), ": " + " ".join(missing) if missing else ""), flush=True)


# --- the loading screens -------------------------------------------------------------------------------------

def shots(a, name):
    return sorted(glob.glob(os.path.join(a.work, "shots", name + "_[0-9][0-9].png")))


def brightness(im):
    a = np.asarray(im.convert("RGB").reduce(4)).astype(np.float32)
    lit = a.max((1, 2)) > 4         # id's pictures end in a black strip
    return a[lit].mean() if lit.any() else 0


def picture(paths, size, former, fixed=None):
    """The shot that shows the place as clearly as id's picture does, cut to 16:9 in case the window did not get the
    size it asked for. The game may be darker than that: good for playing, but a small, still picture without a
    flashlight can end up black. So a picture in the player's own look wins if it is bright enough, then the next exposure"""
    steps = {}
    for p in paths:
        im = Image.open(p).convert("RGB")
        steps.setdefault(p[-6], []).append((brightness(im), im))
    best = [max(steps[k], key=lambda s: s[0]) for k in sorted(steps)]
    wanted = max(brightness(former), 1)
    step = 0 if best[0][0] >= wanted else min(range(len(best)), key=lambda i: abs(np.log(max(best[i][0], 0.1) / wanted)))
    if fixed is not None:
        step = min(fixed, len(best) - 1)
    im = best[step][1]
    print("  brightness %.0f of 255 at exposure step %d, id's picture has %.0f" % (best[step][0], step, brightness(former)))
    w, h = im.size
    if w * 9 > h * 16:
        cut = (w - h * 16 / 9) / 2
        box = (cut, 0, w - cut, h)
    else:
        cut = (h - w * 9 / 16) / 2
        box = (0, cut, w, h - cut)
    # the engine shrinks pictures to a power of two by itself, without a good filter
    return np.asarray(im.resize(size, Image.LANCZOS, box=box)).astype(np.float32) / 255


def fade_sides(a):
    """darkens the left and right edge of a painting that stands in the middle of a wider, black screen"""
    n = a.shape[1] // 12
    edge = np.ones(a.shape[1], np.float32)
    edge[:n] = np.linspace(0, 1, n) ** 2
    edge[-n:] = edge[:n][::-1]
    a[..., :3] *= edge[None, :, None]
    return a


def background(aspect):
    """rect for a picture of that shape that covers the screen, or as much of its height as a narrower one can"""
    if aspect < 1.5:
        return "0, 0, 640, 480"
    wide = 480 * aspect
    # screens wider than the picture: scale it up to their width and cut off top and bottom
    test = '"gui::cstWidth" > %g' % wide
    return '( %s ) ? ( 0 - %s ) : %g, ( %s ) ? ( 240 - ( "gui::cstWidth" / %g ) ) : 0, ( %s ) ? "gui::cstWidth" : %g, ( %s ) ? ( "gui::cstWidth" / %g ) : 480' % (
        test, PAD, 320 - wide / 2, test, 2 * aspect, test, wide, test, aspect)


def wide_loading(data, aspect):
    """a loading gui for any screen shape: the picture covers the screen, title, text and loading bar stand at the left
    edge of the screen, and the dark bars run from there to the right edge"""
    gui = Gui(data)
    gui.put("BackgroundImage", rect=background(aspect), cstNoClipBackground=1)
    for name in ("Scanlines2", "BlackFade"):
        gui.put(name, rect='0 - %s, 0, "gui::cstWidth", 480' % PAD, cstNoClipBackground=1)
    gui.put("Desktop", noclip=1, backcolor="0, 0, 0, 1")
    for name in ("bgBlackTop", "bgBlackBottom"):
        rect = [v.strip() for v in gui.own(name, "rect")[0].split(",")]
        gui.put(name, rect="%s, %s, %d, %s" % (rect[0], rect[1], 640 + FAR, rect[3]))
    for name in ("bgBlackTop3", "bgBlackBottom3", "bgBlackBottomFill", "bgBlackBottomFade"):
        rect = gui.own(name, "rect")[0].split(",")
        gui.put(name, rect="%s,%s,%d,%s" % (rect[0], rect[1], int(rect[2]) + FAR, rect[3]))
        def longer(m):
            return re.sub(r'"(-?\d+) (-?\d+) (\d+) (-?\d+)"', lambda r: '"%s %s %d %s"' % (r[1], r[2], int(r[3]) + FAR, r[4]), m.group(0))
        gui.text = re.sub(r'^[ \t]*transition[ \t]+"%s::rect"[^\n]*' % name, longer, gui.text, flags=re.I | re.M)
    # everything between the picture and the fade moves to the left edge together, so scripts can stay as they are
    first, last = gui.window("bgBlackTop")[0], gui.window("BlackFade")[0]
    gui.text = "%swindowDef LeftEdge\n\t{\n\trect\t0 - %s, 0, %d, 480\n\tnoclip\t1\n\tnoevents\t1\n\t%s}\n\t%s" % (
        gui.text[:first], PAD, 640 + FAR, gui.text[first:last], gui.text[last:])
    return gui.text.encode("latin-1")


def build(a, base, both):
    files = {}
    size = (a.width, a.width // 2)
    def level(game, name):
        found = shots(a, name)
        gui = "guis/map/%s.gui" % name
        if found and gui in game.files:
            files["guis/assets/splash/%s.tga" % name] = tga(picture(found, size, Image.fromarray((game.image("guis/assets/splash/%s.tga" % name) * 255).astype(np.uint8)), STEP.get(name)))
            files[gui] = wide_loading(game.read(gui), 16 / 9)
            print("loading screen", name, flush=True)
        else:
            print("no new picture of", name, flush=True)
    for name in CAMERAS:
        level(base, name)
    if both:
        for name in ROE_CAMERAS:
            level(both, name)
    net = esrgan.Upscaler4x(esrgan.prepare("x4plus", a.work), tile=128, device=a.device)
    files["guis/assets/splash/hell1.tga"] = tga(fade_sides(upscale(net, base.image("guis/assets/splash/hell1.tga"))))
    files["guis/map/hell1.gui"] = wide_loading(base.read("guis/map/hell1.gui"), PAINTING)
    if both and "guis/map/hell.gui" in both.files:
        files["guis/map/hell.gui"] = wide_loading(both.read("guis/map/hell.gui"), PAINTING)
    return files


def main():
    ap = argparse.ArgumentParser(description="takes the pictures of the loading screens again and fits them to any screen")
    ap.add_argument("step", choices=("shots", "pack"))
    ap.add_argument("--game", required=True, help="the Doom 3 folder (the one with base in it)")
    ap.add_argument("--work", required=True, help="folder for the shots and the upscaler")
    ap.add_argument("--level", action="append", help="only this level (several times for more)")
    ap.add_argument("--no-roe", action="store_true", help="leave Resurrection of Evil out")
    ap.add_argument("--exe", help="shots: the game, default <game>/dhewm3.exe. Must be the engine that the remade levels are made for")
    ap.add_argument("--save", default=os.path.join(os.path.expanduser("~"), "Documents", "My Games", "dhewm3"),
                    help="shots: folder with your settings and saved games")
    ap.add_argument("--addons", help="shots: mods to load, full paths joined by ; (fs_addons), default <game>/D3R")
    ap.add_argument("--size", type=lambda s: [int(v) for v in s.split("x")], help="shots: size of the window, like 1280x720, default the whole screen")
    ap.add_argument("--settle", type=int, default=SETTLE, help="shots: frames to wait before each picture")
    ap.add_argument("--extra", nargs=argparse.REMAINDER, default=[], help="shots: more arguments for the game")
    ap.add_argument("--out", help="pack: default <game>/D3R/zz_d3r_loading.pk4")
    ap.add_argument("--width", type=int, choices=(2048, 4096), default=2048, help="pack: width of the pictures")
    ap.add_argument("--device", choices=("auto", "gpu", "cpu"), default="auto", help="pack: for the upscaler")
    a = ap.parse_args()
    folder, roe = os.path.join(a.game, "base"), os.path.join(a.game, "d3xp")
    if not glob.glob(os.path.join(folder, "pak*.pk4")):
        sys.exit("no Doom 3 in " + a.game)
    with_roe = not a.no_roe and bool(glob.glob(os.path.join(roe, "pak*.pk4")))
    if a.step == "shots":
        a.exe = a.exe or os.path.join(a.game, "dhewm3.exe")
        if not os.path.isfile(a.exe):
            sys.exit("no game at " + a.exe)
        mod = os.path.abspath(os.path.join(a.game, "D3R"))
        if a.addons is None and os.path.isdir(mod):
            a.addons = mod          # the launcher adds it in a normal start, and it is switched off here
        pick = lambda table: {l: c for l, c in table.items() if not a.level or l in a.level}
        take_shots(a, pick(CAMERAS), None)
        if with_roe:
            take_shots(a, pick(ROE_CAMERAS), "d3xp")
        return
    base = Game(folder)
    files = build(a, base, Game(folder, roe) if with_roe else None)
    out = a.out or os.path.join(a.game, "D3R", "zz_d3r_loading.pk4")
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with zipfile.ZipFile(out + ".part", "w", zipfile.ZIP_DEFLATED) as z:
        for name in sorted(files):
            z.writestr(name, files[name])
    os.replace(out + ".part", out)
    print("%s: %d files, %.0f MB" % (out, len(files), os.path.getsize(out) / 1e6))


if __name__ == "__main__":
    main()
