"""Puts the hand built guns of ../props (build.py writes guns/v_*.npz) into the game's first person models: the marine's hands,
the skeleton, the muzzle flashes and the ammunition counter stay, so all animations work as before."""
import os, re
import numpy as np
import md5

APART = 40   # props/weapons.py models the n-th moving part n*APART further along x
# model: surface it replaces, file, joint of the body and of each moving part, turn, move, scale (fitted to the game's gun)
GUNS = {
    'machinegun_view/viewmachinegun.md5mesh': (r'machinegun/machinegun$', 'v_machinegun', ['Bod', 'Cli', 'Ext'],
        [[-0.00066, -1.0, -0.00267], [1.0, -0.00066, 0.00079], [-0.00079, -0.00267, 1.0]], (8.3331, -2.7475, -13.4995), 0.76299,
        dict(gui=('m_gui$', [(-1.5, -.27, 13.1), (-1.5, -.27, 14.7), (1.5, -.27, 13.1), (1.5, -.27, 14.7)]))),
    'pistol_view/viewpistol.md5mesh': (r'pistol/pistol$', 'v_pistol', ['Bod', 'Ext', 'Cli', 'Trig'],
        [[0.99903, -0.00651, -0.04347], [0.00778, 0.99955, 0.02911], [0.04326, -0.02942, 0.99863]], (9.7019, -4.5078, -8.8164), 0.71764, {}),
    'shotgun_view/viewshotgun.md5mesh': (r'shotgun/shotgun2$', 'v_shotgun', ['body', 'toob', 'thingy'],
        [[-0.10002, 0.98929, 0.10627], [-0.99181, -0.0906, -0.09004], [-0.07945, -0.11441, 0.99025]], (8.4641, -3.9193, -10.7010), 1.00189, {}),
}

def gun(model, m, folder):
    """{index of the surface: (material or None, points, uv, triangles, weights)} of the hand built parts of a first person model"""
    for k, (rx, name, joints, R, t, scale, more) in GUNS.items():
        f = os.path.join(folder, name+'.npz')
        if not model.endswith(k) or not os.path.exists(f): continue
        z = np.load(f); P = z['P'].astype('f8'); part = np.round(P[:, 0]/APART).astype(int); P[:, 0] -= part*APART; place = lambda p: np.asarray(p)@np.array(R).T*scale+t; out = {}
        own = np.array([m.names.index(j) for j in joints])
        for i, s in enumerate(m.surfs):
            sh = s['shader'].lower().replace('\\', '/')
            if re.search(rx, sh): W = np.zeros((len(P), len(m.names))); W[np.arange(len(P)), own[part]] = 1; out[i] = 'd3r_models/city/'+name, place(P), np.stack([z['UV'][:, 0], 1-z['UV'][:, 1]], 1), z['T'][:, ::-1], W
            elif 'gui' in more and re.search(more['gui'][0], sh): out[i] = None, place(more['gui'][1]), s['vert'][:, :2], s['tri'], m.dense_weights(s)   # same corners in the same order, on the new counter
        return out, {re.sub(r'\$', '', m.surfs[i]['shader'].lower().replace('\\', '/')): v[0] for i, v in out.items() if v[0]}
    return {}, {}
