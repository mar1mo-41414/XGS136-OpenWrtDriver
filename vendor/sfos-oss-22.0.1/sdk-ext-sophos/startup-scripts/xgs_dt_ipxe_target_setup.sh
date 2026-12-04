#!/bin/bash

# init the switch for port 1
xgs-mvl6193-init

KREL=`uname -r`

# sysfs entry for monitoring the remote host state
HOST=/sys/module/mv_armada_ep/drivers/platform\:armada-ep/host_is_alive
# assign the normal mac address for the port and pass it on to the remote host
export macaddr=$(xgs-platform npu0.eth0.mac | cut -d= -f2)

# sysfs entry for reading/writing the remote host MAC
MAC=/sys/module/mv_armada_ep/drivers/platform\:armada-ep/cp0\:armada-ep/host_mac

insmod /usr/lib/modules/${KREL}/extra/mv_facility_trgt_dma.ko
insmod /usr/lib/modules/${KREL}/extra/mv_armada_ep.ko
insmod /usr/lib/modules/${KREL}/extra/mv_pcinet_trgt.ko

echo $macaddr > $MAC

brctl addbr br0
brctl addif br0 eth0
brctl addif br0 mvmgmt0

ifconfig eth0 up
ifconfig mvmgmt0 up
ifconfig br0 up

echo "### MAC contains $(cat $MAC) ###"
is_alive=`cat $HOST`
echo "is_alive $is_alive"
while [[ "$is_alive" == "1" ]]; do
    sleep 2
    is_alive=`cat $HOST`
    echo "is_alive $is_alive"
done

#TIMEOUT=2
#num=0
#echo "### MAC contains $(cat $MAC) ###"
#echo "### is_alive $(cat $HOST) ###"
#echo "### num ${num} ###"
#while true; do
#    sleep 2
#    is_alive=$(cat $HOST)
#    if [ "${is_alive}" = "1" ]; then
#       echo "### is_alive $is_alive ###"
#       continue
#    else
#	if [ "${num}" = "${TIMEOUT}" ]; then
#	    echo "timing out"
#	    break
#	else
#	    num=$(expr $num + 1)
#	fi
#       echo "### num ${num} is_alive $is_alive ###"
#    fi
#done

echo "Host is dead, tear down drivers"

ifconfig br0 down
ifconfig mvmgmt0 down
ifconfig eth0 down

brctl delif br0 mvmgmt0
brctl delif br0 eth0
brctl delbr br0

rmmod mv_pcinet_trgt
rmmod mv_armada_ep
rmmod mv_facility_trgt_dma

exit 0
