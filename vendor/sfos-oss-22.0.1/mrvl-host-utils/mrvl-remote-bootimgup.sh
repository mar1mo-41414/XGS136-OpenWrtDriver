#!/bin/bash
CMD=$0
cmd_out=/tmp/`basename $CMD`.$$
IMAGE_FILE=""
STORAGE_TYPE="spi"
PCI_DEVICE_SLOT=""
PROMPT_ENABLE=1
OVERWRITE_SCP_ROM=0
OVERWRITE_PARTITION_TABLE=0
scp_first_block=40 #0x5000 = 20KB = 40 blocks
scp_blocks=32 #0x5000 to 0x9000 = 16 KB = 32 blocks
block_after_scp=$(($scp_first_block+$scp_blocks))
NEW_IMG_READBACK_ADDR=0x41000000
SPI_PROTECTED_SIZE=0x1000000
is_t83=0
LIST_DEV_ID=("b200" "b204" "3380" "a300")

usage()
{
	echo ""
	echo "Usage:"
	echo "$CMD [-f image_file] [-d storage_type] [-l size] [-s] [-p] [-n] [-h]"$'\n'
	echo " where "
	echo " -f	specifies path to new boot image"
	echo " -d	specified the target storage where the new image to be written"
	echo "   	values: mmc or spi"
	echo " -s	overwrite SCP ROM area, only for T9xxx SOC PLATFORM"
	echo " -p	(MMC only) overwrite the partition table"
	echo " -l	(SPI only) size of SPI flash region to be protected/unprotected."
	echo "  	by default, first 16MB is protected; Use this argument to override"
	echo " -n	No prompt; continue image update, do not prompt to continue/abort"
	echo " -h	print this help/usage"
	echo ""
	echo " Examples:"
	echo " Below command updates boot image on SPI flash (but does not overwrite SCP ROM area):"
	echo "  # $CMD -f FIRMWARE_IMAGE -d spi"$'\n'
	echo " Below command updates boot image on SPI flash with overwriting SCP ROM area:"
	echo " (this command is useful when updating bootimage on MMC for first time)"
	echo "  # $CMD -f FIRMWARE_IMAGE -d spi -s"$'\n'
	echo " Below command updates boot image on eMMC with overwriting SCP ROM area:"
	echo " (this command also does not overwrite partition table)"
	echo "  # $CMD -f FIRMWARE_IMAGE -d mmc -s"$'\n'
	echo " Below command updates boot image on eMMC with overwriting SCP ROM area and partition table:"
	echo " (this command is useful when updating bootimage on MMC for first time)"
	echo "  # $CMD -f FIRMWARE_IMAGE -d mmc -s -p"$'\n'
	echo " Below command updates boot image on eMMC without overwriting SCP ROM area or partition table:"
	echo " (this command is useful when updating bootimage on MMC but retain kernel/rootfs data)"
	echo "  # $CMD -f FIRMWARE_IMAGE -d spi -s"
}

log_err()
{
	echo "Error: "$@
}

__exit()
{
	rm -f $cmd_out
	if [ "$pcie_fatal_err_report_status" == "disable" ]; then
		pcie_fatal_err_reporting $PCI_DEVICE_SLOT enable
	fi
	exit $@
}

validate_params()
{
	local __args=$@
	local __pos=0

	if [ $# -eq 0 ]; then
		usage
		__exit 0
	fi

	while getopts ":f:d:l:spnh" param $__args
	do
		__pos=$((__pos+1))
		case "$param" in
		"f")
			IMAGE_FILE=$OPTARG
			if [ ! -e $IMAGE_FILE ]; then
				log_err "Image file \"$IMAGE_FILE\" does not exist"
				__exit 1
			fi
			__pos=$((__pos+1))
			;;
		"d")
			STORAGE_TYPE=$OPTARG
			if [ "$STORAGE_TYPE" != "mmc" ] && [ "$STORAGE_TYPE" != "spi" ]; then
				log_err "Unknown storage type ${STORAGE_TYPE}"
				__exit 1
			fi 
			;;
		"s")
			OVERWRITE_SCP_ROM=1
			echo $'\n'"SCP ROM overwrite option enabled"
			;;
		"p")
			OVERWRITE_PARTITION_TABLE=1
			;;
		"l")
			SPI_PROTECTED_SIZE=$OPTARG
			echo $'\n'"SPI flash protected region is set to $SPI_PROTECTED_SIZE"
			;;
		"n")
			PROMPT_ENABLE=0
			;;
		"h")
			echo "asked for help: $param"
			usage
			__exit 0
			;;
		*)
			log_err "Invalid param at position $__pos:" ${!__pos}
			usage
			__exit 1
			;;
		esac
	done
	if [ "$IMAGE_FILE" == "" ]; then
		log_err "Image file not provided"
		usage
		__exit 1
	fi
}

