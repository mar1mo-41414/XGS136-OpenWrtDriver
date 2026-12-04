#
# Copyright (C) 2019 OpenWrt.org
#
# This is free software, licensed under the GNU General Public License v2.
# See /LICENSE for more information.
#

include $(TOPDIR)/rules.mk

include $(INCLUDE_DIR)/copernicus.mk

# Load common bsp-marvell-manifest.mk
include $(TOPDIR)/package/sfos/npuos/bsp-marvell-manifest.mk

PKG_NAME:=npuos-gpl-package
PKG_VERSION:=$(PKG_NPUOS_GPL_VERSION)
PKG_SHA256SUM:=$(PKG_NPUOS_GPL_SHA256SUM)
PKG_SOURCE:=gpl-package-$(PKG_VERSION).tar.bz2

PKG_HOST_ONLY=1

PKG_LICENSE:=GPL-2.0
PKG_TEAM:=BSP
PKG_MIGRATED:=1

PKG_SOURCE_URL:=https://artifactory.dc.pa.sophos/artifactory/nsg-xgs-bsp-components-pit/gpl-package/

include $(INCLUDE_DIR)/host-build.mk
include $(INCLUDE_DIR)/package.mk

define Package/npuos-gpl-package
  SECTION:=Base
  CATEGORY:=Copernicus
  TITLE:=Marvell BSP GPL Source Code
  BUILDONLY:=1
endef

define Package/npuos-gpl-package/description
  Pseudo-package for the Marvell BSP to publish all the source
  code that is under GPL or similar licenses.
endef

Host/Build:=
Host/Install:=

$(eval $(call HostBuild))
$(eval $(call BuildPackage,npuos-gpl-package))
