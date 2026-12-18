exec(open('tools/tmp/distort_transfer_probe.py').read().split("print('x range'")[0])
import pickle
x0=render(0)[10000:15000]
out={'x':x0,'ys':{}}
for d in [.05,.1,.18,.25,.4,.5,1]:out['ys'][d]=render(d)[10000:15000]
pickle.dump(out,open('analysis/distort_curves.pkl','wb'))
print('saved')
