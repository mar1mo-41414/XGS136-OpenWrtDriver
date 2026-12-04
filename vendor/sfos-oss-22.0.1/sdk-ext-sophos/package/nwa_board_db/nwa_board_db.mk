################################################################################
#
# NWA_BOARD_DB
#
################################################################################

NWA_BOARD_DB_VERSION = $(call qstrip,$(BR2_MARVELL_RELEASE_ID))

ifeq ($(BR2_PACKAGE_NWA_BOARD_DB_CUSTOM_GIT),y)
 NWA_BOARD_DB_SITE = $(call qstrip,$(BR2_PACKAGE_NWA_BOARD_DB_CUSTOM_REPO_URL))
 NWA_BOARD_DB_VERSION = $(call qstrip,$(BR2_PACKAGE_NWA_BOARD_DB_CUSTOM_REPO_VERSION))
 NWA_BOARD_DB_SITE_METHOD = git
endif
ifeq ($(BR2_PACKAGE_NWA_BOARD_DB_CUSTOM_TARBALL),y)
 NWA_BOARD_DB_TARBALL = $(call qstrip,$(BR2_PACKAGE_NWA_BOARD_DB_CUSTOM_TARBALL_LOCATION))
 NWA_BOARD_DB_SITE = $(patsubst %/,%,$(dir $(NWA_BOARD_DB_TARBALL)))
 NWA_BOARD_DB_SOURCE = $(notdir $(NWA_BOARD_DB_TARBALL))
 NWA_BOARD_DB_SITE_METHOD = file
endif
ifeq ($(BR2_PACKAGE_NWA_BOARD_DB),y)
ifeq ($(NWA_BOARD_DB_SITE_METHOD),)
$(error CUSOM_GIT or CUSOM_TARBALL must be defined)
endif
endif

BR_NO_CHECK_HASH_FOR += $(NWA_BOARD_DB_SOURCE)
NWA_BOARD_DB_LICENSE = BSD-2-Clause (core), GPL-2.0+ (Linux drivers)
NWA_BOARD_DB_LICENSE_FILES = GNUmakefile LICENSE.GPL

NWA_BOARD_DB_MAKE_ENV = $(TARGET_MAKE_ENV)
NWA_BOARD_DB_MAKE_ENV += CROSS_COMPILE=$(TARGET_CROSS)
NWA_BOARD_DB_MAKE_ENV += ARCH="arm64"

define NWA_BOARD_DB_BUILD_CMDS
	$(MAKE) -C $(@D)/../.. $(NETAGENT_NAME)-extract
	$(NWA_BOARD_DB_MAKE_ENV) $(MAKE) NWA_INCLUDE_DIR=$(NETAGENT_BUILDDIR)/include -C $(@D)
endef

NWA_BOARD_DB_INSTALL_STAGING = YES
NWA_BOARD_DB_INSTALL_IMAGES = YES

XGS_STAGE_DIR = $(STAGING_DIR)/usr/marvell/xgs-tools

define NWA_BOARD_DB_INSTALL_STAGING_CMDS
	mkdir -p $(STAGING_DIR)/usr/marvell/gpiod/
	$(INSTALL) -D -m 0644 $(@D)/libnwa_board_db.a -t $(STAGING_DIR)/usr/marvell/
	$(INSTALL) -D -m 0644 $(@D)/gpiod/libgpiod.a -t $(STAGING_DIR)/usr/marvell/gpiod/
	mkdir -p $(XGS_STAGE_DIR)/opt/sophos/plt
	mkdir -p $(XGS_STAGE_DIR)/usr/lib
	mkdir -p $(XGS_STAGE_DIR)/usr/bin
	$(INSTALL) -D -m 0644 $(@D)/plt/* $(XGS_STAGE_DIR)/opt/sophos/plt
	$(INSTALL) -D -m 0644 $(@D)/install/aarch64/lib/* $(XGS_STAGE_DIR)/usr/lib/
	$(INSTALL) -D -m 0644 $(@D)/gpiod/libgpiod.so*    $(XGS_STAGE_DIR)/usr/lib/
	$(INSTALL) -D -m 0755 $(@D)/install/aarch64/bin/* $(XGS_STAGE_DIR)/usr/bin/
	cd $(STAGING_DIR)/usr/marvell/; $(TAR) cf xgs-tools-utar-in-root.tar -C $(XGS_STAGE_DIR) .
	$(RM) -r $(XGS_STAGE_DIR)
endef

NWA_SAMPLE_DB = $(TARGET_DIR)/usr/marvell

define NWA_BOARD_DB_INSTALL_TARGET_CMDS
	mkdir -p $(TARGET_DIR)/usr/marvell
	$(INSTALL) -D -m 0644 $(STAGING_DIR)/usr/marvell/xgs-tools-utar-in-root.tar $(TARGET_DIR)/usr/marvell/
	cd $(@D); ./convert_txt2bin sample_db_txt/cn9130_crb.txt $(NWA_SAMPLE_DB)/nwa_db_cn9130_crb.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/cn9130_crb_nfs.txt $(NWA_SAMPLE_DB)/nwa_db_cn9130_crb_nfs.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/cn9130_db.txt $(NWA_SAMPLE_DB)/nwa_db_cn9130_db.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/cn9131_db.txt $(NWA_SAMPLE_DB)/nwa_db_cn9131_db.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/cn9131_db_nfs.txt $(NWA_SAMPLE_DB)/nwa_db_cn9131_db_nfs.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/80x0_ocp.txt $(NWA_SAMPLE_DB)/nwa_db_80x0_ocp.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/80x0_ocp_nfs.txt $(NWA_SAMPLE_DB)/nwa_db_80x0_ocp_nfs.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/cn83xx.txt $(NWA_SAMPLE_DB)/nwa_db_cn83xx.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/xgs87.txt $(NWA_SAMPLE_DB)/nwa_db_cust1_db.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/xgs136.txt $(NWA_SAMPLE_DB)/nwa_db_cust2_db.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/cn83xx_switch.txt $(NWA_SAMPLE_DB)/nwa_db_cn83xx_switch.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/cn96xx.txt $(NWA_SAMPLE_DB)/nwa_db_cn96xx.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/cn98xx.txt $(NWA_SAMPLE_DB)/nwa_db_cn98xx.bin
	cd $(@D); ./convert_txt2bin sample_db_txt/xgs2100.txt $(NWA_SAMPLE_DB)/nwa_db_xgs2100.bin
endef

define NWA_BOARD_DB_INSTALL_IMAGES_CMDS
	mkdir -p $(BINARIES_DIR)/marvell
	$(INSTALL) -D -m 0644 $(STAGING_DIR)/usr/marvell/xgs-tools-utar-in-root.tar $(BINARIES_DIR)/marvell/
endef

$(eval $(generic-package))
