FRAME=38400; W,H=160,120
d=open(r"tools\_guidump.bin","rb").read(); n=len(d)//FRAME
fr=[d[i*FRAME:(i+1)*FRAME] for i in range(n)]
def row(f,y): return f[y*W*2:(y+1)*W*2]
def diff(r1,r2):
    s=0
    for i in range(0,len(r1),2): s+=abs(r1[i]-r2[i])
    return s/(len(r1)//2)
# locate exact seam in frame 1: per-row diff to frame 0 and to frame 2
print("frame1 row -> diff to frame0 / frame2 (every 4th row near 80..119)")
for y in range(76,120,2):
    print(f"  y={y:3d}  f0 {diff(row(fr[1],y),row(fr[0],y)):6.1f}   f2 {diff(row(fr[1],y),row(fr[2],y)):6.1f}")
# does bottom of frame1 match some rows of another frame (shifted)?
best=None
for k in range(n):
    if k==1: continue
    for s in range(-20,21):
        tot=0;c=0
        for y in range(92,120):
            y2=y+s
            if 0<=y2<H:
                tot+=diff(row(fr[1],y),row(fr[k],y2)); c+=1
        if c>20:
            v=tot/c
            if best is None or v<best[0]: best=(v,k,s)
print("best match for frame1 rows 92..119:", best)
