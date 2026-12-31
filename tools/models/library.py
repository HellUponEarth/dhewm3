# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Stores the remade models as .blend files with .png textures, sorted by type like the originals, to be worked on by hand.

  python library.py gather --game "D:/GOGGames/DOOM 3" --mod D3R --packs "zz_d3r_props*,zz_d3r_hell" --index "F:/D3-Assets/Index - meshes.csv" --out F:/D3-Assets/Remade/Models --work F:/temp
  blender -b --factory-startup -P library.py -- blend --out F:/D3-Assets/Remade/Models --work F:/temp

The first step (needs Pillow) reads the packs as the game does, the second writes the .blend files. Running both again adds what is new.
A file that someone has changed since is never written over: the new version goes to the _New versions folder next to it.
The output holds pictures and shapes made from the player's own copy of the game. Never publish it."""
import argparse, csv, fnmatch, glob, hashlib, io, json, math, os, re, sys, zipfile
from concurrent.futures import ProcessPoolExecutor
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(HERE, 'monster')]
import lwo, md5

norm = lambda s: re.sub(r'/+', '/', s.lower().replace('\\', '/').strip().strip('"'))
stem = lambda s: re.sub(r'\.(tga|jpg|dds|png)$', '', norm(s))
def digest(path): return hashlib.sha256(open(path, 'rb').read()).hexdigest()[:24]
def load(path): return json.load(open(path, encoding='utf-8')) if os.path.exists(path) else {}
def save(path, d): open(path+'.tmp', 'w', encoding='utf-8').write(json.dumps(d)); os.replace(path+'.tmp', path)

# --- first step: what the game would load ------------------------------------------------------------------------------------------------
def strip(t): return re.sub(r'//[^\n]*', '', re.sub(r'/\*.*?\*/', '', t, flags=re.S))
def decls(t):
    """name, body of each top level entry"""
    t = strip(t); i = 0
    while (a := t.find('{', i)) >= 0:
        d, k = 1, a+1
        for m in re.compile(r'[{}]').finditer(t, k):
            d += 1 if m[0] == '{' else -1
            if not d: k = m.start(); break
        else: return
        yield t[i:a].strip(), t[a+1:k]; i = k+1

ROLE = {'diffusemap': 'colour', 'bumpmap': 'normal', 'specularmap': 'shine', 'pbrmap': 'orm'}
def image(expr):
    """first picture of a map expression such as addnormals( a, heightmap( b, 4 ) )"""
    m = [x for x in re.findall(r'[\w\-./\\]+', expr) if '/' in x or '\\' in x]; return stem(m[0]) if m else ''
def pictures(body):
    out = {}; see = ''; b = body.replace('\r', '')
    for k, v in re.findall(r'(?im)^\s*(diffusemap|bumpmap|specularmap|pbrmap)[ \t]+(.+)$', b): out.setdefault(ROLE[k.lower()], image(v))
    for s in re.findall(r'\{([^{}]*)\}', b):
        m = re.search(r'(?i)(?:^|\s)(?:map|videomap|cubemap|mirrorrendermap)[ \t]+(.+)', s); n = re.search(r'(?i)blend\s+(\w+)(?:\s*,\s*(\w+))?', s)
        if not m: continue
        kind = n[1].lower() if n else ''; img = image(m[1])
        if not img: continue
        if kind in ROLE: out.setdefault(ROLE[kind], img)
        elif kind in ('add', 'gl_one') and 'parm7' not in s: out.setdefault('glow', img)
        else:
            k2 = (n[2] or '').lower() if n else ''
            if 'other' not in out: see = 'darkens' if kind == 'filter' or (kind, k2) in (('gl_dst_color', 'gl_zero'), ('gl_zero', 'gl_src_color')) else 'darkens where bright' if (kind, k2) == ('gl_zero', 'gl_one_minus_src_color') else 'alpha' if kind == 'blend' or (kind, k2) == ('gl_src_alpha', 'gl_one_minus_src_alpha') else ''
            out.setdefault('other', img)
        if re.search(r'(?i)alphatest', s) and kind == 'diffusemap': out['holes'] = '1'
    if re.search(r'(?i)twosided', b): out['two sides'] = '1'
    if 'colour' not in out and 'other' in out:   # no surface, only a film over what lies behind: glasses, painted lashes, eyes
        out['colour'] = out['other']
        if see == 'alpha': out['holes'] = '1'
        elif see: out['film'] = see
    if 'colour' not in out and 'glow' in out: out['film'] = 'adds light'
    out.pop('other', None); return {k: v for k, v in out.items() if v}

