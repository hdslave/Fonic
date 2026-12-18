exec(open('tools/tmp/distort_transfer_probe.py').read().split("print('x range'")[0])
x0=render(0)[10000:15000]
for d in [.18,.25,.5,1]:
 y=render(d)[10000:15000]
 bins=np.linspace(-.224,.224,65);cent=(bins[:-1]+bins[1:])/2;ii=np.digitize(x0,bins)-1
 vals=[]
 for bi,c in enumerate(cent):
  sel=ii==bi;vals.append(np.median(y[sel]) if np.any(sel) else np.nan)
 print('\nd',d)
 print(' '.join(f'{c:+.2f}:{v:+.3f}' for c,v in zip(cent,vals) if not np.isnan(v)))
