import sys,ctypes
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,VstMidiEvent,VstEvents,parse_patch,map_params,FONIC_VST3,analyze
from pedalboard import load_plugin
import numpy as np

def send_note(o,keep,delta=0,note=36):
 e=VstMidiEvent();e.type=1;e.byteSize=ctypes.sizeof(VstMidiEvent);e.deltaFrames=delta;e.midiData=bytes([0x90,note,127,0])
 arr=(VstMidiEvent*1)(e);ptrs=(ctypes.POINTER(VstMidiEvent)*2)(ctypes.pointer(arr[0]),ctypes.cast(None,ctypes.POINTER(VstMidiEvent)));events=VstEvents(1,0,ptrs)
 keep.append((arr,ptrs,events,e));o.dispatch(25,ptr=ctypes.cast(ctypes.pointer(events),ctypes.c_void_p))

def render_orig_multi(p,hits=8,gap=.45,tail=.2):
 sr=44100;block=512;total=int((hits*gap+tail)*sr);out=np.zeros((2,total),dtype=np.float32);keep=[]
 with MicrotonicVST2() as o:
  o.set_patch(p);inputs=(ctypes.POINTER(ctypes.c_float)*max(o.effect.numInputs,1))()
  # warmup 2048 samples
  for _ in range(4):
   n=block;raw=[(ctypes.c_float*n)() for _ in range(o.effect.numOutputs)];ptr=(ctypes.POINTER(ctypes.c_float)*o.effect.numOutputs)()
   for ch in range(o.effect.numOutputs):ptr[ch]=ctypes.cast(raw[ch],ctypes.POINTER(ctypes.c_float))
   o.effect.processReplacing(o.effect_ptr,inputs,ptr,n)
  pos=0;hit_positions=[]
  for h in range(hits):
   target=int(round(h*gap*sr/block))*block
   while pos<target:
    n=min(block,target-pos);raw=[(ctypes.c_float*n)() for _ in range(o.effect.numOutputs)];ptr=(ctypes.POINTER(ctypes.c_float)*o.effect.numOutputs)()
    for ch in range(o.effect.numOutputs):ptr[ch]=ctypes.cast(raw[ch],ctypes.POINTER(ctypes.c_float))
    o.effect.processReplacing(o.effect_ptr,inputs,ptr,n)
    for ch in range(2):out[ch,pos:pos+n]=np.frombuffer(ctypes.string_at(ctypes.addressof(raw[ch]),n*4),dtype=np.float32)
    pos+=n
   # put note in next full block
   n=block;raw=[(ctypes.c_float*n)() for _ in range(o.effect.numOutputs)];ptr=(ctypes.POINTER(ctypes.c_float)*o.effect.numOutputs)()
   for ch in range(o.effect.numOutputs):ptr[ch]=ctypes.cast(raw[ch],ctypes.POINTER(ctypes.c_float))
   send_note(o,keep)
   o.effect.processReplacing(o.effect_ptr,inputs,ptr,n)
   for ch in range(2):out[ch,pos:pos+n]=np.frombuffer(ctypes.string_at(ctypes.addressof(raw[ch]),n*4),dtype=np.float32)
   hit_positions.append(pos);pos+=n
  while pos<total:
   n=min(block,total-pos);raw=[(ctypes.c_float*n)() for _ in range(o.effect.numOutputs)];ptr=(ctypes.POINTER(ctypes.c_float)*o.effect.numOutputs)()
   for ch in range(o.effect.numOutputs):ptr[ch]=ctypes.cast(raw[ch],ctypes.POINTER(ctypes.c_float))
   o.effect.processReplacing(o.effect_ptr,inputs,ptr,n)
   for ch in range(2):out[ch,pos:pos+n]=np.frombuffer(ctypes.string_at(ctypes.addressof(raw[ch]),n*4),dtype=np.float32)
   pos+=n
  return out,np.array(hit_positions)+64

def render_clone_multi(p,hits=8,gap=.45,tail=.2):
 pl=load_plugin(str(FONIC_VST3))
 choices={"osc_waveform":["Sine","Triangle","Saw"],"pitch_mod_shape":["Decaying","Sine","Random"],"filter_mode":["LP","BP","HP"],"noise_env_shape":["Exponential","Linear","Clap"]}
 vals={"osc_waveform":int(p['oscWave']),"osc_freq":p['oscFreq'],"pitch_mod_shape":int(p['pitchModShape']),"pitch_mod_amount":p['pitchModAmt'],"pitch_mod_rate":p['pitchModRate'],"osc_attack":p['oscAttack'],"osc_decay":p['oscDecay'],"filter_mode":int(p['noiseFiltMode']),"filter_freq":p['noiseFiltFreq'],"filter_q":p['noiseQ'],"noise_env_shape":int(p['noiseEnvShape']),"noise_attack":p['noiseAttack'],"noise_decay":p['noiseDecay'],"noise_stereo":bool(round(p['noiseStereo'])),"mix":p['mix'],"eq_freq":p['eqFreq'],"eq_gain":p['eqGain'],"distort":p['distort'],"level":p['level'],"pan":p['pan'],"vel_osc":p['velOsc'],"vel_noise":p['velNoise'],"vel_mod":p['velMod']}
 for k,v in vals.items():setattr(pl,k,choices[k][v] if k in choices and k!='noise_stereo' else v)
 sr=44100;dur=hits*gap+tail;midi=[(bytes([0x90,60,127]),h*gap) for h in range(hits)]
 x=np.asarray(pl(midi,duration=dur,sample_rate=sr,num_channels=2,buffer_size=512,reset=True),dtype=np.float32)
 if x.ndim==1:x=np.stack([x,x])
 return x,(np.arange(hits)*gap*sr).astype(int)

def hit_metrics(x,starts,length=.35):
 n=int(length*44100);out=[]
 for s in starts:
  seg=x[:,s:s+n]
  if seg.shape[1]<n:break
  a=analyze(seg);out.append((a['peak_db'],a['rms_db']))
 return np.array(out)
if __name__=='__main__':
 p=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Percussion Patches\JN MetalGuiro.mtdrum'))
 for label,mods in [('full',{}),('noiseonly',{'mix':1,'distort':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':200,'noiseStereo':0})]:
  q=dict(p);q.update(mods)
  a,sa=render_orig_multi(q);b,sb=render_clone_multi(q)
  ma=hit_metrics(a,sa);mb=hit_metrics(b,sb)
  print(label,'orig peak/rms mean sd',np.round(ma.mean(0),2),np.round(ma.std(0),2),'clone',np.round(mb.mean(0),2),np.round(mb.std(0),2),'diffmean',np.round((mb-ma).mean(0),2))
  print(' rows o',np.round(ma,1));print(' rows c',np.round(mb,1))
