#!/usr/bin/env python3
"""Send 'busybox reboot' to the NPU target console on /dev/ttyS2.

Opens the tty the same way serlog.py does, nudges for a prompt,
logs in as root if a login prompt shows (no password), then issues
the reboot. Prints everything read from the console.
"""
import os
import sys
import termios
import time

dev = "/dev/ttyS2"
fd = os.open(dev, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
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

buf = b""


def drain(seconds):
    global buf
    end = time.time() + seconds
    while time.time() < end:
        try:
            data = os.read(fd, 4096)
            if data:
                buf += data
                sys.stdout.write(data.decode(errors="replace"))
                sys.stdout.flush()
        except BlockingIOError:
            pass
        except OSError:
            break
        time.sleep(0.1)


os.write(fd, b"\r\n")
drain(2)
if b"login:" in buf:
    os.write(fd, b"root\r\n")
    drain(2)
os.write(fd, b"busybox reboot\r\n")
drain(3)
print("\n[target_reboot] command sent")
os.close(fd)
