# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Blender add-on: File > Export > Doom 3 model (.iqm). Blender 5.0 and later.

Writes the visible meshes, or the selected ones, for Dhewm3Enhanced (neo/renderer/Model_iqm.cpp). Save the file next to the name
the game asks for: models/mapobjects/lab/chair.iqm replaces chair.lwo, models/md5/monsters/imp/imp.iqm replaces imp.md5mesh.

 - The name of each material must be the name of the Doom 3 material (".001" at the end is ignored).
 - For a character keep the names of the bones. Their roll and order don't matter, but the body must stand in its original pose.
 - One Blender unit is one Doom 3 unit. Modifiers are applied, except the armature.

Without Blender's window: blender -b chair.blend --python io_export_iqm.py -- chair.iqm
"""
import re, struct, sys

import bpy
from bpy.props import BoolProperty, StringProperty
from bpy_extras.io_utils import ExportHelper

bl_info = {
    'name': 'Doom 3 model (.iqm)',
    'author': 'Dhewm3Enhanced contributors',
    'version': (1, 0, 0),
    'blender': (5, 0, 0),
    'location': 'File > Export',
    'category': 'Import-Export',
}

HEADER_BYTES = 124
POSITION, TEXCOORD, NORMAL, _, JOINTS, WEIGHTS, COLOR = range(7)
UBYTE, FLOAT = 1, 7


class Text:
    """The strings of the file, each once. Offset 0 is the empty one."""
    def __init__(self):
        self.data, self.at = bytearray(b'\0'), {'': 0}

    def add(self, s):
        if s not in self.at:
            self.at[s] = len(self.data)
            self.data += s.encode('utf-8') + b'\0'
        return self.at[s]


def write_iqm(path, meshes, joints):
    """meshes: (name, material, vertexes, triangles), a vertex = (position, uv, normal, color, [(joint, weight), ...]).
    joints: (name, parent or -1, translation, quaternion x y z w), parents first."""
    text = Text()
    mesh_rows, positions, uvs, normals, colors, indexes, weights, triangles = [], [], [], [], [], [], [], []
    most = max((len(v[4]) for m in meshes for v in m[2]), default=0)
    per_vertex = 4 if most <= 4 else 8          # 4 is the standard, our engine also reads 8
    first_vertex = first_triangle = 0
    for name, material, vertexes, tris in meshes:
        mesh_rows += [text.add(name), text.add(material), first_vertex, len(vertexes), first_triangle, len(tris)]
        for position, uv, normal, color, influences in vertexes:
            positions += position
            uvs += uv
            normals += normal
            colors += color
            strongest = sorted(influences, key=lambda i: -i[1])[:per_vertex]
            total = sum(w for _, w in strongest) or 1.0
            strongest = [(j, w / total) for j, w in strongest] + [(0, 0.0)] * (per_vertex - len(strongest))
            indexes += [j for j, _ in strongest]
            weights += [w for _, w in strongest]
        triangles += [first_vertex + i for t in tris for i in t]
        first_vertex += len(vertexes)
        first_triangle += len(tris)

    arrays = [(POSITION, FLOAT, 3, struct.pack('<%df' % len(positions), *positions)),
              (TEXCOORD, FLOAT, 2, struct.pack('<%df' % len(uvs), *uvs)),
              (NORMAL, FLOAT, 3, struct.pack('<%df' % len(normals), *normals)),
              (COLOR, UBYTE, 4, bytes(colors))]
    if joints:
        wide = len(joints) > 256
        arrays.append((JOINTS, 5 if wide else UBYTE, per_vertex, struct.pack('<%dI' % len(indexes), *indexes) if wide else bytes(indexes)))
        arrays.append((WEIGHTS, FLOAT, per_vertex, struct.pack('<%df' % len(weights), *weights)))
    joint_rows = b''.join(struct.pack('<Ii10f', text.add(n), parent, *t, *q, 1, 1, 1) for n, parent, t, q in joints)

    body, blocks = bytearray(), {}

    def block(name, data):
        blocks[name] = HEADER_BYTES + len(body)
        body.extend(data + b'\0' * (-len(data) % 4))

    block('text', bytes(text.data))
    block('meshes', struct.pack('<%dI' % len(mesh_rows), *mesh_rows))
    at = HEADER_BYTES + len(body) + 20 * len(arrays)
    rows = b''
    for kind, form, size, data in arrays:
        rows += struct.pack('<5I', kind, 0, form, size, at)
        at += len(data) + -len(data) % 4
    block('arrays', rows)
    for _, _, _, data in arrays:
        block('data', data)
    block('triangles', struct.pack('<%dI' % len(triangles), *triangles))
    block('joints', joint_rows)
    header = struct.pack('<16s27I', b'INTERQUAKEMODEL\0', 2, HEADER_BYTES + len(body), 0, len(text.data), blocks['text'],
                         len(meshes), blocks['meshes'], len(arrays), first_vertex, blocks['arrays'],
                         first_triangle, blocks['triangles'], 0, len(joints), blocks['joints'], *([0] * 12))
    with open(path, 'wb') as f:
        f.write(header + body)


def armature_of(obj):
    for m in obj.modifiers:
        if m.type == 'ARMATURE' and m.object:
            return m.object
    return obj.parent if obj.parent and obj.parent.type == 'ARMATURE' else None


def collect_joints(armature):
    bones = sorted(armature.data.bones, key=lambda b: len(b.parent_recursive))      # parents first
    number = {b.name: i for i, b in enumerate(bones)}
    rows = []
    for bone in bones:
        world = armature.matrix_world @ bone.matrix_local
        if bone.parent:
            world = (armature.matrix_world @ bone.parent.matrix_local).normalized().inverted() @ world
        t, q, _ = world.decompose()
        rows.append((bone.name, number[bone.parent.name] if bone.parent else -1, tuple(t), (q.x, q.y, q.z, q.w)))
    return rows, number


def collect_mesh(obj, evaluated, number):
    """One mesh for each material. evaluated has the modifiers applied."""
    mesh = evaluated.to_mesh()
    try:
        mesh.calc_loop_triangles()
        world = obj.matrix_world
        turn = world.to_3x3().inverted_safe().transposed()
        flipped = world.determinant() < 0          # a mirrored object has its triangles inside out
        groups = {g.index: number[g.name] for g in obj.vertex_groups if g.name in number}
        uv = mesh.uv_layers.active
        color = mesh.color_attributes.active_color if mesh.color_attributes else None
        parts = {}
        for tri in mesh.loop_triangles:
            slot = evaluated.material_slots[tri.material_index].material if tri.material_index < len(evaluated.material_slots) else None
            material = re.sub(r'\.\d{3}$', '', slot.name if slot else obj.name)
            vertexes, known, tris = parts.setdefault(material, ([], {}, []))
            corners = []
            for loop in tri.loops:
                index = mesh.loops[loop].vertex_index
                vertex = mesh.vertices[index]
                position = world @ vertex.co
                normal = (turn @ mesh.corner_normals[loop].vector).normalized()
                st = uv.data[loop].uv if uv else (0.0, 0.0)
                rgba = (255, 255, 255, 255)
                if color:
                    rgba = tuple(min(255, max(0, round(c * 255))) for c in color.data[loop if color.domain == 'CORNER' else index].color_srgb)
                row = (tuple(position), (st[0], 1.0 - st[1]), tuple(normal), rgba)
                # corners with the same data share a vertex. Rounded, because normals differ in the last digits
                key = (index, *(round(x, 5) for x in (*row[1], *row[2])), rgba)
                if key not in known:
                    known[key] = len(vertexes)
                    influences = [(groups[g.group], g.weight) for g in vertex.groups if g.group in groups and g.weight > 0.0]
                    vertexes.append((*row, influences))
                corners.append(known[key])
            # Blender's front faces run counter-clockwise, the engine's clockwise
            tris.append(tuple(corners) if flipped else (corners[0], corners[2], corners[1]))
        return [(obj.name, material, vertexes, tris) for material, (vertexes, _, tris) in parts.items()]
    finally:
        evaluated.to_mesh_clear()


def export(context, path, selected_only=False):
    objects = [o for o in (context.selected_objects if selected_only else context.view_layer.objects)
               if o.type == 'MESH' and (selected_only or o.visible_get())]
    if not objects:
        raise ValueError('There is no mesh to export')
    armatures = {a for a in map(armature_of, objects) if a}
    if len(armatures) > 1:
        raise ValueError('The meshes belong to more than one armature')
    armature = armatures.pop() if armatures else None
    joints, number = collect_joints(armature) if armature else ([], {})
    rest = armature.data.pose_position if armature else None
    try:
        if armature:
            armature.data.pose_position = 'REST'
            context.view_layer.update()
        graph = context.evaluated_depsgraph_get()
        meshes = [part for o in objects for part in collect_mesh(o, o.evaluated_get(graph), number)]
    finally:
        if armature:
            armature.data.pose_position = rest
    write_iqm(path, meshes, joints)
    return len(meshes), sum(len(m[3]) for m in meshes), len(joints)


class EXPORT_OT_doom3_iqm(bpy.types.Operator, ExportHelper):
    """Save the meshes for Dhewm3Enhanced"""
    bl_idname = 'export_scene.doom3_iqm'
    bl_label = 'Export Doom 3 model'
    filename_ext = '.iqm'
    filter_glob: StringProperty(default='*.iqm', options={'HIDDEN'})
    selected_only: BoolProperty(name='Selected objects only', default=False)

    def execute(self, context):
        if context.object and context.object.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        try:
            meshes, triangles, joints = export(context, self.filepath, self.selected_only)
        except (ValueError, OSError) as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        self.report({'INFO'}, '%d meshes, %d triangles, %d bones' % (meshes, triangles, joints))
        return {'FINISHED'}


def menu(self, context):
    self.layout.operator(EXPORT_OT_doom3_iqm.bl_idname, text='Doom 3 model (.iqm)')


def register():
    bpy.utils.register_class(EXPORT_OT_doom3_iqm)
    bpy.types.TOPBAR_MT_file_export.append(menu)


def unregister():
    bpy.types.TOPBAR_MT_file_export.remove(menu)
    bpy.utils.unregister_class(EXPORT_OT_doom3_iqm)


if __name__ == '__main__':
    if '--' in sys.argv:
        print('%d meshes, %d triangles, %d bones' % export(bpy.context, sys.argv[sys.argv.index('--') + 1]))
    else:
        register()
