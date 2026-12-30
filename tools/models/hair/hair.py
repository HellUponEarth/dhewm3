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
EAR = (3.5, 11.1)		# the combs are written for a head with its ears here (x, z)

# where: the painted hair in the skin texture, a rectangle (u0 v0 u1 v1), an outline ((u v), ...) or a brow line made by arch.
# dark: painted hair is darker than this; without it all of the outline is hair (light hair is not darker than the skin).
# apart: distance of the roots. tiles: see strands.py. fringe: only the edge of the hair, fine strips that hide where the wide ones begin.
# length, width, lift: units (inches). comb: direction at a point of the head, before it is laid on the skin.
def combed_back(p):
    """back at the temples, down at the back of the head and before the ears"""
    back = np.clip((4.5-p[:, 0:1])/5.0, 0, 1); front = np.clip((p[:, 0:1]-3.3)/1.6, 0, 1)*np.clip((14.2-p[:, 2:3])/2.6, 0, 1)
    return np.concatenate([-1.0+0.75*back+0.85*front, 0*back, -0.55-0.9*back-0.4*front], 1)
def slicked(p):
    """up and back from the forehead, down at the back of the head and before the ears"""
    back = np.clip((4.5-p[:, 0:1])/5.0, 0, 1); front = np.clip((p[:, 0:1]-5.0)/1.5, 0, 1); before = np.clip((p[:, 0:1]-3.0)/1.6, 0, 1)*np.clip((13.4-p[:, 2:3])/2.4, 0, 1)
    return np.concatenate([-1.0+0.75*back+0.8*before, 0*back, 0.6*front*(1-before)-0.2-0.95*back-0.8*before], 1)
def cropped(p):
    """forward on top, down at the sides and the back"""
    top = np.clip((p[:, 2:3]-13.2)/1.6, 0, 1); return np.concatenate([top, 0*top, -1+0.6*top], 1)
def brow(p):
    side = np.sign(p[:, 1:2]); out = np.clip((np.abs(p[:, 1:2])-0.5)/2.0, 0, 1)
    return np.concatenate([-0.5*out, side, 0.75-1.1*out], 1)
def beard(p):
    side = np.sign(p[:, 1:2]); upper = np.clip((p[:, 2:3]-7.9)/0.5, 0, 1)
    return np.concatenate([0.25+0*upper, side*(0.15+0.9*upper), -1+0.2*upper], 1)

def arch(*line, half=0.013):
    """the outline of a brow along a line, thinner at its outer end"""
    L = np.array(line); h = half*np.linspace(1.1, 0.5, len(L))[:, None]*[0, 1]; return np.concatenate([L-h, (L+h)[::-1]])

SCALP = dict(fringed=True, steps=4, tiles='dense', messy=0.10, comb=slicked, apart=0.21, length=(0.9, 1.8), width=0.34, lift=(0.04, 0.24))
CROP = dict(steps=2, tiles='coarse', messy=0.5, comb=cropped, apart=0.125, length=(0.12, 0.24), width=0.17, lift=(0.10, 0.22))
FRINGE = dict(fringe=True, steps=2, tiles='coarse', messy=0.2, comb=slicked, apart=0.06, length=(0.25, 0.6), width=0.09, lift=(0.03, 0.10))
BROWS = dict(steps=3, tiles='coarse', messy=0.12, comb=brow, apart=0.055, length=(0.24, 0.38), width=0.055, lift=(0.03, 0.06))
Z_SCALP = ((0, 0), (0.68, 0), (0.72, 0.12), (0.85, 0.25), (1, 0.35), (1, 0.55), (0.9, 0.48), (0.75, 0.34), (0.6, 0.29), (0.5, 0.32), (0.47, 0.40), (0.42, 0.27), (0.3, 0.18), (0, 0.16))
H2_SCALP = ((0, 0), (1, 0), (1, 0.38), (0.76, 0.37), (0.7, 0.31), (0.6, 0.29), (0.5, 0.37), (0.46, 0.37), (0.42, 0.18), (0.3, 0.15), (0, 0.19))

