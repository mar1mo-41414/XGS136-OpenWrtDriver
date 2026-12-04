/***********************license start************************************
 * Copyright (c) 2003-2017 Cavium Inc. (support@cavium.com). All rights
 * reserved.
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
 *     * Neither the name of Cavium Inc. nor the names of
 *       its contributors may be used to endorse or promote products
 *       derived from this software without specific prior written
 *       permission.
 *
 * TO THE MAXIMUM EXTENT PERMITTED BY LAW, THE SOFTWARE IS PROVIDED "AS IS"
 * AND WITH ALL FAULTS AND CAVIUM NETWORKS MAKES NO PROMISES, REPRESENTATIONS
 * OR WARRANTIES, EITHER EXPRESS, IMPLIED, STATUTORY, OR OTHERWISE, WITH
 * RESPECT TO THE SOFTWARE, INCLUDING ITS CONDITION, ITS CONFORMITY TO ANY
 * REPRESENTATION OR DESCRIPTION, OR THE EXISTENCE OF ANY LATENT OR PATENT
 * DEFECTS, AND CAVIUM SPECIFICALLY DISCLAIMS ALL IMPLIED (IF ANY) WARRANTIES
 * OF TITLE, MERCHANTABILITY, NONINFRINGEMENT, FITNESS FOR A PARTICULAR
 * PURPOSE, LACK OF VIRUSES, ACCURACY OR COMPLETENESS, QUIET ENJOYMENT, QUIET
 * POSSESSION OR CORRESPONDENCE TO DESCRIPTION.  THE ENTIRE RISK ARISING OUT
 * OF USE OR PERFORMANCE OF THE SOFTWARE LIES WITH YOU.
 *
 *
 * For any questions regarding licensing please contact marketing@cavium.com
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

#define MAX_PCIE_PORTS  4

/* 0 .. 3 */
#define SLI_IDX         0
/* 0 .. 0 */
#define DPI_IDX		0
/* 0 .. 15 */
#define PCI_STREAM      0


#define CAVM_PCI_CFG01      0x0004ull
#define PCI_ACCESS_TIMEOUT_NS	20000000000ULL	/* 20 seconds */

static const uint32_t  CAVM_PCI_IDS[] = { 0xa300, /* CN83XX */
					  0xb200, /* CN96XX */
					  0xb300, /* CN95XX */
					  0xb400, /* F95N */
					  0xb600, /* F95O */
					  0xb100, /* CN98XX */
					  0x3380, /* CN3380_250SV */
					  /* 0xb700, */ /* CNP1XXX */
					  0
};

static uint32_t cavm_pci_bar0_size    = 0;    /* Size of the BAR0 memory mapped region */
static uint64_t cavm_pci_bar0_address = 0;    /* Physical address of the BAR0 region */
static uint8_t *   cavm_pci_bar0_ptr     = NULL; /* Virtual address of the BAR0 region */
static uint32_t cavm_pci_bar1_size    = 0;    /* Size of the BAR1 memory mapped region */
static uint64_t cavm_pci_bar1_address = 0;    /* Physical address of the BAR1 region */
static uint8_t *   cavm_pci_bar1_ptr     = NULL; /* Virtual address of the BAR1 region */
static uint32_t cavm_pci_bar2_size    = 0;    /* Size of the BAR2 memory mapped region */
static uint64_t cavm_pci_bar2_address = 0;    /* Physical address of the BAR2 region */
static uint8_t *   cavm_pci_bar2_ptr     = NULL; /* Virtual address of the BAR2 region */
static uint32_t cavm_pci_model        = 0;    /* OcteonTX model we're connected to */
static uint32_t cavm_pcie_port        = 0;    /* OcteonTX PCIe port to use */
static cavm_remote_map_cookie_t bar0_cookie;
static cavm_remote_map_cookie_t bar1_cookie;
static cavm_remote_map_cookie_t bar2_cookie;
static uint64_t cavm_pci_bar0_bar1_index;
static uint64_t cavm_pci_bar0_bar4_index;
static int cavm_pci_bar0_win_rd_addr;
static int cavm_pci_bar0_win_rd_data;
static int cavm_pci_bar0_win_wr_addr;
static int cavm_pci_bar0_win_wr_data;
static int cavm_pci_bar0_win_wr_data;
static int cavm_pci_bar0_win_wr_mask;
static int cavm_pci_secure_access;
static int is_tx2;                            /* Set if OcteonTX2 or later */

#define READ32(x)   (*(volatile uint32_t*)(x))
#define READ64(x)   (*(volatile uint64_t*)(x))
#define WRITE32(x, v)  *(volatile uint32_t *)(x) = (v)
#define WRITE64(x, v)  *(volatile uint64_t *)(x) = (v)

#define READ_BAR0_REG32(x)        (le32toh(READ32(cavm_pci_bar0_ptr + (x))))
#define READ_BAR0_REG64(x)        (le64toh(READ64(cavm_pci_bar0_ptr + (x))))
#define WRITE_BAR0_REG32(x, v)    WRITE32(cavm_pci_bar0_ptr + (x), htole32(v))
#define WRITE_BAR0_REG64(x, v)    WRITE64(cavm_pci_bar0_ptr + (x), htole64(v))

static void pci_lib_error(char *msg, ...)
{
    va_list args;
    va_start(args, msg);
    cavm_remote_output_arg(-1, 1, msg, args);
    va_end(args);
    exit(1);
}

