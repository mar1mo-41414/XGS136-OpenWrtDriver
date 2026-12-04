/*
 * Copyright 2025 Sophos
 */

#ifndef __XGS_MDIO_INTERNAL_H__
#define __XGS_MDIO_INTERNAL_H__

#ifdef __x86_64__
struct xgs_ies_mdio_handle;
struct xgs_ies_i2c_handle;

struct xgs_ies_ops {
	void (*xgs_ies_mdio_close)(struct xgs_ies_mdio_handle *ximh);
	struct xgs_ies_mdio_handle *(*xgs_ies_mdio_open)(int bus);
	int (*xgs_ies_mdio_read22)(struct xgs_ies_mdio_handle *ximh, uint8_t busaddr, uint8_t reg, uint16_t *data);
	int (*xgs_ies_mdio_write22)(struct xgs_ies_mdio_handle *ximh, uint8_t busaddr, uint8_t reg, uint16_t data);
	int (*xgs_ies_mdio_read45)(struct xgs_ies_mdio_handle *ximh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t *data);
	int (*xgs_ies_mdio_write45)(struct xgs_ies_mdio_handle *ximh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t data);
	void (*xgs_ies_i2c_close)(struct xgs_ies_i2c_handle *xiih);
	struct xgs_ies_i2c_handle *(*xgs_ies_i2c_open)(int bus);
	int (*xgs_ies_i2c_read)(struct xgs_ies_i2c_handle *xiih, uint8_t busaddr, uint8_t reg, uint8_t *data);
	int (*xgs_ies_i2c_write)(struct xgs_ies_i2c_handle *xiih, uint8_t busaddr, uint8_t reg, uint8_t data);
};

int xgs_ies_i2c_close(struct xgs_ies_i2c_handle *xiih);
struct xgs_ies_i2c_handle *xgs_ies_i2c_open(int bus);
int xgs_ies_i2c_read(struct xgs_ies_i2c_handle *xiih, uint8_t busaddr, uint8_t reg, uint8_t *data);
int xgs_ies_i2c_write(struct xgs_ies_i2c_handle *xiih, uint8_t busaddr, uint8_t reg, uint8_t data);
#endif

#endif
