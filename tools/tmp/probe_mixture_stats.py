# per-hit low-band power statistics for original vs clone; detects real mixture imbalance beyond noise randomness
src=open('tools/tmp/probe_repeated_lowend_more.py').read().split("hits=[0,.9")[0]
exec(src)
hits=[x*.9 for x in range(20)];seconds=18.8
print('patch variant band meanDb semDb minmaxDb hitDeltas')
for name in ['SC BD March','RD HKick1','SC BD Turbine']:
 base=map_params(parse_patch(rf'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\{name}.mtdrum'))
 variants=[]
 p=copy.deepcopy(base);p['mix']=1;p['distort']=0;p['eqGain']=0;variants.append(('noise',p))
 p=copy.deepcopy(base);p['distort']=0;variants.append(('nodist',p))
 p=copy.deepcopy(base);p['mix']=0;p['distort']=0;p['eqGain']=0;variants.append(('osc',p))
 variants.append(('full',copy.deepcopy(base)))
 for label,p in variants:
  xo=render_original_multi(p,hits,seconds);xc=render_clone_multi(p,hits,seconds)
  for bi,(lo,hi) in enumerate([(20,40),(40,80),(80,160)]):
   ds=[]
   for t in hits:
    a=int(t*sr);b=int((t+.75)*sr)
    po=bandpower(xo[a:b],lo,hi);pc=bandpower(xc[a:b],lo,hi)
    ds.append(10*np.log10(pc/max(po,1e-18)))
   ds=np.array(ds);sem=float(np.std(ds,ddof=1)/np.sqrt(len(ds)))
   print(name,label,f'{lo}-{hi}',round(float(np.mean(ds)),2),round(sem,2),round(float(np.min(ds)),2),round(float(np.max(ds)),2),','.join(f'{x:.1f}' for x in ds[:10]))
