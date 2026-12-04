#!/bin/busybox ash
########################################################################################
## This script updates the NPU bootcmd/bootargs to point to the partition to boot     ##
## into on next reset.                                                                ##
## Must be run with working NPU management interface                                  ##
## Must be run with ROOT privileges                                                   ##
########################################################################################

standby_extid_override=$1
export SOPHOS_FW_DIR=${SOPHOS_FW_DIR:-/opt/sophos/npu-fw}
LOG_TAG=${LOG_TAG:-$(/bin/date -u +\[%FT%T.%9NZ\])}
LOG_FILE=${LOG_FILE:-/tmp/xgs-npu-fw.log}
export NPU_SSH_KEY=${NPU_SSH_KEY:-/opt/sophos/keys/mvmgt.x86}
export IP_ADDR=$(xgs-arm-ip6-addr.sh)

# Print usage
usage() {
echo -n "Usage: $0 [1|2|3|running]
optional argument:
    target-partition: By default, script ping-pongs between partition 2/3. This argument is an override
"
}

# Verify ROOT SU SUPERUSER
which id >/dev/null 2>&1
if [ $? -eq 0 ]; then
    if [ `id -u` -ne 0 ]; then
	echo "${LOG_TAG} ERROR: This script must run with root privileges" | tee -a ${LOG_FILE}
	exit 1
    fi
fi
ping6 -c 1 -W 3 ${IP_ADDR} >/dev/null 2>&1
if [ "x$?" != "x0" ]; then
    echo "${LOG_TAG} ERROR: PCI NPU management interface is not up or not working." | tee -a ${LOG_FILE}
    exit 1
fi

running_extid=$(xgs-ssh.sh "lsblk -l | grep '/$' | cut -d'p' -f2 | cut -d' ' -f1")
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
	echo "${LOG_TAG} ERROR: Standby Partition can only be 1, 2, or 3" | tee -a ${LOG_FILE}
	usage >&2
	exit 1
fi

echo "${LOG_TAG} Requesting switch to standby partition : $standby_extid" | tee -a ${LOG_FILE}

echo "Updating bootcmd and bootargs"

new_bootcmd=`xgs-ssh.sh fw_printenv bootcmd_emmc$standby_extid | cut -b 15-`
new_bootargs=`xgs-ssh.sh fw_printenv bootargs_emmc$standby_extid | cut -b 16-`
if [ "x${new_bootcmd}" = "x" ]; then
    echo "${LOG_TAG} ERROR: reading bootcmd_emmc$standby_extid" | tee -a ${LOG_FILE}
    exit 1
fi
if [ "x${new_bootargs}" = "x" ]; then
    echo "${LOG_TAG} ERROR: reading bootargs_emmc$standby_extid" | tee -a ${LOG_FILE}
    exit 1
fi

update_fail=0
xgs-ssh.sh "/usr/sbin/fw_setenv bootcmd '$new_bootcmd'"
if [ $? -ne 0 ]; then
    echo "${LOG_TAG} ERROR: Setting bootcmd" | tee -a ${LOG_FILE}
    update_fail=1
fi
xgs-ssh.sh "/usr/sbin/fw_setenv bootargs '$new_bootargs'"
if [ $? -ne 0 ]; then
    echo "${LOG_TAG} ERROR: Setting bootargs" | tee -a ${LOG_FILE}
    update_fail=1
fi
if [ "x$update_fail" = "x1" ]; then
    echo "${LOG_TAG} ERROR: Failed to switch to partition $standby_extid" | tee -a ${LOG_FILE}
    exit 1
fi

npu_bootcmd=`xgs-ssh.sh /usr/sbin/fw_printenv bootcmd`
echo $npu_bootcmd
npu_bootargs=`xgs-ssh.sh /usr/sbin/fw_printenv bootargs`
echo $npu_bootargs

exit 0
