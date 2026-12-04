#  SPDX-License-Identifier: GPL-2.0-only
#
#  Copyright (C) 2020 Marvell.

KDIR ?=/lib/modules/`uname -r`/build

ifeq ($(PPORT_INC_DIR),)
$(error PPORT_INC_DIR is not set)
endif

ifeq ($(FACILITY_INC_DIR),)
$(error FACILITY_INC_DIR is not set)
endif

CFLAGS_mv_nwa_host.o := -DDEBUG
ccflags-y := -std=gnu99 -Wno-declaration-after-statement
ccflags-y += -I$(PPORT_INC_DIR) -I$(FACILITY_INC_DIR)

ifneq ($(MUX_LAG_INC_DIR),)
	ccflags-y += -I$(MUX_LAG_INC_DIR)
	CFLAGS_mv_nwa_host.o += -DMUX_LAG_SUPPORT
endif

obj-m += mv_nwa_host.o

default all:
	make -C $(KDIR) M=$$PWD modules

clean:
	make -C $(KDIR) M=$$PWD clean

install:
