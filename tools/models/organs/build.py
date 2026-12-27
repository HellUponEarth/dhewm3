#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the organs that fall out of torn bodies ( neo/game/Organs.h ): model, skeleton, textures, material and defs.
#
#   python build.py <mod folder> [organ ...]             all organs when none is named; about a minute each
#   python build.py --pack <mod folder> <file.pk4>       only packs what is there, with compressed textures
#
# Needs numpy, scipy, scikit-image, pillow and bpy ( Blender as a Python module, for thinning and unwrapping the mesh ).
#
# The way of one organ: the shape ( shapes.py ) -> some millions of small cells with all its vessels, folds and
# colours -> a thin mesh of about 2,000 -> texture maps that carry the difference -> a skeleton of soft points.
import os
import sys

import numpy as np
from PIL import Image
from scipy import ndimage
from skimage import measure

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import shapes

GAME = 'models/d3remaster/organs/'
TEX = 'textures/d3remaster/organs/'


def grid(organ, cell):
    lo, hi = np.float32(organ.box)
    n = np.ceil((hi - lo) / cell).astype(int) + 1
    axes = [lo[k] + np.arange(n[k], dtype='f4') * cell for k in range(3)]
    d = np.empty(n, 'f4')
    for i in range(0, n[0], 16):                        # in slices: the points of a fine grid don't fit in memory
        p = np.stack(np.meshgrid(axes[0][i:i + 16], axes[1], axes[2], indexing='ij'), -1)
        d[i:i + 16] = organ.base(p)
    return lo, axes, d


def surface(lo, cell, d):
    v, f, n, _ = measure.marching_cubes(d, 0.0, spacing=(cell,) * 3, gradient_direction='ascent')
    return v + lo, f[:, ::-1], -n                       # the library turns both to the inside


def largest(v, f):
    """drops crumbs that a ragged edge left in the air"""
    from scipy.sparse import coo_matrix, csgraph
    g = coo_matrix((np.ones(len(f) * 2), (np.r_[f[:, 0], f[:, 1]], np.r_[f[:, 1], f[:, 2]])), (len(v),) * 2)
    _, part = csgraph.connected_components(g, directed=False)
    f = f[part[f[:, 0]] == np.bincount(part).argmax()]
    used = np.unique(f)
    new = np.full(len(v), -1)
    new[used] = np.arange(len(used))
    return used, new[f]


class Detailed:
    """the shape with everything on it, in small cells: distance, colour and roughness"""

    def __init__(self, organ):
        self.lo, axes, d = grid(organ, organ.cell)
        self.cell = organ.cell
        cv, cf, _ = surface(self.lo, organ.cell * 3, d[::3, ::3, ::3])
        used, cf = largest(cv, cf)
        near = np.abs(d) < .5
        idx = np.argwhere(near)
        p = np.stack([axes[k][idx[:, k]] for k in range(3)], -1)
        fields = [shapes.tree_field(p, pieces) for pieces in organ.trees(cv[used].astype('f8'), cf)]
        fine, colour, rough = organ.surface(p, d[near], fields)
        d[near] = fine
        self.d = d
        self.paint = np.zeros(d.shape + (4,), 'f4')
        self.paint[near] = np.concatenate([colour, rough[:, None]], 1)
        self.near = near.astype('f4')

    def sample(self, volume, p):
        return ndimage.map_coordinates(volume, ((p - self.lo) / self.cell).T, order=1, mode='nearest')

    def look(self, pos, nor):
        """what is seen from outside at a place of the thin mesh: normal, colour, roughness, how open it is to the light"""
        h = np.full(len(pos), .3, 'f4')                 # from here inwards to the first thing in the way
        for _ in range(40):
            h = np.maximum(h - self.sample(self.d, pos + nor * h[:, None]) * .7, -.7)
        p = pos + nor * h[:, None]
        n = np.stack([self.sample(self.d, p + e) - self.sample(self.d, p - e) for e in np.eye(3, dtype='f4') * self.cell * .8], 1)
        n /= np.linalg.norm(n, axis=1, keepdims=True).clip(1e-9)
        c = np.stack([self.sample(self.paint[..., k], p) for k in range(4)], 1) / self.sample(self.near, p).clip(.05)[:, None]
        # the distance to the surface grows slower in a furrow
        occ = sum(np.clip(s - self.sample(self.d, p + n * s), 0, s) / s * w for s, w in ((.12, .4), (.3, .3), (.65, .25), (1.2, .2)))
        return n, c[:, :3].clip(0, 1), c[:, 3].clip(.12, .6), np.clip(1 - occ, .2, 1)


