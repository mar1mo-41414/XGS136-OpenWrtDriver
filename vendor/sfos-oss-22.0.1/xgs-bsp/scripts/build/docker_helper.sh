#!/bin/bash
# SPDX-License-Identifier: GPL-2.0
# this is sample script, refer more samples at build/ in sfos-kmod-samples repo

set -Eeo
echo "Docker Helper Run on " `date`

source scripts/common/getversion.sh

# Build the libgpiod dependency V1.4.4 for Ubuntu 18
wget -q https://artifactory.dc.pa.sophos/artifactory/omc-source-local-dev/libgpiod-1.4.4.tar.gz
echo "e6caff3da6eeaaf661ba2391bd8f8322eda063dcb0b6d7aa5235f0bf529bf7f0 libgpiod-1.4.4.tar.gz" | sha256sum -c -
tar -xzf libgpiod-1.4.4.tar.gz
rm libgpiod-1.4.4.tar.gz
pushd libgpiod-1.4.4 > /dev/null
./autogen.sh --enable-tools=yes && make && make install
dpkg -P gpiod libgpiod-dev libgpiod1 libgpiod2
popd > /dev/null
rm -rf libgpiod-1.4.4
ldconfig
gpioinfo --version

# execute component build script
./scripts/build/build_xgs_bsp.sh
