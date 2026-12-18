# Fit frequency-dependent PolyBLEP width slope against the original measurements.
import re, numpy as np
sr=44100

def polyblep(t,dt):
 if dt<=0:return 0
 if t<dt:
  x=t/dt;return x+x-x*x-1
 if t>1-dt:
  x=(t-1)/dt;return x*x+x+x+1
 return 0

def blamp(t,dt):
 if dt<=0:return 0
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

def gen(wave,f,slope,n=44100):
 phase=0;out=[];inc=f/sr
 for _ in range(n):
  phase=(phase+inc)%1
  dt=max(inc,1e-6)
  c=1+f/slope if slope else 1
  if wave==1:out.append(triwave(phase,min(max(dt*(c-.5),1e-6),.5)))
  else:out.append(1-2*phase+polyblep(phase,min(max(dt*c,1e-6),.5)))
 return np.array(out)

def estimate(x,fapprox):
 x=x[int(.25*sr):int(.75*sr)].astype(float);n=len(x);t=np.arange(n)/sr
 X=np.fft.rfft(x*np.hanning(n));fr=np.fft.rfftfreq(n,1/sr)
 lo=max(1,np.argmin(abs(fr-fapprox*.8)));hi=np.argmin(abs(fr-fapprox*1.2));j=lo+np.argmax(np.abs(X[lo:hi+1]))
 if 0<j<len(X)-1:
  ym,y0,yp=np.abs(X[j-1]),np.abs(X[j]),np.abs(X[j+1]);d=.5*(ym-yp)/(ym-2*y0+yp) if ym-2*y0+yp else 0
 else:d=0
 f0=fr[j]+d*(fr[1]-fr[0]);vals=[]
 for h in range(1,20):
  ff=f0*h
  if ff>21500:break
  c=np.exp(-2j*np.pi*ff*t);amp=2*abs(np.dot(x,c))/n;vals.append((h,ff,amp))
 return f0,vals

def rows_for(wave,slope):
 rows=[]
 for f0 in [300,500,1000,2000,3000,5000,8000,12000]:
  fest,vals=estimate(gen(wave,f0,slope),f0)
  if not vals:continue
  a0=vals[0][2]
  for h,ff,a in vals[1:]:
   ideal=h if wave==2 else h*h
   if wave==1 and h%2==0:continue
   rows.append((ff,20*np.log10(a*ideal/a0+1e-9),f0,h))
 return rows

def score(wave,slope):
 rows=rows_for(wave,slope)
 # original measurements parsed from final probe: each original row's individual relcorr entries
 txt=open('analysis/osc_harmonic_final.txt').read()
 sec=txt.split('\n saw' if wave==2 else '\n tri')[1]
 orig=[]
 for line in sec.splitlines():
  if line.startswith('MEDIAN'):break
  if ' orig ' not in line:continue
  m=re.search(r'relcorr \[(.*)\]',line)
  if not m:continue
  for ff,c in re.findall(r'\((\d+(?:\.\d+)?), (-?\d+(?:\.\d+)?)\)',m.group(1)):
   orig.append((float(ff),float(c)))
 errs=[]
 for ff,c in orig:
  near=[x[1] for x in rows if abs(x[0]-ff)<30]
  if near:errs.append(near[0]-c)
 return float(np.sqrt(np.mean(np.array(errs)**2))),float(np.mean(errs)),len(errs),rows
for wave,name in [(2,'saw'),(1,'tri')]:
 print(name)
 for slope in [4000,5000,6300,8000,10000,14000,20000,1e9]:
  print(slope,score(wave,slope)[:3])