# looks: other faces a skin of the game gives this head (name: skin material, colour of the hair or None).
# ear: rectangle of the ear in the skin texture. ear_at: where it is on the head (x, z), the combing is measured from there.
STYLES = {'swann': dict(skin='swann_hd', ear=(0.475, 0.31, 0.635, 0.52), mouth=(0.0, 0.64, 0.14, 0.735), parts=[
    dict(name='swann', color=(0.20, 0.145, 0.115), where=(0.33, 0.12, 1.0, 0.60), dark=0.46, apart=0.165, length=(0.8, 1.35), width=0.30, lift=(0.03, 0.17), steps=4, comb=combed_back, tiles='dense', messy=0.09),
    dict(name='swann_beard', color=(0.19, 0.155, 0.13), where=(0.0, 0.575, 0.26, 0.90), dark=0.40, apart=0.08, length=(0.32, 0.52), width=0.14, lift=(0.03, 0.09), steps=2, comb=beard, tiles='coarse', messy=0.22),
    dict(name='swann_brows', color=(0.26, 0.195, 0.15), where=(0.05, 0.29, 0.26, 0.355), dark=0.38, apart=0.055, length=(0.24, 0.38), width=0.055, lift=(0.03, 0.06), steps=3, comb=brow, tiles='coarse', messy=0.12)]),
'betruger': dict(skin='betruger_hd', ear=(0.55, 0.36, 0.70, 0.54), ear_at=(3.3, 11.0), mouth=(0.0, 0.64, 0.14, 0.735), parts=[
    dict(SCALP, name='betruger', color=(0.43, 0.42, 0.41), where=((0, 0), (1, 0), (1, 0.57), (0.8, 0.48), (0.74, 0.41), (0.68, 0.33), (0.60, 0.32), (0.53, 0.34), (0.48, 0.38), (0.47, 0.25), (0.45, 0.16), (0.3, 0.145), (0, 0.145))),
    dict(BROWS, name='betruger_brows', color=(0.24, 0.23, 0.23), where=arch((0.08, 0.39), (0.14, 0.355), (0.2, 0.348), (0.29, 0.375)))]),
'campbell': dict(skin='campbell_hd', ear=(0.54, 0.37, 0.68, 0.55), ear_at=(3.4, 10.5), mouth=(0.0, 0.66, 0.14, 0.74), parts=[
    dict(CROP, name='campbell', color=(0.80, 0.77, 0.66), length=(0.16, 0.3), width=0.13, lift=(0.10, 0.24), where=((0, 0), (1, 0), (1, 0.58), (0.72, 0.55), (0.69, 0.45), (0.66, 0.36), (0.56, 0.35), (0.5, 0.29), (0.46, 0.2), (0.44, 0.16), (0, 0.16))),
    dict(BROWS, name='campbell_brows', color=(0.62, 0.55, 0.42), where=arch((0.07, 0.39), (0.14, 0.38), (0.2, 0.385), (0.26, 0.405)))]),
'h1': dict(skin='scihead01_hd', ear=(0.49, 0.345, 0.63, 0.52), ear_at=(2.8, 10.2), mouth=(0.0, 0.60, 0.12, 0.67), parts=[
    dict(SCALP, name='h1', color=(0.27, 0.26, 0.25), fringed=False, comb=combed_back, apart=0.125, length=(0.35, 0.95), width=0.10, messy=0.2, lift=(0.02, 0.16), tiles='wispy', dark=0.55, where=((0.33, 0.22), (0.5, 0.21), (0.68, 0.23), (0.79, 0.32), (0.72, 0.41), (0.63, 0.33), (0.55, 0.33), (0.49, 0.38), (0.43, 0.42), (0.38, 0.33))),
    dict(BROWS, name='h1_brows', color=(0.20, 0.185, 0.175), where=arch((0.07, 0.33), (0.14, 0.31), (0.2, 0.31), (0.25, 0.335)))]),
'h5': dict(skin='head05_hd', ear=(0.54, 0.36, 0.66, 0.56), ear_at=(3.1, 11.0), mouth=(0.0, 0.68, 0.12, 0.82), parts=[
    dict(SCALP, name='h5', color=(0.10, 0.088, 0.08), dark=0.42, where=((0, 0), (1, 0), (1, 0.69), (0.9, 0.67), (0.75, 0.55), (0.67, 0.4), (0.6, 0.34), (0.53, 0.38), (0.49, 0.48), (0.42, 0.48), (0.36, 0.33), (0.3, 0.2), (0, 0.2))),
    dict(BROWS, name='h5_brows', color=(0.15, 0.135, 0.12), where=arch((0.05, 0.385), (0.12, 0.37), (0.18, 0.37), (0.25, 0.39)))]),
'h6': dict(skin='head06_hd', ear=(0.58, 0.39, 0.72, 0.56), ear_at=(2.7, 10.9), mouth=(0.0, 0.66, 0.14, 0.78), parts=[
    dict(CROP, name='h6', color=(0.055, 0.05, 0.048), messy=1.2, width=0.12, length=(0.12, 0.2), lift=(0.03, 0.08), where=((0, 0), (1, 0), (1, 0.42), (0.75, 0.40), (0.68, 0.37), (0.6, 0.36), (0.5, 0.33), (0.47, 0.25), (0.44, 0.16), (0, 0.16))),
    dict(BROWS, name='h6_brows', color=(0.07, 0.062, 0.058), where=arch((0.04, 0.38), (0.12, 0.355), (0.2, 0.345), (0.3, 0.37)))]),
'player': dict(skin='playerhead_hd2', ear=(0.54, 0.35, 0.74, 0.55), ear_at=(2.8, 11.0), mouth=(0.0, 0.62, 0.12, 0.72), looks=dict(hell=('player_phantasm_hd2', None)), parts=[
    dict(SCALP, name='player', color=(0.12, 0.095, 0.078), dark=0.42, where=((0, 0), (1, 0), (1, 0.65), (0.9, 0.63), (0.78, 0.54), (0.74, 0.42), (0.64, 0.33), (0.55, 0.34), (0.48, 0.43), (0.4, 0.34), (0.32, 0.19), (0, 0.18))),
    dict(BROWS, name='player_brows', color=(0.17, 0.14, 0.115), where=arch((0.06, 0.355), (0.13, 0.338), (0.2, 0.33), (0.26, 0.35)))]),
'sarge': dict(skin='hsarge_hd', ear=(0.49, 0.36, 0.65, 0.56), ear_at=(3.1, 10.8), mouth=(0.0, 0.65, 0.18, 0.75), parts=[
    dict(CROP, name='sarge', color=(0.50, 0.48, 0.43), width=0.12, length=(0.12, 0.22), lift=(0.04, 0.10), where=((0, 0), (1, 0), (1, 0.54), (0.8, 0.49), (0.7, 0.42), (0.65, 0.34), (0.53, 0.33), (0.5, 0.31), (0.46, 0.27), (0.44, 0.17), (0, 0.17))),
    dict(BROWS, name='sarge_brows', color=(0.34, 0.33, 0.31), where=arch((0.11, 0.38), (0.2, 0.357), (0.27, 0.35), (0.34, 0.375)))]),
'z1': dict(skin='zombie01/zhead02_hd', ear=(0.49, 0.33, 0.68, 0.53), ear_at=(1.5, 11.5), mouth=(0.0, 0.60, 0.2, 0.76), parts=[
    dict(SCALP, name='z1', color=(0.38, 0.335, 0.30), fringed=False, tiles='wispy', messy=0.30, apart=0.17, length=(0.4, 1.3), width=0.15, lift=(0.03, 0.3), where=Z_SCALP)]),
'z2': dict(skin='zombie01/zhead01_hd', ear=(0.50, 0.32, 0.69, 0.50), ear_at=(1.2, 11.7), mouth=(0.0, 0.60, 0.2, 0.76), parts=[
    dict(SCALP, name='z2', color=(0.36, 0.335, 0.315), fringed=False, tiles='wispy', messy=0.36, apart=0.20, length=(0.5, 1.6), width=0.15, lift=(0.03, 0.3), where=Z_SCALP)]),
'z3': dict(skin='zombie02/zhead02_hd', ear=(0.47, 0.28, 0.75, 0.55), ear_at=(3.1, 11.1), mouth=(0.0, 0.5, 0.45, 1.0), parts=[
    dict(CROP, name='z3', color=(0.36, 0.30, 0.25), apart=0.11, width=0.07, messy=0.3, length=(0.2, 0.5), lift=(0.03, 0.12), dark=0.66, where=((0.44, 0.24), (0.5, 0.19), (0.75, 0.19), (1, 0.22), (1, 0.5), (0.85, 0.45), (0.75, 0.35), (0.6, 0.28), (0.5, 0.38))),
    dict(BROWS, name='z3_brows', color=(0.27, 0.23, 0.2), apart=0.075, where=arch((0.06, 0.385), (0.12, 0.355), (0.2, 0.35), (0.27, 0.38)))])}
