FRAME=38400; W,H=160,120
d=open(r"tools\_guidump.bin","rb").read(); n=len(d)//FRAME
fr=[d[i*FRAME:(i+1)*FRAME] for i in range(n)]
def px(f,y,x): return f[(y*W+x)*2]
def cost(f1,y1,f2,y2,dx):
    s=0;c=0
    for x in range(8,W-8,2):
        x2=x+dx
        if 0<=x2<W:
            s+=abs(px(f1,y1,x)-px(f2,y2,x2)); c+=1
    return s/max(c,1)
# frame1 bottom band (y 92..115) vs frame2 same band, search dy in -4..4, dx in -4..4
best=[]
for dy in range(-4,5):
    for dx in range(-4,5):
        tot=0;c=0
        for y in range(92,116,2):
            y2=y+dy
            if 0<=y2<H:
                tot+=cost(fr[1],y,fr[2],y2,dx); c+=1
        best.append((tot/max(c,1),dy,dx))
best.sort()
print("frame1 bottom vs frame2: best (cost,dy,dx):")
for b in best[:5]: print("   %.2f  dy=%+d dx=%+d" % b)
# same band vs frame1 top reference: is the band a duplicate of some earlier rows?
best2=[]
for dy in range(-60,60):
    tot=0;c=0
    for y in range(92,116,2):
        y2=y+dy
        if 0<=y2<H:
            tot+=cost(fr[1],y,fr[1],y2,0); c+=1
    if c>=8: best2.append((tot/c,dy))
best2.sort()
print("frame1 bottom band vs its own rows (search dy):")
for b in best2[:5]: print("   %.2f  dy=%+d" % b)
