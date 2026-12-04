#!/bin/bash

if ([ $# == 1 ] && [ $1 == "--help" ]) || [ $# -lt 3 ]; then
	echo "Usage: $0 giu-application soc_platform worker_mode"
	echo "where  giu-application := { nic | l3fwd | sophos}"
	echo "       soc_platform    := { cn9130_crb | a80x0_ocp | cn9130_db | custom1 | custom2 }"
	echo "       worker_mode     := { event | polling }"
	echo "       use_pport       := { 0|1 default=1 }"
	echo "       use_ratelimit   := { 0|1 default=0 }"
	echo "       dma_mode        := { 0|1|2 default=0 (platform based); 1 - single; 2 - multi }"
	exit 1;
fi

MRVL_PATH="/usr/marvell"
#: "${MNG_IP_ADDR:=169.254.0.2}"
: "${MNG_IP_ADDR:=fe80::0002}"

app_selection=$1
soc_platform=$2
worker_mode=$3
use_pport=1
use_ratelimit=0
dma_mode=0
if [ "$#"  -ge 4 ]; then
	use_pport=$4
fi
if [ "$#"  -ge 5 ]; then
	use_ratelimit=$5
fi
if [ "$#"  -ge 6 ]; then
	dma_mode=$6
fi

# delete the musdk configuration file first
rm /tmp/musdk-serial-cfg2 2> /dev/null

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

function insert_mod()
{
	MOD=$1

	[ -d /sys/module/${MOD} ] && return 0

	modprobe ${MOD} 2> /dev/null
	[ $? -eq 0 ] && return 0

	if [[ ! -e ${MOD}.ko ]]; then
		echo "${MOD}.ko failed modprobe, does not exists in $PWD" >&2
		exit 1
	fi

	insmod ${MOD}.ko
	[ $? -eq 0 ] && return 0

	echo "insmod ${MOD}.ko failed from $PWD" >&2
	exit 1
}

function insert_mod_opt()
{
	MOD=$1

	[ -d /sys/module/${MOD} ] && return 0

	modprobe ${MOD} 2> /dev/null
	[ $? -eq 0 ] && return 0

	if [[ ! -e ${MOD}.ko ]]; then
		return 0
	fi

	insmod ${MOD}.ko
	[ $? -eq 0 ] && return 0

	echo "insmod ${MOD}.ko failed from $PWD" >&2
	exit 1
}

function insert_mod_param()
{
	MOD=$1
	PARAM=$2

	[ -d /sys/module/${MOD} ] && return 0

	modprobe $MOD $PARAM 2> /dev/null
	[ $? -eq 0 ] && return 0

	if [[ ! -e ${MOD}.ko ]]; then
		echo "${MOD}.ko failed modprobe, does not exists in $PWD" >&2
		exit 1
	fi

	insmod ${MOD}.ko ${PARAM}
	[ $? -eq 0 ] && return 0

	echo "insmod ${MOD}.ko ${PARAM} failed from $PWD" >&2
	exit 1
}

insert_mod musdk_cma
insert_mod mv_dmax2_uio
insert_mod_param uio_pdrv_genirq of_id=\"generic-uio\"

SYS_NET_CONFIG=/etc/network/interfaces

# Add pcinet network interface configuration to systemd before insmod
# that adds the netdev
if `grep -Fxq "#### Marvell network configuration ####" ${SYS_NET_CONFIG}`
then
	echo "skipping Marvell network configuration"
else
	echo "add Marvell pcinet interface to network configuration"

	echo -e "\n#### Marvell network configuration ####" >> ${SYS_NET_CONFIG}
	echo -e "iface mvmgmt0 inet6 static" >> ${SYS_NET_CONFIG}
	echo -e "\taddress ${MNG_IP_ADDR}" >> ${SYS_NET_CONFIG}
	echo -e "\tnetmask 10" >> ${SYS_NET_CONFIG}
	echo -e "#### Marvell network configuration ####" >> ${SYS_NET_CONFIG}
fi

insert_mod mv_facility_trgt_dma
insert_mod mv_armada_ep
insert_mod mv_pcinet_trgt
if [ $use_pport -ne 0 ]; then
	insert_mod mv_nwa_target

	if [[ $soc_platform == "cn9130_crb" || $soc_platform == "custom1" || $soc_platform == "custom2" ]]; then
		insert_mod mvmdio_uio
	fi
fi
ifup mvmgmt0

if [ $use_pport -eq 0 ]; then

	# check NMP configuration file exists
	if [[ ! -e /usr/bin/musdk-nmp-config.txt ]]; then
		echo "/usr/bin/musdk-vfs-nmp-config.txt does not exists" >&2
		exit 1
	fi

	test_app musdk_giu_pkt_echo

	: "${NET_IF:=eth0}"
	musdk_giu_pkt_echo -i ${NET_IF} -a 1 -c 3 --no-stat -f /usr/bin/musdk-nmp-config.txt &
	exit 0
fi

# check all applications exist
test_app musdk_nmp_standalone
test_app NetAgent

if [[ $app_selection != "sophos" ]]; then
  APP="dpdk_target_sample_app"
  test_app $APP
  # Huge pages setup
  echo 0 > /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages
  cat /proc/mounts | grep -q hugetlbfs || \
  $(mkdir -p /mnt/huge; mount -t hugetlbfs nodev /mnt/huge)
  memory=`grep MemTotal /proc/meminfo | awk '{print $2}'`
  if [[ $memory -gt 2097152 ]]; then
    echo 1024 > /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages
  else
    echo 384 > /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages
  fi
  sleep 3
fi

if [[ $dma_mode == 2 || ($dma_mode == 0 && -e /proc/device-tree/cp1) ]]; then
	NMP_CONFIG_PATH="/usr/bin/musdk-vfs-nmp-multi-cp-config.txt"
else
	NMP_CONFIG_PATH="/usr/bin/musdk-vfs-nmp-single-cp-config.txt"
fi

# check NMP configuration file exists
if [[ ! -e $NMP_CONFIG_PATH ]]; then
	echo "$NMP_CONFIG_PATH does not exists" >&2
	exit 1
fi

stdbuf -oL musdk_nmp_standalone -a 1 -c 1 -f $NMP_CONFIG_PATH 2>&1 | logger -t musdk_nmp_standalone -p user.info &

until [ -f /tmp/musdk-serial-cfg* ]
do
	 sleep 1
done

cd ${MRVL_PATH}
stdbuf -oL ./NetAgent 2>&1 | logger -t NetAgent -p user.info &

# wait for NWA to dump port-info
until [[ -e /sys/kernel/nwa_ports_info/ready ]]
do
	 sleep 1
done

nwa_ready=$(cat /sys/kernel/nwa_ports_info/ready)
until [[ $nwa_ready -ne 0 ]]
do
	sleep 1
	nwa_ready=$(cat /sys/kernel/nwa_ports_info/ready)
done

if [[ $app_selection == "sophos" ]]; then
  exit 0;
fi

# allocate cores
WORKER_CORE_ID=2
echo "Running $app_selection sample app on $soc_platform in $worker_mode mode"

is_switch_exist=0
EAL_VDEV_PP2="--vdev=net_mvpp2"
APP_CONFIG="--config "
pp2_ports=$(cat /sys/kernel/nwa_ports_info/num_of_ports)
for (( i = 0; i < $pp2_ports; i++ ))
do
	echo $i > /sys/kernel/nwa_ports_info/curr_port
	pinfo=($(cat /sys/kernel/nwa_ports_info/port_info))

	EAL_VDEV_PP2+=",iface=${pinfo[5]}"
	APP_CONFIG+="\($i,0,${WORKER_CORE_ID}\),"
	if [[ ${pinfo[3]} == 2 ]]; then
		is_switch_exist=1
		cp /usr/bin/mvpp2_eth0_dsa.conf /tmp/mvpp2_eth0_dsa.conf
		sed -i "s/port 0/port $i/g" "/tmp/mvpp2_eth0_dsa.conf"
	fi
done

if [[ $use_ratelimit == 1 ]]; then
	if grep -q 'fill_bpool_buffs' /usr/bin/mvpp2_eth0_dsa.conf; then
		sed -i -e "s/.*fill_bpool_buffs\s.*/fill_bpool_buffs = 512/" /usr/bin/mvpp2_eth0_dsa.conf
	else
		echo "fill_bpool_buffs = 512" >> /usr/bin/mvpp2_eth0_dsa.conf
	fi
fi

if [[ $is_switch_exist == 1 ]]; then
	EAL_VDEV_PP2+=",cfg=/tmp/mvpp2_eth0_dsa.conf"
fi

EAL_VDEV_GIU="--vdev=eth_mvgiu,iface=giu-0"
APP_CONFIG+="\($pp2_ports,0,${WORKER_CORE_ID}\)"
cur_num_ports=$(( $pp2_ports + 1 ))

if [[ $worker_mode == "event" ]]; then
	EVENTDEV_SC_ID=3
	CORES_MASK_DEC=$(((1<<$WORKER_CORE_ID) | (1<<$EVENTDEV_SC_ID)))
	SERVICE_CORES_MASK_DEC=$((1<<$EVENTDEV_SC_ID))
	EVENTDEV_SC_MASK_DEC=$((1<<$EVENTDEV_SC_ID))
	printf -v EVENTDEV_SC_MASK_HEX '%x' $EVENTDEV_SC_MASK_DEC
	if [[ $is_switch_exist == 1 && $use_ratelimit = 1 ]]; then
		SOFTNIC_SC_ID=0
		CORES_MASK_DEC=$((($CORES_MASK_DEC) | (1<<$SOFTNIC_SC_ID)))
		SERVICE_CORES_MASK_DEC=$((($SERVICE_CORES_MASK_DEC) | (1<<$SOFTNIC_SC_ID)))
	fi
elif [[ $worker_mode == "polling" ]]; then
	SOFTNIC_SC_ID=3
	SERVICE_CORES_MASK_DEC=0
	CORES_MASK_DEC=$((1<<$WORKER_CORE_ID))
	if [[ $is_switch_exist == 1 && $use_ratelimit = 1 ]]; then
		CORES_MASK_DEC=$((($CORES_MASK_DEC) | (1<<$SOFTNIC_SC_ID)))
		SERVICE_CORES_MASK_DEC=$((($SERVICE_CORES_MASK_DEC) | (1<<$SOFTNIC_SC_ID)))
	fi
fi
printf -v CORES_MASK_HEX '%x' $CORES_MASK_DEC
printf -v SERVICE_CORES_MASK_HEX '%x' $SERVICE_CORES_MASK_DEC

APP_PARAMS="--enable-jumbo"
if [[ $worker_mode == "event" ]]; then
	EAL_PARAMS="--vdev=event_dsw "
	APP_PARAMS+=" -e 0x$EVENTDEV_SC_MASK_HEX --worker-mode=eventdev --eventq=atomic"
fi

EAL_PARAMS+="-c 0x$CORES_MASK_HEX --master-lcore $WORKER_CORE_ID"
if [[ $SERVICE_CORES_MASK_DEC -ne 0 ]]; then
	EAL_PARAMS+=" -s 0x$SERVICE_CORES_MASK_HEX"
fi

# to enable debug prints, uncomment the following line
# APP_PARAMS+=" -d 0x2"
# For available debug flags refer to application help

# to enable statistics print, uncomment the following line
# APP_PARAMS+=" -T 30"

if [[ $app_selection == "l3fwd" ]]; then
	APP_PARAMS+=" --fwd-mode=l3fwd"

	for (( i = 1; i <= 4; i++ ))
	do
		EAL_VDEV_GIU+=",iface=giu-$i"
		APP_CONFIG+=",\($cur_num_ports,0,${WORKER_CORE_ID}\)"
		cur_num_ports=$(( $cur_num_ports + 1 ))
	done
fi

EAL_PARAMS="$EAL_PARAMS $EAL_VDEV_PP2 $EAL_VDEV_GIU"
if [[ $is_switch_exist == 1 && $use_ratelimit = 1 ]]; then
	echo "/usr/marvell/softnic_setup.sh eth0 $SOFTNIC_SC_ID true $is_switch_exist"
	/usr/marvell/softnic_setup.sh eth0 $SOFTNIC_SC_ID true $is_switch_exist
	if [[ $? -ne 0 ]]; then
		echo "softnic_setup has been failed"
		exit 1
	fi

	EAL_VDEV_SOFTNIC="--vdev=net_softnic0,firmware=/tmp/firmware.cli,tm_qsize0=2048"
	TM_TC_AMOUNT=13
	for ((i = 1 ; i < $TM_TC_AMOUNT ; i++)); do
		EAL_VDEV_SOFTNIC+=",tm_qsize$i=1"
	done
	EAL_PARAMS+=" $EAL_VDEV_SOFTNIC"
fi

if [[ $worker_mode == "polling" ]]; then
	APP_PARAMS+=" $APP_CONFIG"
fi

echo "$APP $EAL_PARAMS -- $APP_PARAMS"
$APP $EAL_PARAMS -- $APP_PARAMS 2>&1 | logger -t dpdk -p user.info &

test_app UMSD_NPU do_not_abort_if_not_found
if [[ ${test_app_found} == 1 && ($soc_platform == "cn9130_crb" || $soc_platform == "custom1" || $soc_platform == "custom2") ]]; then
	stdbuf -oL UMSD_NPU 2>&1 | logger -t UMSD_NPU -p user.info &
fi

exit 0
