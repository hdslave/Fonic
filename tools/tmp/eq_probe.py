import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np

base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
def noise_patch(eqgain,eqfreq=1000):
 p=copy.deepcopy(base)
 p.update({'mix':1.0,'noiseFiltFreq':18000.0,'noiseQ':0.70710683,'noiseDecay':5000.0,'eqGain':eqgain,'eqFreq':eqfreq,'level':0.0,'velNoise':0.0,'pan':0.0})
 return p

def render_orig(p):
 with MicrotonicVST2() as o:
  o.set_patch(p);return np.mean(o.render(seconds=3),axis=0)
def render_clone(p):return np.mean(np.asarray(render_fonic(p,3,127),dtype=np.float32),axis=0)
def band_response(x,y,sr=44100):
 # ratio of power spectra after the first 20ms, averaged in fractional octave bands
 x=x[1024:];y=y[1024:]
 n=min(len(x),len(y),2**17);x=x[:n]*np.hanning(n);y=y[:n]*np.hanning(n)
 X=np.abs(np.fft.rfft(x))**2;Y=np.abs(np.fft.rfft(y))**2;f=np.fft.rfftfreq(n,1/sr)
 out=[]
 for c in [40,60,80,125,250,500,707,1000,1414,2000,4000,8000,16000]:
  m=(f>=c/1.12)&(f<=c*1.12)
  out.append((c,10*np.log10(np.sum(Y[m])/max(np.sum(X[m]),1e-30))))
 return out
for gain in [10,22.5,40,-20]:
 p0=noise_patch(0);p1=noise_patch(gain)
 ro=band_response(render_orig(p0),render_orig(p1))
 rc=band_response(render_clone(p0),render_clone(p1))
 print('\ngain',gain)
 print('freq orig clone')
 for (f,a),(ff,b) in zip(ro,rc):print(f,round(a,2),round(b,2),'diff',round(b-a,2))
