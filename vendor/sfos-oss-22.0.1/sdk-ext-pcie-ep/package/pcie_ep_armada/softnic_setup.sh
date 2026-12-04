#!/bin/bash

if ([ $# == 1 ] && [ $1 == "--help" ]) || [ $# -ne 4 ]; then
	echo "Usage: $0 pp2_iface_name service_core_id tm_enable"
	echo "where  service_core_id := { 0 | 1 | 2 | 3 }"
	echo "where  tm_enable := { true | false }"
	exit 1;
fi

pp2_iface_name=$1
service_core_id=$2
tm_enable=$3
is_switch_exist=$4

#create firmware_file
FILE_PATH=/tmp/firmware.cli
echo -e ";Firmware file for Softnic driver\n" > $FILE_PATH

# set softnic link to pp2 port name
# firmware cmd: link <link_name> dev <device_name> | port <port_id>
LINK_NAME="LINK"
echo -e "link $LINK_NAME dev $pp2_iface_name\n" >> $FILE_PATH

if [[ "$tm_enable" == "true" ]]; then
	# add shapers profile
	# firmware cmd: tmgr shaper profile id <profile_id> rate <tb_rate> size <tb_size> adj <packet_length_adjust>
	SPEED_10M="1250000"
	SPEED_100M="12500000"
	SPEED_1000M="125000000"
	SPEED_10000M="1250000000"
	NODE_SPEED_DICT=( [$SPEED_10M]="1250000" [$SPEED_100M]="12500000" [$SPEED_1000M]="125000000" [$SPEED_10000M]="1250000000" )
	TB_RATE_ID_DICT=( [$SPEED_10M]=0 [$SPEED_100M]=1 [$SPEED_1000M]=2 [$SPEED_10000M]=3 )
	TB_SIZE=9300
	PKT_LEN_ADJUST=24

	for rate in "${!NODE_SPEED_DICT[@]}"; do
		echo "tmgr shaper profile id ${TB_RATE_ID_DICT[$rate]} rate ${NODE_SPEED_DICT[$rate]} size $TB_SIZE adj $PKT_LEN_ADJUST" >> $FILE_PATH
	done
	echo "" >> $FILE_PATH

	# add shared shapers profile
	# firmware cmd: tmgr shared shaper id <shared_shaper_id> profile <shaper_profile_id>
	SHAPER_PROFILE=${TB_RATE_ID_DICT[$SPEED_10000M]}
	TC_AMOUNT=13

	for ((i = 0 ; i < $TC_AMOUNT ; i++)); do
		echo "tmgr shared shaper id $i profile $SHAPER_PROFILE" >> $FILE_PATH
	done
	echo "" >> $FILE_PATH

	# set hierarchy tree
	# firmware cmd: tmgr hierarchy-default spp <n_subports_per_port> pps <n_pipes_per_subport> shaper profile port <profile_id>
	#					subport <profile_id> pipe <profile_id> tc0 <profile_id> ... tc12 <profile_id>
	#					shared shaper tc0 <id | none> ... tc12 <id | none> weight queue  <q12> ... <q15>
	# firmware cmd: tmgr hierarchy commit
	# firmware cmd: tmgr <tmgr_name>

	CMD="tmgr hierarchy-default "

	NUM_SUBPORTS_PER_PORT=1
	NUM_PIPES_PER_SUBPORT=16
	CMD+="spp $NUM_SUBPORTS_PER_PORT pps $NUM_PIPES_PER_SUBPORT "

	CMD+="shaper profile "
	PORT_SHAPER_ID=${TB_RATE_ID_DICT[$SPEED_10000M]}
	SUBPORT_SHAPER_ID=${TB_RATE_ID_DICT[$SPEED_10000M]}
	PIPE_SHAPER_ID=${TB_RATE_ID_DICT[$SPEED_1000M]}
	TC_SHAPER_ID=${TB_RATE_ID_DICT[$SPEED_1000M]}

	#update default values in case switch exists
	if (( $is_switch_exist == 1 )); then
		# wait for NWA to dump switch-info
		until [[ -e /sys/kernel/nwa_ports_info/ready ]]
		do
			sleep 1
		done

		if [[ $(cat /sys/kernel/nwa_ports_info/ready) -ne 1 ]]; then
			echo "Error - nwa_ports_info are not ready"
			exit 1
		fi

		num_of_switches=$(cat /sys/kernel/nwa_switch_info/num_of_switches)
		if (( $num_of_switches > 1 )); then
			echo "Error - script doesn't support multiple switches. num_of_switches = $num_of_switches"
		fi

		echo 0 > /sys/kernel/nwa_switch_info/curr_switch
		switch_info=($(cat /sys/kernel/nwa_switch_info/switch_info))
		num_of_switch_ports=${switch_info[0]}
		for (( i = 0 ; i < $num_of_switch_ports ; i++)); do
			echo $i > /sys/kernel/nwa_switch_info/curr_switch_port
			switch_port_info=($(cat /sys/kernel/nwa_switch_info/switch_port_info))
			curr_speed=${switch_port_info[1]}
			if (( $i == 0 )); then
				prev_speed=$curr_speed
				continue
			fi
			if (( $curr_speed != $prev_speed )); then
				echo "Error - All ports need to be with same speed"
				exit 1
			fi
			prev_speed=$curr_speed
		done

		PIPE_SHAPER_ID=${TB_RATE_ID_DICT["SPEED_${curr_speed}M"]}
		TC_SHAPER_ID=$PIPE_SHAPER_ID
	fi

	CMD+="port $PORT_SHAPER_ID subport $SUBPORT_SHAPER_ID pipe $PIPE_SHAPER_ID "
	CMD+="tc0 $TC_SHAPER_ID "
	# All other TC nodes will set with lowest speed for easy speed modification
	for ((i = 1 ; i < $TC_AMOUNT ; i++)); do
		CMD+="tc$i ${TB_RATE_ID_DICT[$SPEED_10M]} "
	done

	CMD+="shared shaper "
	for ((i = 0 ; i < $TC_AMOUNT ; i++)); do
		CMD+="tc$i $i "
	done

	CMD+="weight queue 1 1 1 1"
	echo "$CMD" >> $FILE_PATH
	echo "tmgr hierarchy commit" >> $FILE_PATH
	TMGR_NAME="TMGR"
	echo "tmgr $TMGR_NAME" >> $FILE_PATH
	echo "" >> $FILE_PATH

	# add pipe-profile
	# tmgr add pipe-profile pipe-shaper <shaper_id> tc0 <shaper_id> ... tc12 <shaper_id>
	for pipe_rate in "${!NODE_SPEED_DICT[@]}"; do
		for tc_rate in "${!NODE_SPEED_DICT[@]}"; do
			if (( (( ${TB_RATE_ID_DICT[$tc_rate]} == $TC_SHAPER_ID )) && (( ${TB_RATE_ID_DICT[$pipe_rate]} == $PIPE_SHAPER_ID )) )); then
				continue
			fi
			if (( ${NODE_SPEED_DICT[$tc_rate]} <= ${NODE_SPEED_DICT[$pipe_rate]} )); then
				CMD="tmgr add pipe-profile pipe-shaper ${TB_RATE_ID_DICT[$pipe_rate]} "
				CMD+="tc0 ${TB_RATE_ID_DICT[$tc_rate]} "
				for ((j = 1 ; j < $TC_AMOUNT ; j++)); do
					CMD+="tc$j ${TB_RATE_ID_DICT[$SPEED_10M]} "
				done
				echo $CMD >> $FILE_PATH
			fi
		done
	done
	echo "" >> $FILE_PATH
fi

# add pipeline commands
PIPE_LINE_NAME="TX"
BURST_SIZE=32
SWQ_NAME="TXQ0"
if [[ "$tm_enable" == "true" ]]; then
	TABLES_AMOUNT=2
else
	TABLES_AMOUNT=1
fi
# firmware cmd: pipeline <pipeline_name> period <timer_period_ms> offset_port_id <offset_port_id>
echo "pipeline $PIPE_LINE_NAME period 10 offset_port_id 1" >> $FILE_PATH
# firmware cmd: pipeline <pipeline_name> port in bsz <burst_size> link <link_name>
#					rxq <queue_id> | swq <swq_name> | tmgr <tmgr_name> | tap <tap_name> mempool <mempool_name>
#					mtu <mtu> | source mempool <mempool_name> file <file_name> bpp <n_bytes_per_pkt> | cryptodev <cryptodev_name>
#					rxq <queue_id> [action <port_in_action_profile_name>] [disabled]
echo "pipeline $PIPE_LINE_NAME port in bsz $BURST_SIZE swq $SWQ_NAME" >> $FILE_PATH
if [[ "$tm_enable" == "true" ]]; then
	echo "pipeline $PIPE_LINE_NAME port in bsz $BURST_SIZE tmgr $TMGR_NAME" >> $FILE_PATH
fi
# firmware cmd: pipeline <pipeline_name> port out bsz <burst_size> link <link_name> txq <txq_id> | swq <swq_name> |
#					tmgr <tmgr_name> | tap <tap_name> | sink [file <file_name> pkts <max_n_pkts>] |
#					cryptodev <cryptodev_name> txq <txq_id> offset <crypto_op_offset>
if [[ "$tm_enable" == "true" ]]; then
	echo "pipeline $PIPE_LINE_NAME port out bsz $BURST_SIZE tmgr $TMGR_NAME" >> $FILE_PATH
fi
echo "pipeline $PIPE_LINE_NAME port out bsz $BURST_SIZE link $LINK_NAME txq 0" >> $FILE_PATH
# firmware cmd: pipeline <pipeline_name> table match acl ipv4 | ipv6 offset <ip_header_offset> size <n_rules> |
#					array offset <key_offset> size <n_keys> | hash ext | lru key <key_size> mask <key_mask>
#					offset <key_offset> buckets <n_buckets> size <n_keys> | lpm ipv4 | ipv6 offset <ip_header_offset>
#					size <n_rules> | stub [action <table_action_profile_name>]
# firmware cmd: pipeline <pipeline_name> port in <port_id> table <table_id>
# firmware cmd: pipeline <pipeline_name> table <table_id> rule add match <match> action <table_action>
for ((i = 0 ; i < $TABLES_AMOUNT ; i++)); do
	echo "pipeline $PIPE_LINE_NAME table match stub" >> $FILE_PATH
	echo "pipeline $PIPE_LINE_NAME port in $i table $i" >> $FILE_PATH
	echo "pipeline $PIPE_LINE_NAME table $i rule add match default action fwd port $i" >> $FILE_PATH
done
echo "" >> $FILE_PATH

# Set service core as softnic thread
# firmware cmd: thread <thread_id> pipeline <pipeline_name> enable
echo "thread $service_core_id pipeline $PIPE_LINE_NAME enable" >> $FILE_PATH
exit 0