static int pci_init_device(struct pci_dev *d)
{
    uint16_t cmd;
    uint64_t addr;
    unsigned i;

    /* We need to strip off the lower 3 flag bits */
    cavm_pci_bar0_address = d->base_addr[0] & 0xfffffffffffffff0ull;
    cavm_pci_bar1_address = d->base_addr[2] & 0xfffffffffffffff0ull;
    cavm_pci_bar2_address = d->base_addr[4] & 0xfffffffffffffff0ull;

    cavm_pci_bar1_size = d->size[2];
    cavm_pci_bar0_size = d->size[0];
    cavm_pci_bar2_size = d->size[4];

    /* Enable device */
    cmd = pci_read_word(d, PCI_COMMAND);
    cmd |= PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER;
    pci_write_word(d, PCI_COMMAND, cmd);

    /* Rewrite BARs if necessary */
	for (i = 0; i < 3; i ++) {
	    addr = pci_read_long(d, PCI_BASE_ADDRESS_1 + 8 * i);
	    addr <<= 32;
	    addr |= pci_read_long(d, PCI_BASE_ADDRESS_0 + 8 * i);
	    if (addr != d->base_addr[2*i]) {
		cavm_remote_debug(1, "Rewriting BAR %d (%lx %lx)\n", i, addr,
				  d->base_addr[2*i]);
		pci_write_long(d, PCI_BASE_ADDRESS_1 + 8 * i, d->base_addr[2*i] >> 32);
		pci_write_long(d, PCI_BASE_ADDRESS_0 + 8 * i, d->base_addr[2*i]);
	    }
	}

    /* Use the PCI ID to figure out which OcteonTX we are talking to. Note that
     * the actual pass number will be read later after the mmaps are setup */
    if (d->device_id != 0x3380)
        remote_status.model = (d->device_id >> 4) | 0x430f0000;
    else
        remote_status.model = 0x430f0b20;

    cavm_remote_debug(1, "Found OcteonTX on bus %d in slot %d. BAR0=0x%08llx[0x%x], BAR1=0x%08llx[0x%x], BAR2=0x%08llx[0x%x]\n",
		d->bus, d->dev,
		(unsigned long long)cavm_pci_bar0_address, cavm_pci_bar0_size,
		(unsigned long long)cavm_pci_bar1_address, cavm_pci_bar1_size,
		(unsigned long long)cavm_pci_bar2_address, cavm_pci_bar2_size);

    return 0;
}

/**
 * Find an OcteonTX on the PCI bus and setup the BAR0 and BAR1
 * addresses. Use the parameter device to control which OcteonTX
 * is used.
 *
 * @param device OcteonTX device to use. Zero for the first device, one for
 *               the second, etc.
 * @return Zero on success
 */
static int pci_get_device(int device)
{
    struct pci_access *pacc;
    struct pci_filter filter;
    struct pci_dev *d;

    pacc = pci_alloc();
    pacc->error = pci_lib_error;
    pci_filter_init(pacc, &filter);
    filter.vendor = 0x177d; /* Cavium */
    pci_init(pacc);
    pci_scan_bus(pacc);

    for (d = pacc->devices; d; d = d->next) {
        int index;

        if (!pci_filter_match(&filter, d))
            continue;

        /* Loop through our PCI ID list and look for a match */
        index = 0;
        while (CAVM_PCI_IDS[index] && (d->device_id != CAVM_PCI_IDS[index]))
            index++;
        /* If no match was found go read a new line */
        if (CAVM_PCI_IDS[index] == 0)
        {
            cavm_remote_debug(1, "PCI ID 0x%08x not recognized\n", d->device_id);
            continue;
        }

        cavm_remote_debug(2, "CAVM PCI ID[%d]: 0x%x\n", index, CAVM_PCI_IDS[index]);
        is_tx2 = (CAVM_PCI_IDS[index] >= 0xb000) || (CAVM_PCI_IDS[index] == 0x3380);
        pci_fill_info(d, PCI_FILL_IDENT | PCI_FILL_BASES | PCI_FILL_SIZES);

        cavm_remote_debug(1, "%04x:%02x:%02x.%x PCI ID 0x%04x%4x is an OcteonTX. BAR0=0x" PCIADDR_T_FMT "[0x" PCIADDR_T_FMT "] BAR1=0x" PCIADDR_T_FMT "[0x" PCIADDR_T_FMT "] BAR2=0x" PCIADDR_T_FMT "[0x" PCIADDR_T_FMT "]\n",
                d->domain, d->bus, d->dev, d->func, d->vendor_id, d->device_id,
                d->base_addr[0], d->size[0],
                d->base_addr[2], d->size[2],
                d->base_addr[4], d->size[4]);

        /* We found an OcteonTX and read the location of its bar registers. If
            this is the device number we want we can stop searching */
        if (device == 0)
        {
            int ret = pci_init_device(d);

            pci_cleanup(pacc);

            return ret;
        }
        else
        {
            cavm_remote_debug(1, "Looking for the next OcteonTX device\n");
            device--;
        }
    }

    pci_cleanup(pacc);

    return -1;
}


/**
 * The normal memcpy() tends to do 1 byte at a time for 4 byte
 * and 8 byte sizes on some machines. Since we are copying over
 * the PCI bus, optimized size accesses can be much more
 * important. This function attempts to use larger transfers
 * whenever possible.
 *
 * @param dest   Destination of copy
 * @param src    Source of copy
 * @param length Number of bytes to transfer
 */
