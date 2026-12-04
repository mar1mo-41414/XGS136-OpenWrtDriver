#!/bin/bash

FN=$(basename $BASH_SOURCE)
export KERNEL=$(uname -r)

# program the PCIe EEPROM if needed.
/usr/sbin/xgs_1us_pcie_eeprom.sh

logger -t "$FN" "Loading Modules"
insmod /lib/modules/$KERNEL/extra/mvmdio_uio.ko

# fixup (NHD-2496) - Disable FS_LOOP on AMD CPU Power Supply 
xgs-cpld 0x31 0xfc0
xgs-cpld 0x30 0x540140d0

echo 5 > /sys/bus/pci/devices/0000\:0b\:00.0/sriov_numvfs
modprobe dpi_dma
modprobe pcie_ep

insmod /lib/modules/$KERNEL/extra/mgmt_net.ko

# set the slot A MDIO bus to 2.5MHz
xgs-reg 0x87e005003898 0x12a0

logger -t "$FN" "Assigning IPv6 link local only Address to MGMT Port"
ifconfig mvmgmt0 hw ether 7c:5a:1c:bc:04:8b
ip -6 address add fe80::7e5a:1cff:febc:48b/10 dev mvmgmt0
ifconfig mvmgmt0 up

logger -t "$FN" "Starting UMSD_NPU"
stdbuf -oL /usr/marvell/UMSD_NPU 2>&1 | logger -t UMSD_NPU -p user.info &

logger -t "$FN" "Loading mv_nwa_target.ko"
modprobe mv_nwa_target
if [ "x$?" != "x0" ]; then
    logger -s -t "$FN" "Error with modprobe mv_nwa_target"
    exit 1
fi

logger -t "$FN" "Starting NPU NetAgent"
cd /usr/marvell;
stdbuf -oL ./NetAgent 2>&1 | logger -t NetAgent -p user.info &

logger -t "$FN" "Starting scripts defined in /etc/sophos/dp_startup.conf"
. /etc/sophos/dp_startup.conf
$DP_1US_STARTUP_SCRIPT $DP_1US_STARTUP_ARGS 2>&1 | logger -t dpdk -p user.info &

#set low fan speed mode for 2xxx series appliances
#repurposes the CPLD_INT_L pin which was never used (NPU GPIO PIN 48)
#low = 2xxx series, default is high (pulled up on the baseboard)
export partno=`cut -d= -f2 <<<$(xgs-platform npu0.assembly.partno)`
if [ "x$partno" = "x" ]; then
    logger -s -t "$FN" "Error! xgs-platform could not find partno"
    exit 1
fi
case "$partno" in
    AMDA0202-0001|AMDA0202-0002)
       	gpioset gpiochip0 48=0
        ;;
    *)
esac

logger -t "$FN" "done"
