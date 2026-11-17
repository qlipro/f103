# RX 链路压力测试：配合 DISP_RX_DIAG=1 的诊断固件使用
# 固件会把收到的字节原样回显；这里发一段长伪随机数据并逐字节比对，
# 用来判断 921600 下 CH340 <-> MCU 这条链路是否丢/错字节。
import random
import sys
import time

import serial

port = sys.argv[1] if len(sys.argv) > 1 else 'COM9'
baud = int(sys.argv[2]) if len(sys.argv) > 2 else 921600
total = int(sys.argv[3]) if len(sys.argv) > 3 else 4096

random.seed(1234)
payload = bytes(random.randrange(256) for _ in range(total))

ser = serial.Serial(port, baud, timeout=0.05)
time.sleep(0.2)

got = bytearray()
sent = 0
chunk = 256

t0 = time.time()
while sent < len(payload):
    piece = payload[sent:sent + chunk]
    ser.write(piece)
    ser.flush()
    sent += len(piece)

    deadline = time.time() + 0.5
    while len(got) < sent and time.time() < deadline:
        n = ser.read(sent - len(got))
        if n:
            got += n

elapsed = time.time() - t0

while len(got) < len(payload) and time.time() < t0 + elapsed + 1.0:
    n = ser.read(len(payload) - len(got))
    if n:
        got += n

ser.close()

print('baud %d, sent %d, recv %d, %.1f kB/s' % (baud, sent, len(got), total / 1024.0 / max(elapsed, 1e-6)))

if bytes(got) == payload:
    print('RESULT: OK (echo 完全一致)')
else:
    n = min(len(got), len(payload))
    bad = [i for i in range(n) if got[i] != payload[i]]
    print('RESULT: MISMATCH  首个不同 offset=%s  不同字节数=%d/%d' %
          (bad[0] if bad else 'None', len(bad), n))
    if bad:
        i = bad[0]
        print('  sent[%d..%d]   = %s' % (i, i + 7, payload[i:i + 8].hex(' ')))
        print('  recv[%d..%d]   = %s' % (i, i + 7, bytes(got[i:i + 8]).hex(' ')))