static void fast_memcpy(void *dest, const void *src, unsigned long length)
{
    /* Cast void pointers to chars so compiler won't complain about
        incrementing void pointers */
    uint8_t *dptr = (uint8_t*)dest;
    uint8_t *sptr = (uint8_t*)src;

    /* Only attempt 128bit copies if everything is aligned. This copy
        works well on OcteonTX as a host, firing 2 IO loads at once */
    if (!((unsigned long)dptr&0xf) && !((unsigned long)sptr&0xf))
    {
        while (length >= 16)
        {
            uint64_t tmp1 = READ64(sptr);
            uint64_t tmp2 = READ64(sptr+8);
            WRITE64(dptr, tmp1);
            WRITE64(dptr+8, tmp2);
            dptr+=16;
            sptr+=16;
            length-=16;
        }
    }

    /* Only attempt 64bit copies if everything is aligned */
    if (!((unsigned long)dptr&7) && !((unsigned long)sptr&7))
    {
        while (length >= 8)
        {
            WRITE64(dptr, READ64(sptr));
            dptr+=8;
            sptr+=8;
            length-=8;
        }
    }
    /* Only attempt 32bit copies if everything is aligned */
    if (!((unsigned long)dptr&3) && !((unsigned long)sptr&3))
    {
        while (length >= 4)
        {
            WRITE32(dptr, READ32(sptr));
            dptr+=4;
            sptr+=4;
            length-=4;
        }
    }
    /* Copy everything that is left using the normal memcpy */
    if (length)
        memcpy(dptr, sptr, length);
}

/**
 * Setup BAR1 index register zero to access the supplied
 * address.
 *
 * @param address OcteonTX physical memory address to access.
 */
static void pci_bar1_setup(uint64_t address)
{
    cavm_pemx_bar1_indexx_t bar1_entry;

    bar1_entry.u            = 0;            /* Unused fields should be zero */
    bar1_entry.s.addr_idx   = address>>22;  /* Physical memory address in 4MB pages */
    // FIXME: endianness support
    //bar1_entry.s.end_swp    = 1;            /* 1=little endian order */
    bar1_entry.s.addr_v     = 1;            /* Valid */

    cavm_remote_write_csr(cavm_pci_bar0_bar1_index, bar1_entry.u);
    cavm_remote_read_csr(cavm_pci_bar0_bar1_index);
}

static void pci_bar4_setup(uint64_t address)
{
    cavm_pemx_bar4_indexx_t bar4_entry;

    bar4_entry.u	= 0;	/* Unused fields should be zero */
    bar4_entry.s.addr_idx = address >> 22;
    bar4_entry.s.addr_v = 1;
    cavm_remote_write_csr(cavm_pci_bar0_bar4_index, bar4_entry.u);
    cavm_remote_read_csr(cavm_pci_bar0_bar4_index);
}

void smmu_secure_stream(unsigned smmu, unsigned stream, int secure)
{
    if (!is_tx2) {
	uint32_t ssdr = cavm_remote_read_csr32(CAVM_SMMUX_SSDRX(smmu, stream/32));
	if (secure)
	    ssdr &= ~(1 << (stream % 32));
	else
	    ssdr |= (1 << (stream % 32));
	cavm_remote_write_csr32(CAVM_SMMUX_SSDRX(smmu, stream/32), ssdr);
	ssdr = cavm_remote_read_csr32(CAVM_SMMUX_SSDRX(smmu, stream/32));
    } else {
#if 0
	union cavm_ecamx_domx_const domx_const;
	union cavm_ecamx_const ecamx_const;
	union cavm_pccpf_xxx_vsec_ctl vsec_ctl;
	unsigned domain = stream >> 16;
	unsigned bus = (stream >> 8) & 0xff;
	unsigned dev = (stram >> 3) & 0x1f;
	int iobn_nr;
	uint64_t config_base;
	int i;

	/* TODO: There are TWO functions: 0 and 1! */
	/* TODO: Use defines */
	if (cavm_is_model(OCTEONTX_CN96XX) || cavm_is_model(OCTEONTX_CNF95XX)) {
	    config_base = octeontx_calc_ecam_config_addr(0, 1, 0xb, 0);
	} else {
	    printf("%s: Error: octeontx2 model not supported yet!\n", __func__);
	}
	vsec_ctl.u = cavm_remote_read_csr32(CAVM_PCCPF_XXX_VSEC_CTL + config_base);
	iobn_nr = vsec_ctl.s.inst_num;

	ecamx_const.u = cavm_remote_read_csr(CAVM_ECAMX_CONST(0));
	if (domain >= ecamx_const.s. domains) {
	    printf("%s: Error: domain %d out of range of 0..%u\n", __func__,
		   domain, ecamx_const.s.domains - 1);
	    return;
	}
	domx_const.u = cavm_remote_read_csr(CAVM_ECAMX_DOMX_CONST(0, domain));
	if (!domx_const.s.pres) {
	    printf("%s: Error: domain %d is not present\n", __func__, domain);
	    return;
	}
	/* Set access to all RSL areas TODO: is this needed? */
	for (i = 0; i < 256; i++)
	    cavm_remote_write_csr(CAVM_IOBNX_RSLX_STREAMS(iobnr, i),
				  secure ? 0 : 3);
	cavm_remote_write_csr(CAVM_IOBNX_DOMX_BUSX_STREAMS(iob_nr, domain, bus),
			      secure ? 0 : 3);
	cavm_remote_write_csr(CAVM_IOBN_DOMX_DEVX_STREAMS(iob_nr, domain, dev),
			      secure ? 0 : 3);
#else
    printf("%s: Error: OcteonTX2 secure access controlled via ROM\n", __func__);
#endif
    }
}

static void pci_setup_target(void)
{
    unsigned stream;

	/* If this is updated, also update the NevoX remote layer. */

    /* TODO: Streams are totally different on OcteonTX2.  On OcteonTX,
     * the stream ID is equal to:
     * min((PCI_requestor_id<15:0> + PEM(0..3)_CTL_STREAM[EPSBBASE]),
     *     PEM(0..3)_CTL_STREAM[EPSBMAX]).
     *
     * On OcteonTX2, however, the stream ID is equal to:
     * concatenate(PCIERC_domain, PCI_requestor_id<15:0>)
     *
     * For CN96XX the EP domains are 3-6.
     */

    if (!is_tx2) {
	cavm_pemx_ctl_stream_t ctl_stream;

	ctl_stream.u = cavm_remote_read_csr(CAVM_PEMX_CTL_STREAM(cavm_pcie_port));

	stream = PCI_STREAM + ctl_stream.s.epsbbase;
	smmu_secure_stream(0, stream, cavm_pci_secure_access);

	// FIXME: what is this?? Required to write to memory
	// For PEM 0 stream is 0xc8, need to mark 0xe8
	// For PEM 2 stream is 0xd8, need to mark 0xf8
	smmu_secure_stream(0, stream + 0x20, cavm_pci_secure_access);
    }
#if 0
    else if (cavm_is_model(OCTEONTX_96XX) || cavm_is_model(OCTEONTX_CNF95XX)) {
	/* TODO: Is this all we need for the EP PEM? */
	stream = cavm_pcie_port << 16;
	smmu_secure_stream(0, stream, cavm_pci_secure_access);
    }
    else {
	printf("%s: Error: OcteonTX2 model not yet supported!\n", __func__);
    }
#endif
}


/**
 * Called when cavm_remote_open() is called using a remote spec
 * for PCI.
 *
 * @param remote_spec
 *               String specification of the remote to connect to.
 *
 * @return Zero on success, negative on failure.
 */
static int pci_open(const char *remote_spec)
{
    int device = 0;
    uint64_t start_time;

    cavm_remote_default_lock_init(remote_spec);

    /* If the spec contains a device number, then read it */
    if (remote_spec[3] == ':')
        device = atoi(remote_spec + 4);

    /* Check if the environment variable CAVM_PCI_DEVICE is set. It is
        treated as an override for the passed device number. This is to
        maintain backwards compatability with the old PCI utilites. The new
        remote spec should be used instead */
    const char *pci_device_str = getenv("CAVM_PCI_DEVICE");
    if (pci_device_str)
    {
        device = atoi(pci_device_str);
        if (device < 0) device = 0;
        if (device > 20) device = 20;
    }
    cavm_remote_debug(3, "Searching for device %d\n", device);

    /* Find the OcteonTX and get its memory mapped region addresses */
    if (pci_get_device(device))
        return -1;

    /* Map BAR0 */
    cavm_remote_debug(3, "Mapping BAR 0\n");
    cavm_pci_bar0_ptr = cavm_remote_map(cavm_pci_bar0_address,
					cavm_pci_bar0_size, &bar0_cookie);
    if (!cavm_pci_bar0_ptr)
        return -1;

    /* Map BAR1 */
    cavm_remote_debug(3, "Mapping BAR 1, bar address: 0x%lx, size: 0x%x\n",
			  cavm_pci_bar1_address, cavm_pci_bar1_size);
    cavm_pci_bar1_ptr = cavm_remote_map(cavm_pci_bar1_address,
					    cavm_pci_bar1_size, &bar1_cookie);
    if (!cavm_pci_bar1_ptr)
	return -1;

    /* Map BAR2 */
    cavm_pci_bar2_ptr = cavm_remote_map(cavm_pci_bar2_address,
					cavm_pci_bar2_size, &bar2_cookie);
    if (!cavm_pci_bar2_ptr)
        return -1;

    /* Warning: This function can't use CAVM_IS_MODEL as cavm_pci_model
        isn't fully setup yet. A call to cavm_remote_get_model() will cause
        it to cache the wrong value */
    /* Note that it also may take some time until the PCI bus becomes available */
    start_time = timing_get_clock();
    do {
	if (!is_tx2)
	    cavm_pcie_port = READ_BAR0_REG64(CAVM_SLIX_MAC_NUMBERX(0, SLI_IDX));
	else
	    cavm_pcie_port = READ_BAR0_REG64(CAVM_SDPX_MAC_NUMBER(0) & 0xFFFFFFU);
    } while (((cavm_pcie_port & 0xffffff) == 0xffffff) &&
	     (timing_get_clock() - start_time < PCI_ACCESS_TIMEOUT_NS));

    if ((cavm_pcie_port & 0xFFFFFFF) == 0xFFFFFF)
    {
	cavm_remote_debug(1, "Cannot access PCIe device\n");
	return -1;
    }

    /* PCIe MAC number is in lower 8-bits */
    cavm_pcie_port &= 0xff;
    cavm_remote_debug(1, "PCIe port index %d\n", cavm_pcie_port);
    if (!is_tx2)
    {
	cavm_pci_bar0_bar1_index = CAVM_PEMX_BAR1_INDEXX(cavm_pcie_port, PCI_STREAM);
	cavm_pci_bar0_win_rd_addr = CAVM_SLIX_WIN_RD_ADDRX(0, SLI_IDX);
	cavm_pci_bar0_win_rd_data = CAVM_SLIX_WIN_RD_DATAX(0, SLI_IDX);
	cavm_pci_bar0_win_wr_addr = CAVM_SLIX_WIN_WR_ADDRX(0, SLI_IDX);
	cavm_pci_bar0_win_wr_data = CAVM_SLIX_WIN_WR_DATAX(0, SLI_IDX);
	cavm_pci_bar0_win_wr_mask = CAVM_SLIX_WIN_WR_MASKX(0, SLI_IDX);
    }
    else
    {
	/* TODO: Double check the PCI stream! */
	cavm_pci_bar0_bar4_index = CAVM_PEMX_BAR4_INDEXX(cavm_pcie_port,
							 PCI_STREAM);
	cavm_pci_bar0_win_rd_addr = CAVM_SDPX_WIN_RD_ADDR(0);
	cavm_pci_bar0_win_rd_data = CAVM_SDPX_WIN_RD_DATA(0);
	cavm_pci_bar0_win_wr_addr = CAVM_SDPX_WIN_WR_ADDR(0);
	cavm_pci_bar0_win_wr_data = CAVM_SDPX_WIN_WR_DATA(0);
	cavm_pci_bar0_win_wr_mask = CAVM_SDPX_WIN_WR_MASK(0);
    }

    remote_status.model = cavm_remote_read_csr(CAVM_DBGX_MIDR_EL1(0));
    cavm_remote_debug(1, "Detected MIDR %08x\n", cavm_remote_get_model());

    pci_setup_target();

    if (1) {
	cavm_pemx_bar_ctl_t bar_ctl;
	bar_ctl.u = cavm_remote_read_csr(CAVM_PEMX_BAR_CTL(cavm_pcie_port));
	bar_ctl.s.bar2_enb = 1;
	if (is_tx2)
	    bar_ctl.s.bar4_enb = 1;
	cavm_remote_write_csr(CAVM_PEMX_BAR_CTL(cavm_pcie_port), bar_ctl.u);
    }


    return 0;
}


