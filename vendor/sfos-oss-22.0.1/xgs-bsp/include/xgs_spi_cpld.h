/*
 * Copyright 2019 Sophos
 */

/**
 * @file xgs_spi_cpld.h
 *
 * This is an API to allow simple read and write access to a CPLD
 * attached via an NPU SPI bus. The only busses supported are on the
 * NPU. Bus numbers 0-7 are reserved for these busses. The API manages
 * process level locking as long as all accesses to the bus are
 * through the API. The open takes care of figuring out what bus and
 * chip select from the platform database.
 *
 */

#ifndef __XGS_SPI_CPLD_H__
#define __XGS_SPI_CPLD_H__

#include <stdint.h>

#include "xgs_platform.h"

/**
 * An opaque handle used to manage the CPLD API.
 */
struct xgs_spi_cpld_handle;

/**
 * Open a CPLD device handle.
 *
 * @return The handle used for the CPLD access on success.
 * @return NULL on failure.
 */
struct xgs_spi_cpld_handle *xgs_spi_cpld_open(void);

/**
 * Close the CPLD device handle.
 *
 * @param xsch The handle for the MDIO API.
 */
void xgs_spi_cpld_close(struct xgs_spi_cpld_handle *xsch);

/**
 * Read data from a CPLD device.
 *
 *
 * @param xsch The handle for the CPLD API.
 * @param reg The register in the device.
 * @param data The pointer for the word to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_spi_cpld_read(struct xgs_spi_cpld_handle *xsch, uint8_t reg, uint32_t *data);

/**
 * Write data to a CPLD device.
 *
 *
 * @param xsch The handle for the CPLD API.
 * @param reg The register in the device.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_spi_cpld_write(struct xgs_spi_cpld_handle *xsch, uint8_t reg, uint32_t data);

/**
 * internal used in platform-init
 */
struct xgs_spi_cpld_handle *xgs_spi_cpld_open_wipi(struct xgs_plt_handle *pi_xph);

#endif
