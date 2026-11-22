HDR=b"CAM DUMP 38400\r\n"; FRAME=38400; W,H=160,120
data=open(r"tools\cam_now.bin","rb").read()
frames=[]; pos=0
while True:
    i=data.find(HDR,pos)
    if i<0 or i+len(HDR)+FRAME>len(data): break
    frames.append(data[i+len(HDR):i+len(HDR)+FRAME]); pos=i+len(HDR)+FRAME

def shift_cost(a,b,y0,y1,s):
    tot=0;n=0
    for y in range(y0,y1):
        y2=y+s
        if y2<0 or y2>=H: continue
        for x in range(0,W*2,4):
            tot+=abs(a[y*W*2+x]-b[y2*W*2+x]); n+=1
    return tot/max(n,1)

rows={}
for k in range(1,len(frames)):
    a,b=frames[k-1],frames[k]
    def best(y0,y1):
        c=[(shift_cost(a,b,y0,y1,s),s) for s in (-2,-1,0,1,2)]
        return min(c)[1]
    t=best(2,40); m=best(40,80); bo=best(80,118)
    rows[k]=(t,m,bo)
bad=[(k,v) for k,v in rows.items() if len(set(v))>1]
print("pairs:", len(rows), " pairs with different top/mid/bottom shift:", len(bad))
for k,v in bad[:15]:
    print(f"  {k-1}->{k}: top{v[0]:+d} mid{v[1]:+d} bottom{v[2]:+d}")
