// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#ifndef _FACILITY_HOST_H_
#define _FACILITY_HOST_H_

/**
 * @brief Returns the BAR VF offset
 *
 * Returns the Host BAR Virtual Function physical offset.
 * @param bar_nr	the BAR number
 * @param bar_vf_off	the returned VF offset within the selected BAR
 * @return 0, on success and standard error numbers on failure.
 */
int mv_get_bar_vf_off(int bar_nr, u64 *bar_vf_off);

/**
 * @brief Signal the remote target that this host is alive
 *
 * @param handle	Facility handle
 * @return NONE
 */
void mv_facility_host_is_alive(int handle);

/**
 * @brief Returns doorbell MSI ID
 *
 * Returns doorbell MSI ID of the Facility
 * @param handle	Facility handle
 * @param dbell		the doorbell to use
 * @param msi_id	MSI/MSI_X ID
 *
 * @return 0, on success and standard error numbers on failure.
 */
int mv_get_msi_id(int handle, uint32_t dbell, uint32_t *msi_id);

#endif /* _FACILITY_HOST_H_ */

