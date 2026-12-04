/*
 * Copyright 2019 Sophos
 */

/**
 * @file xgs_cpld.h
 *
 * This is an API to allow simple read and write access to the CPLDs
 * in the system from the NPU.  The API manages process level locking
 * as long as all accesses to the bus are through the API. The open
 * takes care of figuring out what bus and address select from the
 * platform database.
 *
 */

#ifndef __XGS_CPLD_H__
#define __XGS_CPLD_H__

#include <stdint.h>

/**
 * An opaque handle used to manage the CPLD API.
 */
struct xgs_cpld_handle;

/**
 * Open a CPLD device handle.
 *
 * @return The handle used for the CPLD access on success.
 * @return NULL on failure.
 */
struct xgs_cpld_handle *xgs_cpld_open(void);

/**
 * Close the CPLD device handle.
 *
 * @param xsch The handle for the MDIO API.
 */
void xgs_cpld_close(struct xgs_cpld_handle *xch);

/**
 * Read data from a CPLD device.
 *
 *
 * @param xch The handle for the CPLD API.
 * @param cpld_name The name of the CPLD you want to access. 0 for baseboard, 'A' or 'B' for phymods.
 * @param reg The register in the device.
 * @param data The pointer for the word to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_cpld_read(struct xgs_cpld_handle *xch, int cpld_name, uint8_t reg, uint32_t *data);

/**
 * Write data to a CPLD device.
 *
 *
 * @param xch The handle for the CPLD API.
 * @param cpld_name The name of the CPLD you want to access. 0 for basboardm 'A' or 'B' for phymods.
 * @param reg The register in the device.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_cpld_write(struct xgs_cpld_handle *xch, int cpld_name, uint8_t reg, uint32_t data);

/**
 * Set the underlying transport speed mode.
 *
 *
 * @param xch The handle for the CPLD API.
 * @param cpld_name The name of the CPLD you want to access. 0 for basboardm 'A' or 'B' for phymods.
 * @param mode 1 for fast, 0 for normal.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_cpld_set_mode(struct xgs_cpld_handle *xch, int cpld_name, uint8_t mode);

#endif
