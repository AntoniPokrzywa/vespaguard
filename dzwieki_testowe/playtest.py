import serial, time, threading, subprocess, sys, serial.tools.list_ports as L
D = sys.argv[1]
import os; sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')); from plytki import macs
dev = [p.device for p in L.comports() if (p.serial_number or '').upper() == macs()['UL']][0]
s = serial.Serial(dev, 115200, timeout=0.2)
label = ['cisza']; t0 = time.time(); stop = False
def rd():
    buf = b''
    while not stop:
        buf += s.read(512)
        while b'\n' in buf:
            l, buf = buf.split(b'\n', 1)
            l = l.decode(errors='replace').rstrip()
            if l: print(f"{time.time()-t0:5.1f} [{label[0]:8}] {l}", flush=True)
threading.Thread(target=rd, daemon=True).start()
time.sleep(3)
for name in ['pszczola', 'szerszen', 'szum']:
    s.write(b'reset\n'); label[0] = name
    subprocess.run(['afplay', '-v', '1', f'{D}/{name}.wav'])
    label[0] = 'cisza'; time.sleep(3)
stop = True
