################################################################################
#
# RPC_HANDLER
#
################################################################################

RPC_HANDLER_VERSION = $(call qstrip,$(BR2_MARVELL_RELEASE_ID))

ifeq ($(BR2_PACKAGE_RPC_HANDLER_CUSTOM_GIT),y)
 RPC_HANDLER_SITE = $(call qstrip,$(BR2_PACKAGE_RPC_HANDLER_CUSTOM_REPO_URL))
 RPC_HANDLER_VERSION = $(call qstrip,$(BR2_PACKAGE_RPC_HANDLER_VERSION))
 RPC_HANDLER_SITE_METHOD = git
else
 RPC_HANDLER_TARBALL = $(call qstrip,$(BR2_PACKAGE_RPC_HANDLER_CUSTOM_TARBALL_LOCATION))
 RPC_HANDLER_SITE = $(patsubst %/,%,$(dir $(RPC_HANDLER_TARBALL)))
 RPC_HANDLER_SOURCE = $(notdir $(RPC_HANDLER_TARBALL))
 RPC_HANDLER_SITE_METHOD = file
endif


# Not from the mainline sources
BR_NO_CHECK_HASH_FOR += $(RPC_HANDLER_SOURCE)

RPC_HANDLER_LICENSE = Marvell Proprietary
RPC_HANDLER_DEPENDENCIES += linux

RPC_HANDLER_MODULE_MAKE_OPTS = KDIR=$(LINUX_DIR)
RPC_HANDLER_MODULE_MAKE_OPTS += FACILITY_INC_DIR=$(STAGING_DIR)/usr/marvell/include/facility

ifeq ($(BR2_MARVELL_SOC_FAMILY), $(filter $(BR2_MARVELL_SOC_FAMILY),"OCTEONTX" "OCTEONTX2"))
RPC_HANDLER_DEPENDENCIES += pcie_ep_octeontx
RPC_HANDLER_MODULE_MAKE_OPTS += KBUILD_EXTRA_SYMBOLS="$(BUILD_DIR)/pcie_ep_octeontx-$(PCIE_EP_OCTEONTX_VERSION)/src/Module.symvers"
endif

ifeq ($(BR2_MARVELL_SOC_FAMILY),"ARMADA")
RPC_HANDLER_DEPENDENCIES += pcie_ep_armada
RPC_HANDLER_MODULE_MAKE_OPTS += KBUILD_EXTRA_SYMBOLS="$(BUILD_DIR)/pcie_ep_armada-$(PCIE_EP_ARMADA_VERSION)/Module.symvers"
endif


$(eval $(kernel-module))
$(eval $(generic-package))
