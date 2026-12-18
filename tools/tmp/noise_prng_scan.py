import sys
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1,'noiseFiltMode':2,'noiseFiltFreq':20,'noiseQ':.1,'noiseDecay':1000,'noiseAttack':0,'distort':0,'eqGain':0,'level':0,'velNoise':0,'pan':0,'noiseStereo':0})
with MicrotonicVST2() as o:o.set_patch(base);a=o.render(seconds=.3)
x=np.mean(a,0)[62:62+8192];x=x-np.mean(x)
print('x rms',np.sqrt(np.mean(x*x)))
# fft cross-correlation against long PRNG orbits; valid matches only before n-m
def scan(name,a,c,seed,n=1<<20):
 m=len(x);state=seed;y=np.empty(n)
 # use vectorized numpy uint32 overflow iteration in chunks (python loop acceptable once)
 for i in range(n):
  state=(state*a+c)&0xffffffff
  # both common output forms; test high bits like clone
  y[i]=(state>>9)/4194304.0-1.0
 y=y-np.mean(y)
 # correlate x with y at all lags using convolution xrev * y
 nfft=1<<(n+m-1).bit_length()
 Y=np.fft.rfft(y,nfft);X=np.fft.rfft(x[::-1],nfft)
 conv=np.fft.irfft(Y*X,nfft)[:n]
 # convolution index k gives sum y[i]x[i-k]? test broad; normalize approximately by stds
 z=conv/(np.std(y)*np.std(x)*m)
 # scan plausible positive alignments both direct and reversed sign abs
 ix=np.argpartition(np.abs(z),-10)[-10:]
 vals=sorted([(float(z[i]),int(i)) for i in ix],key=lambda q:abs(q[0]),reverse=True)
 print(name,'best',vals[:5])
scan('nr',1664525,1013904223,22222)
scan('ansi',1103515245,12345,123456789)
