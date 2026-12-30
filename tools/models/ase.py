# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes .ase models the way Doom 3 reads them. Some of the game's models have this format, and the maps name the file with its ending."""
import numpy as np

def write(path, surfaces, colours=None):
    """same input as lwo.write: (material, positions, normals, uv with v pointing up, triangles counter-clockwise from outside)"""
    mats = list(dict.fromkeys(s[0] for s in surfaces)); o = ['*3DSMAX_ASCIIEXPORT\t200\n*COMMENT "D3R models"\n*MATERIAL_LIST {\n\t*MATERIAL_COUNT %d\n' % len(mats)]
    for i, m in enumerate(mats): o.append('\t*MATERIAL %d {\n\t\t*MATERIAL_NAME "%s"\n\t\t*MAP_DIFFUSE {\n\t\t\t*BITMAP "//base/%s"\n\t\t}\n\t}\n' % (i, m, m))
    o.append('}\n')
    for k, (m, P, N, U, T) in enumerate(surfaces):
        T = np.asarray(T); L = T.tolist(); n, f = len(P), len(T); F = np.cross(P[T[:, 1]]-P[T[:, 0]], P[T[:, 2]]-P[T[:, 0]]); F = F/np.maximum(np.linalg.norm(F, axis=1, keepdims=True), 1e-9)
        name = 'part%d' % k; ns = ['%.4f\t%.4f\t%.4f' % tuple(x) for x in np.asarray(N, 'f8').tolist()]
        # the engine turns normals with the node's matrix, so the rows must be there
        o.append('*GEOMOBJECT {\n\t*NODE_NAME "%s"\n\t*NODE_TM {\n\t\t*NODE_NAME "%s"\n\t\t*TM_ROW0 1.0 0.0 0.0\n\t\t*TM_ROW1 0.0 1.0 0.0\n\t\t*TM_ROW2 0.0 0.0 1.0\n\t\t*TM_ROW3 0.0 0.0 0.0\n\t}\n\t*MESH {\n\t\t*TIMEVALUE 0\n\t\t*MESH_NUMVERTEX %d\n\t\t*MESH_NUMFACES %d\n\t\t*MESH_VERTEX_LIST {\n' % (name, name, n, f))
        o += ['\t\t\t*MESH_VERTEX %d\t%.4f\t%.4f\t%.4f\n' % (i, *p) for i, p in enumerate(np.asarray(P, 'f8').tolist())]; o.append('\t\t}\n\t\t*MESH_FACE_LIST {\n')
        o += ['\t\t\t*MESH_FACE %d: A: %d B: %d C: %d AB: 1 BC: 1 CA: 1 *MESH_SMOOTHING 1 *MESH_MTLID 0\n' % (i, a, b, c) for i, (a, b, c) in enumerate(L)]; o.append('\t\t}\n\t\t*MESH_NUMTVERTEX %d\n\t\t*MESH_TVERTLIST {\n' % n)
        o += ['\t\t\t*MESH_TVERT %d\t%.5f\t%.5f\t0.0\n' % (i, *u) for i, u in enumerate(np.asarray(U, 'f8').tolist())]; o.append('\t\t}\n\t\t*MESH_NUMTVFACES %d\n\t\t*MESH_TFACELIST {\n' % f)
        o += ['\t\t\t*MESH_TFACE %d\t%d\t%d\t%d\n' % (i, *t) for i, t in enumerate(L)]; o.append('\t\t}\n')
        if colours:
            o.append('\t\t*MESH_NUMCVERTEX %d\n\t\t*MESH_CVERTLIST {\n' % n); o += ['\t\t\t*MESH_VERTCOL %d\t%.4f\t%.4f\t%.4f\n' % (i, *c[:3]) for i, c in enumerate(np.asarray(colours[k], 'f8').tolist())]
            o.append('\t\t}\n\t\t*MESH_NUMCVFACES %d\n\t\t*MESH_CFACELIST {\n' % f); o += ['\t\t\t*MESH_CFACE %d\t%d\t%d\t%d\n' % (i, *t) for i, t in enumerate(L)]; o.append('\t\t}\n')
        o.append('\t\t*MESH_NORMALS {\n')
        for i, t in enumerate(L): o.append('\t\t\t*MESH_FACENORMAL %d\t%.4f\t%.4f\t%.4f\n' % (i, *F[i])+''.join('\t\t\t\t*MESH_VERTEXNORMAL %d\t%s\n' % (v, ns[v]) for v in t))
        o.append('\t\t}\n\t}\n\t*MATERIAL_REF %d\n}\n' % mats.index(m))
    open(path, 'w', newline='\n').write(''.join(o))

def parts(text):
    """what write() was given, read back from a file it wrote"""
    import re
    mats = re.findall(r'\*MATERIAL_NAME "([^"]+)"', text); out = []
    num = lambda key, g: np.array([x.split()[1:] for x in re.findall(r'\*'+key+r' (\d+\t[^\n]+)', g)], 'f8')
    for g in text.split('*GEOMOBJECT {')[1:]:
        P, U, T = num('MESH_VERTEX', g), num('MESH_TVERT', g)[:, :2], num('MESH_TFACE', g).astype(int); N = np.zeros_like(P)
        for x in re.findall(r'\*MESH_VERTEXNORMAL ([^\n]+)', g): v = x.split(); N[int(v[0])] = [float(c) for c in v[1:]]
        out.append((mats[int(re.search(r'\*MATERIAL_REF (\d+)', g)[1])], P, N, U, T))
    return out
