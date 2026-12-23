import sys
from pathlib import Path
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from batch_compare import compare_one
from ab_compare import FONIC_VST3
root=Path(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category')
names=['Percussion Patches/JN MetalGuiro.mtdrum','PO32 Factory Patches/PO32 12L (clap short).mtdrum','PO32 Factory Patches/PO32 10L (rimshot).mtdrum','Percussion Patches/AC Tom Moody.mtdrum','Hi-hats And Cymbal Patches/DS CH ZeBass.mtdrum','Hi-hats And Cymbal Patches/AC HH Raw.mtdrum','Snare Drum Patches/AC SD Back.mtdrum','Percussion Patches/AC Clap China.mtdrum','Percussion Patches/AC Perc Dito.mtdrum','Effect Patches/AC FX Raw.mtdrum']
plugin=load_plugin(str(FONIC_VST3))
for n in names:
 try:
  r=compare_one(root/n,plugin)
  print(n,'peak',round(r['peak_delta'],2),'rms',round(r['rms_delta'],2),'bands',[round(x,1) for x in r['band_delta']])
 except Exception as e:print('ERR',n,e)
