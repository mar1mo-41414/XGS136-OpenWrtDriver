/**************************************************************************
* Copyright (c) 2021 Marvell.  All rights reserved.
* The following file is subject to the limited use license agreement by
* and between Marvell and you, your employer or other entity on behalf of
* whom you act. In the absence of such license agreement the following file
* is subject to Marvell’s standard Limited Use License Agreement
** **********************license end**************************************/

/*
 * Implementation NOTE: In order to access Octeon BAR4 (for remote mem access),
 * this POC implementation requires the NevoX firmware to enhance its BAR
 * mapping.
 * The following patch must be applied to the NevoX firmware.
 * -- start of patch ----------------------------------------------------------
diff --git a/R5/loader/mpb.c b/R5/loader/mpb.c
index c0d6465..f707474 100755
--- a/R5/loader/mpb.c
+++ b/R5/loader/mpb.c
@@ -882,6 +882,19 @@ void mpb_pcie_flash_utility_setup(enum ucd_hiu_id hiu_id, struct nevo_pcie_ep_li
 	nevo_pcie_ep_mpb_add(ep_link, &me);
 #endif
 
+// map RC BAR base address (used by Octeon remote utils 'mrvl-host-utils').
+#if 1
+	mpb_addr +=0x4000;
+	host_bar = 0x00000000a0000000ULL;
+	mpb_set_match(&me, mpb_addr, 0);
+	mpb_set_remap(&me, host_bar, 0);
+	// IFSEL is not matched/replaced: 0 input is expected
+	// and 0 is output, so fabric routes based on the address.
+	mpb_set_size2(&me, 16*1024, 0, 0xff);
+
+	mpb_enable(&me, 1);
+	nevo_pcie_ep_mpb_add(ep_link, &me);
+#endif
 }
 #endif
 void mpb_pcie_rom_setup(enum ucd_hiu_id hiu_id, struct nevo_pcie_ep_link *ep_link, u64 mpb_addr)
 * -- end of patch ------------------------------------------------------------
 *
 */

/* First, so it can be precompiled */
#include "mrvl-remote-glue.h"

#include <stdio.h>
#include <inttypes.h>
#include <stdlib.h>
#include <stdbool.h>
#include <unistd.h>
#include <endian.h>
#include <pci/pci.h>

#include "mrvl-remote.h"
#include "mrvl-remote-int.h"

#define CAVM_OCTEON_BAR4_RANGE_BITS 22

/* Octeon BAR0 regs are mapped in NevoX 64K BAR @ offset 32K (w/16K range) */
#define CAVM_OCT_BAR0_NEVOX_MPB_OFFSET    0x8000
#define CAVM_OCT_BAR0_NEVOX_MPB_RANGE_MAX 0x4000

/* Octeon BAR4 regs are mapped in NevoX 64K BAR contiguous to Octeon BAR0 regs */
#define CAVM_OCT_BAR4_NEVOX_MPB_OFFSET \
  (CAVM_OCT_BAR0_NEVOX_MPB_OFFSET + CAVM_OCT_BAR0_NEVOX_MPB_RANGE_MAX)
#define CAVM_OCT_BAR4_NEVOX_MPB_RANGE_MAX 0x4000

#define NEVOX_SPI_FLASH_BASE 0x80000000
#define NEVOX_RC_BAR_BASE    0xa0000000

#define MPB_ENTRY_ENABLE 1
#define MPB_IFSEL_MASK   0xff

/* TODO: remove this hard-coding (retrieve values via cfg-space accesses) */
/* hard-coded to NevoX firmware addresses (RC0: 0xa4000000, RC1: 0xc4000000) */
#define NEVOX_RCX_BAR0_ADDR(port) (0xa4000000 + (0x20000000 * (port)))
#define NEVOX_RCX_BAR0_SIZE(port) (0x4000000)
#define NEVOX_RCX_BAR2_ADDR(port) (0xa8000000 + (0x20000000 * (port)))

/*
 * The NevoX BAR2 for mapping Octeon BAR0 is only 64K; of this,
 * only 32K is usable for Octeon.  Therefore, all registers accessed through
 * this BAR must be less than 32K.  The registers accessed across this BAR are:
 *
 *   CAVM_SDPX_WIN_RD_ADDR
 *   CAVM_SDPX_WIN_RD_DATA
 *   CAVM_SDPX_WIN_WR_ADDR
 *   CAVM_SDPX_WIN_WR_DATA
 *   CAVM_SDPX_WIN_WR_MASK
 *
 * So, to accommodate this limitation, the BASE address of the mapping is
 * offset (+) by a value.
 * Similarly, the addresses of the aforementioned registers are offset (-)
 * by the same value.
 *
 * The offset value used is 'NEVOX_OCTEON_MAP_OFF'.
 *
 */
