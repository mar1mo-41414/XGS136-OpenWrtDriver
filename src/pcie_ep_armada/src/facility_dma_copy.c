// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>

#include "facility_dma_copy.h"

#define MAX_DMA	3

static const struct of_device_id mv_xor_v2_dt_ids[];
/*
 * xor_dev_nums are the numbers of xor per domain(ap, cp0, cp1)
 * xor_dev_idcs are the current indices per domain(ap, cp0, cp1)
 */
static int xor_dev_nums[MAX_DMA_DOMAIN];
static int xor_dev_idcs[MAX_DMA_DOMAIN];
static struct mv_xor_v2_device *xor_dev_list_per_domain[MAX_DMA_DOMAIN][MAX_DMA];

#define DOMAIN_ADDR_MASK 0xff000000
#define AP_DOMAIN 	 0xf0000000
#define CP0_DOMAIN 	 0xf2000000
#define CP1_DOMAIN 	 0xf4000000

/*
** Check if a DMA operation is done.
*/
int dma_copy_done(void *handle, int wait)
{
	struct mv_xor_v2_device *xor_dev = (struct mv_xor_v2_device *)handle;
	int timeout = 10000;
	u32 reg, completed;

	do {
		/* get # of pending descriptors. */
		reg = readl_relaxed(xor_dev->dma_base + DMA_DESQ_DONE_OFF);
		completed = ((reg >> DMA_DESQ_DONE_PENDING_SHIFT) & DMA_DESQ_DONE_PENDING_MASK);
		xor_dev->num_of_pending += completed;
		timeout--;
	} while ((xor_dev->num_of_pending == 0) && (wait == 1) && (timeout));

	if (xor_dev->num_of_pending == 0) {
		return 0;
	}

	xor_dev->num_of_pending--;
	xor_dev->desc_pop_idx = (xor_dev->desc_pop_idx + 1) & (MV_XOR_V2_MAX_DESC_NUM  - 1);

	writel(1, xor_dev->dma_base + DMA_DESQ_DEALLOC_OFF);

	return 1;
}
EXPORT_SYMBOL(dma_copy_done);

void dma_copy_free_all(void)
{
	memset(&xor_dev_idcs,0,sizeof(xor_dev_idcs));
}
EXPORT_SYMBOL(dma_copy_free_all);

inline struct mv_xor_v2_device	*get_xor_dev(const enum mv_dma_domain * dma_domain_priority)
{
	int i;

	for (i = 0; i < MAX_DMA_DOMAIN; ++i) {
		int domain = dma_domain_priority[i];

		if (xor_dev_idcs[domain] <
		    xor_dev_nums[domain])
			return xor_dev_list_per_domain[domain][xor_dev_idcs[domain]++];
	}
	return NULL;
}

void *dma_copy_init(int read_from_pci, int write_to_pci,
		    const enum mv_dma_domain *dma_priority)
{
	struct mv_xor_v2_device	*xor_dev = get_xor_dev(dma_priority);
	u32 reg;

	BUG_ON(!xor_dev);
	BUG_ON(!xor_dev->dma_base);

	/* Reset the engine. */
	/* Reset the XOR state machine. */
	writel(1, xor_dev->dma_base + DMA_DESQ_STOP_OFF);
	writel(3, xor_dev->dma_base + DMA_DESQ_STOP_OFF);
	writel(0, xor_dev->dma_base + DMA_DESQ_STOP_OFF);

	xor_dev->hw_desc_push = xor_dev->hw_desq_virt;
	xor_dev->hw_desc_last = xor_dev->hw_desq_virt + MV_XOR_V2_MAX_DESC_NUM;
	BUG_ON(!xor_dev->hw_desc_push);

	/* Change only the buffer attributes (lower 8 bits) to:
	 * data ARDOMAIN: NonSharable
	 * data ARCACHE:  Bufferable, Modifiable
	 */
	if (read_from_pci) {
		reg = readl(xor_dev->dma_base + DMA_DESQ_ARATTR_OFF);
		reg &= ~0x3F;
		reg |= 0x0C;
		writel(reg, xor_dev->dma_base + DMA_DESQ_ARATTR_OFF);
	}

	if (write_to_pci) {
		reg = readl(xor_dev->dma_base + DMA_DESQ_AWATTR_OFF);
		reg &= ~0x3F;
		reg |= 0x0C;
		writel(reg, xor_dev->dma_base + DMA_DESQ_AWATTR_OFF);
	}

	return (void *)xor_dev;
}
EXPORT_SYMBOL(dma_copy_init);


