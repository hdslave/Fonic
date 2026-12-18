# Katalys high-Q noise: time profile, spectrum, decomposition
src=open('tools/tmp/probe_repeated_lowend_more.py').read().split("hits=[0,.9")[0]
exec(src)
hits=[x*.9 for x in range(10)];seconds=9.8
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Pitched Patches\SC Bass Katalys.mtdrum'))
print('params', {k:base[k] for k in ['noiseFiltMode','noiseFiltFreq','noiseQ','noiseEnvShape','noiseAttack','noiseDecay','mix','distort','eqGain','oscFreq','oscDecay']})
windows=[(0,5),(5,10),(10,20),(20,30),(30,50),(50,75),(75,100),(100,150),(150,200),(200,300),(300,400),(400,500),(500,700),(700,850)]
variants=[]
p=copy.deepcopy(base);p['mix']=1;p['distort']=0;p['eqGain']=0;variants.append(('noise',p))
p=copy.deepcopy(base);p['distort']=0;variants.append(('nodist',p))
p=copy.deepcopy(base);p['mix']=0;p['distort']=0;p['eqGain']=0;variants.append(('osc',p))
variants.append(('full',copy.deepcopy(base)))
for label,p in variants:
 xo=render_original_multi(p,hits,seconds);xc=render_clone_multi(p,hits,seconds)
 print('\n',label,'window orig clone delta sem?')
 for lo,hi in windows:
  ps=[]
  for t in hits:
   a=int((t+lo/1000)*sr);b=int((t+hi/1000)*sr)
   if b<len(xo) and b<len(xc):ps.append((np.mean(xo[a:b]**2),np.mean(xc[a:b]**2)))
  po=np.mean([x[0] for x in ps]);pc=np.mean([x[1] for x in ps])
  ds=np.array([10*np.log10(c/max(o,1e-18)) for o,c in ps])
  print(lo,hi,round(10*np.log10(po+1e-18),2),round(10*np.log10(pc+1e-18),2),round(float(np.mean(ds)),2),round(float(np.std(ds,ddof=1)/np.sqrt(len(ds))),2),round(float(np.min(ds)),1),round(float(np.max(ds)),1))
 print(label,'band mean sem min max')
 for lo,hi in [(20,40),(40,80),(80,160)]:
  ds=[]
  for t in hits:
   a=int(t*sr);b=int((t+.75)*sr)
   po=bandpower(xo[a:b],lo,hi);pc=bandpower(xc[a:b],lo,hi);ds.append(10*np.log10(pc/max(po,1e-18)))
  ds=np.array(ds);print(lo,hi,round(float(np.mean(ds)),2),round(float(np.std(ds,ddof=1)/np.sqrt(len(ds))),2),round(float(np.min(ds)),1),round(float(np.max(ds)),1))
