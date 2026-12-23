#!/usr/bin/env python3
# Code Modification - Remaster Subtitles: subtitles for the PDA audio logs and videos.
#
# Doom 3 ships no transcripts of its audio logs and video briefings, so this script makes them on
# the player's own PC with speech recognition (faster-whisper, MIT licensed; it downloads the
# Whisper model it uses on the first run). It reads the PDA declarations (newpdas/*.pda) for the
# sound shaders their audio logs and videos play, finds each shader's sound file, transcribes it
# and writes <mod folder>/subtitles/d3remaster.subs, which the game shows with g_subtitles 1:
#
#     "sound shader" {
#         <start seconds> <end seconds> "text"
#     }
#
# The text is derived from the game's audio: it stays in the player's mod folder like the other
# generated files and must not be shared. Transcripts are kept in subtitles/transcripts.json, so a
# second run only does what is missing (or everything again with --force / another --model).
#
# usage: python make_subtitles.py --game "<DOOM 3>\base" [--out "<DOOM 3>\d3remaster"]
#        [--model small.en] [--device cpu|cuda|auto]

import argparse
import io
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from d3remaster import GameFS     # noqa: E402  (the pk4 / folder reader of the texture tool)

VERSION = "1.0"
SOUND_EXTS = (".wav", ".ogg")


def pda_sound_shaders(fs):
    """sound shader names played by PDA audio logs ('audio' decls) and videos ('video' decls)"""
    names = []
    for path in fs.list("newpdas/", ".pda") + fs.list("pdas/", ".pda"):
        text = (fs.read(path) or b"").decode("latin-1")
        text = re.sub(r"//[^\n]*", "", text)
        for decl in re.finditer(r"(?m)^\s*(audio|video)\s+\S+\s*\{(.*?)\}", text, re.S):
            m = re.search(r'(?m)^\s*audio\s+"?([^"\s]+)"?', decl.group(2))
            if m and m.group(1).lower() not in (n.lower() for n in names):
                names.append(m.group(1))
    return names


def sound_shader_files(fs):
    """sound shader name (lower case) -> its first sound file"""
    shaders = {}
    for path in fs.list("sound/", ".sndshd"):
        text = (fs.read(path) or b"").decode("latin-1")
        text = re.sub(r"//[^\n]*", "", text)
        for m in re.finditer(r"(?m)^\s*([A-Za-z0-9_/.\-]+)\s*\{([^}]*)\}", text):
            for tok in re.findall(r'"?([A-Za-z0-9_/\\.\-]+)"?', m.group(2)):
                if tok.lower().endswith(SOUND_EXTS):
                    shaders.setdefault(m.group(1).lower(), tok.replace("\\", "/"))
                    break
    return shaders


def read_sound(fs, path):
    """the game loads the .ogg when the .wav named in the shader is not there"""
    base = os.path.splitext(path)[0]
    for candidate in (path, base + ".ogg", base + ".wav"):
        data = fs.read(candidate)
        if data:
            return data
    return None


def quote(text):
    # the game reads the file with idLexer: no escapes, so double quotes become single ones
    return '"%s"' % text.replace('"', "'").replace("\n", " ").strip()


def main():
    ap = argparse.ArgumentParser(description="subtitles for the Doom 3 PDA audio logs and videos")
    ap.add_argument("--game", required=True, action="append", help="the game's base folder (repeat for more)")
    ap.add_argument("--out", default=None, help="mod folder (default: d3remaster next to the first --game folder)")
    ap.add_argument("--model", default="small.en",
                    help="Whisper model: tiny.en, base.en, small.en (default), medium.en, large-v3 (better, slower, bigger download)")
    ap.add_argument("--device", default="cpu", choices=("cpu", "cuda"), help="cuda needs an NVIDIA GPU with CUDA 12 and cuDNN 9 installed")
    ap.add_argument("--force", action="store_true", help="transcribe again what was done before")
    args = ap.parse_args()

    try:
        from faster_whisper import WhisperModel
    except ImportError:
        sys.exit("make_subtitles: faster-whisper is missing: python -m pip install faster-whisper")

    fs = GameFS(args.game)
    out_dir = args.out or os.path.join(os.path.dirname(os.path.abspath(args.game[0])), "d3remaster")
    sub_dir = os.path.join(out_dir, "subtitles")
    os.makedirs(sub_dir, exist_ok=True)
    cache_path = os.path.join(sub_dir, "transcripts.json")
    cache = {}
    if os.path.exists(cache_path) and not args.force:
        with open(cache_path, encoding="utf-8") as f:
            cache = json.load(f)

    tracks = pda_sound_shaders(fs)
    files = sound_shader_files(fs)
    print("make_subtitles %s: %d PDA audio logs and videos" % (VERSION, len(tracks)))

    model = None
    for i, shader in enumerate(tracks):
        key = shader.lower()
        if key in cache and cache[key].get("model") == args.model:
            continue
        path = files.get(key)
        data = read_sound(fs, path) if path else None
        if not data:
            print("  %s: no sound file found, skipped" % shader)
            continue
        if model is None:
            compute = "int8" if args.device == "cpu" else "float16"
            print("loading Whisper model %s on %s (downloaded on the first run) ..." % (args.model, args.device))
            model = WhisperModel(args.model, device=args.device, compute_type=compute)
        segments, _info = model.transcribe(io.BytesIO(data), language="en", beam_size=5, vad_filter=True)
        cues = [[round(s.start, 2), round(s.end, 2), s.text.strip()] for s in segments if s.text.strip()]
        cache[key] = {"shader": shader, "model": args.model, "cues": cues}
        print("  [%d/%d] %s: %d lines" % (i + 1, len(tracks), shader, len(cues)))
        # saved after every track, so a stopped run goes on where it was
        tmp = cache_path + ".part"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(cache, f, indent=1)
        os.replace(tmp, cache_path)

    # the game's file: Latin-1 like the rest of the game text
    with open(os.path.join(sub_dir, "d3remaster.subs"), "w", encoding="latin-1", errors="replace", newline="\n") as f:
        f.write("// d3remaster subtitles, made by make_subtitles.py from your copy of the game (not for sharing)\n")
        for entry in sorted(cache.values(), key=lambda e: e["shader"].lower()):
            f.write('"%s" {\n' % entry["shader"])
            for start, end, text in entry["cues"]:
                f.write("\t%.2f %.2f %s\n" % (start, end, quote(text)))
            f.write("}\n")
    print("done: %d subtitle tracks in %s" % (len(cache), os.path.join(sub_dir, "d3remaster.subs")))


if __name__ == "__main__":
    main()
# End of Code Modification - Remaster Subtitles
