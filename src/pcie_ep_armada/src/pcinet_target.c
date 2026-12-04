// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#include <linux/etherdevice.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/sysfs.h>

#include "armada_ep.h"
#include "pcinet.h"
#include "mv_facility.h"
#include "facility.h"

static ssize_t host_mac_show(struct device *dev,
			     struct device_attribute *attr,
			     char *buf)
{
	struct armada_ep_dev	*armada_dev = dev_get_drvdata(dev);

	return sprintf(buf, "%02hhx:%02hhx:%02hhx:%02hhx:%02hhx:%02hhx\n",
		       armada_dev->host_mac[0], armada_dev->host_mac[1], armada_dev->host_mac[2],
		       armada_dev->host_mac[3], armada_dev->host_mac[4], armada_dev->host_mac[5]);
}

static ssize_t host_mac_store(struct device *dev,
			      struct device_attribute *attr,
			      const char *buf, size_t count)
{
	struct armada_ep_dev	*armada_dev = dev_get_drvdata(dev);
	struct pci_net_prv	*priv = netdev_priv(armada_dev->pcinet_netdev);
	struct pci_net_shared_cfg *pcinet_cfg = priv->pcinet->cfg_base;
	struct pci_net_cfg_mac mac;

	if (sscanf(buf, "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx",
		   &mac.m_8.mac[0], &mac.m_8.mac[1], &mac.m_8.mac[2],
		   &mac.m_8.mac[3], &mac.m_8.mac[4], &mac.m_8.mac[5]) != ETH_ALEN)
		return -EINVAL;

	if (!is_valid_ether_addr(mac.m_8.mac))
		return -EINVAL;

	/* Save the MAC address locally */
	ether_addr_copy(armada_dev->host_mac, mac.m_8.mac);

	mac.m_8.cookie[0] = 0xad;
	mac.m_8.cookie[1] = 0xd2;
	pcinet_cfg->remote_mac = mac.m_64;

	return count;
}

static DEVICE_ATTR_RW(host_mac);

void pcinet_create_sysfs_entries(struct device *dev)
{
	if (device_create_file(dev, &dev_attr_host_mac))
		dev_warn(dev, "failed to create host_mac sysfs entry\n");
}

void pcinet_remove_sysfs_entries(struct device *dev)
{
	device_remove_file(dev, &dev_attr_host_mac);
}

static int pcinet_drv_init(void)
{
	struct device		*dev;
	struct pci_net		*pcinet;
	struct armada_ep_dev	*armada_dev;
	struct pci_net_shared_cfg *pcinet_cfg;
	mv_bar_map_t		barmap;
	int			ret, fclt_hndl;

	/* get mgmt netdev facility handle */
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

	/* set mgmt netdev bar map */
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

	/* Allocate pcinet queues control structures. */
	ret = pcinet_init(dev, pcinet, false);
	if (ret) {
		pcinet_dev_err("pcinet_init failed %d\n", ret);
		goto err;
	}

	pcinet_create_sysfs_entries(dev);

	/* Write a pre-defined pattern, to perform a handshake with
	** the host side.
	*/
	pcinet_dev_info("status_ptr:%p\n", &pcinet_cfg->status);
	writel(0xaa55aa55, &pcinet_cfg->status);

	pcinet_dev_info("Status written\n");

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
	struct armada_ep_dev	*armada_dev;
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

	pcinet_remove_sysfs_entries(dev);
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
