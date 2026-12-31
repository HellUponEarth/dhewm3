# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# Hard-surface modelling helpers for Blender (bpy): closed parts, boolean cuts, bevels, bolts, hoses.
import bpy, bmesh, math
import numpy as np
from mathutils import Vector, Matrix

MATS = ['paint', 'frame', 'dark', 'steel', 'rubber', 'lamp', 'accent', 'screen']

def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    for n in MATS:
        bpy.data.materials.new(n).use_nodes = True

def link(o):
    bpy.context.scene.collection.objects.link(o); return o

def obj(name, bm, mat):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    for n in MATS: me.materials.append(bpy.data.materials[n])
    for p in me.polygons: p.material_index = MATS.index(mat)
    return link(bpy.data.objects.new(name, me))

def loft(name, rings, mat='frame', cap=True):
    """closed solid through rings of equal point count"""
    bm = bmesh.new(); vs = [[bm.verts.new(p) for p in r] for r in rings]; n = len(rings[0])
    for a, b in zip(vs, vs[1:]):
        for i in range(n): bm.faces.new((a[i], a[(i+1) % n], b[(i+1) % n], b[i]))
    if cap: bm.faces.new(vs[0]); bm.faces.new(vs[-1])
    return obj(name, bm, mat)

def inset(poly, d):
    """offset a closed 2D polygon inwards (either winding)"""
    n = len(poly); a = sum(poly[i][0]*poly[(i+1)%n][1]-poly[(i+1)%n][0]*poly[i][1] for i in range(n))
    s = 1 if a > 0 else -1; out = []
    for i in range(n):
        p0, p1, p2 = Vector(poly[i-1]), Vector(poly[i]), Vector(poly[(i+1) % n])
        e1, e2 = (p1-p0).normalized(), (p2-p1).normalized()
        n1, n2 = Vector((-e1.y, e1.x))*s, Vector((-e2.y, e2.x))*s
        m = n1+n2; out.append(tuple(p1 + m*(d/max(m.dot(n1), .2))))
    return out

def rect(y0, z0, y1, z1, c=0.0):
    """rectangle with cut corners c"""
    if not c: return [(y0, z0), (y1, z0), (y1, z1), (y0, z1)]
    return [(y0+c, z0), (y1-c, z0), (y1, z0+c), (y1, z1-c), (y1-c, z1), (y0+c, z1), (y0, z1-c), (y0, z0+c)]

def plate(name, poly, x0, x1, mat='frame', taper=0.0):
    """2D (y,z) outline extruded along x; taper insets the x1 side"""
    top = inset(poly, taper) if taper else poly
    return loft(name, [[(x0, y, z) for y, z in poly], [(x1, y, z) for y, z in top]], mat)

def cyl(name, p, axis, r, h, n=16, mat='steel', r2=None):
    q = Vector(axis).normalized().to_track_quat('Z', 'Y'); p = Vector(p); r2 = r if r2 is None else r2
    ring = lambda rr, t: [p + q @ Vector((rr*math.cos(2*math.pi*i/n), rr*math.sin(2*math.pi*i/n), t)) for i in range(n)]
    return loft(name, [ring(r, 0), ring(r2, h)], mat)

def cut(o, *cutters, op='DIFFERENCE'):
    for c in cutters:
        m = o.modifiers.new('b', 'BOOLEAN'); m.object = c; m.operation = op; m.solver = 'EXACT'
        apply(o); me = c.data; bpy.data.objects.remove(c); bpy.data.meshes.remove(me)
    return o

def apply(o):
    dg = bpy.context.evaluated_depsgraph_get(); dg.update()
    me = bpy.data.meshes.new_from_object(o.evaluated_get(dg)); old = o.data
    o.modifiers.clear(); o.data = me; bpy.data.meshes.remove(old); return o

def bevel(o, w=0.2, seg=2, angle=28):
    bm = bmesh.new(); bm.from_mesh(o.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.002)
    bmesh.ops.dissolve_limit(bm, angle_limit=math.radians(0.5), verts=bm.verts, edges=bm.edges, delimit={'MATERIAL'})
    bm.to_mesh(o.data); bm.free()
    m = o.modifiers.new('v', 'BEVEL'); m.width = w; m.segments = seg; m.limit_method = 'ANGLE'; m.angle_limit = math.radians(angle)
    m.miter_outer = 'MITER_ARC'; m.use_clamp_overlap = True; m.loop_slide = True; m.harden_normals = False
    return apply(o)

