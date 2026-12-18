import sys,numpy as np
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,parse_patch,map_params
sr=44100
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'pitchModAmt':0,'noiseFiltMode':0,'noiseFiltFreq':20000,'noiseQ':.1})
with MicrotonicVST2() as orig:
 orig.set_patch(base);z=orig.render(seconds=.15,warmup=.1)
yfull=np.mean(np.asarray(z),axis=0).astype(np.float64)
# coefficients RBJ LP 20k q.1
f=19845;q=.1
w0=2*np.pi*f/sr;alpha=np.sin(w0)/(2*q);cw=np.cos(w0);a0=1+alpha
b0=((1-cw)*.5)/a0;b1=(1-cw)/a0;b2=b0;a1=-2*cw/a0;a2=(1-alpha)/a0
print('coef',b0,b1,b2,a1,a2)
def deconv(y,n):
 x=np.zeros(n)
 for i in range(n):
  ym1=y[i-1] if i>=1 else 0; ym2=y[i-2] if i>=2 else 0
  xm1=x[i-1] if i>=1 else 0; xm2=x[i-2] if i>=2 else 0
  x[i]=(y[i]+a1*ym1+a2*ym2-b1*xm1-b2*xm2)/b0
 return x
def seq_ansi(n,seed=123456789):
 s=np.uint32(seed);out=[]
 for _ in range(n):
  s=np.uint32((int(s)*1103515245+12345)&0xffffffff)
  out.append((int(s)&0x7fffffff)*(1.0/1073741823.5)-1.0)
 return np.array(out)
def seq_msvc(n,seed=22222):
 s=np.uint32(seed);out=[]
 for _ in range(n):
  s=np.uint32((int(s)*1664525+1013904223)&0xffffffff)
  out.append((int(s)>>9)*(1.0/4194304.0)-1.0)
 return np.array(out)
def corr(a,b):
 a=a-np.mean(a);b=b-np.mean(b)
 return float(np.dot(a,b)/np.sqrt(np.dot(a,a)*np.dot(b,b)))
for latency in range(58,69):
 y=yfull[latency:latency+1000].copy()
 # compensate exponential envelope approximately; constant scale irrelevant
 dec=np.power(0.001,1/(10*sr))
 y=y/(dec**np.arange(len(y)))
 x=deconv(y,500)
 # skip first few filter startup? no, should exact
 for n in [30,100,300]:
  print('lat',latency,'n',n,'ansi',round(corr(x[:n],seq_ansi(n)),3),'old',round(corr(x[:n],seq_msvc(n)),3),'xrange',round(float(np.min(x[:n])),2),round(float(np.max(x[:n])),2))
print('rec first',x[:20])
print('ansi first',seq_ansi(20))
print('old first',seq_msvc(20))
