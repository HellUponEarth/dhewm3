#!/usr/bin/env python3
"""Builds the high detail Mars City props: python3 build.py WORKDIR [scale] [prop ...]

WORKDIR must lie outside the repository; scale divides the texture sizes (4 = quick test). Without props it builds all.
Needs Python packages bpy, numpy, scipy and pillow. No game data is read. The files end up in WORKDIR/mod.
"""
import importlib, os, subprocess, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.dirname(HERE)]
D = 'models/mapobjects/doors/'; GUI, GUI2, GLOW, LOCK = 'textures/common/entitygui', 'textures/common/entitygui2', D+'mcitydoorframeglow', D+'doorlocklightg'
SLATE, SAND = (62, 70, 80), (122, 116, 100)

def lights(small):
    """the panels that the game draws: sign glow, lock lights, screens, as (material, x0, x1, y, z0, z1, uv v0)"""
    for y in (-1, 1):
        yield GLOW, -14.1, 13.5, y*6.42, 116, 124.5, 0
        yield LOCK, -43.1, -34.8, y*6.2, 81.6, 88.6, .5
        if small:
            for z in (50.2, 66.2, 82.2): yield LOCK, 35.5, 38.8, y*6.2, z, z+1.1, .5
        else: yield (GUI if y < 0 else GUI2), 39.8, 53.3, y*6.5, 60, 72.2, 0

FILE = 'models/mapobjects/filecabinet1'; CRATE = 'models/mapobjects/shipping_crates/shipping_crates'
CRATE_SKINS = {'': None}
CRATE_PAINT = {'': (92, 91, 70)}

def print_crate(z0, z1):
    """lettering on the four sides"""
    o, w, top = (206, 132, 44), (170, 170, 160), z1-8
    for s in ('+x', '-x'): yield from [('UAC', s, -11.5, top-5, 6.4, o), ('4109', s, 12, top-4.6, 5.4, o), ('TOP SECRET', s, -4.4, top-14.4, 3.8, o), ('HANDLE WITH CARE', s, 10.6, top-20.6, 1.3, w), ('MAX LOAD 1200 KG', s, 10.6, top-23, 1.3, w), ('WARNING', s, -1.6, z0+13.4, 2.3, o)]
    for s in ('+y', '-y'): yield from [('UAC', s, 0, top-5, 6.4, o), ('SECURITY', s, 0, top-14, 4.2, o), ('CLEARANCE 6', s, 0, top-19.6, 3.4, o), ('WARNING', s, -1.6, z0+13.4, 2.3, o)]

CHAIR = 'models/mapobjects/chairs/modchair/'
GLOW = {'textures/sfx/flare': (.93, .82, .38), 'textures/sfx/flare2': (.45, .59, .86), 'textures/sfx/flare3': (.45, .59, .86)}   # colour of the glow around the rack's screens
FEET = lambda x, y: [([(y+s*a, z) for a, z in ((2, 4), (12, 0), (12, 1), (2, 5))][::s], x-2, x+2) for s in (1, -1)]

