/***********************license start************************************
 * Copyright (c) 2019 Marvell International Ltd, All rights reserved.
 *
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *
 *     * Redistributions in binary form must reproduce the above
 *       copyright notice, this list of conditions and the following
 *       disclaimer in the documentation and/or other materials provided
 *       with the distribution.
 *
 *     * Neither the name of Marvell International Ltd. nor the names of
 *       its contributors may be used to endorse or promote products
 *       derived from this software without specific prior written
 *       permission.
 *
 * TO THE MAXIMUM EXTENT PERMITTED BY LAW, THE SOFTWARE IS PROVIDED "AS IS"
 * AND WITH ALL FAULTS AND MARVELL ITERNATIONAL LTD. MAKES NO PROMISES,
 * REPRESENTATIONS OR WARRANTIES, EITHER EXPRESS, IMPLIED, STATUTORY,
 * OR OTHERWISE, WITH RESPECT TO THE SOFTWARE, INCLUDING ITS CONDITION, ITS
 * CONFORMITY TO ANY REPRESENTATION OR DESCRIPTION, OR THE EXISTENCE OF ANY
 * LATENT OR PATENT DEFECTS, AND MARVELL SPECIFICALLY DISCLAIMS ALL IMPLIED
 * (IF ANY) WARRANTIES OF TITLE, MERCHANTABILITY, NONINFRINGEMENT, FITNESS FOR
 * A PARTICULAR PURPOSE, LACK OF VIRUSES, ACCURACY OR COMPLETENESS, QUIET
 * ENJOYMENT, QUIET POSSESSION OR CORRESPONDENCE TO DESCRIPTION.  THE ENTIRE
 * RISK ARISING OUT OF USE OR PERFORMANCE OF THE SOFTWARE LIES WITH YOU.
 *
 *
 * For any questions regarding licensing please contact marketing@marvell.com
 *
 **********************license end**************************************/

/* First, so it can be precompiled */
#include "mrvl-remote-glue.h"

#include <stdio.h>
#include <inttypes.h>
#include <stdlib.h>
#include <unistd.h>
#include <endian.h>
#include <pci/pci.h>

#include "mrvl-remote.h"
#include "mrvl-remote-int.h"

#define MAX_DEV_BARS		6
#define INVALID_REMOTE_ADDR	(~0ULL)
#ifndef PCI_VENDOR_ID_MARVELL
#define PCI_VENDOR_ID_MARVELL	0x11ab /* Marvell */
#endif
#define RFU_GLOBAL_SW_RST	0xf06f0084
#define RFU_SW_RESET_MASK	(~1UL)
#define CN913X_PCI_DEV_ID	0x7080
#define JTAG_DEVICE_ID_REG	0xf06f8244
#define GET_MANUFACTURER_ID(v)	(((v) >> 1) & 0x7ff)
#define MRVL_JTAG_MFG_ID	0x1ab
#define BOOTCM_BASE_BAR2_OFFSET 0x00fff000

/* The below definitions should match the DTS entry:
 *
 *	CP110_LABEL(pci_ep_uio): pci-ep-uio {
 *		compatible = "marvell,pci-ep-uio";
 *		reg = <0x00 0x00000000 0x0 0x00100000>,
 *		      <0x00 0x3f000000 0x0 0x01000000>,
 *		      <0x00 0xf0000000 0x0 0x01000000>,
 *		      <0x80 0x00000000 0x8 0x00000000>;
 *		reg-names = "bar0", "bar2", "bar4", "host-map";
 *		device-id = <0x7080>;
 *		vf-device-id = <0x7081>;
 *		class-code = <0x2>;
 *		subclass-code = <0x0>;
 *		status = "disabled";
 *	};
 */
static const uint32_t  MRVL_PCI_IDS[] = { CN913X_PCI_DEV_ID,
					  0	/* end of the list */
					};

static const uint64_t PCI_BAR_REMOTE_ADDR[MAX_DEV_BARS] = {
					INVALID_REMOTE_ADDR,	/* 0 */
					INVALID_REMOTE_ADDR,	/* 1 */
					0x000000003f000000,	/* 2 */
					INVALID_REMOTE_ADDR,	/* 3 */
					0x00000000f0000000,	/* 4 */
					INVALID_REMOTE_ADDR	/* 5 */
				};
