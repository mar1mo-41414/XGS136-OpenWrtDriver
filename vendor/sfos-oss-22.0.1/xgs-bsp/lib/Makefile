# Build the shared library

##-------------------------------------------------------------------------
## Copyright 2019 Sophos
##-------------------------------------------------------------------------

GCC_ARCH=$(shell $(CC) -dumpmachine | cut -d"-" -f1)
CC = $(TOOL_PREFIX)gcc
CFLAGS = -g -O2 -Wall -Werror -Wformat=2 -W \
	-fstack-protector-strong \
	-fPIE -pie -fpic \
	-I../include -DSUBSYSTEM_ARCH=$GCC_ARCH \
	-D_FORTIFY_SOURCE=2
LDFLAGS += -Wl,-z,relro,-z,now
LD = $(CC)

INST_LIB_DIR = /opt/sophos/sbsp/lib

GCC_ARCH=$(shell $(CC) -dumpmachine | cut -d"-" -f1)
BUILD_DIR=../install/$(GCC_ARCH)

ifeq ($(GCC_ARCH),x86_64)
OBJS_libsbsp.so = crc32.o xgs_platform.o xgs_eeprom.o xgs_1us_sensors.o xgs_iop_ec.o xgs_nct_gpio.o xgs_sff.o xgs_i2c.o xgs_mdio_rdk.o xgs_i3c_cpld.o xgs_mdio_cpld.o xgs_cpld.o xgs_ftw.o xgs_sgpio_stub.o xgs_reg.o xgs_tmp.o
CFLAGS+= -Wno-unused-parameter
else
OBJS_libsbsp.so = crc32.o xgs_platform.o xgs_eeprom.o xgs_mdio.o xgs_spi_cpld.o xgs_mdio_cpld.o xgs_cpld.o xgs_ftw.o xgs_i2c.o xgs_poe.o xgs_reg.o xgs_health.o xgs_sff.o xgs_spled.o xgs_sgpio.o xgs_tmp.o xgs_cpss_fec.o xgs_mq.o
endif

LIBMAJOR=1
LIBMINOR=0
LIBREVISION=0

BUILD_DIR=../install/$(GCC_ARCH)

all: libsbsp.so

%.o : %.c
	$(CC) $(CFLAGS) -o $@ -c $<

libsbsp.so: $(OBJS_libsbsp.so)
	$(LD) -shared $(LDFLAGS) -o $@.$(LIBMAJOR).$(LIBMINOR).$(LIBREVISION) -Wl,-soname -Wl,$(notdir $@.$(LIBMAJOR)) $^
	@ln -sf $@.$(LIBMAJOR).$(LIBMINOR).$(LIBREVISION) $@.$(LIBMAJOR).$(LIBMINOR)
	@ln -sf $@.$(LIBMAJOR).$(LIBMINOR) $@.$(LIBMAJOR)
	@ln -sf $@.$(LIBMAJOR) $@

.PHONY: clean
clean:
	-rm -f libsbsp* $(OBJS_libsbsp.so)
	-rm -f *.o

install: all
	mkdir -p $(BUILD_DIR)/lib
	cp -a libsbsp* $(BUILD_DIR)/lib
