#!/bin/busybox ash
# Description: Logs all the NPU serial output into a logfile so you can attempt to catch NPU crashes.
# Ideally, should be started from a startup script and run in the background.
# Usage: xgs-npu-serial-logger.sh &

# If /log directory exists, insert log file there
if [ -d "/log" ]; then
    SERIAL_LOG_FILE=${SERIAL_LOG_FILE:-/log/xgs-npu-serial.log}
else
    SERIAL_LOG_FILE=${SERIAL_LOG_FILE:-/var/log/xgs-npu-serial.log}
fi

# Configure ttyS2
stty -F /dev/ttyS2 115200 -parenb -parodd -cmspar cs8 hupcl -cstopb cread clocal -crtscts -ignbrk -brkint -ignpar -parmrk -inpck -istrip -inlcr -igncr -icrnl -ixon -ixoff -iuclc -ixany -imaxbel -iutf8 -opost -olcuc -ocrnl -onlcr -onocr -onlret -ofill -ofdel nl0 cr0 tab0 bs0 vt0 ff0 -isig -icanon -iexten -echo -echoe -echok -echonl -noflsh -xcase -tostop -echoprt -echoctl -echoke -flusho -extproc

echo "$(/bin/date -u +\[%FT%T.%9NZ\]) `basename "$0"` start" >> $SERIAL_LOG_FILE

# Continously read serial and push to log
while read line;
do
    echo $line >> $SERIAL_LOG_FILE
done < /dev/ttyS2