struct pcie_dev_bar {
	uint32_t size;	/* Size of the BARx memory mapped region */
	uint64_t addr;	/* Physical address of the BARx region */
	uint8_t *ptr;	/* Virtual address of the BARx region */
	cavm_remote_map_cookie_t cookie;
	uint64_t remote_addr;	/* Physical address pointed BARx in device address space */
};

static struct pcie_dev_bar mrvl_dev_bar[MAX_DEV_BARS];
static uint32_t mrvl_pci_model = CN913X_PCI_DEV_ID;

#define READ32(x)   (*(volatile uint32_t*)(x))
#define READ64(x)   (*(volatile uint64_t*)(x))
#define WRITE32(x, v)  *(volatile uint32_t *)(x) = (v)
#define WRITE64(x, v)  *(volatile uint64_t *)(x) = (v)

static void pcie_lib_error(char *msg, ...)
{
	va_list args;

	va_start(args, msg);
	cavm_remote_output_arg(-1, 1, msg, args);
	va_end(args);
	exit(1);
}

static int pcie_init_device(struct pci_dev *d)
{
	unsigned bar;

	cavm_remote_debug(1, "Found OcteonTX2 on bus %d in slot %d.\n",
			  d->bus, d->dev);

	for (bar = 0; bar < MAX_DEV_BARS; bar++) {
		mrvl_dev_bar[bar].remote_addr = PCI_BAR_REMOTE_ADDR[bar];
		mrvl_dev_bar[bar].ptr = NULL;

		if (!d->size[bar])
			continue;

		cavm_remote_debug(1, "Device BAR%d - base %lx, size %lx\n",
				  bar, d->base_addr[bar], d->size[bar]);
		mrvl_dev_bar[bar].addr = d->base_addr[bar] &
					 0xfffffffffffffff0ull;
		mrvl_dev_bar[bar].size = d->size[bar];
	}

	return 0;
}

/**
 * Find an Marvell on the PCI bus and setup the BAR0, BAR2 and BAR4
 * addresses. Use the parameter device to control which OcteonTX2
 * is used.
 *
 * @param device	Marvell device to use.
 *			Zero for the first device, one for the second, etc.
 * @return		Zero on success
 */
static int pcie_get_device(int device)
{
	struct pci_access *pacc;
	struct pci_filter filter;
	struct pci_dev *d;
	int ret = -1;

	pacc = pci_alloc();
	if (!pacc) {
		cavm_remote_debug(1, "%s PCI allocation failed\n", __func__);
		return -1;
	}
	pacc->error = pcie_lib_error;
	pci_filter_init(pacc, &filter);
	filter.vendor = PCI_VENDOR_ID_MARVELL;
	pci_init(pacc);
	pci_scan_bus(pacc);

	for (d = pacc->devices; d; d = d->next) {
		int index;

		if (!pci_filter_match(&filter, d))
			continue;

		/* Loop through our PCI ID list and look for a match */
		index = 0;
		while (MRVL_PCI_IDS[index] &&
		       (d->device_id != MRVL_PCI_IDS[index]))
			index++;
		/* If no match was found go read a new line */
		if (MRVL_PCI_IDS[index] == 0) {
			cavm_remote_debug(1, "PCI ID 0x%08x not recognized\n",
					  d->device_id);
			continue;
		}

		cavm_remote_debug(2, "MRVL PCI ID[%d]: 0x%x\n",
				  index, MRVL_PCI_IDS[index]);
		pci_fill_info(d, PCI_FILL_IDENT |
				 PCI_FILL_BASES |
				 PCI_FILL_SIZES);

		cavm_remote_debug(1, "Found %04x:%02x:%02x.%x PCI ID 0x%04x%4x\n",
				  d->domain, d->bus, d->dev, d->func,
				  d->vendor_id, d->device_id);

		/* We found Marvell device and read the location of its
		 * bar registers. If this is the device number we want
		 * we can stop searching
		 */
		if (device == 0) {
			ret = pcie_init_device(d);
			break;
		}
		cavm_remote_debug(1, "Looking for the next Marvell device\n");
		device--;
	}

	pci_cleanup(pacc);
	return ret;
}


