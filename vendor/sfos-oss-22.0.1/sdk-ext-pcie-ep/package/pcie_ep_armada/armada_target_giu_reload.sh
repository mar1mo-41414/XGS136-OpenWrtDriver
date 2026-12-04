#!/bin/bash

if ([ $# == 1 ] && [ $1 == "--help" ]) || [ $# -ne 3 ]; then
	echo "Usage: $0 giu-application soc_platform worker_mode"
	echo "where  giu-application := { nic | l3fwd }"
	echo "       soc_platform    := { cn9130_crb | a80x0_ocp | cn9130_db | custom1 | custom2 }"
	echo "       worker_mode     := { event | polling }"
	exit 1;
fi

MRVL_PATH="/usr/marvell"

app_selection=$1
soc_platform=$2
worker_mode=$3

# delete the musdk configuration file first
rm /var/musdk-serial-cfg2 2> /dev/null

test_app_found=1

function test_app()
{
	APP=$1
	DO_NOT_ABORT=$2

	[ -f ./${APP} ] && return 0
	[ -f /bin/${APP} ] && return 0
	[ -f /sbin/${APP} ] && return 0
	[ -f /usr/bin/${APP} ] && return 0
	[ -f /usr/sbin/${APP} ] && return 0
	[ -f ${MRVL_PATH}/${APP} ] && return 0

	test_app_found=0
	echo "${APP} does not exist in search PATHs" >&2
	if [[ ${DO_NOT_ABORT} == "" ]]; then
		exit 1
	fi
}

# check NMP configuration file exists
if [[ ! -e /usr/bin/musdk-vfs-nmp-config.txt ]]; then
	echo "/usr/bin/musdk-vfs-nmp-config.txt does not exists" >&2
	exit 1
fi

# check all applications exist
test_app musdk_nmp_standalone
test_app NetAgent
APP="dpdk_target_sample_app"
test_app $APP

echo "Stop applications: UMSD_NPU, dpdk_target_sample_app musdk_nmp_standalone NetAgent" >&2

killall UMSD_NPU
killall dpdk_target_sample_app
killall musdk_nmp_standalone
killall NetAgent

sleep 2

musdk_nmp_standalone -a 1 -f /usr/bin/musdk-vfs-nmp-config.txt &

until [ -f /var/musdk-serial-cfg* ]
do
	 sleep 1
done

cd ${MRVL_PATH}
NetAgent &

# wait for NWA to dump port-info
until [[ -e /sys/kernel/nwa_ports_info/ready ]]
do
	 sleep 1
done

sleep 1
nwa_ready=$(cat /sys/kernel/nwa_ports_info/ready)
if [[ $nwa_ready -ne 1 ]]
then
	echo "NetAgent was not running, start latest NetAgent first..."
	exit 1;
fi

echo "Running $app_selection sample app on $soc_platform in $worker_mode mode"
APP_PARAMS="--enable-jumbo"
if [[ $worker_mode == "event" ]]; then
	EAL_PARAMS="--vdev=event_dsw -c 0xc -s 0x8"
	APP_PARAMS+=" --worker-mode=eventdev --eventq=atomic"
elif [[ $worker_mode == "polling" ]]; then
	EAL_PARAMS="-c 0x8"
fi

# to enable debug prints, uncomment the following line
# APP_PARAMS+=" -d 0x2"
# For available debug flags refer to application help

# to enable statistics print, uncomment the following line
# APP_PARAMS+=" -T 30"

is_switch_exist=0
EAL_VDEV_PP2="--vdev=net_mvpp2"
APP_CONFIG="--config "
pp2_ports=$(cat /sys/kernel/nwa_ports_info/num_of_ports)
for (( i = 0; i < $pp2_ports; i++ ))
do
	echo $i > /sys/kernel/nwa_ports_info/curr_port
	pinfo=($(cat /sys/kernel/nwa_ports_info/port_info))

	EAL_VDEV_PP2+=",iface=${pinfo[5]}"
	APP_CONFIG+="\($i,0,3\),"
	if [[ ${pinfo[3]} == 2 ]]; then
		is_switch_exist=1
		sed -i "s/port 0/port $i/g" "/usr/bin/mvpp2_eth0_dsa.conf"
	fi
done

if [[ $is_switch_exist == 1 ]]; then
	EAL_VDEV_PP2+=",cfg=/usr/bin/mvpp2_eth0_dsa.conf"
fi

EAL_VDEV_GIU="--vdev=eth_mvgiu,iface=giu-0"
APP_CONFIG+="\($pp2_ports,0,3\)"
cur_num_ports=$(( $pp2_ports + 1 ))

if [[ $app_selection == "l3fwd" ]]; then
	APP_PARAMS+=" --fwd-mode=l3fwd"

	for (( i = 1; i <= 4; i++ ))
	do
		EAL_VDEV_GIU+=",iface=giu-$i"
		APP_CONFIG+=",\($cur_num_ports,0,3\)"
		cur_num_ports=$(( $cur_num_ports + 1 ))
	done
fi

EAL_PARAMS="$EAL_PARAMS $EAL_VDEV_PP2 $EAL_VDEV_GIU"
if [[ $worker_mode == "polling" ]]; then
	APP_PARAMS+=" $APP_CONFIG"
fi

echo "$APP $EAL_PARAMS -- $APP_PARAMS"
$APP $EAL_PARAMS -- $APP_PARAMS &

test_app UMSD_NPU do_not_abort_if_not_found
if [[ ${test_app_found} == 1 && ($soc_platform == "cn9130_crb" || $soc_platform == "custom1" || $soc_platform == "custom2") ]]; then
	UMSD_NPU &
fi

exit 0
