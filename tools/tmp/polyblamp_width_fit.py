# fit widened PolyBLAMP correction against measured original triangle harmonic rolloff
import numpy as np
target={1000:-.0,3000:-.1,5000:-.3,7000:-.4,9000:-.8,11000:-.9,13000:-1.6,15000:-3.8,17000:-2.7,19000:-2.8}
def blamp(t,dt):
 if t<dt:
  x=t/dt-1;return -x*x*x/3
 if t>1-dt:
  x=(t-1)/dt+1;return x*x*x/3
 return 0
def triwave(ph,dt):
 t1=(ph+.25)%1;t2=(ph+.75)%1
 y=ph*4
 if y>=3:y-=4
 elif y>1:y=2-y
 return y+4*dt*(blamp(t1,dt)-blamp(t2,dt))
def corr(width,f0=1000,n=44100*2):
 sr=44100;inc=f0/sr;dt=inc*width;ph=0;x=[]
 for i in range(n):
  ph=(ph+inc)%1;x.append(triwave(ph,dt))
 x=np.array(x[1000:]);t=np.arange(len(x))/sr;vals=[]
 for h in range(1,25):
  ff=f0*h
  if ff>21500:break
  z=np.exp(-2j*np.pi*ff*t);amp=2*abs(np.dot(x,z))/len(x);vals.append((h,ff,amp))
 a0=vals[0][2]
 return {ff:20*np.log10(a*h*h/a0+1e-12) for h,ff,a in vals[1:] if h%2}
for width in [.7,1,1.2,1.4]:
 rows=[]
 for f0 in [300,500,1000,2000,3000,5000]:rows += list(corr(width,f0).items())
 dif=[]
 for tf,tv in target.items():
  xs=[c for ff,c in rows if abs(ff-tf)<700]
  if xs:dif.append((tf,float(np.median(xs))-tv))
 print(width,'mae',round(np.mean([abs(x[1]) for x in dif]),2),'diffs',[(a,round(b,1)) for a,b in dif])
 print('f5000',[(round(ff),round(c,1)) for ff,c in corr(width,5000).items()])
