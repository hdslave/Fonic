#!/usr/bin/env python3
"""Batch A/B metrics for representative .mtdrum patches."""
import sys, time, json
from pathlib import Path
import numpy as np
from pedalboard import load_plugin

sys.path.insert(0, str(Path(__file__).parent))
from ab_compare import MicrotonicVST2, render_fonic, analyze, parse_patch, map_params, FONIC_VST3

def compare_one(path, plugin, velocity=127):
    p=map_params(parse_patch(str(path)))
    duration=max(1.2,min(5.0,(p['oscAttack']+p['oscDecay']+p['noiseAttack']+p['noiseDecay'])/2000.0+0.5))
    with MicrotonicVST2() as original:
        original.set_patch(p)
        ref=original.render(note=36,velocity=velocity,seconds=duration)
    clone=np.asarray(render_fonic(p,duration,velocity,plugin=plugin),dtype=np.float32)
    if clone.ndim==1: clone=np.stack([clone,clone])
    ref=np.pad(ref[:,63:],((0,0),(0,64)),mode='constant')
    a=analyze(ref);b=analyze(clone)
    return {
      'patch':path.stem,'category':path.parent.name,
      'peak_delta':b['peak_db']-a['peak_db'],'rms_delta':b['rms_db']-a['rms_db'],
      'centroid_ratio':b['centroid']/max(a['centroid'],1e-9),
      'band_delta':[x-y for x,y in zip(b['bands'],a['bands'])],
      'profile_delta':[x-y for x,y in zip(b['profile'],a['profile'])],
      'params':p,
    }

def main():
    root=Path(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category')
    files=[]
    # Deterministic broad sample: first few patches per category, plus PO32 factory patches.
    for d in sorted(root.iterdir()):
        if d.is_dir():
            xs=sorted(d.glob('*.mtdrum'))[:6]
            files.extend(xs)
    plugin=load_plugin(str(FONIC_VST3))
    rows=[]
    for i,f in enumerate(files):
        try:
            row=compare_one(f,plugin);rows.append(row)
            print(f'{i+1}/{len(files)} {f.parent.name}/{f.stem}: peak {row["peak_delta"]:+.2f} rms {row["rms_delta"]:+.2f} bands '+','.join(f'{x:+.1f}' for x in row['band_delta']))
        except Exception as e:
            print(f'ERR {f}: {type(e).__name__}: {e}')
    out=Path('analysis/batch_compare.json');out.parent.mkdir(exist_ok=True)
    out.write_text(json.dumps(rows,indent=2))
    if rows:
      print('\nsummary mean absolute deltas')
      print('peak',np.mean([abs(r['peak_delta']) for r in rows]),'rms',np.mean([abs(r['rms_delta']) for r in rows]))
      print('band mean signed',np.mean([r['band_delta'] for r in rows],axis=0).round(2).tolist())
      print('band mean abs',np.mean([np.abs(r['band_delta']) for r in rows],axis=0).round(2).tolist())
      worst=sorted(rows,key=lambda r:max(abs(r['peak_delta']),abs(r['rms_delta'])),reverse=True)[:8]
      print('worst peak/rms:',[(r['patch'],round(r['peak_delta'],2),round(r['rms_delta'],2)) for r in worst])
    return 0
if __name__=='__main__':sys.exit(main())
