/*
 * Copyright (C) 2019 Marvell International Ltd.
 *
 * SPDX-License-Identifier:     BSD-3-Clause
 * https://spdx.org/licenses
 */
#ifndef __MRVL_REMOTE_BOOTCMD_H__
#define __MRVL_REMOTE_BOOTCMD_H__

/* Address of bootcmd data structure
 * NOTE: The flat device tree must match this address and this address
 * is also defined in ATF plat/marvell/octeontx/..../include/platform_def.h
 */
#define NS_BOOTCMD_BASE			0x03fff000
#define NS_BOOTCMD_BASE_F95XX		0x04fff000
#define NS_BOOTCMD_BASE_98XX		0x05fff000
#define NS_BOOTCMD_BASE_8XXX            0x027ff000
#define NS_BOOTCMD_SIZE			4096

#define OCTEONTX_BOOTCMD_BUF_SIZE	(NS_BOOTCMD_SIZE - 		     \
					 sizeof(struct octeontx_pci_io_buf))

/** "BOOTCMD!" */
#define OCTEONTX_PCI_IO_BUF_MAGIC		0x21444d43544f4f42ULL
#define OCTEONTX_PCI_IO_BUF_OWNER_INVALID	0
#define OCTEONTX_PCI_IO_BUF_OWNER_OCTEONTX	1
#define OCTEONTX_PCI_IO_BUF_OWNER_HOST		2

/* Shared data structure
 *
 * This data structure is shared with U-Boot and is also defined in
 * drivers/serial/serial_octeontx_bootcmd.c in U-Boot.  These must
 * match.
 */
struct octeontx_pci_io_buf {
    uint64_t magic;
    volatile uint32_t owner;
    volatile uint32_t len;
    volatile char data[0];
};

#endif /* __CAVM_REMOTE_BOOTCMD_H__ */
