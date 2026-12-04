# SPDX-License-Identifier: GPL-2.0-only
# Copyright (c) (2020) Marvell.

ifeq ($(strip $(MODULE_TOPDIR)),)
export MODULE_TOPDIR=$(shell pwd)
$(info Setting MODULE_TOPDIR to $(MODULE_TOPDIR))
endif

ifneq ($(KERNELRELEASE),)
# kbuild part of makefile
include Kbuild

else
# normal makefile
KDIR ?=/usr/src/linux-headers-`uname -r`/

default:
	$(MAKE) -C $(KDIR) M=$(MODULE_TOPDIR) -I$(MODULE_TOPDIR)/include  modules

clean:
	$(MAKE) -C $(KDIR) M=$(MODULE_TOPDIR) clean

endif
