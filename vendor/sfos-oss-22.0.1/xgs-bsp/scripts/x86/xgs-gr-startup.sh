#!/bin/busybox ash

LOG_TAG=${LOG_TAG:-$(/bin/date -u +\[%FT%T.%9NZ\])}
echo "xgs-gr-startup.sh starting ${LOG_TAG}"

export IES_SERVER_PORT_FILE=$(xgs-gr-ispf.sh)

cat /proc/cpuinfo | grep "Atom" | grep "P69" >/dev/null 2>&1
export GR=$?
if [ "x$GR" != "x0" ]; then
    echo "Grand Ridge CPU not detected! ${LOG_TAG}"
    exit 1
fi

echo "Loading Standard UIO Driver"
modprobe -q uio

echo "Loading Grand Ridge QAT driver"
modprobe authenc
# install Intel QAT with GR support
insmod /lib/modules/`uname -r`/extra/intel_qat.ko

echo "Loading Standard VFIO, VFIO-PCI Drivers"
modprobe vfio
modprobe vfio-pci
modprobe vfio_iommu_type1

echo "Loading Intel Grand Ridge Specific Drivers"
echo "ice_sw with 256 Queues reserved"
modprobe ice_sw lan_vf=1 lan_vf_qps_rsvd=256 fwlog_level=2
modprobe ice_sw_ae quiet=1

echo "Intel Switch Driver"
modprobe ies

echo "Intel adk_netd Driver"
modprobe adk_netd lan_vf=1
sleep 4

echo "netdev driver upport"
modprobe upport

echo "I3C driver support"
modprobe i3c_rdk

echo "Create 20 VFs, 1x per physical port on the system"
echo 20 > /sys/devices/pci0000:f4/0000:f4:04.0/0000:f5:00.0/sriov_numvfs

echo "starting Intel Switch Server, waits 10 seconds"
iesserver &
sleep 10

# TODO get rid of conditional once we're off the mockups.
if [ -e /root/gr_mockup.txt ]; then
    xgs-platform-init -m /root/gr_mockup.txt || exit 1
else
    xgs-platform-init -p || exit 1
fi

for v in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19
do
    ip link set dev nac_eth0 vf $v spoofchk off trust on
done

echo "starting link managment application"
lma || exit 1

modprobe qat_300xx
adf_ctl down
adf_ctl -c /opt/sophos/etc/300xx_dev0.conf.sym.inline up
modprobe usdm_drv
modprobe ipsec_inline type=1

. /etc/sophos/dp_startup.conf || exit 1
$DP_1US_STARTUP_SCRIPT $DP_1US_STARTUP_ARGS 2>&1 &
