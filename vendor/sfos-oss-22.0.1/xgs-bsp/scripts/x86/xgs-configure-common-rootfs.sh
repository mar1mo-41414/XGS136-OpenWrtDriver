#!/bin/busybox ash
###############################################################################
## This script creates a platform specific rootfs out of the common one      ##
## Must be run with ROOT privileges                                          ##
###############################################################################

platform=$1
workdir=$2
keep_workdir=$3

SOPHOS_FW_DIR=${SOPHOS_FW_DIR:-/opt/sophos/npu-fw}
LOG_TAG=${LOG_TAG:-$(/bin/date -u +\[%FT%T.%9NZ\])}
LOG_FILE=${LOG_FILE:-/tmp/xgs-npu-fw.log}
COMMON_ROOTFS=${SOPHOS_FW_DIR}/rootfs.tar
OUTPUT_DIR=${SOPHOS_FW_DIR}/../$platform
OUTPUT_NAME=rootfs.tar
export extract_dir=${extract_dir:-/tmp}
DEFAULT_WORKDIR=${extract_dir}/xgs-configure-common-rootfs-$$
BASE=$PWD

#-- Configuration parameters -----------
usage() {
    echo """
Usage: $0 <system> <workdir> [-k]
<system>:
    xgs1us
    xgs1ul
    xgs1ul_4x80
    xgs2u
    xgs2ub
    xgsdt1
    xgsdt2-116
    xgsdt2-126136
    xgsdt2-138
<workdir>
    Location to untar the unified rootfs for platform specific modifications.
    By default, it will go in DEFAULT_WORKDIR.
optional parameters are:
   -k    Keep workdir after modifications are made. (Do NOT delete)
"""
}

if [ $# -eq 0 ]; then
    echo "No Arguments supplied.";
    usage >&2; exit 0
fi

k_platform=$platform
case $platform in
    xgs1us)
        npu='OCTEONTX'
        ;;
    xgs1ul)
        npu='OCTEONTX2'
        ;;
    xgs1ul_4x80)
        npu='OCTEONTX2'
        ;;
    xgs2u)
        npu='OCTEONTX2'
        ;;
    xgs2ub)
        npu='OCTEONTX2-98XX'
        ;;
    xgsdt1)
        npu='ARMADA'
        ;;
    xgsdt2-116)
        npu='ARMADA'
        ;;
    xgsdt2-126136)
        npu='ARMADA'
        ;;
    xgsdt2-138)
        npu='ARMADA'
	k_platform=xgsdt2-126136
        ;;
    *)
        echo "${LOG_TAG} ERROR: unknown system" | tee -a ${LOG_FILE}
        usage >&2; exit 1
        ;;
esac

# Verify ROOT SU SUPERUSER
which id >/dev/null 2>&1
if [ $? -eq 0 ]; then
    if [ `id -u` -ne 0 ]; then
	echo "${LOG_TAG} ERROR: This script must run with root privileges" | tee -a ${LOG_FILE}
	exit 1
    fi
fi

if [ -z "$workdir" ]; then
    workdir=$DEFAULT_WORKDIR
fi

# Verify common rootfs exists
if [ ! -f "$COMMON_ROOTFS" ]; then
    export COMMON_ROOTFS_CCMD=z
    export COMMON_ROOTFS=${COMMON_ROOTFS}.gz
    if [ ! -f "$COMMON_ROOTFS" ]; then
	echo "${LOG_TAG} ERROR: $COMMON_ROOTFS not found!" | tee -a ${LOG_FILE}
	exit 1
    fi
fi

mkdir -p $workdir || exit 1
workdir=`cd $workdir; pwd`
tar xf${COMMON_ROOTFS_CCMD} $COMMON_ROOTFS -C $workdir  || exit 1

#-- Manipulate data in rootfs -----------
# Move correct kernel/dtb files to /boot, then delete the /opt/sophos/kernel
cp ${SOPHOS_FW_DIR}/kernel/$k_platform/Image $workdir/boot/
case $platform in
    xgsdt1)
        cp ${SOPHOS_FW_DIR}/kernel/$platform/cn9130-senao-xgs.dtb $workdir/boot/  || exit 1
        ;;
    xgsdt2-116)
        cp ${SOPHOS_FW_DIR}/kernel/$platform/cn9130-Sophos-XGS116.dtb $workdir/boot/ || exit 1
        ;;
    xgsdt2-126136)
        cp ${SOPHOS_FW_DIR}/kernel/$platform/cn9131-Sophos-XGS136.dtb $workdir/boot/ || exit 1
        ;;
    xgsdt2-138)
        cp ${SOPHOS_FW_DIR}/kernel/xgsdt2-138/cn9131-Sophos-XGS138.dtb $workdir/boot/ || exit 1
        ;;
