import sys,ctypes
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,VstMidiEvent,VstEvents,parse_patch,map_params
import numpy as np

KEEP=[]
def send_note(o,delta=0):
 e=VstMidiEvent();e.type=1;e.byteSize=ctypes.sizeof(VstMidiEvent);e.deltaFrames=delta;e.midiData=bytes([0x90,36,127,0])
 arr=(VstMidiEvent*1)(e);ptrs=(ctypes.POINTER(VstMidiEvent)*2)(ctypes.pointer(arr[0]),ctypes.cast(None,ctypes.POINTER(VstMidiEvent)));events=VstEvents(1,0,ptrs)
 KEEP.append((arr,ptrs,events,e))
 o.dispatch(25,ptr=ctypes.cast(ctypes.pointer(events),ctypes.c_void_p))

def render_two(o,p,gap=.2,seconds=.5,warmup=.05):
 o.set_patch(p);sr=int(o.sample_rate);total=int(sr*seconds);out=np.zeros((2,total),dtype=np.float32)
 inputs=(ctypes.POINTER(ctypes.c_float)*max(o.effect.numInputs,1))()
 def process(n,dest=None,pos=0,note=False):
  raw=[(ctypes.c_float*n)() for _ in range(o.effect.numOutputs)];ptr=(ctypes.POINTER(ctypes.c_float)*o.effect.numOutputs)()
  for ch in range(o.effect.numOutputs):ptr[ch]=ctypes.cast(raw[ch],ctypes.POINTER(ctypes.c_float))
  if note:send_note(o)
  o.effect.processReplacing(o.effect_ptr,inputs,ptr,n)
  if dest is not None:
   for ch in range(2):dest[ch,pos:pos+n]=np.frombuffer(ctypes.string_at(ctypes.addressof(raw[ch]),n*4),dtype=np.float32)
 # exact warmup
 left=int(sr*warmup)
 while left:n=min(o.block_size,left);process(n);left-=n
 # first note at start of a block for simplicity
 process(o.block_size,out,0,True);pos=o.block_size
 # second note at exact gap aligned to block
 second=int(gap*sr/o.block_size)*o.block_size
 while pos<second:process(o.block_size,out,pos);pos+=o.block_size
 process(o.block_size,out,pos,True);pos+=o.block_size
 while pos<total:
  n=min(o.block_size,total-pos);process(n,out,pos);pos+=n
 return out,second

p=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
p.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseStereo':0,'pan':0,'noiseFiltMode':2,'noiseFiltFreq':20,'noiseQ':.1,'noiseDecay':80,'noiseAttack':0})
with MicrotonicVST2() as o:x,second=render_two(o,p)
m=np.mean(x,0);s1=62;s2=second+62
a=m[s1:s1+1500];b=m[s2:s2+1500]
print('starts',s1,s2,'rms',np.sqrt(np.mean(a*a)),np.sqrt(np.mean(b*b)),'corr',np.corrcoef(a,b)[0,1])
print('first hit',np.round(a[:12],4));print('second',np.round(b[:12],4))
