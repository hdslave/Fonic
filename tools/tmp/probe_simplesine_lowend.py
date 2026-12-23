import sys,os,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
p=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Pitched Patches\SC Lead Simplesine.mtdrum'))
dur=2.5
with MicrotonicVST2() as o:o.set_patch(p);zo=o.render(seconds=dur,warmup=.1)
zc=render_fonic(p,dur,127,warmup=.1)
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
xo=mono(zo)[63:];xc=mono(zc);n=min(len(xo),len(xc));xo=xo[:n];xc=xc[:n]
def bp(x,lo,hi):
 X=np.fft.rfft(x);fr=np.fft.rfftfreq(len(x),1/sr);m=(fr>=lo)&(fr<hi)
 return 10*np.log10(np.sum(abs(X[m])**2)/(len(x)**2)+1e-18)
print('rms o/c',20*np.log10(np.sqrt(np.mean(xo*xo))/np.sqrt(np.mean(xc*xc))))
print('band orig clone delta')
for lo,hi in [(20,40),(40,80),(80,160),(160,500),(500,2000)]:
 a=bp(xo,lo,hi);b=bp(xc,lo,hi);print(lo,hi,round(a,1),round(b,1),round(b-a,1))
print('windowed rms orig clone delta')
for lo,hi in [(0,5),(5,10),(10,20),(20,30),(30,50),(50,100),(100,200),(200,400),(400,800),(800,1600),(1600,2400)]:
 a=xo[int(lo*44.1):int(hi*44.1)];b=xc[int(lo*44.1):int(hi*44.1)]
 db=lambda x:20*np.log10(np.sqrt(np.mean(x*x))+1e-12)
 print(lo,hi,round(db(a),2),round(db(b),2),round(db(b)-db(a),2))
# compare fundamental sidebands in 500ms windows
for start in [0,.1,.3,.5,1,2]:
 a=int(start*sr);L=int(.3*sr)
 if a+L>=n:continue
 for tag,x in [('o',xo),('c',xc)]:
  seg=x[a:a+L]*np.hanning(L);X=np.fft.rfft(seg);fr=np.fft.rfftfreq(L,1/sr);ix=np.argmax(abs(X[(fr>450)&(fr<600)]))+np.argmax(fr<450)
  print('fund',start,tag,fr[ix],20*np.log10(abs(X[ix])/L))
