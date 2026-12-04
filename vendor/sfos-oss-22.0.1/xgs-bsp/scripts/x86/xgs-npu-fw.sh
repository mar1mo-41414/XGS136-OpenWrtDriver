#!/bin/busybox ash
#############################################################
## This script runs all of the firmware update pieces      ##
## Must be run with working NPU management interface       ##
## Must be run with ROOT privileges                        ##
#############################################################

SOPHOS_FW_DIR=${SOPHOS_FW_DIR:-/opt/sophos/npu-fw}
LOG_TAG=${LOG_TAG:-$(/bin/date -u +\[%FT%T.%9NZ\])}
LOG_FILE=${LOG_FILE:-/tmp/xgs-npu-fw.log}
PC_REQUIRED=0
# Verify ROOT SU SUPERUSER
which id >/dev/null 2>&1
if [ $? -eq 0 ]; then
    if [ `id -u` -ne 0 ]; then
	echo "${LOG_TAG} ERROR: This script must run with root privileges" | tee -a ${LOG_FILE}
	exit 1
    fi
fi

export IP_ADDR=$(xgs-arm-ip6-addr.sh)
ping6 -c 1 -W 3 ${IP_ADDR} >/dev/null 2>&1
if [ "x$?" != "x0" ]; then
    echo "${LOG_TAG} ERROR: PCI NPU management interface is not up or not working." | tee -a ${LOG_FILE}
    exit 1
fi

xgs-platform npu0.device1.mdio_offset | grep "not found" >/dev/null 2>&1
if [ $? -eq 1 ]; then
    xgs-ssh.sh "xgs-mdio -q"
    if [ $? -ne 0 ]; then
	echo "${LOG_TAG} ERROR: Wait for NetAgent failed." | tee -a ${LOG_FILE}
	exit 1
    fi
fi

xgs-npu-uboot-update.sh
PRC=$?
if [ $PRC -ne 0 ] && [ $PRC -ne 3 ]; then
    echo "${LOG_TAG} ERROR: updating uboot" | tee -a ${LOG_FILE}
    exit 1
fi

xgs-npu-rootfs-update.sh
if [ $? = 1 ]; then
    echo "${LOG_TAG} ERROR: updating rootfs" | tee -a ${LOG_FILE}
    exit 1
fi
xgs-npu-rootfs-set-boot.sh
if [ $? = 1 ]; then
    echo "${LOG_TAG} ERROR: switching to new rootfs" | tee -a ${LOG_FILE}
    exit 1
fi

xgs-cpld-update | tee -a ${LOG_FILE}
if [ $? = 1 ]; then
    echo "${LOG_TAG} ERROR: updating CPLDs" | tee -a ${LOG_FILE}
    exit 1
fi
if [ $? = 2 ]; then
    echo "Power cycle will be required because of CPLD updates." | tee -a ${LOG_FILE}
    PC_REQUIRED=2
fi

if [ "x${NO_AQR_CHECK}" != "x1" ]; then
    xgs-aqr-update | tee -a ${LOG_FILE}
    if [ $? = 1 ]; then
	echo "${LOG_TAG} ERROR: updating PHY firmware" | tee -a ${LOG_FILE}
	exit 1
    fi
fi

if [ "x${NO_CUX_CHECK}" != "x1" ]; then
    xgs-cux3610-update | tee -a ${LOG_FILE}
    if [ $? = 1 ]; then
	echo "${LOG_TAG} ERROR: updating CUX PHY firmware" | tee -a ${LOG_FILE}
	exit 1
    fi
fi

exit $PC_REQUIRED
