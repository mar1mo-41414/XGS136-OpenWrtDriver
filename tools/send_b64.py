#!/usr/bin/env python3
import os, sys, termios, time

DEV = '/dev/ttyS2'
path = sys.argv[1]
target = sys.argv[2]
chunk = int(sys.argv[3]) if len(sys.argv) > 3 else 8000
pace = float(sys.argv[4]) if len(sys.argv) > 4 else 0.9

data = open(path, 'r').read().replace('\n', '').replace('\r', '')
fd = os.open(DEV, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
attrs = termios.tcgetattr(fd)
attrs[0] = 0
attrs[1] = 0
attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
attrs[3] = 0
attrs[4] = termios.B115200
attrs[5] = termios.B115200
attrs[6][termios.VMIN] = 0
attrs[6][termios.VTIME] = 1
termios.tcsetattr(fd, termios.TCSANOW, attrs)

def send(line, wait):
    os.write(fd, line.encode() + b"\n")
    time.sleep(wait)

send('', 0.5)
send('rm -f %s' % target, 0.8)
n = 0
for i in range(0, len(data), chunk):
    send('echo %s >> %s' % (data[i:i + chunk], target), pace)
    n += 1
    if n % 20 == 0:
        print('chunk %d/%d' % (n, (len(data) + chunk - 1) // chunk), flush=True)
print('sent %d chunks, %d chars' % (n, len(data)))
os.close(fd)
