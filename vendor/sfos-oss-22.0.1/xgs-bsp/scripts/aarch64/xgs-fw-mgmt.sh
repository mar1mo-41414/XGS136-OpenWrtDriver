#!/bin/bash
#Simple shell scirpt to partition mmc disk.

set -e

MB=$((1024*1024))
FW_SZ=$((32*1024*1024))
RESERVE_SZ_MB="20"
STABLE_SZ=500
TOTAL_EXT_PARTS=3
EXT_PART_ID_UNDEFINED=99999

FAT32_PART_TYPE=0C

function sudo_var()
{
	SUDO=""
	if [[ -f "/usr/bin/sudo" ]]; then
		SUDO="sudo"
	fi
}

function copy_data()
{
	if [[ $IMAGE != "" && $fat_part_id != "" ]];then
		echo "Copying kernel to FAT partition $fat_part_id"
		mkdir -p rootfs/fat
		if [[ $mmcdev == 1 ]];then
			devstr=$dev'p'$fat_part_id
		else
			devstr=$dev$fat_part_id
		fi
		$SUDO umount $devstr 2> /dev/null || true
		$SUDO mount $devstr ./rootfs/fat
		$SUDO cp $IMAGE rootfs/fat
		$SUDO umount ./rootfs/fat
		rmdir rootfs/fat
		rmdir rootfs
	else
		if [[ $IMAGE != "" && $ext_part_id != "" ]];then
			echo "Copying kernel to extX partition $ext_part_id under /boot"
			mkdir -p rootfs/ext
			if [[ $mmcdev == 1 ]];then
				devstr=$dev'p'$ext_part_id
			else
				devstr=$dev$ext_part_id
			fi
			$SUDO umount $devstr 2> /dev/null || true
			$SUDO mount $devstr ./rootfs/ext
			$SUDO mkdir -p ./rootfs/ext/boot
			$SUDO cp $IMAGE ./rootfs/ext/boot/Image
			$SUDO umount ./rootfs/ext
			rmdir rootfs/ext
			rmdir rootfs
		fi
	fi

	if [[ $ROOTFS_IMG != "" ]];then
		if [[ $mmcdev == 1 ]];then
			devstr=$dev'p'$ext_part_id
		else
			devstr=$dev$ext_part_id
		fi
		if [[ ${ROOTFS_IMG} =~ \.tar ]];then
			mkdir -p rootfs/ext
			$SUDO umount $devstr 2> /dev/null || true
			$SUDO mount $devstr ./rootfs/ext
			if [[ ${OVERLAY_PATH} != "" ]]; then
				$SUDO rsync -av ${OVERLAY_PATH}/* ./rootfs/ext/
			fi
			$SUDO tar -C ./rootfs/ext -xvf ${ROOTFS_IMG}
			$SUDO umount ./rootfs/ext
			rmdir rootfs/ext
			rmdir rootfs
		else
			mkdir -p rootfs/ext
			mkdir -p rootfs/rfs
			$SUDO mount -o loop ${ROOTFS_IMG} rootfs/rfs
			$SUDO umount $devstr 2> /dev/null || true
			$SUDO mount $devstr ./rootfs/ext
			$SUDO rsync -a rootfs/rfs/* rootfs/ext
			$SUDO mkdir -p rootfs/ext/efi
			if [[ $IMAGE != "" ]]; then
				$SUDO cp $IMAGE rootfs/ext/efi
			else
				$SUDO cp rootfs/ext/boot/Image rootfs/ext/efi
			fi
			$SUDO umount ./rootfs/ext
			$SUDO umount ./rootfs/rfs
			rmdir rootfs/ext
			rmdir rootfs/rfs
			rmdir rootfs
		fi
		echo "Updating U-BOOT variables to use STABLE image"
		fw_setenv bootcmd 'ext4load mmc 1:1  $loadaddr /boot/Image ;  booti $loadaddr - $fdtcontroladdr'
		fw_setenv bootargs 'console=ttyAMA0,115200n8 earlycon=pl011,0x87e028000000 maxcpus=20 rootwait ro root=/dev/mmcblk1p1 coherent_pool=16M'
	fi
}

function format_partitions()
{
	# Only format fat partition if it is a new partition
	if [[ $fatpart == 1 ]];then
		echo $dev$fat_part_id
		if [[ $mmcdev == 1 ]];then
			devstr=$dev'p'$fat_part_id
		else
			devstr=$dev$fat_part_id
		fi
		$SUDO yes | mkfs.vfat -F${fatfmt} -s 2 $devstr
		sleep 5
		sync
	fi

	# Format all partitions if extsz is present
	if [[ $extsz != "" ]];then

	if [[ $extpart == 1 || $ROOTFS_IMG ]];then
		cur_part=$ext_part_id
		max=$(($TOTAL_EXT_PARTS + 1))
		while [[  $cur_part -le $max ]]; do
			if [[ $mmcdev == 1 ]];then
				devstr=$dev'p'$cur_part
			else
				devstr=$dev$cur_part
			fi
			$SUDO yes | mke2fs -t ext${extfmt} $devstr || true
			sleep 5
			sync
			cur_part=$(($cur_part+1))
		done
	fi
	else
		cur_part=$ext_part_id
		if [[ $mmcdev == 1 ]];then
			devstr=$dev'p'$cur_part
		else
			devstr=$dev$cur_part
		fi
		$SUDO yes | mke2fs -t ext${extfmt} $devstr || true
		sleep 5
	fi
}

function create_partitions()
{
	stable_part_id=1
	cur_part_id=2
	if [[ $uboot_included == 1 ]]; then
		#32MB sector offset after firmware image
		stsect1=65536
	else
		stsect1=2048
	fi
	fatsect=0
	fatsectend=0
	extsect=0
	extsectend=0

	if [[ $fatpart == 1 ]]; then
		fat_part_id=0
		fatsect=$stsect1
		fatsectend=$(echo $fatsz 512 | awk '{printf "%f", $1 / $2}')
		sectmod=$(echo $fatsz 512 | awk '{printf "%f", $1 % $2}')
		if [[ ${sectmod%%.*} -gt 0 ]];then
			fatsectend=$(echo $fatsectend 1 | awk '{printf "%f", $1 + $2}')
		fi
		fatsectend=$(echo $fatsectend $fatsect | awk '{printf "%f", $1 + $2 - 1}')

$SUDO fdisk  $dev <<EOF
n
p
$fat_part_id
${fatsect%%.*}
${fatsectend%%.*}
t
$fat_part_id
$FAT32_PART_TYPE
p
w
EOF
		sleep 5
		sync
	fi

	if [[ $extpart == 1 ]]; then
		if [[ $fatpart == 1 ]];then
			extsect=$(echo $fatsectend 1 | awk '{printf "%f", $1 + $2}')
		else
			extsect=$stsect1
		fi
		extsectend=$(echo $STABLE_SZ | awk '{printf "+%sM", $1}')
$SUDO fdisk  $dev <<EOF
n
p
$stable_part_id
${extsect}
${extsectend}
p
w
EOF
		sleep 5
		sync
		if [[ $ext_part_id == $EXT_PART_ID_UNDEFINED ]];then
			ext_part_id=$stable_part_id
		fi
		stable_sectors=$((($STABLE_SZ*$MB)/512))
		extsect=$(($extsect + $stable_sectors + 1))
		extsectend=$(($extsect + $extsectors_d))
$SUDO fdisk  $dev <<EOF
n
p
$cur_part_id
${extsect}
${extsectend}
p
w
EOF
		sleep 5
		sync
		extsect=$(($extsect + $extsectors_d + 1))
		cur_part_id=$(($cur_part_id+1))
		extsectend=$(($extsect + $extsectors_d))
		# extsectend=$(echo $extsz | awk '{printf "+%s", $1}')
$SUDO fdisk  $dev <<EOF
n
p
$cur_part_id
${extsect}
${extsectend}
p
w
EOF
		cur_part_id=$(($cur_part_id+1))
		sleep 5
		sync
		extsect=$(($extsect + $extsectors_d + 1))
		extsectend=$(echo $RESERVE_SZ_MB | awk '{printf "+%sM", $1}')
		echo $extsect $extsectend
$SUDO fdisk  $dev <<EOF
n
e
${cur_part_id}
${extsect}
${extsectend}
p
w
EOF

	fi
}

function flash_firmware()
{
	if [[ $FWIMG != "" ]];then
		$SUDO dd if=$FWIMG of=$dev
	fi
}

function fdisk_display()
{
FDISK_OUTPUT=`$SUDO fdisk  $dev <<EOF
p
q
EOF
`
}

function flash_partition_init()
{

	if [[ $extpart == 1 ]];then

	echo "Remove all existing partitions on $dev [y/n]?"
	read remove_partitions
	if [[ $remove_partitions != "n" ]];then
		fdisk_display
		y=$(echo $FDISK_OUTPUT | grep Device | awk '{printf "%d", $x+1}')
		while [[ "$y" == 1 ]]
		do
$SUDO fdisk  $dev <<EOF
d

w
q
EOF
			fdisk_display
			y=$(echo $FDISK_OUTPUT | grep Device | awk '{printf "%d", $x+1}')
		done
	else
		echo "Goodbye"
		exit 0
	fi
	fi
}

function validate_part_size()
{
	calsz=$FW_SZ
	if [[ $fatpart == 1 ]];then
		fatsz=$(echo $fatsz $MB | awk '{printf "%f", $1 * $2}')
		calsz=$(echo $calsz $fatsz | awk '{printf "%f", $1 + $2}')
	fi
	if [[ $extpart == 1 ]];then
                if [[ $extszC -eq 0 ]]; then
                    extsz=$(echo $totalsz $calsz | awk '{printf "%f", $1 - $2}')
                    calsz=$totalsz
                else
		    calsz=$(echo $calsz $extszC | awk '{printf "%f", $1 + $2}')
                fi
	fi
	# echo $calsz $totalsz
	if [[ $(awk -v a="$calsz" -v b="$totalsz" 'BEGIN{print(a > b)}') == 1 ]];
	then
		echo "Partitions cumulative size exceeds total device size"
		echo "Leave 32MB for firmware image"
		exit 1
	fi
}

function get_device_size()
{
	totalsz=$(lsblk -n -b -d $dev --output SIZE)
	totalsz=$(echo $totalsz | awk '{printf "%f", $1}')
}

function check_args_images()
{
	if [[ $dev == "" ]];then
		echo "missing device parameter"
		exit 1
	fi

	case "$dev" in
		*/dev/mmc*)
		mmcdev=1
		;;
	esac

	if [[ $fatfmt == "" ]];then
		fatpart=0
	elif [[ $fatfmt != "12" && $fatfmt != "16" && $fatfmt != "32" && $fatfmt != "" ]];then
		echo "invalid fat format parameter"
		exit 1
	else
		if [[ $fat_part_id != "" ]];then
			echo "Kernel/FAT partition ID cannot be specified if repartitioning"
			exit 1
		fi
		fatpart=1
	fi

	if [[ $extfmt == "" ]];then
		extpart=0
		extfmt=4
	elif [[ $extfmt != "" && $extfmt != "4" ]];then
		echo "invalid ext format parameter"
		exit 1
	else
		echo "Intalling images on $ext_part_id"
		extpart=1
	fi

	if [[ $fatpart == 1 && $fatsz == "" ]];then
		echo "missing fat size parameter"
		exit 1
	fi

	if [[ $extpart == 1 && $extsz == "" ]];then
		echo "missing ext size parameter"
		exit 1
	fi

	if [[ $FWIMG != "" ]];then
		if [ ! -f $FWIMG ];then
			echo "firmware image not found"
			exit 1
		fi
		echo "Updating Uboot with $FWIMG"
	fi

	if [[ $ROOTFS_IMG != "" ]];then
		if [ ! -f $ROOTFS_IMG ];then
			echo "No valid rootfs image/tarball found. Exiting"
			exit 1
		fi
		echo "Updating rootfs with $ROOTFS_IMG"
	fi

	if [[ $IMAGE != "" ]];then
		if [ ! -f "$IMAGE" ];then
			echo "No valid kernel image found. Exiting"
			exit 1
		fi
		echo "Updating kernel with $IMAGE"
	fi
}

