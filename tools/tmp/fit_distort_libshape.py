import pickle,numpy as np
from scipy.optimize import least_squares
D=pickle.load(open('analysis/distort_curves.pkl','rb'));x=D['x'];ds=np.array(sorted(D['ys']));Y=np.array([D['ys'][float(d)] for d in ds])
def model(par):
 K,c,G,power,plus=par
 out=[]
 for a in ds:
  drive=plus+K*a**power
  xc=np.clip(x*drive-1/3,-1,1)
  z=xc*(np.abs(xc)-xc*xc+1)+11/27
  out.append(z*G*drive**(-c))
 return np.array(out)
def rr(par):return (model(par)-Y).ravel()*30
p0=[170,.5,.22,3,0]
lb=[10,0,.05,1,0];ub=[500,1.5,.5,5,5]
r=least_squares(rr,p0,bounds=(lb,ub),max_nfev=20000)
P=model(r.x)
print('par K,c,G,power,plus',r.x,'rmse',np.sqrt(np.mean((P-Y)**2)))
for j,a in enumerate(ds):print(a,P[j].min(),P[j].max(),'orig',Y[j].min(),Y[j].max(),'mae',np.mean(abs(P[j]-Y[j])))
