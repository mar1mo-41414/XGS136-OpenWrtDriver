#!/bin/bash

FN=$(basename $BASH_SOURCE)
export KERNEL=$(uname -r)

logger -t "$FN" "Loading Modules"

modprobe mvmdio_uio
export pxeboot=`fw_printenv pxeboot | cut -d= -f2`
if [ "x$pxeboot" = "x1" ]; then
    /usr/sbin/xgs_dt_ipxe_target_setup.sh
fi

export PATH=/usr/marvell:$PATH

logger -t "$FN" "Starting pcie management interface"
. /etc/sophos/dp_startup.conf
$DP_DT2_STARTUP_SCRIPT $DP_DT2_STARTUP_ARGS &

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
