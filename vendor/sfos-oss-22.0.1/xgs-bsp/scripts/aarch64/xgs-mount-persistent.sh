#!/bin/bash

# manage the persistent storage partition. Create it if
# necessary. fsck it and mount it after it's created.

if [ ! -d "/persistent" ]; then
    echo "/persistent mount point doesn't exist."
    exit 1
fi

running_bid=$(lsblk -l | grep '/$' | cut -d'k' -f2 | cut -d'p' -f1)
p4exists=0
lsblk -l | grep mmcblk${running_bid}p4 >/dev/null 2>&1
if [ $? -eq 0 ]; then
    p4exists=1
fi
if [ $p4exists -eq 1 ]; then
    p4size=$(lsblk -l | grep mmcblk${running_bid}p4 | tr -s ' ' | cut -d' ' -f4)
    if [ "x$p4size" = "x1K" ]; then
	fdisk  /dev/mmcblk${running_bid} <<EOF
d
4
w
EOF
	p4exists=0	
    fi
fi
if [ $p4exists -eq 0 ]; then
    startsec=$(fdisk -l /dev/mmcblk${running_bid} | grep mmcblk${running_bid}p3 | tr -s ' ' | cut -d' ' -f3)
    let startsec=$startsec+1
    fdisk /dev/mmcblk${running_bid} <<EOF
n
p
${startsec}
+90M
w
EOF
    yes | mke2fs -t ext4 /dev/mmcblk${running_bid}p4
    if [ $? -ne 0 ]; then
	echo "Error with mke2fs on the persistent partition."
	exit 1
    fi
fi

p4exists=0
lsblk -l | grep mmcblk${running_bid}p4 >/dev/null 2>&1
if [ $? -ne 0 ]; then
    echo "Error no persistent partition exits."
    exit 1
fi

fsck -fp /dev/mmcblk${running_bid}p4
if [ $? -gt 1 ]; then
    echo "Error with fsck on the persistent partition. Doing mke2fs."
    yes | mke2fs -t ext4 /dev/mmcblk${running_bid}p4
    if [ $? -ne 0 ]; then
	echo "Error with mke2fs on the persistent partition."
	exit 1
    fi
fi

mount -o sync,noatime /dev/mmcblk${running_bid}p4 /persistent 
