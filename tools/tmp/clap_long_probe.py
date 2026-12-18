exec(open('tools/tmp/clap_boundaries.py').read().split('for lo,hi in')[0])
for atk in [300,400,500,638,800,1000,1250,1583,2000]:
 n,pk,e=peaks_for(atk)
 print(atk,'spacingcount',round(atk/np.median(np.diff(pk))) if len(pk)>1 else '?','peaks',pk.tolist())
