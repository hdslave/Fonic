# fit widened polyBLEP correction against measured original harmonic rolloff
import numpy as np
# target median corrections measured from original saw
target={1000:-.1,3000:-.3,5000:-.6,7000:-1.2,9000:-2.1,11000:-3.4,13000:-4.2,15000:-7.4,17000:-8.2,19000:-11.8}
def polyblep(t,dt):
 if t<dt:
  x=t/dt;return x+x-x*x-1
 if t>1-dt:
  x=(t-1)/dt;return x*x+x+x+1
 return 0
def corr(width,f0=1000,n=44100*2):
 sr=44100;dt=f0/sr*width;inc=f0/sr
 ph=0.;x=[]
 # discard settle not needed periodic
 for i in range(n):
  ph=(ph+inc)%1
  x.append(1-2*ph+polyblep(ph,dt))
 x=np.array(x[1000:])
 t=np.arange(len(x))/sr
 vals=[]
 for h in range(1,25):
  ff=f0*h
  if ff>21500:break
  z=np.exp(-2j*np.pi*ff*t);amp=2*abs(np.dot(x,z))/len(x);vals.append((h,ff,amp))
 a0=vals[0][2]
 return {ff:20*np.log10(a*h/a0+1e-12) for h,ff,a in vals[1:]}
# collect correction by nearest target freq using several fundamentals, like measurement
for width in [1,1.5,2,2.5,3,4]:
 rows=[]
 for f0 in [500,1000,2000,3000,5000]:
  cs=corr(width,f0)
  rows += list(cs.items())
 print('width',width)
 err=[]
 for tf,tv in target.items():
  xs=[]
  for ff,c in rows:
   if abs(ff-tf)<700:xs.append(c)
  if xs:
   med=float(np.median(xs));err.append(abs(med-tv));print(tf,round(med,1),'target',tv,'diff',round(med-tv,1))
 print('mae',round(np.mean(err),2))