function cleanup()
{
	if [ -e ./rootfs/ext ]; then
		$SUDO umount ./rootfs/ext > /dev/null 2>&1 || true
	fi
	if [ -e ./rootfs/fat ]; then
		$SUDO umount ./rootfs/fat > /dev/null 2>&1 || true
	fi
	if [ -e ./rootfs/rfs ]; then
		$SUDO umount ./rootfs/rfs > /dev/null 2>&1 || true
	fi
	if [ -e ./rootfs ]; then
		$SUDO rm -rf ./rootfs
	fi
}

show_help()
{
	echo "Usage: $0 -d/--dev <Device file> \\"
	echo "          -f/--fat <fat partition format> -fs/--fatsz <fat partition size> \\"
	echo "          -e/--ext <ext partition format> -es/--extsz <ext partition size> \\"
	echo "		-r/--rootfs <rootfs image file/tarball> \\"
	echo "		-w/--firmware <firmware file>"
	echo "Optional arguments"
	echo "		--extid <ext partition ID>"
	echo "		--fatid <fat partition ID>"
	echo "Note: make sure all partitions on device are un-mounted"
	echo "      acceptable unit of -fs and -es are M and G"
	echo "      Set es to \"MAX\" to occupy whole device"
	echo "Example: $0 -d /dev/sdb -w octeontx-bootfs-uboot-txx.img -k Image -r root.tar -e 4 -es MAX"
	exit
}

