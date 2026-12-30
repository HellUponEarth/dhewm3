# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes real hair for a head out of layers of strips, see neo/renderer/Hair.h.

	hair.py HEAD.md5mesh SKIN_TEXTURE NAME OUTPUT_FOLDER

The hair grows where it is painted on the skin, so the character stays the same person. It is fitted to the player's own head
model and texture: run it on a machine with the game, and never commit or publish what it writes.
Styles for each head are in STYLES. A strip goes with the skin at its root, so eyebrows and beards follow the face.
"""
import os, sys
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'monster'))
from md5 import Mesh
import strands

unit = lambda v: v/np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)

# where: rectangle in the skin texture (u0 v0 u1 v1). dark: painted hair is darker than this. apart: distance of the roots.
# length, width, lift: units (inches). comb: direction at a point of the head, before it is laid on the skin.
def combed_back(p):
    """back at the temples, down at the back of the head and before the ears"""
    back = np.clip((4.5-p[:, 0:1])/5.0, 0, 1); front = np.clip((p[:, 0:1]-3.3)/1.6, 0, 1)*np.clip((14.2-p[:, 2:3])/2.6, 0, 1)
    return np.concatenate([-1.0+0.75*back+0.85*front, 0*back, -0.55-0.9*back-0.4*front], 1)
def brow(p):
    side = np.sign(p[:, 1:2]); out = np.clip((np.abs(p[:, 1:2])-0.5)/2.0, 0, 1)
    return np.concatenate([-0.5*out, side, 0.75-1.1*out], 1)
def beard(p):
    side = np.sign(p[:, 1:2]); upper = np.clip((p[:, 2:3]-7.9)/0.5, 0, 1)
    return np.concatenate([0.25+0*upper, side*(0.15+0.9*upper), -1+0.2*upper], 1)

STYLES = {'swann': dict(skin='swann_hd', ear=(0.475, 0.31, 0.635, 0.52), mouth=(0.0, 0.64, 0.14, 0.735), parts=[
    dict(name='swann', color=(0.20, 0.145, 0.115), where=(0.33, 0.12, 1.0, 0.60), dark=0.46, apart=0.165, length=(0.8, 1.35), width=0.30, lift=(0.03, 0.17), steps=4, comb=combed_back, tiles='dense', messy=0.09),
    dict(name='swann_beard', color=(0.19, 0.155, 0.13), where=(0.0, 0.575, 0.26, 0.90), dark=0.40, apart=0.08, length=(0.32, 0.52), width=0.14, lift=(0.03, 0.09), steps=2, comb=beard, tiles='coarse', messy=0.22),
    dict(name='swann_brows', color=(0.26, 0.195, 0.15), where=(0.05, 0.29, 0.26, 0.355), dark=0.38, apart=0.055, length=(0.24, 0.38), width=0.055, lift=(0.03, 0.06), steps=3, comb=brow, tiles='coarse', messy=0.12)])}

class Skin:
    """the surface the hair lies on"""
    def __init__(self, mesh, surf, texture, ear, mouth):
        self.P = mesh.skin(surf); self.UV = surf['vert'][:, :2]; self.T = surf['tri']; self.W = mesh.dense_weights(surf); self.image = np.asarray(texture.convert('RGB'), 'f4')/255
        a, b, c = (self.P[self.T[:, i]] for i in range(3)); face = np.cross(c-a, b-a)		# front faces are clockwise
        # one normal for all vertexes at the same place, or the hair would part at the seams of the texture
        _, same = np.unique(np.round(self.P, 3), axis=0, return_inverse=True); same = same.ravel(); N = np.zeros((same.max()+1, 3))
        for i in range(3): np.add.at(N, same[self.T[:, i]], face)
        self.N = unit(N[same]); self.area = np.linalg.norm(face, axis=1)/2
        inside = lambda r: (self.UV >= r[:2]).all(1) & (self.UV <= r[2:]).all(1); self.ear = inside(ear)
        self.hidden = lambda uv: np.any([(uv >= r[:2]).all(1) & (uv <= r[2:]).all(1) for r in (ear, mouth)], 0)

    def dark(self, uv):
        h, w = self.image.shape[:2]; x = np.clip((uv[:, 0]*w).astype(int), 0, w-1); y = np.clip((uv[:, 1]*h).astype(int), 0, h-1)
        return self.image[y, x].mean(1)

    def roots(self, part, rng):
        """points on the painted hair, no two nearer than apart; near its edge they are marked"""
        pick = rng.choice(len(self.T), 120000, p=self.area/self.area.sum()); r = rng.random((len(pick), 2)); r = np.where(r.sum(1, keepdims=True) > 1, 1-r, r)
        bary = np.concatenate([1-r.sum(1, keepdims=True), r], 1); mix = lambda a: (a[self.T[pick]]*bary[..., None]).sum(1); uv = mix(self.UV); u0, v0, u1, v1 = part['where']
        ok = (uv[:, 0] >= u0) & (uv[:, 0] <= u1) & (uv[:, 1] >= v0) & (uv[:, 1] <= v1) & (self.dark(uv) < part['dark']) & ~self.hidden(uv)
        P, N, W = mix(self.P)[ok], unit(mix(self.N)[ok]), mix(self.W)[ok]; kept = []
        for i in range(len(P)):
            if not kept or ((P[kept]-P[i])**2).sum(1).min() > part['apart']**2: kept.append(i)
        uv = uv[ok][kept]; around = np.stack([np.cos(np.arange(8)*np.pi/4), np.sin(np.arange(8)*np.pi/4)], 1)*0.028
        edge = np.mean([self.dark(np.abs(uv+a)) > part['dark'] for a in around], 0)
        return P[kept], N[kept], W[kept], edge

    def lay(self, P):
        """the nearest points on the skin without the ears, and the normals there"""
        use = np.nonzero(~self.ear)[0]; S, N = self.P[use], self.N[use]; out, normal = np.empty_like(P), np.empty_like(P)
        for i in range(0, len(P), 256):
            q = P[i:i+256]; d = ((q[:, None]-S[None])**2).sum(-1); k = np.argpartition(d, 6, 1)[:, :6]; w = 1/(np.take_along_axis(d, k, 1)+1e-3); w /= w.sum(1, keepdims=True)
            n = unit((N[k]*w[..., None]).sum(1)); normal[i:i+256] = n
            out[i:i+256] = q-n*(((q[:, None]-S[k])*N[k]).sum(-1)*w).sum(1, keepdims=True)
        return out, normal

    def on_ear(self, P):
        S = self.P[self.ear]
        return np.array([((S-p)**2).sum(1).min() if len(S) else 9.0 for p in P]) < 0.12**2

def lay_strips(skin, part, root, normal, length, high, turn, tilt):
    """the middles and sideways directions of the strips (strip, step, xyz), and which of them touch an ear"""
    steps = part['steps']; lines, sides, p, n = [], [], root, normal; touches = np.zeros(len(root), bool)
    for k in range(steps+1):
        d = part['comb'](p); d = unit(d-n*(d*n).sum(1, keepdims=True)); side = np.cross(n, d); angle = turn[k][:, None]
        d, side = d*np.cos(angle)+side*np.sin(angle), side*np.cos(angle)-d*np.sin(angle)
        sink = np.minimum(0.04, 0.4*high); lift = (high+sink)*(1-(1-k/steps)**2.2)-sink; lines.append(p+n*lift[:, None]); sides.append(unit(side+n*tilt))
        p, n = skin.lay(p+d*(length/steps)[:, None]); touches |= skin.on_ear(p)
    return np.array(lines).transpose(1, 0, 2), np.array(sides).transpose(1, 0, 2), touches

def grow(skin, part, rng):
    """positions, uv, triangles, weights of the strips"""
    root, normal, weights, edge = skin.roots(part, rng); n, steps = len(root), part['steps']
    length = rng.uniform(*part['length'], n)*(1-0.35*edge); high = rng.uniform(*part['lift'], n)*(1-0.6*edge); turn = rng.normal(0, part['messy'], n)
    leans = np.cumsum(np.concatenate([np.zeros((1, n)), rng.normal(0, part['messy']*0.4, (steps, n))]), 0); tilt = rng.normal(0, 0.06, n)[:, None]
    # a strip that would grow onto the ear is made shorter
    for _ in range(4):
        lines, sides, touches = lay_strips(skin, part, root, normal, length, high, turn+leans, tilt)
        if not touches.any(): break
        length = np.where(touches, length*0.7, length)
    tiles = {'dense': strands.DENSE, 'coarse': strands.COARSE}[part['tiles']]; tile = rng.choice(list(tiles), n)
    tile = np.where((edge > 0.3) & (part['tiles'] == 'dense'), rng.choice(list(strands.WISPY), n), tile)
    flip = rng.random(n) < 0.5; width = np.minimum(part['width']*rng.uniform(0.75, 1.2, n)*(1-0.45*edge), 0.5*length); s = np.arange(steps+1)/steps
    half = 0.5*width[:, None]*(1-0.25*s[None]); P = np.stack([lines-sides*half[..., None], lines+sides*half[..., None]], 2)
    left, top, wide, tall = strands.place(tile).T; u = left[:, None]+wide[:, None]*np.stack([np.where(flip, 0.98, 0.02), np.where(flip, 0.02, 0.98)], 1)
    UV = np.empty(P.shape[:3]+(2,)); UV[..., 0] = u[:, None]; UV[..., 1] = (top[:, None]+tall[:, None]*(0.01+0.98*s))[..., None]
    a = (np.arange(n)[:, None]*(steps+1)+np.arange(steps)[None]).ravel()*2; T = np.concatenate([np.stack([a, a+1, a+2], 1), np.stack([a+1, a+3, a+2], 1)])
    P, UV = P.reshape(-1, 3), UV.reshape(-1, 2); face = np.cross(P[T[:, 2]]-P[T[:, 0]], P[T[:, 1]]-P[T[:, 0]]); strip = T[:, 0]//(2*(steps+1))
    wrong = (face*normal[strip]).sum(1).sum() < 0
    return P, UV, T[:, ::-1] if wrong else T, np.repeat(weights, 2*(steps+1), 0), n

MATERIAL = '''%s
{
	hair
	noDisplacement
	noselfShadow
	nonsolid
	surftype15
	pbrMap	models/hair/strands_orm.tga
	{
		blend	diffusemap
		map		models/hair/strands_d.tga
		color	%.3f, %.3f, %.3f, 1
		alphaTest	0.35
	}
	bumpmap	_flat
}
'''

def main(head, texture, name, folder):
    style = STYLES[name]; mesh = Mesh(head); surf = next(s for s in mesh.surfs if s['shader'].lower().endswith(style['skin'])); skin = Skin(mesh, surf, Image.open(texture), style['ear'], style['mouth'])
    rng = np.random.default_rng(len(name)); made, materials = {}, {}
    for part in style['parts']:
        P, UV, T, W, n = grow(skin, part, rng); shader = 'models/hair/'+part['name']; print('%-14s %4d strips %5d triangles' % (part['name'], n, len(T)))
        materials[shader] = part['color']
        made.setdefault(shader, []).append((P, UV, T, W))
    surfs, used = [], np.zeros(len(mesh.names), bool)
    for shader, L in made.items():
        at = np.cumsum([0]+[len(l[0]) for l in L]); P, UV, W = (np.concatenate([l[i] for l in L]) for i in (0, 1, 3)); T = np.concatenate([l[2]+o for l, o in zip(L, at)])
        # four joints for a vertex are enough
        W = np.where(W >= np.sort(W, 1)[:, -4:-3], W, 0); W[W < 0.02] = 0; W /= W.sum(1, keepdims=True); used |= W.any(0); surfs.append([shader, P, UV, T, W])
    # only the joints it hangs on, and those above them
    for i in range(len(used)-1, -1, -1):
        if used[i] and mesh.parents[i] >= 0: used[mesh.parents[i]] = True
    keep = np.nonzero(used)[0]; new = {int(o): i for i, o in enumerate(keep)}; new[-1] = -1
    mesh.names = [mesh.names[i] for i in keep]; mesh.parents = [new[mesh.parents[i]] for i in keep]; mesh.pos, mesh.quat = mesh.pos[keep], mesh.quat[keep]
    for s in surfs: s[4] = s[4][:, keep]
    os.makedirs(folder+'/materials', exist_ok=True); os.makedirs(folder+'/models/hair', exist_ok=True)
    mesh.write(folder+'/%s_hair.md5mesh' % name, surfs, 'tools/models/hair/hair.py %s' % name)
    with open(folder+'/materials/hair_%s.mtr' % name, 'w') as f: f.write('\n'.join(MATERIAL % (k, *c) for k, c in materials.items()))
    strands.save(folder+'/models/hair')

if __name__ == '__main__': main(*sys.argv[1:])
