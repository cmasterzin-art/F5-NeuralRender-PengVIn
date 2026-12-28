#!/usr/bin/env python3
"""Which F5 units a set of roots needs: follows undefined symbols through the object files. closure.py <objdir> root.o..."""
import subprocess,sys,glob,os,collections
d=sys.argv[1]; roots=sys.argv[2:]
defs={}; und={}
for o in glob.glob(d+'/*.o'):
    n=os.path.basename(o); und[n]=set()
    for l in subprocess.run(['nm','-P',o],capture_output=True,text=True).stdout.splitlines():
        p=l.split()
        if len(p)<2: continue
        if p[1]=='U': und[n].add(p[0])
        elif p[1] in 'TDBRG': defs.setdefault(p[0],n)
seen=set(); todo=list(roots); miss=collections.defaultdict(set)
while todo:
    n=todo.pop()
    if n in seen or n not in und: continue
    seen.add(n)
    for s in und[n]:
        if s in defs: todo.append(defs[s])
        else: miss[s].add(n)
names=subprocess.run(['c++filt'],input='\n'.join(miss),capture_output=True,text=True).stdout.splitlines()
skip=('std::','__','operator ','vtable for std','vtable for __','typeinfo for std','VTT for std')
print('UNITS',len(seen)); print(*sorted(seen),sep='\n')
print('MISSING'); 
for k,n in sorted(zip(miss,names),key=lambda x:x[1]):
    if n.startswith(skip) or n==k and not n.startswith(('vk','dlssnr','_Z')): continue
    print(n[:170],'<-',','.join(sorted(miss[k]))[:110])
