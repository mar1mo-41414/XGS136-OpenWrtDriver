#!/usr/bin/env python3
"""Send command lines to the target console on /dev/ttyS2.

Usage: tty_cmd.py <wait_after_s> <line1> [line2 ...]
Each line is sent followed by CR, with a short pause between lines.
Console output is captured by the resident serlog.py into
/tmp/ttyS2.log; this script only writes.
"""
import os
import sys
import termios
import time

wait_after = float(sys.argv[1])
lines = sys.argv[2:]

fd = os.open("/dev/ttyS2", os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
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

os.write(fd, b"\r\n")
time.sleep(1)
for ln in lines:
    os.write(fd, ln.encode() + b"\r\n")
    time.sleep(0.6)
time.sleep(wait_after)
os.close(fd)
print("sent %d lines" % len(lines))
