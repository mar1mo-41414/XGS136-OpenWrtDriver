// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#ifndef _FACILITY_H_
#define _FACILITY_H_

/**
 * @brief Initialize Facility configuration
 *
 * Configures the Facility framework for the Host/Target, uses the structures:
 * npu_barmap and facilities (defined below), BAR0 address and size and BAR4
 * address which exports the Armada AP register space to configure all Facilities
 * @param dev		the device used by all facilities
 *
 * @return 0, on success and standard error numbers on failure.
 */
int mv_facility_conf_init(struct device *dev);

/**
 * @brief Release Facility configuration
 *
 * Releases the Facility framework for the Host/Target, releases all resources
 * allocated/assigned during the Configure Init call
 *
 */
void mv_facility_conf_release(void);

#endif /* _FACILITY_H_ */