# the same man twice, the second for cutscenes
for name, skin in (('h2', 'scihead02_hd'), ('h2_cinematic', 'scihead02_hd1')):
    STYLES[name] = dict(skin=skin, ear=(0.53, 0.31, 0.66, 0.49), ear_at=(2.8, 10.5), mouth=(0.0, 0.58, 0.14, 0.67), looks=dict(grey=('old'+skin, (0.42, 0.41, 0.39))), parts=[
        dict(CROP, name=name, color=(0.12, 0.105, 0.095), apart=0.14, messy=0.35, length=(0.3, 0.6), lift=(0.10, 0.30), width=0.2, dark=0.5, where=H2_SCALP),
        dict(BROWS, name=name+'_brows', color=(0.14, 0.125, 0.115), where=arch((0.07, 0.335), (0.15, 0.325), (0.22, 0.312), (0.29, 0.325)))])

def within(uv, outline):
    """which points lie in a rectangle or an outline"""
    if np.ndim(outline) == 1: return (uv >= outline[:2]).all(1) & (uv <= outline[2:]).all(1)
    A = np.asarray(outline, float); B = np.roll(A, -1, 0); x, y = uv[:, :1], uv[:, 1:]; crosses = (A[:, 1] > y) != (B[:, 1] > y)
    rise = np.where(A[:, 1] == B[:, 1], 1, B[:, 1]-A[:, 1]); return (crosses & (x < A[:, 0]+(y-A[:, 1])*(B[:, 0]-A[:, 0])/rise)).sum(1)%2 == 1

