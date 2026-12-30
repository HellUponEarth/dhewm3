#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""python run_paused.py LOG SCRIPT [arguments ...] : runs a long job at low priority and holds it still while Doom 3 is open.

Needs psutil. The output goes to LOG, whose last line is "exit <code>"."""
import subprocess, sys, time
import psutil

log = open(sys.argv[1], 'w', encoding='utf-8'); low = getattr(subprocess, 'IDLE_PRIORITY_CLASS', 0)
job = subprocess.Popen([sys.executable, '-u']+sys.argv[2:], stdout=log, stderr=subprocess.STDOUT, creationflags=low); held = False
while job.poll() is None:
    game = any((p.info['name'] or '').lower().startswith('dhewm3') for p in psutil.process_iter(['name']))
    if game or held:
        try: family = [psutil.Process(job.pid)]; family += family[0].children(recursive=True)
        except psutil.NoSuchProcess: break
        for p in family:
            try: p.suspend() if game else p.resume()
            except psutil.NoSuchProcess: pass
        held = game
    time.sleep(3)
log.write('exit %s\n' % job.wait()); log.close()