def cache(name):
    p = name.replace('.', '_').split('/'); return 'imagecache/'+'/'.join(p[:5])+''.join(' '+x for x in p[5:])+'.dds'

def to_png(job):
    """one picture out of a pack; normal maps keep the game's green, which points down"""
    from PIL import Image
    pack, entry, out, bump = job; data = zipfile.ZipFile(pack).read(entry); im = Image.open(io.BytesIO(data)); im.load()
    if entry.lower().endswith('.dds') and (bump or im.mode == 'RGBA' and data[32:36] == b'D3IC' and data[40:44] == b'\3\0\0\0'):
        a = np.asarray(im.convert('RGBA')).astype('f4'); x, y = a[..., 3]/127.5-1, a[..., 1]/127.5-1; z = np.sqrt(np.maximum(0, 1-x*x-y*y)); im = Image.fromarray((np.stack([x, y, z], -1)*127.5+128).clip(0, 255).astype('u1'))
    if im.mode == 'RGBA' and np.asarray(im)[..., 3].min() == 255: im = im.convert('RGB')
    os.makedirs(os.path.dirname(out), exist_ok=True); im.save(out+'.tmp', 'PNG', compress_level=4); os.replace(out+'.tmp', out); return out

def gather(a):
    os.makedirs(a.work, exist_ok=True); os.makedirs(a.out, exist_ok=True); files, own = {}, {}
    order = sorted(glob.glob(os.path.join(a.game, 'base', 'pak*.pk4')))+sorted(glob.glob(os.path.join(a.game, 'd3xp', 'pak*.pk4')))
    mod = sorted(glob.glob(os.path.join(a.game, a.mod, '*.pk4')), key=lambda p: os.path.basename(p).lower())+[x for x in a.plus.split(',') if x]; wanted, skipped = a.packs.split(','), [x for x in a.skip.split(',') if x]
    for p in order+mod:
        base = os.path.splitext(os.path.basename(p))[0].lower(); mine = p in mod and any(fnmatch.fnmatch(base, w) for w in wanted) and not any(fnmatch.fnmatch(base, w) for w in skipped)
        for e in zipfile.ZipFile(p).infolist():
            if e.is_dir(): continue
            n = norm(e.filename); files[n] = (p, e.filename, '%s %d' % (os.path.basename(p), e.CRC))
            if re.search(r'^models/.*\.(lwo|ase|md5mesh)$', n): own[n] = mine and base
    # Reading everything takes minutes, so a run that was cut off goes on from the notes of the last one while the packs are the same
    sign = [a.packs, a.skip, a.folder, a.out, digest(os.path.abspath(__file__))]+[[os.path.basename(p), os.path.getsize(p), int(os.path.getmtime(p))] for p in order+mod]; notes = os.path.join(a.work, 'jobs.json'); old = load(notes)
    if old.get('sign') == sign: return write_pictures(a, old['jobs'], '')
    opened = {}
    def read(n): p, e, _ = files[n]; return opened.setdefault(p, zipfile.ZipFile(p)).read(e)
    mats, skins = {}, {}
    for n in sorted(files):   # the first definition the game reads wins
        if re.fullmatch(r'materials/[^/]+\.mtr', n):
            for name, body in decls(read(n).decode('latin-1')): mats.setdefault(stem(re.sub(r'(?i)^material\s+', '', name)), body)
        elif re.fullmatch(r'skins/[^/]+\.skin', n):
            for name, body in decls(read(n).decode('latin-1')):
                if re.match(r'(?i)skin\s', name): skins.setdefault(norm(name[5:]), body)
    swaps = []
    for s, b in skins.items():
        w = [norm(x) for x in re.findall(r'"[^"]*"|\S+', b)]; pairs = list(zip(w[::2], w[1::2])); of = [y for x, y in pairs if x == 'model']; swaps.append((s, of, [(stem(x), stem(y)) for x, y in pairs if x != 'model' and x != y]))
    by_first = {}
    for i, (_, _, pairs) in enumerate(swaps):
        for x, _ in pairs: by_first.setdefault(x, set()).add(i)
    kind = {}
    for r in csv.DictReader(open(a.index, encoding='utf-8-sig')): kind.setdefault(norm(r['Original file in the game']), (r['Game'], re.sub(r'^.*?Meshes[\\/]', '', r['File here']).replace('\\', '/')))
    jobs, plan, missing = {}, [], set()
    def picture(name, bump):
        for c in (cache(name), name+'.dds', name+'.tga', name+'.jpg', 'dds/'+name+'.dds'):
            if c in files:
                p, e, key = files[c]; here = ('Textures/' if p in mod else 'Textures not remade yet/')+re.sub(r'^((d3r_models|d3r|models)/)+', '', name)+'.png'; jobs[here] = (p, e, os.path.join(a.out, here), bump, key); return here
        if not name.startswith('_'): missing.add(name)
    def material(name):
        got = {k: v for k, v in pictures(mats.get(name, '')).items()}; out = {}
        for k, v in got.items():
            if k in ('holes', 'two sides'): out[k] = 1; continue
            if k == 'film': out[k] = v; continue
            if v.startswith('_') and v not in files: continue
            h = picture(v, k == 'normal')
            if h: out[k] = h
        body = mats.get(name, '')
        if re.search(r'(?im)^\s*hair\s*$', body):   # strips seen from both sides, one picture of strands for everybody, coloured by the material
            c = re.search(r'(?im)^\s*color[ \t]+([\d.]+)\s*,\s*([\d.]+)\s*,\s*([\d.]+)', body); out['hair'] = [float(x) for x in c.groups()] if c else [1, 1, 1]; out['two sides'] = 1
        if name not in mats and (name+'.tga' in files or cache(name) in files): out['colour'] = picture(name, False)
        return out
    for n in sorted(own):
        if not own[n]: continue
        data = read(n); names = used(n, data); at = kind.get(n, ('Doom 3', 'Other models/'+n[7:].rsplit('.', 1)[0]+'.blend'))
        variants, text = {}, []
        for i in sorted(set().union(*(by_first.get(m, set()) for m in names))):
            s, of, pairs = swaps[i]; hit = [(x, y) for x, y in pairs if x in names and not re.search(r'nodraw|^textures/common', y)]
            if of and n not in of and n.rsplit('.', 1)[0] not in [x.rsplit('.', 1)[0] for x in of] or not hit: continue
            text.append(s+''.join('\n    %s  ->  %s' % h for h in hit))
            for _, y in hit:
                if y not in names and len(variants) < 40: variants[y] = material(y)
        used_mats = {m: material(m) for m in names}; crc = files[n][2].split()[-1]; mark = []; hair = n.rsplit('.', 1)[0]+'_hair.md5mesh'
        if n.endswith('.md5mesh') and hair in files:   # the hair is a model of its own beside the head and goes into the same file
            b = read(hair); mark = [files[hair][2].split()[-1]]; more = used(hair, b); used_mats.update({m: material(m) for m in more}); f = os.path.join(a.work, 'raw', hair); os.makedirs(os.path.dirname(f), exist_ok=True); open(f, 'wb').write(b)
            for m in more:
                for skin, other in re.findall(r'(?im)^\s*hairWith[ \t]+(\S+)[ \t]+(\S+)', mats.get(m, '')):
                    text.append('with %s the head wears\n    %s  ->  %s' % (norm(skin), m, norm(other)))
                    if 'nodraw' not in other: variants[stem(other)] = material(stem(other))
        sub = a.folder+'/' if a.folder else ''
        plan.append(dict(model=n, file=sub+at[0]+'/'+at[1], pack=own[n], hair=hair if mark else '', key=hashlib.sha1(json.dumps([crc, used_mats, variants, 2]+mark).encode()).hexdigest(), materials=used_mats, variants=variants, skins='\n\n'.join(text)))
        raw = os.path.join(a.work, 'raw', n); os.makedirs(os.path.dirname(raw), exist_ok=True); open(raw, 'wb').write(data)
    save(os.path.join(a.work, 'plan.json'), plan); open(os.path.join(a.work, 'missing.txt'), 'w').write('\n'.join(sorted(missing))); save(notes, dict(sign=sign, jobs=jobs))
    write_pictures(a, jobs, '%d models, %d missing pictures, ' % (len(plan), len(missing)))

