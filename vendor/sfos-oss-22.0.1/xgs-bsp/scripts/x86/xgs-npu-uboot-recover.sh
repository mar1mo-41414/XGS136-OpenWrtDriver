#!/bin/busybox ash
###############################################################################
## This script updates the NPU SPI boot image through the X86 SPI USB access ##
###############################################################################

SOPHOS_FW_DIR=${SOPHOS_FW_DIR:-/opt/sophos/npu-fw}
UBOOT_DIR=${SOPHOS_FW_DIR}/boot

export OCTEON_MOD=$(lsmod | grep octeon_drv | head -n1 | cut -d" " -f1)
export ARMADA_MOD=$(lsmod | grep mv_armada_drv | head -n1 | cut -d" " -f1)

if [ "x$OCTEON_MOD" != "x" ]; then
    echo "Error! Recovery cannot be ran with any Marvell kernel modules loaded."
    exit 1
fi
if [ "x$ARMADA_MOD" != "x" ]; then
    echo "Error! Recovery cannot be ran with any Marvell kernel modules loaded."
    exit 1
fi

# Determine platform
export partno=$(xgs-usb-spi-flash -p)
if [ "x$partno" = "x" ]; then
    echo "Error! xgs-usb-spi-flash could not find partno"
    exit 1
fi
case "$partno" in
    AMDA0200)
	platform=xgsdt1
	envaddr=0x3f0000
	platform_uboot_env=${UBOOT_DIR}/${platform}-boot-env.bin
	;;
    AMDA0201)
	platform=xgsdt2-126136
	envaddr=0x3f0000
	platform_uboot_env=${UBOOT_DIR}/${platform}-boot-env.bin
	;;
    AMDA0208)
	platform=xgsdt2-116
	envaddr=0x3f0000
	platform_uboot_env=${UBOOT_DIR}/${platform}-boot-env.bin
	;;
    AMDA0224)
	platform=xgsdt2-138
	envaddr=0x3f0000
	platform_uboot_env=${UBOOT_DIR}/${platform}-boot-env.bin
	;;
    AMDA0202)
	platform=xgs1us
	envaddr=0xf00000
	platform_uboot_env=${UBOOT_DIR}/${platform}-3xxx-boot-env.bin
	;;
    AMDA0203)
	platform=xgs1ul
	envaddr=0xf00000
	miaddr=0xff0000
	platform_uboot_env=${UBOOT_DIR}/${platform}-boot-env.bin
	platform_uboot_mi=${UBOOT_DIR}/${platform}-boot-mi.dtb
	;;
    AMDA0228)
	platform=xgs1ul_4x80
	envaddr=0xf00000
	miaddr=0xff0000
	platform_uboot_env=${UBOOT_DIR}/${platform}-boot-env.bin
	platform_uboot_mi=${UBOOT_DIR}/${platform}-boot-mi.dtb
	;;
    AMDA0204|AMDA0225)
	platform=xgs2u
	envaddr=0xf00000
	miaddr=0xff0000
	platform_uboot_env=${UBOOT_DIR}/${platform}-boot-env.bin
	platform_uboot_mi=${UBOOT_DIR}/${platform}-boot-mi.dtb
	;;
    AMDA0205|AMDA0226)
	platform=xgs2ub
	envaddr=0xf00000
	miaddr=0xff0000
	platform_uboot_env=${UBOOT_DIR}/${platform}-boot-env.bin
	platform_uboot_mi=${UBOOT_DIR}/${platform}-boot-mi.dtb
	;;
    *)
	echo "Error: unknown system"
	exit 1
esac

platform_uboot_fp=${UBOOT_DIR}/${platform}-boot.img

# Verify uboot image exists
if [ ! -f "$platform_uboot_fp" ]; then
  echo "ERROR: $platform_uboot_fp not found!"; exit 1
fi

if [ "x$UBOOT_ENV_ONLY" != "x1" ]; then
    echo "Flashing uboot image. This may take up to 20 minutes."
    xgs-usb-spi-flash -w $wip -i -f ${platform_uboot_fp}
fi
echo "Flashing uboot environment block."
xgs-usb-spi-flash -w $wip -k -i -a ${envaddr} -f ${platform_uboot_env}
if [ "x$UBOOT_ENV_ONLY" != "x1" ]; then
    if [ "x$miaddr" != "x" ]; then
	xgs-usb-spi-flash -w $wip -k -i -a ${miaddr} -f ${platform_uboot_mi}
    fi
fi

exit 0
