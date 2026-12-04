#!/bin/busybox ash

LOG_TAG=${LOG_TAG:-$(/bin/date -u +\[%FT%T.%9NZ\])}
echo "xgs-host-startup.sh starting ${LOG_TAG}"

export NPU_SSH_KEY=${NPU_SSH_KEY:-/opt/sophos/keys/mvmgt.x86}
export IP_ADDR=$(xgs-arm-ip6-addr.sh)
export NUM_VFS=${NUM_VFS:-$(cat /proc/cpuinfo | grep processor -c)}
export NUM_IOQ=${NUM_IOQ:-$(cat /proc/cpuinfo | grep processor -c)}
export GIU_NUM_RX_QS=${GIU_NUM_RX_QS:-4}
export KERNEL=${KERNEL:-$(uname -r)}
export MODDIR=/lib/modules/${KERNEL}/extra

# Used for configuring reflector mode
NIC_APP_OVERRIDE="$HOME/nic_override.sh"
REFLECTOR_CONFIG="$HOME/reflector.csv"

which ethtool >/dev/null 2>&1
if [ $? -ne 0 ]; then
    echo "Ethtool must be installed on the system."
    exit 1;
fi

lspci -n | grep 177d:a300 >/dev/null 2>&1
export OCTEON_TX=$?
lspci -n | grep 177d:b200 >/dev/null 2>&1
export OCTEON_TX2=$?
lspci -n | grep 177d:b100 >/dev/null 2>&1
export OCTEON_TX2_98XX=$?
lspci -n | grep 11ab:7080 >/dev/null 2>&1
export ARMADA=$?
cat /proc/cpuinfo | grep "Atom C11" >/dev/null 2>&1
export TOPAZ=$?
cat /proc/cpuinfo | grep "Atom" | grep "P69" >/dev/null 2>&1
export GR=$?
if [ "x$OCTEON_TX" != "x0" ]; then
    if [ "x$OCTEON_TX2" != "x0" ]; then
        if [ "x$OCTEON_TX2_98XX" != "x0" ]; then
            if [ "x$ARMADA" != "x0" ]; then
		if [ "x$TOPAZ" != "x0" ]; then
		    if [ "x$GR" != "x0" ]; then
			echo "NPU was not found on PCI BUS!"
			exit 1
		    fi
		fi
            fi
        fi
    fi
fi

if [ "x$TOPAZ" = "x0" ]; then
    xgs-platform-init -p || exit 1
    xgs-led-event || exit 1
    echo "xgs-host-startup.sh clean finish ${LOG_TAG}"
    exit 0
fi
if [ "x$GR" = "x0" ]; then
    xgs-gr-startup.sh || exit 1
    echo "xgs-host-startup.sh clean finish ${LOG_TAG}"
    exit 0
fi

if [ "x$OCTEON_TX" = "x0" ]; then
    lsmod | grep mgmt_net >/dev/null 2>&1
    if [ "x$?" = "x0" ]; then
        echo "Unloading OcteonTx drivers: resets NPU"
        ifconfig mvmgmt0 down
        rmmod mgmt_net
        ifconfig oct0 down
        rmmod octnic
        rmmod mv_nwa_host
        rmmod octeon_drv
	rmmod mv_pport
        echo "Waiting 60 seconds for NPU to come up"
        sleep 60
    fi

    if [ "x$NOPPORTS" = "x" ]; then
	echo "Loading mv_pport"
	modprobe mv_pport
    fi

    echo "Loading octeon_drv"
    modprobe octeon_drv num_vfs=$NUM_VFS num_rings_per_pf=$NUM_IOQ
    sleep 5

    echo "Loading mgmt_net (waits for NPU)"
    retry=5
    if [ "x$NOPPORTS" = "x" ]; then
	modprobe mgmt_net >/dev/null 2>&1
	PRC=$?
    else
	modprobe mgmt_net rx_polling=1 >/dev/null 2>&1
	PRC=$?
    fi
    while [ "x$PRC" != "x0" ] && [ $retry -ne 0 ]; do
        retry=$(($retry-1))
        sleep 1
	if [ "x$NOPPORTS" = "x" ]; then
	    modprobe mgmt_net >/dev/null 2>&1
            PRC=$?
	else
	    modprobe mgmt_net rx_polling=1 >/dev/null 2>&1
            PRC=$?
	fi
    done

    if [ "x$NOPPORTS" = "x" ]; then
	echo "Loading octnic"
	modprobe octnic
	echo "Loading mv_nwa_host"
	insmod ${MODDIR}/mv_nwa_host.ko
	sleep 1
	echo "Bringing up oct0 aggregation interface"
	timeout=60
	i=0
	ethtool -P oct0 >/dev/null 2>&1
	while [ $? != 0  ]; do
	    if [ $(( $i % 5 )) -eq 0 ]; then
		echo -n "."
	    fi
	    i=`expr $i + 1`
	    if [ $i -eq $timeout ]; then
		echo "Timeout waiting for oct0 to show up in interface list"
		exit 1
	    fi
	    sleep 1
	    ethtool -P oct0 >/dev/null 2>&1
	done
	echo ""
	echo "duration: $i"
	ifconfig oct0 up
    fi
