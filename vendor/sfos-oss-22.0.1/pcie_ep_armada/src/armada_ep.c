// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/sysfs.h>
#include <linux/uaccess.h>

#include "armada_ep.h"
#include "facility.h"
#include "facility_target.h"
#include "mv_ep_dev.h"
#include "mv_facility.h"


static ssize_t host_is_alive_show(struct device *dev,
				  struct device_attribute *attr,
				  char *buf)
{
	struct armada_ep_dev *armada_dev = dev_get_drvdata(dev);

	return sprintf(buf, "%d\n",
		       mv_facility_is_host_alive(armada_dev->ctrl_fh));
}

static DEVICE_ATTR_RO(host_is_alive);

static struct attribute *armada_ep_attrs[] = {
	&dev_attr_host_is_alive.attr,
	NULL
};

ATTRIBUTE_GROUPS(armada_ep);

static inline struct armada_ep_dev *to_armada_ep_dev(struct file *file)
{
    struct miscdevice *miscdev = file->private_data;

    return container_of(miscdev, struct armada_ep_dev, mdev);
}

static long armada_ep_ioctl(struct file *file, unsigned int cmd,
			    unsigned long arg)
{
	struct armada_ep_dev *armada_dev = to_armada_ep_dev(file);
	long ret;

	if (_IOC_TYPE(cmd) != ARMADA_EP_IOC_MAGIC)
		return -EINVAL;

	switch(cmd) {
	case ARMADA_EP_IOC_REMOTE_ALIVE:
		ret = mv_facility_is_host_alive(armada_dev->ctrl_fh);
		if (ret >= 0)
			put_user(ret, (int __user *)arg);
		break;
	default:
		return -EINVAL;
	}

	return ret;
}
static const struct file_operations armada_ep_fops = {
	.owner		= THIS_MODULE,
	.unlocked_ioctl = armada_ep_ioctl,
};

static int armada_ep_plat_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct armada_ep_dev *armada_dev;
	int ret;

	dev_info(dev, "probing Armada PCI-EP device\n");

	/* configure the facilities conf based on bar map */
	ret = mv_facility_conf_init(dev);
	if (ret) {
		dev_err(dev, "mv_facility_conf_init Failed err %d\n", ret);
		return ret;
	}

	armada_dev = devm_kzalloc(dev, sizeof(*armada_dev), GFP_KERNEL);
	if (!armada_dev) {
		dev_err(dev, "Failed to allocate armada_dev\n");
		return -ENOMEM;
	}

	armada_dev->pdev = pdev;
	armada_dev->ctrl_fh = mv_get_facility_handle("ctrl");
	if (armada_dev->ctrl_fh < 0) {
		dev_err(dev, "Failed to obtain facility handle\n");
		return armada_dev->ctrl_fh;
	}

	armada_dev->mdev.minor = MISC_DYNAMIC_MINOR;
	armada_dev->mdev.name	= "armada-ep";
	armada_dev->mdev.fops	= &armada_ep_fops;

	ret = misc_register(&armada_dev->mdev);
	if (ret) {
		dev_err(dev, "Failed to register miscdev\n");
		return ret;
	}

	platform_set_drvdata(pdev, armada_dev);

	return 0;
}

/*
** armada_ep_plat_remove() - platform remove device
*/
static int armada_ep_plat_remove(struct platform_device *pdev)
{
	struct armada_ep_dev *armada_dev = dev_get_drvdata(&pdev->dev);

	mv_facility_conf_release();

	misc_deregister(&armada_dev->mdev);
	devm_kfree(&pdev->dev, armada_dev);

	dev_info(&pdev->dev, "Armada PCI-EP device removed\n");

	return 0;
}


static const struct of_device_id armada_ep_dt_match_table[] = {
	{ .compatible = "marvell,armada-ep" },
	{ }
};
MODULE_DEVICE_TABLE(of, armada_ep_dt_match_table);

static struct platform_driver armada_ep_driver = {
	.probe = armada_ep_plat_probe,
	.remove = armada_ep_plat_remove,
	.driver = {
		.name = "armada-ep",
		.of_match_table = armada_ep_dt_match_table,
		.groups = armada_ep_groups,
	},
};

module_platform_driver(armada_ep_driver);

MODULE_DESCRIPTION("Armada PCI-EP driver");
MODULE_LICENSE("GPL");
MODULE_VERSION("1");

