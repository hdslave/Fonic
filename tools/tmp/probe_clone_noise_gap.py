# clone counterpart: identical gaps should leave second-hit noise unchanged
src=open('tools/tmp/probe_repeated_lowend_more.py').read().split("hits=[0,.9")[0]
exec(src)
p=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
p.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseStereo':0,'pan':0,'noiseFiltMode':2,'noiseFiltFreq':20,'noiseQ':.1,'noiseDecay':80,'noiseAttack':0,'oscDecay':1000})
print('gap corr2with0.2 secondFirst')
base=None
for gap in [.2,.5,1.0]:
 # two hits, enough capture; hit times are relative after warmup in clone helper
 x=render_clone_multi(p,[0,gap],gap+1.0)
 # clone helper strips warmup, so positions exact
 s2=int(gap*sr);b=x[s2:s2+1500]
 if base is None:base=b
 print(gap,round(np.corrcoef(base,b)[0,1],6),np.round(b[:8],5))
