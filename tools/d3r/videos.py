#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""
videos.py - remasters Doom 3's and Resurrection of Evil's video files for the D3R mod: the intro, the
logos, the transmissions and PDA discs, and the clips on screens inside the levels.

The originals are RoQ files of 128 to 512 pixels, full of compression blocks. For every one of them this
  1. calms the block noise that changes from frame to frame (an average over time, only where nothing moves);
  2. upscales each frame x4 (Real-ESRGAN on the GPU, esrgan.py), 128 pixel videos twice;
  3. puts the colour and brightness of the original back, which the network shifts a little;
  4. calms what flickers in the result, the same way as in step 1;
  5. writes <name>.d3v next to where the original <name>.roq is in the game: same number of frames at the
     same speed, so the sound and the scripts still fit. The engine plays it instead of the RoQ file
     (r_hdVideos, neo/renderer/CinematicHD.cpp).

    py -3 -m pip install numpy "pillow>=11.2" onnx onnxruntime-directml av
    py -3 videos.py --game "D:/GOGGames/DOOM 3" --work F:/d3r_work                  everything
    py -3 videos.py --game ... --work ... --only sarge_mission --frames 300:390 --no-pack      a sample

A stopped run goes on with the video it was at. The results are made from id Software's files: never commit
or upload them (docs/Licensing.md).

A .d3v file, all numbers little endian:
    "D3V1", uint16 width, uint16 height, uint32 frames, uint32 groups
    groups times: uint32 first frame, uint32 file offset, uint32 size
    the groups: MPEG-1 video, each starts with a sequence header and a key frame and needs no other group
