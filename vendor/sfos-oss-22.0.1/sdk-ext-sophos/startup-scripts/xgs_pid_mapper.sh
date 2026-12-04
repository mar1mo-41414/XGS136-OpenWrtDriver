#!/bin/bash 
#manual core pinning script
#polls a target PID and will assign any sub thread 
# / PIDs evenly across core from min to max.
#./xgs_pid_mapper.sh <TARGET_PID> <MIN_CORE_NUM> <MAX_CORE_NUM> <STARTING_CORE> 

PID=$1

TIMEOUT=100
COUNT=1

#loop until timeout is hit
while [ $COUNT -ne $TIMEOUT ]
do

CORE_MIN=$2
CORE_MAX=$3
CORE_MASK=$((1 << $4))
CORE_MASK="0x"$(printf "%x\n" $CORE_MASK)
CORE_SHIFT=$4

	for i in $(ls -d /proc/$PID/task/*); 
	do 
		N_PID=$(echo ${i} | cut -f5 -d"/")
		taskset -p $CORE_MASK $N_PID >> /tmp/$PID-thread.log
	
		if [[ ($CORE_SHIFT < $CORE_MAX) ]]; then 
			CORE_SHIFT=$(( CORE_SHIFT + 1))
		else
			CORE_SHIFT=$CORE_MIN
		fi

		CORE_MASK=$(( 1 << $CORE_SHIFT))
		CORE_MASK="0x"$(printf "%x\n" $CORE_MASK)
	done
	
	COUNT=$(( $COUNT + 1))
	sleep 5
done

