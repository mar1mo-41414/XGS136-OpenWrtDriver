#!/usr/bin/env python3
"""Serial console logger: reads a tty, writes timestamped lines to a log file.

Usage: serlog.py <device> <baud> <logfile>
- Timestamps each completed line with local time (ms resolution).
- Flushes a partial line after 1.5 s without a newline so panic output
  without trailing newline is not lost.
- Reopens the device if it disappears.
"""
import os
import sys
import termios
import time

def open_port(dev, baud):
    fd = os.open(dev, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    # raw mode
    attrs[0] = 0  # iflag
    attrs[1] = 0  # oflag
    attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL  # cflag
    attrs[3] = 0  # lflag
    speed = getattr(termios, "B%d" % baud)
    attrs[4] = speed  # ispeed
    attrs[5] = speed  # ospeed
    attrs[6][termios.VMIN] = 0
    attrs[6][termios.VTIME] = 1  # 0.1 s read timeout
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd

def ts():
    t = time.time()
    lt = time.localtime(t)
    return time.strftime("%Y-%m-%d %H:%M:%S", lt) + ".%03d" % int((t % 1) * 1000)

def main():
    dev, baud, logpath = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    log = open(logpath, "a", buffering=1)  # line buffered
    log.write("[%s] serlog start dev=%s baud=%d pid=%d\n" % (ts(), dev, baud, os.getpid()))
    fd = None
    buf = b""
    last_byte = time.time()
    while True:
        if fd is None:
            try:
                fd = open_port(dev, baud)
                log.write("[%s] port opened\n" % ts())
            except OSError as e:
                log.write("[%s] open failed: %s\n" % (ts(), e))
                time.sleep(2)
                continue
        try:
            data = os.read(fd, 4096)
        except BlockingIOError:
            data = b""
        except OSError as e:
            data = b""
            try:
                os.close(fd)
            except OSError:
                pass
            fd = None
            log.write("[%s] read error (%s), will reopen\n" % (ts(), e))
            time.sleep(1)
            continue
        now = time.time()
        if data:
            last_byte = now
            buf += data
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                text = line.rstrip(b"\r").decode("utf-8", "replace")
                log.write("[%s] %s\n" % (ts(), text))
        else:
            if buf and now - last_byte > 1.5:
                text = buf.rstrip(b"\r").decode("utf-8", "replace")
                log.write("[%s] %s <partial>\n" % (ts(), text))
                buf = b""
            time.sleep(0.05)

if __name__ == "__main__":
    main()
