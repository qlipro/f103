import sys
HDR=b"CAM DUMP 38400\r\n"; FRAME=38400; W,H=160,120
def load(path):
    data=open(path,"rb").read(); frames=[]; pos=0
    while True:
        i=data.find(HDR,pos)
        if i<0 or i+len(HDR)+FRAME>len(data): break
        frames.append(data[i+len(HDR):i+len(HDR)+FRAME]); pos=i+len(HDR)+FRAME
    return frames
for path in [r"tools\camera_raw_2026-11-19.bin", r"tools\camera_raw_2026-11-19b.bin"]:
    fr=load(path); print(path, len(fr), "frames")
    for k in range(1,len(fr)):
        a,b=fr[k-1],fr[k]
        best=None
        for s in range(-6,7):
            tot=0; n=0
            for y in range(8,H-8):
                y2=y+s
                if y2<0 or y2>=H: continue
                ra=a[y*W*2:(y+1)*W*2:2]; rb=b[y2*W*2:(y2+1)*W*2:2]
                for x in range(0,W,2):
                    tot+=abs(ra[x]-rb[x]); n+=1
            v=tot/max(n,1)
            if best is None or v<best[1]: best=(s,v)
        print(f"  {k-1}->{k}: best shift {best[0]:+d} rows, mean|d|={best[1]:.2f}")
