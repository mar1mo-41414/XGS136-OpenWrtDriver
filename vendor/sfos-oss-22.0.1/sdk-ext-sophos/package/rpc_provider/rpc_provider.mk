################################################################################
#
# RPC_PROVIDER
#
################################################################################

RPC_PROVIDER_VERSION = $(call qstrip,$(BR2_MARVELL_RELEASE_ID))

ifeq ($(BR2_PACKAGE_HOST_RPC_PROVIDER_CUSTOM_GIT),y)
 RPC_PROVIDER_SITE = $(call qstrip,$(BR2_PACKAGE_HOST_RPC_PROVIDER_CUSTOM_REPO_URL))
 RPC_PROVIDER_VERSION = $(call qstrip,$(BR2_PACKAGE_HOST_RPC_PROVIDER_CUSTOM_REPO_VERSION))
 RPC_PROVIDER_SITE_METHOD = git
else
 RPC_PROVIDER_TARBALL = $(call qstrip,$(BR2_PACKAGE_HOST_RPC_PROVIDER_CUSTOM_TARBALL_LOCATION))
 RPC_PROVIDER_SITE = $(patsubst %/,%,$(dir $(RPC_PROVIDER_TARBALL)))
 RPC_PROVIDER_SOURCE = $(notdir $(RPC_PROVIDER_TARBALL))
 RPC_PROVIDER_SITE_METHOD = file
endif


# Not from the mainline sources
BR_NO_CHECK_HASH_FOR += $(RPC_PROVIDER_SOURCE)

RPC_PROVIDER_LICENSE = Marvell Proprietary
RPC_PROVIDER_INSTALL_STAGING = NO
RPC_PROVIDER_AUTORECONF = NO

ifeq ($(BR2_MARVELL_SOC_FAMILY), $(filter $(BR2_MARVELL_SOC_FAMILY),"OCTEONTX" "OCTEONTX2"))
HOST_RPC_PROVIDER_DEPENDENCIES += pcie_ep_octeontx
endif

ifeq ($(BR2_MARVELL_SOC_FAMILY),"ARMADA")
HOST_RPC_PROVIDER_DEPENDENCIES += host-pcie_host_armada
endif


RPC_PROVIDER_BUILD_VARS = \
	FACILITY_INC_DIR=$(HOST_DIR)/include/marvell/facility

ifeq ($(BR2_MARVELL_SOC_FAMILY), $(filter $(BR2_MARVELL_SOC_FAMILY),"OCTEONTX" "OCTEONTX2"))
RPC_PROVIDER_BUILD_VARS += KBUILD_EXTRA_SYMBOLS="$(HOST_PCIE_HOST_OCTEONTX_BUILDDIR)/modules/driver/src/host/linux/kernel/drv/Module.symvers"
endif

MV_HOST_KERNEL = $(call qstrip,$(BR2_MARVELL_PCIE_EP_HOST_KERNEL_RELEASE))
ifneq ($(MV_HOST_KERNEL),)
ifneq ($(wildcard /lib/modules/$(MV_HOST_KERNEL)/build),)
RPC_PROVIDER_BUILD_VARS += KDIR=/lib/modules/$(MV_HOST_KERNEL)/build
endif
endif

RPC_PROVIDER_MAKE_ENV = $(HOST_MAKE_ENV) \
	$(RPC_PROVIDER_BUILD_VARS)

define HOST_RPC_PROVIDER_BUILD_CMDS
	$(RPC_PROVIDER_MAKE_ENV) \
	$(MAKE) -C $(@D)
endef

define HOST_RPC_PROVIDER_INSTALL_CMDS
		mkdir -p  $(BINARIES_DIR)/host/lib/modules
		$(INSTALL) -D -m 0644 $(@D)/*.ko  $(BINARIES_DIR)/host/lib/modules/
endef

$(eval $(host-generic-package))
