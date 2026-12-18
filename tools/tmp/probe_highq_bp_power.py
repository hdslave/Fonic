# transient high-Q noise power sweep using repeated independent hits
src=open('tools/tmp/probe_repeated_lowend_more.py').read().split("hits=[0,.9")[0]
exec(src)
hits=[x*.9 for x in range(14)];seconds=13.4
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Pitched Patches\SC Bass Katalys.mtdrum'))
base.update({'mix':1,'distort':0,'eqGain':0,'noiseEnvShape':1,'noiseAttack':0,'noiseDecay':299.20628866,'oscDecay':10,'velNoise':0,'pan':0,'level':0,'noiseStereo':0,'noiseFiltMode':1})
print('mode freq q meanDb semDb origPower clonePower hitDeltas')
for mode in [1,0]:
 for fr in [65.406394,100,500]:
  for q in [1,3,10,30,100,300,1000,1678.80432189,3000]:
   p=copy.deepcopy(base);p.update({'noiseFiltMode':mode,'noiseFiltFreq':fr,'noiseQ':q})
   xo=render_original_multi(p,hits,seconds);xc=render_clone_multi(p,hits,seconds)
   ps=[]
   for t in hits:
    a=int(t*sr);b=int((t+.299)*sr)
    if b<len(xo) and b<len(xc):ps.append((np.mean(xo[a:b]**2),np.mean(xc[a:b]**2)))
   ds=np.array([10*np.log10(c/max(o,1e-18)) for o,c in ps])
   print(mode,round(fr,1),round(q,1),round(float(np.mean(ds)),2),round(float(np.std(ds,ddof=1)/np.sqrt(len(ds))),2),'%.3e'%np.mean([x[0] for x in ps]),'%.3e'%np.mean([x[1] for x in ps]),','.join(f'{x:.1f}' for x in ds[:8]))
