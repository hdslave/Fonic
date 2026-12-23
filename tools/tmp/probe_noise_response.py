import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from scipy.signal import welch
from scipy.optimize import least_squares
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'pitchModAmt':0,'noiseFiltMode':1})
plugin=load_plugin(str(FONIC_VST3))

def rbj_bp_mag2(f,f0,q):
    w0=2*np.pi*f0/sr; alpha=np.sin(w0)/(2*q); cw=np.cos(w0); a0=1+alpha
    b0=alpha/a0;b1=0;b2=-alpha/a0;a1=-2*cw/a0;a2=(1-alpha)/a0
    z=np.exp(2j*np.pi*f/sr)
    H=(b0+b1/z+b2/(z*z))/(1+a1/z+a2/(z*z))
    return np.abs(H)**2

def render_set(isorig,fr,q):
    p=copy.deepcopy(base);p.update({'noiseFiltFreq':fr,'noiseQ':q})
    outs=[]
    warmups=[.17,.43,.71] if isorig else [.17,.43]
    for warm in warmups:
        if isorig:
            orig.set_patch(p);z=orig.render(seconds=5,warmup=warm)
        else:z=render_fonic(p,5,127,warmup=warm,plugin=plugin)
        z=np.asarray(z,dtype=np.float32)
        if z.ndim>1:z=np.mean(z,axis=0)
        outs.append(z[44100:])
    ps=[]
    for x in outs:
        f,P=welch(x,sr,nperseg=8192,noverlap=4096,scaling='density')
        ps.append(P)
    return f,np.mean(ps,0)

def fit_response(f,P,fr):
    # fit log magnitude in a window around nominal center where measurements are strong;
    # crude but enough to identify effective frequency/q mapping.
    lo=max(40,fr/4); hi=min(20000,fr*4)
    mask=(f>=lo)&(f<=hi)&(P>np.max(P)*1e-5)
    ff=f[mask]; yy=np.log10(P[mask])
    def res(v):
        f0=np.exp(v[0]); q=np.exp(v[1]); gain=np.exp(v[2])
        return np.log10(gain*rbj_bp_mag2(ff,f0,q)+1e-30)-yy
    r=least_squares(res,[np.log(fr),np.log(10),0],bounds=([np.log(fr*.5),np.log(.05),-20],[np.log(fr*2),np.log(20000),20]))
    return np.exp(r.x[0]),np.exp(r.x[1]),np.exp(r.x[2]),np.sqrt(np.mean(r.fun*r.fun))

print('settings fit effective RBJ parameters from stationary noise PSD; rms in log10 power units')
with MicrotonicVST2() as orig:
 for fr in [1000,3000,10000]:
  for q in [20,100,300,1000,3000]:
   row=[]
   for isorig in [1,0]:
    f,P=render_set(isorig,fr,q)
    row.append((f,P,fit_response(f,P,fr)))
   fo,qo,go,eo=row[0][2]; fc,qc,gc,ec=row[1][2]
   # broadband ratio normalized around fit peak region
   print(fr,q,'orig',tuple(round(x,4) for x in row[0][2]),'clone',tuple(round(x,4) for x in row[1][2]),'qRatio',round(qo/qc,3),'fRatio',round(fo/fc,4))