#define NEVOX_OCTEON_MAP_OFF 0x20000

#define NEVOX_RCX_IFSEL(port)     (0x90 + (port))

struct mpb_regs {
	volatile uint32_t match_lsb_and_enable;
	volatile uint32_t match_msb;
	volatile uint32_t match_ifsel;
	volatile uint32_t remap_lsb;
	volatile uint32_t remap_msb;
	volatile uint32_t remap_ifsel;
	volatile uint32_t match_mask_lsb;
	volatile uint32_t match_mask_msb;
	volatile uint32_t match_mask_ifsel;
	volatile uint32_t remap_mask_lsb;
	volatile uint32_t remap_mask_msb;
	volatile uint32_t remap_mask_ifsel;
	volatile uint32_t user;
	volatile uint32_t cache_prot;
	volatile uint32_t rsvd0;
	volatile uint32_t rsvd1;
} __attribute__ ((packed));

static uint64_t nevox_read_csr(uint64_t physical_address);
static void nevox_write_csr(uint64_t physical_address, uint64_t value);

static struct mpb_regs saved_mpb_flash_win, saved_mpb_rc_bar_win;
static struct mpb_regs *mpb_flash_win_ptr = NULL;
static struct mpb_regs *mpb_rc_bar_win_ptr = NULL;

static void nevox_close(void);

/* Virtual address of BAR1 region */
static uint8_t *cavm_nevox_bar1_ptr = NULL;
static cavm_remote_map_cookie_t nevox_bar1_cookie;

static uint8_t *cavm_oct_bar0_ptr = NULL;  /* Virtual address of BAR0 region */
static uint32_t cavm_oct_bar0_size = 0;    /* Size of BAR0 region */
static uint8_t *cavm_oct_bar4_ptr = NULL;  /* Virtual address of BAR4 region */
static uint32_t cavm_oct_bar4_size = 0;    /* Size of BAR4 region */

static uint64_t cavm_oct_bar4_index;
static int cavm_oct_bar0_win_rd_addr;
static int cavm_oct_bar0_win_rd_data;
static int cavm_oct_bar0_win_wr_addr;
static int cavm_oct_bar0_win_wr_data;
static int cavm_oct_bar0_win_wr_mask;

static uint32_t cavm_oct_model = 0;    /* OcteonTX model we're connected to */
static uint32_t cavm_pcie_port = 0;    /* OcteonTX PCIe port to use */
static int cavm_oct_secure_access;

#define OCT_PCI_ACCESS_TIMEOUT_NS 20000000000ULL	/* 20 seconds */

/* 0 .. 15 */
#define OCT_PCI_STREAM      0

#define READ32(x)      (*(volatile uint32_t*)(x))
#define READ64(x)      (*(volatile uint64_t*)(x))
#define WRITE32(x, v)  *(volatile uint32_t *)(x) = (v)
#define WRITE64(x, v)  *(volatile uint64_t *)(x) = (v)

#define READ_BAR0_REG32(x)        (le32toh(READ32(cavm_oct_bar0_ptr + (x))))
#define READ_BAR0_REG64(x)        (le64toh(READ64(cavm_oct_bar0_ptr + (x))))
#define WRITE_BAR0_REG32(x, v)    WRITE32(cavm_oct_bar0_ptr + (x), htole32(v))
#define WRITE_BAR0_REG64(x, v)    WRITE64(cavm_oct_bar0_ptr + (x), htole64(v))

/* Invoked upon application 'exit()' */
static void nevox_cleanup(int status, void *ctx)
{
	nevox_close();
}

/* Used by PCI lib to output message */
static void pci_lib_logmsg(char *msg, ...)
{
	va_list args;
	va_start(args, msg);
	cavm_remote_output_arg(-1, 1, msg, args);
	va_end(args);
	exit(1);
}

static inline uint64_t CAVM_DPI_BAR_E_DPIX_PF_BAR0(unsigned long a)
{
    return CAVM_DPI_BAR_E_DPIX_PF_BAR0_CN9(0);
}

static void nevox_setup_target(void)
{
	unsigned __attribute__ ((unused)) stream;

	/* TBD, as per PCI remote layer */
}

