// SPDX-License-Identifier: GPL-2.0
/* Copyright (C) 2020 Marvell. */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/module.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/fs.h>
#include <linux/netdevice.h>
#include "if_pport.h"
#include <net/net_namespace.h>
#include <net/netns/generic.h>
#include "pportproc.h"
#include "pport.h"

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0)
#define PDE_DATA(i) pde_data(i)
#endif

/****** Function Prototypes *************************************************/

/* Methods for preparing data for reading proc entries */
static int pport_seq_show(struct seq_file *seq, void *v);
static void *pport_seq_start(struct seq_file *seq, loff_t *pos);
static void *pport_seq_next(struct seq_file *seq, void *v, loff_t *pos);
static void pport_seq_stop(struct seq_file *seq, void *);
static int pportdev_seq_show(struct seq_file *seq, void *v);

/*
 *	Global Data
 */


/*
 *	Names of the proc directory entries
 */

static const char name_root[]	 = "pport";
static const char name_conf[]	 = "config";

/*
 *	Structures for interfacing with the /proc filesystem.
 *	PPORT creates its own directory /proc/net/pport with the following
 *	entries:
 *	config		device status/configuration
 *	<device>	entry for each  device
 */

/*
 *	Generic /proc/net/pport/<file> file and inode operations
 */

static const struct seq_operations pport_seq_ops = {
	.start = pport_seq_start,
	.next = pport_seq_next,
	.stop = pport_seq_stop,
	.show = pport_seq_show,
};

#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0)
static int pport_seq_open(struct inode *inode, struct file *file)
{
	return seq_open_net(inode, file, &pport_seq_ops,
			sizeof(struct seq_net_private));
}

static const struct file_operations pport_fops = {
	.owner	 = THIS_MODULE,
	.open    = pport_seq_open,
	.read    = seq_read,
	.llseek  = seq_lseek,
	.release = seq_release_net,
};
#endif

/*
 *	/proc/net/pport/<device> file and inode operations
 */

static int pportdev_seq_open(struct inode *inode, struct file *file)
{
	return single_open(file, pportdev_seq_show, PDE_DATA(inode));
}

#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 6, 0)
static const struct file_operations pportdev_fops = {
	.owner = THIS_MODULE,
	.open    = pportdev_seq_open,
	.read    = seq_read,
	.llseek  = seq_lseek,
	.release = single_release,
};
#else
static const struct proc_ops pportdev_fops = {
	.proc_open    = pportdev_seq_open,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};
#endif

/*
 * Proc filesystem directory entries.
 */

/* Strings */
static const char *const pport_name_type_str[PPORT_NAME_TYPE_HIGHEST] = {
[PPORT_NAME_TYPE_PLUS_PID]	= "PPORT_NAME_TYPE_PLUS_PORT_ID",
[PPORT_NAME_TYPE_ALPHA_NUM]	= "PPORT_NAME_TYPE_PLUS_ALPHA_NUM",
};
/*
 *	Interface functions
 */

/*
 *	Clean up /proc/net/pport entries
 */

void pport_proc_cleanup(struct net *net)
{
	struct pport_net *vn = net_generic(net, pport_net_id);

	if (vn->proc_pport_conf)
		remove_proc_entry(name_conf, vn->proc_pport_dir);

	if (vn->proc_pport_dir)
		remove_proc_entry(name_root, net->proc_net);

	/* Dynamically added entries should be cleaned up as their pport_device
	 * is removed, so we should not have to take care of it here...
	 */
}

/*
 *	Create /proc/net/pport entries
 */

int __net_init pport_proc_init(struct net *net)
{
	struct pport_net *vn = net_generic(net, pport_net_id);

	vn->proc_pport_dir = proc_net_mkdir(net, name_root, net->proc_net);
	if (!vn->proc_pport_dir)
		goto err;

#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0)
	vn->proc_pport_conf = proc_create(name_conf, S_IFREG|S_IRUSR|S_IWUSR,
				     vn->proc_pport_dir, &pport_fops);
#else
	vn->proc_pport_conf = proc_create_net(name_conf,
					      S_IFREG|S_IRUSR|S_IWUSR,
					      vn->proc_pport_dir,
					      &pport_seq_ops,
					      sizeof(struct seq_net_private));
#endif
	if (!vn->proc_pport_conf)
		goto err;

	return 0;

err:
	pr_err("can't create entry in proc filesystem!\n");
	pport_proc_cleanup(net);
	return -ENOBUFS;
}

/*
 *	Add directory entry for PPORT device.
 */

