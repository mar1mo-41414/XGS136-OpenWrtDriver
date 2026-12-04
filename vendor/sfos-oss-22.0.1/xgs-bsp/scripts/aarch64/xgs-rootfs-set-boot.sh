#!/bin/sh
########################################################################################
## This script updates the NPU bootcmd/bootargs to point to the partition to boot     ##
## into on next reset.                                                                ##
########################################################################################

standby_extid_override=$1

# Print usage
usage() {
echo -n "Usage: $0 [1|2|3|running]
optional argument:
    target-partition: By default, script ping-pongs between partition 2/3. This argument is an override
"
}

running_extid=`lsblk -l | grep '/$' | cut -d'p' -f2 | cut -d' ' -f1`
if [ "x$standby_extid_override" = "xrunning" ]; then
    standby_extid_override=$running_extid
fi
if [ -z "$standby_extid_override" ]; then
    standby_extid=2
    if [ "$running_extid" = "2" ]; then
        standby_extid=3
    fi
else
    standby_extid=$standby_extid_override
fi

if [ "$standby_extid" != "1" ] && [ "$standby_extid" != "2" ] && [ "$standby_extid" != "3" ]; then
    echo "Standby Partition can only be 1, 2, or 3"
    usage >&2
    exit 1
fi

echo "Requesting switch to standby partition : $standby_extid"

echo "Updating bootcmd and bootargs"

new_bootcmd=`fw_printenv -n bootcmd_emmc$standby_extid`
new_bootargs=`fw_printenv -n bootargs_emmc$standby_extid`
if [ "x${new_bootcmd}" = "x" ]; then
    echo "${LOG_TAG} ERROR: reading bootcmd_emmc$standby_extid"
    exit 1
fi
if [ "x${new_bootargs}" = "x" ]; then
    echo "${LOG_TAG} ERROR: reading bootargs_emmc$standby_extid"
    exit 1
fi

update_fail=0
fw_setenv bootcmd "$new_bootcmd"
if [ $? -ne 0 ]; then
    echo "ERROR: Setting bootcmd"
    update_fail=1
fi
fw_setenv bootargs "$new_bootargs"
if [ $? -ne 0 ]; then
    echo "ERROR: Setting bootargs"
    update_fail=1
fi
if [ "x$update_fail" = "x1" ]; then
    echo "ERROR: Failed to switch to partition $standby_extid"
    exit 1
fi

exit 0
