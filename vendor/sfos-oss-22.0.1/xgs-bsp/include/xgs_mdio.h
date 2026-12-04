/*
 * Copyright 2019 Sophos
 */

/**
 * @file xgs_mdio.h
 *
 * This is an API to allow simple read and write access to MDIO
 * attached devices Bus numbers 0-7 are reserved for NPU busses. The
 * first switch will use 8-15 for its bus numbers. The second switch
 * will use 16-23, the third switch is 24-31, the fourth switch is
 * 32-39. There are holes in the address space where there are no
 * actual hardware busses. The API manages process level locking as
 * long as all accesses to the bus are through the API.
 *
 */

#ifndef __XGS_MDIO_H__
#define __XGS_MDIO_H__

#include <stdint.h>

/**
 * An opaque handle used to manage the MDIO API.
 */
struct xgs_mdio_handle;

/**
 * Open an MDIO device handle.
 *
 * @param bus The mdio bus number.
 * @return The handle used for the MDIO access on success.
 * @return NULL on failure.
 */
struct xgs_mdio_handle *xgs_mdio_open(int bus);

/**
 * Close the MDIO device handle.
 *
 * @param xmh The handle for the MDIO API.
 */
void xgs_mdio_close(struct xgs_mdio_handle *xmh);

/**
 * Read data from an MDIO device using clause 22 access.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param reg The register in the device.
 * @param data The pointer for the word to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_read22(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t *data);

/**
 * Write data to an MDIO device using clause 22 access.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param reg The register in the device.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_write22(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t data);

/**
 * Read data from an MDIO device using clause 45 access.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param dev The device type used by the device.
 * @param reg The register in the device.
 * @param data The pointer for the word to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_read45(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t *data);

/**
 * Write data to an MDIO device using clause 45 access.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param dev The device type used by the device.
 * @param reg The register in the device.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_write45(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t data);

/**
 * Set MDIO polling mode.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param mode 0 for normal mode, 1 for fast mode.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_set_mode(struct xgs_mdio_handle *xmh, uint8_t mode);

/**
 * Read data from an 88E6193X switch.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param dev The device used.
 * @param reg The register in the device.
 * @param data The pointer for the word to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_read_switch(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t *data);

/**
 * Write data to an 88E6193X switch.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param dev The device used.
 * @param reg The register in the device.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_write_switch(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t data);

/**
 * Read data from an 88E6193X switch LED register.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param dev The device used.
 * @param reg The register in the device.
 * @param data The pointer for the word to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_read_switch_led(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t *data);

/**
 * Write data to an 88E6193X switch LED register.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param dev The device used.
 * @param reg The register in the device.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_write_switch_led(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t data);

/**
 * Write data to a 1543 PHY using clause 22 access.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param page The page the register is in.
 * @param reg The register in the device.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_write22_1543(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint16_t page, uint8_t reg, uint16_t data);

/**
 * Read data from a 1543 PHY using clause 22 access.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param page The page the register is in.
 * @param reg The register in the device.
 * @param data The pointer for the word to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_read22_1543(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint16_t page, uint8_t reg, uint16_t *data);

/**
 * Read data from an 88E6193X switch queue control register.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param dev The device used.
 * @param reg The register in the device.
 * @param data The pointer for the word to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_read_switch_queue(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t *data);

/**
 * Write data to an 88E6193X switch queue control register.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param dev The device used.
 * @param reg The register in the device.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_write_switch_queue(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t data);

/**
 * Read data from an 88E6193X switch queue counters.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param dev The device used.
 * @param reg The register in the device.
 * @param data The pointer for the word to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_read_switch_queue_counters(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t *data);

/**
 * Read data from an 88E6193X switch flow control register.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param dev The device used.
 * @param reg The register in the device.
 * @param data The pointer for the word to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_read_switch_fc(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t *data);

/**
 * Write data to an 88E6193X switch flow control register.
 *
 *
 * @param xmh The handle for the MDIO API.
 * @param busaddr The MDIO bus address.
 * @param dev The device used.
 * @param reg The register in the device.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_write_switch_fc(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t data);

int xgs_mdio_read_switch_dev(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			     uint8_t port, uint8_t dev, uint16_t reg, uint16_t *data);
int xgs_mdio_write_switch_dev(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			      uint8_t port, uint8_t dev, uint16_t reg, uint16_t data);
int xgs_mdio_read_switch_phy(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			     uint8_t port, uint16_t page, uint8_t reg, uint16_t *data);
int xgs_mdio_write_switch_phy(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			      uint8_t port, uint16_t page, uint8_t reg, uint16_t data);
int xgs_mdio_wait_for_switch_bus_ready(int timeout);
int xgs_mdio_write22_read22_uio(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t wdata, uint16_t *rdata);
#ifdef __x86_64__
int xgs_mdio_load_ies_library(int outside_ies_init);
int xgs_mdio_load_ies_rpc_port(void);
#endif

#endif