int pport_proc_add_dev(struct net_device *pportdev)
{
	struct pport_dev_priv *pport = pport_dev_priv(pportdev);
	struct pport_net *vn = net_generic(dev_net(pportdev), pport_net_id);

	if (!strcmp(pportdev->name, name_conf))
		return -EINVAL;
	pport->dent =
		proc_create_data(pportdev->name, S_IFREG|S_IRUSR|S_IWUSR,
				 vn->proc_pport_dir, &pportdev_fops, pportdev);
	if (!pport->dent)
		return -ENOBUFS;
	return 0;
}

/*
 *	Delete directory entry for PPORT device.
 */
void pport_proc_rem_dev(struct net_device *pportdev)
{
	/** NOTE:  This will consume the memory pointed to by dent, it seems. */
	proc_remove(pport_dev_priv(pportdev)->dent);
	pport_dev_priv(pportdev)->dent = NULL;
}

/****** Proc filesystem entry points ****************************************/

/*
 * The following few functions build the content of /proc/net/pport/config
 */

/* start read of /proc/net/pport/config */
static void *pport_seq_start(struct seq_file *seq, loff_t *pos)
	__acquires(rcu)
{
	struct net_device *dev;
	struct net *net = seq_file_net(seq);
	loff_t i = 1;

	rcu_read_lock();
	if (*pos == 0)
		return SEQ_START_TOKEN;

	for_each_netdev_rcu(net, dev) {
		if (!is_pport_dev(dev))
			continue;

		if (i++ == *pos)
			return dev;
	}

	return  NULL;
}

static void *pport_seq_next(struct seq_file *seq, void *v, loff_t *pos)
{
	struct net_device *dev;
	struct net *net = seq_file_net(seq);

	++*pos;

	dev = v;
	if (v == SEQ_START_TOKEN)
		dev = net_device_entry(&net->dev_base_head);

	for_each_netdev_continue_rcu(net, dev) {
		if (!is_pport_dev(dev))
			continue;

		return dev;
	}

	return NULL;
}

static void pport_seq_stop(struct seq_file *seq, void *v)
	__releases(rcu)
{
	rcu_read_unlock();
}

static int pport_seq_show(struct seq_file *seq, void *v)
{
	struct net *net = seq_file_net(seq);
	struct pport_net *vn = net_generic(net, pport_net_id);

	if (v == SEQ_START_TOKEN) {
		const char *nmtype = NULL;

		seq_puts(seq, "PORT Dev name	 | PORT_ID\n");

		if (vn->name_type < ARRAY_SIZE(pport_name_type_str))
			nmtype =  pport_name_type_str[vn->name_type];

		seq_printf(seq, "Name-Type: %s\n",
			   nmtype ? nmtype :  "UNKNOWN");
	} else {
		const struct net_device *pportdev = v;
		const struct pport_dev_priv *pport = pport_dev_priv(pportdev);

		seq_printf(seq, "%-15s| %.4x  | %s\n",  pportdev->name,
			   pport->pport_id,    pport->real_dev->name);
	}
	return 0;
}

static int pportdev_seq_show(struct seq_file *seq, void *offset)
{
	struct net_device *pportdev = (struct net_device *) seq->private;
	const struct pport_dev_priv *pport = pport_dev_priv(pportdev);
	struct rtnl_link_stats64 temp;
	const struct rtnl_link_stats64 *stats;
	static const char fmt64[] = "%30s %12llu\n";

	if (!is_pport_dev(pportdev))
		return 0;

	stats = dev_get_stats(pportdev, &temp);
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0)) || (LINUX_VERSION_CODE < KERNEL_VERSION(5, 17, 0))
	seq_printf(seq,
		   "%s  VID: %.4x	 dev->priv_flags: %x\n",
		   pportdev->name, pport->pport_id, pportdev->priv_flags);
	#else
	seq_printf(seq,
		   "%s  VID: %.4x	 dev->priv_flags: %llx\n",
		   pportdev->name, pport->pport_id, pportdev->priv_flags);
	#endif

	seq_printf(seq, fmt64, "total frames received", stats->rx_packets);
	seq_printf(seq, fmt64, "total bytes  received", stats->rx_bytes);
	seq_printf(seq, fmt64, "total dropped recv frames", stats->rx_dropped);
	seq_puts(seq, "\n");
	seq_printf(seq, fmt64, "total frames transmitted", stats->tx_packets);
	seq_printf(seq, fmt64, "total bytes  transmitted", stats->tx_bytes);
	seq_printf(seq, fmt64, "total dropped xmit frames", stats->tx_dropped);
	seq_printf(seq, "Parent Device: %s", pport->real_dev->name);

	seq_puts(seq, "\n");

	return 0;
}
