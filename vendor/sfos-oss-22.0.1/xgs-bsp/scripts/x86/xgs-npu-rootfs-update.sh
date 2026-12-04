#!/bin/busybox ash
########################################################################################
## This script INSTALLS a platform specific rootfs onto the NPU standby partition.    ##
## You must still update the NPU bootcmd/bootargs to point to that partition.         ##
## Must be run with working NPU management interface                                  ##
## Must be run with ROOT privileges                                                   ##
########################################################################################

standby_extid_override=$1
export SOPHOS_FW_DIR=${SOPHOS_FW_DIR:-/opt/sophos/npu-fw}
LOG_TAG=${LOG_TAG:-$(/bin/date -u +\[%FT%T.%9NZ\])}
LOG_FILE=${LOG_FILE:-/tmp/xgs-npu-fw.log}
export NPU_SSH_KEY=${NPU_SSH_KEY:-/opt/sophos/keys/mvmgt.x86}
export IP_ADDR=$(xgs-arm-ip6-addr.sh)
export extract_dir=${extract_dir:-/tmp}

# Print usage
usage() {
echo -n "Usage: $0 [1|2|3]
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

export partno=$(xgs-platform npu0.assembly.partno | cut -d= -f2)
if [ "x$partno" = "x" ]; then
    echo "${LOG_TAG} ERROR: xgs-platform could not find partno" | tee -a ${LOG_FILE}
    exit 1
fi

case "$partno" in
    AMDA0200-0001|AMDA0200-0002|AMDA0200-0003|AMDA0200-0004)
	platform=xgsdt1
	bid=0
	;;
    AMDA0201-0001|AMDA0201-0002|AMDA0201-0003|AMDA0201-0004)
	platform=xgsdt2-126136
	bid=0
	;;
    AMDA0208-0001|AMDA0208-0002)
	platform=xgsdt2-116
	bid=0
	;;
    AMDA0224-0001)
	platform=xgsdt2-138
	bid=0
	;;
    AMDA0202-0001|AMDA0202-0002|AMDA0202-0003|AMDA0202-0004)
	platform=xgs1us
	bid=1
	;;
    AMDA0203-0001|AMDA0203-0002)
	platform=xgs1ul
	bid=1
	;;
    AMDA0228-0001|AMDA0228-0002|AMDA0228-0003)
	platform=xgs1ul_4x80
	bid=1
	;;
    AMDA0204-0001|AMDA0204-0002|AMDA0204-0099|AMDA0225-0001|AMDA0225-0099)
	platform=xgs2u
	bid=1
	;;
    AMDA0205-0001|AMDA0226-0001)
	platform=xgs2ub
	bid=1
	;;
    *)
	echo "${LOG_TAG} ERROR: unknown system" | tee -a ${LOG_FILE}
	exit 1
esac

if [ -z "$standby_extid_override" ]; then
  running_extid=$(xgs-ssh.sh "lsblk -l | grep '/$' | cut -d'p' -f2 | cut -d' ' -f1")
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

echo "${LOG_TAG} Requesting install of rootfs into standby partition : $standby_extid" | tee -a ${LOG_FILE}

active_partition=`xgs-ssh.sh lsblk -l | grep " /$" | sed -e "s/mmcblk${bid}p//g" | cut -d " " -f 1`
echo "${LOG_TAG} Current active partition : $active_partition" | tee -a ${LOG_FILE}
result=$(($active_partition - $standby_extid))
if [ $result = 0 ]; then
	echo "${LOG_TAG} ERROR: Attempting to update active partition, operation cannot be performed" | tee -a ${LOG_FILE}
	exit 1
fi

dir_name=`date +%s`_install
xgs-ssh.sh "mkdir /tmp/${dir_name}" || exit 1
xgs-configure-common-rootfs.sh $platform ${extract_dir}/${dir_name} -k || exit 1
echo "${LOG_TAG} Installing ..." | tee -a ${LOG_FILE}
xgs-ssh.sh "fsck -fp /dev/mmcblk${bid}p$standby_extid"
if [ $? -gt 1 ]; then
    xgs-ssh.sh "yes | mke2fs -t ext4 /dev/mmcblk${bid}p$standby_extid"
fi
xgs-ssh.sh mount /dev/mmcblk${bid}p$standby_extid /tmp/${dir_name}
if [ $? -gt 0 ]; then
    echo "Error mounting standby partion"
    exit 1
fi

xgs-ssh.sh "rm -rf /tmp/${dir_name}/etc/sfversion"

rsync -e"ssh -i ${NPU_SSH_KEY} -o StrictHostKeyChecking=no"  --delete -a --info=stats1,progress2 ${extract_dir}/${dir_name}/ root@\[${IP_ADDR}\]:/tmp/${dir_name}
if [ $? -gt 0 ]; then
    echo "Error rsyncing files"
    exit 1
fi

xgs-ssh.sh "cd /tmp/${dir_name}/etc; if [ -f sfversion.incomplete ]; then mv sfversion.incomplete sfversion; fi"

rm -rf ${extract_dir}/${dir_name}
xgs-ssh.sh "sync; umount /dev/mmcblk${bid}p$standby_extid; sleep 10" >/dev/null 2>&1
echo
echo "${LOG_TAG} ... done" | tee -a ${LOG_FILE}

exit 0
