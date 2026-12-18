import pickle,numpy as np
from scipy.optimize import least_squares
D=pickle.load(open('analysis/distort_curves.pkl','rb'));x=D['x'];ds=np.array(sorted(D['ys']));Y=np.array([D['ys'][float(d)] for d in ds])
def shape(par,mode=0):
 K,pre=par[:2];gains=par[2:]
 out=[]
 for j,a in enumerate(ds):
  drive=K*a**3
  xc=np.clip(x*pre*drive-1/3,-1,1)
  z=xc*(np.abs(xc)-xc*xc+1)+11/27
  out.append(z*gains[j])
 return np.array(out)
def res(par):return (shape(par)-Y).ravel()*30
p0=np.r_[170,1,np.full(len(ds),.22)]
r=least_squares(res,p0,bounds=([10,.1,0,0,0,0,0,0,0],[500,5,1,1,1,1,1,1,1]),max_nfev=20000)
print('rmse',np.sqrt(np.mean((shape(r.x)-Y)**2)),'K pre',r.x[:2],'gains',r.x[2:])
for j,a in enumerate(ds):
 P=shape(r.x)[j];print(a,P.min(),P.max(),'orig',Y[j].min(),Y[j].max(),'mae',np.mean(abs(P-Y[j])))
# try gains fixed constant
p02=np.r_[170,1,.22]
def shape2(par):
 K,pre,g=par
 return shape(np.r_[K,pre,np.full(len(ds),g)])
def res2(par):return (shape2(par)-Y).ravel()*30
r2=least_squares(res2,p02,bounds=([10,.1,.05],[500,5,.5]),max_nfev=20000)
print('fixed rmse',np.sqrt(np.mean((shape2(r2.x)-Y)**2)),'par',r2.x)
for j,a in enumerate(ds):
 P=shape2(r2.x)[j];print('fixed',a,P.min(),P.max(),'orig',Y[j].min(),Y[j].max(),'mae',np.mean(abs(P-Y[j])))
