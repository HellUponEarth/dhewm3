#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""energy.py: does a shaped highlight carry the light of the point's highlight? Sum over a floor as an eye sees it."""
import numpy as np
def norm(v): return v/np.linalg.norm(v,axis=-1,keepdims=True)
def D(nh,a2): d=(nh*a2-nh)*nh+1; return a2/(np.pi*d*d+1e-7)
def Vis(nv,nl,a2): return 0.5/np.maximum(nl*np.sqrt(nv*nv*(1-a2)+a2)+nv*np.sqrt(nl*nl*(1-a2)+a2),1e-5)
def spec(n,l,v,rough,energy=1.0):
    h=norm(l+v); nl=np.clip((n*l).sum(-1),0,1); nv=np.maximum(abs((n*v).sum(-1)),1e-4); nh=np.clip((n*h).sum(-1),0,1); vh=np.clip((v*h).sum(-1),0,1)
    a=max(rough,0.045)**2; a2=a*a; F=0.04+0.96*(1-vh)**5
    return F*D(nh,a2)*Vis(nv,nl,a2)*np.pi*nl*energy
def run(eye,lamp,R,rough,halfU=None,k=0.5):
    xs=np.linspace(-400,1000,1401); ys=np.linspace(-700,700,1401); X,Y=np.meshgrid(xs,ys); P=np.stack([X,Y,0*X],-1)
    n=np.array([0,0,1.0]); toEye=eye-P; dv=np.linalg.norm(toEye,axis=-1); v=toEye/dv[...,None]; w=v[...,2]/dv**2
    toLamp=lamp-P; dist=np.linalg.norm(toLamp,axis=-1); r=2*(v*n).sum(-1)[...,None]*n-v
    a=max(rough,0.045)**2; e=np.ones_like(dist); L=toLamp.copy()
    if halfU is not None:
        fit=np.minimum(1,0.5*dist/np.linalg.norm(halfU))[...,None]; hl=halfU*fit; st=L-hl; wh=2*hl
        al=(r*wh).sum(-1); ac=(wh*wh).sum(-1)-al*al; t=np.where(ac>1e-6,((r*st).sum(-1)*al-(st*wh).sum(-1))/np.maximum(ac,1e-6),0.5)
        L=st+wh*np.clip(t,0,1)[...,None]; e*=a/np.clip(a+2*k*np.linalg.norm(hl,axis=-1)/dist,0,1)
    rad=np.minimum(R,0.25*dist)
    tl=r*(L*r).sum(-1)[...,None]-L; L=L+tl*np.clip(rad/np.maximum(np.linalg.norm(tl,axis=-1),1e-4),0,1)[...,None]
    e*=(a/np.clip(a+k*rad/dist,0,1))**2
    p=(spec(n,norm(toLamp),v,rough)*w).sum(); s=(spec(n,norm(L),v,rough,e)*w).sum()
    return s/p
eye=np.array([20,0,110.]); lamp=np.array([330,0,190.])
for rough in (0.1,0.2,0.4,0.7):
    print('rough',rough,' ball R=3: %.2f  R=8: %.2f  R=16: %.2f   tube 28+1.5: %.2f  tube 48+3: %.2f'%(run(eye,lamp,3,rough),run(eye,lamp,8,rough),run(eye,lamp,16,rough),run(eye,lamp,1.5,rough,np.array([0,28.,0])),run(eye,lamp,3,rough,np.array([48.,0,0]))))
