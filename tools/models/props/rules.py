"""Checks new props against the project's modelling rules before anything is painted.
  python3 rules.py OUT_FOLDER prop...
Looks at every prop from twelve sides and prints for each one:
  plain / structure / detail   share of what is seen that is an unbroken plate, that has edges, and that is crowded with
                               small parts. The rule is 70 / 20 / 10; designs that are busy by nature are marked busy=1 in build.py
  mirror                       1 = left and right are the same; props should stay below .97
  loose                        parts that touch nothing, with their place: they would float
OUT_FOLDER gets one picture per prop: silhouettes on top, unpainted shape below, and the three classes as colours."""
import importlib, os, sys
import numpy as np
from PIL import Image
from scipy.ndimage import distance_transform_edt, gaussian_filter
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.dirname(HERE)]
import build
from kit import Matrix, Vector, bpy, calm, link, reset
from mathutils.bvhtree import BVHTree
TRY = os.environ.get('CALM') and (float(os.environ['CALM']), 2)   # try-out
SIZE = 640                       # rays along the longer side of a view
VIEWS = [(1, 0, -.25), (-1, 0, -.25), (0, 1, -.25), (0, -1, -.25), (1, 1, -.5), (-1, 1, -.5), (1, -1, -.5), (-1, -1, -.5), (1, .6, .4), (-1, -.6, .4), (.3, -.5, 1), (.4, .5, -1)]   # the way each eye looks
NEAR, CROWD = .010, .032         # how far an edge disturbs a plate, and from what half width on a crowd of edges counts, as shares of the visible size (root of the area)

def model(name):
    p = build.PROPS[name]; mod, fn, *arg = p['make']; reset(); o = getattr(importlib.import_module(mod), fn)(*arg); mirror = p.get('mirror'); c = p.get('calm') or TRY
    if c: calm(o, *c)
    objs = [o]
    for x, y in ([(-1, -1)] if mirror == 'turned' else [(-1, 1)] if mirror else [])+([(1, -1), (-1, -1)] if mirror == 'quarter' else []): m = link(bpy.data.objects.new('twin', o.data.copy())); m.data.transform(Matrix.Diagonal((x, y, 1, 1))); objs.append(m)
    V, F, n = [], [], 0
    for o in objs: V += [v.co.copy() for v in o.data.vertices]; F += [[i+n for i in f.vertices] for f in o.data.polygons]; n = len(V)
    return V, F

def parts(n, F):
    up = np.arange(n)
    def root(i):
        while up[i] != i: up[i] = up[up[i]]; i = up[i]
        return i
    for f in F:
        a = root(f[0])
        for i in f[1:]: up[root(i)] = a
    r = np.array([root(i) for i in range(n)]); return np.unique(r, return_inverse=True)[1]

