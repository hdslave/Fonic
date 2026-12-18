# Does oscillator tail lifetime keep the original noise generator/filter running even when noise is done?
exec(open('tools/tmp/retrigger_noise_probe.py').read().split('p=map_params')[0])
from ab_compare import parse_patch,map_params
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseStereo':0,'pan':0,'noiseFiltMode':2,'noiseFiltFreq':20,'noiseQ':.1,'noiseDecay':80,'noiseAttack':0})
outs=[]
for oscdec in [10,400,1000]:
 p=dict(base);p['oscDecay']=oscdec
 with MicrotonicVST2() as o:x,second=render_two(o,p,gap=.5,seconds=1.5,warmup=.05)
 m=np.mean(x,0);b=m[second+62:second+62+1500];outs.append((oscdec,b))
 print('oscdec',oscdec,'second first',np.round(b[:8],5),'rms',round(np.sqrt(np.mean(b*b)),6))
print('corr 10/400',np.corrcoef(outs[0][1],outs[1][1])[0,1],'corr 10/1000',np.corrcoef(outs[0][1],outs[2][1])[0,1],'corr400/1000',np.corrcoef(outs[1][1],outs[2][1])[0,1])
