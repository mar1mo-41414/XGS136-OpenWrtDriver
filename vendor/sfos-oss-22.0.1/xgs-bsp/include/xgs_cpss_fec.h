/*
 * Copyright 2020 Sophos
 */

/**
 * @file xgs_cpss_fec.h
 *
 * This is an API to read the FEC counters on CPSS switch ports on the
 * XGS platforms.
 *
 */

#ifndef __XGS_CPSS_FEC_H__
#define __XGS_CPSS_FEC_H__

#include "xgs_platform.h"

/**
 * Read the FEC counters on a CPSS switch device.
 *
 * Read the FEC counters on a CPSS switch device.
 *
 * @param xph The platform handle.
 * @param device_num The deviceN number from the platform database.
 * @param phys_id The mac_port from the platform database.
 * @param type Either "RS" or "FC" for the two types of FEC.
 * @param corrected A pointer to store the corrected error counter.
 * @param uncorrected A pointer to store the uncorrected error counter.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_cpss_fec_read(struct xgs_plt_handle *xph, int device_num, int phys_id, const char *type, uint32_t *corrected, uint32_t *uncorrected);

#endif
