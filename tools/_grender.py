import zlib,struct
FRAME=38400; W,H=160,120
d=open(r"tools\_guidump.bin","rb").read(); n=len(d)//FRAME
fr=[d[i*FRAME:(i+1)*FRAME] for i in range(n)]
def write_png(path, rows, w, h):
    raw=b"".join(b"\x00"+bytes(r) for r in rows)
    def chunk(tag,dd):
        c=struct.pack(">I",len(dd))+tag+dd
        return c+struct.pack(">I",zlib.crc32(tag+dd)&0xFFFFFFFF)
    open(path,"wb").write(b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",w,h,8,2,0,0,0))+chunk(b"IDAT",zlib.compress(raw,6))+chunk(b"IEND",b""))
def rgb565(hi,lo):
    r=(hi>>3)&0x1F; g=((hi&0x07)<<3)|(lo>>5); b=lo&0x1F
    return (r*255//31,g*255//63,b*255//31)
for k in (1,2,4,5,7,8):
    rows=[]
    for y in range(H):
        line=[]
        for x in range(W):
            o=(y*W+x)*2
            r,g,b=rgb565(fr[k][o],fr[k][o+1]); line+=[r,g,b]
        rows.append(line)
    write_png(rf"tools\_g{k}.png",rows,W,H)
print("rendered")
