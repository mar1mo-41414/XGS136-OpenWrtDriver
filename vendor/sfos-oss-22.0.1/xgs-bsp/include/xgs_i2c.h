/*
 * Copyright 2019 Sophos
 */

/**
 * @file xgs_i2c.h
 *
 * This is an API to allow simple read and write access to I2C
 * attached devices that use an 8 bit register access method. The bus
 * numbers 0-15 correspond with the Linus /dev/i2c-X numbers. The bus
 * numbers 16-31 are the buses accessed through the base CPLD I2C
 * controller. The bus numbers 32-47 are the busses accessed through
 * the slot A phymod CPLD controller. The bus numbers 48-63 are the
 * busses accessed through the slot B phymod CPLD controller. The API
 * manages process level locking as long as all accesses to the bus
 * are through the API.
 *
 */

#ifndef __XGS_I2C_H__
#define __XGS_I2C_H__

#include <stdint.h>

/**
 * An opaque handle used to manage the I2C API.
 */
struct xgs_i2c_handle;

/**
 * Open an I2C device handle.
 *
 * @param bus The i2c bus number.
 * @return The handle used for the I2C access on success.
 * @return NULL on failure.
 */
struct xgs_i2c_handle *xgs_i2c_open(int bus);

/**
 * Close the I2C device handle.
 *
 * @param xih The handle for the I2C API.
 */
void xgs_i2c_close(struct xgs_i2c_handle *xih);

/**
 * Read data from an I2C device.
 *
 *
 * @param xih The handle for the I2C API.
 * @param busaddr The I2C bus address.
 * @param reg The register in the device.
 * @param data The pointer for the byte to write the data that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_i2c_read(struct xgs_i2c_handle *xih, uint8_t busaddr, uint8_t reg, uint8_t *data);

/**
 * Write data to an I2C device.
 *
 *
 * @param xih The handle for the I2C API.
 * @param busaddr The I2C bus address.
 * @param reg The register in the device.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_i2c_write(struct xgs_i2c_handle *xih, uint8_t busaddr, uint8_t reg, uint8_t data);

/**
 * Test access to an PROM with repeated reads.
 *
 * The PROM must not all be the same value.
 *
 * @param xih The handle for the I2C API.
 * @param count The number of times to read the block.
 * @param busaddr The I2C bus address.
 * @param regstart The first byte to read.
 * @param size The size of the block to read. Must be 256 bytes or less.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_i2c_prom_test(struct xgs_i2c_handle *xih, int count, uint8_t busaddr, uint8_t regstart, int size);

/**
 * Test access to a scratch register with repeated write/reads.
 *
 * @param xih The handle for the I2C API.
 * @param count The number of times to write/read.
 * @param busaddr The I2C bus address.
 * @param reg The scratch register.
 * @param mask The mask to select bits to test in the read data.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_i2c_scratch_test(struct xgs_i2c_handle *xih, int count, uint8_t busaddr, uint8_t reg, uint8_t mask);

#endif
