CROSS_COMPILE ?=
CC = $(CROSS_COMPILE)gcc

TOOLS = \
	mrvl-remote-boot \
	mrvl-remote-csr \
	mrvl-remote-load \
	mrvl-remote-memory \
	mrvl-remote-reset \
	mrvl-remote-save \
	mrvl-remote-sso \
	mrvl-remote-bootcmd \
	mrvl-remote-console

BINARIES = ./
LOCAL_LIBS = ./libs

ifneq ($(CROSS_COMPILE),)
PCI_UTILS_REV = pciutils-3.6.2
PCI_UTILS = $(LOCAL_LIBS)/$(PCI_UTILS_REV)
NCURSES_REV = ncurses-6.1
NCURSES = $(LOCAL_LIBS)/$(NCURSES_REV)
LIBFDT_REV = dtc-1.4.7
LIBFDT = $(LOCAL_LIBS)/libfdt
endif

OCTEONTX_ROOT ?=
WORK_DIR ?= /work/IP/SW

ifneq ($(OCTEONTX_ROOT),)
CSR_INC_PATH ?= $(OCTEONTX_ROOT)/firmware/atf/include/plat/marvell/octeontx/csr
TXCSR_PATH ?= $(OCTEONTX_ROOT)/target/txcsr
else
CSR_INC_PATH ?= $(WORK_DIR)/boot/atf/include/plat/marvell/octeontx/csr
TXCSR_PATH ?= $(WORK_DIR)/distributions/target/txcsr
endif

CHECK_TOOLS = \
	if ! [ -z "$(which curl)" ]; then \
		echo "****************************************" >&2; \
		echo "Missing \"curl\" installation! " >&2; \
		echo "On Debian/Ubuntu system run" >&2; \
		echo "sudo apt install curl" >&2; \
		echo "****************************************" >&2; \
		exit 1; \
	fi

CHECK_HEADERS = \
	merror=false; \
	if ! [ -d "/usr/include/pci" ]; then \
		if ! [ -d "/usr/include/x86_64-linux-gnu/pci" ]; then \
			echo "****************************************" >&2; \
			echo "Missing \"libpci\" header files! " >&2; \
			echo "On Debian/Ubuntu system run" >&2; \
			echo "sudo apt install libpci-dev" >&2; \
			echo "****************************************" >&2; \
			merror=true; \
		fi; \
	fi; \
	if ! [ -f "/usr/include/libfdt.h" ]; then \
		echo "****************************************" >&2; \
		echo "Missing \"libfdt\" header files! " >&2; \
		echo "On Debian/Ubuntu system run" >&2; \
		echo "sudo apt install libfdt-dev" >&2; \
		echo "****************************************" >&2; \
		merror=true;  \
	fi; \
	if ! [ -f "/usr/include/curses.h" ]; then \
		echo "****************************************" >&2; \
		echo "Missing \"libncurses\" header files! " >&2; \
		echo "On Debian/Ubuntu system run" >&2; \
		echo "sudo apt install libncurses5-dev" >&2; \
		echo "****************************************" >&2; \
		merror=true; \
	fi ; \
	if [ x"$${merror}" != x"false" ] ; then \
		exit 1; \
	fi

ifneq ($(CROSS_COMPILE),)
CHECKS = $(CHECK_TOOLS)
LOCAL_DEPS =  libfdt.a libpci.a libncurses.a
LOCAL_LDLIBS = -L$(PCI_UTILS)/lib -L$(LIBFDT) -L$(NCURSES)/lib
LOCAL_INCLUDES = -I$(LIBFDT) -I$(PCI_UTILS) -I$(NCURSES)/include
else
CHECKS = $(CHECK_HEADERS)
LOCAL_DEPS =
LOCAL_LDLIBS =
LOCAL_INCLUDES =
endif

INCLUDES = $(LOCAL_INCLUDES) \
	   -I. \
	   -I$(CSR_INC_PATH) \
	   -I$(TXCSR_PATH)/bdk

CFLAGS = -Wall -Werror -g -MD -D_LARGEFILE64_SOURCE $(INCLUDES) -DCAVM_BUILD_HOST
LDLIBS = -L. $(LOCAL_LDLIBS) -lremote -lpci -lrt -lncurses

