HDR=b"CAM DUMP 38400\r\n"; FRAME=38400; W,H=160,120
data=open(r"tools\cam_now.bin","rb").read()
frames=[]; pos=0
while True:
    i=data.find(HDR,pos)
    if i<0 or i+len(HDR)+FRAME>len(data): break
    frames.append(data[i+len(HDR):i+len(HDR)+FRAME]); pos=i+len(HDR)+FRAME

def rows_diff(a,b):
    d=[]
    for y in range(H):
        o=y*W*2; s=0
        for x in range(0,W*2,2): s+=abs(a[o+x]-b[o+x])
        d.append(s/W)
    return d

tears=[]
for k in range(1,len(frames)):
    d=rows_diff(frames[k-1],frames[k])
    # smooth 5
    sm=[sum(d[max(0,y-2):y+3])/len(d[max(0,y-2):y+3]) for y in range(H)]
    # largest step between top half mean and bottom half mean over all split points
    best=(0,0)
    for s in range(8,H-8):
        t=sum(sm[:s])/s; b=sum(sm[s:])/(H-s)
        if abs(t-b)>best[0]: best=(abs(t-b),s)
    thirds=[sum(sm[:40])/40,sum(sm[40:80])/40,sum(sm[80:])/40]
    tears.append((k,best,thirds,min(sm),max(sm)))
tears.sort(key=lambda t:-t[1][0])
print("top 8 row-step candidates (big = possible tear):")
for k,(step,s),th,mn,mx in tears[:8]:
    print(f"  frame {k}: step {step:6.1f} at y={s:3d}  thirds {th[0]:5.1f} {th[1]:5.1f} {th[2]:5.1f}  rowdiff {mn:.1f}..{mx:.1f}")
print("median step:", sorted(t[1][0] for t in tears)[len(tears)//2])
