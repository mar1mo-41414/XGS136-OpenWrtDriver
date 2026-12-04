#!/usr/bin/env bash

# ##################################################################
# xgs-update-uenv.sh
#
# Write the uboot environment variables that are defined
# in this script to the uboot uenv partition using set_env.
#
# This script should ideally seldom used, as our default uboot
# environment should be written in a future-proof manner.
#
# Dependencies:
#     1) This script is run directly by the NPU
#     2) fw_setenv utility is working.
#     3) uenv file for all boards are in /opt/sophos/uenv/
#
# #################################################################

UENV_DIR="/opt/sophos/uenv"

# Exit on error
set -o errexit

# Determine platform file
export partno=$(xgs-platform npu0.assembly.partno | cut -d= -f2)
if [ "x$partno" = "x" ]; then
    echo "Error! xgs-platform could not find partno"
    exit 1
fi
case "$partno" in
    AMDA0200-0001|AMDA0200-0002|AMDA0200-0003|AMDA0200-0004)
      file="${UENV_DIR}/xgsdt1_uenv.txt"
    ;;
    AMDA0201-0001|AMDA0201-0002|AMDA0201-0003|AMDA0201-0004)
      file="${UENV_DIR}/xgsdt2_126136_uenv.txt"
    ;;
    AMDA0208-0001|AMDA0208-0002)
      file="${UENV_DIR}/xgsdt2_116_uenv.txt"
    ;;
    AMDA0224-0001)
      file="${UENV_DIR}/xgsdt2_138_uenv.txt"
    ;;
    AMDA0202-0001|AMDA0202-0002|AMDA0202-0003|AMDA0202-0004)
      file="${UENV_DIR}/xgs1us_uenv.txt"
    ;;
    AMDA0203-0001|AMDA0203-0002)
      file="${UENV_DIR}/xgs1ul_uenv.txt"
    ;;
    AMDA0228-0001|AMDA0228-0002|AMDA0228-0003)
      file="${UENV_DIR}/xgs1ul_4x80_uenv.txt"
    ;;
    AMDA0204-0001|AMDA0204-0002|AMDA0204-0099|AMDA0225-0099|AMDA0225-0001)
      file="${UENV_DIR}/xgs2u_uenv.txt"
    ;;
    AMDA0205-0001|AMDA0226-0001)
      file="${UENV_DIR}/xgs2ub_uenv.txt"
    ;;
    *)
    echo "Error: unknown system"
    exit 1
esac

# If file exists
if [[ -f "$file" ]]
then
    printf '\nDumping Uboot Environment Variables BEFORE changing them\n'
    fw_printenv

    printf '\nSetting Uboot Environment Variables defined in: %s\n' "$file"
    # Read it line by line
    while IFS= read -r line
    do
        # Separate key,value pairs
        IFS='=' read -r key value <<< "$line"
        printf 'fw_setenv %s %s\n' "$key" "$value"
        fw_setenv $key "$value"
    done <"$file"

    printf '\nDumping Uboot Environment Variables AFTER changing them\n'
    fw_printenv
else
    echo "Error: Unable to locate $file"
    exit 1
fi
