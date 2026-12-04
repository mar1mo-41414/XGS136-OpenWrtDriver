#!/bin/bash

FN=$(basename $BASH_SOURCE)
export KERNEL=$(uname -r)
export PATH=/usr/marvell:$PATH

export revision=`cut -d= -f2 <<<$(xgs-platform npu0.assembly.revision)`

# Turn all of the speed LEDs off
gpioset 3 0=1 1=1 2=1 3=1 4=1 5=1 6=1 7=1 8=1 9=1 10=1 11=1 12=1 13=1 14=1 15=1

if [ "x$revision" = "x01" ] || [ "x$revision" = "x02" ]; then
    logger -t "$FN" "Resetting 88E6193X switch to bring ports down"
    gpioset 2 17=0; sleep 1; gpioset 2 17=1; sleep 1
fi

logger -t "$FN" "Loading Modules"

modprobe mvmdio_uio
export pxeboot=`fw_printenv pxeboot | cut -d= -f2`
if [ "x$pxeboot" = "x1" ]; then
    /usr/sbin/xgs_dt_ipxe_target_setup.sh
fi

export PATH=/usr/marvell:$PATH

logger -t "$FN" "Starting pcie management interface"
. /etc/sophos/dp_startup.conf
$DP_DT1_STARTUP_SCRIPT $DP_DT1_STARTUP_ARGS &

logger -t "$FN" "Waiting for mvmgmt0 to be up."
sleep 5
max_retry=15
ifconfig mvmgmt0 > /dev/null 2>&1
while [ $? != 0 ] && [ $max_retry -ge 0 ]
do
    sleep 1
    max_retry=$(($max_retry-1))
    ifconfig mvmgmt0 > /dev/null 2>&1
done
ifconfig mvmgmt0 > /dev/null 2>&1
if [ $? != 0 ]; then
    logger -s -t "$FN" "Error : could not find MGMT Port"
    exit 1
fi

logger -t "$FN" "done"
