#!/bin/busybox ash
#################################################################################
## This script polls a sysfs entry to check NetAgent's status on pport bringup ##
## Must be run with ROOT privileges                                            ##
#################################################################################

LOG_TAG=${LOG_TAG:-$(/bin/date -u +\[%FT%T.%9NZ\])}
LOG_FILE=${LOG_FILE:-/tmp/xgs-pport-wait.log}

NWA_PPORT_STATUS=/sys/kernel/nwa_pports/status

# Determine platform and exit if Topaz or GrandRidge
export partno=$(xgs-platform npu0.assembly.partno | cut -d= -f2)
if [ "x$partno" = "x" ]; then
    echo "ERROR: xgs-platform could not find partno"
    exit 1
fi
case "$partno" in
    AMDA0220-0001|AMDA0220-0002|AMDA0221-0001|AMDA0221-0002|AMDA0222-0001|AMDA0222-0002|AMDA0223-0001|AMDA0223-0002)
	    exit 0
        ;;
esac
case "$partno" in
    AMDA0004-0001|AMDA0004-0002|AMDA0004-0003|AMDA0004-0004)
	xgs-gr-pport-wait.sh
	exit $?
        ;;
esac

# Verify sysfs file exists
if [ ! -f "$NWA_PPORT_STATUS" ]; then
    echo "${LOG_TAG} ERROR: $NWA_PPORT_STATUS not found!" | tee -a ${LOG_FILE}
    exit 1
fi

# Verify ROOT SU SUPERUSER
which id >/dev/null 2>&1
if [ $? -eq 0 ]; then
    if [ `id -u` -ne 0 ]; then
        echo "${LOG_TAG} ERROR: This script must run with root privileges" | tee -a ${LOG_FILE}
        exit 1
    fi
fi

timeout=360
echo "Polling $NWA_PPORT_STATUS for $timeout seconds"
i=0
content=$(cat ${NWA_PPORT_STATUS})  # 0 - not ready, 1 - created, 2 - fail
while [ "$content" != "1"  ]; do
    if [ "$content" = "2" ]; then
       echo "${LOG_TAG} ERROR: NetAgent failure occurred" | tee -a ${LOG_FILE}
       exit 2
    fi
    if [ $i -eq $timeout ]; then
        echo "${LOG_TAG} ERROR: Timeout waiting for NetAgent to indicate completion" | tee -a ${LOG_FILE}
        exit 1
    fi
    if [ $(( $i % 5 )) -eq 0 ]; then
       echo -n "."
    fi
    i=`expr $i + 1`
    sleep 1
    content=$(cat ${NWA_PPORT_STATUS})
done
echo ""
echo "duration: $i"

ethtool -P oct1 > /dev/null 2>&1
if [ $? -eq 0 ]; then
    echo "Enforce consistent naming of oct interfaces"
    OCT0AADR=$(ethtool -P oct0 | cut -d' ' -f3)
    if [ "${OCT0AADR}" != "02:0f:00:0b:98:49" ]; then
    echo "oct interfaces renaming required"
	ifconfig oct0 down
	ifconfig oct1 down
	nameif octtmp 02:0f:00:0b:98:4a
	nameif oct0 02:0f:00:0b:98:49
	nameif oct1 02:0f:00:0b:98:4a
	ifconfig oct0 up
	ifconfig oct1 up
    fi
fi

# see if we are running with a 2U CPSS switch and do RXTRAIN WA
export device1=$(xgs-platform npu0.device1 | cut -d= -f2)
case "$device1" in
    98DX8524)
	xgs-ssh.sh "xgs-cpss-wa -p"
	true
        ;;
esac