The colours are full range BT.601 (Y 0 to 255), unlike other MPEG-1 files: the dark scenes need every step.
"""

import argparse
import io
import os
import queue
import re
import struct
import sys
import threading
import time
import zipfile
from fractions import Fraction

import av
import av.filter
import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import esrgan

GROUP = 30          # frames per group: how far the engine decodes at most to get anywhere in a video
VERSION = 1         # raise it when the picture changes, so finished videos are made again


def target_size(w, h):
    """512 pixel videos fill the screen (4:3), the others are on screens in the levels or in the PDA"""
    if w >= 512 and w == h:
        return 1440, 1080
    s = 1024 // max(w, h)
    return w * s, h * s


def find_videos(game, roe):
    """{path in the game: (archive, name in it)}; the last archive wins, like in the engine"""
    found = {}
    for folder in ["base"] + (["d3xp"] if roe else []):
        d = os.path.join(game, folder)
        for pak in sorted(os.listdir(d)):
            if re.match(r"(pak|game)\d+\.pk4$", pak.lower()):
                with zipfile.ZipFile(os.path.join(d, pak)) as z:
                    for n in z.namelist():
                        if n.lower().endswith(".roq"):
                            found[n.replace("\\", "/").lower()] = (os.path.join(d, pak), n)
    return found


class Calm:
    """averages a pixel over time as long as it changes less than the threshold: noise goes, motion stays"""

    def __init__(self, w, h, once, total, frames):
        g = self.graph = av.filter.Graph()
        src = g.add_buffer(width=w, height=h, format="gbrp", time_base=Fraction(1, 1000))
        t = "0a={0}:0b={1}:1a={0}:1b={1}:2a={0}:2b={1}:s={2}".format(once, total, frames)
        f = g.add("atadenoise", t)
        out = g.add("buffersink")
        src.link_to(f)
        f.link_to(out)
        g.configure()
        self.n = 0

    def _take(self):
        while True:
            try:
                yield self.graph.pull().to_ndarray(format="rgb24")
            except (av.error.BlockingIOError, av.error.EOFError):
                return

    def push(self, rgb):
        f = av.VideoFrame.from_ndarray(rgb, format="rgb24").reformat(format="gbrp")
        f.pts, f.time_base = self.n, Fraction(1, 1000)
        self.n += 1
        self.graph.push(f)
        yield from self._take()

    def end(self):
        self.graph.push(None)
        yield from self._take()


def calmed(frames, w, h, *settings):
    c = Calm(w, h, *settings)
    for f in frames:
        yield from c.push(f)
    yield from c.end()


def source_frames(data, first, last):
    done, total = 0, frame_count(data)
    with av.open(io.BytesIO(data), format="roq") as c:
        try:
            for f in c.decode(video=0):
                if done >= last:
                    break
                if done >= first:
                    yield f.to_ndarray(format="rgb24")
                done += 1
        except av.error.InvalidDataError:
            if done < total:        # most files end in a few stray bytes after the last frame
                raise


def ahead(frames, n=4):
    """makes the frames on a thread of its own, up to n of them early: the GPU never waits for the CPU"""
    q, stop = queue.Queue(n), threading.Event()

    def put(item):
        while not stop.is_set():
            try:
                return q.put(item, timeout=0.5)
            except queue.Full:
                pass

    def work():
        try:
            for f in frames:
                put((f, None))
                if stop.is_set():
                    return
            put((None, StopIteration()))
        except Exception as e:
            put((None, e))

    threading.Thread(target=work, daemon=True).start()
    try:
        while True:
            f, e = q.get()
            if isinstance(e, StopIteration):
                return
            if e is not None:
                raise e
            yield f
    finally:
        stop.set()


def blur(a, r):
    """box blur, twice (close to a gaussian)"""
    for _ in range(2):
        for axis in (0, 1):
            pad = [(0, 0)] * 3
            pad[axis] = (r + 1, r)
            c = np.cumsum(np.pad(a, pad, mode="edge"), axis, dtype=np.float64)
            n = a.shape[axis]
            a = ((np.take(c, range(2 * r + 1, 2 * r + 1 + n), axis) - np.take(c, range(n), axis))
                 / (2 * r + 1)).astype(np.float32)
    return a


def resize(a, w, h, how=Image.LANCZOS):
    return np.stack([np.asarray(Image.fromarray(a[..., i]).resize((w, h), how)) for i in range(3)], -1)


def half_precision(path):
    """a copy of the network that calculates with 16 bit numbers: faster on the GPU, same picture"""
    half = path[:-5] + "_16.onnx"
    if not os.path.isfile(half):
        import onnx
        from onnx import TensorProto, numpy_helper
        m = onnx.load(path)
        sizes = {n.input[2] for n in m.graph.node if n.op_type == "Resize"}     # these stay 32 bit by definition
        for t in m.graph.initializer:
            if t.data_type == TensorProto.FLOAT and t.name not in sizes:
                t.CopyFrom(numpy_helper.from_array(numpy_helper.to_array(t).astype(np.float16), t.name))
        for v in list(m.graph.input) + list(m.graph.output):
            v.type.tensor_type.elem_type = TensorProto.FLOAT16
        onnx.save(m, half + ".part")
        os.replace(half + ".part", half)
    return half


class HalfUpscaler(esrgan.Upscaler4x):
    def run(self, x):
        return super().run(x.astype(np.float16)).astype(np.float32)


class Network:
    """one x4 network; starts again with smaller tiles when the graphics driver gives up"""

    def __init__(self, model, cache, device, tile, gentle):
        self.args = (half_precision(esrgan.prepare(model, cache)), tile, device)
        self.model, self.rest, self.net = model, 4.0 if gentle else 0.0, None

    def __call__(self, rgb):
        for attempt in range(4):
            try:
                if self.net is None:
                    self.net = HalfUpscaler(*self.args)
                    self.net.rest = self.rest
                    print("AI upscaler %s: %s, %d pixel tiles" % (self.model, self.net.provider, self.args[1]), flush=True)
                return np.clip(self.net.upscale(rgb, wrap=False), 0.0, 1.0)
            except Exception as e:      # Windows resets the driver when a tile takes over two seconds
                self.net, self.args = None, (self.args[0], max(64, self.args[1] // 2), self.args[2])
                print("AI upscaler failed (%s), trying again" % str(e)[:200])
                time.sleep(5 * (attempt + 1))
        raise RuntimeError("the AI upscaler failed four times")


class Upscaler:
    def __init__(self, *args, fast=False):
        # x4plus keeps the most of a face; what the 128 pixel videos need after it is clean lines, and the
        # small network draws those just as well, 15 times faster
        self.second = Network("general", *args)
        self.first = self.second if fast else Network("x4plus", *args)

    def draw(self, rgb8, w):
        """the GPU's part"""
        src = rgb8.astype(np.float32) / 255.0
        up = self.first(src)
        return src, self.second(up) if w > up.shape[1] else up

    @staticmethod
    def finish(src, up, w, h):
        sh, sw = src.shape[:2]
        # the broad colours come from the original; the difference is blurred, or its blocks would return
        shift = blur(src - resize(up, sw, sh, Image.BOX), max(1, sw // 64))
        out = resize(up, w, h) + resize(shift, w, h, Image.BILINEAR)
        return np.clip(out * 255.0 + 0.5, 0, 255).astype(np.uint8)


def to_yuv(rgb):
    """full range BT.601, 4:2:0"""
    a = rgb.astype(np.float32)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    y = 0.299 * r + 0.587 * g + 0.114 * b
    half = lambda c: (c[::2, ::2] + c[1::2, ::2] + c[::2, 1::2] + c[1::2, 1::2]) * 0.25
    u, v = half((b - y) * (0.5 / 0.886)) + 128.0, half((r - y) * (0.5 / 0.701)) + 128.0
    planes = [np.clip(p + 0.5, 0, 255).astype(np.uint8).reshape(-1, y.shape[1]) for p in (y, u, v)]
    return av.VideoFrame.from_ndarray(np.concatenate(planes), format="yuv420p")


def encode(frames, w, h, quality, path):
    """the .d3v file; returns the number of frames in it"""
    enc = av.CodecContext.create("mpeg1video", "w")
    enc.width, enc.height, enc.pix_fmt = w, h, "yuv420p"
    enc.time_base, enc.framerate = Fraction(1, 30), Fraction(30, 1)     # the engine takes the speed from the RoQ
    enc.gop_size, enc.max_b_frames = GROUP, 0
    enc.options = {"flags": "+qscale", "global_quality": str(int(quality * 118)), "mbd": "rd", "trellis": "1",
                   "cmp": "satd", "subcmp": "satd"}
    groups, count = [], 0

    def store(packets):
        nonlocal count
        for p in packets:
            if p.is_keyframe:
                groups.append((count, bytearray()))
            groups[-1][1].extend(bytes(p))
            count += 1

    for i, rgb in enumerate(frames):
        f = to_yuv(rgb)
        f.pts, f.time_base = i, Fraction(1, 30)
        store(enc.encode(f))
    store(enc.encode(None))
    offset = 16 + 12 * len(groups)
    head = struct.pack("<4sHHII", b"D3V1", w, h, count, len(groups))
    for first, data in groups:
        head += struct.pack("<III", first, offset, len(data))
        offset += len(data)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".part", "wb") as f:
        f.write(head)
        for _, data in groups:
            f.write(data)
    os.replace(path + ".part", path)    # a stopped run never leaves half a video
    return count


def counted(frames, total, name):
    start = time.time()
    for i, f in enumerate(frames, 1):
        yield f
        if i % 100 == 0 or i == total:
            s = time.time() - start
            print("%s %d/%d frames, %.0f min left" % (name, i, total, s / i * (total - i) / 60), flush=True)


def frame_count(data):
    """the number of picture chunks"""
    pos, n = 8, 0
    while pos + 8 <= len(data):
        kind, size = struct.unpack_from("<HI", data, pos)
        n += kind == 0x1011
        pos += 8 + size
    return n


def make(name, data, up, out, quality, first=0, last=1 << 30):
    with av.open(io.BytesIO(data), format="roq") as c:
        w, h = next(c.decode(video=0)).to_ndarray(format="rgb24").shape[1::-1]
    tw, th = target_size(w, h)
    total = min(frame_count(data), last) - first
    # every ahead() is a stage that works at the same time as the others
    f = ahead(calmed(source_frames(data, first, last), w, h, 0.02, 0.04, 5))
    f = ahead(up.draw(x, tw) for x in f)
    f = ahead(up.finish(src, x, tw, th) for src, x in f)
    f = ahead(calmed(counted(f, total, name), tw, th, 0.02, 0.04, 5))
    made = encode(f, tw, th, quality, out)
    if made != total:
        os.remove(out)
        raise RuntimeError("%d frames came out of %d" % (made, total))
    return tw, th, made


def pack(files, mod):
    """stored, not compressed: the engine reads them while the game runs"""
    os.makedirs(mod, exist_ok=True)
    for n in os.listdir(mod):
        if re.match(r"d3r_video\d+\.pk4$", n):
            os.remove(os.path.join(mod, n))
    part, size, z = 0, 0, None
    for rel, p in sorted(files.items()):
        s = os.path.getsize(p)
        if z is None or size + s > 1900 << 20:      # the engine's zip limit
            if z:
                z.close()
            z = zipfile.ZipFile(os.path.join(mod, "d3r_video%02d.pk4" % part), "w", allowZip64=False)
            part, size = part + 1, 0
        z.write(p, rel, zipfile.ZIP_STORED)
        size += s
    if z:
        z.close()
    print("packed %d videos into %d archives in %s" % (len(files), part, mod))


def low_priority():
    try:
        if os.name == "nt":
            import ctypes
            ctypes.windll.kernel32.SetPriorityClass(ctypes.c_void_p(-1), 0x40)      # idle priority
        else:
            os.nice(19)
    except (OSError, AttributeError):
        pass


def main():
    ap = argparse.ArgumentParser(description="remasters the videos of your own copy of Doom 3")
    ap.add_argument("--game", required=True, help="the Doom 3 folder (the one with base and d3xp in it)")
    ap.add_argument("--mod", help="the mod folder to write (default: <game>/D3R)")
    ap.add_argument("--work", required=True, help="folder for the finished videos before they are packed")
    ap.add_argument("--only", action="append", default=[], help="only videos whose path contains this")
    ap.add_argument("--frames", default="0:", help="first:last, for a sample")
    ap.add_argument("--no-roe", action="store_true", help="leave Resurrection of Evil out")
    ap.add_argument("--no-pack", action="store_true", help="don't write the mod folder")
    ap.add_argument("--list", action="store_true", help="only show what there is to do")
    ap.add_argument("--quality", type=float, default=3.0, help="2 = best and biggest, 5 = small")
    ap.add_argument("--fast", action="store_true", help="small network only: 15 times faster, softer faces")
    ap.add_argument("--device", default="gpu", choices=("gpu", "cpu", "auto"))
    ap.add_argument("--tile", type=int, default=256, help="network tile size; smaller is gentler on the GPU")
    ap.add_argument("--gentle", action="store_true", help="work slowly in the background while a game runs")
    a = ap.parse_args()
    if a.gentle:
        a.tile = 64
        low_priority()
    first, last = (int(x) if x else d for x, d in zip(a.frames.split(":"), (0, 1 << 30)))
    sample = first > 0 or last < 1 << 30
    roe = not a.no_roe and os.path.exists(os.path.join(a.game, "d3xp", "pak000.pk4"))
    videos = {n: e for n, e in find_videos(a.game, roe).items() if not a.only or any(o.lower() in n for o in a.only)}
    todo, done, seconds = [], {}, 0
    for n, (pak, inside) in sorted(videos.items()):
        with zipfile.ZipFile(pak) as z:
            data = z.read(inside)
        out = os.path.join(a.work, "video_v%d%s" % (VERSION, "_sample" if sample else ""),
                           *(os.path.splitext(n)[0] + ".d3v").split("/"))
        done[os.path.splitext(n)[0] + ".d3v"] = out
        count = frame_count(data)
        seconds += count / max(1, data[6])
        ready = os.path.exists(out) and not sample
        if a.list:
            print("%-50s %5d frames%s" % (n, count, ", done" if ready else ""))
        if not ready:
            todo.append((n, pak, inside, out))
    print("%d videos, %.0f minutes, %d still to make" % (len(videos), seconds / 60, len(todo)))
    if a.list:
        return
    todo.sort(key=lambda t: t[0].startswith("sound/"))      # the cutscenes first, the long PDA discs last
    failed, up = [], None
    for n, pak, inside, out in todo:
        up = up or Upscaler(os.path.join(a.work, "_ai"), a.device, a.tile, a.gentle, fast=a.fast)
        try:
            with zipfile.ZipFile(pak) as z:
                data = z.read(inside)
            w, h, count = make(n, data, up, out, a.quality, first, last)
            print("%s: %dx%d, %d frames, %.1f MB" % (n, w, h, count, os.path.getsize(out) / 1e6), flush=True)
        except Exception as e:
            failed.append("%s: %s" % (n, e))
            print("FAILED " + failed[-1], flush=True)
    if failed:
        print("%d videos failed; run the tool again to retry them" % len(failed))
        sys.exit(1)
    if not a.no_pack and not sample and not a.only:
        pack(done, a.mod or os.path.join(a.game, "D3R"))


if __name__ == "__main__":
    main()
