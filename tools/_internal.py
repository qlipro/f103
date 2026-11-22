import zlib,struct
HDR=b"CAM DUMP 38400\r\n"; FRAME=38400; W,H=160,120
data=open(r"tools\cam_now.bin","rb").read()
frames=[]; pos=0
while True:
    i=data.find(HDR,pos)
    if i<0 or i+len(HDR)+FRAME>len(data): break
    frames.append(data[i+len(HDR):i+len(HDR)+FRAME]); pos=i+len(HDR)+FRAME
def write_png(path, rows, w, h):
    raw=b"".join(b"\x00"+bytes(r) for r in rows)
    def chunk(tag,d):
        c=struct.pack(">I",len(d))+tag+d
        return c+struct.pack(">I",zlib.crc32(tag+d)&0xFFFFFFFF)
    png=(b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",w,h,8,2,0,0,0))
         +chunk(b"IDAT",zlib.compress(raw,6))+chunk(b"IEND",b""))
    open(path,"wb").write(png)
def rgb565(hi,lo):
    r=(hi>>3)&0x1F; g=((hi&0x07)<<3)|(lo>>5); b=lo&0x1F
    return (r*255//31,g*255//63,b*255//31)
def render(f,path):
    rows=[]
    for y in range(H):
        line=[]
        for x in range(W):
            o=(y*W+x)*2
            r,g,b=rgb565(f[o],f[o+1]); line+=[r,g,b]
        rows.append(line)
    write_png(path,rows,W,H)
# internal row discontinuity
for k,f in enumerate(frames):
    d=[]
    for y in range(1,H):
        s=0
        for x in range(0,W*2,2): s+=abs(f[y*W*2+x]-f[(y-1)*W*2+x])
        d.append(s/W)
    m=sum(d)/len(d)
    mx=max(d); my=d.index(mx)+1
    if mx>4*m and mx>10:
        print(f"frame {k}: row discontinuity max {mx:.1f} at y={my} (mean {m:.1f})")
for k in [40,41,42,43,44,45]:
    render(frames[k], rf"tools\_f{k}.png")
print("rendered 40..45")
