#!/bin/bash
###############################################################################
## This script updates the NPU SPI boot image if there is a version mismatch ##
###############################################################################

LOG_TAG=${LOG_TAG:-$(date -u +\[%FT%T.%9NZ\])}
LOG_FILE=${LOG_FILE:-/tmp/xgs-npu-fw.log}
UBOOT_DIR=/boot

# Determine platform
export partno=$(xgs-platform npu0.assembly.partno | cut -d= -f2)
if [ "x$partno" = "x" ]; then
    echo "${LOG_TAG} ERROR: xgs-platform could not find partno" | tee -a ${LOG_FILE}
    exit 1
fi
case "$partno" in
    AMDA0200-0001|AMDA0200-0002|AMDA0200-0003|AMDA0200-0004)
	platform=xgsdt1
	setmac=1
	envpart=1
	preserve_rom_script=0
	platform_uboot_env=${platform}-boot-env.bin
	;;
    AMDA0201-0001|AMDA0201-0002|AMDA0201-0003|AMDA0201-0004)
	platform=xgsdt2-126136
	setmac=1
	envpart=1
	preserve_rom_script=0
	platform_uboot_env=${platform}-boot-env.bin
	;;
    AMDA0208-0001|AMDA0208-0002)
	platform=xgsdt2-116
	setmac=1
	envpart=1
	preserve_rom_script=0
	platform_uboot_env=${platform}-boot-env.bin
	;;
    AMDA0224-0001)
	platform=xgsdt2-138
	setmac=1
	envpart=1
	preserve_rom_script=0
	platform_uboot_env=${platform}-boot-env.bin
	;;
    AMDA0202-0001|AMDA0202-0002)
	platform=xgs1us
	setmac=0
	envpart=2
	preserve_rom_script=0
	platform_uboot_env=${platform}-2xxx-boot-env.bin
	;;
    AMDA0202-0003|AMDA0202-0004)
	platform=xgs1us
	setmac=0
	envpart=2
	preserve_rom_script=0
	platform_uboot_env=${platform}-3xxx-boot-env.bin
	;;
    AMDA0203-0001|AMDA0203-0002|AMDA0228-0001|AMDA0228-0002)
	platform=xgs1ul
	setmac=0
	envpart=1
	preserve_rom_script=${preserve_rom_script:-1}
	platform_uboot_env=${platform}-boot-env.bin
	;;
    AMDA0228-0001|AMDA0228-0002|AMDA0228-0003)
	platform=xgs1ul_4x80
	setmac=0
	envpart=1
	preserve_rom_script=${preserve_rom_script:-1}
	platform_uboot_env=${platform}-boot-env.bin
	;;
    AMDA0204-0001|AMDA0204-0002|AMDA0204-0099|AMDA0225-0099|AMDA0225-0001)
	platform=xgs2u
	setmac=0
	envpart=1
	preserve_rom_script=${preserve_rom_script:-1}
	platform_uboot_env=${platform}-boot-env.bin
	;;
    AMDA0205-0001|AMDA0226-0001)
	platform=xgs2ub
	setmac=0
	envpart=1
	preserve_rom_script=${preserve_rom_script:-1}
	platform_uboot_env=${platform}-boot-env.bin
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
ver_installed=`strings /dev/mtd0 | grep "U-Boot 20" | head -n1`
echo "${LOG_TAG} uboot ver_installed: ${ver_installed}" | tee -a ${LOG_FILE}

# Exit if versions match
if [ "$ver_avail" = "$ver_installed" ] && [ "x$FORCE_UBOOT_UPDATE" != "x1" ]; then
  exit 0
fi

echo ""
echo "${LOG_TAG} uboot Version mismatch detected" | tee -a ${LOG_FILE}

current_partition=`fw_printenv bootcmd | cut -d' ' -f3 | cut -d':' -f2`

echo "Flashing available uboot image. Do not interrupt or reset the appliance."
if [ "x$preserve_rom_script" = "x1" ]; then
    cp ${UBOOT_DIR}/${platform_uboot} /tmp/
    cp ${UBOOT_DIR}/${platform_uboot_env} /tmp/
    export UBOOT_DIR="/tmp"
    cd /tmp
    xgs-octtx2rs -e script.bin  || true
    xgs-octtx2rs -i script.bin -f ${platform_uboot} || true
    cd
fi
flashcp -v ${UBOOT_DIR}/${platform_uboot} /dev/mtd0
if [ $? -eq 0 ]; then
    uversion=$(strings /dev/mtd0 | grep "U-Boot 20" | head -n1)
    echo "${LOG_TAG} uboot installed successfully: $uversion" | tee -a ${LOG_FILE}
fi
flashcp -v ${UBOOT_DIR}/${platform_uboot_env} /dev/mtd${envpart}
fw_setenv partno $partno
if [ "x$setmac" = "x1" ]; then
    export macaddr=$(xgs-platform npu0.bp0.port0.mac | cut -d= -f2)
    fw_setenv ethaddr $macaddr
fi
xgs-rootfs-set-boot.sh ${current_partition}

exit 3
