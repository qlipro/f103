import struct
W,H=128,160; FRAME=W*H*2
data=open(r'C:\Users\jt\Desktop\stm\f103\tools\frames565.raw','rb').read()
n=len(data)//FRAME
def to332(v):
    return (((v>>11)&0x1F)>>2)<<5 | (((v>>5)&0x3F)>>3)<<2 | ((v&0x1F)>>3)
mins=[]; maxs=[]; raws=[]; wins=0
for f in range(n):
    px=list(struct.unpack('<%dH'%(W*H), data[f*FRAME:(f+1)*FRAME]))
    p=[to332(v) for v in px]
    runs=[]; cur=p[0]; c=1
    for v in p[1:]:
        if v==cur and c<255: c+=1
        else: runs.append((c,cur)); cur=v; c=1
    runs.append((c,cur))
    rle=len(runs)*2
    mins.append(rle); maxs.append(rle)
    raws.append(len(p))
    if rle < len(p): wins+=1
print('frames',n)
print('rle332 min/max/avg:',min(mins),max(maxs),sum(mins)//n)
print('raw332 per frame  :',raws[0])
print('rle 比 raw 小的帧数:',wins,'/',n)
# 理论帧率（含头 8 字节）
for baud in (921600,1500000,2000000):
    t_rle=max(maxs)*10/baud
    t_raw=raws[0]*10/baud
    print('baud %d: rle 最坏 %.0f ms (%.1f fps), raw332 %.0f ms (%.1f fps)'%(baud,t_rle*1000,1/t_rle,t_raw*1000,1/t_raw))
