# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# Geometry maps for the texture maker: material id, position, normal, occlusion (wide, small, inside = convex edges)
import sys, os, time, numpy as np
import os, sys; sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from kit import *
import door
RES = int(sys.argv[1]); which = sys.argv[2].split(','); out = 'maps%d' % RES; os.makedirs(out, exist_ok=True)
# planes that split the large ring shaped UV islands, per part
CUTS = {'techdr1frame': [(2, z) for z in (16, 33, 48, 63, 80, 98, 110)]+[(1, -20), (1, 4), (1, 26)], 'techdr1rt': [(1, 32.3), (2, 35.8), (2, 61.2)], 'techdr1lft': []}
objs = {o.name: o for o in door.build()}
S = bpy.context.scene; S.render.engine = 'CYCLES'; S.cycles.use_denoising = False
for name in which:
    t = time.time(); o = objs[name]; dead = cull_hidden(o); unwrap(o, 2048, 3, CUTS[name]); finish_normals(o)
    me = o.data; uv = np.empty(len(me.loops)*2, 'f4'); me.uv_layers[0].data.foreach_get('uv', uv)
    me.calc_loop_triangles(); cover = 0
    for lt in me.loop_triangles:
        a, b, c = [uv[2*l:2*l+2] for l in lt.loops]; cover += abs((b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1]))/2
    area = sum(p.area for p in me.polygons)
    print('INFO', name, 'hidden removed', dead, 'tris both sides', 2*tris(o), 'uv used %.2f' % cover, 'texels/unit %.1f' % (RES*(cover/area)**.5), '%.0fs' % (time.time()-t), flush=True)
    # mirrored twin only throws occlusion
    m = link(bpy.data.objects.new('twin', o.data.copy())); m.data.transform(Matrix.Scale(-1, 4, (1, 0, 0))); m.data.flip_normals()
    for x in S.objects: x.hide_render = x not in (o, m)
    for x in S.objects: x.select_set(x is o)
    bpy.context.view_layer.objects.active = o
    img = bpy.data.images.new('b', RES, RES, float_buffer=True, is_data=True)
    def run(kind, build, samples):
        S.cycles.samples = samples
        for n, mt in zip(MATS, me.materials):
            nt = mt.node_tree; nt.nodes.clear(); e = nt.nodes.new('ShaderNodeEmission'); u = nt.nodes.new('ShaderNodeOutputMaterial'); nt.links.new(e.outputs[0], u.inputs[0])
            build(nt, e, MATS.index(n)); ti = nt.nodes.new('ShaderNodeTexImage'); ti.image = img; nt.nodes.active = ti
        t = time.time(); bpy.ops.object.bake(type='EMIT', margin=6, margin_type='EXTEND', use_clear=True)
        a = np.empty(RES*RES*4, 'f4'); img.pixels.foreach_get(a); a = a.reshape(RES, RES, 4)[::-1]
        np.save('%s/%s_%s.npy' % (out, name, kind), a[..., :3].astype('f4') if kind in ('pos', 'nrm') else a[..., 0].astype('f2')); print('INFO', kind, '%.0fs' % (time.time()-t), flush=True)
    def b_id(nt, e, i): e.inputs[0].default_value = (i+1,)*3+(1,)
    def b_pos(nt, e, i): g = nt.nodes.new('ShaderNodeNewGeometry'); nt.links.new(g.outputs['Position'], e.inputs[0])
    def b_nrm(nt, e, i): g = nt.nodes.new('ShaderNodeNewGeometry'); nt.links.new(g.outputs['Normal'], e.inputs[0])
    def ao(dist, inside):
        def f(nt, e, i):
            a = nt.nodes.new('ShaderNodeAmbientOcclusion'); a.samples = 16; a.inside = inside; a.only_local = False; a.inputs['Distance'].default_value = dist; nt.links.new(a.outputs['AO'], e.inputs[0])
        return f
    run('id', b_id, 1); run('pos', b_pos, 1); run('nrm', b_nrm, 1); run('ao', ao(14, False), 4); run('cav', ao(1.4, False), 2); run('edge', ao(.22, True), 2)
    bpy.data.objects.remove(m)
bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath('%s/baked_%s.blend' % (out, '_'.join(which))))