def thin(organ):
    """the mesh for the game, unwrapped: points, triangles, texture coordinates for every corner"""
    import bpy
    cell = organ.cell * 2
    lo, _, d = grid(organ, cell)
    v, f, _ = surface(lo, cell, d)
    used, f = largest(v, f)
    v = v[used]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    me = bpy.data.meshes.new('organ')
    me.from_pydata(v.tolist(), [], f.tolist())
    o = bpy.data.objects.new('organ', me)
    bpy.context.scene.collection.objects.link(o)
    bpy.context.view_layer.objects.active = o
    o.select_set(True)
    m = o.modifiers.new('thin', 'DECIMATE')
    m.ratio = organ.tris / len(f)
    bpy.ops.object.modifier_apply(modifier=m.name)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.mesh.quads_convert_to_tris()
    bpy.ops.uv.smart_project(angle_limit=np.radians(72), island_margin=8.0 / organ.res, area_weight=.3, correct_aspect=False, scale_to_bounds=False)
    bpy.ops.object.mode_set(mode='OBJECT')
    me = o.data
    v = np.empty(len(me.vertices) * 3, 'f4')
    me.vertices.foreach_get('co', v)
    f = np.empty(len(me.polygons) * 3, 'i4')
    me.polygons.foreach_get('vertices', f)
    uv = np.empty(len(f) * 2, 'f4')
    me.uv_layers.active.data.foreach_get('uv', uv)
    uv = uv.reshape(-1, 2)
    uv[:, 1] = 1 - uv[:, 1]                             # the game counts from the top
    return v.reshape(-1, 3), f.reshape(-1, 3), uv.reshape(-1, 3, 2)


def corners(v, f, uv):
    """one vertex for each point and texture place, with the normals and tangents the engine will use"""
    key = np.concatenate([f.reshape(-1, 1), np.round(uv.reshape(-1, 2) * 65536).astype('i8')], 1)
    _, first, back = np.unique(key, axis=0, return_index=True, return_inverse=True)
    point = f.reshape(-1)[first]
    tc = uv.reshape(-1, 2)[first]
    tri = back.reshape(-1, 3)
    a, b, c = (v[f[:, k]] for k in range(3))
    fn = np.cross(b - a, c - a)
    pn = np.zeros_like(v)
    for k in range(3):
        np.add.at(pn, f[:, k], fn)
    pn /= np.linalg.norm(pn, axis=1, keepdims=True).clip(1e-12)
    ta, tb, tc3 = (tc[tri[:, k]] for k in range(3))
    d1, d2, u1, u2 = b - a, c - a, tb - ta, tc3 - ta
    area = u1[:, 0] * u2[:, 1] - u1[:, 1] * u2[:, 0]
    s = np.where(area < 0, -1, 1)[:, None]
    t = (d1 * u2[:, 1:2] - d2 * u1[:, 1:2]) * s
    w = (d2 * u1[:, 0:1] - d1 * u2[:, 0:1]) * s
    tang, bit = np.zeros((len(tc), 3), 'f4'), np.zeros((len(tc), 3), 'f4')
    n = pn[point]
    for src, dst in ((t, tang), (w, bit)):
        src = src / np.linalg.norm(src, axis=1, keepdims=True).clip(1e-12)
        for k in range(3):
            np.add.at(dst, tri[:, k], src)
        dst -= n * (dst * n).sum(1, keepdims=True)
        dst /= np.linalg.norm(dst, axis=1, keepdims=True).clip(1e-12)
    return v[point], tri, tc, n, tang, bit


