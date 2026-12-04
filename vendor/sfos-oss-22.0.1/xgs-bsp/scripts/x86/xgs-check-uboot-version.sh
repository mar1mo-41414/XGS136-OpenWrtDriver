#!/bin/busybox ash
################################################################################
## This script checks to see if the NPU SPI boot image has a version mismatch ##
################################################################################

SOPHOS_FW_DIR=${SOPHOS_FW_DIR:-/opt/sophos/npu-fw}
LOG_TAG=${LOG_TAG:-$(/bin/date -u +\[%FT%T.%9NZ\])}
LOG_FILE=${LOG_FILE:-/tmp/xgs-npu-fw.log}
UBOOT_DIR=${SOPHOS_FW_DIR}/boot
export IP_ADDR=$(xgs-arm-ip6-addr.sh)

# Exit if management interface is not usable
ping6 -c 1 -W 3 ${IP_ADDR} >/dev/null 2>&1
if [ "x$?" != "x0" ]; then
    echo "${LOG_TAG} ERROR: PCI NPU management interface is not up or not working." | tee -a ${LOG_FILE}
    exit 1
fi

# Determine platform
export partno=$(xgs-platform npu0.assembly.partno | cut -d= -f2)
if [ "x$partno" = "x" ]; then
    echo "${LOG_TAG} ERROR: xgs-platform could not find partno" | tee -a ${LOG_FILE}
    exit 1
fi
case "$partno" in
    AMDA0200-0001|AMDA0200-0002|AMDA0200-0003|AMDA0200-0004)
	platform=xgsdt1
	;;
    AMDA0201-0001|AMDA0201-0002|AMDA0201-0003|AMDA0201-0004)
	platform=xgsdt2-126136
	;;
    AMDA0208-0001|AMDA0208-0002)
	platform=xgsdt2-116
	;;
    AMDA0224-0001)
	platform=xgsdt2-138
	;;
    AMDA0202-0001|AMDA0202-0002)
	platform=xgs1us
	;;
    AMDA0202-0003|AMDA0202-0004)
	platform=xgs1us
	;;
    AMDA0203-0001|AMDA0203-0002|AMDA0228-0001|AMDA0228-0002)
	platform=xgs1ul
	;;
    AMDA0228-0001|AMDA0228-0002|AMDA0228-0003)
	platform=xgs1ul_4x80
	;;
    AMDA0204-0001|AMDA0204-0002|AMDA0204-0099|AMDA0225-0001|AMDA0225-0099)
	platform=xgs2u
	;;
    AMDA0205-0001|AMDA0226-0001)
	platform=xgs2ub
	;;
    *)
	echo "${LOG_TAG} ERROR: unknown system" | tee -a ${LOG_FILE}
	exit 1
esac

platform_uboot=${platform}-boot.img
platform_uboot_fp=${UBOOT_DIR}/${platform_uboot}

# Verify uboot image exists
if [ ! -f "$platform_uboot_fp" ]; then
    echo "${LOG_TAG} ERROR: $platform_uboot_fp not found!" | tee -a ${LOG_FILE}
    exit 1
fi

# Get available uboot version
ver_avail=`strings ${platform_uboot_fp} | grep "U-Boot 20" | head -n1`
echo "${LOG_TAG} uboot ver_available: ${ver_avail}" | tee -a ${LOG_FILE}

# Get installed uboot version
ver_installed=`xgs-ssh.sh strings /dev/mtd0 | grep "U-Boot 20" | head -n1`
echo "${LOG_TAG} uboot ver_installed: ${ver_installed}" | tee -a ${LOG_FILE}

# Exit if versions match
if [ "$ver_avail" = "$ver_installed" ]; then
  exit 0
fi

echo ""
echo "${LOG_TAG} uboot Version mismatch detected" | tee -a ${LOG_FILE}

exit 3
