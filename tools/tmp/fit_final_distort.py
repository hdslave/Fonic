import pickle,numpy as np
from scipy.optimize import least_squares
D=pickle.load(open('analysis/distort_curves.pkl','rb'));x=D['x'];ds=np.array(sorted(D['ys']));Y=np.array([D['ys'][float(d)] for d in ds])
def core(xx,drv):
 if drv<1:
  gain=1-drv/30;clip=(1+np.sqrt((drv+3)/drv))/3;dc=(-2/27)*drv+(-9/27)
  xc=np.clip(xx-1/3,-clip,clip)
  return (xc*(drv*(np.abs(xc)-xc*xc)+1)-dc)*gain
 xc=np.clip(xx*drv-1/3,-1,1)
 z=xc*(np.abs(xc)-xc*xc+1)+11/27
 return z*(8/11+(3/11)/drv)
def model(par):
 K,p,pre=par
 return np.array([core(x*pre,K*a**p)*.303 for a in ds])
def rr(par):return (model(par)-Y).ravel()*30
for p0 in [[170,3,1/.303],[200,3,1/.303],[170,3.2,1/.303]]:
 r=least_squares(rr,p0,bounds=([50,2,2],[400,5,5]),max_nfev=10000)
 P=model(r.x)
 print('par K,p,pre',r.x,'rmse',np.sqrt(np.mean((P-Y)**2)))
 for j,a in enumerate(ds):print(a,P[j].min(),P[j].max(),'orig',Y[j].min(),Y[j].max(),'mae',np.mean(abs(P[j]-Y[j])))