def write_pictures(a, jobs, text):
    state = load(os.path.join(a.out, '_state.json')); done = state.setdefault('textures', {}); todo = []
    for here, (p, e, out, bump, key) in sorted(jobs.items()):
        if done.get(here, [None])[0] == key and os.path.exists(out): continue
        if os.path.exists(out) and here in done and digest(out) != done[here][1]: out = os.path.join(a.out, '_New versions', here)
        todo.append((here, key, (p, e, out, bump)))
    print(text+'%d pictures, %d to write' % (len(jobs), len(todo)), flush=True)
    with ProcessPoolExecutor(a.jobs) as ex:
        for i, ((here, key, j), r) in enumerate(zip(todo, ex.map(to_png, [t[2] for t in todo]))):
            if '_New versions' not in r: done[here] = [key, digest(r)]
            if i % 50 == 49: print(i+1, flush=True); save(os.path.join(a.out, '_state.json'), state)
    save(os.path.join(a.out, '_state.json'), state); print('pictures done', flush=True)

# --- model files -------------------------------------------------------------------------------------------------------------------------
def ase_parts(t):
    bits = [(re.search(r'\*BITMAP\s+"([^"]*)"', b) or re.search(r'"([^"]*)"', b))[1] for b in re.split(r'\*MATERIAL \d+', t.split('*GEOMOBJECT')[0])[1:]]
    return [stem(re.sub(r'.*?(?=(models|textures|d3r_models)/)', '', norm(x), count=1)) for x in bits]
