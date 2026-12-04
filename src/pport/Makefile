#  SPDX-License-Identifier: GPL-2.0
#
#  Copyright (C) 2020 Marvell.

ifeq ($(strip $(MODULE_TOPDIR)),)
export MODULE_TOPDIR=$(shell pwd)
$(info Setting MODULE_TOPDIR to $(MODULE_TOPDIR))
endif

ifneq ($(KERNELRELEASE),)
# kbuild part of makefile
include Kbuild

else
# normal makefile
KDIR ?=/lib/modules/`uname -r`/build

default:
	$(MAKE) -C $(KDIR) M=$(MODULE_TOPDIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(MODULE_TOPDIR) clean

endif
