#!/bin/bash

FN=$(basename $BASH_SOURCE)

UBOOT_VER=`strings /dev/mtd0 | grep "U-Boot 20" | head -n1`
SDK_VER=`cat /etc/sophos/version-sdk | cut -b4-`
echo ${UBOOT_VER} | grep ${SDK_VER} >/dev/null 2>&1

if [ $? -ne 0 ]; then
    logger -s -t "$FN" "Error with U-Boot version"
    logger -s -t "$FN" "Running U-Boot version is \"${UBOOT_VER}\""
    logger -s -t "$FN" "U-Boot should be from SDK ${SDK_VER}"
fi