fi

if [ "x$OCTEON_TX2" = "x0" ]; then
    lsmod | grep mgmt_net >/dev/null 2>&1
    if [ "x$?" = "x0" ]; then
        echo "Unloading OcteonTx drivers: resets NPU"
        ifconfig mvmgmt0 down
        ifconfig oct0 down
        sleep 5
        rmmod mv_nwa_host
        rmmod mgmt_net
        rmmod octnic
        rmmod octeon_drv
        rmmod mv_pport
        sleep 90
    fi

    if [ $NUM_VFS -gt 48 ]; then
        export NUM_VFS=48
    fi
    if [ $NUM_IOQ -gt 63 ]; then
        export NUM_IOQ=63
    fi

    if [ "x$NOPPORTS" = "x" ]; then
	echo "Loading mv_pport"
	modprobe mv_pport
    fi
    echo "Loading octeon_drv"
    modprobe octeon_drv num_vfs=$NUM_VFS num_rings_per_pf=$NUM_IOQ
    echo "Loading host mgmt_net.ko Driver (waits for NPU)"
    if [ "x$NOPPORTS" = "x" ]; then
	modprobe mgmt_net > /dev/null 2>&1
	PRC=$?
    else
	modprobe mgmt_net rx_polling=1 > /dev/null 2>&1
	PRC=$?
    fi
    while [ "x$PRC" != "x0" ]; do
        sleep 1
	if [ "x$NOPPORTS" = "x" ]; then
	    modprobe mgmt_net > /dev/null 2>&1
            PRC=$?
	else
	    modprobe mgmt_net rx_polling=1 > /dev/null 2>&1
            PRC=$?
	fi
    done

    if [ "x$NOPPORTS" = "x" ]; then
	echo Loading pport drivers
	modprobe octnic
	insmod ${MODDIR}/mv_nwa_host.ko
	echo "Bringing up oct0 aggregation interface"
	timeout=60
	i=0
	ethtool -P oct0 >/dev/null 2>&1
	while [ $? != 0  ]; do
	    if [ $(( $i % 5 )) -eq 0 ]; then
		echo -n "."
	    fi
	    i=`expr $i + 1`
	    if [ $i -eq $timeout ]; then
		echo "Timeout waiting for oct0 to show up in interface list"
		exit 1
	    fi
	    sleep 1
	    ethtool -P oct0 >/dev/null 2>&1
	done
	echo ""
	echo "duration: $i"
	ifconfig oct0 up
    fi
fi

if [ "x$OCTEON_TX2_98XX" = "x0" ]; then
    NUM_DEVICES=$(lspci -n | grep 177d:b100 | wc -l)
    if [ $NUM_DEVICES -ne 2 ]; then
        echo "NPU was not found on both PCI BUSes!"
        exit 1
    fi

    # Divide by 2 because the number of PCIe interfaces is 2.
    NUM_IOQ=`expr $NUM_IOQ / 2`
    NUM_VFS=`expr $NUM_VFS / 2`

    if [ $NUM_IOQ -gt 63 ]; then
        export NUM_IOQ=63
    fi

    lsmod | grep mgmt_net >/dev/null 2>&1
    if [ "x$?" = "x0" ]; then
        echo "Unloading OcteonTx drivers: resets NPU"
        ifconfig mvmgmt0 down
        ifconfig oct0 down
        ifconfig oct1 down
        sleep 5
        rmmod mv_nwa_host
        rmmod mgmt_net
        rmmod mv_mux_lag
        rmmod octnic
        rmmod octeon_drv
        rmmod mv_pport
        sleep 90
    fi

    if [ "x$NOPPORTS" = "x" ]; then
        echo "Loading mv_pport"
        modprobe mv_pport
    fi
    modprobe mv_mux_lag
    echo "Loading octeon_drv"
    modprobe octeon_drv_mux_lag num_vfs=$NUM_VFS num_rings_per_pf=$NUM_IOQ
    echo "Loading host mgmt_net.ko Driver (waits for NPU)"
    if [ "x$NOPPORTS" = "x" ]; then
	modprobe mgmt_net_mux_lag > /dev/null 2>&1
	PRC=$?
    else
	modprobe mgmt_net_mux_lag rx_polling=1 > /dev/null 2>&1
	PRC=$?
    fi
    while [ "x$PRC" != "x0" ]; do
        sleep 1
	if [ "x$NOPPORTS" = "x" ]; then
	    modprobe mgmt_net_mux_lag > /dev/null 2>&1
            PRC=$?
	else
	    modprobe mgmt_net_mux_lag rx_polling=1 > /dev/null 2>&1
            PRC=$?
	fi
    done

    if [ "x$NOPPORTS" = "x" ]; then
        echo Loading pport drivers
        modprobe octnic_mux_lag
        insmod ${MODDIR}/mv_nwa_host_mux_lag.ko
        echo "Bringing up oct0 aggregation interface"
        timeout=60
        i=0
        ethtool -P oct0 >/dev/null 2>&1
        while [ $? != 0  ]; do
            if [ $(( $i % 5 )) -eq 0 ]; then
                echo -n "."
            fi
            i=`expr $i + 1`
            if [ $i -eq $timeout ]; then
                echo "Timeout waiting for oct0 to show up in interface list"
                exit 1
            fi
            sleep 1
            ethtool -P oct0 >/dev/null 2>&1
        done
	echo ""
        echo "duration: $i"
        ifconfig oct0 up
        echo "Bringing up oct1 aggregation interface"
        timeout=60
        i=0
        ethtool -P oct1 >/dev/null 2>&1
        while [ $? != 0  ]; do
            if [ $(( $i % 5 )) -eq 0 ]; then
                echo -n "."
            fi
            i=`expr $i + 1`
            if [ $i -eq $timeout ]; then
                echo "Timeout waiting for oct1 to show up in interface list"
                exit 1
            fi
            sleep 1
            ethtool -P oct1 >/dev/null 2>&1
        done
	echo ""
        echo "duration: $i"
        ifconfig oct1 up
    fi
