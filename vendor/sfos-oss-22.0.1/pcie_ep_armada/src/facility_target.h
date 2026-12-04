// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#ifndef _FACILITY_TRGT_H_
#define _FACILITY_TRGT_H_

#define ARMADA_AP_REG_MASK	((16 * SZ_1M) - 1)
#define FCLT_MAX_DMA		2		/* max dma eng per facility */
#define INVALID_INDEX		SHRT_MAX

/**
 * @brief Returns the Host mapped address
 *
 * Returns the Host mapped memory base virtual address and size.
 * This API allows direct Host memory address for applications that want to
 * refrain from copying Host memory to Target using DMA or memcpy.
 * To access this memory, the Target should fetch from Host the Host physical
 * address of the structure/field that needs to accessed and add it to the
 * Host virtual address.
 * @param host_virt_addr	the host mapped memory virtual address.
 * @param host_mem_size		the host mapped memory size
 * @return 0, on success and standard error numbers on failure.
 */
int mv_get_host_mapped_mem_base(u64 *host_virt_addr, size_t *host_mem_size);


/**
 * @brief Returns the remote Host state
 *
 * Checks and clears the host hearbit flag in facility configuration structure.
 * @param handle	Control facility handle
 * @return 1 if remote host is alive and 0 otherwise
 */
int mv_facility_is_host_alive(int	handle);

#endif /* _FACILITY_TRGT_H_ */