def bolt(p, axis, r=0.55, h=0.35, mat='steel', kind='hex'):
    """washer + hex or socket head"""
    a = Vector(axis).normalized(); p = Vector(p); out = []
    out.append(bevel(cyl('washer', p-a*0.1, a, r*1.45, 0.1+h*0.3, 18, mat), 0.05, 1))
    if kind == 'hex': out.append(bevel(cyl('head', p, a, r, h, 6, mat), 0.07, 2))
    else:
        c = cyl('head', p, a, r, h, 16, mat); cut(c, cyl('s', p+a*h*0.35, a, r*0.55, h, 6, mat)); out.append(bevel(c, 0.05, 1))
    return out

def hose(name, pts, r=0.45, mat='rubber', sides=10, res=6):
    cu = bpy.data.curves.new(name, 'CURVE'); cu.dimensions = '3D'; cu.bevel_depth = r; cu.bevel_resolution = max(1, sides//4-1+1); cu.resolution_u = res
    s = cu.splines.new('BEZIER'); s.bezier_points.add(len(pts)-1)
    for b, p in zip(s.bezier_points, pts): b.co = p; b.handle_left_type = b.handle_right_type = 'AUTO'
    t = link(bpy.data.objects.new(name, cu)); dg = bpy.context.evaluated_depsgraph_get(); dg.update()
    me = bpy.data.meshes.new_from_object(t.evaluated_get(dg)); bpy.data.objects.remove(t)
    me.materials.clear()
    for n in MATS: me.materials.append(bpy.data.materials[n])
    for p in me.polygons: p.material_index = MATS.index(mat)
    return link(bpy.data.objects.new(name, me))

def join(name, objs):
    flat = []
    for o in objs: flat += o if isinstance(o, (list, tuple)) else [o]
    for o in bpy.context.scene.objects: o.select_set(False)
    for o in flat: o.select_set(True)
    bpy.context.view_layer.objects.active = flat[0]; bpy.ops.object.join()
    o = bpy.context.view_layer.objects.active; o.name = o.data.name = name; return o

def moved(objs, M):
    flat = []
    for o in objs: flat += o if isinstance(o, (list, tuple)) else [o]
    for o in flat:
        o.data.transform(M)
        if M.determinant() < 0: o.data.flip_normals()
    return flat

def calm(o, small=.06, keep=(), size=None):
    """Takes away the small separate parts (bolts, slats, little plates) of a finished model, except inside the given balls
    (x, y, z, radius): fine detail belongs in a few clusters, with quiet plates between them. small: share of the model's size.
    keep as a number: that many balls, put where the most small parts are together"""
    me = o.data; up = list(range(len(me.vertices)))
    def root(i):
        while up[i] != i: up[i] = up[up[i]]; i = up[i]
        return i
    for e in me.edges: up[root(e.vertices[0])] = root(e.vertices[1])
    box = {}
    for v in me.vertices:
        b = box.setdefault(root(v.index), [v.co.copy(), v.co.copy()])
        for k in range(3): b[0][k] = min(b[0][k], v.co[k]); b[1][k] = max(b[1][k], v.co[k])
    lo, hi = [Vector([f(b[j][k] for b in box.values()) for k in range(3)]) for j, f in ((0, min), (1, max))]; limit = small*(size or (hi-lo).length)
    if isinstance(keep, int):
        tiny = [(a+b)/2 for a, b in box.values() if (b-a).length < limit]; rad, n, keep = .11*(hi-lo).length, keep, []
        while tiny and len(keep) < n: c = max(tiny, key=lambda p: (sum((p-q).length < rad for q in tiny), tuple(p))); keep.append((*c, rad)); tiny = [q for q in tiny if (q-c).length > 2*rad]
    gone = {r for r, (a, b) in box.items() if (b-a).length < limit and not any(((a+b)/2-Vector(q[:3])).length < q[3] for q in keep)}
    bm = bmesh.new(); bm.from_mesh(me); bm.verts.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[v for v in bm.verts if root(v.index) in gone], context='VERTS'); bm.to_mesh(me); bm.free(); return o

def group_bolts(o, share=.045, groups=3):
    """Screws and rivets belong in a few groups, not evenly all over: takes away the loose small round parts except where the most are together"""
    me = o.data; up = list(range(len(me.vertices)))
    def root(i):
        while up[i] != i: up[i] = up[up[i]]; i = up[i]
        return i
    for e in me.edges: up[root(e.vertices[0])] = root(e.vertices[1])
    P = np.array([v.co for v in me.vertices]); r = np.array([root(i) for i in range(len(P))]); size = np.linalg.norm(np.ptp(P, 0)); small = {}
    for k in np.unique(r):
        q = P[r == k]; d = np.sort(np.ptp(q, 0))
        if np.linalg.norm(d) < share*size and d[1] > .72*d[2] and len(q) > 11: small[k] = (q.min(0)+q.max(0))/2   # as wide as high: a head, not a slat
    if len(small) < 9: return o
    K = list(small); C = np.array([small[k] for k in K]); D = np.linalg.norm(C[:, None]-C[None], axis=2); near = (D < .13*size); keep = np.zeros(len(K), bool)
    for _ in range(groups):
        n = (near & ~keep[None]).sum(1)*~keep
        if n.max() < 2: break
        keep |= near[n.argmax()]
    gone = {k for k, x in zip(K, keep) if not x}
    bm = bmesh.new(); bm.from_mesh(me); bm.verts.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[v for v in bm.verts if r[v.index] in gone], context='VERTS'); bm.to_mesh(me); bm.free(); print('INFO bolts', len(K), 'left', int(keep.sum())); return o