class Skin:
    """the surface the hair lies on"""
    def __init__(self, mesh, surf, texture, ear, mouth):
        self.P = mesh.skin(surf); self.UV = surf['vert'][:, :2]; self.T = surf['tri']; self.W = mesh.dense_weights(surf); self.image = np.asarray(texture.convert('RGB'), 'f4')/255
        a, b, c = (self.P[self.T[:, i]] for i in range(3)); face = np.cross(c-a, b-a)		# front faces are clockwise
        # one normal for all vertexes at the same place, or the hair would part at the seams of the texture
        _, same = np.unique(np.round(self.P, 3), axis=0, return_inverse=True); same = same.ravel(); N = np.zeros((same.max()+1, 3))
        for i in range(3): np.add.at(N, same[self.T[:, i]], face)
        self.N = unit(N[same]); self.area = np.linalg.norm(face, axis=1)/2
        self.ear = within(self.UV, ear); self.hidden = lambda uv: within(uv, ear) | within(uv, mouth)

    def dark(self, uv):
        h, w = self.image.shape[:2]; x = np.clip((uv[:, 0]*w).astype(int), 0, w-1); y = np.clip((uv[:, 1]*h).astype(int), 0, h-1)
        return self.image[y, x].mean(1)

    def roots(self, part, rng):
        """points on the painted hair, no two nearer than apart; near its edge they are marked"""
        pick = rng.choice(len(self.T), 120000, p=self.area/self.area.sum()); r = rng.random((len(pick), 2)); r = np.where(r.sum(1, keepdims=True) > 1, 1-r, r)
        bary = np.concatenate([1-r.sum(1, keepdims=True), r], 1); mix = lambda a: (a[self.T[pick]]*bary[..., None]).sum(1); uv = mix(self.UV); dark = part.get('dark', 2)
        ok = within(uv, part['where']) & (self.dark(uv) < dark) & ~self.hidden(uv)
        P, N, W = mix(self.P)[ok], unit(mix(self.N)[ok]), mix(self.W)[ok]; kept = []
        for i in range(len(P)):
            if not kept or ((P[kept]-P[i])**2).sum(1).min() > part['apart']**2: kept.append(i)
        uv = uv[ok][kept]; around = np.stack([np.cos(np.arange(8)*np.pi/4), np.sin(np.arange(8)*np.pi/4)], 1)*0.028
        # u 0 and u 1 are the middle of the head and v 0 is the crown: no edges of the hair
        outside = lambda uv: (self.dark(uv) > dark) | (np.ndim(part['where']) > 1) & ~within(np.clip(uv, 0.001, 0.999), part['where'])
        edge = np.mean([outside(np.abs(uv+a)) for a in around], 0)
        use = edge > 0.12 if part.get('fringe') else slice(None); return P[kept][use], N[kept][use], W[kept][use], edge[use]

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