/**
 * Called when cavm_remote_close() is called.
 */
static void pci_close(void)
{
#if 0
    if (cavm_remote_debug_handler_is_installed() &&
        cavm_remote_mem_access_ok())
        cavm_remote_debug_handler_remove();
#endif
    if (1) {
	cavm_pemx_bar_ctl_t bar_ctl;
	bar_ctl.u = cavm_remote_read_csr(CAVM_PEMX_BAR_CTL(cavm_pcie_port));
	bar_ctl.s.bar2_enb = 0;
	if (is_tx2)
	    bar_ctl.s.bar4_enb = 0;
	cavm_remote_write_csr(CAVM_PEMX_BAR_CTL(cavm_pcie_port), bar_ctl.u);
    }

    cavm_remote_unmap(&bar0_cookie);
    cavm_pci_bar0_ptr = NULL;

    cavm_remote_unmap(&bar1_cookie);
    cavm_pci_bar1_ptr = NULL;

    cavm_remote_unmap(&bar2_cookie);
    cavm_pci_bar2_ptr = NULL;
}

/* FIXME: this should be part of CSRs API */
static inline uint64_t CAVM_SLI_BAR_E_SLIX_PF_BAR0(unsigned long a)
{
    if (cavm_is_model(OCTEONTX_CN81XX))
	return CAVM_SLI_BAR_E_SLIX_PF_BAR0_CN81XX(0);
    if (cavm_is_model(OCTEONTX_CN83XX))
	return CAVM_SLI_BAR_E_SLIX_PF_BAR0_CN83XX(0);
    __cavm_csr_fatal("CAVM_SLI_BAR_E_SLIX_PF_BAR0", 1, a, 0, 0, 0, 0, 0);
    return 0;
}
static inline uint64_t CAVM_SLI_BAR_E_SLIX_PF_BAR0_SIZE(unsigned long a)
{
    if (cavm_is_model(OCTEONTX_CN81XX))
	return CAVM_SLI_BAR_E_SLIX_PF_BAR0_CN81XX_SIZE;
    if (cavm_is_model(OCTEONTX_CN83XX))
	return CAVM_SLI_BAR_E_SLIX_PF_BAR0_CN83XX_SIZE;
    __cavm_csr_fatal("CAVM_SLI_BAR_E_SLIX_PF_BAR0_SIZE", 1, a, 0, 0, 0, 0, 0);
    return 0;
}

static inline uint64_t CAVM_DPI_BAR_E_DPIX_PF_BAR0(unsigned long a)
{
    return CAVM_DPI_BAR_E_DPIX_PF_BAR0_CN9(0);
}

static inline uint64_t CAVM_DPI_BAR_E_DPIX_PF_BAR0_SIZE(unsigned long a)
{
    return CAVM_DPI_BAR_E_DPIX_PF_BAR0_CN9_SIZE;
}

/**
 * Read a 64bit CSR over PCI/PCIe
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 *
 * @return 64bit value of the CSR
 */