def drop_faces(o, test):
    """delete faces nobody can see: test(center, normal) -> True to delete"""
    bm = bmesh.new(); bm.from_mesh(o.data)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if test(f.calc_center_median(), f.normal)], context='FACES')
    bm.to_mesh(o.data); bm.free(); return o

def tris(o): o.data.calc_loop_triangles(); return len(o.data.loop_triangles)

def triangulate(bm):
    """bmesh's own triangulation can cover the holes of faces that boolean cuts left touching themselves; this one checks the area"""
    from mathutils.geometry import delaunay_2d_cdt
    for f in [f for f in bm.faces if len(f.verts) > 4]:
        q = f.normal.rotation_difference(Vector((0, 0, 1))); vs = list(f.verts); P = [(q @ (v.co-vs[0].co)).to_2d() for v in vs]; n = len(P)
        V, _, T, ov, _, _ = delaunay_2d_cdt(P, [(i, (i+1) % n) for i in range(n)], [], 0, 1e-5)
        def inside(t):   # even-odd rule, so edges that bridge to a hole cancel out
            c = (V[t[0]]+V[t[1]]+V[t[2]])/3; k = 0
            for a, b in zip(P, P[1:]+P[:1]):
                if (a.y > c.y) != (b.y > c.y) and c.x < a.x+(b.x-a.x)*(c.y-a.y)/(b.y-a.y): k += 1
            return k & 1
        T = [t for t in T if inside(t)]
        area = sum(abs((V[b]-V[a]).cross(V[c]-V[a]))/2 for a, b, c in T)
        if any(not o for o in ov) or abs(area-f.calc_area()) > 2e-3*max(area, 1): continue
        m, s = f.material_index, f.smooth; new = []
        for t in T:
            k = [vs[ov[i][0]] for i in t]
            if (V[t[1]]-V[t[0]]).cross(V[t[2]]-V[t[0]]) < 0: k.reverse()
            new.append(k)
        bm.faces.remove(f)
        for k in new:
            if bm.faces.get(k) is None: g = bm.faces.new(k); g.material_index = m; g.smooth = s
    bmesh.ops.triangulate(bm, faces=[f for f in bm.faces if len(f.verts) > 3]); bm.normal_update()

def cull_hidden(o, rays=160, far=14.0, seed=1, mirrored=True):
    """delete faces that no viewer can reach (buried backs of plates and bolts), from the mirrored part"""
    import random
    from mathutils.bvhtree import BVHTree
    rnd = random.Random(seed); bm = bmesh.new(); bm.from_mesh(o.data); triangulate(bm)
    bm.to_mesh(o.data); bm.faces.ensure_lookup_table()
    V = [v.co.copy() for v in bm.verts]; F = [[v.index for v in f.verts] for f in bm.faces]; n = len(V)
    tree = BVHTree.FromPolygons(V, F) if not mirrored else BVHTree.FromPolygons(V+[Vector((-v.x, v.y, v.z)) for v in V], F+[[i+n for i in reversed(f)] for f in F]); dead = []
    for f in bm.faces:
        p = [v.co for v in f.verts]; ok = False
        pts = [(p[0]+p[1]+p[2])/3]+[(p[i]*.8+p[(i+1)%3]*.1+p[(i+2)%3]*.1) for i in range(3)]+[(p[i]*.45+p[(i+1)%3]*.45+p[(i+2)%3]*.1) for i in range(3)]
        for k in range(max(rays, min(6000, int(f.calc_area()*60)))):   # large faces are often seen only through a gap
            d = Vector((rnd.gauss(0, 1), rnd.gauss(0, 1), rnd.gauss(0, 1))).normalized()
            if d.dot(f.normal) < 0: d = -d
            r = sorted((rnd.random(), rnd.random())); q = (pts[k] if k < len(pts) else p[0]*r[0]+p[1]*(r[1]-r[0])+p[2]*(1-r[1]))+f.normal*.004
            if tree.ray_cast(q, d, far)[0] is None: ok = True; break
        if not ok: dead.append(f)
    c = len(dead); bmesh.ops.delete(bm, geom=dead, context='FACES'); bm.to_mesh(o.data); bm.free(); return c

