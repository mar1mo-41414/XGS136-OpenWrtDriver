#!/bin/busybox ash

if [ $# -ne 0 ]; then 
	CLEAR=1
else
	CLEAR=0
fi

partno=$(xgs-platform npu0.assembly.partno | cut -d= -f2)

FLAG=0
case "$partno" in
    AMDA0200-0001|AMDA0200-0002|AMDA0200-0003|AMDA0200-0004)
	flags=$( cat /sys/firmware/acpi/interrupts/gpe16 )
	flag_count=$( echo $flags | head -c 2 )
	if [ $flag_count -ne 0 ]; then 
		FLAG=1 
	else 
		FLAG=0
	fi

	if [ $CLEAR -eq 1 ]; then
		echo 0 > /sys/firmware/acpi/interrupts/gpe16
	fi
	;;
    AMDA0201-0001|AMDA0201-0002|AMDA0201-0003|AMDA0201-0004|AMDA0224-0001)
        flags=$( i2cget -f -y 4 0x40 0xfb)
        FLAG=$(echo $flags | tail -c 2)
	if [ $CLEAR -eq 1 ]; then
                i2cset -f -y 4 0x40 0xfb 0x00
        fi
        ;;
    AMDA0208-0001|AMDA0208-0002)
	flags=$( i2cget -f -y 4 0x40 0xfb)
	FLAG=$(echo $flags | tail -c 2)
	echo $FLAG 
	
	if [ $CLEAR -eq 1 ]; then
                i2cset -f -y 4 0x40 0xfb 0x00
        fi
        ;;
    AMDA0202-0001|AMDA0202-0002|AMDA0202-0003|AMDA0202-0004) 
	flags=$( xgs-1us-sensors -r)
	FLAG=$(echo $flags | tail -c 2)
	#echo $FLAG

        if [ $CLEAR -eq 1 ]; then
                xgs-1us-sensors -s 
		xgs-1us-sensors -u
        fi
        ;;
    AMDA0203-0001|AMDA0203-0002|AMDA0228-0001|AMDA0228-0002|AMDA0228-0003)
	flags=$( ipmitool raw 0x32 0x3e )
	FLAG=$(echo $flags | tail -c 2)
	#echo $FLAG 
        if [ $CLEAR -eq 1 ]; then
        	ipmitool raw 0x32 0x3f 0x01
        fi
        ;;
    AMDA0204-0001|AMDA0204-0002|AMDA0204-0099|AMDA0205-0001|AMDA0225-0001|AMDA0225-0099|AMDA0226-0001)
        flags=$( ipmitool raw 0x00 0x07 )
        flag_code=$(echo $flags | head -c2)
		#echo $flag_code 
		
	if [ "$flag_code" = "05" ]; then 
		FLAG=1
	else
		FLAG=0
	fi

        if [ $CLEAR -eq 1 ]; then
                ipmitool raw 0x3c 0xe5
        fi

        ;;
    *)
        echo "Error! Unknown partno selecting init"
        exit 1
esac

echo "FACTORY RESET FLAG: "$FLAG
if [ $CLEAR -eq 1 ]; then
	echo "RESET FLAG CLEARED"
fi

