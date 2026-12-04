#!/bin/busybox ash

# gather some general system information

echo $0 $(/bin/date -u +\[%FT%T.%9NZ\])
echo "hostname" $(hostname)
cat /proc/cpuinfo | grep "model name" | head -n1
cat /proc/cpuinfo | grep "processor" | tail -n1
dmidecode -t1 | grep "Version:"
dmidecode -t1 | grep "Serial Number:"
uname -a
uname -v | grep Ubuntu >/dev/null 2>&1
if [ "x$?" = "x0" ]; then
    lsb_release -a
    dpkg -l | grep xgs
    service systemd-networkd status  | grep "Active:" | grep running >/dev/null 2>&1
    if [ "x$?" = "x0" ]; then
	echo "It appears systemd-networkd is running."
    fi
    service network-manager status | grep "Active:" | grep running >/dev/null 2>&1
    if [ "x$?" = "x0" ]; then
	echo "It appears network-manager is running."
    fi
else
    echo "SFOS version file" $(cat /etc/version)
fi
echo "X86 command line" $(cat /proc/cmdline)

lspci -n | grep 177d:a300 >/dev/null 2>&1
export OCTEON_TX=$?
lspci -n | grep 177d:b200 >/dev/null 2>&1
export OCTEON_TX2=$?
lspci -n | grep 177d:b100 >/dev/null 2>&1
export OCTEON_TX2_98XX=$?
lspci -n | grep 11ab:7080 >/dev/null 2>&1
export ARMADA=$?
if [ "x$ARMADA" = "x0" ]; then
    echo "ARMADA detected on PCIe BUS"
elif [ "x$OCTEON_TX" = "x0" ]; then
    echo "OCTEON 83XX detected on PCIe BUS"
elif [ "x$OCTEON_TX2" = "x0" ]; then
    echo "OCTEON 96XX detected on PCIe BUS"
elif [ "x$OCTEON_TX2_98XX" = "x0" ]; then
    echo "OCTEON 98XX detected on PCIe BUS"
else
    echo "NO NPU detected on PCIe BUS"
fi

xgs-platform npu0.assembly.partno
xgs-platform npu0.assembly.revision
xgs-platform npu0.assembly.serial
xgs-platform npu0.class

xgs-platform npu0.slotA.present
if [ "$(xgs-platform npu0.slotA.present)x" = "npu0.slotA.present=1x" ]; then
    xgs-platform npu0.slotA.assembly.partno
    xgs-platform npu0.slotA.assembly.revision
    xgs-platform npu0.slotA.assembly.serial
    xgs-platform npu0.slotA.module.serial
fi
xgs-platform npu0.slotB.present
if [ "$(xgs-platform npu0.slotB.present)x" = "npu0.slotB.present=1x" ]; then
    xgs-platform npu0.slotB.assembly.partno
    xgs-platform npu0.slotB.assembly.revision
    xgs-platform npu0.slotB.assembly.serial
    xgs-platform npu0.slotB.module.serial
fi
xgs-platform npu0.slotC.present
if [ "$(xgs-platform npu0.slotC.present)x" = "npu0.slotC.present=1x" ]; then
    xgs-platform npu0.slotC.assembly.partno
    xgs-platform npu0.slotC.assembly.revision
    xgs-platform npu0.slotC.assembly.serial
    xgs-platform npu0.slotC.module.serial
fi
xgs-platform npu0.slotD.present
if [ "$(xgs-platform npu0.slotD.present)x" = "npu0.slotD.present=1x" ]; then
    xgs-platform npu0.slotD.assembly.partno
    xgs-platform npu0.slotD.assembly.revision
    xgs-platform npu0.slotD.assembly.serial
    xgs-platform npu0.slotD.module.serial
fi

export IP_ADDR=$(xgs-arm-ip6-addr.sh)
ping6 -c 1 -W 3 ${IP_ADDR} >/dev/null 2>&1
if [ "x$?" != "x0" ]; then
    echo "NPU management interface not up. Cannot check running firmware versions."
else
    echo "NPU SDK version" $(xgs-ssh.sh "cat /etc/sophos/version-sdk")
    echo "NPU rootfs version" $(xgs-ssh.sh "cat /etc/sophos/version-rootfs")
    xgs-ssh.sh strings /dev/mtd0 | grep "U-Boot 20" | head -n1
    echo "NPU SFOS version file" $(xgs-ssh.sh "cat /etc/sfversion")
    echo "NPU running partition is" $(xgs-ssh.sh "lsblk -l | grep '/$' | cut -d'p' -f2 | cut -d' ' -f1")
    xgs-cpld-update -r
    xgs-aqr-update -r
    if [ "x$OCTEON_TX2" = "x0" ]; then
	xgs-ssh.sh "sensors"
    fi
fi
