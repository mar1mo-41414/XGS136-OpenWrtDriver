################################################################################
#
# PCIE_EP_ARMADA
#
################################################################################

PCIE_EP_ARMADA_VERSION = $(call qstrip,$(BR2_PACKAGE_PCIE_EP_ARMADA_VERSION))

ifeq ($(BR2_PACKAGE_PCIE_EP_ARMADA_CUSTOM_GIT),y)
 PCIE_EP_ARMADA_SITE = $(call qstrip,$(BR2_PACKAGE_PCIE_EP_ARMADA_CUSTOM_REPO_URL))
 PCIE_EP_ARMADA_SITE_METHOD = git
else
 # PCIE_EP_ARMADA Release archive file (TOPDIR=buildroot from main Makefile)
 PCIE_EP_ARMADA_SITE = $(TOPDIR)/../extensions-sources-pcie_ep_armada-$(BR2_MARVELL_RELEASE_ID)/pcie_ep_armada
 PCIE_EP_ARMADA_SOURCE = sources-pcie_ep_armada-$(PCIE_EP_ARMADA_VERSION).tar.bz2
 PCIE_EP_ARMADA_SITE_METHOD = file
endif

# Not from the mainline sources
BR_NO_CHECK_HASH_FOR += $(PCIE_EP_ARMADA_SOURCE)

PCIE_EP_ARMADA_LICENSE = Marvell Proprietary

PCIE_EP_ARMADA_DEPENDENCIES += linux

PCIE_EP_ARMADA_MODULE_MAKE_OPTS = MV_PCIE_EP_TARGET=m KDIR=$(LINUX_DIR) MODULE_TOPDIR=$(@D)

PCIE_EP_ARMADA_INSTALL_STAGING = YES
define PCIE_EP_ARMADA_INSTALL_STAGING_CMDS
        $(INSTALL) -D -m 0644 $(@D)/include/mv_facility.h -t $(STAGING_DIR)/usr/marvell/include/facility
endef

define PCIE_EP_ARMADA_INSTALL_TARGET_CMDS
        mkdir -p $(TARGET_DIR)/usr/marvell/
        $(INSTALL) -D -m 0755 $(BR2_EXTERNAL_MARVELL_PCIE_EP_PATH)/package/pcie_ep_armada/armada_target_*.sh $(TARGET_DIR)/usr/marvell
        $(INSTALL) -D -m 0755 $(BR2_EXTERNAL_MARVELL_PCIE_EP_PATH)/package/pcie_ep_armada/softnic_setup.sh $(TARGET_DIR)/usr/marvell
endef

$(eval $(kernel-module))
$(eval $(generic-package))
