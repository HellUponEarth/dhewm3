#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Lists where a whole playthrough was slow, level by level, from the logs of all its sessions.

    python3 playthrough.py "Documents/My Games/dhewm3"            both the kept logs and the last one
    python3 playthrough.py --since 2027-01-02 --spots 5 <folder>

The game writes the lines this reads (docs/Benchmark.md, "Slow frame log"). Slow blocks close to each other count as one
spot. Spots are sorted by the time that was lost there against 60 FPS, not by the lowest number: a place that is a little
slow in every visit matters more than one bad second.
"""
import argparse
import math
import os
import re
from collections import Counter, defaultdict

NEAR = 384          # units, about the size of a room
TARGET_MS = 1000 / 60

OPENED = re.compile(rb'Opened this log at (\S+ \S+)')
SLOW = re.compile(r'^slow: (\d+) FPS, ([\d.]+) ms per frame \(worst ([\d.]+)\) in (\S+) at (-?\d+) (-?\d+) (-?\d+) (-?\d+)(?:, limited by (.+))?')
STOP = re.compile(r'^stop: (\d+) ms in (\S+)(?: at (-?\d+) (-?\d+) (-?\d+))?: (.*)')
LEVEL = re.compile(r'^level: (\S+), (\d+) s played, ([\d.]+) FPS on average, ([\d.]+) % of the time under 55 FPS, ([\d.]+) % under 30')
WAY = re.compile(r'^way: ([^\s:]+):(.+)')
LEVEL_FILE = re.compile(r'^level file: (\S+), changed (\d+)')
PASS = re.compile(r'^    +([\d.]+) ms  (.+)')


class Level:
    def __init__(self):
        self.visits, self.slow, self.stops, self.way = [], [], [], []   # way: x y z yaw FPS of every second
        self.changed = 0        # when the level's .map was last changed, 0 if unknown


def read_log(path, levels):
    block, visit = None, None
    with open(path, encoding='utf-8', errors='replace') as log:
        for line in log:
            if m := SLOW.match(line):
                block = dict(fps=int(m[1]), ms=float(m[2]), at=tuple(map(int, m.group(5, 6, 7))), yaw=int(m[8]),
                             by=m[9] or 'unknown', passes=[], log=os.path.basename(path))
                levels[m[4]].slow.append(block)
            elif m := STOP.match(line):
                at = tuple(map(int, m.group(3, 4, 5))) if m[3] else None
                levels[m[2]].stops.append(dict(ms=int(m[1]), at=at, why=m[6].strip(), log=os.path.basename(path)))
            elif m := WAY.match(line):
                levels[m[1]].way += [list(map(int, second.split())) for second in m[2].split(',')]
            elif m := LEVEL_FILE.match(line):
                levels[m[1]].changed = int(m[2])
            elif m := LEVEL.match(line):
                now = (m[1], int(m[2]), float(m[3]), float(m[4]), float(m[5]))
                # the line repeats every minute with the sums so far; a lower time is a new visit
                if visit and visit[0] == now[0] and now[1] >= visit[1]:
                    levels[now[0]].visits.pop()
                levels[now[0]].visits.append(now)
                visit = now
            elif block and (m := PASS.match(line)):
                if len(block['passes']) < 3:
                    block['passes'].append(m[2].strip())


def find_logs(folder, since=''):
    """Yields path, date and the first bytes of every session's log, oldest first."""
    if os.path.isfile(folder):
        paths = [folder]
    else:
        kept = os.path.join(folder, 'logs')
        paths = sorted(os.path.join(kept, f) for f in os.listdir(kept) if f.endswith('.txt')) if os.path.isdir(kept) else []
        paths += [p for p in [os.path.join(folder, 'dhewm3log.txt')] if os.path.exists(p)]
    seen = set()
    for path in paths:
        # the last log is also among the kept ones once the game has been started again and closed early
        with open(path, 'rb') as log:
            head = log.read(4096)
        opened = OPENED.match(head)     # the first line of every log
        if opened and head not in seen and opened[1].decode() >= since:
            seen.add(head)
            yield path, opened[1].decode(), head


def spots(blocks):
    """Groups blocks around the slowest ones."""
    groups = []
    for block in sorted(blocks, key=lambda b: -b['ms']):
        for group in groups:
            if math.dist(group[0]['at'], block['at']) <= NEAR:
                group.append(block)
                break
        else:
            groups.append([block])
    return sorted(groups, key=lambda g: -sum(b['ms'] - TARGET_MS for b in g))


def report(levels, count):
    def lost(item):
        return -sum(b['ms'] - TARGET_MS for b in item[1].slow)

    for name, level in sorted(levels.items(), key=lost):
        print(f'\n## {name}\n')
        seconds = sum(v[1] for v in level.visits)
        if seconds:
            fps, under55, under30 = (sum(v[1] * v[i] for v in level.visits) / seconds for i in (2, 3, 4))
            print(f'{seconds / 60:.0f} minutes in {len(level.visits)} visits, {fps:.0f} FPS on average, '
                  f'{under55:.0f} % of the time under 55 FPS, {under30:.0f} % under 30\n')
        if level.slow:
            print('| Slow at (setviewpos) | Times | FPS | Limited by | Dearest passes | Log |\n|---|---|---|---|---|---|')
        for group in spots(level.slow)[:count]:
            worst = group[0]
            fps = sorted(b['fps'] for b in group)
            passes = Counter(p for b in group for p in b['passes']).most_common(3)
            print('| {} {} | {} | {} | {} | {} | {} |'.format(
                ' '.join(map(str, worst['at'])), worst['yaw'], len(group),
                fps[0] if fps[0] == fps[-1] else f'{fps[0]} to {fps[-1]}',
                Counter(b['by'] for b in group).most_common(1)[0][0], ', '.join(p[0] for p in passes), worst['log']))
        if level.stops:
            print(f'\n{len(level.stops)} stops, the longest:\n')
        for stop in sorted(level.stops, key=lambda s: -s['ms'])[:count]:
            at = 'at ' + ' '.join(map(str, stop['at'])) if stop['at'] else ''
            print(f"- {stop['ms']} ms {at}: {stop['why']} ({stop['log']})")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folder', help='folder of the saved games, or a single log')
    parser.add_argument('--since', default='', help='leave out sessions before this day, such as 2027-01-02')
    parser.add_argument('--spots', type=int, default=8, help='how many spots and stops per level (default 8)')
    args = parser.parse_args()

    levels = defaultdict(Level)
    sessions = []
    for path, opened, _ in find_logs(args.folder, args.since):
        sessions.append(opened)
        read_log(path, levels)
    if not sessions:
        parser.exit(1, 'no logs found\n')
    print(f'# Slow spots in {len(sessions)} sessions, {min(sessions)} to {max(sessions)}')
    report(levels, args.spots)


if __name__ == '__main__':
    main()