/**
 * The normal memcpy() tends to do 1 byte at a time for 4 byte
 * and 8 byte sizes on some machines. Since we are copying over
 * the PCI bus, optimized size accesses can be much more
 * important. This function attempts to use larger transfers
 * whenever possible.
 *
 * @param dest		Destination of copy
 * @param src		Source of copy
 * @param length	Number of bytes to transfer
 */
static void fast_memcpy(void *dest, const void *src, unsigned long length)
{
	/* Cast void pointers to chars so compiler won't complain about
		incrementing void pointers */
	uint8_t *dptr = (uint8_t*)dest;
	uint8_t *sptr = (uint8_t*)src;

	/* Only attempt 64bit copies if everything is aligned */
	if (!((unsigned long)dptr & 0x7) && !((unsigned long)sptr & 0x7)) {
		while (length >= 8) {
			WRITE64(dptr, READ64(sptr));
			dptr += 8;
			sptr += 8;
			length -= 8;
		}
	}
	/* Only attempt 32bit copies if everything is aligned */
	if (!((unsigned long)dptr & 0x3) && !((unsigned long)sptr & 0x3)) {
		while (length >= 4) {
			WRITE32(dptr, READ32(sptr));
			dptr += 4;
			sptr += 4;
			length -= 4;
		}
	}
	/* Copy everything that is left using the normal memcpy */
	if (length)
		memcpy(dptr, sptr, length);
}

/**
 * Called when cavm_remote_open() is called using a remote spec
 * for PCI.
 *
 * @param remote_spec	String specification of the remote to connect to.
 *
 * @return		Zero on success, negative on failure.
 */
static int pcie_open(const char *remote_spec)
{
	int device = 0;
	unsigned bar;
	const char *pci_device_str = getenv("MRVL_PCI_DEVICE");

	cavm_remote_default_lock_init(remote_spec);

	/* If the spec contains a device number, then read it */
	if (remote_spec[3] == ':')
		device = atoi(remote_spec + 4);

	/* Check if the environment variable MRVL_PCI_DEVICE is set.
	 * It is treated as an override for the passed device number.
	 * This is tomaintain backwards compatability with the old PCI
	 * utilites.
	 * The new remote spec should be used instead
	 */
	if (pci_device_str)
		device = atoi(pci_device_str);

	cavm_remote_debug(3, "Searching for device %d\n", device);

	/* Find the device and get its memory mapped region addresses */
	if (pcie_get_device(device))
		return -1;

	for (bar = 0; bar < MAX_DEV_BARS; bar++) {
		if (mrvl_dev_bar[bar].size == 0 ||
		    mrvl_dev_bar[bar].remote_addr == INVALID_REMOTE_ADDR)
			continue;

		cavm_remote_debug(3, "Mapping BAR %d\n", bar);
		mrvl_dev_bar[bar].ptr =
			cavm_remote_map(mrvl_dev_bar[bar].addr,
					mrvl_dev_bar[bar].size,
					&mrvl_dev_bar[bar].cookie);

		if (!mrvl_dev_bar[bar].ptr)
			return -1;
	}

	return 0;
}

/**
 * Called when cavm_remote_close() is called.
 */
static void pcie_close(void)
{
	unsigned bar;

	for (bar = 0; bar < MAX_DEV_BARS; bar++) {
		if (mrvl_dev_bar[bar].ptr == NULL)
			continue;
		cavm_remote_unmap(&mrvl_dev_bar[bar].cookie);
		mrvl_dev_bar[bar].ptr = NULL;
	}
}

/**
 * Read a 64bit CSR over PCI/PCIe
 *
 * @param physical_address	Physical address of the CSR.
 * 				Bits 63-49 should be zero.
 *
 * @return			64bit value of the CSR
 */
