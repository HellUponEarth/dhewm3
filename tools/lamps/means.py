#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""means.py REF TAG...: brightness of the seven views of views.sh for each TAG against REF, in linear light."""
import os, sys
from PIL import Image
import numpy as np
ref=sys.argv[1]; W=os.environ.get('LAMPS_WORK','/tmp/lamps')
for n in sys.argv[2:]:
    o=[]
    for v in 'abcdefg':
        r=[((np.asarray(Image.open('%s/out/%s_%s/base/shot.tga'%(W,v,k)).convert('RGB')).astype(float)/255)**2.2).mean() for k in (ref,n)]
        o.append((r[1]/r[0]-1)*100)
    print(n,' '.join('%s %+.0f%%'%x for x in zip('abcdefg',o)),' mean %+.1f%%'%(sum(o)/len(o)))
