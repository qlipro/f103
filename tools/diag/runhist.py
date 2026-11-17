import os,collections
W,H=128,160
fs=sorted(f for f in os.listdir('lcd') if f.endswith('.raw'))
px=open(os.path.join('lcd',fs[8]),'rb').read()
runs=[];i=0
while i<len(px):
    c=px[i];r=1
    while i+r<len(px) and px[i+r]==c and r<255: r+=1
    runs.append(r); i+=r
h=collections.Counter()
for r in runs:
    h[min(r,10)]+=1
print('total runs',len(runs),'bytes',2*len(runs)+8)
for k in sorted(h): print('  len %2s: %5d  (%5.1f%%)  bytes %6d'%(k if k<10 else '10+',h[k],100*h[k]/len(runs),2*k*h[k] if k<10 else '-'))
print('colors',len(set(px)))
c=collections.Counter(px)
print('top colors:',[(hex(k),v) for k,v in c.most_common(8)])
print('singleton runs share of bytes: %.0f%%'%(100*2*h[1]/(2*len(runs))))