# file: module, function, argument, texture size, how rusty, collision boxes, extra panels, materials {variant: original names}, colours
PROPS = {
    'mcitydoor': dict(path=D+'mcitydoor.lwo', make=('city_doors', 'leaf'), size=2048, rusty=1.15, turn=True, mirror=True, solid=[((-32, -1.9, 0), (32, 1.9, 112))],
        cuts=[(1, 18.6), (2, 33), (2, 97), (2, 60)], skins={'': None, '_hangar': 'skins/mcitydoor_hangar'}, old=D+'mcitydoortex', paint={'': SLATE, '_hangar': (120, 84, 36)}, frame={'': (140, 148, 134), '_hangar': (104, 104, 98)}),
    'mcitydoorframegui': dict(path=D+'mcitydoorframegui.lwo', make=('city_doors', 'frame', True), size=2048, rusty=1.05, turn=True, mirror=True, solid=[((-48, -6, 0), (-32, 6, 128)), ((32, -6, 0), (64, 6, 128)), ((-32, -6, 112), (32, 6, 128))],
        cuts=[(1, -32), (1, 32), (2, 53.4), (2, 107.4)], panels=list(lights(False)), skins={'': None, '_hangar': 'skins/mcitydoorframe_hangar'}, old=D+'mcitydoorframetex', paint={'': SAND, '_hangar': (120, 84, 36)}, frame={'': (130, 136, 136), '_hangar': (100, 100, 94)}),
    'mcitydoorframe': dict(path=D+'mcitydoorframe.lwo', make=('city_doors', 'frame', False), size=2048, rusty=1.05, turn=True, mirror=True, solid=[((-48, -6, 0), (-32, 6, 128)), ((32, -6, 0), (48, 6, 128)), ((-32, -6, 112), (32, 6, 128))],
        cuts=[(1, -32), (1, 32), (2, 53.4), (2, 107.4)], panels=list(lights(True)), skins={'': None, '_hangar': 'skins/mcitydoorframe_hangar'}, old=D+'mcitydoorframetex', paint={'': SAND, '_hangar': (120, 84, 36)}, frame={'': (130, 136, 136), '_hangar': (100, 100, 94)}),
    'filecabinet1': dict(path='models/mapobjects/lab/filecabinet1/filecabinet1.lwo', make=('storage', 'cabinet'), size=2048, rusty=1.3, turn=True, solid=[((-11, -13.5, -1), (11, 14.5, 70.5))],
        skins={'': None, 'whi': 'skins/filecabinet1whi'}, old=FILE, paint={'': (98, 97, 78), 'whi': (150, 150, 140)}, frame=(110, 112, 108), decals=[('%d-%s' % (k*17+31, c), '+x', 0, 15.3+15*k, 1.1, (30, 30, 30)) for k, c in enumerate('DCBA')]),
    'shipping_crates': dict(path=CRATE+'.lwo', make=('storage', 'crate', True), size=2048, rusty=1.35, solid=[(32, 9, 0, 84.6)], skins=CRATE_SKINS, old=CRATE, paint=CRATE_PAINT, frame=(92, 98, 98), decals=list(print_crate(21.4, 84.6))),
    'shipping_crates2': dict(path=CRATE+'2.lwo', make=('storage', 'crate', False), size=2048, rusty=1.35, solid=[(32, 9, 0, 63.6)], skins=CRATE_SKINS, old=CRATE, paint=CRATE_PAINT, frame=(92, 98, 98), decals=list(print_crate(.1, 63.6))),
    'modseat': dict(path=CHAIR+'modseat.lwo', make=('seating', 'seat'), size=2048, rusty=1.1, solid=[((-16, -16, 17.8), (14, 6.3, 20.6)), ([(6.3, 17.8), (15.1, 39.8), (12.0, 40.8), (3.4, 20.1)], -16, 14), ([(15.1, 39.8), (16.5, 47.8), (13.4, 48.8), (12.0, 40.8)], -16, 14), ((-17, -2, 13.8), (15, 2, 17.8))],
        skins={'': None}, old=None, paint={'': (62, 70, 77)}, frame=(98, 104, 108)),
    'modarm': dict(path=CHAIR+'modarm.lwo', make=('seating', 'arm'), size=1024, rusty=1.1, solid=[((-2, -12, 26), (2, 12, 28)), ((-2, -2, 4), (2, 2, 26))]+FEET(0, 0), skins={'': None}, old=None, paint={'': (62, 70, 77)}, frame=(98, 104, 108)),
    'modtable': dict(path=CHAIR+'modtable.lwo', make=('seating', 'table'), size=1024, rusty=1.0, solid=[((-7.1, -15, 17.8), (7.1, 15, 20.1)), ((-8, -2, 13.8), (8, 2, 17.8)), ((-2, -2, 4), (2, 2, 13.8))]+FEET(0, 0), skins={'': None}, old=None, paint={'': (126, 131, 124)}, frame=(98, 104, 108)),
    'modcorner': dict(path=CHAIR+'modcorner.lwo', make=('seating', 'corner'), size=2048, rusty=1.0, solid=[((-22.1, -15, 17.8), (24, 15, 20.1)), ((-6, -31, 17.8), (24, -15, 20.1)), ((-23, -2, 13.8), (11, 2, 17.8)), ((7, -32, 13.8), (11, -2, 17.8)), ((-17, -2, 4), (-13, 2, 13.8)), ((7, -26, 4), (11, -22, 13.8)), ((-3, -26, 0), (21, -22, 4))]+FEET(-15, 0),
        skins={'': None}, old=None, paint={'': (126, 131, 124)}, frame=(98, 104, 108)),
    'comrack2': dict(path='models/mapobjects/cpu/comrack2.lwo', make=('machines', 'rack'), size=2048, rusty=1.0, turn=True, solid=[((-12, -19, 0), (12, 18, 94))], skins={'': None}, old=None, paint={'': (112, 108, 99)}, frame=(72, 78, 84),
        panels=[('textures/gui/remap1', -8.6, -3.7, -18.47, 39.5, 42.4, 0), ('textures/gui/remap2', -8.6, -3.7, -18.47, 32.9, 35.8, 0), ('textures/gui/remap3', -8.2, -.9, -18.47, 24.3, 28.8, 0),
                ('textures/sfx/flare', -8.6, -3.7, -18.67, 39.5, 42.4, 0), ('textures/sfx/flare2', -8.6, -3.7, -18.67, 32.9, 35.8, 0), ('textures/sfx/flare3', -8.2, -.9, -18.67, 24.3, 28.8, 0)],
        decals=[('CORE %02d' % 7, '+x', 6.1, 85.6, 1.0, (190, 150, 60)), ('HIGH VOLTAGE', '+y', 0, 27, 1.6, (190, 150, 60)), ('HIGH VOLTAGE', '-y', 0, 27, 1.6, (190, 150, 60))]),
}

