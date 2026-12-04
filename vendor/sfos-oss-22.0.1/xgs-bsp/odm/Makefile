
# Build the bsp odm CLI tools.

##-------------------------------------------------------------------------
## Copyright 2025 Sophos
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
SAMPLES = xgs-1ul-vpd-update xgs-1us-vpd-update xgs-2ub-vpd-update
LDFLAGS+= -lgpiod -lpthread
else
SAMPLES =
LDFLAGS+= -lgpiod -lpthread -lrt
endif

OBJS_xgs-1ul-vpd-update = xgs-1ul-vpd-update.o
OBJS_xgs-1us-vpd-update = xgs-1us-vpd-update.o
OBJS_xgs-2ub-vpd-update = xgs-2ub-vpd-update.o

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
	mkdir -p $(BUILD_DIR)/odm
	cp -a $(SAMPLES) $(BUILD_DIR)/odm
