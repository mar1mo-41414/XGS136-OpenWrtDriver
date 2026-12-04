// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#ifndef _FACILITY_DMA_COPY_H_
#define _FACILITY_DMA_COPY_H_

/* DMA Engine Registers */
#define DMA_DESQ_BALR_OFF		0x000
#define DMA_DESQ_BAHR_OFF		0x004
#define DMA_DESQ_SIZE_OFF		0x008
#define DMA_DESQ_DONE_OFF		0x00C
#define DMA_DESQ_DONE_PENDING_MASK	0x7FFF
#define DMA_DESQ_DONE_PENDING_SHIFT	0
#define DMA_DESQ_DONE_READ_PTR_MASK	0x1FFF
#define DMA_DESQ_DONE_READ_PTR_SHIFT	16
#define DMA_DESQ_ARATTR_OFF 		0x010
#define DMA_DESQ_ATTR_CACHE_MASK	0x3F3F
#define DMA_DESQ_ATTR_OUTER_SHAREABLE	0x202
#define DMA_DESQ_ATTR_CACHEABLE		0x3C3C
#define DMA_IMSG_THRD_OFF		0x018
#define DMA_IMSG_THRD_MASK		0x7FFF
#define DMA_IMSG_THRD_SHIFT		0x0
#define DMA_IMSG_EVT_MASK		(1 << 16)
#define DMA_IMSG_IOD_MASK		(1 << 17)
#define DMA_IMSG_TMR_MASK		(1 << 18)
#define DMA_DESQ_AWATTR_OFF		0x01C
/* Same flags as DMA_DESQ_ARATTR_OFF */
#define DMA_DESQ_ALLOC_OFF		0x04C
#define DMA_DESQ_ALLOC_WRPTR_MASK	0xFFFF
#define DMA_DESQ_ALLOC_WRPTR_SHIFT	16
#define DMA_DESQ_CTRL_OFF		0x100
#define	DMA_DESQ_CTRL_32B		1
#define DMA_DESQ_CTRL_128B		7
#define DMA_DESQ_STOP_OFF		0x800
#define DMA_DESQ_DEALLOC_OFF		0x804
#define DMA_DESQ_ADD_OFF		0x808

/* XOR Global registers */
#define GLOB_BW_CTRL			0x4
#define GLOB_BW_CTRL_NUM_OSTD_RD_SHIFT	0
#define GLOB_BW_CTRL_NUM_OSTD_RD_VAL	64
#define GLOB_BW_CTRL_NUM_OSTD_WR_SHIFT	8
#define GLOB_BW_CTRL_NUM_OSTD_WR_VAL	8
#define GLOB_BW_CTRL_RD_BURST_LEN_SHIFT	12
#define GLOB_BW_CTRL_RD_BURST_LEN_VAL	4
#define GLOB_BW_CTRL_WR_BURST_LEN_SHIFT	16
#define	GLOB_BW_CTRL_WR_BURST_LEN_VAL	4
#define GLOB_PAUSE			0x014
#define GLOB_PAUSE_AXI_TIME_DIS_VAL	0x8

#define MV_XOR_V2_MIN_DESC_SIZE		32
#define MV_XOR_V2_EXT_DESC_SIZE		128

#define MV_XOR_V2_DESC_RESERVED_SIZE	12
#define MV_XOR_V2_DESC_BUFF_D_ADDR_SIZE	12

#define MV_XOR_V2_CMD_LINE_NUM_MAX_D_BUF 8

/* descriptors queue size */
#define MV_XOR_V2_MAX_DESC_NUM		2048

/**
 * struct mv_xor_v2_descriptor - DMA HW descriptor
 * @desc_id: used by S/W and is not affected by H/W.
 * @flags: error and status flags
 * @crc32_result: CRC32 calculation result
 * @desc_ctrl: operation mode and control flags
 * @buff_size: amount of bytes to be processed
 * @fill_pattern_src_addr: Fill-Pattern or Source-Address and
 * AW-Attributes
 * @data_buff_addr: Source (and might be RAID6 destination)
 * addresses of data buffers in RAID5 and RAID6
 * @reserved: reserved
 */
struct mv_xor_v2_descriptor {
	u16 desc_id;
	u16 flags;
	u32 crc32_result;
	u32 desc_ctrl;