fi

if [ "x$ARMADA" = "x0" ]; then
    lsmod | grep rpc_provider > /dev/null 2>&1
    if [ "x$?" = "x0" ]; then
        echo "Unloading Armada drivers:"
        ifconfig mvmgmt0 down
        modprobe -r rpc_provider
        modprobe -r mv_armada_drv
    fi

    if [ "x$NOPPORTS" = "x" ]; then
	echo "Loading mv_pport"
	modprobe mv_pport
    fi
    echo "Loading mv_armada_drv"
    modprobe mv_armada_drv
    if [ "x$NOPPORTS" = "x" ]; then
	echo "Loading mv_giu_drv"
	modprobe mv_giu_drv num_qs_per_tc=${GIU_NUM_RX_QS}
    fi
    echo "Loading mv_pcinet_drv"
    modprobe mv_pcinet_drv

    if [ "x$NOPPORTS" = "x" ]; then
	emux_dev=$(ip link show | grep -B 1 00:01:02:03:04:05 | cut -d ":" -f 2 | head -n1)
	echo "Bringing up $emux_dev"
	ip link set dev $emux_dev up
	echo "Loading mv_nwa_host"
	insmod ${MODDIR}/mv_nwa_host.ko
    fi
fi

timeout=90
echo "Polling for management interface for $timeout seconds"
i=0
ethtool -P mvmgmt0 >/dev/null 2>&1
while [ $? != 0  ]; do
       if [ $(( $i % 5 )) -eq 0 ]; then
           echo -n "."
       fi
       i=`expr $i + 1`
       if [ $i -eq $timeout ]; then
          echo "Timeout waiting for mvmgmt0 to show up in interface list"
          exit 1
       fi
       sleep 1
       ethtool -P mvmgmt0 >/dev/null 2>&1
done
echo ""
echo "duration: $i"


echo "Bringing up mvmgmt0"
echo "(Target Mgmt Port): IP ${IP_ADDR} < Use this to connect to NPU"
ifconfig mvmgmt0 up


i=0
timeout=90
ping6 -c 1 -W 3 ${IP_ADDR} >/dev/null 2>&1
PRC=$?
while [ "x$PRC" != "x0" ]; do
    sleep 1
    ping6 -c 1 -W 3 ${IP_ADDR} > /dev/null 2>&1
    PRC=$?
    i=`expr $i + 1`
    if [ $i -eq $timeout ]; then
	echo "Timeout waiting for ping on mvmgmt IP"
	exit 1
    fi
done

export X86_ADDR=$(ip -6 addr show mvmgmt0 | grep inet6 | awk '{print $2}' | awk -F/ '{print $1}')%mvmgmt0

# Set the clock on the NPU
export DATETIME="`date -u +%Y%m%d\ %H:%M:%S`"
ssh -i ${NPU_SSH_KEY} -o PasswordAuthentication=no -o StrictHostKeyChecking=no root@${IP_ADDR} "date -s\"$DATETIME\"" >/dev/null 2>&1

#modify breakout and complete handshake
if [ -f /tmp/host_breakout_init.sh ]; then
	/tmp/host_breakout_init.sh
