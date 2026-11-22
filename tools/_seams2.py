FRAME=38400; W,H=160,120
d=open(r"tools\_guidump.bin","rb").read(); n=len(d)//FRAME
fr=[d[i*FRAME:(i+1)*FRAME] for i in range(n)]
def row(f,y): return f[y*W*2:(y+1)*W*2]
def diff(r1,r2):
    s=0
    for i in range(0,len(r1),2): s+=abs(r1[i]-r2[i])
    return s/(len(r1)//2)
for k in range(1,n):
    a,b=fr[k-1],fr[k]
    step=[]
    for y in range(1,H):
        d_=diff(row(b,y),row(a,y))
        step.append((d_,y))
    # row-wise diff to prev; find last row index where diff jumps
    prof=[diff(row(b,y),row(a,y)) for y in range(H)]
    sm=[sum(prof[max(0,y-2):y+3])/len(prof[max(0,y-2):y+3]) for y in range(H)]
    best=(0,0)
    for s in range(6,H-6):
        x=abs(sum(sm[:s])/s - sum(sm[s:])/(H-s))
        if x>best[0]: best=(x,s)
    print(f"frame {k:2d}: seam candidate y={best[1]:3d} (step {best[0]:5.1f})")