	/* Definitions for desc_ctrl */
#define DESC_NUM_ACTIVE_D_BUF_SHIFT 	22
#define DESC_OP_MODE_SHIFT  		28
#define DESC_OP_MODE_NOP 		0	/* Idle operation */
#define DESC_OP_MODE_MEMCPY		1	/* Pure-DMA operation */
#define DESC_OP_MODE_MEMSET		2	/* Mem-Fill operation */
#define DESC_OP_MODE_MEMINIT		3	/* Mem-Init operation */
#define DESC_OP_MODE_MEM_COMPARE	4	/* Mem-Compare operation */
#define DESC_OP_MODE_CRC32		5	/* CRC32 calculation */
#define DESC_OP_MODE_XOR		6	/* RAID5 (XOR) operation */
#define DESC_OP_MODE_RAID6		7	/* RAID6 P&Q-generation */
#define DESC_OP_MODE_RAID6_REC		8	/* RAID6 Recovery */
#define DESC_Q_BUFFER_ENABLE		BIT(16)
#define DESC_P_BUFFER_ENABLE		BIT(17)
#define DESC_IOD			BIT(27)

	u32 buff_size;
	u64 src_addr;
	u64 dst_addr;
	u32 data_buff_addr[MV_XOR_V2_DESC_BUFF_D_ADDR_SIZE];
	u32 reserved[MV_XOR_V2_DESC_RESERVED_SIZE];
};

/**
 * struct mv_xor_v2_device - implements a xor device
 * @sw_ll_lock: serializes enqueue/dequeue operations to the sw
 * descriptors pool
 * @push_lock: serializes enqueue operations to the DESCQ
 * @dma_base: memory mapped DMA register base
 * @glob_base: memory mapped global register base
 * @hw_desq: HW descriptors queue
 * @hw_desq_virt: virtual address of DESCQ
 * @sw_desq: SW descriptors queue
 * @desc_size: HW descriptor size
*/
struct mv_xor_v2_device {
	void __iomem	*dma_base;
	void __iomem	*glob_base;
	struct clk	*clk;
	struct clk	*reg_clk;
	dma_addr_t	hw_desq;
	int		num_of_pending;
	int		desc_pop_idx;
	int		desc_size;

	struct mv_xor_v2_descriptor	*hw_desq_virt;
	struct mv_xor_v2_descriptor	*hw_desc_push;
	struct mv_xor_v2_descriptor	*hw_desc_last;
	struct mv_xor_v2_sw_desc	*sw_desq;
};

/**
 * struct mv_xor_v2_sw_desc - implements a xor SW descriptor
 * @idx: descriptor index
*/
struct mv_xor_v2_sw_desc {
	int idx;
	void *op_info;
};

/*
 * Hold XOR engine parameters depending on the matched
 * compatible string.
 */
struct mv_xor_v2_compat_data {
	u32 rd_burst_len;
	u32 wr_burst_len;
};

/*
** Starts a DMA operation.
*/
static inline void dma_copy_enq(void *handle, dma_addr_t src,
				dma_addr_t dest, size_t len, int trigger)
{
	struct mv_xor_v2_device		*xor_dev = handle;
	struct mv_xor_v2_descriptor	*desc = xor_dev->hw_desc_push;

	/* Set the MEMCPY control word */
	desc->desc_ctrl = DESC_OP_MODE_MEMCPY << DESC_OP_MODE_SHIFT;
	desc->src_addr = src;
	desc->dst_addr = dest;
	desc->buff_size = len;

	desc++;
	if (desc == xor_dev->hw_desc_last)
		desc = xor_dev->hw_desq_virt;
	xor_dev->hw_desc_push = desc;

	if (trigger) {
		dma_wmb();
		writel_relaxed(1, xor_dev->dma_base + DMA_DESQ_ADD_OFF);
	}
}

enum mv_dma_domain {
	AP_DMA,
	CP0_DMA,
	CP1_DMA,
	MAX_DMA_DOMAIN
};

void *dma_copy_init(int read_from_pci, int write_to_pci,
		    const enum mv_dma_domain *dma_priority);
void dma_copy_enq(void *handle, dma_addr_t src, dma_addr_t dest,
		size_t len, int trigger);
int dma_copy_done(void *handle, int wait);
void dma_copy_free_all(void);

#endif /* _FACILITY_DMA_COPY_H_ */