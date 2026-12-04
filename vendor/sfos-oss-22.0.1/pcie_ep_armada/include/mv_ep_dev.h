// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

/**
 * @file mv_ep_dev.h
 * @brief defines PCIe EP device data structures and APIs
 *
 * Armada PCIe EP misc device
 *
 */

#ifndef _MV_EP_DEV_H_
#define _MV_EP_DEV_H_

/*
 * Armada EP IOCTLs
 */
#define ARMADA_EP_IOC_MAGIC		0xa5
#define ARMADA_EP_IOC_REMOTE_ALIVE	_IOR(ARMADA_EP_IOC_MAGIC, 0x1, int)	/* Check if remote host is alive */

#endif /* _MV_EP_DEV_H_ */