all: checkbase $(TOOLS)

REMOTES = \
	mrvl-remote-pci.o \
	mrvl-remote-pcie.o \
	mrvl-remote-linux.o \
	mrvl-remote-nevox.o \
	mrvl-remote-gdbremote.o

TXCSR_OBJECTS = \
	bdk-csr-db.o

MRVL_HOST_TOOLS_OBJECTS = \
	mrvl-remote.o \
	mrvl-remote-glue.o \
	mrvl-remote-lock.o \
	mrvl-remote-map.o \
	mrvl-remote-output.o \
	mrvl-remote-timing.o

checkbase:
	@$(CHECKS)

libremote.a: $(MRVL_HOST_TOOLS_OBJECTS) $(REMOTES) $(TXCSR_OBJECTS)
	if [ ! -d "$(BINARIES)" ]; then mkdir -p $(BINARIES); fi
	$(AR) rv $@ $^

libfdt.a:
	if [ ! -f "$(LIBFDT)/Makefile.libfdt" ]; then \
		curl -s https://mirrors.edge.kernel.org/pub/software/utils/dtc/$(LIBFDT_REV).tar.xz | \
		tar xvJ -C $(LOCAL_LIBS) --strip-components=1 $(LIBFDT_REV)/libfdt; \
	fi
	$(MAKE) -C $(LIBFDT) CC=$(CC)

libpci.a:
	if [ ! -d "$(PCI_UTILS)" ]; then \
		curl -s  https://mirrors.edge.kernel.org/pub/software/utils/pciutils/$(PCI_UTILS_REV).tar.xz | \
		tar xvJ -C $(LOCAL_LIBS); \
	fi
	cd $(PCI_UTILS); if [ ! -L "pci" ]; then ln -s lib pci; fi
	$(MAKE) -C $(PCI_UTILS) SHARED=no ZLIB=no HWDB=no HOST=linux CROSS_COMPILE=$(CROSS_COMPILE)

libncurses.a:
	if [ ! -d "$(NCURSES)" ]; then \
		curl -s ftp://ftp.gnu.org/gnu/ncurses/$(NCURSES_REV).tar.gz | \
		tar xvz -C $(LOCAL_LIBS); \
	fi
	cd $(NCURSES); \
	CC=$(CC) ./configure --host=aarch64-marvell-linux --without-shared --without-debug \
	--without-ada --without-cxx-binding  --without-progs --without-tests \
	--without-manpages --without-tack --with-build-cppflags=-D_GNU_SOURCE
	$(MAKE) -C $(NCURSES) CC=$(CC) CXX=$(CROSS_COMPILE)c++


mrvl-remote-boot: LDLIBS += -lfdt

$(TOOLS): %: %.o libremote.a mrvl-remote-common.o
	$(LINK.c) $(filter-out %.a,$^) $(LOADLIBES) $(LDLIBS) -o $(BINARIES)/$@

$(MRVL_HOST_TOOLS_OBJECTS) $(REMOTES) $(patsubst %,%.o,$(TOOLS)): %.o: %.c mrvl-remote-glue.h.gch $(LOCAL_DEPS)

$(TXCSR_OBJECTS): %.o: $(TXCSR_PATH)/bdk/%.c
	$(COMPILE.c) $<

%.h.gch: %.h
	$(COMPILE.c) $(OUTPUT_OPTION) $<

clean:
	if [ -f "$(LIBFDT)/Makefile.libfdt" ]; then $(MAKE) -C $(LIBFDT) clean; fi
	if [ -d "$(PCI_UTILS)" ]; then $(MAKE) -C $(PCI_UTILS) clean; fi
	if [ -d "$(NCURSES)" ] && [ -f "$(NCURSES)/Makefile" ]; \
	then $(MAKE) -C $(NCURSES) distclean; fi
	rm -f *.o *.gch *.d libremote.a
	cd $(BINARIES); rm -f $(TOOLS)

distclean: clean
	find $(LIBFDT) ! -name 'Makefile' -type f -exec rm -f {} +
	if [ -d "$(PCI_UTILS)" ]; then rm -rf $(PCI_UTILS); fi
	if [ -d "$(NCURSES)" ]; then rm -rf $(NCURSES); fi

-include $(wildcard *.d)
