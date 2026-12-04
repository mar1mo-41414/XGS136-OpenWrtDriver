/*
 * Copyright 2019 Sophos
 */

/**
 * @file xgs_sgpio.h
 *
 * This is an API to allow simple read and write access to switch
 * attached GPIO pins.
 *
 */

#ifndef __XGS_SGPIO_H__
#define __XGS_SGPIO_H__

#include <stdint.h>

/**
 * An opaque handle used to manage the SGPIO API.
 */
struct xgs_sgpio_handle;

/**
 * Open an SGPIO device handle.
 *
 * @param device The switch device number in the platform database.
 * @return The handle used for the SGPIO access on success.
 * @return NULL on failure.
 */
struct xgs_sgpio_handle *xgs_sgpio_open(int device);

/**
 * Close the SGPIO device handle.
 *
 * @param xsgh The handle for the SGPIO API.
 */
void xgs_sgpio_close(struct xgs_sgpio_handle *xsgh);

/**
 * Read data from a GPIO pin.
 *
 *
 * @param xsgh The handle for the SGPIO API.
 * @param pin The GPIO pin number.
 * @param data The pointer for to write the 1 bit that is read.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_sgpio_read_pin(struct xgs_sgpio_handle *xsgh, int pin, int *data);

/**
 * Write data to a GPIO pin.
 *
 *
 * @param xsgh The handle for the SGPIO API.
 * @param pin The GPIO pin number.
 * @param data The 1 bit to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_sgpio_write_pin(struct xgs_sgpio_handle *xsgh, int pin, int data);

/**
 * Write data to GPIO pins.
 *
 *
 * @param xsgh The handle for the SGPIO API.
 * @param pins The GPIO pins mask.
 * @param data Data for up to 32 pins to write.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_sgpio_write_pins(struct xgs_sgpio_handle *xsgh, uint32_t pins, uint32_t data);

#endif