def finish_normals(o):
    """smooth shading with area weighted normals, so big faces stay flat and bevels round the corners"""
    for p in o.data.polygons: p.use_smooth = True
    m = o.modifiers.new('w', 'WEIGHTED_NORMAL'); m.weight = 100; m.keep_sharp = False; return apply(o)

def even_scale(me, ids):
    """the same texture size per unit of surface on every island. Blender's own average_islands_scale lets one sliver without
    texture area grow over the whole picture, so the factor is held near the usual one of the group here."""
    import numpy as np
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    n = len(me.loops); v = np.empty(n, 'i4'); me.loops.foreach_get('vertex_index', v); uv = np.empty(n*2, 'f4'); me.uv_layers[0].data.foreach_get('uv', uv); uv = uv.reshape(-1, 2).astype('f8')
    co = np.empty(len(me.vertices)*3, 'f4'); me.vertices.foreach_get('co', co); co = co.reshape(-1, 3).astype('f8'); L = np.array([me.polygons[i].loop_indices[:] for i in ids])   # all triangles by now
    p = co[v[L]]; a3 = np.linalg.norm(np.cross(p[:, 1]-p[:, 0], p[:, 2]-p[:, 0]), axis=1); q = uv[L]; d, e = q[:, 1]-q[:, 0], q[:, 2]-q[:, 0]; a2 = np.abs(d[:, 0]*e[:, 1]-d[:, 1]*e[:, 0])
    _, k = np.unique(np.column_stack([v[L.ravel()], np.round(uv[L.ravel()]*1e6).astype('i8')]), axis=0, return_inverse=True); k = k.ravel().reshape(-1, 3); m = k.max()+1
    _, lab = connected_components(coo_matrix((np.ones(len(k)*2), (np.r_[k[:, 0], k[:, 0]], np.r_[k[:, 1], k[:, 2]])), (m, m)), False); f = lab[k[:, 0]]; c = lab.max()+1
    A3, A2 = np.bincount(f, a3, c), np.bincount(f, a2, c); usual = np.sqrt(a3.sum()/a2.sum()); s = np.clip(np.sqrt(A3/np.maximum(A2, 1e-14)), usual*.7, usual*1.5)
    uv[L.ravel()] *= np.repeat(s[f], 3)[:, None]; me.uv_layers[0].data.foreach_set('uv', uv.astype('f4').ravel())

def unwrap(o, res, margin_px=3, cuts=()):
    """cuts: (axis, value) planes that split large ring shaped islands so that they pack well"""
    bm = bmesh.new(); bm.from_mesh(o.data)
    big = {f for f in bm.faces if f.calc_area() > 1.5}
    for ax, v in cuts:
        no = Vector([1 if i == ax else 0 for i in range(3)]); co = no*v
        fs = [f for f in bm.faces if min(p.co[ax] for p in f.verts) < v-.01 and max(p.co[ax] for p in f.verts) > v+.01 and f.calc_area() > .6]
        g = set(fs); [g.update(f.edges) for f in fs]; [g.update(f.verts) for f in fs]
        bmesh.ops.bisect_plane(bm, geom=list(g), plane_co=co, plane_no=no, dist=.001)
    triangulate(bm)
    key = lambda f: tuple(f.calc_center_median()[ax] > v for ax, v in cuts)
    groups = {}
    for f in bm.faces: groups.setdefault(key(f), []).append(f.index)
    bm.to_mesh(o.data); bm.free()
    bpy.context.view_layer.objects.active = o
    for x in bpy.context.scene.objects: x.select_set(x is o)
    while o.data.uv_layers: o.data.uv_layers.remove(o.data.uv_layers[0])
    o.data.uv_layers.new(name='UVMap')
    import numpy as np
    bpy.context.scene.tool_settings.mesh_select_mode = (False, False, True)
    for ids in groups.values():
        sel = np.zeros(len(o.data.polygons), bool); sel[ids] = True
        o.data.polygons.foreach_set('select', sel); o.data.update()
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.uv.smart_project(angle_limit=math.radians(62), island_margin=0, area_weight=0, correct_aspect=False, scale_to_bounds=False)
        bpy.ops.object.mode_set(mode='OBJECT')
        even_scale(o.data, np.array(ids))
    bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.pack_islands(margin_method='FRACTION', margin=margin_px/res, rotate=True, rotate_method='CARDINAL', shape_method='AABB')
    bpy.ops.object.mode_set(mode='OBJECT')
