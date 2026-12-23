import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'oscWave':0,'oscFreq':100,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'noiseDecay':10,'noiseAttack':0,'noiseStereo':0,'mix':0,'distort':0,'eqGain':0,'level':0,'velOsc':0,'velNoise':0,'velMod':0,'pan':0})
plugin=load_plugin(str(FONIC_VST3))
def rend(p,orig):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=.7,warmup=.1)
  return np.mean(z,0)[63:]
 z=render_fonic(p,.7,127,warmup=.1,plugin=plugin);z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def coeffs(x):
 # exact 20 cycles of 100 Hz, steady state; return complex harmonic coefficients cosine/sine magnitudes
 n=441*20;x=x[int(.25*sr):int(.25*sr)+n].astype(float)
 t=np.arange(n)/sr
 out=[]
 for h in range(1,9):
  c=np.exp(-2j*np.pi*100*h*t);v=2*np.dot(x,c)/n
  out.append(v)
 return np.array(out)
def shaper(x,amt):
 drive=170*amt**3
 if drive<1:
  gain=1-drive/30;clip=(1+np.sqrt((drive+3)/drive))/3;dc=(-2/27)*drive+(-9/27)
  xc=np.clip(x-1/3,-clip,clip);y=(xc*(drive*(np.abs(xc)-xc*xc)+1)-dc)*gain
 else:
  xc=np.clip(x*drive-1/3,-1,1);y=xc*(np.abs(xc)-xc*xc+1)+11/27;y*=8/11+(3/11)/drive
 return y*.303
def model_coeffs(amt):
 # input at shaper before fixed osc normalization: sine amplitude one
 n=441*20;t=np.arange(n)/sr;x=np.sin(2*np.pi*100*t)
 y=shaper(x,amt)
 out=[]
 for h in range(1,9):
  c=np.exp(-2*np.pi*1j*100*h*t);out.append(2*np.dot(y,c)/n)
 return np.array(out)
print('amt src fundamental relharm2..8 dB phase2')
for amt in [.1,.2,.25,.5,.75,1.0]:
 p=copy.deepcopy(base);p['distort']=amt
 vals=[]
 for orig in [1,0]:
  c=coeffs(rend(p,orig));vals.append(c)
 mc=model_coeffs(amt)
 for tag,c in [('orig',vals[0]),('clone',vals[1]),('model',mc)]:
  rel=20*np.log10(np.abs(c[1:])/np.abs(c[0])+1e-15)
  print(amt,tag,round(20*np.log10(abs(c[0])+1e-15),2),np.round(rel,2).tolist(),'ph2',round(np.angle(c[1],deg=True),1))
 print('clone-orig relharm diff',np.round(20*np.log10(np.abs(vals[1][1:])/np.abs(vals[0][1:])),2).tolist())
