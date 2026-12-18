# repeated-hit noise-only time-window power; averages power rather than waveforms
src=open('tools/tmp/probe_repeated_lowend_more.py').read().split("hits=[0,.9")[0]
exec(src)
hits=[0,.9,1.8,2.7,3.6,4.5];seconds=5.3
windows=[(0,5),(5,10),(10,20),(20,30),(30,50),(50,75),(75,100),(100,150),(150,200),(200,300),(300,500)]
print('patch windowMs origDb cloneDb deltaDb n')
for name in ['SC BD March','RD HKick1','SC BD Turbine']:
 base=map_params(parse_patch(rf'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\{name}.mtdrum'))
 base['mix']=1;base['distort']=0;base['eqGain']=0
 xo=render_original_multi(base,hits,seconds);xc=render_clone_multi(base,hits,seconds)
 for lo,hi in windows:
  ps=[]
  for t in hits:
   a=int((t+lo/1000)*sr);b=int((t+hi/1000)*sr)
   if b<=len(xo) and b<=len(xc):ps.append((np.mean(xo[a:b]**2),np.mean(xc[a:b]**2)))
  po=np.mean([x[0] for x in ps]);pc=np.mean([x[1] for x in ps])
  print(name,lo,hi,round(10*np.log10(po+1e-18),2),round(10*np.log10(pc+1e-18),2),round(10*np.log10(pc/max(po,1e-18)),2),len(ps))
