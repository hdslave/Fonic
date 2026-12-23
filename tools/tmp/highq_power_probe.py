# stationary noise RMS vs very high BP Q
exec(open('tools/tmp/noise_psd_probe.py').read().split('plugin=load_plugin')[0])
from pedalboard import load_plugin
from ab_compare import FONIC_VST3
plugin=load_plugin(str(FONIC_VST3))
for fr in [1000,3000,10000]:
 print('fr',fr)
 for q in [20,100,300,1000,3000,10000]:
  p=copy.deepcopy(base);p.update({'noiseFiltMode':1,'noiseFiltFreq':fr,'noiseQ':q,'noiseDecay':10000})
  vals=[]
  for orig in [1,0]:
   if orig:
    with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=1.5,warmup=.2)
   else:z=render_fonic(p,1.5,127,warmup=.2,plugin=plugin)
   z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z
   x=np.mean(z,0)[int(.4*44100):int(1.2*44100)]
   vals.append(np.sqrt(np.mean(x*x)))
  print(q,'orig',round(vals[0],4),'clone',round(vals[1],4),'ratioDb',round(20*np.log10(vals[0]/vals[1]),2))