static int mv_xor_v2_descq_init(struct platform_device *pdev, struct mv_xor_v2_device *xor_dev)
{
	u32 reg;
	const struct of_device_id *match;
	struct mv_xor_v2_compat_data *data;

	/* write the DESQ size to the DMA engine */
	writel(MV_XOR_V2_MAX_DESC_NUM, xor_dev->dma_base + DMA_DESQ_SIZE_OFF);

	/* write the DESQ address to the DMA enngine*/
	writel(xor_dev->hw_desq & 0xFFFFFFFF,
	       xor_dev->dma_base + DMA_DESQ_BALR_OFF);
	writel((xor_dev->hw_desq & 0xFFFF00000000) >> 32,
	       xor_dev->dma_base + DMA_DESQ_BAHR_OFF);

	/* enable the DMA engine */
	/* Reset the XOR state machine. */
	writel(1, xor_dev->dma_base + DMA_DESQ_STOP_OFF);
	writel(3, xor_dev->dma_base + DMA_DESQ_STOP_OFF);
	writel(0, xor_dev->dma_base + DMA_DESQ_STOP_OFF);

	/*
	 * This is a temporary solution, until we activate the
	 * SMMU. Set the attributes for reading & writing data buffers
	 * & descriptors to:
	 *
	 *  - OuterShareable - Snoops will be performed on CPU caches
	 *  - Enable cacheable - Bufferable, Modifiable, Other Allocate
	 *    and Allocate
	 */
	reg = readl(xor_dev->dma_base + DMA_DESQ_ARATTR_OFF);
	reg &= ~DMA_DESQ_ATTR_CACHE_MASK;
//	reg |= 0x3C00 | 0x200 | 0xc; //DMA_DESQ_ATTR_OUTER_SHAREABLE | DMA_DESQ_ATTR_CACHEABLE;
	reg |= DMA_DESQ_ATTR_OUTER_SHAREABLE | DMA_DESQ_ATTR_CACHEABLE;
	writel(reg, xor_dev->dma_base + DMA_DESQ_ARATTR_OFF);

	reg = readl(xor_dev->dma_base + DMA_DESQ_AWATTR_OFF);
	reg &= ~DMA_DESQ_ATTR_CACHE_MASK;
	reg |= DMA_DESQ_ATTR_OUTER_SHAREABLE | DMA_DESQ_ATTR_CACHEABLE;
	writel(reg, xor_dev->dma_base + DMA_DESQ_AWATTR_OFF);

	/* BW CTRL - set values to optimize the XOR performance:
	 *
	 *  - Set WrBurstLen & RdBurstLen - the unit will issue
	 *    maximum of 256B write/read transactions.
	 * -  Limit the number of outstanding write & read data
	 *    (OBB/IBB) requests to the maximal value.
	*/
	match = of_match_node(mv_xor_v2_dt_ids, pdev->dev.of_node);
	if (WARN_ON(!match))
		return -1;
	data = (struct mv_xor_v2_compat_data *)match->data;

	reg = (GLOB_BW_CTRL_NUM_OSTD_RD_VAL << GLOB_BW_CTRL_NUM_OSTD_RD_SHIFT) |
		(GLOB_BW_CTRL_NUM_OSTD_WR_VAL << GLOB_BW_CTRL_NUM_OSTD_WR_SHIFT) |
		(data->rd_burst_len << GLOB_BW_CTRL_RD_BURST_LEN_SHIFT) |
		(data->wr_burst_len << GLOB_BW_CTRL_WR_BURST_LEN_SHIFT);
	writel(reg, xor_dev->glob_base + GLOB_BW_CTRL);

	/* Disable the AXI timer feature */
	reg = readl(xor_dev->glob_base + GLOB_PAUSE);
	reg |= GLOB_PAUSE_AXI_TIME_DIS_VAL;
	writel(reg, xor_dev->glob_base + GLOB_PAUSE);

	/* Disable the timer and event interrupts */
	reg = readl(xor_dev->dma_base + DMA_IMSG_THRD_OFF);
	reg &= ~(DMA_IMSG_EVT_MASK | DMA_IMSG_TMR_MASK);
	writel(reg, xor_dev->dma_base + DMA_IMSG_THRD_OFF);

	return 0;
}

