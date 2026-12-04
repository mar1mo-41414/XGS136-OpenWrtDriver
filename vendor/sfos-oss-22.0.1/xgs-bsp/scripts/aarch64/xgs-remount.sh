#!/bin/bash

#
# remount our file system as rw or ro
#

part=`lsblk -l | grep '/$' | cut -d' ' -f1`
mount -o remount,$1 /dev/$part /
