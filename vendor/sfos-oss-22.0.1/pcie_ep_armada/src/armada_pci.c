// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#include <linux/device.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/pci.h>
#include <linux/platform_device.h>
#include <linux/timer.h>
#include <linux/version.h>

#include "armada_pci.h"
#include "facility.h"		/* mv_facility_conf_init */
#include "facility_host.h"
#include "mv_facility.h"

#if (LINUX_VERSION_CODE < KERNEL_VERSION(4, 12, 0))
#define PCI_DEV_FLAGS_NO_FLR_RESET	BIT(10);
#endif

/* TODO: Adapt according to future assignment for AGNIC devices. */
#define PCI_DEVICE_ID_MARVELL_88F8040_NIC	0x7080
#define PCI_VDEVICE_ID_MARVELL_88F8040_NIC	0x7081

static void armada_pci_start_heartbeat_timer(struct armada_dev *armada_dev);

static void armada_pci_heartbeat_timeout(struct timer_list *t)
{
	struct armada_dev *armada_dev = from_timer(armada_dev, t, heartbeat_timer);

	mv_facility_host_is_alive(armada_dev->ctrl_fh);
	armada_pci_start_heartbeat_timer(armada_dev);
}

static void armada_pci_start_heartbeat_timer(struct armada_dev *armada_dev)
{
	armada_dev->heartbeat_timer.expires = jiffies + ARMADA_PCI_HOST_HEARTBEAT_SEC * HZ;
	add_timer(&armada_dev->heartbeat_timer);
}

static int armada_enable_sriov(struct pci_dev *pdev, int num_vfs)
{
	struct device *dev = &pdev->dev;
	struct pci_dev *vfdev = pdev;
	int pos, i, ret = 0;
	u16 max_vfs;

	pos = pci_find_ext_capability(pdev, PCI_EXT_CAP_ID_SRIOV);
	if (pos)
		pci_read_config_word(pdev, pos + PCI_SRIOV_TOTAL_VF,
				     &max_vfs);
	else
		return -EINVAL;

	if (num_vfs > max_vfs)
		num_vfs = max_vfs;

	if (num_vfs > 0) {
		ret = pci_enable_sriov(pdev, num_vfs);
		if (!ret)
			ret = num_vfs;
	} else {
		pci_disable_sriov(pdev);
	}

	for (i = 0; i < num_vfs; i++) {
		vfdev = pci_get_device(pdev->vendor,
				PCI_VDEVICE_ID_MARVELL_88F8040_NIC, vfdev);
		if (!vfdev) {
			dev_warn(dev, "Fail to set no FLR reset flag, "
				"no VF with Vdevice %x\n",
				PCI_VDEVICE_ID_MARVELL_88F8040_NIC);
			break;
		}

		vfdev->dev_flags |= PCI_DEV_FLAGS_NO_FLR_RESET;
	}

	dev_info(dev, "Number of active VFs: %d\n", pci_num_vf(pdev));

	return ret;
}

static int armada_pci_probe(struct pci_dev		*pci_dev,
			    const struct pci_device_id	*ent)
{
	struct device		*dev = &pci_dev->dev;
	struct armada_dev	*armada_dev;
	int			ret;

	dev_info(dev, "probing Armada PCI device\n");

	/* enable the device */
	ret = pci_enable_device(pci_dev);
	if (ret) {
		dev_err(dev, "Failed to enable PCI device.\n");
		return ret;
	}

	/* Enable DMA access over PCIe (issued by Host) */
	pci_set_master(pci_dev);

	/* Save PCI config space for PM purposes */
	ret = pci_save_state(pci_dev);
	if (ret) {
		dev_err(dev, "cannot save PM state\n");
		goto err_pci_en;
	}

	/* initialize facility configuration */
	ret = mv_facility_conf_init(dev);
	if (ret) {
		dev_err(dev, "mv_facility_conf_init Failed err %d\n", ret);
		goto err_pci_en;
	}

	armada_dev = devm_kzalloc(dev, sizeof(*armada_dev), GFP_KERNEL);
	if (!armada_dev) {
		dev_err(dev, "Failed to allocate armada_dev\n");
		ret = -ENOMEM;
		goto err_pci_en;
	}

	armada_dev->ctrl_fh = mv_get_facility_handle("ctrl");
	if (armada_dev->ctrl_fh < 0) {
		dev_err(dev, "Failed to obtain facility handle\n");
		return armada_dev->ctrl_fh;
	}

	timer_setup(&armada_dev->heartbeat_timer, armada_pci_heartbeat_timeout, 0);
	armada_pci_start_heartbeat_timer(armada_dev);

	dev_set_drvdata(dev, armada_dev);

	pci_dev->dev_flags |= PCI_DEV_FLAGS_NO_FLR_RESET;

	return 0;

err_pci_en:
	pci_disable_device(pci_dev);

	return ret;
}

/**
 * armada_pci_remove - Device Removal Routine
 * @pdev: PCI device information struct
 *
 * armada_pci_remove is called by the PCI subsystem to alert the driver
 * that it should release a PCI device.  The could be caused by a
 * Hot-Plug event, or because the driver is going to be removed from
 * memory.
 **/
static void armada_pci_remove(struct pci_dev *pdev)
{
	struct armada_dev *armada_dev = dev_get_drvdata(&pdev->dev);

	pci_disable_sriov(pdev);

	del_timer_sync(&armada_dev->heartbeat_timer);

	mv_facility_conf_release();

	pci_disable_device(pdev);

	dev_info(&pdev->dev, "Armada PCI device removed\n");
}


static const struct pci_device_id armada_id_table[] = {
	{ PCI_DEVICE(PCI_VENDOR_ID_MARVELL,
		     PCI_DEVICE_ID_MARVELL_88F8040_NIC) },
	{ 0 }
};

MODULE_DEVICE_TABLE(pci, armada_id_table);
static struct pci_driver armada_pci_driver = {
	.name		= "armada_pci",
	.id_table	= armada_id_table,
	.probe		= armada_pci_probe,
	.remove		= armada_pci_remove,
	.sriov_configure = armada_enable_sriov
};
module_pci_driver(armada_pci_driver);

MODULE_DESCRIPTION("Armada PCIe Driver");
MODULE_LICENSE("GPL");
MODULE_VERSION("1");

