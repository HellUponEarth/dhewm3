#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Repacks the image cache files (imagecache/*.dds) of a .pk4 as .ktx2, about a third smaller and without any loss.

    python3 ktx2.py IN.pk4 OUT.pk4

Only the container changes: the compressed blocks are the same bytes. Every file is unpacked again and compared before
OUT.pk4 gets its name. Everything else in the pack is copied as it is, dates included (the engine compares them).
Needs an engine that reads .ktx2 (neo/renderer/ImageCacheFile.cpp) and Python 3.14 or the module "zstandard".
"""
import argparse, os, struct, sys, zipfile
from concurrent.futures import ThreadPoolExecutor

try:
    from compression import zstd as _zstd
    def pack(data, level): return _zstd.compress(data, level)
    def unpack(data, size): return _zstd.decompress(data)
except ImportError:
    import zstandard as _zstd
    def pack(data, level): return _zstd.ZstdCompressor(level=level).compress(data)
    def unpack(data, size): return _zstd.ZstdDecompressor().decompress(data, max_output_size=size)

IDENTIFIER = b'\xabKTX 20\xbb\r\n\x1a\n'
TD_BUMP = 3                     # textureDepth_t: a normal map with x in alpha
DDS_HEADER = 128
CACHE_MAGIC, CACHE_TOOL = b'D3IC', b'TOOL'
GL_RGB_DXT1, GL_RGBA_DXT5 = 0x83F0, 0x83F3
# kind: (VkFormat, bytes of a 4x4 block (0 = RGBA8), color model, bytes of the plane, samples as (bit, length - 1, channel, upper))
FULL = 0xffffffff
KINDS = {
    b'DXT1': (131, 8, 128, 8, [(0, 63, 0, FULL)]),
    b'DXT5': (137, 16, 130, 16, [(0, 63, 15, FULL), (64, 63, 0, FULL)]),
    b'\0\0\0\0': (37, 0, 1, 4, [(0, 7, 0, 255), (8, 7, 1, 255), (16, 7, 2, 255), (24, 7, 15, 255)]),
}


def level_sizes(w, h, block):
    sizes = []
    while True:
        sizes.append(((w + 3) // 4) * ((h + 3) // 4) * block if block else w * h * 4)
        if w == 1 and h == 1:
            return sizes
        w, h = max(w >> 1, 1), max(h >> 1, 1)


def value(key, text):
    entry = key.encode() + b'\0' + text.encode() + b'\0'
    return struct.pack('<I', len(entry)) + entry + b'\0' * (-len(entry) % 4)


def read_dds(data):
    """A cache file as (kind, width, height, D3Rcache text, is a normal map, levels from the largest). None = not one."""
    if len(data) < DDS_HEADER or data[:4] != b'DDS ' or data[32:36] != CACHE_MAGIC:
        return None
    height, width = struct.unpack_from('<II', data, 12)
    key, depth, image_hash, _, gl_format = struct.unpack_from('<5I', data, 36)
    kind = data[84:88]
    if kind not in KINDS or not 0 < width <= 16384 or not 0 < height <= 16384:
        return None
    if data[56:60] == CACHE_TOOL:
        cache = '1 tool %d' % depth
    else:
        gl_format = {b'DXT1': GL_RGB_DXT1, b'DXT5': GL_RGBA_DXT5}.get(kind, gl_format)
        cache = '1 %u %d %u %d' % (key, depth, image_hash, gl_format)
    levels, at = [], DDS_HEADER
    for size in level_sizes(width, height, KINDS[kind][1]):
        levels.append(data[at:at + size])
        at += size
    if at > len(data):
        return None
    return kind, width, height, cache, depth == TD_BUMP, levels


def write_ktx2(kind, width, height, cache, is_normal, levels, zstd_level=19):
    vk_format, block, model, plane, samples = KINDS[kind]
    dfd = struct.pack('<IIIIII', 0, 2 | (24 + 16 * len(samples)) << 16, model | 1 << 8 | 1 << 16,
                      0x0303 if block else 0, plane, 0)
    for bit, length, channel, upper in samples:
        dfd += struct.pack('<IIII', bit | length << 16 | channel << 24, 0, 0, upper)
    dfd = struct.pack('<I', 4 + len(dfd)) + dfd
    values = value('D3Rcache', cache) + (value('KTXswizzle', 'agb1') if is_normal else b'') + value('KTXwriter', 'Dhewm3Enhanced')

    dfd_at = 80 + 24 * len(levels)
    values_at = dfd_at + len(dfd)
    at = values_at + len(values)
    index, body = [None] * len(levels), []
    for i in reversed(range(len(levels))):          # smallest first
        packed = pack(levels[i], zstd_level)
        index[i] = struct.pack('<QQQ', at, len(packed), len(levels[i]))
        body.append(packed)
        at += len(packed)
    header = IDENTIFIER + struct.pack('<9I', vk_format, 1, width, height, 0, 0, 1, len(levels), 2)
    header += struct.pack('<4I2Q', dfd_at, len(dfd), values_at, len(values), 0, 0)
    return b''.join([header, *index, dfd, values, *body])


def read_levels(data):
    count = struct.unpack_from('<I', data, 40)[0]
    levels = []
    for i in range(count):
        at, size, plain = struct.unpack_from('<QQQ', data, 80 + 24 * i)
        levels.append(unpack(data[at:at + size], plain))
    return levels


def convert(data):
    """Returns the .ktx2 file, or None when data is not a cache file of the engine."""
    picture = read_dds(data)
    if not picture:
        return None
    result = write_ktx2(*picture)
    if read_levels(result) != picture[5]:
        raise RuntimeError('the repacked file differs')
    return result


def convert_pack(source, target, workers):
    before = after = converted = 0
    temporary = target + '.tmp'
    with zipfile.ZipFile(source) as src, zipfile.ZipFile(temporary, 'w', zipfile.ZIP_STORED) as dst:
        names = {n.lower() for n in src.namelist()}
        entries = src.infolist()

        def work(entry):
            with zipfile.ZipFile(source) as own:        # each thread reads through its own file handle
                data = own.read(entry)
            name = entry.filename
            if name.lower().startswith('imagecache/') and name.lower().endswith('.dds') and name.lower()[:-4] + '.ktx2' not in names:
                return entry, len(data), data, convert(data)
            return entry, len(data), data, None

        with ThreadPoolExecutor(workers) as pool:
            for start in range(0, len(entries), workers * 2):       # a few at a time: packs are larger than memory
                for entry, size, data, ktx2 in pool.map(work, entries[start:start + workers * 2]):
                    info = zipfile.ZipInfo(entry.filename, entry.date_time)
                    info.external_attr = entry.external_attr
                    info.compress_type = entry.compress_type
                    if ktx2 is not None:
                        info.filename = entry.filename[:-4] + '.ktx2'
                        info.compress_type = zipfile.ZIP_STORED     # packed already, and streaming can jump inside it
                        data = ktx2
                        converted += 1
                    dst.writestr(info, data)
    os.replace(temporary, target)
    before, after = os.path.getsize(source), os.path.getsize(target)
    print('%s: %d textures, %.0f MB -> %.0f MB' % (os.path.basename(target), converted, before / 2**20, after / 2**20))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('source')
    parser.add_argument('target')
    parser.add_argument('--workers', type=int, default=max(1, (os.cpu_count() or 2) - 2))
    args = parser.parse_args()
    if os.path.exists(args.target) and os.path.samefile(args.source, args.target):
        sys.exit('IN and OUT must be different files')
    convert_pack(args.source, args.target, args.workers)


if __name__ == '__main__':
    main()
