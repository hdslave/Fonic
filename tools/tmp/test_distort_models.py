import pickle,numpy as np
from scipy.optimize import least_squares
D=pickle.load(open('analysis/distort_curves.pkl','rb'));x=D['x'];ds=np.array(sorted(D['ys']));Y=np.array([D['ys'][float(d)] for d in ds])
def liblo(x,drive):
 gain=1-drive/30;clip=(1+np.sqrt((drive+3)/drive))/3;dc=(-2/27)*drive+(-9/27)
 xc=np.clip(x-1/3,-clip,clip)
 return (xc*(drive*(np.abs(xc)-xc*xc)+1)-dc)*gain
def strong(x,drive):
 xc=np.clip(x*drive-1/3,-1,1)
 return xc*(np.abs(xc)-xc*xc+1)+11/27
def model(par):
 pre,gain,blendexp=par
 out=[]
 for j,a in enumerate(ds):
  drive=200*a**3;xx=x*pre
  if drive<1:
   z=liblo(xx,drive)
  else:z=strong(xx,drive)
  # optionally crossfade clean based on amount
  z=(1-a**blendexp)*xx*gain + a**blendexp*z*gain
  out.append(z)
 return np.array(out)
for blend in [False,True]:
 def rr(par):return (model(par if blend else np.r_[par,1])-Y).ravel()*30
 p0=[3,.22,.5] if blend else [3,.22]
 lb=[.1,.05,0] if blend else [.1,.05];ub=[10,1,3] if blend else [10,1]
 r=least_squares(rr,p0,bounds=(lb,ub),max_nfev=20000)
 par=r.x if blend else np.r_[r.x,1]
 P=model(par)
 print('blend',blend,'par',par,'rmse',np.sqrt(np.mean((P-Y)**2)))
 for j,a in enumerate(ds):print(a,P[j].min(),P[j].max(),'orig',Y[j].min(),Y[j].max(),'mae',np.mean(abs(P[j]-Y[j])))
