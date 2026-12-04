#!/bin/bash

if ([ $# == 1 ] && [ $1 == "--help" ]); then
	echo "Usage: $0 [-n pcinet-ip] [-q num_rx_qs] [-p use_pport]"
	exit 1;
fi


# default parameters
# : "${MNG_IP_ADDR:=169.254.0.1/16}"
: "${MNG_IP_ADDR:=fe80::0001/10}"
: "${PPORTX_IP_ADDR:=101.1.X.1}"
: "${PPORT_SWITCH_X_IP_ADDR:=101.2.X.1}"
: "${GIU_NUM_RX_QS:=4}"

PPORT0_IP_SET="no"
PPORT1_IP_SET="no"

function test_app()
{
	APP=$1

	[ -f /bin/${APP} ] && return 0
	[ -f /sbin/${APP} ] && return 0
	[ -f /usr/bin/${APP} ] && return 0
	[ -f /usr/sbin/${APP} ] && return 0

	echo "${APP} does not exist in search PATHs" >&2
	exit 1
}

function insert_mod()
{
	MOD=$1
	PAR=$2

	[ -d /sys/module/${MOD} ] && return 0

	modprobe ${MOD} ${PAR} 2> /dev/null
	[ $? -eq 0 ] && return 0

	if [[ ! -e ${MOD}.ko ]]; then
		echo "${MOD}.ko failed modprobe, does not exists in $PWD" >&2
		exit 1
	fi

	insmod ${MOD}.ko ${PAR}
	[ $? -eq 0 ] && return 0

	echo "insmod ${MOD}.ko ${PAR} failed from $PWD" >&2
	exit 1
}

function insert_mod_opt()
{
	MOD=$1
	PAR=$2

	[ -d /sys/module/${MOD} ] && return 0

	modprobe ${MOD} ${PAR} 2> /dev/null
	[ $? -eq 0 ] && return 0

	if [[ ! -e ${MOD}.ko ]]; then
		return 0
	fi

	insmod ${MOD}.ko ${PAR}
	[ $? -eq 0 ] && return 0

	echo "insmod ${MOD}.ko ${PAR} failed from $PWD" >&2
	exit 1
}

if [ $(id -u) != "0" ]; then
	echo "$0 must be run as root or sudo!"
	exit 1
fi

# check all applications exist
test_app sleep
test_app ifconfig

USE_PPORT=1
while getopts n:q:p: OPTION; do
	case "${OPTION}" in
	n)
		MNG_IP_ADDR=${OPTARG}
		;;
	q)
		GIU_NUM_RX_QS=${OPTARG}
		;;
	p)
		USE_PPORT=${OPTARG}
		;;
	?)
		echo "Usage: $(basename $0) [-n pcinet-ip] [-q num_rx_qs]" >&2
		exit 1
		;;
	esac
done

echo "Parameters used: pcinet-ip:${MNG_IP_ADDR} num_rx_qs:${GIU_NUM_RX_QS}"

# check armada pci_endpoint was discovered.
num_mv_pci_devices=`lspci | grep Marvell | wc -l`
if [ $num_mv_pci_devices == 0 ]; then
	echo "error: pci_endpoint was not discovered" >&2
	exit 1
fi

sleep 5
if [ $USE_PPORT -ne 0 ]; then
	insert_mod mv_pport
fi
insert_mod mv_armada_drv
insert_mod mv_giu_drv num_qs_per_tc=${GIU_NUM_RX_QS}
insert_mod mv_pcinet_drv

sleep 1

ifconfig mvmgmt0 inet6 add ${MNG_IP_ADDR} up
ifconfig mv-pcimux0 promisc mtu 9216 up
if [ $USE_PPORT -eq 0 ]; then
	exit 0
fi
insert_mod mv_nwa_host

echo "Waiting for network agent to create pports interfaces"
# wait for NWA to dump port-info
until [[ -e /sys/kernel/nwa_pports/status ]]
do
	sleep 1
done

nwa_ready=$(cat /sys/kernel/nwa_pports/status)
until [[ $nwa_ready -ne 0 ]]
do
	sleep 1
	nwa_ready=$(cat /sys/kernel/nwa_pports/status)
done
sleep 1

#####
# Following ports section makes certain assumptions for all Armada boards.
# As long as these assumptions are upheld, no need to read databases in host, or any alternative more complex approach.
#####

#Bring up switch_ports, except for the internal switch port.
# Default internal switch port is port[0]. It is port[10] for boards that do not have a port[0].
found_int_switchport=0
for switch_port in `ls /sys/devices/virtual/net/ | grep "pport_l.s"`
do
	i=${switch_port#pport_l?s?p}
	# skip internal switch port
	if [[ $i -eq 0 || $found_int_switchport -eq 0 && $i -eq 10 ]]; then
		found_int_switchport=1
		continue
	fi
	ipaddr=${PPORT_SWITCH_X_IP_ADDR/X/$i}
	ifconfig ${switch_port} ${ipaddr}/24 up promisc 2> /dev/null
	if [[ $? -ne 0 ]]; then
		echo "ifconfig ${switch_port} ${ipaddr}/24 up promisc failed" >&2
		# purposely not exiting
	fi
done

#Bring up external soc_ports.
#If there is a switch, assume that pport_l0 is the internal soc port.
for soc_port in `ls /sys/devices/virtual/net/ | egrep "pport_l[0-9]$"`
do
	i=${soc_port#pport_l}
	# skip internal pport_l0 soc_port
	if [[ $found_int_switchport -eq 1 && $i -eq 0 ]]; then
		continue
	fi
	# backward numbering compatibility
	let ipnet=$i+1
	ipaddr=${PPORTX_IP_ADDR/X/$ipnet}
	ifconfig ${soc_port} ${ipaddr}/24 up promisc 2> /dev/null
	if [[ $? -ne 0 ]]; then
		echo "ifconfig ${soc_port} ${ipaddr}/24 up promisc failed" >&2
		# purposely not exiting
	fi
done



VF_AMOUNT=4
MVPF="$(lspci | grep "Marvell Technology Group Ltd. Device 7080")"
BUS_DEVID="$(cut -d'.' -f1 <<<"$MVPF")"
BUS="$(cut -d':' -f1 <<<"$BUS_DEVID")"
DEVID="$(cut -d':' -f2<<<"$BUS_DEVID")"

insert_mod vfio
insert_mod vfio-pci

#Set VFs
echo 0 > /sys/bus/pci/devices/0000\:$BUS\:$DEVID.0/sriov_numvfs
echo $VF_AMOUNT > /sys/bus/pci/devices/0000\:$BUS\:$DEVID.0/sriov_numvfs

# Override the VFs PCI driver to "vfio-pci" and bind the VFs

for ((i=1; i<=$VF_AMOUNT; i++)) do
        vf_function=$(($i+1))
        echo vfio-pci > /sys/bus/pci/devices/0000\:$BUS\:$DEVID.$vf_function/driver_override
        echo 0000\:$BUS\:$DEVID.$vf_function > /sys/bus/pci/drivers/vfio-pci/bind
done

# Setup huge pages
cat /proc/mounts | grep -q hugetlbfs || $(mkdir -p /mnt/huge; mount -t hugetlbfs nodev /mnt/huge)
echo 1024 > /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages

# Add rpc test module
insert_mod_opt rpc_provider
exit 0
