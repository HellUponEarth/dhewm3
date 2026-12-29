#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# A picture of built organs, to look at them without the game: python preview.py <mod folder> <picture> <organ> [yaw]
import os
import re
import sys

import bpy
import numpy as np
from mathutils import Matrix, Vector

folder, picture, name = sys.argv[1:4]
yaw = float(sys.argv[4]) if len(sys.argv) > 4 else 30
text = open(os.path.join(folder, 'models/d3remaster/organs', name + '.md5mesh')).read()
n = lambda pattern: np.array([[float(x) for x in re.findall(r'-?[\d.]+', m)] for m in re.findall(pattern, text, re.M)])
joints = n(r'^\t"\w+"(\t-?\d+ \( .*)$')[:, 1:4]
verts, tris, ws = n(r'^\tvert (.*)$'), n(r'^\ttri (.*)$').astype(int), n(r'^\tweight (.*)$')
pos = [sum(w[2] * (joints[int(w[1])] + w[3:6]) for w in ws[int(v[3]):int(v[3] + v[4])]) for v in verts]
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
me = bpy.data.meshes.new(name)
me.from_pydata([tuple(p) for p in pos], [], [(t[1], t[3], t[2]) for t in tris])
uv = me.uv_layers.new()
for l in me.loops:
    uv.data[l.index].uv = (verts[l.vertex_index][1], 1 - verts[l.vertex_index][2])
for p in me.polygons:
    p.use_smooth = True
o = bpy.data.objects.new(name, me)
sc.collection.objects.link(o)
mat = bpy.data.materials.new('m')
mat.use_nodes = True
nt = mat.node_tree
b = nt.nodes['Principled BSDF']


def picture_node(end, data):
    t = nt.nodes.new('ShaderNodeTexImage')
    t.image = bpy.data.images.load(os.path.abspath(os.path.join(folder, 'textures/d3remaster/organs', name + end)))
    if data:
        t.image.colorspace_settings.name = 'Non-Color'
    return t


nt.links.new(picture_node(os.environ.get('SKIN', '') + '_d.jpg', False).outputs[0], b.inputs['Base Color'])
nm = nt.nodes.new('ShaderNodeNormalMap')
nt.links.new(picture_node('_n.jpg', True).outputs[0], nm.inputs['Color'])
nt.links.new(nm.outputs[0], b.inputs['Normal'])
sep = nt.nodes.new('ShaderNodeSeparateColor')
nt.links.new(picture_node('_orm.jpg', True).outputs[0], sep.inputs[0])
nt.links.new(sep.outputs[1], b.inputs['Roughness'])
me.materials.append(mat)
lo, hi = np.min(pos, 0), np.max(pos, 0)
mid, size = Vector((lo + hi) / 2), float(np.linalg.norm(hi - lo))
turn = Matrix.Rotation(np.radians(yaw), 4, 'Z')
cam = bpy.data.objects.new('c', bpy.data.cameras.new('c'))
cam.location = mid + turn @ Vector((0, -size * 1.3, size * .4))
cam.rotation_euler = (mid - cam.location).to_track_quat('-Z', 'Y').to_euler()
sc.collection.objects.link(cam)
sc.camera = cam
for at, e, s in (((-1, -1.1, 1.4), 9, .5), ((1.3, -.4, .5), 3, .8), ((.2, 1.3, .9), 6, .4)):
    l = bpy.data.lights.new('l', 'AREA')
    l.energy = e * size * size * 7
    l.size = s * size
    lo_ = bpy.data.objects.new('l', l)
    lo_.location = mid + turn @ (Vector(at) * size)
    lo_.rotation_euler = (mid - lo_.location).to_track_quat('-Z', 'Y').to_euler()
    sc.collection.objects.link(lo_)
sc.world = bpy.data.worlds.new('w')
sc.world.color = (.012, .012, .014)
sc.render.engine = 'CYCLES'
sc.cycles.samples = 24
sc.cycles.use_denoising = False
sc.render.resolution_x = sc.render.resolution_y = 520
sc.view_settings.view_transform = 'Standard'
sc.render.filepath = os.path.abspath(picture)
bpy.ops.render.render(write_still=True)