static uint64_t pci_read_csr(uint64_t physical_address)
{
    if (is_tx2) {
	uint64_t dpi_addr = physical_address - CAVM_DPI_BAR_E_DPIX_PF_BAR0(0) - 0x80000000;

	/* The DPI CSRs are accessed directly using external address. */
	if (dpi_addr < cavm_pci_bar0_size) {
	    cavm_remote_debug(3, "Acessing DPI reg at %" PRIx64 "\n", dpi_addr);

	    return READ_BAR0_REG64(dpi_addr);
	}
    } else {
	uint64_t sli_addr = physical_address - CAVM_SLI_BAR_E_SLIX_PF_BAR0(0) - 0x80000000;

	/* The SLI CSRs are accessed directly using external address. */
	if (sli_addr < cavm_pci_bar0_size) {
	    cavm_remote_debug(3, "Acessing SLI reg at %" PRIx64 "\n", sli_addr);

	    return READ_BAR0_REG64(sli_addr);
	}
    }
    /* set read width */
    if (is_tx2)
	physical_address |= 3ull << 53; /* read 8 bytes */
    else
	physical_address |= 3ull << 49; /* read 8 bytes */

    physical_address |= 1ull << 63; /* secure */

    WRITE_BAR0_REG64(cavm_pci_bar0_win_rd_addr, physical_address);
    READ_BAR0_REG64(cavm_pci_bar0_win_rd_addr);

    return READ_BAR0_REG64(cavm_pci_bar0_win_rd_data);
}

/**
 * Write a 64bit CSR over PCI/PCIe
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 * @param value  Value to write
 */
static void pci_write_csr(uint64_t physical_address, uint64_t value)
{
    if (is_tx2) {
	uint64_t dpi_addr = physical_address - CAVM_DPI_BAR_E_DPIX_PF_BAR0(0) - 0x80000000;

	/* The DPI CSRs are accessed directly using external address. */
	if (dpi_addr < cavm_pci_bar0_size) {
	    cavm_remote_debug(3, "Acessing DPI reg at %" PRIx64 "\n", dpi_addr);

	    WRITE_BAR0_REG64(dpi_addr, value);
	    return;
	}
    } else {
	uint64_t sli_addr = physical_address - CAVM_SLI_BAR_E_SLIX_PF_BAR0(0) - 0x80000000;

	/* The SLI CSRs are accessed directly using external address. */
	if (sli_addr < cavm_pci_bar0_size) {
	    cavm_remote_debug(3, "Acessing SLI reg at %" PRIx64 "\n", sli_addr);

	    WRITE_BAR0_REG64(sli_addr, value);
	    return;
	}
    }
    WRITE_BAR0_REG64(cavm_pci_bar0_win_wr_mask, 0xff);
    physical_address |= 1ull << 63; /* secure */

    WRITE_BAR0_REG64(cavm_pci_bar0_win_wr_addr, physical_address);
    READ_BAR0_REG64(cavm_pci_bar0_win_wr_addr);

    WRITE_BAR0_REG64(cavm_pci_bar0_win_wr_data, value);
}


/**
 * Read a 32bit CSR over PCI/PCIe
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 *
 * @return 32bit value of the CSR
 */
static uint32_t pci_read_csr32(uint64_t physical_address)
{
    int shift;

    if (is_tx2) {
	uint64_t dpi_addr = physical_address - CAVM_DPI_BAR_E_DPIX_PF_BAR0(0) - 0x80000000;
	/* The DPI CSRs are accessed directly using external address. */
	if (dpi_addr < cavm_pci_bar0_size) {
	    cavm_remote_debug(3, "Acessing DPI reg at %" PRIx64 "\n", dpi_addr);

	    return READ_BAR0_REG32(dpi_addr);
	}
    } else {
	uint64_t sli_addr = physical_address - CAVM_SLI_BAR_E_SLIX_PF_BAR0(0) - 0x80000000;
	/* The SLI CSRs are accessed directly using external address. */
	if (sli_addr < cavm_pci_bar0_size) {
	    cavm_remote_debug(3, "Acessing SLI reg at %" PRIx64 "\n", sli_addr);

	    return READ_BAR0_REG32(sli_addr);
	}
    }
    /* This is the specific for the 32-bit PCI remote reads. The data will
     * be returned as 64-bit and data will be aligned to 64-bit
     * address. For instance if the address to read will be 0x04 and
     * the 0x0000000100000002 value is returned, then 0x00000001 will be
     * for the 0x04 address.
     * Also the physical address can't be aligned to 64-bit. The reason
     * for it is that to read some of the CSRs properly the correct
     * address should be used, otherwise the incorrect value will be
     * returned. */
    shift = 0;
    if (physical_address & 0x4)
	shift = 32;
    /* set read width */
    physical_address |= 2ull << 49; /* read 4 bytes */
    physical_address |= 1ull << 63; /* secure */

    WRITE_BAR0_REG64(cavm_pci_bar0_win_rd_addr, physical_address);
    READ_BAR0_REG64(cavm_pci_bar0_win_rd_addr);

    return (READ_BAR0_REG64(cavm_pci_bar0_win_rd_data) >> shift);
}


/**
 * Write a 32bit CSR over PCI/PCIe
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 * @param value  Value to write
 */
