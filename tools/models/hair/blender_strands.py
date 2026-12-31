# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exports hair combed in Blender as a head's file of strands, see neo/renderer/StrandHair.h.

	blender HEAD.blend --background --python blender_strands.py -- HEAD.md5mesh OUTPUT_FOLDER [option=value ...]

or from Blender's Scripting tab with ARGS below filled in. It only reads the .blend file and never saves it.

What is exported: every visible object that is hair. That is a Curves object (Add > Curve > Empty Hair, or converted
from particles), a mesh with a particle system of the type Hair, or a plain Curve object with one spline per strand. Each
object becomes one part of the head's hair with a material of its own, models/hair/<object name>_strands.
The hair has to sit on the head as the .md5mesh has it (the head as imported from it, not moved or posed).

The colour comes from the object's material if that has a Principled Hair BSDF: melanin, redness, tint, roughness, radial
roughness and random colour are taken over (hair_color.glsl uses Blender's amounts of pigment), a plain colour is turned
into the pigments that come closest. Without such a material the hair is a medium brown; edit the .mtr that is written.

Options:
	scale=1			Blender units to game units, if the head was imported smaller or larger
	points=8		points of a strand, 2 to 32. Short hair needs 4
	max=20000		strands of one object at most; more are thinned out evenly
	guides=0		how many of them are moved by the engine, 0 = a tenth
	width=0.012		of a strand at its root, in game units; a hair is 0.003, fewer strands have to be wider to cover the head
	joint=			the joint the hair hangs on, by name. Default: the one whose name holds "head", else the nearest
	center=x,y,z	the middle of the head in game units. Default: of the ball that fits the roots of the first object
	objects=a,b		only these objects
An object's custom property "d3_replaces" names the layered strip materials (hair.py) its strands stand in for, comma
separated, so the engine shows the strips far away and the strands up close. "d3_stiffness" (root,tip in 0..1) says how well
it keeps its shape: 0.6,0.12 swings like long hair, 0.95,0.8 is a brow.

Hair made on the game's own heads belongs to the player's copy of the game: don't commit or publish it.
"""
import os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'monster'))
import strand_file
from md5 import Mesh

ARGS = []		# for the Scripting tab: ['C:/.../swann.md5mesh', 'C:/.../out', 'points=8']

def strands_of(obj, depsgraph):
    """the strands of an object as lists of points in Blender's world, root first"""
    shown = obj.evaluated_get(depsgraph); world = np.array(obj.matrix_world); lines = []
    place = lambda co: np.asarray(co, float).reshape(-1, 3)@world[:3, :3].T+world[:3, 3]
    if obj.type == 'CURVES':
        data = shown.data; co = np.empty(len(data.points)*3, 'f4'); data.attributes['position'].data.foreach_get('vector', co); co = place(co)
        lines = [co[c.first_point_index:c.first_point_index+c.points_length] for c in data.curves]
    elif obj.type == 'CURVE':
        for spline in obj.data.splines:
            points = spline.bezier_points if len(spline.bezier_points) else spline.points
            lines.append(place([tuple(p.co)[:3] for p in points]))
    else:
        for system in getattr(shown, 'particle_systems', []):
            if system.settings.type == 'HAIR':
                lines += [place([tuple(key.co) for key in particle.hair_keys]) for particle in system.particles]
    return [line for line in lines if len(line) >= 2 and np.linalg.norm(np.diff(line, axis=0), axis=1).sum() > 1e-5]

def look_of(obj):
    """the keywords of strand_file.material() that the object's material gives"""
    for slot in getattr(obj, 'material_slots', []):
        tree = slot.material.node_tree if slot.material and slot.material.use_nodes else None
        for node in (tree.nodes if tree else []):
            if node.bl_idname != 'ShaderNodeBsdfHairPrincipled': continue
            value = lambda name, otherwise: node.inputs[name].default_value if name in node.inputs else otherwise
            look = dict(roughness=float(value('Roughness', 0.3)), radial=float(value('Radial Roughness', 0.3)), variation=float(value('Random Color', 0.15)))
            if node.parametrization == 'MELANIN':
                look.update(melanin=float(value('Melanin', 0.8)), redness=float(value('Melanin Redness', 0.25)), tint=tuple(value('Tint', (1, 1, 1, 1)))[:3])
            else:
                # Blender's colours are amounts of light, the engine's materials hold display values
                color = np.sqrt(np.clip(tuple(value('Color', (0.2, 0.1, 0.05, 1)))[:3], 0, 1)); look['melanin'], look['redness'], look['tint'] = strand_file.pigment(color, look['radial'])
            return look
    return {}

def ball(points):
    """middle and radius of the ball that fits the points best"""
    A = np.concatenate([2*points, np.ones((len(points), 1))], 1); x = np.linalg.lstsq(A, (points**2).sum(1), rcond=None)[0]
    return x[:3], float(np.sqrt(max(x[3]+(x[:3]**2).sum(), 0)))

def export(md5mesh, folder, **options):
    import bpy
    mesh = Mesh(md5mesh); depsgraph = bpy.context.evaluated_depsgraph_get(); scale = float(options.get('scale', 1)); points = int(options.get('points', 8))
    most = int(options.get('max', 20000)); wanted = [n for n in options.get('objects', '').split(',') if n]; rng = np.random.default_rng(1)
    joint = next((i for i, n in enumerate(mesh.names) if n == options.get('joint')), None)
    if joint is None: joint = next((i for i, n in enumerate(mesh.names) if 'head' in n.lower()), None)
    center = np.array([float(x) for x in options['center'].split(',')]) if 'center' in options else None
    groups, text, radius = [], [], None
    for obj in bpy.context.scene.objects:
        if (wanted and obj.name not in wanted) or (not wanted and not obj.visible_get()): continue
        lines = strands_of(obj, depsgraph)
        if not lines: continue
        if len(lines) > most: lines = [lines[i] for i in rng.choice(len(lines), most, replace=False)]
        P = strand_file.resample(lines, points)*scale
        if center is None or radius is None:
            fitted, radius = ball(P[:, 0])
            if center is None: center = fitted
            radius = min(radius, float(np.median(np.linalg.norm(P[:, 0]-center, axis=1))))*0.96
        if joint is None: joint = int(((mesh.pos-P[:, 0].mean(0))**2).sum(1).argmin())
        name = ''.join(c if c.isalnum() or c == '_' else '_' for c in obj.name.lower()); shader = 'models/hair/%s_strands' % name
        replaces = [r.strip() for r in str(obj.get('d3_replaces', '')).split(',') if r.strip()]
        stiffness = tuple(float(x) for x in str(obj.get('d3_stiffness', '0.6,0.12')).split(','))[:2]
        groups.append(strand_file.group(shader, P, np.full(len(P), joint), mesh.pos, mesh.quat, joint, center, replaces=replaces,
                                        guides=int(options.get('guides', 0)) or None, width=float(options.get('width', 0.012)), stiffness=stiffness,
                                        spheres=[(joint, center, radius)], seed=len(groups)+1))
        text.append(strand_file.material(shader, **look_of(obj)))
        print('%s: %d strands of %d points, %d guides, on joint %s' % (obj.name, len(P), points, len(groups[-1]['lead']), mesh.names[joint]))
    if not groups: raise SystemExit('blender_strands: no hair found. It needs a Curves object, a Hair particle system or a Curve object that is visible')
    where = md5mesh.replace('\\', '/'); where = where[where.rindex('models/'):] if 'models/' in where else os.path.basename(where)
    out = os.path.join(folder, os.path.splitext(where)[0]+'.strands'); os.makedirs(os.path.dirname(out), exist_ok=True); os.makedirs(os.path.join(folder, 'materials'), exist_ok=True)
    strand_file.write(out, mesh.names, groups); material = os.path.join(folder, 'materials', 'strands_%s.mtr' % os.path.splitext(os.path.basename(where))[0])
    with open(material, 'w') as f: f.write('\n'.join(text))
    print('wrote', out, 'and', material)

if __name__ == '__main__':
    args = sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else ARGS
    if len(args) < 2: raise SystemExit(__doc__)
    export(args[0], args[1], **dict(a.split('=', 1) for a in args[2:]))
