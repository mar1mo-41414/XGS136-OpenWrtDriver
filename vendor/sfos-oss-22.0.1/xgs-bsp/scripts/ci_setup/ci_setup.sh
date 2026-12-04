#!/bin/bash
# SPDX-License-Identifier: GPL-2.0

set -Eeo
echo "CI Setup Run on " `date`

# env/ packages
apt update &&\
    apt install -y software-properties-common

apt-get update &&\
    apt-get install -y \
    bc \
    cmake \
    bison \
    flex \
    kmod \
    libncurses-dev \
    libelf-dev \
    libssl-dev \
    build-essential \
    gpiod \
    libgpiod-dev
