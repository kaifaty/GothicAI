"""Compare the visible boot boundary in two matched captures of feet.bench."""
import sys
import re
from pathlib import Path
import numpy as np
dirs = list(map(Path, sys.argv[1:]))
def info(d):
    return re.findall('^pair .*$',(d/'log.txt').read_text(errors='replace'),re.M),re.findall(r'^shot (\S+)$',(d/'bench.log').read_text(errors='replace'),re.M)
pairs,names=info(dirs[0])
assert info(dirs[1])==(pairs,names) and len(pairs)==len(names)==9
print('name side pixels base filtered retained factorBase factorFiltered factorRetained')
for i,name in enumerate(names,1):
    def read(d,n):
        return np.fromfile(d/'run'/f'indirect-{i}-{n}.rgba16f',dtype='<f2').reshape(720,1280,4)[:,:,:3].astype('f')
    a,b=[read(d,12) for d in dirs]
    assert np.array_equal(a[:,:,0],b[:,:,0])
    tag=a[:,:,0].round()
    y,x=np.indices(tag.shape)
    boot=(tag==48)&(x>=420)&(x<860)
    soil=tag==10
    last=np.max(y*boot,axis=0)
    edge=(last>370)&(last<660)
    for k in range(4):
        edge &= boot[(last-k)%720,x[0]] & soil[(last+k+1)%720,x[0]]
    lum=np.array([read(d,m)@np.array([.2126,.7152,.0722],dtype='f') for d in dirs for m in (1,2)])
    for side,mask in [('sole',edge&(y<=last)&(y>last-4)),('soil',edge&(y>last)&(y<=last+4)),('far',edge&(y>last+40)&(y<=last+44)&soil)]:
        if not mask.any(): raise ValueError((name,side))
        L=lum[:,mask].mean(axis=1,dtype='d')
        A,B=100*(1-L[::2]/L[1::2])
        C,D=[100*(1-z[:,:,1][mask].mean(dtype='d')) for z in (a,b)]
        print(name,side,mask.sum(),*(f'{v:.3f}' for v in [A,B,100*B/A,C,D,100*D/C]))
