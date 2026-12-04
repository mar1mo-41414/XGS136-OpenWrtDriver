// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#include <linux/module.h>
#include <linux/pci.h>

#include "armada_pci.h"
#include "pcinet.h"
#include "mv_facility.h"
#include "facility.h"

static int pcinet_drv_init(void)
{
	struct device		*dev;
	struct pci_net		*pcinet;
	struct armada_dev	*armada_dev;
	struct pci_net_shared_cfg *pcinet_cfg;
	mv_bar_map_t		barmap;
	int			ret, pattern, fclt_hndl;

	/* get facility configuration for mgmt netdev */
	ret = mv_get_facility_handle("mvmgmt");
	if (ret < 0) {
		pr_err("pcinet: get mvmgmt facility handle failed %d\n",
			ret);
		return ret;
	}

	fclt_hndl = ret;

	ret = mv_get_bar_mem_map(fclt_hndl, &barmap);
	if (ret) {
		pr_err("pcinet: barmap failed %d\n", ret);
		return ret;
	}

	ret = mv_pci_get_dma_dev(fclt_hndl, 0, &dev);
	if (ret) {
		pr_err("pcinet: get device failed %d\n", ret);
		return ret;
	}
	armada_dev = dev_get_drvdata(dev);

	if (armada_dev->pcinet_netdev) {
		pcinet_dev_err("driver probed already\n");
		return -EFAULT;
	}

	pcinet = kzalloc(sizeof(*pcinet), GFP_KERNEL);
	if (!pcinet) {
		pcinet_dev_err("Failed to allocate pcinet info\n");
		return -ENOMEM;
	}

	pcinet->fclt_nhdl = fclt_hndl;
	pcinet->cfg_base = barmap.addr.host_addr;
	pcinet_cfg = pcinet->cfg_base;

	/* pcinet check target is up */
	pattern = 0xaa55aa55;
	while (readl(&pcinet_cfg->status) != pattern) {
		pcinet_dev_warn("Failed to detect pcinet pattern "
				"ptr: %p status_value: 0x%x\n",
				pcinet->cfg_base, pcinet_cfg->status);
		pcinet_dev_warn("Retry in %d ms\n", 5000);

		print_hex_dump_debug(NULL, DUMP_PREFIX_OFFSET, 16, 1,
				     pcinet->cfg_base, 256, true);
		msleep(5000);
	}

	pcinet_dev_info("Found pattern at:%p\n", pcinet->cfg_base);
	writel(0xbb66bb66, &pcinet_cfg->status);

	ret = pcinet_init(dev, pcinet, true);
	if (ret) {
		pcinet_dev_err("pcinet_init failed %d\n", ret);
		goto err;
	}

	/* save the netdev in armada_dev device struct */
	armada_dev->pcinet_netdev = pcinet->priv->netdev;

	pcinet_dev_info("%s: driver init done\n",
			pcinet->priv->netdev->name);

	return 0;

err:
	kfree(pcinet);

	return ret;

}


/*
** pcinet_drv_exit() - driver exit network interface
*/
static void pcinet_drv_exit(void)
{
	struct device		*dev;
	struct armada_dev	*armada_dev;
	struct pci_net_prv	*priv;
	struct pci_net		*pcinet;
	int			ret, fclt_hndl;

	fclt_hndl = mv_get_facility_handle("mvmgmt");
	if (fclt_hndl < 0) {
		pr_err("pcinet: get mgmt facility handle failed %d\n", fclt_hndl);
		return;
	}

	ret = mv_pci_get_dma_dev(fclt_hndl, 0, &dev);
	if (ret) {
		pr_err("pcinet: get mgmt facility device failed %d\n", ret);
		return;
	}

	armada_dev = dev_get_drvdata(dev);
	priv = netdev_priv(armada_dev->pcinet_netdev);
	pcinet = priv->pcinet;

	pcinet_remove(armada_dev->pcinet_netdev);

	kfree(pcinet);

	armada_dev->pcinet_netdev = NULL;

	pcinet_dev_info("driver removed\n");
}

module_init(pcinet_drv_init);
module_exit(pcinet_drv_exit);

MODULE_DESCRIPTION("PCI-NET NIC driver");
MODULE_LICENSE("GPL");
MODULE_VERSION("1");
