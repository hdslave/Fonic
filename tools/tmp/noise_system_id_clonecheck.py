# validate the system-identification method against the clone's known RBJ filter
exec(open('tools/tmp/noise_system_id.py').read().split("print('mode f q")[0])
from pedalboard import load_plugin
from ab_compare import render_fonic,FONIC_VST3
plugin=load_plugin(str(FONIC_VST3))
def render_clone(p):
 z=render_fonic(p,3.0,127,warmup=0.0,plugin=plugin)
 z=np.asarray(z,dtype=np.float32)
 if z.ndim>1:z=np.mean(z,0)
 return z

def measure_clone(mode,f0,q):
 pr=copy.deepcopy(base);pr.update({'noiseFiltMode':0,'noiseFiltFreq':20000,'noiseQ':.707})
 pt=copy.deepcopy(base);pt.update({'noiseFiltMode':mode,'noiseFiltFreq':f0,'noiseQ':q})
 x=env_correct(render_clone(pr));y=env_correct(render_clone(pt));n=min(len(x),len(y),int(2.5*sr));x=x[:n];y=y[:n]
 nper=8192
 fr,Pxx=csd(x,x,sr,nperseg=nper,noverlap=nper//2);fr,Pxy=csd(x,y,sr,nperseg=nper,noverlap=nper//2)
 return fr,Pxy/Pxx
for mode,mname,hi in [(0,'LP',300),(1,'BP',500),(2,'HP',500)]:
 for f0,q in [(60.3,3.09),(100,10)]:
  fr,H=measure_clone(mode,f0,q);coef=fit_biquad(fr,H,15,hi);z,p,ff,qq=summarize(coef)
  print(mname,f0,q,'coef',np.round(coef,8).tolist(),'zeros',np.round(z,5).tolist())
  br,ar=rbj(mode,f0,q);print(' ideal',np.round(np.r_[br,ar[1:]],8).tolist(),'zeros',np.round(np.roots(br),5).tolist())
