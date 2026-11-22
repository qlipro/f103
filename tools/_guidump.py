FRAME=38400; W,H=160,120
d=open(r"tools\_guidump.bin","rb").read()
n=len(d)//FRAME
fr=[d[i*FRAME:(i+1)*FRAME] for i in range(n)]
print("frames:", n)
def rowdiff(a,b):
    out=[]
    for y in range(H):
        o=y*W*2; s=0
        for x in range(0,W*2,2): s+=abs(a[o+x]-b[o+x])
        out.append(s/W)
    return out
def discontinuity(f):
    out=[]
    for y in range(1,H):
        s=0
        for x in range(0,W*2,2): s+=abs(f[y*W*2+x]-f[(y-1)*W*2+x])
        out.append(s/W)
    return out
# 1) internal seam: max row-to-row jump vs median
print("internal row-to-row discontinuity (jump/median):")
worst=[]
for k,f in enumerate(fr):
    disc=discontinuity(f)
    med=sorted(disc)[len(disc)//2]
    mx=max(disc); my=disc.index(mx)+1
    worst.append((mx/max(med,0.1),k,my,mx,med))
for r,k,my,mx,med in sorted(worst,reverse=True)[:6]:
    print(f"  frame {k:2d}: jump {mx:6.2f} at y={my:3d} (median {med:5.2f}, ratio {r:.2f})")
# 2) frame-to-frame step (top vs bottom)
print("frame-to-frame: top/bottom thirds diff and biggest step")
for k in range(1,n):
    d_=rowdiff(fr[k-1],fr[k])
    t=sum(d_[:40])/40; m=sum(d_[40:80])/40; b=sum(d_[80:])/40
    best=(0,0)
    sm=[sum(d_[max(0,y-2):y+3])/len(d_[max(0,y-2):y+3]) for y in range(H)]
    for s in range(8,H-8):
        x=abs(sum(sm[:s])/s - sum(sm[s:])/(H-s))
        if x>best[0]: best=(x,s)
    print(f"  {k-1:2d}->{k:2d}: thirds {t:5.1f}/{m:5.1f}/{b:5.1f}  max step {best[0]:5.1f} at y={best[1]}")
