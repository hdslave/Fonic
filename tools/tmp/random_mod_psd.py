exec(open('tools/tmp/random_mod_probe.py').read().split("print('rate who")[0])
print('rate who PSDdB at 10/30/100/300/1k/3k/10k (relative total)')
with MicrotonicVST2() as o:
 for rate in [100,1000,5000,20000]:
  p=copy.deepcopy(base);p['pitchModRate']=rate
  o.set_patch(p);ref=o.render(seconds=.6)
  cl=render_fonic(p,.6,127);cl=np.asarray(cl,dtype=np.float32);cl=np.stack([cl,cl]) if cl.ndim==1 else cl
  for tag,x in [('orig',ref),('clon',cl)]:
   f=instfreq(x)[441:-441];semi=12*np.log2(np.maximum(f,1)/500.0);semi-=np.mean(semi)
   ff,P=welch(semi,44100,nperseg=16384)
   vals=[]
   for q in [10,30,100,300,1000,3000,10000]:
    ix=np.argmin(abs(ff-q));vals.append(10*np.log10(P[ix]/np.trapz(P,ff)+1e-20)+30)
   print(rate,tag,' '.join(f'{v:+.1f}' for v in vals))
