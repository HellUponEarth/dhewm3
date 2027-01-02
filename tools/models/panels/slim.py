# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""slim.py OLDDIR OUT NEWPACK...: copies of the older wall packs without the files that a newer pack replaces.
Every other file is copied as it is and compared. A file counts as replaced only if the new pack holds the same name."""
import sys,os,glob,zipfile,copy
old,out,new=sys.argv[1],sys.argv[2],sys.argv[3:]
os.makedirs(out,exist_ok=True)
have={}
for f in new:
    for n in zipfile.ZipFile(f).namelist(): have.setdefault(n.lower(),os.path.basename(f))
a=b=0
for f in sorted(glob.glob(old+'/*.pk4')):
    z=zipfile.ZipFile(f); names=z.namelist()
    gone=[n for n in names if n.lower() in have]
    assert all(n.lower().endswith(('.lwo','.dds')) for n in gone),(f,[n for n in gone if not n.lower().endswith(('.lwo','.dds'))])
    s=os.path.getsize(f); a+=s
    late=[n for n in gone if have[n.lower()].lower()<os.path.basename(f).lower()]
    if not gone: b+=s; print('same     %-28s'%os.path.basename(f)); continue
    t=out+'/'+os.path.basename(f)
    with zipfile.ZipFile(t,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as o:
        for i in z.infolist():
            if i.filename not in gone: o.writestr(copy.copy(i),z.read(i.filename),compress_type=i.compress_type)
    k=zipfile.ZipFile(t); assert k.testzip() is None
    assert set(k.namelist())==set(names)-set(gone) and all(k.read(n)==z.read(n) for n in k.namelist())
    b+=os.path.getsize(t); print('slimmed  %-28s %4d -> %4d MB, %d of %d files out%s'%(os.path.basename(f),s/1e6,os.path.getsize(t)/1e6,len(gone),len(names),', LOADED AFTER THE NEW ONE: %d'%len(late) if late else ''))
print('total %.2f -> %.2f GB'%(a/1e9,b/1e9))
