#!/usr/bin/env python3
"""Forwarding headers for #includes whose spelling differs from the file's (Windows ignores case): case.py <OptiScaler/> <gen/>"""
import os,re,sys
src,gen=map(os.path.abspath,sys.argv[1:]); idx={}; n=0
for d,_,fs in os.walk(src):
    for f in fs:
        if f.endswith(('.h','.hpp','.inl')): p=os.path.relpath(os.path.join(d,f),src); idx.setdefault(p.lower(),p)
for d,_,fs in os.walk(src):
    for f in fs:
        if not f.endswith(('.h','.hpp','.cpp','.inl')): continue
        for i in re.findall(r'^\s*#\s*include\s*["<]([^">]+)[">]',open(os.path.join(d,f),errors='replace').read(),re.M):
            i=i.replace('\\','/')
            for base in (d,src,src+'/include'):
                k=os.path.relpath(os.path.normpath(os.path.join(base,i)),src); r=idx.get(k.lower())
                if r and r!=k:
                    o=os.path.normpath(os.path.join(gen,k if base!=d or '..' in i else i)); os.makedirs(os.path.dirname(o),exist_ok=True)
                    if not o.startswith(gen): continue
                    open(o,'w').write(f'#include "{src}/{r}"\n'); n+=1; break
                if r: break
print(n,'includes')
