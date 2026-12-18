import numpy as np
sr=44100;os=8
def blamp(t,dt):
 if t<dt:
  x=t/dt-1;return -x*x*x/3
 if t>1-dt:
  x=(t-1)/dt+1;return x*x*x/3
 return 0
def triwave(ph,dt):
 t1=(ph+.25)%1;t2=(ph+.75)%1;y=ph*4
 if y>=3:y-=4
 elif y>1:y=2-y
 return y+4*dt*(blamp(t1,dt)-blamp(t2,dt))
def render(f,w,n=4410):
 inc=f/(sr*os);phase=0.;out=[];dt=max(1e-6,min(.5,inc*os*w))
 for i in range(n):
  s=0
  for k in range(os):
   phase=(phase+inc)%1;s+=triwave(phase,dt)
  out.append(s/os)
 return np.array(out)
def corr(x,f):
 x=x[1000:];t=np.arange(len(x))/sr;vals=[]
 for h in range(1,10,2):
  if f*h>21500:break
  vals.append((h,2*abs(np.dot(x,np.exp(-2j*np.pi*f*h*t)))/len(x)))
 return [(h,20*np.log10(a*h*h/vals[0][1]+1e-12)) for h,a in vals[1:]]
target={1000:{3:-.1,5:-.2,7:-.3},2000:{3:-.3,5:-1.0,7:-1.9},3000:{3:-1.2,5:-3.8,7:-7.8},5000:{3:-5.5}}
for f in target:
 best=None
 for w in np.linspace(0,2,201):
  got=dict(corr(render(f,w),f));err=sum((got.get(h,0)-v)**2 for h,v in target[f].items())/len(target[f])
  if best is None or err<best[0]:best=(err,w,got)
 print('f',f,'bestw',round(best[1],3),'rmse',round(best[0]**.5,2),'got',[(h,round(best[2].get(h,999),1)) for h in target[f]],'target',list(target[f].values()))