check_remote_proto()
{
	if [ -z "${MRVL_REMOTE_PROTOCOL}" ]; then
		echo "Setting MRVL_REMOTE_PROTOCOL=PCI ..."
		export MRVL_REMOTE_PROTOCOL=PCI
	else
		echo $'\n'"Using MRVL_REMOTE_PROTOCOL=$MRVL_REMOTE_PROTOCOL"
	fi
}

check_deps()
{
	local __deps="setpci mrvl-remote-bootcmd mrvl-remote-load mrvl-remote-reset mrvl-remote-memory md5sum"
	
	for __dep in $__deps; do
		if ! [ -x "$(command -v $__dep)" ]; then
			log_err "Command '$__dep' not found; Fix it and retry"
			__exit 1
		fi
	done
}

check_target()
{
	local __device_id
	local __pci_slot
	local __found=0
	while read x; do
		__pci_slot=`echo $x|cut -d ' ' -f 1`
		__device_id=`setpci -s $__pci_slot DEVICE_ID`
		for index in "${LIST_DEV_ID[@]}"; do
			if [ $index == $__device_id ]; then
				__found=$((__found+1))
				PCI_DEVICE_SLOT=$__pci_slot
				if [ "$__device_id" == "a300" ]; then
					is_t83=1
					OVERWRITE_SCP_ROM=0
				fi
			fi
		done
	done <<-EOF
		$(lspci|grep Cavium)
	EOF
	if [ $__found -eq 0 ]; then
		log_err "No cavium device found"
		__exit 1
	fi
	if [ $__found -gt 1 ]; then
		log_err "More than one cavium device found; Multi card support not available"
		__exit 1
	fi
}

cmd_tmo=30
# Keep trying long enough for u-boot prompt;
# Target goes through double reset if the SPI boot image was updated just before the current attempt
uboot_wait_tmo=120
wait_for_uboot_prompt()
{
	__start_time=`date +%s`
	while true; do
		timeout $cmd_tmo mrvl-remote-bootcmd ' ' >> $cmd_out 2>&1
		if [ $? -eq 0 ]; then
			break;
		fi
		__curr_time=`date +%s`
		if [ $(($__curr_time - $__start_time)) -gt $uboot_wait_tmo ]; then
			log_err "Timeout while trying to login to U-boot prompt on target"
			echo $'\n'"Make sure 'pci-bootcmd' is included in 'stdin' variable of Target u-boot environment !!!"
			cat $cmd_out
			__exit
		fi
		sleep 1
	done
}

reset_and_wait_for_uboot()
{
	local __start_time
	local __curr_time
	echo $'\n'"Resetting the target ..."
	timeout $cmd_tmo mrvl-remote-reset > $cmd_out
	if [ $? -ne 0 ]; then
		log_err "Failed to reset target"
		cat $cmd_out
		__exit 1
	fi
	echo $'\n'"Waiting for the target u-boot prompt ..."
	wait_for_uboot_prompt
	echo $'\n'"Target reset complete."
}

