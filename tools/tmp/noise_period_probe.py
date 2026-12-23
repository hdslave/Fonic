import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1.0,'noiseFiltMode':0.0,'noiseFiltFreq':19000.0,'noiseQ':0.1,'noiseDecay':8000.0,'eqGain':0.0,'level':0.0,'velNoise':0.0,'pan':0.0,'noiseStereo':0.0})
def ro():
 with MicrotonicVST2() as o:
  o.set_patch(base);return np.mean(o.render(seconds=5),axis=0)
def rc():return np.mean(np.asarray(render_fonic(base,5,127),dtype=np.float32),axis=0)
for lab,x in [('orig',ro()),('clone',rc())]:
 x=x[2048:]
 f,P=welch(x,44100,nperseg=32768,noverlap=16384)
 # smooth very lightly by 3 bins and list strongest narrow peaks below 2k over local neighborhood
 print('\n',lab)
 inds=[]
 for i in range(3,len(f)-3):
  if f[i]>20 and f[i]<2000 and P[i]>P[i-1] and P[i]>P[i+1]:
   ratio=P[i]/((P[i-2]+P[i+2])/2)
   if ratio>1.3:inds.append((ratio,f[i],10*np.log10(P[i])))
 print('peaks',sorted([(round(r,1),round(ff,2),round(dbv,1)) for r,ff,dbv in inds],reverse=True)[:20])
 # autocorrelation peaks up to 2 seconds, decimated direct fft convolution
 xx=x[:44100*2]-np.mean(x[:44100*2])
 ac=np.correlate(xx,xx,'full')[len(xx)-1:]
 ac/=ac[0]
 # ignore first 100 samples, report top lags
 ii=np.argsort(ac[100:])[::-1][:20]+100
 print('top aclags',sorted([(int(l),round(float(ac[l]),4)) for l in ii],key=lambda z:z[0])[:20])
 print('selected lags',[(l,round(float(ac[l]),4)) for l in [100,200,441,882,1000,1764,2205,4410,8820,11025,22050]])
