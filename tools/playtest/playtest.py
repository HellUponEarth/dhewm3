#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Lets the bot play levels from start to exit and reports crashes, freezes and dead ends.

    python3 playtest.py --game /path/to/build+base --mod /path/to/D3R --out report admin alphalabs1
    python3 playtest.py --game ... --out report               every level that has a route

Runs on Linux without a graphics card or a screen (needs xvfb and the software Vulkan driver; g++
makes it much faster). Several levels are played at the same time, faster than real time. report/index.html shows the
result, report/report.json holds the same for a program. known.json lists the places where the bot itself doesn't know
how to go on. The exit code is 0 when it met nothing else.
docs/PlaytestBot.md explains how the bot plays and what the findings mean.
"""
import argparse
import base64
import concurrent.futures
import glob
import html
import json
import os
import pty
import re
import select
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ORDER = ['mars_city1', 'mc_underground', 'mars_city2', 'admin', 'alphalabs1', 'alphalabs2', 'alphalabs3', 'alphalabs4', 'enpro', 'commoutside',
         'comm1', 'recycling1', 'recycling2', 'monorail', 'delta1', 'delta2a', 'delta2b', 'delta3', 'delta4', 'hell1', 'delta5', 'cpu', 'cpuboss',
         'site3', 'caverns1', 'caverns2', 'hellhole']

# small and without anything that only costs time: nobody looks at these pictures
FAST = {'r_customWidth': 160, 'r_customHeight': 90, 'image_downSize': 1, 'image_downSizeLimit': 32, 'image_downSizeBump': 1, 'image_downSizeBumpLimit': 32,
        'image_downSizeSpecular': 1, 'image_downSizeSpecularLimit': 32, 'r_vkRayTracing': 0}
# for the pictures in the report
PRETTY = {'r_customWidth': 640, 'r_customHeight': 360, 'image_downSize': 1, 'image_downSizeLimit': 256, 'image_downSizeBump': 1, 'image_downSizeBumpLimit': 256,
          'image_downSizeSpecular': 1, 'image_downSizeSpecularLimit': 256, 'r_vkRayTracing': 0, 'r_screenshotFormat': 3,
          'r_vkExposure': 6, 'r_vkContrast': 0.8, 'r_gamma': 1.6}       # the place has to be recognised, dark as the game may be
ALWAYS = {'com_launcher': 0, 'com_skipIntro': 1, 'r_fullscreen': 0, 'r_mode': -1, 's_noSound': 1, 'r_swapInterval': 0, 'r_vkDynamicResolution': 0,
          'com_coresVersion': 1, 'r_vkGI': 0, 'r_vkVolumetricFog': 0, 'r_vkBloodFluid': 0, 'r_vkFSR': 0}

KNOWN = os.path.join(HERE, 'known.json')
NEXT_PLACE = re.compile(r'next place on the way is (-?\d+ -?\d+ -?\d+)')

BOT = re.compile(r'PLAYBOT (\{.*\})\s*$')
SIGNAL = re.compile(r'crashed with signal (\w+)')
FRAME = re.compile(r'^\s+\d+ (.+)$')


def make_layer(folder):
    """Compiles the layer that leaves out all drawing. None = not possible here, everything is drawn then."""
    library = os.path.join(folder, 'libnogpu.so')
    try:
        subprocess.run(['g++', '-shared', '-fPIC', '-O2', '-I', os.path.join(HERE, '../../neo/libs/vulkan/include'), '-o', library, os.path.join(HERE, 'nogpu.cpp')], check=True, capture_output=True, text=True)
    except (OSError, subprocess.CalledProcessError) as error:
        print('no fast mode, the pictures are drawn for real:', getattr(error, 'stderr', error), file=sys.stderr)
        return None
    layer = {'name': 'VK_LAYER_D3E_nogpu', 'type': 'GLOBAL', 'library_path': library, 'api_version': '1.3.0', 'implementation_version': '1',
             'description': 'leaves out all drawing', 'functions': {'vkGetInstanceProcAddr': 'nogpu_GetInstanceProcAddr', 'vkGetDeviceProcAddr': 'nogpu_GetDeviceProcAddr'}}
    with open(os.path.join(folder, 'nogpu.json'), 'w') as f:
        json.dump({'file_format_version': '1.2.0', 'layer': layer}, f)
    return folder


class Game:
    """One running game whose console can be read line by line while it runs."""

    def __init__(self, options, folder, settings, commands, layer):
        self.folder = folder
        os.makedirs(os.path.join(folder, 'base'), exist_ok=True)
        settings = {**ALWAYS, **settings, 'fs_basepath': options.game, 'fs_savepath': folder, 'fs_configpath': folder}
        if options.mod:
            settings['fs_addons'] = options.mod
        # the game holds only 32 commands from its command line, so whatever isn't there already goes into a file
        extra = {}
        for pair in options.set:
            name, value = pair.split('=', 1)
            (settings if name in settings or name.startswith('fs_') else extra)[name] = value
        with open(os.path.join(folder, 'base', 'autoexec.cfg'), 'w') as f:
            f.writelines('set %s "%s"\n' % pair for pair in extra.items())
        command = ['xvfb-run', '-a', '-s', '-screen 0 1280x720x24', os.path.join(options.game, 'dhewm3')]
        for name, value in settings.items():
            command += ['+set', name, str(value)]
        command += commands
        environment = dict(os.environ, HOME=folder, XDG_DATA_HOME=folder, XDG_CONFIG_HOME=folder, SDL_AUDIODRIVER='dummy')
        if layer:
            environment.update(VK_LAYER_PATH=layer, VK_INSTANCE_LAYERS='VK_LAYER_D3E_nogpu')
        # the game refuses to run as root, which is what many containers are
        nobody = {}
        if os.geteuid() == 0:
            nobody = {'user': 65534, 'group': 65534, 'extra_groups': []}
            subprocess.run(['chown', '-R', '65534:65534', folder], check=True)
        # a terminal, because the console is kept back until the end of the game otherwise
        self.terminal, other = pty.openpty()
        self.process = subprocess.Popen(command, stdout=other, stderr=other, stdin=subprocess.DEVNULL, env=environment, start_new_session=True, **nobody)
        os.close(other)
        self.log = open(os.path.join(folder, 'log.txt'), 'w')
        self.rest = b''

    def lines(self, seconds):
        """The lines that arrive within that time, None once the game has ended."""
        if not select.select([self.terminal], [], [], seconds)[0]:
            return []
        try:
            data = os.read(self.terminal, 65536)
        except OSError:
            data = b''
        if not data:
            return None
        *whole, self.rest = (self.rest + data).split(b'\n')
        whole = [line.decode('utf-8', 'replace').rstrip('\r') for line in whole]
        self.log.write(''.join(line + '\n' for line in whole))
        self.log.flush()
        return whole

    def stop(self, how=signal.SIGKILL):
        try:
            os.killpg(self.process.pid, how)
        except ProcessLookupError:
            pass

    def close(self):
        self.stop()
        self.process.wait()
        os.close(self.terminal)
        self.log.close()


def play(options, level, layer):
    """Plays one level, returns what happened."""
    folder = os.path.join(options.out, 'runs', level)
    shutil.rmtree(folder, ignore_errors=True)
    shutil.copytree(os.path.join(HERE, 'routes'), os.path.join(folder, 'base', 'playbot'))
    result = {'level': level, 'finished': False, 'findings': [], 'help': [], 'game_seconds': 0, 'errors': []}
    settings = {**FAST, 'com_fixedTic': options.speed, 'g_playBot': 1, 'g_playBotDebug': 1, 'g_playBotPatience': options.patience}
    game = Game(options, folder, settings, ['+devmap', 'game/' + level], layer)
    began = heard = time.time()
    last, save, trace, killed = None, None, None, None

    def add(what, text, **more):
        place = {'pos': last['pos'], 'view': last['view'], 'time': last['time']} if last else {}
        result['findings'].append({'what': what, 'text': text, 'save': save, **place, **more})

    while True:
        lines = game.lines(1.0)
        if lines is None:
            break
        for line in lines:
            found = BOT.search(line)
            if found:
                try:
                    message = json.loads(found.group(1), strict=False)
                except ValueError:
                    continue
                heard = time.time()
                last = message
                result['game_seconds'] = max(result['game_seconds'], message['time'])
                if message['kind'] == 'save':
                    save = message['save']
                elif message['kind'] == 'finding':
                    result['findings'].append({key: message[key] for key in ('what', 'text', 'save', 'pos', 'view', 'time')})
                elif message['kind'] == 'help':
                    result['help'].append(message['text'])
                elif message['kind'] == 'finished':
                    result['finished'] = True
                    result['next'] = message['next'].split('/')[-1]
            elif SIGNAL.search(line) and not killed:
                trace = [SIGNAL.search(line).group(1)]
            elif trace is not None and FRAME.match(line):
                trace.append(FRAME.match(line).group(1))
            elif line.startswith('ERROR') or '\nERROR' in line:
                result['errors'].append(line)
                # the game goes back to the menu, and nothing else says that the level is over
                if not killed and not result['finished']:
                    killed = 'error'
                    add('error', 'The game ended the level with an error message: ' + line.split('ERROR:')[-1].strip())
        if result['finished'] and not killed:
            killed = 'finished'
        if killed:
            break
        now = time.time()
        if not killed and trace is None and now - heard > (options.load if last is None else options.freeze):
            killed = 'freeze'
            add('freeze', 'The game stopped reacting while the bot was playing.' if last else 'The level did not start.')
            break
        if not killed and now - began > options.minutes * 60:
            killed = 'limit'
            break
    game.close()

    if not killed:
        if trace:
            add('crash', 'The game crashed (%s).' % trace[0], trace=trace[1:40])
        else:
            add('crash', 'The game ended by itself.' + (' ' + result['errors'][-1] if result['errors'] else ''))
    elif killed == 'limit':
        add('time', 'The bot ran out of time (%d minutes), the level is neither finished nor known to be blocked.' % options.minutes)
    # helped over a dead end = a player would still be standing there
    blocked = [f for f in result['findings'] if f['what'] in ('dead end', 'crash', 'error', 'freeze', 'fall', 'film', 'stuck')]
    result['verdict'] = 'finished' if result['finished'] and not blocked else 'helped' if result['finished'] else 'unfinished' if killed == 'limit' else 'blocked'
    result['real_seconds'] = round(time.time() - began)
    return result


def is_known(known, level, finding):
    """The bot was stuck here before: on the way to the same place, or close by."""
    if finding['what'] not in ('dead end', 'stuck', 'door'):
        return False        # a crash or a freeze is always worth a look
    place = NEXT_PLACE.search(finding['text'])
    for old in known.get(level, []):
        # past the last place of the route it only looks for the exit, and where it stands then is chance
        if old['what'] == finding['what'] and (finding['what'] == 'dead end' and old.get('to') == (place and place.group(1))
                                               or max(abs(a - b) for a, b in zip(old['pos'], finding['pos'])) < 300):
            return True
    return False


def learn(known, results):
    """Adds what was found now, for a build whose levels are known to be all right."""
    for r in results:
        for finding in r['findings']:
            if finding['what'] in ('dead end', 'stuck', 'door') and not is_known(known, r['level'], finding):
                place = NEXT_PLACE.search(finding['text'])
                known.setdefault(r['level'], []).append({'what': finding['what'], 'pos': finding['pos'], **({'to': place.group(1)} if place else {})})
    with open(KNOWN, 'w') as f:
        f.write('{\n' + ',\n'.join(' %s: [\n%s\n ]' % (json.dumps(level), ',\n'.join('  ' + json.dumps(old) for old in known[level]))
                                  for level in ORDER if level in known) + '\n}\n')


def picture(options, level, number, finding):
    """Loads the savegame of a finding and draws the place for real."""
    source = os.path.join(options.out, 'runs', level, 'base')
    if not finding.get('save') or not os.path.exists(os.path.join(source, 'savegames', finding['save'] + '.save')):
        return
    folder = os.path.join(options.out, 'runs', '%s_picture%d' % (level, number))
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(os.path.join(folder, 'base', 'savegames'))
    for path in glob.glob(os.path.join(source, 'savegames', finding['save'] + '.*')):
        shutil.copy(path, os.path.join(folder, 'base', 'savegames'))
    name = 'finding_%s_%d' % (level, number)
    with open(os.path.join(folder, 'base', 'picture.cfg'), 'w') as f:
        f.write('wait 60\nscreenshot screenshots/%s.jpg\nwait 5\nquit\n' % name)
    game = Game(options, folder, {**PRETTY, 'com_fixedTic': 1}, ['+loadGame', finding['save'], '+exec', 'picture.cfg'], None)
    end = time.time() + options.picture
    while time.time() < end and game.lines(1.0) is not None:
        pass
    game.close()
    found = [p for p in glob.glob(os.path.join(folder, '**', name + '.*'), recursive=True) if p.endswith(('.png', '.jpg'))]
    if found:
        target = os.path.join(options.out, os.path.basename(found[0]))
        shutil.copy(found[0], target)
        finding['picture'] = os.path.basename(target)


VERDICTS = {'finished': 'Can be finished', 'known': 'The bot needs help here', 'helped': 'Finished only with help', 'blocked': 'Can not be finished', 'unfinished': 'Ran out of time'}


def go_back(finding):
    """The console command that puts a player where the bot was."""
    return 'setviewpos %d %d %d %d %d 0' % (*finding['pos'], *finding['view']) if finding.get('pos') else ''


def write_report(options, results):
    with open(os.path.join(options.out, 'report.json'), 'w') as f:
        json.dump({'title': options.title, 'levels': results}, f, indent=1)

    page = ['<!DOCTYPE html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width">',
            '<title>Playtest</title><style>body{font:16px/1.5 system-ui,sans-serif;max-width:60rem;margin:2rem auto;padding:0 1rem;background:#15171a;color:#dde1e6}',
            'table{border-collapse:collapse;width:100%}td,th{text-align:left;padding:.35rem .8rem .35rem 0;border-bottom:1px solid #333}img{max-width:100%}',
            'code{background:#23262b;padding:.1rem .3rem;overflow-wrap:anywhere}pre{overflow-x:auto;font-size:13px}',
            '.finished{color:#7fd18b}.known{color:#9fb4cc}.helped,.unfinished{color:#e8b95a}.blocked{color:#f0776c}</style>',
            '<h1>Playtest</h1><p>%s</p><table><tr><th>Level<th>Result<th>New findings<th>Time in the game</tr>' % html.escape(options.title)]
    for r in results:
        page.append('<tr><td><a style="color:inherit" href="#%s">%s</a><td class="%s">%s<td>%d<td>%d min %02d s</tr>' % (
            r['level'], r['level'], r['verdict'], VERDICTS[r['verdict']], sum(not f.get('known') for f in r['findings']), r['game_seconds'] // 60, r['game_seconds'] % 60))
    page.append('</table>')
    for r in results:
        if not r['findings']:
            continue
        page.append('<h2 id="%s">%s</h2>' % (r['level'], r['level']))
        for finding in r['findings']:
            page.append('<h3>%s%s</h3><p>%s</p>' % (html.escape(finding['what'].capitalize()), ' (known, the bot can\'t do this part yet)' if finding.get('known') else '', html.escape(finding['text'])))
            if finding.get('pos'):
                page.append('<p>After %d s. To get there: <code>map game/%s</code>, then <code>%s</code></p>' % (finding['time'], r['level'], go_back(finding)))
            if finding.get('picture'):
                with open(os.path.join(options.out, finding['picture']), 'rb') as f:
                    page.append('<img alt="The place" src="data:image/%s;base64,%s">' % (finding['picture'].split('.')[-1], base64.b64encode(f.read()).decode()))
            if finding.get('trace'):
                page.append('<pre>%s</pre>' % html.escape('\n'.join(finding['trace'])))
        if r['help']:
            page.append('<p>To go on, the bot: %s.</p>' % html.escape('; '.join(r['help'])))
    with open(os.path.join(options.out, 'index.html'), 'w') as f:
        f.write('\n'.join(page))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('levels', nargs='*', help='names without game/, default: every level with a route')
    parser.add_argument('--game', required=True, help='folder with dhewm3, the game libraries and base/')
    parser.add_argument('--mod', help='folder whose levels, packs and textures are used on top (fs_addons)')
    parser.add_argument('--out', required=True, help='folder for the report; earlier runs of the same levels in it are replaced')
    parser.add_argument('--title', default='', help='what was tested, for the report')
    parser.add_argument('--jobs', type=int, default=max(1, min(3, (os.cpu_count() or 2) - 1)), help='levels at the same time, each needs 3 to 6 GB of memory')
    parser.add_argument('--speed', type=int, default=10, help='game tics per picture')
    parser.add_argument('--minutes', type=float, default=15, help='real time for one level')
    parser.add_argument('--freeze', type=float, default=90, help='seconds of silence that count as a freeze')
    parser.add_argument('--load', type=float, default=300, help='seconds a level may take to load')
    parser.add_argument('--patience', type=float, default=150, help='game seconds without progress that count as a dead end')
    parser.add_argument('--picture', type=float, default=240, help='seconds to draw one picture, 0 = no pictures')
    parser.add_argument('--tries', type=int, default=2, help='how often a level is played until the bot gets through, the last time counts')
    parser.add_argument('--set', action='append', default=[], metavar='NAME=VALUE', help='another setting for the game')
    parser.add_argument('--learn', action='store_true', help='add the dead ends of this run to known.json, after checking that they are the bot\'s fault')
    options = parser.parse_args()
    for folder in (options.game, options.mod):
        if folder and not os.path.isdir(folder):
            parser.error("there is no folder " + folder)
    options.game, options.out = os.path.abspath(options.game), os.path.abspath(options.out)
    options.mod = options.mod and os.path.abspath(options.mod)
    routes = {os.path.basename(p)[:-6] for p in glob.glob(os.path.join(HERE, 'routes', '*.route'))}
    levels = options.levels or [level for level in ORDER if level in routes]
    known = {}
    if os.path.exists(KNOWN):
        with open(KNOWN) as f:
            known = json.load(f)
    os.makedirs(options.out, exist_ok=True)

    with tempfile.TemporaryDirectory() as folder, concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        os.chmod(folder, 0o755)
        layer = make_layer(folder)
        say = threading.Lock()

        def one(level):
            # a fight can knock the bot off its way, so only what happens again counts. A crash counts the first time.
            for attempt in range(1, options.tries + 1):
                result = play(options, level, layer)
                result['tries'] = attempt
                for finding in result['findings']:
                    finding['known'] = is_known(known, level, finding)
                if result['verdict'] == 'helped' and all(f['known'] for f in result['findings']):
                    result['verdict'] = 'known'
                if result['verdict'] not in ('helped', 'unfinished'):
                    break
            with say:
                new = [f for f in result['findings'] if not f['known']]
                print('%-15s %-24s %4d s in the game, %4d s real, %s' % (level, VERDICTS[result['verdict']], result['game_seconds'], result['real_seconds'],
                      '; '.join('%s: %s' % (f['what'], f['text']) for f in new) or 'nothing new'), flush=True)
            return result

        results = list(pool.map(one, levels))
        write_report(options, results)
        if options.learn:
            learn(known, results)
        if options.picture:
            for result in results:
                for number, finding in enumerate(result['findings'][:4]):
                    if finding['what'] != 'time' and not finding['known']:
                        picture(options, result['level'], number, finding)
            write_report(options, results)
    print('report:', os.path.join(options.out, 'index.html'))
    return 0 if all(r['verdict'] in ('finished', 'known') for r in results) else 1


if __name__ == '__main__':
    sys.exit(main())