def bake(res, mesh, high):
    """for every texel the point on the thin mesh, and what the detailed one has there"""
    v, tri, tc, n, tang, bit = mesh
    where = np.full((res, res), -1, 'i4')
    bary = np.zeros((res, res, 3), 'f4')
    for t, (a, b, c) in enumerate(tc[tri] * res - .5):
        lo = np.maximum(np.floor(np.minimum(np.minimum(a, b), c)).astype(int) - 1, 0)
        hi = np.minimum(np.ceil(np.maximum(np.maximum(a, b), c)).astype(int) + 2, res)
        if (hi <= lo).any():
            continue
        y, x = np.mgrid[lo[1]:hi[1], lo[0]:hi[0]]
        det = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
        if abs(det) < 1e-12:
            continue
        l0 = ((b[1] - c[1]) * (x - c[0]) + (c[0] - b[0]) * (y - c[1])) / det
        l1 = ((c[1] - a[1]) * (x - c[0]) + (a[0] - c[0]) * (y - c[1])) / det
        l2 = 1 - l0 - l1
        m = (l0 >= -.02) & (l1 >= -.02) & (l2 >= -.02)
        where[y[m], x[m]] = t
        bary[y[m], x[m]] = np.stack([l0[m], l1[m], l2[m]], -1)
    used = where >= 0
    w = bary[used][..., None]
    pick = lambda q: (q[tri[where[used]]] * w).sum(1)
    pos, nor, tan, bi = (pick(q) for q in (v, n, tang, bit))
    nor /= np.linalg.norm(nor, axis=1, keepdims=True).clip(1e-9)
    hn, colour, rough, occ = high.look(pos.astype('f4'), nor.astype('f4'))
    local = np.stack([(hn * tan).sum(1), (hn * bi).sum(1), (hn * nor).sum(1)], 1)
    local[:, 2] = local[:, 2].clip(.15)
    local /= np.linalg.norm(local, axis=1, keepdims=True)
    out = np.zeros((res, res, 8), 'f4')
    out[used] = np.concatenate([local, colour, rough[:, None], occ[:, None]], 1)
    _, near = ndimage.distance_transform_edt(~used, return_indices=True)     # colours go on past the edges of the islands
    return out[near[0], near[1]]