def lay_strips(skin, part, moved, root, normal, length, high, turn, tilt):
    """the middles and sideways directions of the strips (strip, step, xyz), and which of them touch an ear"""
    steps = part['steps']; lines, sides, p, n = [], [], root, normal; touches = np.zeros(len(root), bool)
    for k in range(steps+1):
        d = part['comb'](p+moved); d = unit(d-n*(d*n).sum(1, keepdims=True)); side = np.cross(n, d); angle = turn[k][:, None]
        d, side = d*np.cos(angle)+side*np.sin(angle), side*np.cos(angle)-d*np.sin(angle)
        sink = np.minimum(0.04, 0.4*high); lift = (high+sink)*(1-(1-k/steps)**2.2)-sink; lines.append(p+n*lift[:, None]); sides.append(unit(side+n*tilt))
        p, n = skin.lay(p+d*(length/steps)[:, None]); touches |= skin.on_ear(p)
    return np.array(lines).transpose(1, 0, 2), np.array(sides).transpose(1, 0, 2), touches

def grow(skin, part, moved, rng):
    """positions, uv, triangles, weights of the strips"""
    root, normal, weights, edge = skin.roots(part, rng); n, steps = len(root), part['steps']
    length = rng.uniform(*part['length'], n)*(1-0.35*edge); high = rng.uniform(*part['lift'], n)*(1-0.6*edge); turn = rng.normal(0, part['messy'], n)
    leans = np.cumsum(np.concatenate([np.zeros((1, n)), rng.normal(0, part['messy']*0.4, (steps, n))]), 0); tilt = rng.normal(0, 0.06, n)[:, None]
    # a strip that would grow onto the ear is made shorter
    for _ in range(4):
        lines, sides, touches = lay_strips(skin, part, moved, root, normal, length, high, turn+leans, tilt)
        if not touches.any(): break
        length = np.where(touches, length*0.7, length)
    tiles = {'dense': strands.DENSE, 'coarse': strands.COARSE, 'wispy': strands.WISPY}[part['tiles']]; tile = rng.choice(list(tiles), n)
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
	hairOn	%s
%s	noDisplacement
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
    parts = [q for p in style['parts'] for q in ([p, dict(FRINGE, comb=p['comb'], **{k: p[k] for k in ('name', 'color', 'where', 'dark') if k in p})] if p.get('fringed') else [p])]
    ear = style.get('ear_at', EAR); moved = np.array([EAR[0]-ear[0], 0, EAR[1]-ear[1]])
    rng = np.random.default_rng(len(name)); made, materials = {}, {}
    for part in parts:
        P, UV, T, W, n = grow(skin, part, moved, rng); shader = 'models/hair/'+part['name']; print('%-14s %4d strips %5d triangles' % (part['name'], n, len(T)))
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
    looks = style.get('looks', {}); head = surf['shader']; text = []
    for shader, color in materials.items():
        # another face of the same head: the skin material beside its own, and the colour of the hair or None for no hair
        other = {shader+'_'+look: (skin, c) for look, (skin, c) in looks.items()}
        text.append(MATERIAL % (shader, head, ''.join('\thairWith\t%s %s\n' % (os.path.dirname(head)+'/'+skin, k if c else 'textures/common/nodraw') for k, (skin, c) in other.items()), *color))
        text += [MATERIAL % (k, head, '', *c) for k, (skin, c) in other.items() if c]
    with open(folder+'/materials/hair_%s.mtr' % name, 'w') as f: f.write('\n'.join(text))
    strands.save(folder+'/models/hair')

if __name__ == '__main__': main(*sys.argv[1:])