static uint64_t pcie_read_csr(uint64_t physical_address)
{
	uint64_t dpi_addr = physical_address - mrvl_dev_bar[4].remote_addr;

	/* The DPI CSRs are accessed directly using external address */
	if (dpi_addr < mrvl_dev_bar[4].size) {
		cavm_remote_debug(3, "Read reg at %" PRIx64 "\n",
				  dpi_addr);
		return le32toh(READ32(mrvl_dev_bar[4].ptr + dpi_addr));
	}

	return ~0;
}

/**
 * Write a 64bit CSR over PCI/PCIe
 *
 * @param physical_address	Physical address of the CSR.
 * 				Bits 63-49 should be zero.
 * @param value			Value to write
 */
static void pcie_write_csr(uint64_t physical_address, uint64_t value)
{
	uint64_t dpi_addr = physical_address - mrvl_dev_bar[4].remote_addr;

	/* The DPI CSRs are accessed directly using external address */
	if (dpi_addr < mrvl_dev_bar[4].size) {
		cavm_remote_debug(3, "Write val %" PRIx64 "to reg at %" PRIx64 "\n",
				  value, dpi_addr);
		WRITE32(mrvl_dev_bar[4].ptr + dpi_addr, htole32(value));
	}
}

/**
 * Read a 32bit CSR over PCI/PCIe
 *
 * @param physical_address	Physical address of the CSR.
 * 				Bits 63-49 should be zero.
 * @return			32bit value of the CSR
 */
static uint32_t pcie_read_csr32(uint64_t physical_address)
{
	uint64_t dpi_addr = physical_address - mrvl_dev_bar[4].remote_addr;

	/* The DPI CSRs are accessed directly using external address */
	if (dpi_addr < mrvl_dev_bar[4].size) {
		cavm_remote_debug(3, "Read reg at %" PRIx64 "\n",
				  dpi_addr);
		return le32toh(READ32(mrvl_dev_bar[4].ptr + dpi_addr));
	}

	return ~0;
}

/**
 * Write a 32bit CSR over PCI/PCIe
 *
 * @param physical_address	Physical address of the CSR.
 * 				Bits 63-49 should be zero.
 * @param value			Value to write
 */
static void pcie_write_csr32(uint64_t physical_address, uint32_t value)
{
	uint64_t dpi_addr = (physical_address^4) - mrvl_dev_bar[4].remote_addr;

	/* The DPI CSRs are accessed directly using external address */
	if (dpi_addr < mrvl_dev_bar[4].size) {
		cavm_remote_debug(3, "Write val %" PRIx32 "to reg at %" PRIx64 "\n",
				  value, dpi_addr);
		WRITE32(mrvl_dev_bar[4].ptr + dpi_addr, htole32(value));
	}
}

/**
 * Read data from a physical memory address.
 *
 * @param buffer_ptr		Buffer to put the data in
 * @param physical_address	Physical address to read from.
 *				Bits 63-38 should be zero.
 * @param length		Length to read in bytes
 */
static void pcie_read_mem(void *buffer_ptr,
			  uint64_t physical_address,
			  int length)
{
	uint8_t *ptr;

	if (length > mrvl_dev_bar[2].size) {
		cavm_remote_debug(1, "%s max supported length is %dKB\n",
				  __func__, mrvl_dev_bar[2].size >> 10);
		return;
	}

	if ((physical_address < mrvl_dev_bar[2].remote_addr) ||
	    (physical_address + length) >
	    (mrvl_dev_bar[2].remote_addr + mrvl_dev_bar[2].size)) {
		cavm_remote_debug(1, "%s Unsupported address range \n",
				  __func__);
		return;
	}

	ptr = mrvl_dev_bar[2].ptr +
	      physical_address - mrvl_dev_bar[2].remote_addr;

	cavm_remote_debug(3, "%s Read %d bytes from %p\n", __func__, length, ptr);
	fast_memcpy(buffer_ptr, ptr, length);
}

/**
 * Write data to a physical memory address
 *
 * @param physical_address	Physical address to write to.
 * 				Bits 63-38 should be zero.
 * @param buffer_ptr		Buffer containing the data to write
 * @param length		Number of bytes to write
 */
