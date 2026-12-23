# Compare near-unfiltered noise spectrum/level at maximum LP cutoff, plus RMS across long stationary window.
exec(open('tools/tmp/noise_psd_probe.py').read().split('plugin=load_plugin')[0])
from pedalboard import load_plugin
from ab_compare import FONIC_VST3
from scipy.signal import welch
plugin=load_plugin(str(FONIC_VST3))
for q in [.1,.3,.707,3]:
 p=copy.deepcopy(base);p.update({'noiseFiltMode':0,'noiseFiltFreq':20000,'noiseQ':q,'noiseDecay':10000})
 rows=[]
 for orig in [1,0]:
  if orig:
   with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=1.5,warmup=.2)
  else:z=render_fonic(p,1.5,127,warmup=.2,plugin=plugin)
  z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z
  x=np.mean(z,0)[int(.4*44100):int(1.2*44100)]
  f,ps=welch(x,44100,nperseg=16384,noverlap=8192)
  bands=[]
  for lo,hi in [(50,500),(500,2000),(2000,8000),(8000,16000),(16000,21000)]:
   m=(f>=lo)&(f<hi);bands.append(10*np.log10(np.mean(ps[m])+1e-30))
  rows.append((np.sqrt(np.mean(x*x)),np.max(np.abs(x)),bands))
 print('q',q,'orig rms/peak/bands',rows[0],'clone',rows[1],'banddiff',np.array(rows[0][2])-np.array(rows[1][2]))