static int mv_xor_v2_probe(struct platform_device *pdev)
{
	struct mv_xor_v2_device *xor_dev;
	struct resource *res;
	int ret = 0, domain;
	struct mv_xor_v2_sw_desc *sw_desc;

	xor_dev = devm_kzalloc(&pdev->dev, sizeof(*xor_dev), GFP_KERNEL);
	if (!xor_dev)
		return -ENOMEM;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	xor_dev->dma_base = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(xor_dev->dma_base))
		return PTR_ERR(xor_dev->dma_base);

	switch (res->start & DOMAIN_ADDR_MASK)
	{
	case AP_DOMAIN:
		domain = AP_DMA;
		break;
	case CP0_DOMAIN:
		domain = CP0_DMA;
		break;
	case CP1_DOMAIN:
		domain = CP1_DMA;
		break;
	default:
		dev_err(&pdev->dev,
			 "Invalid dma domain %llx\n",
			 res->start & DOMAIN_ADDR_MASK);
		return -EINVAL;
	}

	dev_notice(&pdev->dev, "Base regs %pR\n", res);

	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	xor_dev->glob_base = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(xor_dev->glob_base))
		return PTR_ERR(xor_dev->glob_base);

	platform_set_drvdata(pdev, xor_dev);

	ret = dma_set_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(40));
	if (ret)
		return ret;

	xor_dev->reg_clk = devm_clk_get(&pdev->dev, "reg");
	if (PTR_ERR(xor_dev->reg_clk) != -ENOENT) {
		if (!IS_ERR(xor_dev->reg_clk)) {
			ret = clk_prepare_enable(xor_dev->reg_clk);
			if (ret)
				return ret;
		} else {
			return PTR_ERR(xor_dev->reg_clk);
		}
	}

	xor_dev->clk = devm_clk_get(&pdev->dev, NULL);
	if (IS_ERR(xor_dev->clk) && PTR_ERR(xor_dev->clk) == -EPROBE_DEFER) {
		ret = EPROBE_DEFER;
		goto disable_reg_clk;
	}
	if (!IS_ERR(xor_dev->clk)) {
		ret = clk_prepare_enable(xor_dev->clk);
		if (ret)
			goto disable_reg_clk;
	}

	writel(DMA_DESQ_CTRL_128B, xor_dev->dma_base + DMA_DESQ_CTRL_OFF);

	xor_dev->desc_size = MV_XOR_V2_EXT_DESC_SIZE;

	/*
	 * allocate coherent memory for hardware descriptors
	 * note: writecombine gives slightly better performance, but
	 * requires that we explicitly flush the writes
	 */
	xor_dev->hw_desq_virt =
		dmam_alloc_coherent(&pdev->dev,
				    xor_dev->desc_size * MV_XOR_V2_MAX_DESC_NUM,
				    &xor_dev->hw_desq, GFP_KERNEL);
	if (!xor_dev->hw_desq_virt) {
		ret = -ENOMEM;
		goto disable_clk;
	}

	xor_dev->hw_desc_push = xor_dev->hw_desq_virt;
	xor_dev->hw_desc_last = xor_dev->hw_desq_virt + MV_XOR_V2_MAX_DESC_NUM;

	/* alloc memory for the SW descriptors */
	xor_dev->sw_desq = devm_kzalloc(&pdev->dev, sizeof(*sw_desc) *
					MV_XOR_V2_MAX_DESC_NUM, GFP_KERNEL);
	if (!xor_dev->sw_desq) {
		ret = -ENOMEM;
		goto disable_clk;
	}

	mv_xor_v2_descq_init(pdev, xor_dev);

	xor_dev_list_per_domain[domain][xor_dev_nums[domain]] = xor_dev;
	xor_dev_nums[domain]++;

	dev_notice(&pdev->dev, "Marvell Version 2 XOR driver\n");

	return 0;

disable_clk:
	if (!IS_ERR(xor_dev->clk))
		clk_disable_unprepare(xor_dev->clk);
disable_reg_clk:
	clk_disable_unprepare(xor_dev->reg_clk);
	return ret;
}

static int mv_xor_v2_remove(struct platform_device *pdev)
{
	struct mv_xor_v2_device *xor_dev = platform_get_drvdata(pdev);
	struct device *dev = &pdev->dev;

	dma_copy_free_all();

	clk_disable_unprepare(xor_dev->clk);

	clk_disable_unprepare(xor_dev->reg_clk);

	devm_iounmap(dev, xor_dev->glob_base);
	devm_iounmap(dev, xor_dev->dma_base);

	dmam_free_coherent(dev,
			   xor_dev->desc_size * MV_XOR_V2_MAX_DESC_NUM,
			   xor_dev->hw_desq_virt, xor_dev->hw_desq);
	devm_kfree(dev, xor_dev->sw_desq);
	devm_kfree(dev, xor_dev);

	dev_info(dev, "device removed\n");

	return 0;
}

struct mv_xor_v2_compat_data xor_compat_data = {
	.rd_burst_len = GLOB_BW_CTRL_RD_BURST_LEN_VAL,
	.wr_burst_len = GLOB_BW_CTRL_WR_BURST_LEN_VAL
};

static const struct of_device_id mv_xor_v2_dt_ids[] = {
	{ .compatible = "marvell,mv-xor-v2-copy-offload",
	  .data = &xor_compat_data},
	{},
};

MODULE_DEVICE_TABLE(of, mv_xor_v2_dt_ids);

static struct platform_driver mv_xor_v2_driver = {
	.probe		= mv_xor_v2_probe,
	.remove		= mv_xor_v2_remove,
	.driver		= {
		.owner	= THIS_MODULE,
		.name	= "pcinet_dma_copy",
		.of_match_table = of_match_ptr(mv_xor_v2_dt_ids),
	},
};

module_platform_driver(mv_xor_v2_driver);

MODULE_DESCRIPTION("DMA engine driver for Marvell's Version 2 of XOR engine");
MODULE_LICENSE("GPL");

