import sys
HDR=b"CAM DUMP 38400\r\n"; FRAME=38400; W,H=160,120
for path in [r"tools\camera_raw_2026-11-19.bin", r"tools\camera_raw_2026-11-19b.bin"]:
    data=open(path,"rb").read(); frames=[]; pos=0
    while True:
        i=data.find(HDR,pos)
        if i<0 or i+len(HDR)+FRAME>len(data): break
        frames.append(data[i+len(HDR):i+len(HDR)+FRAME]); pos=i+len(HDR)+FRAME
    print(path, "frames:", len(frames), "bytes:", len(data))
    for k in range(1,len(frames)):
        a,b=frames[k-1],frames[k]
        rows=[]
        for y in range(H):
            s=0
            for x in range(0,W*2,2):
                o=y*W*2+x
                s+=abs(a[o]-b[o])
            rows.append(s/(W))
        q1=sum(rows[:40])/40; q2=sum(rows[40:80])/40; q3=sum(rows[80:])/40
        mx=max(rows); mn=min(rows)
        print(f"  pair {k-1}->{k}: thirds {q1:5.1f} {q2:5.1f} {q3:5.1f}  spread {max(q1,q2,q3)-min(q1,q2,q3):5.1f}  min/max {mn:5.1f}/{mx:5.1f}")
        # find biggest step (row where diff jumps)
        best=max(range(1,H), key=lambda y: abs(rows[y]-sum(rows[max(0,y-8):y])/len(rows[max(0,y-8):y])))
        print(f"      largest row-diff step at y={best} prev8={sum(rows[max(0,best-8):best])/len(rows[max(0,best-8):best]):5.1f} after8={sum(rows[best:best+8])/len(rows[best:best+8]):5.1f}")
