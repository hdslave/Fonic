import ctypes
import os
import numpy as np

VstIntPtr=ctypes.c_int64
DISPATCH=ctypes.WINFUNCTYPE(VstIntPtr, ctypes.c_void_p, ctypes.c_int32, ctypes.c_int32, VstIntPtr, ctypes.c_void_p, ctypes.c_float)
PROCESS=ctypes.WINFUNCTYPE(None, ctypes.c_void_p, ctypes.POINTER(ctypes.POINTER(ctypes.c_float)), ctypes.POINTER(ctypes.POINTER(ctypes.c_float)), ctypes.c_int32)
SETPARAM=ctypes.WINFUNCTYPE(None, ctypes.c_void_p, ctypes.c_int32, ctypes.c_float)
GETPARAM=ctypes.WINFUNCTYPE(ctypes.c_float, ctypes.c_void_p, ctypes.c_int32)
MASTER=ctypes.WINFUNCTYPE(VstIntPtr, ctypes.c_void_p, ctypes.c_int32, ctypes.c_int32, VstIntPtr, ctypes.c_void_p, ctypes.c_float)
class AEffect(ctypes.Structure):
    _fields_=[('magic',ctypes.c_int32),('dispatcher',DISPATCH),('process',PROCESS),('setParameter',SETPARAM),('getParameter',GETPARAM),('numPrograms',ctypes.c_int32),('numParams',ctypes.c_int32),('numInputs',ctypes.c_int32),('numOutputs',ctypes.c_int32),('flags',ctypes.c_int32),('resvd1',VstIntPtr),('resvd2',VstIntPtr),('initialDelay',ctypes.c_int32),('realQualities',ctypes.c_int32),('offQualities',ctypes.c_int32),('ioRatio',ctypes.c_float),('object',ctypes.c_void_p),('user',ctypes.c_void_p),('uniqueID',ctypes.c_int32),('version',ctypes.c_int32),('processReplacing',PROCESS),('processDoubleReplacing',ctypes.c_void_p),('future',ctypes.c_char*56)]

calls=[]
@MASTER
def master(effect, opcode, index, value, ptr, opt):
    calls.append((opcode,index,value,opt))
    if opcode==1: return 2400
    if opcode==6: return 1
    if opcode==16: return 44100
    if opcode==17: return 512
    if opcode in (18,19): return 0
    if opcode==23: return 2  # realtime
    if opcode==24: return 0
    if opcode in (32,33) and ptr:
        s=b'Devin' if opcode==32 else b'OfflineProbe'
        ctypes.memmove(ptr,s,len(s)+1)
        return 1
    if opcode==34: return 1
    if opcode==37 and ptr:
        q=ctypes.string_at(ptr).decode('latin1','replace')
        print('cando',q)
        return 1 if q in ('sendVstEvents','sendVstMidiEvent','receiveVstEvents','receiveVstMidiEvent') else 0
    return 0

class VstMidiEvent(ctypes.Structure):
    _fields_=[('type',ctypes.c_int32),('byteSize',ctypes.c_int32),('deltaFrames',ctypes.c_int32),('flags',ctypes.c_int32),('noteLength',ctypes.c_int32),('noteOffset',ctypes.c_int32),('midiData',ctypes.c_char*4),('detune',ctypes.c_char),('noteOffVelocity',ctypes.c_char),('reserved1',ctypes.c_char),('reserved2',ctypes.c_char)]
EventPtrs=ctypes.POINTER(VstMidiEvent)*2
class VstEvents(ctypes.Structure):
    _fields_=[('numEvents',ctypes.c_int32),('reserved',VstIntPtr),('events',EventPtrs)]

path=os.environ.get('MINITONIC_REFERENCE_DLL', r'C:\VSTs\Sonic Charge\Microtonic.dll')
lib=ctypes.CDLL(path)
entry=lib.VSTPluginMain; entry.restype=ctypes.c_void_p; entry.argtypes=[MASTER]
ep=entry(master); eff=ctypes.cast(ep,ctypes.POINTER(AEffect)).contents
def disp(op,index=0,value=0,ptr=None,opt=0.0): return eff.dispatcher(ep,op,index,value,ptr,opt)
print('open',disp(0),'sr',disp(10,0,0,None,44100.0),'block',disp(11,0,512,None,0),'mains',disp(12,0,1,None,0))

def render(note=36,vel=127,seconds=1.0,block=512):
    sr=44100; total=int(sr*seconds)
    result=np.zeros((eff.numOutputs,total),dtype=np.float32)
    inp=(ctypes.POINTER(ctypes.c_float)*max(eff.numInputs,1))()
    ev=VstMidiEvent(); ev.type=1; ev.byteSize=ctypes.sizeof(VstMidiEvent); ev.deltaFrames=0; ev.midiData=bytes([0x90,note,vel,0])
    evp=ctypes.pointer(ev)
    evs=VstEvents(1,0,EventPtrs(evp,ctypes.cast(None,ctypes.POINTER(VstMidiEvent))))
    disp(25,0,0,ctypes.cast(ctypes.pointer(evs),ctypes.c_void_p),0.0)
    pos=0
    while pos<total:
      n=min(block,total-pos)
      outs=[(ctypes.c_float*n)() for _ in range(eff.numOutputs)]
      ptrs=(ctypes.POINTER(ctypes.c_float)*eff.numOutputs)()
      for ch in range(eff.numOutputs): ptrs[ch]=ctypes.cast(outs[ch],ctypes.POINTER(ctypes.c_float))
      eff.processReplacing(ep,inp,ptrs,n)
      for ch in range(eff.numOutputs):
        result[ch,pos:pos+n]=np.frombuffer(ctypes.string_at(ctypes.addressof(outs[ch]),n*4),dtype=np.float32)
      pos+=n
    return result
for note in (36,37,48,60):
 a=render(note)
 print('note',note,[(round(float(np.max(np.abs(x))),6),round(float(np.sqrt(np.mean(x*x))),6)) for x in a])
print('calls',sorted(set(x[0] for x in calls)))
print('close',disp(1))
