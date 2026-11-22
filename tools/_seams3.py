FRAME=38400; W,H=160,120
d=open(r"tools\_guidump2.bin","rb").read(); n=len(d)//FRAME
fr=[d[i*FRAME:(i+1)*FRAME] for i in range(n)]
def prof(a,b):
    out=[]
    for y in range(H):
        o=y*W*2; s=0
        for x in range(0,W*2,2): s+=abs(a[o+x]-b[o+x])
        out.append(s/W)
    return out
bad=0
print("frame  top/mid/bottom thirds diff to previous   max step")
for k in range(1,n):
    p=prof(fr[k-1],fr[k])
    sm=[sum(p[max(0,y-2):y+3])/len(p[max(0,y-2):y+3]) for y in range(H)]
    best=(0,0)
    for s in range(8,H-8):
        x=abs(sum(sm[:s])/s - sum(sm[s:])/(H-s))
        if x>best[0]: best=(x,s)
    t=sum(p[:40])/40; m=sum(p[40:80])/40; b=sum(p[80:])/40
    flag="  <-- SPLICE" if best[0]>15 else ""
    if best[0]>15: bad+=1
    print(f"{k:3d}   {t:5.1f} {m:5.1f} {b:5.1f}   step {best[0]:5.1f} at y={best[1]:3d}{flag}")
print("frames:",n," splice-like:",bad)
