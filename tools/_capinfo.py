import re
HDR=b"CAM DUMP 38400\r\n"; FRAME=38400; W,H=160,120
data=open(r"tools\cam_now.bin","rb").read()
print("bytes", len(data))
frames=[]; pos=0; texts=[]
while True:
    i=data.find(HDR,pos)
    if i<0: texts.append(data[pos:]); break
    texts.append(data[pos:i])
    if i+len(HDR)+FRAME>len(data): break
    frames.append(data[i+len(HDR):i+len(HDR)+FRAME]); pos=i+len(HDR)+FRAME
print("frames", len(frames))
rep=[t.decode('ascii','replace') for t in texts]
for t in rep[:3]:
    for ln in t.splitlines():
        if ln.startswith("CAM"): print("  ", ln)
print("...")
for t in rep[-3:]:
    for ln in t.splitlines():
        if ln.startswith("CAM"): print("  ", ln)
