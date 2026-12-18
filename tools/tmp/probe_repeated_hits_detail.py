# load functions by executing repeated probe up to its print loop
src=open('tools/tmp/probe_repeated_lowend.py').read().split("hits=[0,.9")[0]
exec(src)
hits=[0,.9,1.8,2.7,3.6,4.5];seconds=5.3
print('patch hit d20-40 d40-80 d80-160')
for name in ['SC BD March','RD HKick1','SC BD Turbine']:
 base=map_params(parse_patch(rf'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\{name}.mtdrum'))
 base['mix']=1;base['distort']=0;base['eqGain']=0
 xo=render_original_multi(base,hits,seconds);xc=render_clone_multi(base,hits,seconds)
 for hi,t in enumerate(hits):
  a=int(t*sr);b=int((t+.75)*sr)
  ds=[]
  for lo,up in [(20,40),(40,80),(80,160)]:
   ds.append(10*np.log10(bandpower(xc[a:b],lo,up)/max(bandpower(xo[a:b],lo,up),1e-18)))
  print(name,hi,*[round(x,2) for x in ds])
