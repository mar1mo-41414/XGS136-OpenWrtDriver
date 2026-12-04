#!/bin/bash

FN=$(basename $BASH_SOURCE)
export KERNEL=$(uname -r)

#PIPE Switch Status Check
count=$(lspci -d 11ab: | wc -l)

if [ $count -eq 3 ]
then
    logger -t "$FN" "count correct, no fixup"
else
    logger -t "$FN" "count not correct, fixing PCIe devices"
    logger -t "$FN" "0xDEADBEEF PCIe Not Correct, Fixing"
    echo 1 > /sys/bus/pci/devices/0004\:00\:00.0/remove
    sleep 1

    #rescan bus
    echo 1 > /sys/bus/pci/rescan
    sleep 5

    #re-enable memory access to each PIPE
    setpci -s 0004:03:00.0 COMMAND=0x02
    setpci -s 0004:04:00.0 COMMAND=0x02
    setpci -s 0004:05:00.0 COMMAND=0x02
fi

logger -t "$FN" "Loading Modules"
modprobe mvmdio_uio
if [ "x$?" != "x0" ]; then
    logger -s -t "$FN" "Error with modprobe mvmdio_uio"
    exit 1
fi
echo 5 > /sys/bus/pci/devices/0000\:05\:00.0/sriov_numvfs
modprobe octeontx2_npa
if [ "x$?" != "x0" ]; then
    logger -s -t "$FN" "Error with modprobe npa_pf"
    exit 1
fi
modprobe dpi_dma pem_num=2
if [ "x$?" != "x0" ]; then
    logger -s -t "$FN" "Error with modprobe dpi_dma"
    exit 1
fi
modprobe pcie_ep host_sid=0x50000 pem_num=2 epf_num=8
if [ "x$?" != "x0" ]; then
    logger -s -t "$FN" "Error with modprobe pcie_ep"
    exit 1
fi

xgs-reg 0x8E2000000050 1

modprobe mgmt_net
if [ "x$?" != "x0" ]; then
    logger -s -t "$FN" "Error with modprobe mgmt_net"
    exit 1
fi

logger -t "$FN" "Assigning IPv6 link local only Address to MGMT Port"
ifconfig mvmgmt0 hw ether 7c:5a:1c:bc:04:8b
ip -6 address add fe80::7e5a:1cff:febc:48b/10 dev mvmgmt0
ifconfig mvmgmt0 up

modprobe mv_nwa_target
if [ "x$?" != "x0" ]; then
    logger -s -t "$FN" "Error with modprobe mv_nwa_target"
    exit 1
fi

logger -t "$FN" "Starting NPU NetAgent"
cd /usr/marvell;
stdbuf -oL ./NetAgent -e 2>&1 | logger -t NetAgent -p user.info &

logger -t "$FN" "Starting scripts defined in /etc/sophos/dp_startup.conf"
. /etc/sophos/dp_startup.conf
$DP_1UL_STARTUP_SCRIPT $DP_1UL_STARTUP_ARGS 2>&1 | logger -t dpdk -p user.info &

# monitor CPSS logs in logger
touch /tmp/cpss.log
tail -f /tmp/cpss.log | logger -t cpss_agent -p user.info &

logger -t "$FN" "Starting NPU CPSS Agent"
./cpss_agent -daemon

#monitor threads
CPSS_PID=$(pidof cpss_agent)
/usr/sbin/xgs_pid_mapper.sh $CPSS_PID 0 1 0 &

#start cpss cleanup app 
/usr/sbin/cpsslog_cleanup.sh &

logger -t "$FN" "done"
