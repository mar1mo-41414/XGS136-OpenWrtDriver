// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#ifndef _BARMAP_H_
#define _BARMAP_H_

#include <linux/msi.h>
#include <linux/sizes.h>

#include "facility_conf.h"

#define NPU_BARMAP_VERSION_MAJOR 0
#define NPU_BARMAP_VERSION_MINOR 5

#define NPU_BARMAP_VERSION \
	((NPU_BARMAP_VERSION_MAJOR << 16) | NPU_BARMAP_VERSION_MINOR)

#define NPU_BARMAP_COOKIE	0xD0FAC10D

enum shm_bar {
	SHM_BAR0	= 0,
	SHM_BAR2	= 1,
	SHM_BAR_MAX	= 2,
};

/**
 * @brief Facility bar map configuration
 *
 * Per facility type, the bar offset and size to used
 */
struct facility_bar_map
{
	/* BAR used for this mapping */
	enum shm_bar bar;

	/* Facility type */
	uint32_t type;

	/* Offset of facility memory region in BAR0/2 */
	uint32_t offset;

	/* Size of faciltiy memory region in BAR0/2 */
	uint32_t size;
};


struct npu_bar_map {
	/* version of the memory map structure */
	uint32_t version;

	/* NPU barmap configuration set flag, used to sync Host */
	uint32_t cookie;

	/* facilities mapping */
	struct facility_bar_map facility_map[MV_FACILITY_COUNT];
};


/* BAR0 provides 1MB of dynamic memory for Host access in EndPoint mode.
 * GIU must be first in the barmap till mapping is provided to user-space
 * BAR mapping must be 4KB aligned, minimal allocation size is 4KB
 *
 *        BAR0
 *        +===================+ 0
 *        | GIU          16KB |
 *        +-------------------+
 *        | NW AGENT     64KB |
 *        +-------------------+
 */
#define NPU_GIU_BAR			(SHM_BAR0)
#define NPU_BARMAP_GIU_OFFSET		(0)
#define NPU_BARMAP_GIU_SIZE		(16 * SZ_1K)

#define NPU_BARMAP_MSIX_TABLE_OFFSET	(NPU_BARMAP_GIU_OFFSET + SZ_4K)

#define NPU_NW_AGENT_BAR		(SHM_BAR0)
#define NPU_BARMAP_NW_AGENT_OFFSET \
	(NPU_BARMAP_GIU_OFFSET + NPU_BARMAP_GIU_SIZE)
#define NPU_BARMAP_NW_AGENT_SIZE	(64 * SZ_1K)

#define NPU_BARMAP_BAR0_TOTAL_SIZE \
	(NPU_BARMAP_NW_AGENT_OFFSET + NPU_BARMAP_NW_AGENT_SIZE)


/* BAR2 provides 16MB of reserved-memory for Host access in EndPoint mode.
 * BAR mapping must be 4KB aligned, minimal allocation size is 4KB
 *
 *        BAR2 (reserved-memory)
 *        +===================+ 0x3f00 0000
 *        /                   /
 *        +-------------------+
 *        | BARMAP CTRL   4KB |
 *        +-------------------+
 *        | MGMT NETDEV   4KB |
 *        +-------------------+
 *        | RPC           1MB |
 *        +-------------------+
 *        | npu_barmap    4KB |
 *        +-------------------+
 *        | PCI BOOTCMD   4KB |
 *        +===================+ 0x4000 0000
 */
#define NPU_CTRL_BAR			(SHM_BAR2)
#define NPU_BARMAP_CTRL_OFFSET		(0)
#define NPU_BARMAP_CTRL_SIZE		(SZ_4K)

#define NPU_MGMT_NETDEV_BAR		(SHM_BAR2)
#define NPU_BARMAP_MGMT_NETDEV_OFFSET \
	(NPU_BARMAP_CTRL_OFFSET + NPU_BARMAP_CTRL_SIZE)
#define NPU_BARMAP_MGMT_NETDEV_SIZE	(SZ_4K)

#define NPU_RPC_BAR			(SHM_BAR2)
#define NPU_BARMAP_RPC_OFFSET \
	(NPU_BARMAP_MGMT_NETDEV_OFFSET + NPU_BARMAP_MGMT_NETDEV_SIZE)
#define NPU_BARMAP_RPC_SIZE		(SZ_1M)

#define NPU_BARMAP_BAR2_FACILITIES_SIZE \
	(NPU_BARMAP_RPC_OFFSET + NPU_BARMAP_RPC_SIZE)

#define NPU_BARMAP_BAR2_SIZE		(SZ_4K)

#define NPU_BARMAP_BAR2_TOTAL_SIZE \
	(NPU_BARMAP_BAR2_FACILITIES_SIZE + NPU_BARMAP_BAR2_SIZE)

#define NPU_BARMAP_PCI_BOOTCMD_SIZE	(SZ_4K)

/* this is the barmap definition used by facility */
static const struct npu_bar_map npu_barmap = {
	.version = NPU_BARMAP_VERSION,
	.cookie = 0,
	.facility_map = {
		{
			.bar = NPU_GIU_BAR,
			.type = MV_FACILITY_GIU,
			.offset = NPU_BARMAP_GIU_OFFSET,
			.size = NPU_BARMAP_GIU_SIZE,
		}, {
			.bar = NPU_CTRL_BAR,
			.type = MV_FACILITY_CONTROL,
			.offset = NPU_BARMAP_CTRL_OFFSET,
			.size = NPU_BARMAP_CTRL_SIZE,
		}, {
			.bar = NPU_MGMT_NETDEV_BAR,
			.type = MV_FACILITY_MGMT_NETDEV,
			.offset = NPU_BARMAP_MGMT_NETDEV_OFFSET,
			.size = NPU_BARMAP_MGMT_NETDEV_SIZE,
		}, {
			.bar = NPU_NW_AGENT_BAR,
			.type = MV_FACILITY_NW_AGENT,
			.offset = NPU_BARMAP_NW_AGENT_OFFSET,
			.size = NPU_BARMAP_NW_AGENT_SIZE,
		}, {
			.bar = NPU_RPC_BAR,
			.type = MV_FACILITY_RPC,
			.offset = NPU_BARMAP_RPC_OFFSET,
			.size = NPU_BARMAP_RPC_SIZE,
		}
	},
};

#endif /* _BARMAP_H_ */
