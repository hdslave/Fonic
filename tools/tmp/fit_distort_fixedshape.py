import pickle,numpy as np
from scipy.optimize import least_squares
D=pickle.load(open('analysis/distort_curves.pkl','rb'));x=D['x'];ds=np.array(sorted(D['ys']));Y=np.array([D['ys'][float(d)] for d in ds])
def softsign(u,rail,start,end):
 au=np.abs(u);sg=np.sign(u);out=np.empty_like(u)
 lin=au<=start;out[lin]=u[lin]
 over=au>=end;out[over]=sg[over]*rail
 mid=~(lin|over)
 if np.any(mid):
  t=(au[mid]-start)/(end-start);sm=t*t*(3-2*t)
  val=(1-sm)*au[mid]+sm*rail
  out[mid]=sg[mid]*val
 return out
def model(par):
 K,c,rp,rn,ps,pe,ns,ne=par
 out=[]
 for a in ds:
  drive=1+K*a**3;u=x*drive
  z=np.empty_like(u);pos=u>=0
  z[pos]=softsign(u[pos],rp,ps,pe);z[~pos]=softsign(u[~pos],rn,ns,ne)
  out.append(z*drive**(-c))
 return np.array(out)
def rr(par):return (model(par)-Y).ravel()*30
p0=[170,.5,.31,.131,.15,.35,.05,.18]
lb=[10,0,.2,.05,.02,.15,.01,.08];ub=[500,1.5,.8,.5,.4,.8,.3,.5]
r=least_squares(rr,p0,bounds=(lb,ub),max_nfev=20000)
P=model(r.x)
print('par',r.x,'rmse',np.sqrt(np.mean((P-Y)**2)))
for j,a in enumerate(ds):print(a,P[j].min(),P[j].max(),'orig',Y[j].min(),Y[j].max(),'mae',np.mean(abs(P[j]-Y[j])))
# print harmonic predictions quickly? no