def bake(name, scale):
    from kit import bpy, reset, cull_hidden, unwrap, finish_normals, tris, link, Matrix, MATS
    import lwo
    p = PROPS[name]; res = p['size']//scale; mod, fn, *arg = p['make']; mirror = p.get('mirror'); reset(); o = getattr(importlib.import_module(mod), fn)(*arg)
    dead = cull_hidden(o) if mirror else cull_hidden(o, mirrored=False); unwrap(o, res, 3, p.get('cuts', ())); finish_normals(o); S = bpy.context.scene; S.render.engine = 'CYCLES'; S.cycles.use_denoising = False
    print('INFO', name, tris(o)*(2 if mirror else 1), 'triangles, hidden ones removed', dead, flush=True); me = o.data; objs = [o]; os.makedirs('maps', exist_ok=True)
    if mirror: m = link(bpy.data.objects.new('twin', me.copy())); m.data.transform(Matrix.Scale(-1, 4, (1, 0, 0))); m.data.flip_normals(); objs.append(m)
    for x in S.objects: x.hide_render = x not in objs; x.select_set(x is o)
    bpy.context.view_layer.objects.active = o; img = bpy.data.images.new('b', res, res, float_buffer=True, is_data=True)
    def run(kind, samples, dist=None, inside=False):
        S.cycles.samples = samples
        for i, mt in enumerate(me.materials):
            nt = mt.node_tree; nt.nodes.clear(); e = nt.nodes.new('ShaderNodeEmission'); u = nt.nodes.new('ShaderNodeOutputMaterial'); nt.links.new(e.outputs[0], u.inputs[0])
            if kind == 'id': e.inputs[0].default_value = (i+1,)*3+(1,)
            elif dist is None: g = nt.nodes.new('ShaderNodeNewGeometry'); nt.links.new(g.outputs['Position' if kind == 'pos' else 'Normal'], e.inputs[0])
            else: a = nt.nodes.new('ShaderNodeAmbientOcclusion'); a.samples = 16; a.inside = inside; a.inputs['Distance'].default_value = dist; nt.links.new(a.outputs['AO'], e.inputs[0])
            t = nt.nodes.new('ShaderNodeTexImage'); t.image = img; nt.nodes.active = t
        bpy.ops.object.bake(type='EMIT', margin=6, margin_type='EXTEND', use_clear=True); a = np.empty(res*res*4, 'f4'); img.pixels.foreach_get(a); a = a.reshape(res, res, 4)[::-1]
        np.save('maps/%s_%s.npy' % (name, kind), a[..., :3].astype('f4') if kind in ('pos', 'nrm') else a[..., 0].astype('f2'))
    run('id', 1); run('pos', 1); run('nrm', 1); run('ao', 4, 14); run('cav', 2, 1.4); run('edge', 2, .22, True)
    # the model file
    me.calc_loop_triangles(); L = len(me.loops); vi = np.empty(L, 'i4'); me.loops.foreach_get('vertex_index', vi); co = np.empty(len(me.vertices)*3, 'f4'); me.vertices.foreach_get('co', co)
    uv = np.empty(L*2, 'f4'); me.uv_layers[0].data.foreach_get('uv', uv); no = np.empty(L*3, 'f4'); me.corner_normals.foreach_get('vector', no); t = np.empty(len(me.loop_triangles)*3, 'i4'); me.loop_triangles.foreach_get('loops', t); t = t.reshape(-1, 3)
    K = np.concatenate([co.reshape(-1, 3)[vi], uv.reshape(-1, 2), no.reshape(-1, 3)], 1); _, first, inv = np.unique(np.round(K*np.array([2000]*3+[16384]*2+[200]*3)).astype('i8'), axis=0, return_index=True, return_inverse=True); K = K[first]; T = inv.ravel()[t]
    T = T[(T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 0] != T[:, 2])]
    if mirror: M = K.copy(); M[:, [0, 5]] *= -1; T = np.concatenate([T, T[:, ::-1]+len(K)]); K = np.concatenate([K, M])
    P, N = K[:, :3], K[:, 5:]
    if p.get('turn'): P, N = (np.stack([v[:, 1], -v[:, 0], v[:, 2]], 1) for v in (P, N))   # modelled facing +x, the game's doors face -y
    out = [('d3r_models/city/'+name, P, N, K[:, 3:5], T)]
    for mat, x0, x1, y, z0, z1, v0 in p.get('panels', ()):
        c = [(x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)]; w = [(0, v0), (1, v0), (1, 1), (0, 1)]
        if mat == GUI2: w = [(1, 0), (0, 0), (0, 1), (1, 1)]
        if y > 0: c, w = c[::-1], w[::-1]
        out.append(lwo.quad(mat, *c, uv=w))
    f = 'mod/'+p['path']; os.makedirs(os.path.dirname(f), exist_ok=True); lwo.COLOURS.update(GLOW); lwo.write(f, out+[lwo.collision(p['solid'])])

