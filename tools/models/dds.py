# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes textures in the engine's image cache format (imagecache/*.dds), block compressed with mipmaps.

The engine uses these files whatever its compression cvars say and needs no source image next to them
(neo/renderer/Image_load.cpp, "Image Cache Tool Files"). A 4096 texture takes 11 MB of video memory as
DXT1 (colour, ORM) and 21 MB as DXT5 (normal map), instead of 85 MB uncompressed.
"""
import os, struct
import numpy as np
from PIL import Image

TD_SPECULAR, TD_DIFFUSE, TD_DEFAULT, TD_BUMP = 0, 1, 2, 3

def write(path, image, depth):
    """image: RGB(A) picture; depth: how the material asks for it. Square or not, sides must be powers of two."""
    bump = depth == TD_BUMP; data = []; holes = image.mode == 'RGBA' and not bump   # alphaTest cuts holes with the alpha channel
    a = np.asarray(image if holes else image.convert('RGB')).astype('f4'); h, w = a.shape[:2]
    assert w & (w-1) == 0 and h & (h-1) == 0
    while True:
        p = np.empty((*a.shape[:2], 4), 'u1'); p[..., 3] = 255; p[..., :a.shape[2]] = a+.5
        if bump: p[..., 3] = p[..., 0]; p[..., 0] = 0   # RXGB: x travels in the alpha block
        data.append(Image.fromarray(p, 'RGBA').tobytes('bcn', (3 if bump or holes else 1,)))
        if a.shape[:2] == (1, 1): break
        if a.shape[0] > 1: a = (a[0::2]+a[1::2])/2
        if a.shape[1] > 1: a = (a[:, 0::2]+a[:, 1::2])/2
        if bump: n = a-128; a = 128+n*127/np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1)
    tag = lambda s: struct.unpack('<I', s)[0]; reserved = [0]*11; reserved[0], reserved[2], reserved[6] = tag(b'D3IC'), depth, tag(b'TOOL')
    head = struct.pack('<7I11I8I5I', 124, 0xA1007, h, w, len(data[0]), 0, len(data), *reserved, 32, 4, tag(b'DXT5' if bump or holes else b'DXT1'), 0, 0, 0, 0, 0, 0x401008, 0, 0, 0, 0)
    os.makedirs(os.path.dirname(path), exist_ok=True); open(path, 'wb').write(b'DDS '+head+b''.join(data)); return sum(map(len, data))

def cache_name(image):
    """the file for a plain image name such as d3r_models/door/a_d.tga; the engine drops the extension"""
    parts = os.path.splitext(image)[0].replace('.', '_').split('/'); return 'imagecache/'+'/'.join(parts[:5])+''.join(' '+p for p in parts[5:])+'.dds'