static void pcie_write_mem(uint64_t physical_address,
			   const void *buffer_ptr,
			   int length)
{
	uint8_t *ptr;

	if (length > mrvl_dev_bar[2].size) {
		cavm_remote_debug(1, "%s max supported length is %dKB\n",
				  __func__, mrvl_dev_bar[2].size >> 10);
		return;
	}

	if ((physical_address < mrvl_dev_bar[2].remote_addr) ||
	    (physical_address + length) >
	    (mrvl_dev_bar[2].remote_addr + mrvl_dev_bar[2].size)) {
		cavm_remote_debug(1, "%s Unsupported address range\n",
				  __func__);
		return;
	}

	ptr = mrvl_dev_bar[2].ptr +
	      physical_address - mrvl_dev_bar[2].remote_addr;

	cavm_remote_debug(3, "%s Write %d bytes to %p\n", __func__, length, ptr);
	fast_memcpy(ptr, buffer_ptr, length);
}

/**
 * Take the cores in the bit vector out of the debug exception.
 *
 * @param start_mask Cores to start
 */
static void pcie_start_cores(uint64_t start_mask __attribute__ ((unused)))
{
	cavm_remote_debug(1, "%s is unsupported\n", __func__);
}

/**
 * Cause the cores in the stop mask to take a debug exception
 *
 * @param stop_mask Cores to stop
 */
static void pcie_stop_cores(uint64_t stop_mask __attribute__ ((unused)))
{
	cavm_remote_debug(1, "%s is unsupported\n", __func__);
}

/**
 * Get a mask where each bit represents a running core. If a core
 * is in the debug exception handler, it's bit will be zero.
 *
 * @return Bit set for every running core
 */
static uint64_t pcie_get_running_cores(void)
{
	cavm_remote_debug(1, "%s is unsupported\n", __func__);
	return 1;
}

/**
 * Reset a remote OcteonTX2. This performs a full chip soft reset.
 *
 * @param stop_core Attempt to stop core 0 from booting, if possible.
 *                  This is not software controlled for PCI.
 *                  The board must use the PCI_BOOT pin to control this.
 *
 * @return Zero on success
 */
static int pcie_reset(int stop_core __attribute__ ((unused)))
{
	uint32_t reg = pcie_read_csr(RFU_GLOBAL_SW_RST);

	pcie_write_csr(RFU_GLOBAL_SW_RST, reg & RFU_SW_RESET_MASK);
	return 0;
}

static int pcie_set_secure_access(int secure  __attribute__ ((unused)))
{
	return 0;
}

/**
 * Return the Processor ID of the OcteonTX. This should be identical
 * to the value found in the COP0 PRID register
 *
 * @return Processor ID
 */
static uint32_t pcie_get_model(void)
{
	return mrvl_pci_model;
}

static int pcie_is_mem_ready(void)
{
	/* Check to make sure a DDR interface is enabled */
	uint32_t reg = pcie_read_csr(JTAG_DEVICE_ID_REG);
	return MRVL_JTAG_MFG_ID == GET_MANUFACTURER_ID(reg);
}

static uint64_t pcie_get_bootcmd_base(void)
{
	return PCI_BAR_REMOTE_ADDR[2] + BOOTCM_BASE_BAR2_OFFSET;
}


const cavm_remote_funcs_t pcie_funcs = {
	.open = pcie_open,
	.close = pcie_close,

	.lock = cavm_remote_default_lock,
	.unlock = cavm_remote_default_unlock,

	.read_csr = pcie_read_csr,
	.write_csr = pcie_write_csr,
	.read_csr32 = pcie_read_csr32,
	.write_csr32 = pcie_write_csr32,
	.read_mem = pcie_read_mem,
	.write_mem = pcie_write_mem,
	.get_model = pcie_get_model,
	.reset = pcie_reset,
	.is_ready = pcie_is_mem_ready,
	.get_bootcmd_base = pcie_get_bootcmd_base,
	.start_cores = pcie_start_cores,
	.stop_cores = pcie_stop_cores,
	.get_running_cores = pcie_get_running_cores,
	.set_secure_access = pcie_set_secure_access,
};
