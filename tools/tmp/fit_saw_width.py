import numpy as np
sr=44100;os=8

def polyblep(t,dt):
 if t<dt:
  x=t/dt;return x+x-x*x-1
 if t>1-dt:
  x=(t-1)/dt;return x*x+x+x+1
 return 0

def render(f,w,n=4410):
 inc=f/(sr*os);phase=0.;out=[];dt=max(1e-6,min(.5,inc*os*w))
 for i in range(n):
  s=0
  for k in range(os):
   phase=(phase+inc)%1
   s+=1-2*phase+polyblep(phase,dt)
  out.append(s/os)
 return np.array(out)
def corr(x,f):
 x=x[1000:];t=np.arange(len(x))/sr;vals=[]
 for h in range(1,10):
  if f*h>21500:break
  vals.append((h,2*abs(np.dot(x,np.exp(-2j*np.pi*f*h*t)))/len(x)))
 return [(h,20*np.log10(a*h/vals[0][1]+1e-12)) for h,a in vals[1:]]
target={1000:{2:-.1,3:-.2,4:-.3,5:-.5,6:-.7,7:-1.0,8:-1.3},2000:{2:-.3,3:-.9,4:-1.6,5:-2.6,6:-3.8,7:-5.4,8:-7.2},3000:{2:-.9,3:-2.4,4:-4.6,5:-7.6,6:-11.6,7:-17.3},5000:{2:-5.8,3:-12.0,4:-22.9},8000:{2:-22.2}}
for f in target:
 best=None
 for w in np.linspace(0,3,301):
  got=dict(corr(render(f,w),f));err=sum((got.get(h,0)-v)**2 for h,v in target[f].items())/len(target[f])
  if best is None or err<best[0]:best=(err,w,got)
 print('f',f,'bestw',round(best[1],3),'rmse',round(best[0]**.5,2),'got',[(h,round(best[2].get(h,999),1)) for h in target[f]],'target',list(target[f].values()))
