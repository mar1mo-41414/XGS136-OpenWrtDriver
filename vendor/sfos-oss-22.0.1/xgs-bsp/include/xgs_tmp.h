/*
 * Copyright 2020 Sophos
 */

/**
 * @file xgs_tmp.h
 *
 * This is an API to read some of the internal temperature sensors on
 * the XGS platforms. The sensors covered by this API are internal to
 * PHYs and switches used in the platforms.
 *
 */

#ifndef __XGS_TMP_H__
#define __XGS_TMP_H__

#include "xgs_platform.h"

/**
 * Read the temperature sensor on a PHY device.
 *
 * Read the temperature sensor on a PHY device. The temperature is in
 * milidegrees Celsius. The 5113 PHY has two temperature sensors. The
 * other PHYs only use the first one. The 1543 and 6193 PHYs require
 * the PHY to be enabled by if'uping the port before they will give
 * a valid temperature reading.
 *
 * @param xph The platform handle.
 * @param temp1 The pointer to the first temperature variable.
 * @param temp2 The pointer to the second temperature variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_tmp_read_phy(struct xgs_plt_handle *xph, int phy, int *temp1, int *temp2);

/**
 * Read the temperature sensor on a CPSS switch device.
 *
 * Read the temperature sensor on a CPSS switch device. The temperature is in milidegrees Celsius.
 *
 * @param xph The platform handle.
 * @param temp The pointer to the temperature variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_tmp_read_cpss(struct xgs_plt_handle *xph, int device_num, int *temp);

#endif