def used(name, data):
    """names of the materials"""
    if name.endswith('.lwo'): return list(dict.fromkeys(stem(f[1]) for f in lwo.read(data)[1]))
    t = data.decode('latin-1')
    if name.endswith('md5mesh'): return list(dict.fromkeys(stem(x) for x in re.findall(r'shader\s+"([^"]*)"', t)))
    m = ase_parts(t); return list(dict.fromkeys(m[int(x)] for x in re.findall(r'\*MATERIAL_REF\s+(\d+)', t)))
def lwo_normals(b):
    """the model's own normals, one for each point, if it has them"""
    i = 12; out = {}; vx = lambda j: (int.from_bytes(b[j:j+4], 'big') & 0xffffff, j+4) if b[j] == 255 else (int.from_bytes(b[j:j+2], 'big'), j+2)
    while i+8 <= len(b):
        j = i+8; e = j+int.from_bytes(b[i+4:i+8], 'big')
        if b[i:i+4] == b'VMAP' and b[j:j+4] == b'NORM':
            z = b.index(0, j+6)+1; j = z+(z-j & 1)
            while j < e: v, j = vx(j); x = np.frombuffer(b, '>f4', 3, j); out[v] = (x[0], x[2], x[1]); j += 12
        i = e+(e & 1)
    return out
def parts(name, path):
    """points, faces counter-clockwise from outside, material of each face, uv of each corner, normals of points or None, skeleton or None"""
    data = open(path, 'rb').read()
    if name.endswith('.lwo'):
        P, F = lwo.read(data); N = lwo_normals(data); N = np.array([N.get(i, (0, 0, 0)) for i in range(len(P))]) if N else None
        return P, [f[0][::-1] for f in F], [stem(f[1]) for f in F], [uv for f in F for uv in f[2][::-1]], N, None
    t = data.decode('latin-1')
    if name.endswith('md5mesh'):
        m = md5.Mesh(text=t); P, F, M, U, W = [], [], [], [], []; k = 0
        for s in m.surfs:
            P.append(m.skin(s)); uv = [(u, 1-v) for u, v in s['vert'][:, :2].tolist()]; T = s['tri'][:, ::-1].tolist(); F += [[i+k for i in f] for f in T]; M += [stem(s['shader'])]*len(T); U += [uv[i] for f in T for i in f]; W.append(m.dense_weights(s)); k += len(uv)
        return np.concatenate(P).tolist(), F, M, U, None, (m, np.concatenate(W))
    mats = ase_parts(t); P, F, M, U, N = [], [], [], [], []
    num = lambda pat, g, c=float: [tuple(map(c, x)) for x in re.findall(pat, g)]
    for g in t.split('*GEOMOBJECT')[1:]:
        k = len(P); p = num(r'\*MESH_VERTEX\s+\d+\s+(\S+)\s+(\S+)\s+(\S+)', g); P += p; T = num(r'\*MESH_TVERT\s+\d+\s+(\S+)\s+(\S+)', g); fs = num(r'\*MESH_FACE\s+\d+:\s+A:\s*(\d+)\s+B:\s*(\d+)\s+C:\s*(\d+)', g, int); tf = num(r'\*MESH_TFACE\s+\d+\s+(\d+)\s+(\d+)\s+(\d+)', g, int) or [None]*len(fs)
        r = re.search(r'\*MATERIAL_REF\s+(\d+)', g); F += [[i+k for i in f] for f in fs]; M += [mats[int(r[1])] if r else 'none']*len(fs); U += [T[i] if x else (0, 0) for x in tf for i in (x or (0, 0, 0))]
        n = {int(i): (float(x), float(y), float(z)) for i, x, y, z in re.findall(r'\*MESH_VERTEXNORMAL\s+(\d+)\s+(\S+)\s+(\S+)\s+(\S+)', g)}; N += [n.get(i, (0, 0, 0)) for i in range(len(p))]
    return P, F, M, U, np.array(N) if np.abs(N).max(initial=0) > 0 else None, None