fi	

#always create the host handshake
xgs-ssh.sh "touch /tmp/host_breakout_complete"

timeout=30
i=0
#wait for npu to ack rebuild of platform database 
echo "Waiting for NPU Init to complete"
xgs-ssh.sh "ls /tmp/npu_startup_complete" >/dev/null 2>&1
while [ $? != 0  ]; do
       	if [ $(( $i % 5 )) -eq 0 ]; then
           	echo -n "."
       	fi
       	i=`expr $i + 1`
       	if [ $i -eq $timeout ]; then
          	echo "Timeout waiting for platform rebuild to complete"
		break
       	fi
       	sleep 1
	xgs-ssh.sh "ls /tmp/npu_startup_complete" >/dev/null 2>&1
done
echo ""
echo "duration: $i"

which syslog-ng-startup.sh >/dev/null 2>&1
if [ $? -eq 0 ]; then
    syslog-ng-startup.sh
    if [ $? -ne 0 ]; then
	echo "Error with syslog-ng-startup.sh"
	exit 1
    fi
fi

# if configuration for Marvell NIC app is present, copy to NPU
# copy any sub-config files e.g. reflector config csv file, first
if [ -f "$REFLECTOR_CONFIG" ]; then
    echo "Copying reflector mode config from ${REFLECTOR_CONFIG} to NPU"
    scp -i ${NPU_SSH_KEY} -o PasswordAuthentication=no -o StrictHostKeyChecking=no "$REFLECTOR_CONFIG" root@\[${IP_ADDR}\]:/tmp/reflector.csv >/dev/null
fi
# nic override script must be copied last
if [ -f "$NIC_APP_OVERRIDE" ]; then
    echo "Copying NIC app settings from ${NIC_APP_OVERRIDE} to NPU"
    scp -i ${NPU_SSH_KEY} -o PasswordAuthentication=no -o StrictHostKeyChecking=no "$NIC_APP_OVERRIDE" root@\[${IP_ADDR}\]:/tmp/nic_override.sh >/dev/null
else
    # create empty config file if nothing specified
    echo "Setting up default NIC app settings"
    xgs-ssh.sh "touch /tmp/nic_override.sh"
fi

# Copy platform info
scp -i ${NPU_SSH_KEY} -o PasswordAuthentication=no -o StrictHostKeyChecking=no root@\[${IP_ADDR}\]:/tmp/sophos_platform.bin /tmp/sophos_platform.bin >/dev/null 2>&1
ssh -i ${NPU_SSH_KEY} -o PasswordAuthentication=no -o StrictHostKeyChecking=no root@${IP_ADDR} "echo $X86_ADDR > /tmp/sophos_x86_addr.txt" >/dev/null 2>&1
# check partno class
xgs-platform-test -u || exit 1
# restart NTPD
ssh -i ${NPU_SSH_KEY} -o PasswordAuthentication=no -o StrictHostKeyChecking=no root@${IP_ADDR} "xgs-start-ntp.sh" >/dev/null 2>&1

# setup up remote logging
uname -v | grep Ubuntu > /dev/null 2>&1
if [ "x$?" = "x0" ]; then
    logdest="/var/log/npu-startup.log"
    session_split="yes"
else
    logdest="/log/npu-startup.log"
    session_split="no"
fi
# primitive host-side startup log rotation
if [ -f $logdest ]; then
    cat $logdest >> $logdest.prev
    echo "-----------------------------------------------" >> $logdest.prev
    rm $logdest
fi
if [  $session_split = "yes" ]; then
    cat "/var/log/npu.log" >> "/var/log/npu.log.prev"
    rm -f "/var/log/npu.log"
fi
# enable NPU remote logging
ssh -i ${NPU_SSH_KEY} -o PasswordAuthentication=no -o StrictHostKeyChecking=no root@${IP_ADDR} "/usr/sbin/xgs_remote_logging.sh" >/dev/null 2>&1
# copy over and consolidate NPU startup logs
loglist=$(ssh -i ${NPU_SSH_KEY} -o PasswordAuthentication=no -o StrictHostKeyChecking=no root@${IP_ADDR} "ls -r /tmp/messages*")
RETRIEVED_TIME="`/bin/date -u +\[%FT%T.%9NZ\]`"
echo "NPU Startup Log retrieved at $RETRIEVED_TIME" >> $logdest
for item in $loglist; do
    scp -i ${NPU_SSH_KEY} -o PasswordAuthentication=no -o StrictHostKeyChecking=no root@\[${IP_ADDR}\]:$item /tmp/npu_log >/dev/null 2>&1
    cat /tmp/npu_log >> $logdest
done
if [ -f /tmp/npu_log ]; then
    rm /tmp/npu_log
fi

echo "xgs-host-startup.sh clean finish ${LOG_TAG}"
