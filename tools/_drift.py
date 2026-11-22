HDR=b"CAM DUMP 38400\r\n"; FRAME=38400; W,H=160,120
data=open(r"tools\cam_now.bin","rb").read()
frames=[]; pos=0
while True:
    i=data.find(HDR,pos)
    if i<0 or i+len(HDR)+FRAME>len(data): break
    frames.append(data[i+len(HDR):i+len(HDR)+FRAME]); pos=i+len(HDR)+FRAME
a=frames[0]
print("frame0 vs frame k: best vertical shift")
for k in range(1,len(frames),6):
    b=frames[k]
    best=None
    for s in range(-8,9):
        tot=0;n=0
        for y in range(8,H-8):
            y2=y+s
            if y2<0 or y2>=H: continue
            for x in range(0,W*2,2):
                tot+=abs(a[y*W*2+x]-b[y2*W*2+x]); n+=1
        v=tot/n
        if best is None or v<best[1]: best=(s,v)
    print(f"  k={k:2d}: shift {best[0]:+d} (cost {best[1]:.2f})")