def texture(name, scale):
    import dds, skin
    from PIL import Image
    p = PROPS[name]; v = tuple(p['skins']); skin.make(name, p['size']//scale, 'maps', v, 'tex', p['paint'], p['frame'], p['rusty'], p.get('decals', ())); size = 0
    for k, depth in [('_n', dds.TD_BUMP), ('_orm', dds.TD_SPECULAR)]+[(x+'_d', dds.TD_DIFFUSE) for x in v]: size += dds.write('mod/'+dds.cache_name('d3r_models/city/%s%s.tga' % (name, k)), Image.open('tex/%s%s.png' % (name, k)), depth)
    print('INFO', name, '%.0f MB of video memory' % (size/2**20))

def decls():
    """materials and skins of all props. The first definition of a skin wins, so the game's pairs are repeated."""
    game = {'skins/mcitydoor_hangar': [(D+'mcitydoortex', D+'mcitydoortex_hangar')], 'skins/mcitydoorframe_hangar': [(D+'mcitydoorframetex_white', D+'mcitydoorframetex_hangar'), (D+'mcitydoorframetex', D+'mcitydoorframetex_hangar')], 'skins/filecabinet1whi': [(FILE, FILE+'whi')]}
    os.makedirs('mod/materials', exist_ok=True); os.makedirs('mod/skins', exist_ok=True); t = ''
    for n, p in PROPS.items():
        for v, s in p['skins'].items():
            t += 'd3r_models/city/%s%s\n{\n\tnoDisplacement\n\tbumpmap\td3r_models/city/%s_n.tga\n\tdiffusemap\td3r_models/city/%s%s_d.tga\n\tpbrMap\td3r_models/city/%s_orm.tga\n}\n\n' % (n, v, n, n, v, n)
            if s: game.setdefault(s, []).append(('d3r_models/city/'+n, 'd3r_models/city/'+n+v))
    open('mod/materials/00_d3r_props.mtr', 'w', newline='\n').write('// D3R models: Mars City props, written by tools/models/props/build.py\n\n'+t)
    open('mod/skins/00_d3r_props.skin', 'w', newline='\n').write(''.join('skin %s\n{\n%s}\n\n' % (s, ''.join('\t%s\t%s\n' % x for x in l)) for s, l in game.items()))

def main():
    if len(sys.argv) < 2: sys.exit(__doc__)
    if sys.argv[1] == '--step': return globals()[sys.argv[2]](sys.argv[3], int(sys.argv[4]))
    work = os.path.abspath(sys.argv[1]); scale = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    if work.startswith(os.path.dirname(HERE)): sys.exit('choose a work folder outside the repository')
    os.makedirs(work, exist_ok=True); os.chdir(work)
    for n in sys.argv[3:] or PROPS:
        for step in ('bake', 'texture'): subprocess.run([sys.executable, os.path.abspath(__file__), '--step', step, n, str(scale)], check=True)
    decls()

if __name__ == '__main__': main()
