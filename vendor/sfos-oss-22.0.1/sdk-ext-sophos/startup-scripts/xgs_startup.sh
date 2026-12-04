#!/bin/sh

FN=$(basename $BASH_SOURCE)
export partno=`cut -d= -f2 <<<$(xgs-platform npu0.assembly.partno)`

if [ "x$partno" = "x" ]; then
    logger -s -t "$FN" "Error! xgs-platform could not find partno"
    exit 1
fi

xgs-do-depmod.sh

xgs-check-partno.sh
fw_printenv partno

xgs-check-uboot-sdk.sh &

case "$partno" in
    AMDA0200-0001|AMDA0200-0002|AMDA0200-0003|AMDA0200-0004)
	/usr/sbin/xgs_dt1_startup.sh
	;;
    AMDA0201-0001|AMDA0201-0002|AMDA0201-0003|AMDA0201-0004)
	/usr/sbin/xgs_dt2_startup.sh
	;;
    AMDA0208-0001|AMDA0208-0002)
	/usr/sbin/xgs_dt2_startup.sh
	;;
    AMDA0224-0001)
	/usr/sbin/xgs_dt2_startup.sh
	;;
    AMDA0202-0001|AMDA0202-0002|AMDA0202-0003|AMDA0202-0004)
	/usr/sbin/xgs_1us_startup.sh
	;;
    AMDA0203-0001|AMDA0203-0002|AMDA0228-0001|AMDA0228-0002|AMDA0228-0003)
	/usr/sbin/xgs_1ul_startup.sh
	;;
    AMDA0204-0001|AMDA0204-0002|AMDA0204-0099|AMDA0225-0099|AMDA0225-0001)
	/usr/sbin/xgs_2u_startup.sh
	;;
    AMDA0205-0001|AMDA0226-0001)
	/usr/sbin/xgs_2ub_startup.sh
	;;
    *)
	logger -s -t "$FN" "Error! Unknown partno selecting init"
	exit 1
esac

if [ "x$?" != "x0" ]; then
    exit $?
fi

logger -t "$FN" "Starting SFP/SFP+ event logging"
xgs-sff-event

logger -t "$FN" "Starting XGS health monitor daemon"
xgs-healthmond

logger -t "$FN" "Initialising module poe defaults"
xgs-poe -i

#all platforms need to finish breakout handshake
touch /tmp/npu_startup_complete

exit $?
