/*
 * Copyright 2020 Sophos
 */

/**
 * @file xgs_spled.h
 *
 * This is an API to manipulate Speed LEDs attached to GPIO pins.
 *
 */

#ifndef __XGS_SPLED_H__
#define __XGS_SPLED_H__

#include <stdint.h>
#include "xgs_platform.h"

/**
 * An opaque handle used to manage the SPLED API.
 */
struct xgs_spled_handle;

/**
 * Open an SPLED device handle.
 *
 * The open caches platform data needed for LED access.
 *
 * @return The handle used for the SPLED access on success.
 * @return NULL on failure.
 */
struct xgs_spled_handle *xgs_spled_open(void);

/**
 * Close the SPLED device handle.
 *
 * @param xsplh The handle for the SPLED API.
 */
void xgs_spled_close(struct xgs_spled_handle *xsplh);

/**
 * Set the speed on the pins for a phy.
 *
 * @param xsplh The handle for the SPLED API.
 * @param phy The phy from the platform API to use.
 * @param value The lower two bits are used for the pin settings.
 * @return 0 for success.
 * @return -1 on failure.
 */
int xgs_spled_speed_set(struct xgs_spled_handle *xsplh, int phy, int value);

/**
 * get the cached port entry for a phy.
 *
 * @param xsplh The handle for the SPLED API.
 * @param phy The phy from the platform API to use.
 * @param port The pointer for the structure to fill the port information in.
 * @return 0 for success.
 * @return -1 on failure.
 */
int xgs_spled_get_port(struct xgs_spled_handle *xsplh, int phy, struct xgs_plt_port *port);

/**
 * get the cached speed LED status for a phy.
 *
 * @param xsplh The handle for the SPLED API.
 * @param phy The phy from the platform API to use.
 * @return 0 for no speed LEDs to use.
 * @return 1 for use speed LEDs.
 * @return -1 on failure.
 */
int xgs_spled_use(struct xgs_spled_handle *xsplh, int phy);

#endif
