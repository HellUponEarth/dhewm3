#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draws every played level from above and marks where the game was slow, from the logs of all sessions.

    python3 slowmap.py "Documents/My Games/dhewm3" --game "C:/Games/DOOM 3" -o slow-spots.html

Writes one page that needs no other file. Different builds, and different versions of a level, are never mixed: a place that
was slow before a level was changed says nothing about the level as it is now. The plans come from the player's own .map files,
so neither the page nor pictures of it belong into the repository.

Where to change what:   which surfaces count as floor    floor_faces
                        which rooms are left out         without_far_rooms
                        how the plan looks               draw_plan
                        what the page shows of a spot    spot_data, and slowmap.html beside this file
"""
import argparse
import base64
import glob
import json
import os
import re
import struct
import zipfile
import zlib
from collections import Counter, defaultdict
from datetime import datetime

from playthrough import Level, TARGET_MS, find_logs, read_log, spots

PIXELS = 1600               # longer side of a plan
MARGIN = 128                # units around the level
FAR = 65536                 # larger than any level

FACE = re.compile(r'^\( (\S+) (\S+) (\S+) (\S+) \) \( .* \) "([^"]+)"')
BUILD = re.compile(rb'^dhewm3 \S+ \S+ (\w{3} +\d+ \d{4} \d\d:\d\d)', re.M)
STEP = re.compile(r'([a-z][a-z0-9 ]*?) (\d+)(?: in \d+ tics)?(?=[,;]|$)')

# what the log calls the thing the frame waited for, in the player's words
LIMITS = {'the graphics card': 'Graphics card', 'the render thread': 'Processor, drawing thread',
          'building the view': 'Processor, preparing the picture', 'game logic': 'Processor, game logic'}
PASSES = {'GI gather': 'bounce light', 'frame list (forward, post, 2D)': 'smoke, glass, effects and HUD', 'deferred lighting': 'lighting'}
STOPS = {'recording': 'Processor, drawing thread', 'recording passes': 'Processor, drawing thread', 'graphics card': 'Graphics card',
         'building the view': 'Processor, preparing the picture', 'game logic': 'Processor, game logic'}


def read_game_file(game, name):
    """A file as the game would find it: loose ones first, mods before base, later pk4s before earlier ones."""
    folders = sorted((f for f in glob.glob(os.path.join(game, '*')) if os.path.isdir(f)),
                     key=lambda f: (os.path.basename(f).lower() == 'base', f))
    for folder in [game] + folders:
        path = os.path.join(folder, name)
        if os.path.isfile(path):
            with open(path, 'rb') as file:
                return file.read()
        for pack in sorted(glob.glob(os.path.join(folder, '*.pk4')), reverse=True):
            with zipfile.ZipFile(pack) as files:
                try:
                    return files.read(name)
                except KeyError:
                    pass
    return None


def read_map(text):
    """Returns the brushes, each a list of planes with their material, and the named places."""
    brushes, places = [], []
    entity, own, brush = {}, [], None

    def finish():
        at = [float(v) for v in entity.get('origin', '0 0 0').split()]
        # a brush of an entity is relative to the entity's origin
        for planes in own:
            brushes.append([(a, b, c, d - a * at[0] - b * at[1] - c * at[2], m) for a, b, c, d, m in planes])
        if entity.get('classname') == 'info_location':
            places.append((entity.get('name', ''), at))

    for line in text.splitlines():
        if line.startswith('( '):
            if brush is not None and (m := FACE.match(line)):
                brush.append((float(m[1]), float(m[2]), float(m[3]), float(m[4]), m[5].lower()))
        elif line.startswith('"'):
            pair = line.split('"')
            if len(pair) >= 4:
                entity[pair[1]] = pair[3]
        elif line.startswith('brushDef'):
            brush = []
            own.append(brush)
        elif line.startswith('patchDef'):
            brush = None
        elif line.startswith('// entity'):
            finish()
            entity, own, brush = {}, [], None
    finish()
    return brushes, places


def floor_faces(brushes):
    """Returns height, is floor, outline seen from above of every visible floor and ceiling, lowest first."""
    faces = []
    for planes in brushes:
        for i, (a, b, c, d, material) in enumerate(planes):
            sky = '/skies/' in material
            if abs(c) < 0.5 or material.startswith(('textures/common/', 'textures/editor/', 'textures/decals')) or (sky and c > 0):
                continue
            # the other planes cut this one along lines, so the outline can be cut out in two dimensions
            outline = [(-FAR, -FAR), (FAR, -FAR), (FAR, FAR), (-FAR, FAR)]
            for j, (a2, b2, c2, d2, _) in enumerate(planes):
                if j == i:
                    continue
                nx, ny, nd = a2 - c2 * a / c, b2 - c2 * b / c, d2 - c2 * d / c
                cut = []
                for k, (x, y) in enumerate(outline):
                    px, py = outline[k - 1]
                    before, now = nx * px + ny * py + nd, nx * x + ny * y + nd
                    if (before <= 0) != (now <= 0):
                        t = before / (before - now)
                        cut.append((px + t * (x - px), py + t * (y - py)))
                    if now <= 0:
                        cut.append((x, y))
                outline = cut
                if len(outline) < 3:
                    break
            if len(outline) >= 3 and all(abs(x) < FAR and abs(y) < FAR for x, y in outline):
                z = -sum(a * x + b * y + d for x, y in outline) / (c * len(outline))
                faces.append((z, c > 0, outline))
    faces.sort(key=lambda f: f[0])
    return faces


def without_far_rooms(faces, points):
    """Leaves out small groups of rooms far from the rest that were not visited, such as the sets of cutscenes."""
    cell = 1024

    def cells(xs, ys):
        return [(x, y) for x in range(int(min(xs) // cell), int(max(xs) // cell) + 1) for y in range(int(min(ys) // cell), int(max(ys) // cell) + 1)]
    where = [cells([x for x, _ in o], [y for _, y in o]) for _, _, o in faces]
    count = Counter(c for face in where for c in face)
    visited = {c for p in points for c in cells(p[:1], p[1:2])}
    keep, left = set(), set(count)
    while left:
        group, todo = set(), [left.pop()]
        while todo:
            x, y = todo.pop()
            group.add((x, y))
            near = {(x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1)} & left
            left -= near
            todo += near
        if group & visited or sum(count[c] for c in group) > 0.05 * sum(count.values()):
            keep |= group
    return [f for f, c in zip(faces, where) if c[0] in keep]


def fill(rows, width, outline, paint):
    """Calls paint(row, first pixel, end) for every row of a convex outline in pixels."""
    ys = [y for _, y in outline]
    for row in range(max(0, int(min(ys) + 0.5)), min(rows, int(max(ys) + 0.5))):
        y, xs = row + 0.5, []
        for k, (x1, y1) in enumerate(outline):
            x0, y0 = outline[k - 1]
            if (y0 <= y) != (y1 <= y):
                xs.append(x0 + (y - y0) * (x1 - x0) / (y1 - y0))
        if len(xs) >= 2:
            first, end = max(0, int(min(xs) + 0.5)), min(width, int(max(xs) + 0.5))
            if first < end:
                paint(row, first, end)


def draw_plan(faces, points):
    """Returns the picture as PNG bytes, its size, and left, top and pixels per unit to place things on it."""
    # What is on top of a level's outer shell isn't a floor. Only a floor with a ceiling somewhere above it is kept, so a
    # floor waits in 'open' until a ceiling covers it.
    xs = [x for _, floor, o in faces if floor for x, _ in o] + [p[0] for p in points] or [0]
    ys = [y for _, floor, o in faces if floor for _, y in o] + [p[1] for p in points] or [0]
    left, top = min(xs) - MARGIN, max(ys) + MARGIN
    scale = PIXELS / max(max(xs) + MARGIN - left, top - min(ys) + MARGIN)
    width, rows = int((max(xs) + MARGIN - left) * scale), int((top - min(ys) + MARGIN) * scale)
    heights = [z for z, floor, _ in faces if floor] or [0]       # a level made of models has no floors in its .map
    low, high = heights[len(heights) // 50], heights[-1 - len(heights) // 50]
    seen = [bytearray(width) for _ in range(rows)]
    open_ = [bytearray(width) for _ in range(rows)]
    for z, floor, outline in faces:
        pixels = [((x - left) * scale, (top - y) * scale) for x, y in outline]
        if floor:
            shade = bytes([1 + int(254 * min(1.0, max(0.0, (z - low) / max(1.0, high - low))))])

            def paint(row, first, end):
                open_[row][first:end] = shade * (end - first)
        else:
            def paint(row, first, end):
                seen[row][first:end] = open_[row][first:end]
        fill(rows, width, pixels, paint)

    # higher floors are lighter; where the height jumps there is a wall or a ledge
    colours = [(20, 17, 16)] + [tuple(int(lo + (hi - lo) * i / 254) for lo, hi in ((44, 104), (41, 98), (40, 94))) for i in range(255)]
    raw = bytearray()
    empty = bytes(width)
    jump = max(2, int(254 * 40 / max(1.0, high - low)))
    for r, line in enumerate(seen):
        above = seen[r - 1] if r else empty
        raw.append(0)
        for c, value in enumerate(line):
            west = line[c - 1] if c else 0
            if abs(value - above[c]) > jump or abs(value - west) > jump or (value == 0) != (above[c] == 0) or (value == 0) != (west == 0):
                raw += b'\x96\x8c\x86'
            else:
                raw += bytes(colours[value])

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    png = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, rows, 8, 2, 0, 0, 0))
           + chunk(b'IDAT', zlib.compress(bytes(raw), 9)) + chunk(b'IEND', b''))
    return png, width, rows, left, top, scale


def place_name(at, places, names):
    """The game names a place by areas; the nearest name is close enough to find it."""
    known = [(sum((p - q) ** 2 for p, q in zip(at, where)), names[name]) for name, where in places if name in names]
    return min(known)[1] if known else ''


def stop_cause(ms, why):
    opened = re.search(r'(\d+) files opened, first (\S+)', why)
    if opened:
        return f'Loaded {opened[1]} files, first {opened[2]}'
    steps = [(int(ms), name.strip()) for name, ms in STEP.findall(why) if not name.strip().startswith('waiting')]
    longest = max(steps, default=(0, ''))
    if longest[0] < 0.4 * ms:
        return 'Not known, no step in the log accounts for it'
    return f'{STOPS.get(longest[1], longest[1].capitalize())}, {longest[0]} ms'


def spot_data(level, places, names):
    slow = []
    for group in spots(level.slow):
        worst = group[0]
        fps = sorted(b['fps'] for b in group)
        if fps[0] >= 55:
            continue        # it was over before the measurement began
        slow.append(dict(at=worst['at'], yaw=worst['yaw'], times=len(group), low=fps[0], high=fps[-1],
                         lost=round(sum(b['ms'] - TARGET_MS for b in group)),
                         by=[[LIMITS.get(k, k), n] for k, n in Counter(b['by'] for b in group).most_common()],
                         passes=[PASSES.get(p, p) for p, _ in Counter(p for b in group for p in b['passes']).most_common(3)],
                         place=place_name(worst['at'], places, names)))
    stops = [dict(at=s['at'], ms=s['ms'], why=stop_cause(s['ms'], s['why']), place=place_name(s['at'], places, names))
             for s in sorted(level.stops, key=lambda s: -s['ms']) if s['at']]
    return dict(slow=slow, stops=stops, way=level.way)


def day(text):
    return datetime.strptime(' '.join(text.split()), '%b %d %Y %H:%M')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folder', help='folder of the saved games, or a single log')
    parser.add_argument('--game', required=True, help='Doom 3 folder, or one with maps/game/*.map in it')
    parser.add_argument('--since', default='', help='leave out sessions before this day, such as 2027-01-02')
    parser.add_argument('--note', default='', help='a sentence to show under the title')
    parser.add_argument('-o', '--output', default='slow-spots.html')
    args = parser.parse_args()

    # level -> (build, version of the level) -> what happened there
    played = defaultdict(lambda: defaultdict(Level))
    for path, _, head in find_logs(args.folder, args.since):
        session = defaultdict(Level)
        read_log(path, session)
        build = BUILD.search(head)
        built = day(build[1].decode()) if build else datetime.min
        for name, new in session.items():
            level = played[name][built, new.changed]
            for what in ('visits', 'slow', 'stops', 'way'):
                getattr(level, what).extend(getattr(new, what))
    if not played:
        parser.exit(1, 'no logs found\n')

    strings = read_game_file(args.game, 'strings/english.lang') or b''
    names = dict(re.findall(r'"(#str_\d+)"\s+"([^"]*)"', strings.decode('latin-1')))
    levels = []
    for name, versions in played.items():
        data = read_game_file(args.game, name + '.map')
        if data is None:
            print(f'{name}.map not found, left out')
            continue
        brushes, places = read_map(data.decode('latin-1'))
        points = [b['at'] for v in versions.values() for b in v.slow] + [s['at'] for v in versions.values() for s in v.stops if s['at']]
        points += [w for v in versions.values() for w in v.way]
        png, width, rows, left, top, scale = draw_plan(without_far_rooms(floor_faces(brushes), points), points)
        runs = []
        for (built, changed), level in sorted(versions.items(), reverse=True):
            seconds = sum(v[1] for v in level.visits)
            fps, under55, under30 = (sum(v[1] * v[i] for v in level.visits) / max(1, seconds) for i in (2, 3, 4))
            runs.append(dict(built=built.strftime('%Y-%m-%d %H:%M') if built > datetime.min else '',
                             changed=datetime.fromtimestamp(changed).strftime('%Y-%m-%d %H:%M') if changed else '',
                             seconds=seconds, fps=round(fps, 1), under55=round(under55), under30=round(under30),
                             **spot_data(level, places, names)))
        levels.append(dict(name=name.split('/')[-1], width=width, height=rows, left=left, top=top, scale=scale,
                           plan='data:image/png;base64,' + base64.b64encode(png).decode(), runs=runs))
        print(f"{name}: {len(runs)} versions, {sum(len(r['slow']) for r in runs)} slow places, plan {width} x {rows}, {len(png) // 1024} KB")
    levels.sort(key=lambda v: -sum(s['lost'] for s in v['runs'][0]['slow']) if v['runs'] else 0)

    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'slowmap.html'), encoding='utf-8') as file:
        page = file.read()
    # "<" could end the script the data stands in
    page = page.replace('/*DATA*/', json.dumps(dict(note=args.note, levels=levels), separators=(',', ':')).replace('<', '\\u003c'))
    with open(args.output, 'w', encoding='utf-8') as file:
        file.write(page)
    print(f'{args.output} written')


if __name__ == '__main__':
    main()
