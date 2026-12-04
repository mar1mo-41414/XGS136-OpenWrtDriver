
# Build the bsp CLI tools.

##-------------------------------------------------------------------------
## Copyright 2019 Sophos
##-------------------------------------------------------------------------

CC = $(TOOL_PREFIX)gcc
CFLAGS = -g -O2 -Wall -Werror -Wformat=2 -Wno-format-nonliteral -W \
	-fstack-protector-strong \
	-fPIE -pie -fpic \
	-I../include -D_FORTIFY_SOURCE=2
LDFLAGS += -Wl,-z,relro,-z,now
LD = $(CC)

INST_LIB_DIR = /opt/sophos/lib

GCC_ARCH=$(shell $(CC) -dumpmachine | cut -d"-" -f1)
BUILD_DIR=../install/$(GCC_ARCH)

ifeq ($(GCC_ARCH),x86_64)
SAMPLES = xgs-platform xgs-platform-init xgs-platform-test xgs-eeprom xgs-ports xgs-cpld-update xgs-aqr-update xgs-cux3610-update xgs-1us-sensors xgs-dimm-temperature xgs-poe-116 xgs-debug-npu-serial xgs-iop-ec xgs-led-event xgs-nct xgs-sff xgs-cpld xgs-mdio xgs-sff-decode xgs-ftw xgs-breakout xgs-i2c-reg xgs-reg xgs-gpy241-update xgs-phy-temperature
LDFLAGS+= -lgpiod -lpthread
else
SAMPLES = xgs-1us-led-bus-test xgs-platform-init xgs-platform xgs-platform-test xgs-eeprom xgs-i2c-reg xgs-cpld xgs-ftw xgs-poe xgs-mdio xgs-healthmond xgs-sff xgs-sff-mq xgs-led xgs-led-identify xgs-sff-event xgs-reg xgs-breakout xgs-ports xgs-mvl6193-init xgs-sgpio xgs-octtx2rs xgs-phy-temperature xgs-cpss-temperature xgs-cpss-prbs xgs-cpss-fec xgs-sff-decode xgs-dimm-temperature xgs-cpss-wa xgs-led-disable
LDFLAGS+= -lgpiod -lpthread -lrt
endif

OBJS_xgs-1us-led-bus-test = xgs-1us-led-bus-test.o
OBJS_xgs-platform-init = xgs-platform-init.o
OBJS_xgs-platform = xgs-platform.o
OBJS_xgs-platform-test = xgs-platform-test.o
OBJS_xgs-eeprom = xgs-eeprom.o
OBJS_xgs-cpld = xgs-cpld.o
OBJS_xgs-i2c-reg = xgs-i2c-reg.o
OBJS_xgs-ftw = xgs-ftw.o
OBJS_xgs-poe = xgs-poe.o
OBJS_xgs-poe-116 = xgs-poe-116.o
OBJS_xgs-mdio = xgs-mdio.o
OBJS_xgs-healthmond = xgs-healthmon.o
OBJS_xgs-sff = xgs-sff.o
OBJS_xgs-sff-mq = xgs-sff-mq.o
OBJS_xgs-led = xgs-led.o
OBJS_xgs-led-identify = xgs-led-identify.o
OBJS_xgs-sff-event = xgs-sff-event.o
OBJS_xgs-reg = xgs-reg.o
OBJS_xgs-breakout = xgs-breakout.o
OBJS_xgs-ports = xgs-ports.o
OBJS_xgs-cpld-update = xgs-cpld-update.o
OBJS_xgs-aqr-update = xgs-aqr-update.o
OBJS_xgs-cux3610-update = xgs-cux3610-update.o
OBJS_xgs-gpy241-update = xgs-gpy241-update.o
OBJS_xgs-mvl6193-init = xgs-mvl6193-init.o
OBJS_xgs-sgpio = xgs-sgpio.o
OBJS_xgs-octtx2rs = xgs-octtx2rs.o
OBJS_xgs-1us-sensors = xgs-1us-sensors.o
OBJS_xgs-phy-temperature = xgs-phy-temperature.o
OBJS_xgs-cpss-temperature = xgs-cpss-temperature.o
OBJS_xgs-cpss-prbs = xgs-cpss-prbs.o
OBJS_xgs-cpss-fec = xgs-cpss-fec.o
OBJS_xgs-sff-decode = xgs-sff-decode.o
OBJS_xgs-dimm-temperature = xgs-dimm-temperature.o
OBJS_xgs-debug-npu-serial = xgs-debug-npu-serial.o
OBJS_xgs-iop-ec = xgs-iop-ec.o
OBJS_xgs-led-event = xgs-led-event.o
OBJS_xgs-nct = xgs-nct.o
OBJS_xgs-cpss-wa = xgs-cpss-wa.o
OBJS_xgs-led-disable = xgs-led-disable.o

all: samples

%.o : %.c
	$(CC) $(CFLAGS) -o $@ -c $<

samples: $(SAMPLES)

SAMPLE_OBJS = $(foreach S,$(SAMPLES),$(foreach O,$(OBJS_$S),$O))
$(SAMPLES): $(SAMPLE_OBJS)
	$(LD) $(LDFLAGS) -Wl,-rpath -Wl,$(INST_LIB_DIR) -o $@ $(OBJS_$@) -L$(BUILD_DIR)/lib \
	-lsbsp -lgpiod -lpthread -ldl

.PHONY: clean
clean:
	-rm -f $(SAMPLES) $(SAMPLES_OJBS)
	-rm -f *.o

install: all
	mkdir -p $(BUILD_DIR)/bin
	cp -a $(SAMPLES) $(BUILD_DIR)/bin
