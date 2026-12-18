exec(open('tools/tmp/random_mod_probe.py').read().split("print('rate who")[0])
print('rate PSDdB avg8 at 10/30/100/300/1k/3k/10k (relative total)')
for rate in [100,1000,5000]:
 ps=[]
 for rep in range(8):
  p=copy.deepcopy(base);p['pitchModRate']=rate
  with MicrotonicVST2() as o:
   o.set_patch(p);x=o.render(seconds=.6)
  f=instfreq(x)[441:-441];semi=12*np.log2(np.maximum(f,1)/500.0);semi-=np.mean(semi)
  ff,P=welch(semi,44100,nperseg=16384);ps.append(P)
 P=np.mean(ps,0)
 vals=[]
 for q in [10,30,100,300,1000,3000,10000]:
  ix=np.argmin(abs(ff-q));vals.append(10*np.log10(P[ix]/np.trapz(P,ff)+1e-20)+30)
 print(rate,' '.join(f'{v:+.1f}' for v in vals))
