import sys,copy,ctypes
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3,VstMidiEvent,VstEvents,EventPtrs,clamp
sr=44100

def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)

def render_original_multi(p,hit_times,seconds,warmup=.1):
 with MicrotonicVST2() as v:
  v.set_patch(p)
  total=int(sr*seconds);out=np.zeros((2,total),dtype=np.float32)
  inputs=(ctypes.POINTER(ctypes.c_float)*max(v.effect.numInputs,1))()
  def process_block(n,pos):
   raw=[(ctypes.c_float*n)() for _ in range(v.effect.numOutputs)]
   ptrs=(ctypes.POINTER(ctypes.c_float)*v.effect.numOutputs)()
   for ch in range(v.effect.numOutputs):ptrs[ch]=ctypes.cast(raw[ch],ctypes.POINTER(ctypes.c_float))
   v.effect.processReplacing(v.effect_ptr,inputs,ptrs,n)
   return raw
  # warmup silence
  pos=0;warm=int(sr*warmup)
  while pos<warm:
   n=min(v.block_size,warm-pos);process_block(n,pos);pos+=n
  # hits with sample-accurate event insertion
  hit_samples=[int(t*sr) for t in hit_times];hit_i=0;pos=0
  while pos<total:
   n=min(v.block_size,total-pos)
   while hit_i<len(hit_samples) and pos<=hit_samples[hit_i]<pos+n:
    ev=VstMidiEvent();ev.type=1;ev.byteSize=ctypes.sizeof(VstMidiEvent);ev.deltaFrames=hit_samples[hit_i]-pos
    ev.midiData=bytes([0x90,36,127,0]);ep=ctypes.pointer(ev);evs=VstEvents(1,0,EventPtrs(ep,ctypes.cast(None,ctypes.POINTER(VstMidiEvent))))
    v.dispatch(25,ptr=ctypes.cast(ctypes.pointer(evs),ctypes.c_void_p));hit_i+=1
   raw=process_block(n,pos)
   for ch in range(2):out[ch,pos:pos+n]=np.frombuffer(ctypes.string_at(ctypes.addressof(raw[ch]),n*4),dtype=np.float32)
   pos+=n
  return np.mean(out,0)[63:]

def render_clone_multi(p,hit_times,seconds,warmup=.1,plugin=None):
 # easiest correct route: pedalboard accepts all note-ons directly; duplicate parameter setup from render_fonic
 if plugin is None:plugin=load_plugin(str(FONIC_VST3))
 choices={"osc_waveform":["Sine","Triangle","Saw"],"pitch_mod_shape":["Decaying","Sine","Random"],"filter_mode":["LP","BP","HP"],"noise_env_shape":["Exponential","Linear","Clap"],"noise_stereo":["Off","On"]}
 values={"osc_waveform":int(p["oscWave"]),"osc_freq":p["oscFreq"],"pitch_mod_shape":int(p["pitchModShape"]),"pitch_mod_amount":p["pitchModAmt"],"pitch_mod_rate":p["pitchModRate"],"osc_attack":p["oscAttack"],"osc_decay":p["oscDecay"],"filter_mode":int(p["noiseFiltMode"]),"filter_freq":p["noiseFiltFreq"],"filter_q":p["noiseQ"],"noise_env_shape":int(p["noiseEnvShape"]),"noise_attack":p["noiseAttack"],"noise_decay":p["noiseDecay"],"noise_stereo":int(round(p["noiseStereo"])),"mix":p["mix"],"eq_freq":p["eqFreq"],"eq_gain":p["eqGain"],"distort":p["distort"],"level":p["level"],"pan":p["pan"],"vel_osc":p["velOsc"],"vel_noise":p["velNoise"],"vel_mod":p["velMod"]}
 for k,vv in values.items():setattr(plugin,k,bool(vv) if k=="noise_stereo" else (choices[k][vv] if k in choices else vv))
 midi=[(bytes([0x90,60,127]),warmup+t) for t in hit_times]
 z=plugin(midi,duration=seconds+warmup,sample_rate=sr,num_channels=2,buffer_size=512,reset=True)
 return mono(z)[:,] if False else mono(z)[int(sr*warmup):]

def bandpower(x,lo,hi):
 n=len(x);X=np.fft.rfft(x);fr=np.fft.rfftfreq(n,1/sr);m=(fr>=lo)&(fr<hi)
 return np.sum(abs(X[m])**2)/(n*n)

def hit_metrics(x,hit_times):
 vals=[]
 for t in hit_times:
  a=int(t*sr);b=int((t+.75)*sr)
  if b<=len(x):vals.append([bandpower(x[a:b],lo,hi) for lo,hi in [(20,40),(40,80),(80,160)]])
 return np.mean(np.array(vals),axis=0)

hits=[0,.9,1.8,2.7,3.6,4.5];seconds=5.3
print('patch variant d20-40 d40-80 d80-160 hitPowersO/C')
for name in ['SC BD March','RD HKick1','SC BD Turbine']:
 base=map_params(parse_patch(rf'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\{name}.mtdrum'))
 variants=[]
 p=copy.deepcopy(base);p['mix']=1;p['distort']=0;p['eqGain']=0;variants.append(('noise',p))
 p=copy.deepcopy(base);p['distort']=0;variants.append(('nodist',p))
 p=copy.deepcopy(base);p['mix']=0;p['distort']=0;p['eqGain']=0;variants.append(('osc',p))
 variants.append(('full',copy.deepcopy(base)))
 for label,p in variants:
  xo=render_original_multi(p,hits,seconds);xc=render_clone_multi(p,hits,seconds)
  ao=hit_metrics(xo,hits);ac=hit_metrics(xc,hits)
  print(name,label,*[round(10*np.log10(c/max(o,1e-18)),2) for o,c in zip(ao,ac)],'raw', ['%.1e/%.1e'%(o,c) for o,c in zip(ao,ac)])