static void pci_write_csr32(uint64_t physical_address, uint32_t value)
{
    if (is_tx2) {
	uint64_t dpi_addr = physical_address - CAVM_DPI_BAR_E_DPIX_PF_BAR0(0) - 0x80000000;

	/* The DPI CSRs are accessed directly using external address. */
	if (dpi_addr < cavm_pci_bar0_size) {
	    cavm_remote_debug(3, "Acessing DPI reg at %" PRIx64 "\n", dpi_addr);

	    WRITE_BAR0_REG32(dpi_addr, value);
	    return;
	}
    } else {
	uint64_t sli_addr = physical_address - CAVM_SLI_BAR_E_SLIX_PF_BAR0(0) - 0x80000000;

	/* The SLI CSRs are accessed directly using external address. */
	if (sli_addr < cavm_pci_bar0_size) {
	    cavm_remote_debug(3, "Acessing SLI reg at %" PRIx64 "\n", sli_addr);

	    WRITE_BAR0_REG32(sli_addr, value);
	    return;
	}
    }
    WRITE_BAR0_REG64(cavm_pci_bar0_win_wr_mask,
		     (physical_address & 4) ? 0xf0 : 0x0f);
    physical_address |= 1ull << 63; /* secure */

    WRITE_BAR0_REG64(cavm_pci_bar0_win_wr_addr, physical_address &~0x7ull);
    READ_BAR0_REG64(cavm_pci_bar0_win_wr_addr);

    WRITE_BAR0_REG64(cavm_pci_bar0_win_wr_data,
		     (physical_address & 4) ? (((uint64_t)value) << 32) : value);
    READ_BAR0_REG64(cavm_pci_bar0_win_wr_data);
}

/**
 * Read data from a physical memory address.
 *
 * @param buffer_ptr Buffer to put the data in
 * @param physical_address
 *                   Physical address to read from. Bits 63-38 should be zero.
 * @param length     Length to read in bytes
 */
static void pci_read_mem(void *buffer_ptr, uint64_t physical_address, int length)
{
    char *buffer = (char*)buffer_ptr;
    uint64_t block_mask = (1ull<<22) - 1;
    uint64_t end_address = physical_address + length;
    void *base_ptr = is_tx2 ? cavm_pci_bar2_ptr : cavm_pci_bar1_ptr;
#if 0
    if (end_address < cavm_pci_bar2_size) {
	    cavm_remote_debug(2, "Using BAR2\n");
	    fast_memcpy(buffer_ptr, cavm_pci_bar2_ptr + physical_address, length);
	    return;
    }
#endif
    /* We need to do reads in 4MB aligned chunks. This way we only need to
        mess with one BAR1/BAR4 index register */
    do
    {
	uint8_t *ptr = base_ptr + (physical_address & block_mask);
	if (end_address > (physical_address & ~(uint64_t)block_mask) + block_mask + 1)
	    length = block_mask + 1 - (physical_address & block_mask);
	else
	    length = end_address - physical_address;
	if (is_tx2)
	    pci_bar4_setup(physical_address);
	else
	    pci_bar1_setup(physical_address);
	fast_memcpy(buffer, ptr, length);
	buffer += length;
	physical_address += length;
    } while (physical_address < end_address);
}


/**
 * Write data to a physical memory address
 *
 * @param physical_address
 *                   Physical address to write to. Bits 63-38 should be zero.
 * @param buffer_ptr Buffer containing the data to write
 * @param length     Number of bytes to write
 */
static void pci_write_mem(uint64_t physical_address, const void *buffer_ptr, int length)
{
    char *buffer = (char*)buffer_ptr;
    uint64_t block_mask = (1ull<<22) - 1;
    uint64_t end_address = physical_address + length;
    void *base_ptr = is_tx2 ? cavm_pci_bar2_ptr : cavm_pci_bar1_ptr;

#if 0
    if (end_address < cavm_pci_bar2_size) {
	    cavm_remote_debug(2, "Using BAR2\n");
	    fast_memcpy(cavm_pci_bar2_ptr + physical_address, buffer_ptr, length);
	    return;
    }
#endif
    /* We need to do writes in 4MB aligned chunks. This way we only need to
        mess with one BAR1/BAR4 index register */
    do
    {
	void *ptr = base_ptr + (physical_address & block_mask);
	if (end_address > (physical_address & ~(uint64_t)block_mask) + block_mask + 1)
	    length = block_mask + 1 - (physical_address & block_mask);
	else
	    length = end_address - physical_address;
	if (is_tx2)
	    pci_bar4_setup(physical_address);
	else
	    pci_bar1_setup(physical_address);
	fast_memcpy(ptr, buffer, length);
	buffer += length;
	physical_address += length;
    } while (physical_address < end_address);
}

/**
 * Return the Processor ID of the OcteonTX. This should be identical
 * to the value found in the COP0 PRID register
 *
 * @return Processor ID
 */
static uint32_t pci_get_model(void)
{
    return cavm_pci_model;
}


/**
 * Take the cores in the bit vector out of the debug exception.
 *
 * @param start_mask Cores to start
 */
