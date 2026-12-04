#!/bin/bash

#
# remount our file system as rw long enough to run depmod
#

if [ -f /lib/modules/_depmod_ran ]; then
    exit 0
fi

read_only=0
part=`lsblk -l | grep '/$' | cut -d' ' -f1`
mount -v | grep $part | grep "ro," >/dev/null 2>&1
if [ $? -eq 0 ]; then
    read_only=1
fi

if [ $read_only -eq 1 ]; then
    mount -o remount,rw /dev/$part /
fi
echo "Running depmod -a one time"
depmod -a
touch /lib/modules/_depmod_ran
sync

if [ $read_only -eq 1 ]; then
    mount -o remount,ro /dev/$part /
fi
