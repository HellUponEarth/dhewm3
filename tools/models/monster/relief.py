# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Rebuilds the shape that id sculpted for a monster from its normal map, as real geometry on the original skeleton.

A Doom 3 normal map holds the surface directions of a sculpt of several hundred thousand polygons, stored relative to the
coarse game mesh. This decodes them exactly as the engine does, and finds the surface that has these directions and stays
near the game mesh (a screened Poisson problem on the mesh itself, so texture seams do not matter).
"""
import numpy as np
from scipy.spatial import cKDTree
from scipy import sparse
import scipy.sparse.csgraph
from scipy.ndimage import gaussian_filter, map_coordinates
from scipy.sparse.linalg import splu

unit = lambda v: v/np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)

def dominant_frames(P, UV, T):
    """tangent, bitangent, normal per vertex like idSIMD_Generic::DeriveUnsmoothedTangents (materials with unsmoothedTangents)"""
    best = np.full(len(P), -1.); F = np.zeros((len(P), 3, 3)); F[:] = np.eye(3)
    a, b, c = (P[T[:, k]] for k in range(3)); n = np.cross(c-a, b-a); area = np.linalg.norm(n, axis=1); n = unit(n)
    ua, ub, uc = (UV[T[:, k]] for k in range(3)); d0, d1, e0, e1 = ub-ua, uc-ua, b-a, c-a
    s = np.where(d0[:, 0]*d1[:, 1]-d0[:, 1]*d1[:, 0] > 0, 1., -1.)[:, None]; t = unit(e0*d1[:, 1:]-e1*d0[:, 1:])*s; bt = s*np.cross(t, n)
    for f in range(len(T)):
        for v in T[f]:
            if area[f] >= best[v]: best[v] = area[f]; F[v] = t[f], bt[f], n[f]
    return F

def smooth_frames(P, UV, T, same):
    """like R_DeriveTangents: averaged normals (shared over texture seams, same = position index), tangents made orthogonal"""
    a, b, c = (P[T[:, k]] for k in range(3)); n = unit(np.cross(c-a, b-a)); ua, ub, uc = (UV[T[:, k]] for k in range(3)); d0, d1, e0, e1 = ub-ua, uc-ua, b-a, c-a
    s = np.where(d0[:, 0]*d1[:, 1]-d0[:, 1]*d1[:, 0] > 0, 1., -1.)[:, None]; t = unit(e0*d1[:, 1:]-e1*d0[:, 1:])*s; bt = unit(e1*d0[:, :1]-e0*d1[:, :1])*s
    N = np.zeros((same.max()+1, 3)); A, B = np.zeros_like(P), np.zeros_like(P)
    for k in range(3): np.add.at(N, same[T[:, k]], n); np.add.at(A, T[:, k], t); np.add.at(B, T[:, k], bt)
    N = unit(N)[same]; return np.stack([unit(A-N*(A*N).sum(1, keepdims=True)), unit(B-N*(B*N).sum(1, keepdims=True)), N], 1)

def weld(P, tol=1e-3):
    _, first, inv = np.unique(np.round(P/tol).astype('i8'), axis=0, return_index=True, return_inverse=True); return first, inv.ravel()

def subdivide(T, n):
    """every triangle into n x n; returns corner triangle, barycentric coordinates per new vertex (merged along edges) and triangles"""
    key, B, tri, out = {}, [], [], []
    for f, t in enumerate(T.tolist()):
        idx = {}
        for i in range(n+1):
            for j in range(n+1-i):
                k = n-i-j; w = tuple(sorted((v, x) for v, x in zip(t, (k, i, j)) if x))
                if w not in key: key[w] = len(B); B.append((k/n, i/n, j/n)); tri.append(f)
                idx[i, j] = key[w]
        for i in range(n):
            for j in range(n-i):
                out.append((idx[i, j], idx[i+1, j], idx[i, j+1]))
                if i+j < n-1: out.append((idx[i+1, j], idx[i+1, j+1], idx[i, j+1]))
    return np.array(tri), np.array(B), np.array(out)

def sample(img, uv, order=1):
    h, w = img.shape[:2]; xy = np.stack([uv[:, 1]*h-.5, uv[:, 0]*w-.5]); return np.stack([map_coordinates(img[..., k], xy, order=order, mode='wrap') for k in range(img.shape[2])], 1)

def decode(rgb):
    n = rgb.astype('f8')/127.5-1; bad = (np.linalg.norm(n, axis=-1) < .6) | (n[..., 2] < 0); n[bad] = 0, 0, 1; return unit(n)

def rebuild(P, UV, T, normal, frames, n=8, reach=10., strength=1., blur=.6, passes=2, slope=3.):
    """returns new positions, their coarse triangle and barycentric coordinates, uv, triangles, target normals per triangle.
    reach: size in units above which the shape follows the coarse mesh; slope: steepest relief"""
    tri, B, F = subdivide(T, n); lerp = lambda a: np.einsum('ij,ijk->ik', B, a[T[tri]].reshape(len(B), 3, -1))
    X0, U = lerp(P), lerp(UV); first, W = weld(X0); FW = W[F]; keep = (FW[:, 0] != FW[:, 1]) & (FW[:, 1] != FW[:, 2]) & (FW[:, 0] != FW[:, 2])
    F, FW = F[keep], FW[keep]; img = np.stack([gaussian_filter(normal[..., k], blur, mode='wrap') for k in range(3)], -1)
    # direction of the sculpt per small triangle, averaged over four points
    fr = lerp(frames.reshape(-1, 9)).reshape(-1, 3, 3); D = 0
    for w in ((1/3,)*3, (.6, .2, .2), (.2, .6, .2), (.2, .2, .6)):
        m = unit(sample(img, sum(U[F[:, k]]*w[k] for k in range(3)))); f = unit(sum(fr[F[:, k]]*w[k] for k in range(3))); D = D+unit(np.einsum('ij,ijk->ik', m, f))
    D = unit(D); Pw = X0[first]
    def geometry(X):
        a, b, c = (X[FW[:, k]] for k in range(3)); nn = np.cross(c-a, b-a); return nn, np.linalg.norm(nn, axis=1)/2
    nn, A = geometry(Pw); Nv = np.zeros_like(Pw)
    for k in range(3): np.add.at(Nv, FW[:, k], unit(nn))
    # displacement direction: the coarse mesh's rounded normal
    Nv = unit(Nv); size = len(Pw); E = np.stack([Pw[FW[:, (k+2) % 3]]-Pw[FW[:, (k+1) % 3]] for k in range(3)], 1)   # edge opposite of each corner
    cot = np.stack([-(E[:, (k+1) % 3]*E[:, (k+2) % 3]).sum(1)/np.maximum(2*A, 1e-4)/2 for k in range(3)], 1); cot = np.clip(cot, .02, 8)
    I, J, V = [], [], []
    for k in range(3):
        i, j, c = FW[:, (k+1) % 3], FW[:, (k+2) % 3], cot[:, k]; I += [i, j, i, j]; J += [i, j, j, i]; V += [c, c, -c, -c]
    L = sparse.csc_matrix((np.concatenate(V), (np.concatenate(I), np.concatenate(J))), (size, size)); M = np.zeros(size)
    for k in range(3): np.add.at(M, FW[:, k], A/3)
    # open edges (neck, eye sockets, where another surface or model joins) stay where they are
    e = np.sort(np.concatenate([FW[:, [0, 1]], FW[:, [1, 2]], FW[:, [2, 0]]]), axis=1); u, cnt = np.unique(e, axis=0, return_counts=True); rim = np.unique(u[cnt == 1]); K = M/reach**2; K[rim] = 1e4
    lu = splu(L+sparse.diags(K).tocsc()); X = Pw.copy(); S = unit(sum(Nv[FW[:, k]] for k in range(3)))
    for _ in range(passes):
        dn = (D*S).sum(1); d = unit(D+S*np.maximum(0, 1/np.sqrt(1+slope*slope)-dn)[:, None]); rhs = K[:, None]*Pw
        for k in range(3):   # edge i -> j sheared along S until it lies in the sculpt's surface
            i, j = FW[:, (k+1) % 3], FW[:, (k+2) % 3]; e = Pw[j]-Pw[i]; e = e-S*(((d*e).sum(1)/np.maximum((d*S).sum(1), .2))*strength)[:, None]; g = cot[:, k:k+1]*e
            np.add.at(rhs, j, g); np.add.at(rhs, i, -g)
        X = lu.solve(rhs); Nv = np.zeros_like(X); nn, _ = geometry(X)
        for k in range(3): np.add.at(Nv, FW[:, k], unit(nn))
    return X[W], tri, B, U, F, D

def nearest(X, P, T, spacing=.3, near=6):
    """closest point of a triangle mesh (P, T) for every X"""
    a, b, c = (P[T[:, k]] for k in range(3)); e = np.max([np.linalg.norm(b-a, axis=1), np.linalg.norm(c-b, axis=1), np.linalg.norm(a-c, axis=1)], 0); pts, own = [], []
    for f, m in enumerate(np.clip(np.ceil(e/spacing), 1, 40).astype(int)):
        i, j = np.meshgrid(np.arange(m+1), np.arange(m+1)); k = i+j <= m; u, v = i[k]/m, j[k]/m; pts.append(a[f]+u[:, None]*(b[f]-a[f])+v[:, None]*(c[f]-a[f])); own.append(np.full(len(u), f))
    own = np.concatenate(own); ids = own[cKDTree(np.concatenate(pts)).query(X, k=near)[1]]; best = np.full(len(X), np.inf); out = np.zeros_like(X)
    for col in range(near):
        t = ids[:, col]; A, u, v = a[t], b[t]-a[t], c[t]-a[t]; w = X-A; uu, uv, vv, wu, wv = (u*u).sum(1), (u*v).sum(1), (v*v).sum(1), (w*u).sum(1), (w*v).sum(1); d = np.maximum(uu*vv-uv*uv, 1e-9)
        s, r = (vv*wu-uv*wv)/d, (uu*wv-uv*wu)/d; tries = [np.where(((s >= 0) & (r >= 0) & (s+r <= 1))[:, None], A+s[:, None]*u+r[:, None]*v, np.inf)]
        for o, q in ((A, u), (A, v), (A+u, v-u)): tries.append(o+np.clip(((X-o)*q).sum(1)/np.maximum((q*q).sum(1), 1e-9), 0, 1)[:, None]*q)
        for q in tries: g = np.linalg.norm(X-q, axis=1); k = g < best; best[k] = g[k]; out[k] = q[k]
    return out, best

def soften(X, X0, most):
    """limits how far the relief goes. A painted mouth or eye socket has steep walls in the normal map, which would add up to a
    deep pit; what the shape no longer holds stays in the normal map."""
    d = X-X0; m = np.linalg.norm(d, axis=1); return X0+d*(most/(most**4+m**4)**.25)[:, None]

def room(P, T, share=.3):
    """how far a surface may move at each vertex of the game mesh: small triangles mark small features, such as lips and fingers"""
    same = weld(P)[1]; e = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]); g = np.linalg.norm(P[e[:, 0]]-P[e[:, 1]], axis=1); size = same.max()+1
    total, count = (sum(np.bincount(same[e[:, k]], w, size) for k in (0, 1)) for w in (g, np.ones(len(g)))); return (share*total/np.maximum(count, 1))[same]

def keep_layers(X, X0, others, toward=.4, any_way=4.):
    """keeps a surface on its side of the model's other surfaces, such as the wounds and bones that lie just under the skin.
    Each surface may use up less than half of the gap, so two rebuilt ones cannot cross either; where two surfaces already
    touch or cross in the original, both stay where they are."""
    q, gap = nearest(X0, *others); d = X-X0; u = (q-X0)/np.maximum(gap, 1e-6)[:, None]; along = (d*u).sum(1); d = d-u*np.maximum(0, along-toward*gap)[:, None]
    return X0+d*np.minimum(1, any_way*gap/np.maximum(np.linalg.norm(d, axis=1), 1e-9))[:, None]

def reduce(X, U, F, count, normals=1.5, seams=4.):
    """fewer triangles where the surface is flat; the result uses a subset of the vertexes, so uv and weights stay exact"""
    import ctypes as c_, meshoptimizer._loader as loader; lib = loader.lib; f32, u32, st, p_ = c_.c_float, c_.c_uint, c_.c_size_t, c_.c_void_p
    call = lib.meshopt_simplifyWithAttributes; call.restype = st; call.argtypes = [p_, p_, st, p_, st, st, p_, st, p_, st, p_, st, f32, u32, p_]   # the wrapper of the package leaves them undeclared
    first, same = weld(X, 1e-4); a, b, c = (X[F[:, k]] for k in range(3)); n = unit(np.cross(c-a, b-a)); N = np.zeros((len(first), 3))
    for k in range(3): np.add.at(N, same[F[:, k]], n)
    N = unit(N)[same]; size = np.ptp(X, 0).max(); out = np.zeros(F.size, 'u4')
    ix, p, at, w = F[:, ::-1].ravel().astype('u4'), X.astype('f4', order='C'), np.concatenate([N, U], 1).astype('f4', order='C'), np.array([normals/size]*3+[seams/size]*2, 'f4')
    used = call(out.ctypes.data, ix.ctypes.data, len(ix), p.ctypes.data, len(p), 12, at.ctypes.data, 20, w.ctypes.data, 5, None, count*3, 1., 0, None)
    T = out[:used].reshape(-1, 3)[:, ::-1].astype(int); ids, inv = np.unique(T, return_inverse=True); return ids, inv.reshape(-1, 3)

def raster(UV, T, res):
    """texels covered by each triangle: triangle, row, column (unwrapped), barycentric coordinates"""
    tri, rc, bc = [], [], []; Q = UV*res-.5
    for f, t in enumerate(T):
        p = Q[t]; lo, hi = np.floor(p.min(0)).astype(int), np.ceil(p.max(0)).astype(int); d = (p[1, 0]-p[0, 0])*(p[2, 1]-p[0, 1])-(p[1, 1]-p[0, 1])*(p[2, 0]-p[0, 0])
        if abs(d) < 1e-9: continue
        x, y = np.meshgrid(np.arange(lo[0], hi[0]+1), np.arange(lo[1], hi[1]+1)); q = np.stack([x.ravel(), y.ravel()], 1)
        w1 = ((q[:, 0]-p[0, 0])*(p[2, 1]-p[0, 1])-(q[:, 1]-p[0, 1])*(p[2, 0]-p[0, 0]))/d; w2 = ((p[1, 0]-p[0, 0])*(q[:, 1]-p[0, 1])-(p[1, 1]-p[0, 1])*(q[:, 0]-p[0, 0]))/d
        k = (w1 >= -1e-6) & (w2 >= -1e-6) & (w1+w2 <= 1+1e-6)
        if k.any(): tri.append(np.full(k.sum(), f)); rc.append(q[k][:, ::-1]); bc.append(np.stack([1-w1-w2, w1, w2], 1)[k])
    return np.concatenate(tri), np.concatenate(rc), np.concatenate(bc)

def rebake(coarse, frames, normal, new, res, every=None):
    """the part of the sculpt's normals that the new mesh does not hold, as a map for the new mesh (green down).
    coarse, new: (P, UV, T); new also with the index of the coarse triangle each new vertex came from.
    every: all triangles of the new mesh, when new holds only one of its many copies."""
    from scipy.ndimage import distance_transform_edt
    P, UV, T = coarse; X, U, F = new; first, same = weld(X, 1e-4); fr = smooth_frames(X, U, F if every is None else every, same)
    ct, crc, cb = raster(UV, T, res); key = (crc[:, 0] % res)*res+crc[:, 1] % res; order = np.argsort(key, kind='stable'); key, ct, cb = key[order], ct[order], cb[order]
    CP = np.einsum('ij,ijk->ik', cb, P[T[ct]]); CF = np.einsum('ij,ijkl->ikl', cb, frames[T[ct]])
    img = unit(np.stack([map_coordinates(normal[..., k], np.meshgrid((np.arange(res)+.5)*normal.shape[0]/res-.5, (np.arange(res)+.5)*normal.shape[1]/res-.5, indexing='ij'), order=3, mode='wrap') for k in range(3)], -1)).reshape(-1, 3)
    nt, nrc, nb = raster(U, F, res); k2 = (nrc[:, 0] % res)*res+nrc[:, 1] % res; Q = np.einsum('ij,ijk->ik', nb, X[F[nt]]); lo, hi = np.searchsorted(key, k2), np.searchsorted(key, k2, 'right')
    best = np.full(len(k2), np.inf); pick = np.full(len(k2), -1)   # mirrored halves share texels: take the half that lies nearest in space
    for layer in range(int((hi-lo).max())):
        i = lo+layer; ok = i < hi; d = np.full(len(k2), np.inf); d[ok] = np.linalg.norm(CP[i[ok]]-Q[ok], axis=1); better = d < best; best[better] = d[better]; pick[better] = i[better]
    ok = pick >= 0; world = unit(np.einsum('ij,ijk->ik', img[k2[ok]], CF[pick[ok]])); f = np.einsum('ij,ijkl->ikl', nb[ok], fr[F[nt[ok]]]); f = f/np.maximum(np.linalg.norm(f, axis=2, keepdims=True), 1e-9)
    local = np.linalg.solve(np.swapaxes(f, 1, 2)+np.eye(3)*1e-6, world[..., None])[..., 0]; acc, cnt, pos = np.zeros((res*res, 3)), np.zeros(res*res), np.zeros((res*res, 3))
    np.add.at(acc, k2[ok], unit(local)); np.add.at(cnt, k2[ok], 1); pos[k2[ok]] = Q[ok]
    out = np.where(cnt[:, None] > 0, acc, (0, 0, 1.)); out[:, 2] = np.maximum(out[:, 2], .15); out = unit(out).reshape(res, res, 3); mask = (cnt > 0).reshape(res, res)
    near = distance_transform_edt(~mask, return_distances=False, return_indices=True); return out[near[0], near[1]], mask, pos.reshape(res, res, 3)[near[0], near[1]]