def loose(V, F, part, gap):
    """groups of parts that nothing holds: everything that touches, directly or through others, is one group"""
    P = np.array([v[:] for v in V]); n = part.max()+1; by = [[] for _ in range(n)]
    for f in F: by[part[f[0]]].append(f)
    lo, hi = np.full((n, 3), 1e9), np.full((n, 3), -1e9); np.minimum.at(lo, part, P); np.maximum.at(hi, part, P); trees = {}
    def tree(k):
        if k not in trees: ids = sorted({i for f in by[k] for i in f}); at = {i: j for j, i in enumerate(ids)}; trees[k] = (BVHTree.FromPolygons([V[i] for i in ids], [[at[i] for i in f] for f in by[k]]), [V[i] for i in ids[::max(1, len(ids)//60)]], V[ids[0]])
        return trees[k]
    def inside(q, t):   # a part buried whole in another one is held as well
        hit = 0; o = q.copy(); d = Vector((.371, .557, .743)).normalized()
        while (h := t.ray_cast(o, d))[0] is not None: hit += 1; o = h[0]+d*1e-4
        return hit % 2
    seen, groups = np.zeros(n, bool), []
    for s in range(n):
        if seen[s] or not by[s]: continue
        seen[s] = True; todo, g = [s], []
        while todo:
            a = todo.pop(); g.append(a)
            for b in np.flatnonzero(~seen & (lo <= hi[a]+gap).all(1) & (hi >= lo[a]-gap).all(1)):
                if not by[b]: continue
                (ta, qa, fa), (tb, qb, fb) = tree(a), tree(b)
                if ta.overlap(tb) or any(tb.find_nearest(q, gap)[0] is not None for q in qa) or any(ta.find_nearest(q, gap)[0] is not None for q in qb) or inside(fa, tb) or inside(fb, ta): seen[b] = True; todo.append(b)
        groups.append(g)
    big = max(groups, key=lambda g: np.prod(np.ptp(np.array([lo[g].min(0), hi[g].max(0)]), axis=0)+.1))
    return [((lo[g].min(0)+hi[g].max(0))/2, hi[g].max(0)-lo[g].min(0)) for g in groups if g is not big]

def look(name, out):
    V, F = model(name); P = np.array([v[:] for v in V]); lo, hi = P.min(0), P.max(0); c, size = (lo+hi)/2, float(np.linalg.norm(hi-lo)); T = BVHTree.FromPolygons(V, F); part = parts(len(V), F); of = np.array([part[f[0]] for f in F]); area = np.zeros(3); rows = []
    for d in VIEWS:
        d = Vector(d).normalized(); r = d.cross(Vector((0, 0, 1))).normalized(); u = r.cross(d); q = P-c; a, b = q@np.array(r), q@np.array(u); step = max(np.ptp(a), np.ptp(b))/(SIZE-20); x0, y0 = (a.max()+a.min())/2, (b.max()+b.min())/2
        depth = np.full((SIZE, SIZE), np.nan); N = np.zeros((SIZE, SIZE, 3)); I = np.full((SIZE, SIZE), -1); base = Vector(c)-d*size
        for j in range(SIZE):
            row = base+u*(y0+(SIZE/2-j)*step)
            for i in range(SIZE):
                h = T.ray_cast(row+r*(x0+(i-SIZE/2)*step), d)
                if h[0] is not None: depth[j, i] = h[3]; N[j, i] = h[1] if h[1].dot(d) < 0 else -h[1]; I[j, i] = of[h[2]]
        on = I >= 0; edge = np.zeros_like(on); z = np.where(on, depth, 0); slope = 1/np.clip(-(N@np.array(d)), .15, 1)
        for ax in (0, 1):
            s = [slice(None)]*2; t = s[:]; s[ax], t[ax] = slice(1, None), slice(None, -1); s, t = tuple(s), tuple(t); both = on[s] & on[t]
            e = both & (((N[s]*N[t]).sum(-1) < np.cos(np.radians(14))) | (np.abs(z[s]-z[t]) > step*2.5*np.maximum(slope[s], slope[t]))); edge[s] |= e; edge[t] |= e
        k = on.sum()**.5; near = distance_transform_edt(~edge) <= max(1, NEAR*k); full = near & on; deep = distance_transform_edt(full) > CROWD*k; crowd = full & (distance_transform_edt(~deep) <= CROWD*k+1) if deep.any() else deep   # so crowded that no plate shows between the edges
        cls = np.where(~near & ~crowd, 0, np.where(crowd, 2, 1)); area += [(on & (cls == i)).sum()*step*step for i in range(3)]
        shade = np.clip(N@np.array((np.array(r)*-.4+np.array(u)*.6-np.array(d)*.7)), .08, 1)*np.clip(1-(np.where(on, z, size*1.2)-gaussian_filter(np.where(on, z, size*1.2), 5))/(size*.05), .25, 1)
        rows.append([np.where(on[..., None], v, 235).astype('u1') for v in (np.zeros(3), (shade*225)[..., None]*np.ones(3), np.array([(120, 170, 120), (230, 190, 70), (210, 60, 50)])[cls])])
    if out: os.makedirs(out, exist_ok=True); Image.fromarray(np.concatenate([np.concatenate([r[k] for r in rows[:8]], 1) for k in range(3)])).resize((3200, 1200)).save('%s/%s.png' % (out, name))
    front = rows[2][1].astype(float); mirror = 1-np.abs(front-front[:, ::-1]).mean()/max(1, np.abs(front-front.mean()).mean()*1.4); free = loose(V, F, part, max(.06, size*.0006)); a = area/area.sum(); p = build.PROPS[name]; ok = (a[0] >= .50 and a[2] <= .20) or p.get('busy')
    print('RULES %-20s plain %2.0f structure %2.0f detail %2.0f %s  mirror %.2f %s  loose %d %s' % (name, *(a*100), 'ok' if ok else 'BUSY', mirror, 'ok' if mirror < .97 and not p.get('mirror') else 'SAME', len(free), ' '.join('(%.0f %.0f %.0f size %.1f)' % (*o, s.max()) for o, s in free[:6])), flush=True)

if __name__ == '__main__':
    if len(sys.argv) < 3: sys.exit(__doc__)
    for n in sys.argv[2:]: look(n, sys.argv[1])