# --- second step: Blender ------------------------------------------------------------------------------------------------------------------
HIDDEN = re.compile(r'^textures/common/|collision|nodraw|/shadow|_shadow')
def blend(a):
    import bpy
    from mathutils import Matrix, Quaternion, Vector
    plan = load(os.path.join(a.work, 'plan.json')); path_ = os.path.join(a.out, '_state.json'); state = load(path_); done = state.setdefault('models', {}); bad = []; n_done = 0; todo = [p for i, p in enumerate(plan) if i % a.of == a.part]
    log = os.path.join(a.work, 'models_%d.json' % a.part); fresh = load(log); done.update(fresh)   # a run that Blender cut short goes on where it stopped
    def material(name, d):
        m = bpy.data.materials.new(name[-63:] if len(name) > 63 else name); m['game material'] = name; m.use_fake_user = True; m.use_backface_culling = not d.get('two sides')
        if not m.node_tree: m.use_nodes = True
        t = m.node_tree; b = next(x for x in t.nodes if x.type == 'BSDF_PRINCIPLED'); b.inputs['Roughness'].default_value = .6; L = t.links.new
        def tex(kind, y, data=True):
            n = t.nodes.new('ShaderNodeTexImage'); n.location = (-900, y); n.label = kind; p = os.path.join(a.out, d[kind]); img = bpy.data.images.load(p, check_existing=True); n.image = img
            if data: img.colorspace_settings.name = 'Non-Color'
            else: img.colorspace_settings.name = 'sRGB'
            return n
        if 'colour' in d:
            c = tex('colour', 400, False); L(c.outputs['Color'], b.inputs['Base Color'])
            if 'holes' in d: L(c.outputs['Alpha'], b.inputs['Alpha'])
            if 'hair' in d:
                x = t.nodes.new('ShaderNodeMix'); x.data_type = 'RGBA'; x.blend_type = 'MULTIPLY'; x.location = (-300, 400); x.label = 'hair colour'; x.inputs[0].default_value = 1; x.inputs[7].default_value = (*d['hair'], 1); L(c.outputs['Color'], x.inputs[6]); L(x.outputs[2], b.inputs['Base Color'])
        if 'normal' in d:   # the pictures keep the game's direction of green (down), Blender wants it up
            n = tex('normal', -300); s = t.nodes.new('ShaderNodeSeparateColor'); s.location = (-600, -300); i = t.nodes.new('ShaderNodeMath'); i.operation = 'SUBTRACT'; i.inputs[0].default_value = 1; i.location = (-440, -380); i.label = 'green up'; j = t.nodes.new('ShaderNodeCombineColor'); j.location = (-280, -300); k = t.nodes.new('ShaderNodeNormalMap'); k.location = (-140, -300)
            L(n.outputs['Color'], s.inputs[0]); L(s.outputs[0], j.inputs[0]); L(s.outputs[1], i.inputs[1]); L(i.outputs[0], j.inputs[1]); L(s.outputs[2], j.inputs[2]); L(j.outputs[0], k.inputs['Color']); L(k.outputs[0], b.inputs['Normal'])
        if 'orm' in d:
            o = tex('orm', 60); s = t.nodes.new('ShaderNodeSeparateColor'); s.location = (-600, 60); s.label = 'red shade, green roughness, blue a number for each strand' if 'hair' in d else 'red occlusion, green roughness, blue metal'; L(o.outputs['Color'], s.inputs[0]); L(s.outputs[1], b.inputs['Roughness']); 'hair' in d or L(s.outputs[2], b.inputs['Metallic'])
        elif 'shine' in d: tex('shine', 60)
        if 'glow' in d: g = tex('glow', 740, False); L(g.outputs['Color'], b.inputs['Emission Color']); b.inputs['Emission Strength'].default_value = 1
        if d.get('film') and ('glow' if d['film'] == 'adds light' else 'colour') in d:
            f = t.nodes.new('ShaderNodeBsdfTransparent'); f.location = (0, -200); f.label = 'film: '+d['film']; e = next(x for x in t.nodes if x.type == 'OUTPUT_MATERIAL')
            if d['film'] == 'adds light': b.inputs['Base Color'].default_value = (0, 0, 0, 1); q = t.nodes.new('ShaderNodeAddShader'); h = t.nodes.new('ShaderNodeEmission'); h.location = (0, -320); L(g.outputs['Color'], h.inputs['Color']); L(f.outputs[0], q.inputs[0]); L(h.outputs[0], q.inputs[1]); f = q
            elif d['film'] == 'darkens': L(c.outputs['Color'], f.inputs['Color'])
            else: v = t.nodes.new('ShaderNodeInvert'); v.location = (-300, -200); L(c.outputs['Color'], v.inputs['Color']); L(v.outputs[0], f.inputs['Color'])
            L(f.outputs[0], e.inputs['Surface'])
        return m
    for p in todo:
        out = os.path.join(a.out, p['file']); old = done.get(p['model'])
        if old and old[0] == p['key'] and old[2] == p['file'] and os.path.exists(out): continue
        if os.path.exists(out) and (not old or digest(out) != old[1]): out = os.path.join(a.out, '_New versions', p['file'])
        try:
            bpy.ops.wm.read_factory_settings(use_empty=True); P, F, M, U, N, bones = parts(p['model'], os.path.join(a.work, 'raw', p['model'])); title = os.path.splitext(os.path.basename(p['model']))[0]; arm = None
            made = {k: material(k, d) for k, d in {**p['materials'], **p['variants']}.items()}; P = np.asarray(P, 'f8'); U = np.asarray(U, 'f4').reshape(-1, 2)
            if bones:
                m, W = bones; arm = bpy.data.objects.new(title+' skeleton', bpy.data.armatures.new(title+' skeleton')); bpy.context.scene.collection.objects.link(arm); bpy.context.view_layer.objects.active = arm; bpy.ops.object.mode_set(mode='EDIT'); E = []; arm.show_in_front = True
                for i, (nm, par) in enumerate(zip(m.names, m.parents)):   # a bone gets the joint's own axes; its length means nothing to the game
                    e = arm.data.edit_bones.new(nm); kids = [np.linalg.norm(m.pos[k]-m.pos[i]) for k, q in enumerate(m.parents) if q == i]; e.head = (0, 0, 0); e.tail = (0, max(1., min([x for x in kids if x > .5], default=3.)*.8), 0); q = m.quat[i]; R = Quaternion((q[3], *q[:3])); e.matrix = Matrix.Translation(Vector(m.pos[i])) @ R.to_matrix().to_4x4(); E.append(e)
                    if par >= 0: e.parent = E[par]
                bpy.ops.object.mode_set(mode='OBJECT')
            layers = [(p['model'], False, P, F, M, U, N, bones)]
            if p.get('hair'): q = parts(p['hair'], os.path.join(a.work, 'raw', p['hair'])); layers.append((p['hair'], True, np.asarray(q[0], 'f8'), *q[1:3], np.asarray(q[3], 'f4').reshape(-1, 2), *q[4:]))
            for game, hair, P, F, M, U, N, bones in layers:
                if bones: m, W = bones
                shown = {}
                for i, x in enumerate(M):
                    if len(set(F[i])) == len(F[i]): shown.setdefault((bool(HIDDEN.search(x)), x.rsplit('/', 1)[1] if hair else ''), []).append(i)   # Blender crashes on the normals of a face that uses a point twice
                start = np.cumsum([0]+[len(f) for f in F])
                for (hide, layer), idx in sorted(shown.items()):
                    pts = sorted({v for i in idx for v in F[i]}); new = {v: k for k, v in enumerate(pts)}; me = bpy.data.meshes.new((layer.replace('_', ' ')+('' if '_brows' in layer or '_beard' in layer else ' hair') if hair else title)+(' (invisible in game)' if hide else '')); me.from_pydata(P[pts].tolist(), [], [[new[v] for v in F[i]] for i in idx]); slots = list(dict.fromkeys(M[i] for i in idx))
                    for s in slots: me.materials.append(made[s])
                    me.polygons.foreach_set('material_index', [slots.index(M[i]) for i in idx]); me.polygons.foreach_set('use_smooth', [True]*len(idx)); uv = me.uv_layers.new(name='UVMap'); uv.data.foreach_set('uv', np.concatenate([U[start[i]:start[i+1]] for i in idx]).ravel())
                    if N is not None:
                        q = np.nan_to_num(N[pts]); me.validate(clean_customdata=False); me.update(); me.normals_split_custom_set_from_vertices(q.tolist())
                    ob = bpy.data.objects.new(me.name, me); bpy.context.scene.collection.objects.link(ob); ob['game file'] = game
                    if hide: ob.hide_viewport = ob.hide_render = False; ob.hide_set(True)
                    if bones:
                        w = W[pts]
                        for j in np.nonzero(w.any(0))[0]:
                            g = ob.vertex_groups.new(name=m.names[j]); v = np.nonzero(w[:, j])[0]
                            for i in v.tolist(): g.add([i], float(w[i, j]), 'REPLACE')
                        ob.parent = arm; mod = ob.modifiers.new('Skeleton', 'ARMATURE'); mod.object = arm
            note = bpy.data.texts.new('About this model'); note.write('Game file: %s\nFrom: %s.pk4\nMaterial names are the game\'s: please keep them. 1 unit here = 1 unit in the game.\nNormal maps have green pointing down, the materials here turn it round.\n' % (p['model'], p['pack']))
            if p.get('hair'): note.write('\nREAL HAIR: %s, in objects of its own. Its strips move with the skin at their roots.\nThe head below keeps the painted hair, which the game shows from far away. The hair colour is the "hair colour" node.\n' % p['hair'])
            if p['skins']: note.write('\nOTHER LOOKS (skins). The materials are in this file too:\n\n'+p['skins']+'\n')
            os.makedirs(os.path.dirname(out), exist_ok=True); bpy.context.preferences.filepaths.save_version = 0; bpy.ops.wm.save_as_mainfile(filepath=out, compress=True, relative_remap=False, check_existing=False); bpy.ops.file.make_paths_relative(); bpy.ops.wm.save_mainfile(compress=True); fresh[p['model']] = [p['key'], digest(out), p['file']] if '_New versions' not in out else done.get(p['model'], ['', '', p['file']]); n_done += 1; save(log, fresh)
            if n_done % 50 == 0: print('#', n_done, flush=True)
        except Exception as e: bad.append(p['model']); print('FAIL', p['model'], repr(e), flush=True)
    save(log, fresh); print('# models written', n_done, 'failed', len(bad), flush=True)

def finish(a):
    """joins the lists of the blend runs"""
    s = os.path.join(a.out, '_state.json'); state = load(s)
    for f in glob.glob(os.path.join(a.work, 'models_*.json')): state.setdefault('models', {}).update(load(f)); os.remove(f)
    save(s, state); print(len(state['models']), 'models in the library')

if __name__ == '__main__':
    v = sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else sys.argv[1:]; p = argparse.ArgumentParser(description=__doc__); p.add_argument('step', choices=['gather', 'blend', 'finish'])
    for k in ('--game', '--mod', '--packs', '--index', '--out', '--work'): p.add_argument(k)
    p.add_argument('--plus', default='', help='packs that are not in the mod folder yet, to look at them first'); p.add_argument('--skip', default=''); p.add_argument('--folder', default=''); p.add_argument('--jobs', type=int, default=4); p.add_argument('--part', type=int, default=0); p.add_argument('--of', type=int, default=1)
    a = p.parse_args(v); {'gather': gather, 'blend': blend, 'finish': finish}[a.step](a)