static void nevox_oct_bar4_setup(uint64_t address)
{
	cavm_pemx_bar4_indexx_t bar4_entry;

	bar4_entry.u	= 0;	/* Unused fields should be zero */
	bar4_entry.s.addr_idx = address >> CAVM_OCTEON_BAR4_RANGE_BITS;
	bar4_entry.s.addr_v = 1;
	cavm_remote_write_csr(cavm_oct_bar4_index, bar4_entry.u);
	cavm_remote_read_csr(cavm_oct_bar4_index);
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

/*
 * nevox_windowed_memcpy()
 *
 * Copy to/from the Octeon BAR4.
 *
 * If the NevoX window to the Octeon BAR4 is smaller than the resolution of
 * the Octeon BAR4, then memory operations to/from the Octeon BAR4 must be
 * performed in smaller [NevoX-sized] chunks.
 *
 * It is assumed that the caller will not invoke this function such that the
 * operation crosses a boundary equal to the resolution of the Octeon BAR4.
 * Thus, no consideration of the Octeon BAR4 is performed herein.
 *
 * on entry,
 *   host_buffer:    ptr to host memory
 *   octeon_address: physical address of Octeon memory
 *   host_read:      true = Octeon -> host transfer
 *                   false = host -> Octeon transfer
 *   length:         size of memory transfer in bytes
 */
static void nevox_windowed_memcpy(char *host_buffer, uint64_t octeon_address,
				  bool host_read, size_t length)
{
	uint64_t nevox_blk_msk, nevox_blk_sz, oct_addr, oct_bar4_adj;
	struct mpb_regs *mpb_win_ptr;
	uint64_t end_addr;
	uint8_t *oct_ptr;

	nevox_blk_sz = cavm_oct_bar4_size;
	nevox_blk_msk = nevox_blk_sz - 1;
	oct_addr = octeon_address;
	end_addr = oct_addr + length;

	/* Transfer in chunks aligned to size of NevoX window -> Octeon BAR4 */
	do {
		if (end_addr > (oct_addr & ~nevox_blk_msk) + nevox_blk_sz)
			length = nevox_blk_sz - (oct_addr & nevox_blk_msk);
		else
			length = end_addr - oct_addr;

		/*
		 * Since the NevoX window to the Octeon BAR4 is smaller than
		 * the resolution of the Octeon BAR4, we must adjust the
		 * base address of the Octeon BAR4 mapping.
		 */
		oct_bar4_adj = oct_addr &
			       ((1ull << CAVM_OCTEON_BAR4_RANGE_BITS) - 1);
		oct_bar4_adj &= ~nevox_blk_msk;

		/*
		 * Re-program the NevoX RC BAR MPB entry to correctly map the
		 * NevoX RC -> Octeon BAR4.
		 *
		 * This sets the base [Octeon] address for 'cavm_oct_bar4_ptr'.
		 */
		mpb_win_ptr = mpb_rc_bar_win_ptr;
		mpb_win_ptr->match_lsb_and_enable &= ~MPB_ENTRY_ENABLE;
		mpb_win_ptr->remap_lsb = NEVOX_RCX_BAR2_ADDR(0) + oct_bar4_adj;
		mpb_win_ptr->match_lsb_and_enable |= MPB_ENTRY_ENABLE;

		/* barrier ensures h/w mapping is updated prior to mem access */
		__sync_synchronize();

		oct_ptr = cavm_oct_bar4_ptr + (oct_addr & nevox_blk_msk);

		/* debug instrumentation
		printf("Inner %s: 0x%lx..0x%lx (adj: 0x%08lx)\n",
			host_read ? "read" : "write",
			(long)oct_ptr - (long)cavm_oct_bar4_ptr,
			(long)oct_ptr - (long)cavm_oct_bar4_ptr + length - 1,
			(long)oct_bar4_adj);
		*/

		if (host_read)
			fast_memcpy(host_buffer, oct_ptr, length);
		else
			fast_memcpy(oct_ptr, host_buffer, length);

		host_buffer += length;
		oct_addr += length;
	} while (oct_addr < end_addr);
}

/*
 * returns
 *   0 for success ELSE -error_code
 */
static int nevox_init_device(struct pci_dev *d)
{
	int i, enab, bar_sizes[6], rom_size;
	struct mpb_regs *mpbbaseregs;
	struct mpb_regs *mpb_win_ptr;
	volatile uint32_t *miscregs;
	uint64_t bar_addrs[6];
	uint64_t rom_addr;
	uint64_t start_time;
	uint32_t devid;
	uint16_t cmd;
	size_t off;

	bar_addrs[0] = d->base_addr[0] & ~0xfull;
	bar_sizes[0] = d->size[0];
	bar_addrs[2] = d->base_addr[2] & ~0xfull;
	bar_sizes[2] = d->size[2];
	bar_addrs[4] = d->base_addr[4] & ~0xfull;
	bar_sizes[4] = d->size[4];
	rom_addr = d->rom_base_addr & ~0x1ull;
	rom_size = d->rom_size;

	cavm_remote_debug(1, "Found NevoX on bus %d in slot %d. "
			  "BAR0=0x%08llx[0x%x], BAR1=0x%08llx[0x%x], "
			  "BAR2=0x%08llx[0x%x], ROM=0x%08llx[0x%x]\n",
			  d->bus, d->dev,
			  (long long)bar_addrs[0], bar_sizes[0],
			  (long long)bar_addrs[2], bar_sizes[2],
			  (long long)bar_addrs[4], bar_sizes[4],
			  (long long)rom_addr, rom_size);

	cavm_remote_debug(1, "MPB entries (PCIE EP Master MPB @ "
			  "0xE3E00000)\n");

	cavm_remote_debug(3, "Mapping BAR 1\n");
	cavm_nevox_bar1_ptr = cavm_remote_map(bar_addrs[2], bar_sizes[2],
					      &nevox_bar1_cookie);

	/* PCIE EP Master MPB registers are mapped in NevoX BAR at offset 0. */
	off = 0x0000;
	mpbbaseregs = (void *)cavm_nevox_bar1_ptr + off;

	/* Enable device */
	cmd = pci_read_word(d, PCI_COMMAND);
	cmd |= PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER;
	pci_write_word(d, PCI_COMMAND, cmd);

	mpb_flash_win_ptr = mpb_rc_bar_win_ptr = NULL;

	for (i= 0; (i< 16); i++) {
		enab = !!(mpbbaseregs[i].match_lsb_and_enable &
			  MPB_ENTRY_ENABLE);
		cavm_remote_debug(1, " win %2d: %08x%08x%s\n", i,
				  mpbbaseregs[i].remap_msb,
				  mpbbaseregs[i].remap_lsb,
				  enab ? "" : " [disabled]");
		if (!enab)
			continue;
		if (mpbbaseregs[i].remap_lsb == NEVOX_SPI_FLASH_BASE) {
			mpb_flash_win_ptr = &mpbbaseregs[i];
			cavm_remote_debug(1, "Found SPI flash MPB entry "
					  "at window %d\n", i);
		} else if (mpbbaseregs[i].remap_lsb == NEVOX_RC_BAR_BASE) {
			mpb_rc_bar_win_ptr = &mpbbaseregs[i];
			cavm_remote_debug(1, "Found RC BAR MPB entry "
					  "at window %d\n", i);
		}
	}

	if (mpb_flash_win_ptr)
		saved_mpb_flash_win = *mpb_flash_win_ptr;
	if (mpb_rc_bar_win_ptr)
		saved_mpb_rc_bar_win = *mpb_rc_bar_win_ptr;

	if (!mpb_flash_win_ptr) {
		cavm_remote_debug(1, "Unable to locate MPB window for "
				  "remote register access\n");
		return -ENOENT;
	} else if (!mpb_rc_bar_win_ptr) {
		cavm_remote_debug(1, "Unable to locate MPB window for "
				  "remote memory access\n");
		return -ENOENT;
	} else {
		saved_mpb_flash_win = *mpb_flash_win_ptr;
		saved_mpb_rc_bar_win = *mpb_rc_bar_win_ptr;
	}

	/*
	 * Re-program the NevoX flash MPB entry to map the
	 * NevoX RC -> Octeon BAR0.
	 */
	mpb_win_ptr = mpb_flash_win_ptr;
	mpb_win_ptr->match_lsb_and_enable &= ~MPB_ENTRY_ENABLE;
	mpb_win_ptr->remap_lsb = NEVOX_RCX_BAR0_ADDR(0) + NEVOX_OCTEON_MAP_OFF;
	mpb_win_ptr->remap_ifsel = NEVOX_RCX_IFSEL(0);
	mpb_win_ptr->match_lsb_and_enable |= MPB_ENTRY_ENABLE;

	/* Map [Octeon BAR0] register access in NevoX BAR. */
	off = CAVM_OCT_BAR0_NEVOX_MPB_OFFSET;
	miscregs = (void *)cavm_nevox_bar1_ptr + off;

	/* Here, the 'miscregs' pointer can be used to access the Octeon BAR0 */
	cavm_oct_bar0_ptr = (uint8_t *)miscregs;
	cavm_oct_bar0_size = CAVM_OCT_BAR0_NEVOX_MPB_RANGE_MAX;

	/*
	 * Re-program the NevoX RC BAR MPB entry to map the
	 * NevoX RC -> Octeon BAR4.
	 */
	mpb_win_ptr = mpb_rc_bar_win_ptr;
	mpb_win_ptr->match_lsb_and_enable &= ~MPB_ENTRY_ENABLE;
	mpb_win_ptr->remap_lsb = NEVOX_RCX_BAR2_ADDR(0);
	mpb_win_ptr->remap_ifsel = NEVOX_RCX_IFSEL(0);
	mpb_win_ptr->match_lsb_and_enable |= MPB_ENTRY_ENABLE;

	/* Map [Octeon BAR4] register access in NevoX BAR. */
	off = CAVM_OCT_BAR4_NEVOX_MPB_OFFSET;
	miscregs = (void *)cavm_nevox_bar1_ptr + off;

	/* Here, the 'miscregs' ptr can be used to access the Octeon BAR4 */
	cavm_oct_bar4_ptr = (uint8_t *)miscregs;
	cavm_oct_bar4_size = CAVM_OCT_BAR4_NEVOX_MPB_RANGE_MAX;

	/*
	 * This remote transport layer assumes an Octeon CN98xx connected
	 * to a NevoX.
	 * Hardcode the CN98xx ID so that the following register lookups
	 * will succeed (they invoke cavm_remote_get_model(), which requires
	 * that 'remote_status.model' is set correctly):
	 *
	 *   CAVM_SDPX_WIN_RD_ADDR(0)
	 *   CAVM_SDPX_WIN_RD_DATA(0)
	 *   CAVM_SDPX_WIN_WR_ADDR(0)
	 *   CAVM_SDPX_WIN_WR_DATA(0)
	 *   CAVM_SDPX_WIN_WR_MASK(0)
	 *
	 * Afterwards, the device ID will be read from the Octeon to ensure
	 * that it is actually connected.
	 */

#define MARVELL_OCTEON_CN98XX_DEVICE_ID 0xb100
	devid = MARVELL_OCTEON_CN98XX_DEVICE_ID;
	remote_status.model = (devid >> 4) | 0x430f0000;

	cavm_oct_bar0_win_rd_addr =
		CAVM_SDPX_WIN_RD_ADDR(0) - NEVOX_OCTEON_MAP_OFF;
	cavm_oct_bar0_win_rd_data =
		CAVM_SDPX_WIN_RD_DATA(0) - NEVOX_OCTEON_MAP_OFF;
	cavm_oct_bar0_win_wr_addr =
		CAVM_SDPX_WIN_WR_ADDR(0) - NEVOX_OCTEON_MAP_OFF;
	cavm_oct_bar0_win_wr_data =
		CAVM_SDPX_WIN_WR_DATA(0) - NEVOX_OCTEON_MAP_OFF;
	cavm_oct_bar0_win_wr_mask =
		CAVM_SDPX_WIN_WR_MASK(0) - NEVOX_OCTEON_MAP_OFF;

	devid = cavm_remote_read_csr(CAVM_DBGX_MIDR_EL1(0));
	if (remote_status.model != devid) {
		cavm_remote_debug(1, "Unable to identify Octeon attached to "
				  "NevoX (MIDR: 0x%x vs 0x%x\n",
				  devid, remote_status.model);
		return -ENOENT;
	}

	cavm_remote_debug(1, "Detected MIDR %08x\n", cavm_remote_get_model());

	start_time = timing_get_clock();
	do {
		cavm_pcie_port = cavm_remote_read_csr(CAVM_SDPX_MAC_NUMBER(0));
	} while (((cavm_pcie_port & 0xffffff) == 0xffffff) &&
		 (timing_get_clock() - start_time < OCT_PCI_ACCESS_TIMEOUT_NS));

	if ((cavm_pcie_port & 0xFFFFFFF) == 0xFFFFFF)
	{
		cavm_remote_debug(1, "Cannot determine Octeon PCIe port\n");
		return -ENOENT;
	}

	/* PCIe MAC number is in lower 8-bits */
	cavm_pcie_port &= 0xff;
	cavm_remote_debug(1, "Octeon PCIe port index %d\n", cavm_pcie_port);
	cavm_oct_bar4_index = CAVM_PEMX_BAR4_INDEXX(cavm_pcie_port,
						    OCT_PCI_STREAM);

	nevox_setup_target();

	return 0;
}

/**
 * Find a NevoX on the PCI bus and setup the BAR0 and BAR1
 * addresses. Use the parameter device to control which OcteonTX
 * is used.
 *
 * @param device NevoX device to use. Zero for the first device, one for
 *               the second, etc.
 * @return Zero on success
 */
static int nevox_get_device(int device)
{
	struct pci_access *pacc;
	struct pci_filter filter;
	struct pci_dev *d;

	pacc = pci_alloc();
	pacc->error = pci_lib_logmsg;
	pci_filter_init(pacc, &filter);
	filter.vendor = 0x1b4b; /* Marvell */
	filter.device = 0x2241; /* NevoX */
	pci_init(pacc);
	pci_scan_bus(pacc);

	for (d = pacc->devices; d; d = d->next) {
		if (!pci_filter_match(&filter, d))
			continue;

		pci_fill_info(d, PCI_FILL_IDENT | PCI_FILL_BASES |
			      PCI_FILL_SIZES);

		cavm_remote_debug(1,
			"%04x:%02x:%02x.%x PCI ID 0x%04x%4x is a NevoX.\n",
			d->domain, d->bus, d->dev, d->func,
			d->vendor_id, d->device_id);

		/* We found a NevoX and read the location of its bar registers. If
		this is the device number we want we can stop searching */
		if (device == 0)
		{
			int ret = nevox_init_device(d);

			pci_cleanup(pacc);

			return ret;
		}
		else
		{
			cavm_remote_debug(1, "Looking for the next NevoX device\n");
			device--;
		}
	}

	pci_cleanup(pacc);

	return -1;
}

/**
 * Called when cavm_remote_open() is called using a remote spec
 * for NEVOX.
 *
 * @param remote_spec
 *               String specification of the remote to connect to.
 *
 * @return Zero on success, negative on failure.
 */
static int nevox_open(const char *remote_spec)
{
	int device = 0;

	cavm_remote_default_lock_init(remote_spec);

	/* If the spec contains a device number, then read it */
	if (remote_spec[5] == ':')
		device = atoi(remote_spec + 6);

	cavm_remote_debug(3, "Searching for device %d\n", device);

	on_exit(nevox_cleanup, NULL);

	/* Find the NevoX and get its memory mapped region addresses */
	if (nevox_get_device(device)) {
		nevox_close();
		return -1;
	}

	return 0;
}

/*
 * Called when cavm_remote_close() is called.
 */
static void nevox_close(void)
{
	volatile uint8_t *interim;
	volatile uint32_t *dst;
	volatile uint32_t *src;
	int i;

	if (mpb_flash_win_ptr) {
		/* Restore the MPB entry */
		interim = (volatile uint8_t *)mpb_flash_win_ptr;
		dst = (volatile uint32_t *)interim;
		interim = (volatile uint8_t *)&saved_mpb_flash_win;
		src = (volatile uint32_t *)interim;
		for(i = 1;
		    i < (sizeof(saved_mpb_flash_win) / sizeof(uint32_t)); i++)
			dst[i] = src[i];
		/* set enable word last */
		dst[0] = src[0];
	}

	if (mpb_rc_bar_win_ptr) {
		/* Restore the MPB entry */
		interim = (volatile uint8_t *)mpb_rc_bar_win_ptr;
		dst = (volatile uint32_t *)interim;
		interim = (volatile uint8_t *)&saved_mpb_rc_bar_win;
		src = (volatile uint32_t *)interim;
		for(i = 1;
		    i < (sizeof(saved_mpb_rc_bar_win) / sizeof(uint32_t)); i++)
			dst[i] = src[i];
		/* set enable word last */
		dst[0] = src[0];
	}

	if (cavm_nevox_bar1_ptr)
		cavm_remote_unmap(&nevox_bar1_cookie);
	cavm_nevox_bar1_ptr = NULL;

	cavm_oct_bar0_ptr = NULL;
	mpb_flash_win_ptr = NULL;
	mpb_rc_bar_win_ptr = NULL;
}

/**
 * Read a 64bit CSR over PCI/PCIe
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 *
 * @return 64bit value of the CSR
 */
static uint64_t nevox_read_csr(uint64_t physical_address)
{
	uint64_t dpi_addr;

	dpi_addr = physical_address - CAVM_DPI_BAR_E_DPIX_PF_BAR0(0) -
			0x80000000;

	/* The DPI CSRs are accessed directly using external address. */
	if (dpi_addr < cavm_oct_bar0_size) {
		cavm_remote_debug(3, "Acessing DPI reg at %" PRIx64 "\n",
				  dpi_addr);

	    return READ_BAR0_REG64(dpi_addr);
	}

	/* set read width (for TX2) */
	physical_address |= 3ull << 53; /* read 8 bytes */
	physical_address |= 1ull << 63; /* secure */

	WRITE_BAR0_REG64(cavm_oct_bar0_win_rd_addr, physical_address);
	READ_BAR0_REG64(cavm_oct_bar0_win_rd_addr);

	return READ_BAR0_REG64(cavm_oct_bar0_win_rd_data);
}

/**
 * Write a 64bit CSR over PCI/PCIe
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 * @param value  Value to write
 */
static void nevox_write_csr(uint64_t physical_address, uint64_t value)
{
	uint64_t dpi_addr;

	dpi_addr = physical_address - CAVM_DPI_BAR_E_DPIX_PF_BAR0(0) -
			0x80000000;

	/* The DPI CSRs are accessed directly using external address. */
	if (dpi_addr < cavm_oct_bar0_size) {
		cavm_remote_debug(3, "Acessing DPI reg at %" PRIx64 "\n",
				  dpi_addr);

		WRITE_BAR0_REG64(dpi_addr, value);
		return;
	}

	WRITE_BAR0_REG64(cavm_oct_bar0_win_wr_mask, 0xff);
	physical_address |= 1ull << 63; /* secure */

	WRITE_BAR0_REG64(cavm_oct_bar0_win_wr_addr, physical_address);
	READ_BAR0_REG64(cavm_oct_bar0_win_wr_addr);

	WRITE_BAR0_REG64(cavm_oct_bar0_win_wr_data, value);
}

/**
 * Read a 32bit CSR over PCI/PCIe
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 *
 * @return 32bit value of the CSR
 */
static uint32_t nevox_read_csr32(uint64_t physical_address)
{
	int shift;
	uint64_t dpi_addr;

	dpi_addr = physical_address - CAVM_DPI_BAR_E_DPIX_PF_BAR0(0) -
			0x80000000;
	/* The DPI CSRs are accessed directly using external address. */
	if (dpi_addr < cavm_oct_bar0_size) {
		cavm_remote_debug(3, "Acessing DPI reg at %" PRIx64 "\n",
				  dpi_addr);

		return READ_BAR0_REG32(dpi_addr);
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

	WRITE_BAR0_REG64(cavm_oct_bar0_win_rd_addr, physical_address);
	READ_BAR0_REG64(cavm_oct_bar0_win_rd_addr);

	return (READ_BAR0_REG64(cavm_oct_bar0_win_rd_data) >> shift);
}


/**
 * Write a 32bit CSR over PCI/PCIe
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 * @param value  Value to write
 */
static void nevox_write_csr32(uint64_t physical_address, uint32_t value)
{
	uint64_t dpi_addr;

	dpi_addr = physical_address - CAVM_DPI_BAR_E_DPIX_PF_BAR0(0) -
			0x80000000;

	/* The DPI CSRs are accessed directly using external address. */
	if (dpi_addr < cavm_oct_bar0_size) {
		cavm_remote_debug(3, "Acessing DPI reg at %" PRIx64 "\n",
				  dpi_addr);

		WRITE_BAR0_REG32(dpi_addr, value);
		return;
	}

	WRITE_BAR0_REG64(cavm_oct_bar0_win_wr_mask,
			 (physical_address & 4) ? 0xf0 : 0x0f);
	physical_address |= 1ull << 63; /* secure */

	WRITE_BAR0_REG64(cavm_oct_bar0_win_wr_addr, physical_address &~0x7ull);
	READ_BAR0_REG64(cavm_oct_bar0_win_wr_addr);

	WRITE_BAR0_REG64(cavm_oct_bar0_win_wr_data,
			(physical_address & 4) ?
			  (((uint64_t)value) << 32) : value);
	READ_BAR0_REG64(cavm_oct_bar0_win_wr_data);
}

/**
 * Read data from a physical memory address.
 *
 * @param buffer_ptr Buffer to put the data in
 * @param physical_address
 *                   Physical address to read from. Bits 63-38 should be zero.
 * @param length     Length to read in bytes
 */
static void nevox_read_mem(void *buffer_ptr, uint64_t physical_address,
			   int length)
{
	char *buffer;
	uint64_t oct_blk_msk, oct_blk_sz;
	uint64_t end_address;
	void *base_ptr;

	buffer = (char*)buffer_ptr;
	oct_blk_sz = (1ull << CAVM_OCTEON_BAR4_RANGE_BITS);
	oct_blk_msk = oct_blk_sz - 1;
	end_address = physical_address + length;
	base_ptr = cavm_oct_bar4_ptr;

	/* Read in 4MB aligned chunks (the Octeon BAR4 has 4MB resolution) */
	do
	{
		uint8_t *ptr = base_ptr + (physical_address & oct_blk_msk);

		/* debug instrumentation
		printf("Outer read: 0x%lx..0x%lx\n",
			(long)ptr - (long)base_ptr,
			(long)ptr - (long)base_ptr + length - 1);
		*/

		if (end_address >
		    (physical_address & ~(uint64_t)oct_blk_msk) + oct_blk_sz)
			length = oct_blk_sz - (physical_address & oct_blk_msk);
		else
			length = end_address - physical_address;
		nevox_oct_bar4_setup(physical_address);
		/*
		 * The 'cavm_oct_bar4_size' represents the NevoX window
		 * to the Octeon BAR4.  If this NevoX window is at least as
		 * large as the resolution of the Octeon BAR4, then the memory
		 * operation can be performed directly.  Otherwise, it must
		 * be performed in smaller [NevoX-sized] chunks.
		 */

		if (cavm_oct_bar4_size >= oct_blk_sz)
			fast_memcpy(buffer, ptr, length);
		else
			nevox_windowed_memcpy(buffer,
					      physical_address,
					      true, /* transfer TO buffer */
					      length);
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
static void nevox_write_mem(uint64_t physical_address, const void *buffer_ptr,
			    int length)
{
	char *buffer;
	void *base_ptr;
	uint64_t oct_blk_msk, oct_blk_sz;
	uint64_t end_address;

	buffer = (char*)buffer_ptr;
	oct_blk_sz = (1ull << CAVM_OCTEON_BAR4_RANGE_BITS);
	oct_blk_msk = oct_blk_sz - 1;
	end_address = physical_address + length;
	base_ptr = cavm_oct_bar4_ptr;

	/* Write in 4MB aligned chunks (the Octeon BAR4 has 4MB resolution) */
	do
	{
		void *ptr = base_ptr + (physical_address & oct_blk_msk);

		/* debug instrumentation
		printf("Outer write: 0x%lx..0x%lx\n",
			(long)ptr - (long)base_ptr,
			(long)ptr - (long)base_ptr + length - 1);
		*/

		if (end_address >
		    (physical_address & ~(uint64_t)oct_blk_msk) + oct_blk_sz)
			length = oct_blk_sz - (physical_address & oct_blk_msk);
		else
			length = end_address - physical_address;
		nevox_oct_bar4_setup(physical_address);
		/*
		 * The 'cavm_oct_bar4_size' represents the NevoX window
		 * to the Octeon BAR4.  If this NevoX window is at least as
		 * large as the resolution of the Octeon BAR4, then the memory
		 * operation can be performed directly.  Otherwise, it must
		 * be performed in smaller [NevoX-sized] chunks.
		 */

		if (cavm_oct_bar4_size >= oct_blk_sz)
			fast_memcpy(ptr, buffer, length);
		else
			nevox_windowed_memcpy(buffer,
					      physical_address,
					      false, /* transfer FROM buffer */
					      length);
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
static uint32_t nevox_get_model(void)
{
    return cavm_oct_model;
}

/**
 * Reset a remote OcteonTX. This performs a full chip soft reset.
 *
 * @param stop_core Attempt to stop core 0 from booting, if possible. This isn't
 *                  software controlled for PCI. The board must use the PCI_BOOT
 *                  pin to control this.
 *
 * @return Zero on success
 */
static int nevox_reset(int stop_core __attribute__ ((unused)))
{
	cavm_rst_boot_t rst_boot;

	rst_boot.u = cavm_remote_read_csr(CAVM_RST_BOOT);
	rst_boot.s.rboot = stop_core;
	cavm_remote_write_csr(CAVM_RST_BOOT, rst_boot.u);
	if (stop_core)
		cavm_remote_debug(0, "Setting CAVM for remote boot.\n");

	/* HRM specifies that RST_SOFT_RST should be read before initiating
	** a reset over PCI */
	if (1 /* is_tx2 */) {
		cavm_remote_write_csr(CAVM_RST_CHIP_DOMAIN_W1S, 1);
	}

	/* Delay here to ensure that no accesses to OcteonTX are made
	** while it is in reset.  1 MS is what CN56XX HRM specifies,
	** but add some margin. */
	usleep(5000);

	nevox_setup_target();

	return 0;
}

static int nevox_set_secure_access(int secure)
{
	cavm_oct_secure_access = secure;
	nevox_setup_target();

	return 0;
}

static int nevox_is_mem_ready(void)
{
	/* Check to make sure a DDR interface is enabled */
	cavm_lmcx_reset_ctl_t lmcx_reset_ctl;

	lmcx_reset_ctl.u = nevox_read_csr(CAVM_LMCX_RESET_CTL(0));

	return lmcx_reset_ctl.cn8.ddr3rst;
}

const cavm_remote_funcs_t nevox_funcs = {
	.open = nevox_open,
	.close = nevox_close,

	.lock = cavm_remote_default_lock,
	.unlock = cavm_remote_default_unlock,

	.read_csr = nevox_read_csr,
	.write_csr = nevox_write_csr,
	.read_csr32 = nevox_read_csr32,
	.write_csr32 = nevox_write_csr32,

	.read_mem = nevox_read_mem,
	.write_mem = nevox_write_mem,

	.get_model = nevox_get_model,
	.reset = nevox_reset,
	.is_ready = nevox_is_mem_ready,

	.set_secure_access = nevox_set_secure_access,
};