esac
# Copy a spare uboot in to allow correcting for mismatch
case $platform in
    xgs1us)
	cp ${SOPHOS_FW_DIR}/boot/$platform-2xxx-boot-env.bin $workdir/boot/ || exit 1
	cp ${SOPHOS_FW_DIR}/boot/$platform-3xxx-boot-env.bin $workdir/boot/ || exit 1
	cp ${SOPHOS_FW_DIR}/boot/${platform}-boot.img $workdir/boot/ || exit 1
        ;;
    *)
	cp ${SOPHOS_FW_DIR}/boot/$platform-boot-env.bin $workdir/boot/ || exit 1
	cp ${SOPHOS_FW_DIR}/boot/${platform}-boot.img $workdir/boot/ || exit 1
        ;;
esac

# Copy fw_env.config to /etc, then delete /opt/sophos/fw_env
mv "${workdir}/opt/sophos/fw_env/fw_env_${npu}.config" $workdir/etc/fw_env.config  || exit 1
rm -rf $workdir/opt/sophos/fw_env || exit 1

# Trim rootfs of unused files. Keep dirs because they are used by Marvell init scripts
for i in ARMADA OCTEONTX2 OCTEONTX OCTEONTX2-98XX; do
    if [ $npu != "$i" ]; then
        rm -rf $workdir/usr/marvell/$i/*
    fi
done

# process the kernel modules
cd $workdir/usr/lib/modules || exit 1
curr_plat=`ls ./curr_platform/`
kver=`ls -1d 4* | head -n1`
if [ $curr_plat != $npu ]; then
    # Move old->new if not already set
    mv $kver $kver.$curr_plat || exit 1
    mv $kver.$npu $kver || exit 1
    mv curr_platform/$curr_plat curr_platform/$npu || exit 1
fi
# trim the unused module directories
for i in ARMADA OCTEONTX2 OCTEONTX OCTEONTX2-98XX; do
    if [ $npu != "$i" ]; then
        rm -rf $kver.$i/*
    fi
done


# Sync platform folders to the system default locations
cd $workdir/usr/ || exit 1
plat_path=`find marvell -type d -name $npu 2>/dev/null`
plat_folders=`find $plat_path -maxdepth 1 -type d 2>/dev/null`
for fldr in $plat_folders
do
	# remove the $plat_path from the folder name
	# to get the destination system folder name
	# /path/to/ARMADA/lib => $prefix/lib
	if [ "$fldr" != "$plat_path" ]; then
	    cp -r ${fldr}/* $workdir${fldr##$plat_path}/ || exit 1
	    rm -rf ${fldr}/*
	fi
done

# Create done marker file
cd $workdir/usr || exit 1
echo "Platform folders successfully updated for $npu" > marvell/_installed_plat.$npu

# Add pcinet network interface configuration to systemd before Marvell script
# This stops the script from trying to change the interfaces file.
if [ "x$npu" = "xARMADA" ]; then
    export ndde="-e "
    echo "add Marvell pcinet interface to network configuration"
    export MNG_IP_ADDR=fe80::7e5a:1cff:febc:48b
    export MNG_HW_ADDR=7c:5a:1c:bc:04:8b
    export SYS_NET_CONFIG=$workdir/etc/network/interfaces
    echo $ndde"\n#### Marvell network configuration ####" >> ${SYS_NET_CONFIG}
    echo $ndde"iface mvmgmt0 inet6 static" >> ${SYS_NET_CONFIG}
    echo $ndde"\taddress ${MNG_IP_ADDR}" >> ${SYS_NET_CONFIG}
    echo $ndde"\thwaddress ether ${MNG_HW_ADDR}" >> ${SYS_NET_CONFIG}
    echo $ndde"\tnetmask 10" >> ${SYS_NET_CONFIG}
    echo $ndde"#### Marvell network configuration ####" >> ${SYS_NET_CONFIG}
fi

# Copy SFOS version file if found
if [ -f ${SOPHOS_FW_DIR}/version ]; then
cp ${SOPHOS_FW_DIR}/version $workdir/etc/sfversion.incomplete || exit 1
fi

#-- Tar rootfs and cleanup workdir -----------
if [ -z "$keep_workdir" ] || [ "$keep_workdir" != "-k" ]; then
    echo "Tar rootfs from $workdir to $OUTPUT_DIR/$OUTPUT_NAME ..."
    cd $workdir
    mkdir -p $OUTPUT_DIR || exit 1
    tar cf $OUTPUT_DIR/$OUTPUT_NAME *
    if [ "$?" != "0" ]; then
	echo "ERROR: Failed to tar rootfs"
	exit 1
    fi

    echo "Deleting workdir: $workdir"
    cd $BASE
    rm -rf $workdir
fi

exit 0
