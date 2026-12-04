################################################################################
#
# PCIE_HOST_ARMADA
#
################################################################################

PCIE_HOST_ARMADA_VERSION = $(call qstrip,$(BR2_PACKAGE_HOST_PCIE_HOST_ARMADA_VERSION))

ifeq ($(BR2_PACKAGE_HOST_PCIE_HOST_ARMADA_CUSTOM_GIT),y)
 PCIE_HOST_ARMADA_SITE = $(call qstrip,$(BR2_PACKAGE_HOST_PCIE_HOST_ARMADA_CUSTOM_REPO_URL))
 PCIE_HOST_ARMADA_SITE_METHOD = git
else
 # PCIE_EP Release archive file (TOPDIR=buildroot from main Makefile)
 PCIE_HOST_ARMADA_SITE = $(TOPDIR)/../extensions-sources-pcie_ep_armada-$(BR2_MARVELL_RELEASE_ID)/pcie_ep_armada
 PCIE_HOST_ARMADA_SOURCE = sources-pcie_ep_armada-$(PCIE_HOST_ARMADA_VERSION).tar.bz2
 PCIE_HOST_ARMADA_SITE_METHOD = file
endif

# Not from the mainline sources
BR_NO_CHECK_HASH_FOR += $(PCIE_HOST_ARMADA_SOURCE)

PCIE_HOST_ARMADA_LICENSE = Marvell Proprietary
PCIE_HOST_ARMADA_INSTALL_STAGING = NO
PCIE_HOST_ARMADA_AUTORECONF = NO

HOST_PCIE_HOST_ARMADA_DEPENDENCIES += linux

ifeq ($(BR2_PACKAGE_HOST_PPORT),y)
HOST_PCIE_HOST_ARMADA_DEPENDENCIES += host-pport
PCIE_HOST_ARMADA_BUILD_VARS = \
	PPORT_INC_DIR=$(HOST_DIR)/include/marvell/pport
endif

MV_HOST_KERNEL = $(call qstrip,$(BR2_MARVELL_PCIE_EP_HOST_KERNEL_RELEASE))
ifneq ($(MV_HOST_KERNEL),)
ifneq ($(wildcard /lib/modules/$(MV_HOST_KERNEL)/build),)
PCIE_HOST_ARMADA_BUILD_VARS += KDIR=/lib/modules/$(MV_HOST_KERNEL)/build
PCIE_HOST_ARMADA_BUILD_VARS += KBUILD_EXTRA_SYMBOLS="$(BUILD_DIR)/host-pport-$(HOST_PPORT_VERSION)/Module.symvers"
endif
endif

PCIE_HOST_ARMADA_MAKE_ENV = $(HOST_MAKE_ENV) \
	$(PCIE_HOST_ARMADA_BUILD_VARS)

define HOST_PCIE_HOST_ARMADA_BUILD_CMDS
	$(PCIE_HOST_ARMADA_MAKE_ENV) MV_PCIE_EP_HOST=m $(MAKE) -C $(@D)
endef

define HOST_PCIE_HOST_ARMADA_INSTALL_CMDS
	mkdir -p $(BINARIES_DIR)/host/lib/modules
	$(INSTALL) -D -m 0644 $(@D)/mv_armada_drv.ko $(BINARIES_DIR)/host/lib/modules/
        $(INSTALL) -D -m 0644 $(@D)/mv_giu_drv.ko    $(BINARIES_DIR)/host/lib/modules/
        $(INSTALL) -D -m 0644 $(@D)/mv_pcinet_drv.ko $(BINARIES_DIR)/host/lib/modules/
        $(INSTALL) -D -m 0644 $(@D)/include/mv_facility.h -t $(HOST_DIR)/include/marvell/facility
	mkdir -p $(BINARIES_DIR)/host/usr/share/pcie-ep
	$(INSTALL) -D -m 0755 $(BR2_EXTERNAL_MARVELL_PCIE_EP_PATH)/package/pcie_host_armada/armada_host_*.sh $(BINARIES_DIR)/host/usr/share/pcie-ep
endef

$(eval $(host-generic-package))