uboot_get_env()
{
	local __ubootvar=$1
	local __ubootvarlen=$2
	local __retval=$3
	local __pcimemstr

	if [ $# -lt 3 ]; then
		echo "Invalid parameter."
		__exit 1
	fi

	# export the specified environment variable to memory
	mrvl-remote-bootcmd "env export -b 0x20000000 ${__ubootvar}" &> /dev/null

	# read env var setting from memory and convert to ASCII
	__pcimemstr=`mrvl-remote-memory -w 1 -c ${__ubootvarlen} 0x20000000 2> /dev/null | grep -vi "PCIE port"`
	__pcimemstr=`echo "${__pcimemstr}" | sed "s/\(.*\) : \(.*\)/\2/g" | xxd -p -r`
	__pcimemstr=`echo "${__pcimemstr}" | cut -d= -f 2-`

	# return the value to caller
	eval $__retval="'${__pcimemstr}'"
}

uboot_get_last_cmd_status()
{
	local __status
	mrvl-remote-bootcmd "setenv last_cmd_status \$?"
	sleep 1
	uboot_get_env last_cmd_status 40 __status
	return $__status
}

is_spi_protected()
{
	mrvl-remote-bootcmd "sf probe; sf protect unlock 0 "$(printf "0x%x" $(($SPI_PROTECTED_SIZE-1)))
	uboot_get_last_cmd_status
	return $?
}

spi_protect()
{
	mrvl-remote-bootcmd "sf probe; sf protect lock 0 "$(printf "0x%x" $(($SPI_PROTECTED_SIZE-1)))
}

uboot_run_cmd()
{
	local __args=$@
	local __ret
	local __uboot_stat
	echo "uboot_run_cmd: $@"
	timeout $cmd_tmo mrvl-remote-bootcmd "${__args}" > $cmd_out
	__ret=$?
	if [ $__ret -ne 0 ]; then
		if [ $__ret == 124 ]; then
			log_err "Failed to execute command \"mrvl-remote-bootcmd ${__args}\"; Command timed out"
		else
			log_err "Failed to execute command \"mrvl-remote-bootcmd ${__args}\"; error = $__ret"
		fi
		cat $cmd_out
		__exit 1
	fi
	return $__ret
}

validate_mmc_partition_table()
{
	local __mbr_signature_byte0
	local __mbr_signature_byte1
	local __dos_partition_type

	uboot_run_cmd mmc read 0x42000000 0 1
	wait_for_uboot_prompt
	# MBR signature byte at offset 510 of sector 0
	__mbr_signature_byte0=`mrvl-remote-memory -w 1 -c 1 0x420001FE|awk '{print $NF}'`
	# MBR signature byte at offset 511 of sector 0
	__mbr_signature_byte1=`mrvl-remote-memory -w 1 -c 1 0x420001FF|awk '{print $NF}'`
	# Type of First partition at offset 450 of sector 0
	# (field 'sys_ind' (offset 4) of 'struct dos_partition' at offset 446 in sector 0)
	__dos_partition_type=`mrvl-remote-memory -w 1 -c 1 0x420001C2|awk '{print $NF}'`
	if [ "$__mbr_signature_byte0" == "55" ] && [ "$__mbr_signature_byte1" == "aa" ] && [ "$__dos_partition_type" == "01" ]; then
		mmc_partition1_exists=1
	else
		mmc_partition1_exists=0
	fi
}

pcie_fatal_err_reporting()
{
	local __dev=$1
	local __action=$2
	local __port
 
	if [ -z "$__dev" ]; then
	    echo "Error: no device specified"
	    __exit 1
	fi

	if [ -z "$__action" ]; then
		log_err "2nd argument disable to disable fatal error reporting. enable to enable fatal error reporting"
		__exit 1
	fi
 
	if [ ! -e "/sys/bus/pci/devices/$__dev" ]; then
		__dev="0000:$__dev"
	fi
 
	if [ ! -e "/sys/bus/pci/devices/$__dev" ]; then
		log_err "device $__dev not found"
		__exit 1
	fi
 
	__port=$(basename $(dirname $(readlink "/sys/bus/pci/devices/$__dev")))
 
	if [ ! -e "/sys/bus/pci/devices/$__port" ]; then
		log_err "device $__port not found"
		__exit 1
	fi
 
	if [ "$__action" == "disable" ]; then
		echo $'\n'"Disabling fatal error reporting on port $__port ..."
	else
		echo $'\n'"Enabling fatal error reporting on port $__port ..."
	fi
 
	cmd=$(setpci -s $__port COMMAND)
 
	# clear SERR bit in command register
	if [ "$__action" == "disable" ]; then
		setpci -s $__port COMMAND=$(printf "%04x" $((0x$cmd & ~0x0100)))
	else
		setpci -s $__port COMMAND=$(printf "%04x" $((0x$cmd | 0x0100)))
	fi
 
	ctrl=$(setpci -s $__port CAP_EXP+8.w)
 
	# clear fatal error reporting enable bit in device control register
	if [ "$__action" == "disable" ]; then
		setpci -s $__port CAP_EXP+8.w=$(printf "%04x" $((0x$ctrl & ~0x0004)))
	else
		setpci -s $__port CAP_EXP+8.w=$(printf "%04x" $((0x$ctrl | 0x0004)))
	fi
	pcie_fatal_err_report_status=$__action
}

bootimgup_mmc()
{
	local __md5_image_file
	local __md5_uboot_load
	local __md5_uboot_mmc_read
	local __opt_partition=""
	local __opt_scr=""
	local __start_block=0

	if [ $OVERWRITE_SCP_ROM -eq 1 ]; then
		__opt_scr="-s"
	fi

	validate_mmc_partition_table
	if [ $mmc_partition1_exists -eq 0 ]; then
		# MMC Partition 0 does not exist
		echo $'\n'"MMC boot partition (1) does not exist; enabling partition table overwrite option !!!"
		OVERWRITE_PARTITION_TABLE=1
	fi

	if [ $OVERWRITE_PARTITION_TABLE -eq 1 ]; then
		# opted to overwrite partition table
		__opt_partition="-p"
	fi

	# MD5 of local image file on host
	__md5_image_file=`md5sum $IMAGE_FILE | cut -d ' ' -f 1`

	# MD5 of image loaded to target (uboot)
	uboot_run_cmd md5sum \$new_fileaddr \$new_filesize md5_uboot_load
	#wait for uboot command to complete
	sleep 2
	uboot_get_env md5_uboot_load 128 __md5_uboot_load
	if [ "$__md5_image_file" != "$__md5_uboot_load" ]; then
		log_err "md5sum does not match; expected=$__md5_image_file; got=$__md5_uboot_load"
		__exit 1
	fi

	echo $'\n'"Writing boot image to eMMC ..."
	uboot_run_cmd mmc rescan
	wait_for_uboot_prompt
	uboot_run_cmd bootimgup $__opt_scr $__opt_partition mmc 0 \$new_fileaddr \$new_filesize
	if [ $? -ne 0 ]; then
		__exit 1
	fi
	echo $'\n'"Waiting for boot image to be copied to eMMC ..."
	wait_for_uboot_prompt
	echo $'\n'"Completed boot image update to eMMC"

	# Read back the image written to eMMC and verify the correctness of data
	echo $'\n'"Verifying the checksum of updated boot image on eMMC ..."
	__blocks=`du -b $IMAGE_FILE|cut -f 1`
	__blocks=`expr $__blocks / 512 `
	uboot_run_cmd mmc rescan
	wait_for_uboot_prompt

	# Verify: step-1: dump all blocks to a memory location
	uboot_run_cmd mmc read $NEW_IMG_READBACK_ADDR $__start_block $__blocks
	wait_for_uboot_prompt

	# Verify: step-2: replace SCP_ROM structures of readback image with
	#                 original copy of new image; these structures are
	#                 modified even if SCP ROM are is not overwritten
	if [ $OVERWRITE_SCP_ROM -eq 0 ]; then
		uboot_run_cmd setexpr scr_info_addr \$new_fileaddr + 0x10400
		uboot_run_cmd cp.b \$scr_info_addr `printf "0x%x" $((NEW_IMG_READBACK_ADDR+0x10400))` 0x400

		uboot_run_cmd setexpr scr_addr \$new_fileaddr + 0x5000
		uboot_run_cmd cp.b \$scr_addr `printf "0x%x" $((NEW_IMG_READBACK_ADDR+0x5000))` 0x4000
		wait_for_uboot_prompt
	fi

	# Verify: step-3: replace boot sector of readback image with
	#         original copy of new image; boot sector is not updated on
	#         eMMC, if partition table was not overwrriten.
	if [ $OVERWRITE_PARTITION_TABLE -eq 0 ]; then
		uboot_run_cmd cp.b \$new_fileaddr $NEW_IMG_READBACK_ADDR 0x200
		wait_for_uboot_prompt
	fi

	# Verify: step-4: now, calculate md5sum on readback image and
	#                 compare it with md5sum of source image file on host
	uboot_run_cmd md5sum $NEW_IMG_READBACK_ADDR \$new_filesize md5_mmc_read
	sleep 1
	uboot_get_env md5_mmc_read 128 __md5_uboot_mmc_read
	if [ "$__md5_image_file" != "$__md5_uboot_mmc_read" ]; then
		log_err "md5sum of file in eMMC flash does not match; expected=$__md5_image_file; got=$__md5_uboot_mmc_read"
		__exit 1
	fi
	echo $'\n'"Verified the checksum of updated boot image on eMMC; It's good."
}

bootimgup_spi()
{
	local __md5_image_file
	local __md5_uboot_load
	local __md5_uboot_sf_read
	local __opt_scr=""

	if [ $OVERWRITE_SCP_ROM -eq 1 ]; then
		__opt_scr="-s"
	fi

	# MD5 of local image file on host
	__md5_image_file=`md5sum $IMAGE_FILE | cut -d ' ' -f 1`

	# MD5 of image loaded to target (uboot)
	uboot_run_cmd md5sum \$fileaddr \$new_filesize md5_uboot_load
	#wait for uboot command to complete
	sleep 2
	uboot_get_env md5_uboot_load 128 __md5_uboot_load
	if [ "$__md5_image_file" != "$__md5_uboot_load" ]; then
		log_err "md5sum does not match; expected=$__md5_image_file; got=$__md5_uboot_load"
		__exit 1
	fi

	echo $'\n'"Writing boot image to SPI flash ..."
	uboot_run_cmd bootimgup $__opt_scr spi 0:0 \$new_fileaddr \$new_filesize
	if [ $? -ne 0 ]; then
		__exit 1
	fi
	echo $'\n'"Waiting for boot image to be copied to SPI Flash..."
	wait_for_uboot_prompt
	echo $'\n'"Completed boot image update to SPI flash"

	# Read back the image written to SPI flash and verify the correctness of data
	echo $'\n'"Verifying the checksum of updated boot image on SPI flash ..."
	uboot_run_cmd sf probe
	wait_for_uboot_prompt

	# Verify: step-1: dump all blocks to a memory location
	uboot_run_cmd sf read $NEW_IMG_READBACK_ADDR 0 \$new_filesize
	# wait for SPI read to complete
	sleep 10
	wait_for_uboot_prompt

	# Verify: step-2: replace SCP_ROM structures of readback image with
	#                 original copy of new image; these structures are
	#                 modified even if SCP ROM are is not overwritten
	if [ $OVERWRITE_SCP_ROM -eq 0 ]; then
		uboot_run_cmd setexpr scr_info_addr \$new_fileaddr + 0x10400
		uboot_run_cmd cp.b \$scr_info_addr `printf "0x%x" $((NEW_IMG_READBACK_ADDR+0x10400))` 0x400

		uboot_run_cmd setexpr scr_addr \$new_fileaddr + 0x5000
		uboot_run_cmd cp.b \$scr_addr `printf "0x%x" $((NEW_IMG_READBACK_ADDR+0x5000))` 0x4000
		wait_for_uboot_prompt
	fi

	# Verify: step-3: now, calculate md5sum on readback image and
	#                 compare it with md5sum of source image file on host
	uboot_run_cmd md5sum $NEW_IMG_READBACK_ADDR \$new_filesize md5_sf_read
	# wait for uboot command to complete
	sleep 2
	uboot_get_env md5_sf_read 128 __md5_uboot_sf_read
	if [ "$__md5_image_file" != "$__md5_uboot_sf_read" ]; then
		log_err "md5sum of file in SPI flash does not match; expected=$__md5_image_file; got=$__md5_uboot_sf_read"
		__exit 1
	fi
	echo $'\n'"Verified the checksum of updated boot image on SPI flash; It's good."
}

do_bootimgup()
{
	timeout $cmd_tmo mrvl-remote-load 0 $IMAGE_FILE
	if [ $? -ne 0 ]; then
		log_err "Failed to load $IMAGE_FILE to target; err=$?"
		cat $cmd_out
		return 1
	fi
	uboot_run_cmd setenv new_fileaddr \$fileaddr
	uboot_run_cmd setenv new_filesize \$filesize

	if [ "$STORAGE_TYPE" == "mmc" ]; then
		bootimgup_mmc
	elif [ "$STORAGE_TYPE" == "spi" ]; then
		bootimgup_spi
	else
		log_err "Failed to update bootloader; Unknown storage type: ${STORAGE_TYPE}"
		__exit 1
	fi 
	echo $'\n'"Boot image update Successful !!!"
}

validate_params $@
check_target
check_deps
check_remote_proto

echo $'\n'"Updating bootimage in $STORAGE_TYPE on device $PCI_DEVICE_SLOT with new image $IMAGE_FILE"
while [ $PROMPT_ENABLE -eq 1 ]; do
    read -p "Do you wish to continue: y/n?" yn
    case $yn in
        [Yy]* ) break;;
        [Nn]* ) echo "Boot image update Aborted"; __exit 0;;
        * ) echo "Please answer yes or no.";;
    esac
done

reset_and_wait_for_uboot

if [ "$STORAGE_TYPE" == "spi" ] && [ $is_t83 -eq 0 ]; then
	is_spi_protected
	if [ $? -eq 1 ]; then
		echo "Error: Can't update bootimage; SPI is protected."
		__exit 1;
	fi
fi

pcie_fatal_err_reporting $PCI_DEVICE_SLOT disable
do_bootimgup
reset_and_wait_for_uboot
echo $'\n'"!!! Target booted with new image !!!"
if [ "$STORAGE_TYPE" == "spi" ]; then
	spi_protect
fi
pcie_fatal_err_reporting $PCI_DEVICE_SLOT enable
__exit 0
