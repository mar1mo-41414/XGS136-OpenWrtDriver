/*
 * Copyright 2019 Sophos
 */

/**
 * @file xgs_eprom.h
 *
 * This is an API to allow simple read and write access to I2C
 * attached EEPROMs. The bus numbers correspond with the Linus
 * /dev/i2c-X numbers. The API manages process level locking as long
 * as all accesses to the bus are through the API.
 *
 */

#ifndef __XGS_EEPROM_H__
#define __XGS_EEPROM_H__

#include <stdint.h>
#include <xgs_platform.h>

/**
 * An opaque handle used to manage the eeprom API.
 */
struct xgs_eeprom_handle;

/**
 * The maximum read or write size. Most EEPROMs will require a smaller
 * transfer.
 */
#define XGS_EEPROM_MAX_PAGE 256

/**
 * Open an EEPROM device handle.
 *
 * The only addr_widths supported are 8 and 16. These are the size of
 * the address written to the EEPROM before a read or write.
 *
 * @param bus The Linux i2c bus number.
 * @param addr_width The EEPROM address width. Must be 8 or 16 bits.
 * @param busaddr The EEPROM bus address without the R/W bit.
 * @return The handle used for the EEPROM access on success.
 * @return NULL on failure.
 */
struct xgs_eeprom_handle *xgs_eeprom_open(int bus, int addr_width, uint8_t busaddr);

/**
 * Close the EEPROM device handle.
 *
 * @param xeh The handle for the EEPROM API.
 */
void xgs_eeprom_close(struct xgs_eeprom_handle *xeh);

/**
 * Read data from an EEPROM.
 *
 * If the EEPROM supports paging the read cannot cross a page
 * boundary. The paging is chip model specific. It's up to the caller
 * to make sure this does not happen.  Regardless, the largest read
 * length supported is 256 bytes.
 *
 * @param xeh The handle for the EEPROM API.
 * @param buf The pointer to the buffer area.
 * @param offset The offset in the EEPROM.
 * @param length The length of the transfer.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_eeprom_read(struct xgs_eeprom_handle *xeh, uint8_t *buf, int offset, int length);

/**
 * Write data to an SMBUS device.
 *
 * The SMBUS limitation is one byte register address and one byte of
 * data. Many small EEPROMs are SMBUS addressable.
 *
 * @param xeh The handle for the EEPROM API.
 * @param reg The register to write to.
 * @param data The data to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_eeprom_smbus_write(struct xgs_eeprom_handle *xeh, uint8_t reg, uint8_t data);

/**
 * Send byte to an SMBUS device.
 *
 * Implements the Send Byte command.
 *
 * @param xeh The handle for the EEPROM API.
 * @param reg The register to write to.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_eeprom_smbus_send(struct xgs_eeprom_handle *xih, uint8_t reg);

/**
 * Read data from an SMBUS device.
 *
 * The SMBUS limitation is one byte register address and one byte of
 * data. Many small EEPROMs are SMBUS addressable.
 *
 * @param xeh The handle for the EEPROM API.
 * @param reg The register to read from.
 * @param data The pointer to where to write the data read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_eeprom_smbus_read(struct xgs_eeprom_handle *xeh, uint8_t reg, uint8_t *data);

/**
 * Read data word from an SMBUS device.
 *
 * The SMBUS limitation is one byte register address and two bytes of
 * data per word. Many small EEPROMs are SMBUS addressable.
 *
 * @param xeh The handle for the EEPROM API.
 * @param reg The register to read from.
 * @param data The pointer to where to write the data read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_eeprom_smbus_read_word(struct xgs_eeprom_handle *xih, uint8_t reg, uint16_t *data);

/**
 * Read data block from an SMBUS device.
 *
 * The SMBUS limitation is one byte register address. This API will read
 * a variable number of bytes at the given register address.
 *
 * @param xeh The handle for the EEPROM API.
 * @param reg The register to read from.
 * @param data The pointer to where to write the data read.
 *             Must be large enough to fit [len] bytes
 * @param len The number of bytes to read
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_eeprom_smbus_read_block(struct xgs_eeprom_handle *xih, uint8_t reg, uint8_t *data, int len);

/**
 * Write data to an EEPROM.
 *
 * The write cannot cross write page boundaries. The write page
 * boundary is specific to the chip model of the EEPROM. It's up to
 * the caller to make sure the boundary is not crossed.
 *
 * @param xeh The handle for the EEPROM API.
 * @param buf The pointer to the buffer area.
 * @param offset The offset in the EEPROM.
 * @param length The length of the transfer.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_eeprom_write(struct xgs_eeprom_handle *xeh, uint8_t *buf, int offset, int length);

/**
 * Set the SMBUS bus address.
 *
 * @param xeh The handle for the EEPROM API.
 * @param busaddr The EEPROM bus address without the R/W bit.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_eeprom_smbus_set_busaddr(struct xgs_eeprom_handle *xeh, uint8_t busaddr);

int xgs_eeprom_smbus_read_i2c_select(struct xgs_eeprom_handle *xih, struct xgs_plt_handle *xph, int slot_name);
int xgs_eeprom_smbus_read4(struct xgs_eeprom_handle *xih, uint8_t reg, uint32_t *data);
int xgs_eeprom_smbus_write4(struct xgs_eeprom_handle *xih, uint8_t reg, uint32_t data);

#endif
