#!/bin/bash

# default parameters:
# PCI_DEV required format: <bus\:devid.func>, according `lspci` results.
# COREMASK required format: 0xXX
# POLLING bit flag. 0 to disable (interrupt mode), 1 to enable polling. MUST set 1 for dpdk_testpmd app.
# DPDK_APP_NAME	option { dpdk_testpmd | dpdk_host_sample_app } (assuming dpdk app located at working directory)

# Validate and set input arguments
if ([ $# == 1 ] && [ $1 == "--help" ]) || [ $# -ne 4 ]; then
	echo "$0 [PCI_DEV] [COREMASK] [POLLING] [DPDK_APP_NAME]"
	echo "\t PCI_DEV\t:= bus\:devid.func"
	echo "\t COREMASK\t:= 0xXX (hex)"
    echo "\t POLLING\t:= 0 to disable (interrupt mode), 1 to enable polling. MUST set 1 for dpdk_testpmd app."
    echo "\t DPDK_APP_NAME\t:= { dpdk_testpmd | dpdk_host_sample_app }"
	echo "Usage example: $0 03:00.2 0x8 0 dpdk_host_sample_app"
	exit 1;
fi

PCI_DEV=$1
COREMASK=$2
POLLING=$3
DPDK_APP_NAME=$4

# Validate the input arguments format
if [[ ! $PCI_DEV =~ ^[0-9a-fA-F]{1,}[\:]{1}[0-9a-fA-F]{1,}[\.]{1}[0-7]{1,}$ ]]; then
    echo "\t PCI_DEV format\t:= bus\:devid.func"
    exit 1;
fi

if [[ ! $COREMASK =~ ^0x[0-9a-fA-F]{1,2}$ ]]; then
    echo "\t COREMASK format\t:= 0xXX (hex)"
    exit 1;
fi

if [[ ! $POLLING =~ [0-1] ]]; then
    echo "\t POLLING\t:= 0 to disable (interrupt mode), 1 to enable polling"
    exit 1;
fi

if [[ $DPDK_APP_NAME != "dpdk_testpmd" ]] && [[ $DPDK_APP_NAME != "dpdk_host_sample_app" ]]; then
    echo "\t DPDK_APP_NAME\t:= { dpdk_testpmd | dpdk_host_sample_app }"
    exit 1;
fi

if [[ $POLLING == 0 ]] && [[ $DPDK_APP_NAME == "dpdk_testpmd" ]]; then
    echo "ERROR: interrupt mode is not available in testpmd app"
    exit 1;
fi


PCI_FUNC="$(cut -d'.' -f2 <<<"$PCI_DEV")"
EAL_PARAMS="--proc-type=auto --file-prefix=pci$PCI_FUNC --iova-mode=pa -w $PCI_DEV"

# Run dpdk application
if [ $DPDK_APP_NAME == "dpdk_testpmd" ]
then
	./$DPDK_APP_NAME $EAL_PARAMS -- -i -a --burst=64 --txd=2048 --rxd=2048 --nb-cores=1 --coremask=$COREMASK --forward-mode=io --enable-scatter --tx-offloads=0x00008000 --max-pkt-len=9304 --mbuf-size=9432
elif [ $DPDK_APP_NAME == "dpdk_host_sample_app" ]
then
	./$DPDK_APP_NAME $EAL_PARAMS -c $COREMASK -- -T 0 -p $POLLING --enable-jumbo &
else
	echo "$DPDK_APP_NAME not supported"
fi

exit 0
