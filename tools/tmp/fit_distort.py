import pickle,numpy as np
from scipy.optimize import least_squares
D=pickle.load(open('analysis/distort_curves.pkl','rb'));x=D['x'];ds=np.array(sorted(D['ys']))
Y=np.array([D['ys'][float(d)] for d in ds])
# use all samples; model anchors at ds, first two low rails free but expected high
anchors=ds

def interp(a,vals):return np.interp(a,anchors,vals)
def soft(u,rail,start,end):
 # finite cubic knee, slope 1 at start, slope 0 at end
 au=np.abs(u)
 out=np.empty_like(u)
 lin=au<=start
 out[lin]=u[lin]
 over=au>=end
 sgn=np.sign(u)
 out[over]=sgn[over]*rail
 mid=~(lin|over)
 if np.any(mid):
  t=(au[mid]-start)/(end-start)
  # quintic smoothstep slope endpoints: linear extrapolation compressed into remaining rail delta
  # use smoothstep blend between linear continuation and rail; choose end where they meet approximately
  sm=t*t*(3-2*t)
  val=(1-sm)*au[mid]+sm*rail
  out[mid]=sgn[mid]*val
 return out

def model(par):
 K=par[0];rpv=par[1:8];rnv=par[8:15];ps,pe,ns,ne=par[15:19]
 pred=[]
 for j,a in enumerate(ds):
  drive=1+K*a**3;u=x*drive
  y=np.empty_like(u);pos=u>=0
  y[pos]=soft(u[pos],interp(a,rpv),ps,pe)
  y[~pos]=soft(u[~pos],interp(a,rnv),ns,ne)
  pred.append(y)
 return np.array(pred)
def resid(par):
 # bounds enforced outer; weight all equally
 return (model(par)-Y).ravel()*30
p0=np.array([170,.6,.5,.42,.346,.315,.310,.307,.5,.3,.2,.146,.132,.131,.129,.12,.38,.06,.18])
lb=[50]+[.25]*7+[.1]*7+[.02,.2,.01,.08]
ub=[300]+[1]*14+[.3,.8,.2,.5]
r=least_squares(resid,p0,bounds=(lb,ub),verbose=0,max_nfev=20000)
print('success',r.success,'cost',r.cost,'rmse',np.sqrt(np.mean((model(r.x)-Y)**2)))
print('K',r.x[0],'rp',r.x[1:8],'rn',r.x[8:15],'knees',r.x[15:19])
for j,a in enumerate(ds):
 pred=model(r.x)[j];print(a,'minmax pred',pred.min(),pred.max(),'orig',Y[j].min(),Y[j].max(),'mae',np.mean(abs(pred-Y[j])))