if [[ $# -lt 2 ]]; then
	show_help;
fi
ext_part_id=$EXT_PART_ID_UNDEFINED
while [[ $# -gt 1 ]]
do
case $1 in
	-d|--dev)
		dev=$2
		shift
		;;
	-p|--plat)
		shift
		;;
	-f|--fat)
		fatfmt=$2
		shift
		;;
	-fs|--fatsz)
                case $(echo $2 | grep -o "[a-zA-Z]") in
                    m|M)
		        fatsz=$(echo $2 | grep -o "[0-9]*")
                        ;;
                    g|G)
		        fatsz=$(echo $(echo $2 | grep -o "[0-9]*") 1024 | awk '{printf("%f"), $1 * $2}')
                        ;;
                    *)
                        echo can not recognize value of fs
                        exit 1
                        ;;
                esac
		shift
		;;
	-k|--kernel)
		IMAGE=$2
		shift
		;;
	-r|--rootfs)
		ROOTFS_IMG=$2
		shift
		;;
	-s|--overlay)
		OVERLAY_PATH=$2
		shift
		;;
	-S|--stable_sz)
		STABLE_SZ=$2
		shift
		;;
	-w|--firmware)
		FWIMG=$2
		uboot_included=1
		shift
		;;
	-e|--ext)
		extfmt=$2
		shift
		;;
	--fatid)
		fat_part_id=$2
		shift
		;;
	--extid)
		ext_part_id=$2
		shift
		;;
	-es|--extsz)
                case $(echo $2 | grep -o "[a-zA-Z]*") in
                    m|M)
		        extsz=$(echo $2 | grep -o "[0-9]*")
                        ;;
                    g|G)
		        extszC=$(echo $(echo $2 | grep -o "[0-9]*") 1024 | awk '{printf("%d"), $1 * $2}')
		        extsz=$2
		        extsectors_d=$(echo $(echo $2 | grep -o "[.0-9]*") | awk '{printf("%d"), (($1 * 1024 *1024 * 1024))/512}')
                        ;;
                    max|MAX)
                        extsz=0
                        ;;
                    *)
                        echo can not recognize value of es
                        exit 1
                        ;;
                esac
		shift
		;;
	*)
		show_help
	;;
esac
    shift
done
SUDO=""
cleanup
sudo_var
check_args_images
get_device_size
validate_part_size
flash_partition_init
flash_firmware
create_partitions || true
format_partitions || true
copy_data