def skeleton(organ, v):
    """
    Soft points of the body, then the links of the vessel from the organ outwards. The radius of a point is how far
    it keeps from the floor: to the nearest skin around it.
    """
    line = organ.vessel
    away = np.linalg.norm(v[:, None] - line[None, len(line) // 3:, :3], axis=2).min(1)
    ends = line[len(line) // 4, :3]
    along = line[-1, :3] - ends
    body = v[(away > organ.vessel[-1, 3] * 1.5) | ((v - ends) @ along < 0)]
    rng = np.random.default_rng(1)
    pts = body[rng.choice(len(body), min(6000, len(body)), replace=False)]
    # inner points: on their way to the middle, so that they are inside
    lo, hi = body.min(0), body.max(0)
    q = rng.uniform(lo, hi, (60000, 3)).astype('f4')
    inside = organ.base(q)
    deep = q[inside < -.35 * min(1.0, -inside.min())]
    deep = deep[(np.linalg.norm(deep[:, None] - line[None, len(line) // 3:, :3], axis=2).min(1) > .4)]
    c = deep[rng.choice(len(deep), organ.lump, replace=False)]
    for _ in range(40):
        own = np.argmin(np.linalg.norm(deep[:, None] - c[None], axis=2), 1)
        c = np.stack([deep[own == k].mean(0) if (own == k).any() else c[k] for k in range(organ.lump)])
    r = np.maximum(-organ.base(c.astype('f4')), .3)
    # reach outwards: centers of a part are deeper than its skin is thick, the floor must not cut into it
    own = np.argmin(np.linalg.norm(pts[:, None] - c[None], axis=2), 1)
    r = np.array([max(r[k], np.percentile(np.linalg.norm(pts[own == k] - c[k], axis=1), 25) if (own == k).any() else 0) for k in range(organ.lump)])
    size = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line[:, :3], axis=0), axis=1))]
    from_ = size[len(line) // 6]
    t = np.linspace(from_, size[-1], organ.links + 1)
    links = np.stack([np.interp(t, size, line[:, k]) for k in range(4)], 1)
    return c, r, links


def weights(v, c, links, line):
    """at most four soft points for a vertex; on the vessel its two nearest links"""
    d = np.linalg.norm(v[:, None] - c[None], axis=2)
    w = 1 / np.maximum(d, .15) ** 4
    w[d > np.sort(d, 1)[:, 3:4]] = 0
    w /= w.sum(1, keepdims=True)
    seg = links[1:, :3] - links[:-1, :3]
    length = np.linalg.norm(seg, axis=1)
    best = np.full(len(v), 1e9)
    at = np.zeros(len(v))
    for k in range(len(seg)):
        t = ((v - links[k, :3]) @ seg[k]) / length[k] ** 2
        t = t if k == 0 else np.maximum(t, 0)
        t = np.minimum(t, 1)
        dd = np.linalg.norm(v - links[k, :3] - t[:, None] * seg[k], axis=1)
        better = dd < best
        best[better], at[better] = dd[better], k + t[better]
    # how much a vertex belongs to the vessel: none at its root, all of it after half a link
    on = shapes.step(-.05, .6, at) * shapes.step(2.4, 1.5, best / np.interp(at.clip(0), np.arange(len(links)), links[:, 3]))
    lw = np.zeros((len(v), len(links)))
    a = at.clip(0, len(links) - 1 - 1e-6)
    i = a.astype(int)
    f = shapes.step(0, 1, a - i)
    lw[np.arange(len(v)), i] = 1 - f
    lw[np.arange(len(v)), i + 1] += f
    all_ = np.concatenate([w * (1 - on)[:, None], lw * on[:, None]], 1)
    all_[all_ < .03] = 0
    return all_ / all_.sum(1, keepdims=True)


def num(x):
    s = ('%.5f' % x).rstrip('0').rstrip('.')
    return '0' if s in ('-0', '') else s


def triple(p):
    return '( %s %s %s )' % tuple(num(x) for x in p)


def write_model(out, name, joints, mesh, w):
    """every joint stands straight in the bind pose, so its place is all that has to be known"""
    v, tri, tc = mesh[:3]
    o = ['MD5Version 10', 'commandline "tools/models/organs/build.py (our own model, CC BY-NC-SA 4.0)"', '',
         'numJoints %d' % (len(joints) + 1), 'numMeshes 1', '', 'joints {', '\t"origin"\t-1 ( 0 0 0 ) ( 0 0 0 )']
    o += ['\t"soft%d"\t0 %s ( 0 0 0 )' % (i, triple(p)) for i, p in enumerate(joints)]
    o += ['}', '', 'mesh {', '\tshader "d3remaster/organs/%s"' % name, '', '\tnumverts %d' % len(v)]
    ws = []
    for i in range(len(v)):
        used = np.flatnonzero(w[i])
        o.append('\tvert %d ( %s %s ) %d %d' % (i, num(tc[i][0]), num(tc[i][1]), len(ws), len(used)))
        ws += [(j + 1, w[i][j], v[i] - joints[j]) for j in used]
    o += ['', '\tnumtris %d' % len(tri)] + ['\ttri %d %d %d %d' % (i, a, c, b) for i, (a, b, c) in enumerate(tri)]   # clockwise from outside
    o += ['', '\tnumweights %d' % len(ws)] + ['\tweight %d %d %s %s' % (i, j, num(b), triple(p)) for i, (j, b, p) in enumerate(ws)]
    o += ['}', '']
    n = len(joints) + 1
    a = ['MD5Version 10', 'commandline "tools/models/organs/build.py"', '', 'numFrames 1', 'numJoints %d' % n, 'frameRate 24',
         'numAnimatedComponents 0', '', 'hierarchy {', '\t"origin"\t-1 0 0'] + ['\t"soft%d"\t0 0 0' % i for i in range(n - 1)]
    a += ['}', '', 'bounds {', '\t%s %s' % (triple(v.min(0) - 1), triple(v.max(0) + 1)), '}', '', 'baseframe {', '\t( 0 0 0 ) ( 0 0 0 )']
    a += ['\t%s ( 0 0 0 )' % triple(p) for p in joints] + ['}', '', 'frame 0 {', '}', '']
    for end, text in (('.md5mesh', o), ('_rest.md5anim', a)):
        with open(os.path.join(out, GAME, name + end), 'w', newline='\n') as fh:
            fh.write('\n'.join(text))


def green(c):
    """the same organ in a body with green blood ( trites, ticks )"""
    r, g, b = c[..., 0], c[..., 1], c[..., 2]
    grey = c.mean(-1)
    out = np.stack([.42 * r + .25 * grey, .62 * r + .30 * grey, .5 * np.minimum(g, b) + .02], -1)
    return out.clip(0, 1)


FILM = np.float32([.60, .42, .40])           # what a film of blood lets through: nothing comes clean out of a body
GREEN_FILM = np.float32([.50, .78, .45])
WET = .62                                    # that film is smoother than what is under it


def write_textures(out, name, maps):
    save = lambda a, end: Image.fromarray((a.clip(0, 1) * 255 + .5).astype('u1')).save(os.path.join(out, TEX, name + end), quality=93, subsampling=0)
    n, c, rough, occ = maps[..., :3], maps[..., 3:6], maps[..., 6], maps[..., 7]
    rough = (rough * WET).clip(.1, 1)
    shade = c * (.55 + .45 * occ)[..., None]            # a little of it in the colour as well: lamps close by don't use occlusion
    save(n * .5 + .5, '_n.jpg')
    save(shade * FILM, '_d.jpg')
    save(green(shade) * GREEN_FILM, '_green_d.jpg')
    save(np.stack([occ, rough, np.zeros_like(rough)], -1), '_orm.jpg')


def write_decls(out):
    """one def and one material for each organ in the folder; built organs keep theirs when only some are built again"""
    head = '// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: LICENSE.txt in mods/d3remaster\n' \
           '// SPDX-License-Identifier: CC-BY-NC-SA-4.0\n'
    defs = head + '// The organs of the monsters, written by tools/models/organs/build.py ( CC BY-NC-SA 4.0 ), used by neo/game/Organs.cpp.\n' \
           '// "points": how many soft points the lump and its vessel have, then the radius of each\n\n'
    mats = head + '// The organs of the monsters, written by tools/models/organs/build.py ( CC BY-NC-SA 4.0 )\n\n'
    skins = head + '// The organs of monsters with green blood, written by tools/models/organs/build.py ( CC BY-NC-SA 4.0 )\n\n'
    for name in shapes.ORGANS:
        try:
            shape = open(os.path.join(out, GAME, name + '.txt')).read().strip()
        except OSError:
            continue
        defs += 'model d3remaster_organ_%s {\n\tmesh\t\t\t\t%s%s.md5mesh\n\tanim af_pose\t\t%s%s_rest.md5anim\n}\n\n' % (name, GAME, name, GAME, name)
        defs += 'entityDef d3remaster_organ_%s {\n\t"model"\t\t\t"d3remaster_organ_%s"\n\t"skin_green"\t"d3remaster/organs/green_%s"\n\t"points"\t\t"%s"\n}\n\n' % (name, name, name, shape)
        for look in ('', '_green'):
            mats += 'd3remaster/organs/%s%s\n{\n\tnoDisplacement\n\tflesh\n\tbumpmap\t\t%s%s_n.tga\n\tdiffusemap\t%s%s%s_d.tga\n\tdecalTransmittance 0.644 0.003 0.005 1.0\n\tpbrMap\t\t%s%s_orm.tga\n}\n\n' % (name, look, TEX, name, TEX, name, look, TEX, name)
        skins += 'skin d3remaster/organs/green_%s {\n\td3remaster/organs/%s\t\td3remaster/organs/%s_green\n}\n' % (name, name, name)
    # decalTransmittance: here it only gives the blood on them the reflection of the 3D blood ( vk_scene.cpp )
    for path, text in (('def/zz_d3remaster_organs.def', defs), ('materials/zz_d3remaster_organs.mtr', mats), ('skins/zz_d3remaster_organs.skin', skins)):
        os.makedirs(os.path.dirname(os.path.join(out, path)), exist_ok=True)
        with open(os.path.join(out, path), 'w', newline='\n') as fh:
            fh.write(text)


def build(out, name):
    organ = shapes.ORGANS[name]()
    for d in (GAME, TEX):
        os.makedirs(os.path.join(out, d), exist_ok=True)
    high = Detailed(organ)
    v, f, uv = thin(organ)
    mesh = corners(v, f, uv)
    c, r, links = skeleton(organ, v)
    joints = np.concatenate([c, links[:, :3]])
    radii = np.r_[r, links[:, 3]]
    w = weights(mesh[0], c, links, organ.vessel)
    write_model(out, name, joints, mesh, w)
    write_textures(out, name, bake(organ.res, mesh, high))
    line = '%d %d %s' % (len(c), len(links), ' '.join('%.2f' % x for x in radii))
    with open(os.path.join(out, GAME, name + '.txt'), 'w', newline='\n') as fh:
        fh.write(line + '\n')
    print('%-10s %d triangles %d vertexes, %d joints' % (name, len(f), len(mesh[0]), len(joints) + 1), flush=True)


def pack(folder, pk4):
    """the textures go in as .dds, so that the game doesn't have to compress them while a level loads"""
    import glob
    import tempfile
    import zipfile
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    import dds
    with zipfile.ZipFile(pk4, 'w', zipfile.ZIP_DEFLATED) as z, tempfile.TemporaryDirectory() as tmp:
        for pattern in ('def/zz_d3remaster_organs.def', 'materials/zz_d3remaster_organs.mtr', 'skins/zz_d3remaster_organs.skin', GAME + '*.md5*'):
            for path in sorted(glob.glob(os.path.join(folder, pattern))):
                z.write(path, os.path.relpath(path, folder).replace(os.sep, '/'))
        for path in sorted(glob.glob(os.path.join(folder, TEX, '*.jpg'))):
            name = os.path.basename(path)[:-4]
            depth = dds.TD_BUMP if name.endswith('_n') else dds.TD_SPECULAR if name.endswith('_orm') else dds.TD_DIFFUSE
            cached = dds.cache_name(TEX + name + '.tga')
            dds.write(os.path.join(tmp, cached), Image.open(path), depth)
            z.write(os.path.join(tmp, cached), cached)
    print(pk4, os.path.getsize(pk4) >> 10, 'KB')


if __name__ == '__main__':
    if sys.argv[1] == '--pack':
        pack(sys.argv[2], sys.argv[3])
        sys.exit()
    folder = sys.argv[1]
    for organ_name in sys.argv[2:] or shapes.ORGANS:
        build(folder, organ_name)
    write_decls(folder)
