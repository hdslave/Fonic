import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'mix':1,'distort':0,'eqGain':0,'noiseEnvShape':0,'noiseDecay':10000,'oscDecay':10,'velNoise':0,'pan':0,'level':0,'noiseStereo':0,'noiseFiltMode':0,'noiseFiltFreq':20000,'noiseQ':.707,'pitchModAmt':0})
plugin=load_plugin(str(FONIC_VST3))
def mono(z):
 z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def rend(p,orig,warm):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);return mono(o.render(seconds=.8,warmup=warm))[63:]
 return mono(render_fonic(p,.8,127,warmup=warm,plugin=plugin))
def avgpower(p,orig):
 # different warmups decorrelate noise enough for envelope power estimates
 arr=[]
 for w in [.1,.13,.17]:
  x=rend(p,orig,w);arr.append(x)
 n=min(map(len,arr));return np.array([x[:n] for x in arr])
print('attackMs timeMs origDb cloneDb deltaDb')
for atk in [20,50,89.49579626,200]:
 p=copy.deepcopy(base);p['noiseAttack']=atk
 xo=avgpower(p,1);xc=avgpower(p,0)
 for ms in [1,2,3,5,8,10,15,20,30,40,50,65,75,89,100,125,150,200,300]:
  if ms>=atk*1.8:continue
  half=max(1,int(.5*ms*44.1));a=max(0,int(ms*44.1)-half);b=int(ms*44.1)+half
  po=np.mean(xo[:,a:b]**2);pc=np.mean(xc[:,a:b]**2)
  print(atk,ms,round(10*np.log10(po+1e-18),2),round(10*np.log10(pc+1e-18),2),round(10*np.log10(pc/max(po,1e-18)),2))