static void pci_start_cores(uint64_t start_mask)
{
    cavm_rst_pp_power_t pp_power;
    cavm_rst_pp_reset_t pp_reset;

    /* Handle Core 0 in reset as a special case. If core 0 is in reset, interpret
        this as a request to take it out of reset */

    /* Power up cores first */
    pp_power.u = cavm_remote_read_csr(CAVM_RST_PP_POWER);
    if (pp_power.s.gate & start_mask) {
        cavm_remote_debug(1, "Powering up cores.\n");
        pp_power.s.gate &= ~start_mask;
        cavm_remote_write_csr(CAVM_RST_PP_POWER, pp_power.u);
        usleep(2000);
    }

    pp_reset.u = cavm_remote_read_csr(CAVM_RST_PP_RESET);
    if (cavm_is_model(OCTEONTX_CN83XX) && (pp_reset.cn8.rst0 == 1))  {
        if (start_mask & 1) {
            pp_reset.cn8.rst0 = 0;
            cavm_remote_write_csr(CAVM_RST_PP_RESET, pp_reset.u);
	}
        usleep(2000);
    } else if (cavm_is_model(OCTEONTX_CN9XXX) && (pp_reset.cn9.rst & 0x1)) {
        if (start_mask & 1) {
            pp_reset.cn9.rst = 0 ;
            cavm_remote_write_csr(CAVM_RST_PP_RESET, pp_reset.u);
        }
        usleep(2000);
    }
    else
    {
        cavm_remote_debug(1, "Debug handler is unsupported\n");
#if 0
        for (core=0; core<CAVM_MAX_CORES; core++)
            if ((1ull<<core) & start_mask)
            {
                uint64_t base = cavm_remote_debug_handler_get_base(core);
                if (base)
                    cavm_remote_write_mem64(base, 0);
            }
#endif
	return;
    }
}


/**
 * Cause the cores in the stop mask to take a debug exception
 *
 * @param stop_mask Cores to stop
 */
static void pci_stop_cores(uint64_t stop_mask)
{
    cavm_remote_debug(1, "Debug handler is unsupported\n");
#if 0
    if (cavm_remote_mem_access_ok())
        if (cavm_remote_debug_handler_install(CAVM_REMOTE_DEBUG_HANDLER, 0))
            return;
    cavm_remote_write_csr(CAVM_CIU_DINT, stop_mask);
#endif
}


/**
 * Get a mask where each bit represents a running core. If a core
 * is in the debug exception handler, it's bit will be zero.
 *
 * @return Bit set for every running core
 */
static uint64_t pci_get_running_cores(void)
{
    cavm_rst_pp_reset_t pp_reset;
    cavm_rst_pp_available_t pp_available;
    uint64_t mask;

    pp_reset.u = cavm_remote_read_csr(CAVM_RST_PP_RESET);
    pp_available.u = cavm_remote_read_csr(CAVM_RST_PP_AVAILABLE);

    if (cavm_is_model(OCTEONTX_CN83XX) || cavm_is_model(OCTEONTX_CN9XXX))
        mask = pp_reset.u;
    else
    {
        printf("Only OCTEONTX_CN83XX and OCTEONTX2 targets are supported.\n");
        exit(1);
    }

    return pp_available.s.present & ~mask;
}

/**
 * Reset a remote OcteonTX. This performs a full chip soft reset.
 *
 * @param stop_core Attempt to stop core 0 from booting, if possible. This is not
 *                  software controlled for PCI. The board must use the PCI_BOOT
 *                  pin to control this.
 *
 * @return Zero on success
 */
static int pci_reset(int stop_core __attribute__ ((unused)))
{
    cavm_rst_boot_t rst_boot;

    rst_boot.u = cavm_remote_read_csr(CAVM_RST_BOOT);
    rst_boot.s.rboot = stop_core;
    cavm_remote_write_csr(CAVM_RST_BOOT, rst_boot.u);
    if (stop_core)
	    cavm_remote_debug(0, "Setting CAVM for remote boot.\n");

    /* HRM specifies that RST_SOFT_RST should be read before initiating
     ** a reset over PCI */
    if (is_tx2) {
	cavm_remote_write_csr(CAVM_RST_CHIP_DOMAIN_W1S, 1);
    } else {
        cavm_remote_read_csr(CAVM_RST_SOFT_RST);
        cavm_remote_write_csr(CAVM_RST_SOFT_RST, 1);
    }

    /* Delay here to ensure that no accesses to OcteonTX are made
    ** while it is in reset.  1 MS is what CN56XX HRM specifies,
    ** but add some margin. */
    usleep(5000);

    pci_setup_target();

    return 0;
}


static int pci_set_secure_access(int secure)
{
    cavm_pci_secure_access = secure;
    pci_setup_target();

    return 0;
}

static int pci_is_mem_ready(void)
{
	/* Check to make sure a DDR interface is enabled */
	cavm_lmcx_reset_ctl_t lmcx_reset_ctl;

	lmcx_reset_ctl.u = pci_read_csr(CAVM_LMCX_RESET_CTL(0));

	return lmcx_reset_ctl.cn8.ddr3rst;
}

const cavm_remote_funcs_t pci_funcs = {
    .open = pci_open,
    .close = pci_close,

    .lock = cavm_remote_default_lock,
    .unlock = cavm_remote_default_unlock,

    .read_csr = pci_read_csr,
    .write_csr = pci_write_csr,
    .read_csr32 = pci_read_csr32,
    .write_csr32 = pci_write_csr32,
    .read_mem = pci_read_mem,
    .write_mem = pci_write_mem,
    .get_model = pci_get_model,
    .reset = pci_reset,
    .is_ready = pci_is_mem_ready,
    .start_cores = pci_start_cores,
    .stop_cores = pci_stop_cores,
    .get_running_cores = pci_get_running_cores,
    .set_secure_access = pci_set_secure_access,
};
