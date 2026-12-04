/*
 * Copyright 2019 Sophos
 */

/**
 * @file xgs_mdio_cpld.h
 *
 * This is an API to allow simple read and write access to a CPLD
 * attached via an MDIO bus.  The API manages process level locking as
 * long as all accesses to the bus are through the API. The open takes
 * care of figuring out what bus and address from the platform
 * database.
 *
 */

#ifndef __XGS_MDIO_CPLD_H__
#define __XGS_MDIO_CPLD_H__

#include <stdint.h>

/**
 * An opaque handle used to manage the CPLD API.
 */
struct xgs_mdio_cpld_handle;

/**
 * Open a CPLD device handle.
 *
 * @param cpld_name The name of the CPLD. 'A' or 'B' for the phymod slot.
 * @return The handle used for the CPLD access on success.
 * @return NULL on failure.
 */
struct xgs_mdio_cpld_handle *xgs_mdio_cpld_open(int cpld_name);

/**
 * Close the CPLD device handle.
 *
 * @param xmch The handle for the MDIO API.
 */
void xgs_mdio_cpld_close(struct xgs_mdio_cpld_handle *xmch);

/**
 * Read data from a CPLD device.
 *
 *
 * @param xmch The handle for the CPLD API.
 * @param reg The register in the device.
 * @param data The pointer for the word to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_cpld_read(struct xgs_mdio_cpld_handle *xmch, uint8_t reg, uint16_t *data);

/**
 * Write data to a CPLD device.
 *
 *
 * @param xmch The handle for the CPLD API.
 * @param reg The register in the device.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_cpld_write(struct xgs_mdio_cpld_handle *xmch, uint8_t reg, uint16_t data);

/**
 * Set the underlying transport speed mode.
 *
 *
 * @param xmch The handle for the CPLD API.
 * @param mode 1 for fast 0 for normal.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_mdio_cpld_set_mode(struct xgs_mdio_cpld_handle *xmch, uint8_t mode);

#endif
