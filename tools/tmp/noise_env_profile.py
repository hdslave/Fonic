# windowed noise-envelope ratio original/clone for several decay settings
exec(open('tools/tmp/noise_psd_probe.py').read().split('plugin=load_plugin')[0])
from pedalboard import load_plugin
from ab_compare import FONIC_VST3
plugin=load_plugin(str(FONIC_VST3))
for shape in [0,1]:
 for dec in [100,316.227766,1000,3162.27766,10000]:
  p=copy.deepcopy(base);p.update({'noiseFiltMode':0,'noiseFiltFreq':20000,'noiseQ':.707,'noiseDecay':dec,'noiseEnvShape':shape,'noiseAttack':0})
  xs=[]
  for orig in [1,0]:
   if orig:
    with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=1.2,warmup=.2)
   else:z=render_fonic(p,1.2,127,warmup=.2,plugin=plugin)
   z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z
   xs.append(np.mean(z,0)[63:])
  vals=[]
  # rms in 20ms hops every 50ms
  for ms in [20,100,200,400,800,1100]:
   a=int(ms*44.1);b=a+882
   ro=np.sqrt(np.mean(xs[0][a:b]**2));rc=np.sqrt(np.mean(xs[1][a:b]**2))
   vals.append((ms,20*np.log10((ro+1e-9)/(rc+1e-9)),ro,rc))
  print('shape',shape,'dec',dec,'ratio dB',[(m,round(d,2)) for m,d,_,_ in vals],'rms oc',[(round(ro,4),round(rc,4)) for _,d,ro,rc in vals])
