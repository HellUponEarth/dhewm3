#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Builds the gore sound packs ( neo/game/GoreSounds.h plays them ).

    goresounds.py --pack WAProd_Gore_Sounds_FX.zip --gargle gargling-water.mp3 --out DIR [--voices DIR]

writes two packs, because the recordings come under different terms:

    zz_d3r_gurgle.pk4       dying breaths made from a gargling recording, and drops of blood that are calculated here
    zz_d3r_gore_sounds.pk4  tearing, bones, guts, dragging, cut from the bought W. A. Production sample pack,
                            and with --voices the three spirit voices of the horror director, from the same maker

and preview/*.mp3 to listen to. The recordings are not in this repository, and neither are the packs.

Needs numpy, and ffmpeg with libvorbis. To change which recording is used for what, edit PICKS. To change how loud
something is or how far it carries, edit SHADERS.
"""
import argparse, os, subprocess, tempfile, wave, zipfile
import numpy as np

SR = 44100
rng = np.random.default_rng(1993)

# Which numbered recordings of the pack: chosen by length, how sudden they are, how bright and how deep.
PICKS = {
    'cut': [('Stab', n) for n in (1, 11, 17, 18, 19, 21, 25, 26, 27, 37)],
    'tear': [('Squelch', n) for n in (2, 11, 16, 18, 24, 25, 28, 34, 43, 44, 48, 56)],
    'bone': [('Break', n) for n in (13, 15, 17, 21, 22, 25, 32, 35, 39, 41, 48, 59)],
    'guts': [('Squelch', n) for n in (6, 22, 27, 35, 38, 40, 52, 53)],
    'splat': [('Squelch', n) for n in (4, 5, 12, 23, 31, 32, 36, 37, 51, 55)],
}
FILES = {kind: f'WAV/{kind}{plural}/WAGSF_FX_{kind}_{{}}.wav' for kind, plural in
         (('Stab', 's'), ('Squelch', 'es'), ('Break', 's'), ('Texture', 's'))}
FILES.update({kind: f'WAV/Vocals/WAGSF_Vocal_{kind}_{{:02d}}.wav' for kind in ('Creature', 'Male', 'Female')})
# a body blown apart: something deep and wet, something breaking, and a hard hit in front
BURSTS = [(49, 14, 21), (51, 16, 26), (48, 18, 37), (5, 10, 11), (44, 12, 19), (17, 19, 25)]
DRAGS = (4, 8, 9, 17, 18, 26)
# a dead body that jumps up: a voice, and something that is not human under it. The pack has no cry over 0.7 s.
SCREAMS = [('Male', 23, 19), ('Male', 22, 16), ('Male', 14, 17), ('Female', 1, 24)]
GASPS = (5, 12, 15, 26)         # the ones that are more breath than voice

# the voices that whisper behind the player: sound shader, end of the file name
VOICES = {'horror_voice_hello': 'Hello.wav', 'horror_voice_here': 'ImHere.wav', 'horror_voice_behind': 'BehindYou.wav'}

SHADERS = {     # volume dB, distances in metres
    'cut': (-4, 1, 20), 'tear': (0, 2, 30), 'bone': (0, 2, 30), 'burst': (3, 3, 45), 'guts': (-3, 1, 20),
    'splat': (-6, 1, 18), 'drag': (-5, 1, 18), 'drip': (-14, 0.5, 9), 'drip_metal': (-14, 0.5, 10),
    'scream': (6, 4, 60), 'gasp': (-4, 1, 16),
    'horror_voice_hello': (0, 1, 12), 'horror_voice_here': (0, 1, 12), 'horror_voice_behind': (0, 1, 12),
    'horror_drag': (0, 5, 40), 'horror_light_dies': (-6, 1, 12),
    # quieter than the monsters' idle sounds: they last for seconds, and as loud as a death cry they drown everything
    'gurgle': (-14, 1.5, 24), 'gurgle_deep': (-13, 2, 28),
}


def load(path):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-ac', '1', '-ar', str(SR), '-f', 'f32le', '-'],
                         capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.float32).astype(float)


def curve(points, t):
    return np.interp(t, [p[0] for p in points], [p[1] for p in points])


def smooth(x, ms):
    k = np.hanning(max(int(SR * ms / 1000), 3))
    return np.convolve(x, k / k.sum(), 'same')


def loudness(x, ms):
    return np.sqrt(np.maximum(smooth(x * x, ms), 0))


def fade(x, begin, end):
    x = x.copy()
    n = max(int(begin * SR), 1)
    x[:n] *= np.linspace(0, 1, n)
    n = max(int(end * SR), 1)
    x[-n:] *= np.linspace(1, 0, n) ** 2
    return x


def level(x, db):
    """The loudest 50 ms get this level; single spikes are rounded off instead of holding everything else down."""
    for _ in range(3):
        x = x * 10 ** (db / 20) / loudness(x, 50).max()
        x = np.tanh(x / .95) * .95
    return x


def hit(x, longest, tail):
    """Without the run-up, so that it is heard when it happens."""
    e = loudness(x, 12)
    start = max(int(np.argmax(e > e.max() * .3)) - int(.012 * SR), 0)
    x = x[start:start + int(longest * SR)]
    e = loudness(x, 40)
    last = len(e) - int(np.argmax(e[::-1] > e.max() * .02))
    return fade(x[:max(last, int(.1 * SR))], .003, tail)


def place(parts):
    y = np.zeros(int(max(t * SR + len(p) for t, p, _ in parts)) + 1)
    for t, p, gain in parts:
        i = int(t * SR)
        y[i:i + len(p)] += p * gain
    return y


# --- dying breaths ---

def cut(x, a, b, begin=.006, end=.05):
    return fade(x[int(a * SR):int(b * SR)], begin, end)


def speed(x, s):
    """s below 1 = slower and deeper; may change over time."""
    at = np.cumsum(1 / np.broadcast_to(s, x.shape))
    return np.interp(np.interp(np.arange(int(at[-1])), at, np.arange(len(x))), np.arange(len(x)), x)


def stretch(x, factor, pitch=1.0):
    """Longer, at the same or another pitch."""
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-f', 'f32le', '-ar', str(SR), '-ac', '1', '-i', '-', '-af',
                          f'rubberband=tempo={1 / factor}:pitch={pitch}', '-f', 'f32le', '-'],
                         input=x.astype(np.float32).tobytes(), capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.float32).astype(float)


def scream(voice, creature):
    """Starts at full force, breaks and falls at the end."""
    v = level(stretch(hit(voice, 1, .05), 2.3, 1.05), -8)
    v = speed(v, curve([(0, 1.08), (.25, 1), (.9, .97), (1.6, .72)], np.arange(len(v)) / SR))
    c = level(stretch(hit(creature, 1, .05), 2.1, .62), -8)
    return level(fade(place([(0, v, 1), (.01, c, .7)]), .004, .35), -5)


def darken(x, points):
    """Low pass whose corner frequency moves over time: the throat fills up."""
    n = 2048
    window = np.hanning(n + 1)[:n]
    x0 = np.concatenate([np.zeros(n), x, np.zeros(n)])
    y = np.zeros(len(x0) + n)
    f = np.fft.rfftfreq(n, 1 / SR)
    for i in range(0, len(x0) - n, n // 2):
        corner = curve(points, max(i - n / 2, 0) / SR)
        y[i:i + n] += np.fft.irfft(np.fft.rfft(x0[i:i + n] * window) / np.sqrt(1 + (f / corner) ** 4), n)
    return y[n:n + len(x)]


def thin(x, points):
    """A gate that rises over time: fewer and fewer bubbles are loud enough to get through, the rest sinks away."""
    e = loudness(x, 28)
    gate = curve(points, np.arange(len(x)) / SR) * np.percentile(e, 90)
    return x * smooth(1 / (1 + (gate / np.maximum(e, 1e-6)) ** 5), 20)


def squash(x):
    """Lifts the gargling between the spikes."""
    x = x / loudness(x, 50).max()
    return np.tanh(x * 1.3)


def thinning(x):
    """The recording from where the gargling is at its fullest, dying away."""
    v = squash(cut(x, 4.03, 8.04))
    t = np.arange(len(v)) / SR
    v = thin(v, [(0, 0), (.9, .12), (2, .42), (3, .72), (4, 1.05)]) * curve([(0, 1), (1.2, .95), (2.6, .7), (4, .4)], t)
    return fade(darken(v, [(0, 9000), (1.5, 6000), (4, 1800)]), .006, .35)


def last_breaths(x):
    """Breath by breath, each weaker, with longer pauses; the end are the single bubbles from the recording's start."""
    parts = [(0, cut(x, 4.03, 5.75, end=.18), 1), (1.95, cut(x, 5.95, 6.86, .03, .2), .85),
             (3.2, cut(x, 7.05, 7.68, .03, .2), .68), (4.35, cut(x, 3.5, 3.84, .03, .12), .8),
             (5.25, cut(x, 2.09, 2.55, .006, .1), 1), (6.45, cut(x, 1.64, 1.9, .004, .1), .8)]
    v = squash(place([(t, speed(p, 1 - .028 * t), g) for t, p, g in parts]))
    v = thin(v, [(0, 0), (1, .15), (3, .45), (4, .3), (7, .1)]) * curve([(0, 1), (3, .8), (7, .5)], np.arange(len(v)) / SR)
    return fade(darken(v, [(0, 9000), (2, 5000), (4, 3000), (7, 1700)]), .006, .15)


def deep(x):
    """For a big throat: slower, deeper and sinking."""
    v = cut(x, 4.03, 8.04)
    v = squash(speed(v, curve([(0, .80), (4, .62)], np.arange(len(v)) / SR)))
    t = np.arange(len(v)) / SR
    d = t[-1]
    v = thin(v, [(0, 0), (1, .15), (d * .5, .5), (d * .8, .85), (d, 1.15)]) * curve([(0, 1), (d * .3, .95), (d * .7, .6), (d, .3)], t)
    last = squash(speed(cut(x, 2.09, 2.55, .006, .1), .6))
    v = place([(0, fade(v, .006, .4), 1), (d + .45, last, .3)])
    return fade(darken(v, [(0, 7000), (2, 4500), (d + 1, 1500)]), .006, .15)


# --- drops of blood ---

def drip(metal):
    """A drop: a short slap, then the air bubble it traps rings, rising as it closes. Metal rings along."""
    t = np.arange(int((.5 if metal else .22) * SR)) / SR
    x = np.zeros(len(t))
    for i in range(rng.integers(1, 4)):
        s = np.maximum(t - i * rng.uniform(.03, .07), 0)
        on = s > 0
        f = rng.uniform(500, 1100)
        x += on * rng.uniform(.4, 1) * np.sin(2 * np.pi * (f * s + f * rng.uniform(2, 5) * s * s)) * np.exp(-s * rng.uniform(45, 80)) * (1 - np.exp(-s * 1500))
        slap = smooth(rng.normal(size=len(t)), .25)
        x += on * .5 * slap / slap.std() * .3 * np.exp(-s * 400)
    if metal:
        base = rng.uniform(420, 760)
        for ratio, gain in ((1, .3), (2.76, .35), (5.4, .2), (8.93, .1)):
            f = base * ratio * rng.uniform(.97, 1.03)
            x += gain * .6 * np.sin(2 * np.pi * f * t) * np.exp(-t * (7 + f / 220))
    return fade(x, .0005, .05)


def light_dies():
    """A lamp that fails: sparks that come thicker and stop, the hum of the current breaking up between them."""
    t = np.arange(int(1.1 * SR)) / SR
    x = np.zeros(len(t))
    on = np.zeros(len(t))
    for at in np.sort(rng.beta(1.6, 1.8, 26)) * .85:
        i = int(at * SR)
        n = int(rng.uniform(.002, .014) * SR)
        x[i:i + n] += rng.uniform(.3, 1) * rng.normal(size=n) * np.exp(-np.arange(n) / n * 4)
        on[i:i + 3 * n] = rng.uniform(.3, 1)
    hum = np.tanh(4 * np.sin(2 * np.pi * 120 * t)) + .4 * np.sin(2 * np.pi * 2400 * t)
    x += .16 * hum * smooth(on, 2)
    return fade(x - smooth(x, 3), .002, .1)


def write_wav(path, x):
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype('<i2').tobytes())


def encode(x, path, *codec):
    with tempfile.TemporaryDirectory() as tmp:
        write_wav(tmp + '/a.wav', x)
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', tmp + '/a.wav', '-map_metadata', '-1', *codec, path], check=True)


def pk4(path, sounds, note):
    text = '// Made by tools/d3r/goresounds.py\n'
    with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
        for kind, clips in sounds.items():
            volume, near, far = SHADERS[kind]
            shader = kind if kind.startswith('horror_') else 'd3r_gore_' + kind
            text += f'\n{shader} {{\n\tminDistance\t{near}\n\tmaxDistance\t{far}\n\tvolume\t\t{volume}\n'
            text += '\tno_dups\n\n' if len(clips) > 1 else '\n'
            for i, x in enumerate(clips, 1):
                name = f'sound/d3r_gore/{kind}_{i:02d}.ogg'
                encode(x, tmp + '/a.ogg', '-c:a', 'libvorbis', '-q:a', '5')
                z.write(tmp + '/a.ogg', name, zipfile.ZIP_STORED)
                text += f'\t{name}\n'
            text += '}\n'
        z.writestr('sound/' + os.path.basename(path)[:-4] + '.sndshd', text)
        z.writestr('docs/' + os.path.basename(path)[:-4] + '.txt', note)
    print(path, os.path.getsize(path) // 1024, 'KB,', sum(map(len, sounds.values())), 'sounds')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--pack', required=True)
    ap.add_argument('--gargle', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--voices', help='folder with the three WACHSFX_VoiceSpirit recordings')
    args = ap.parse_args()
    os.makedirs(args.out + '/preview', exist_ok=True)

    x = load(args.gargle)
    gurgles = {'1_thinning': level(thinning(x), -10), '2_last_breaths': level(last_breaths(x), -10), '3_deep': level(deep(x), -9)}
    for name, g in gurgles.items():
        encode(g, f'{args.out}/preview/gurgle_{name}.mp3', '-b:a', '192k')
    slower = [level(speed(gurgles[n], s), -10) for n in ('1_thinning', '2_last_breaths') for s in (.93, 1.06)]
    breaths = {
        'gurgle': [gurgles['1_thinning'], gurgles['2_last_breaths']] + slower,
        'gurgle_deep': [gurgles['3_deep']] + [level(speed(gurgles['3_deep'], s), -9) for s in (.88, 1.1)],
        'drip': [level(drip(False), -14) for _ in range(10)],
        'drip_metal': [level(drip(True), -14) for _ in range(10)],
        'horror_light_dies': [level(light_dies(), -14) for _ in range(3)],
    }

    with zipfile.ZipFile(args.pack) as z, tempfile.TemporaryDirectory() as tmp:
        cache = {}

        def sample(kind, n):
            if (kind, n) not in cache:
                with open(tmp + '/s.wav', 'wb') as f:
                    f.write(z.read(FILES[kind].format(n)))
                cache[kind, n] = load(tmp + '/s.wav')
            return cache[kind, n]

        longest = {'cut': (.8, .1), 'tear': (1.4, .2), 'bone': (.9, .12), 'guts': (3, .5), 'splat': (.7, .12)}
        gore = {k: [level(hit(sample(*p), *longest[k]), -8) for p in picks] for k, picks in PICKS.items()}
        gore['burst'] = [level(place([(0, level(hit(sample('Stab', c), .6, .1), -8), .8),
                                      (.02, level(hit(sample('Squelch', a), 1.8, .4), -8), 1),
                                      (.05, level(hit(sample('Break', b), 1.6, .3), -8), .8)]), -7) for a, b, c in BURSTS]
        gore['drag'] = []
        for n in DRAGS:         # the two fullest pulls of each
            s = sample('Texture', n)
            size = int(.95 * SR)
            full = loudness(np.tanh(s * 4), 700)
            for _ in range(2):
                i = min(max(int(full.argmax()) - size // 2, 0), len(s) - size)
                gore['drag'].append(level(fade(s[i:i + size], .12, .4), -12))
                full[max(i - size // 2, 0):i + size + size // 2] = 0

        gore['horror_drag'] = []
        for n in DRAGS[::2]:    # one long pull, slowed down until it is heavy
            s = sample('Texture', n)
            size = min(int(2.3 * SR), len(s))
            i = min(max(int(loudness(np.tanh(s * 4), 1500).argmax()) - size // 2, 0), len(s) - size)
            gore['horror_drag'].append(level(fade(speed(s[i:i + size], .72), .25, .7), -11))

        gore['scream'] = [scream(sample(who, n), sample('Creature', c)) for who, n, c in SCREAMS]
        gore['gasp'] = [level(fade(stretch(hit(sample('Creature', n), 1, .1), 1.5, .85), .03, .25), -14) for n in GASPS]

    if args.voices:
        for kind, end in VOICES.items():
            name, = (f for f in os.listdir(args.voices) if f.endswith('_' + end))
            gore[kind] = [level(hit(load(os.path.join(args.voices, name)), 4, .3), -12)]

    pk4(args.out + '/zz_d3r_gurgle.pk4', breaths,
        'Dying breaths: edited from "gargling water" by freesound_community (Pixabay). Drops: calculated.\n')
    pk4(args.out + '/zz_d3r_gore_sounds.pk4', gore,
        'Edited from "What About Gore Sounds & FX" and "Cinematic Horror Sounds & FX" by W. A. Production, bought by the mod\'s author.\n'
        'The licence does not allow passing the samples on. Not for upload before that is settled with W. A. Production.\n')
    gap = np.zeros(int(.35 * SR))
    for kind, clips in {**gore, **{k: breaths[k] for k in ('drip', 'drip_metal', 'horror_light_dies')}}.items():
        gain = 10 ** (min(SHADERS[kind][0], 0) / 40)
        encode(np.concatenate([p for c in clips for p in (c * gain, gap)]), f'{args.out}/preview/{kind}.mp3', '-b:a', '192k')


if __name__ == '__main__':
    main()
