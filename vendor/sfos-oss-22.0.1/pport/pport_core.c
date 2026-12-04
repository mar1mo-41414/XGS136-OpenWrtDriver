// SPDX-License-Identifier: GPL-2.0
/* Copyright (C) 2020 Marvell. */

#include <linux/skbuff.h>
#include <linux/netdevice.h>
#include "if_pport.h"
#include <linux/netpoll.h>
#include <linux/export.h>
#include "pport.h"

static LIST_HEAD(pport_info_list);

struct pport_info {
	struct list_head list;
	u16 pid;
	struct net_device *pport_dev;
	int refcount;
};


bool pport_do_receive(struct sk_buff *skb)
{
	u16 port_id;
	struct net_device *pport_dev;
	struct pport_pcpu_stats *rx_stats;
	struct pport_dev_priv *priv;
	int cust_pull;

	/* port_tag is at start of packet */
	port_id = ntohs(*(__be16 *)skb->data);

	/* Following lock protects access to the internal real_dev_pinfo only.
	 * Not the returned pport_dev.
	 */
	rcu_read_lock();
	pport_dev = _pport_find_dev(skb->dev, port_id);
	rcu_read_unlock();

	if (unlikely(!pport_dev || !(pport_dev->flags & IFF_UP)))
		return false;

	skb_pull_inline(skb, PPORT_HLEN);

	cust_pull = pport_cust_rx(pport_dev, skb);
	if (unlikely(cust_pull < 0 || cust_pull > CUSTOM_META_TAG_LEN)) {
		ERR_LINE();
		return false;
	}

	/* pport_driver should not need to pull, as this is done by cust_rx */
	/* In case there is no cust_rx, it will pull anyway */
	skb_pull_inline(skb, (CUSTOM_META_TAG_LEN - cust_pull));

	print_hex_dump_debug(NULL, DUMP_PREFIX_OFFSET, 16, 1,
			     skb->data, 16, true);

	priv = pport_dev_priv(pport_dev);

	rx_stats = this_cpu_ptr(priv->pport_pcpu_stats);
	u64_stats_update_begin(&rx_stats->syncp);
	rx_stats->rx_packets++;
	rx_stats->rx_bytes += skb->len;
	u64_stats_update_end(&rx_stats->syncp);

	skb->protocol = eth_type_trans(skb, pport_dev);

	return true;
}
EXPORT_SYMBOL(pport_do_receive);

struct net_device *pport_dev_real_dev(const struct net_device *dev)
{
	struct net_device *ret = pport_dev_priv(dev)->real_dev;

	while (is_pport_dev(ret))
		ret = pport_dev_priv(ret)->real_dev;

	return ret;
}
EXPORT_SYMBOL(pport_dev_real_dev);

u16 pport_dev_pport_id(const struct net_device *dev)
{
	return pport_dev_priv(dev)->pport_id;
}
EXPORT_SYMBOL(pport_dev_pport_id);


static void pport_group_free(struct pport_group *grp)
{
	int j;

	for (j = 0; j < PPORT_GROUP_ARRAY_SPLIT_PARTS; j++)
		kfree(grp->pport_devices_arrays[j]);
}

static void pport_info_free(struct real_dev_pinfo *rdev_pinfo)
{
	pport_group_free(&rdev_pinfo->grp);
	kfree(rdev_pinfo);
}

static void pport_info_rcu_free(struct rcu_head *rcu)
{
	pport_info_free(container_of(rcu, struct real_dev_pinfo, rcu));
}

static struct real_dev_pinfo *pport_real_dev_info_alloc(struct net_device *dev)
{
	struct real_dev_pinfo *rdev_pinfo;

	rdev_pinfo = kzalloc(sizeof(struct real_dev_pinfo), GFP_KERNEL);
	if (!rdev_pinfo)
		return NULL;

	rdev_pinfo->real_dev = dev;
	INIT_LIST_HEAD(&rdev_pinfo->pport_list);
	return rdev_pinfo;
}

static struct pport_info *pport_pid_info_get(struct real_dev_pinfo *rdev_pinfo,
					     u16 pid)
{
	struct pport_info *info;

	list_for_each_entry(info, &rdev_pinfo->pport_list, list) {
		if (info->pid == pid)
			return info;
	}
	return NULL;
}

static void pport_real_dev_add(struct real_dev_pinfo *rdev_pinfo)
{
	list_add_rcu(&rdev_pinfo->list, &pport_info_list);
}

static void pport_real_dev_rem(struct real_dev_pinfo *rdev_pinfo)
{
	list_del_rcu(&rdev_pinfo->list);
}

static int __pport_pid_add(struct real_dev_pinfo *rdev_pinfo,
			   struct net_device *pport_dev, u16 pid,
			   struct pport_info **info_ptr)
{
	struct pport_info *info;

	info = kzalloc(sizeof(struct pport_info), GFP_KERNEL);
	if (!info)
		return -ENOMEM;

	info->pid = pid;
	info->pport_dev = pport_dev;
	list_add(&info->list, &rdev_pinfo->pport_list);
	rdev_pinfo->nr_pports++;
	*info_ptr = info;
	return 0;
}

/* Must be invoked with rcu_read_lock or with RTNL. */
struct real_dev_pinfo *pport_real_dev_info_find(struct net_device *dev)
{
	struct real_dev_pinfo *rdev_pinfo;

	list_for_each_entry_rcu(rdev_pinfo, &pport_info_list, list) {
		if (rdev_pinfo->real_dev == dev)
			return rdev_pinfo;
	}
	return NULL;
}
EXPORT_SYMBOL(pport_real_dev_info_find);

/* This function performs get_next, (or get_first) pport_dev for a parent real_dev.
 * The function has 3 static variables, that maintain state for sequential
 * calls from a 'for_each_dev' type of function.
 * The state is reset (last_dev = NULL), for any non-sequential requests.
 * Function assumes that pport device list is not altered between calls,
 * i.e. no devices are created or deleted between calls that depend on
 * the sequential state.
 */
struct net_device *pport_group_get_next_dev(struct net_device *real_dev,
					     struct net_device *pport_dev)
{
	static struct net_device *last_dev;
	static struct pport_info *info;
	static struct real_dev_pinfo *rdev_pinfo;
	bool found;

	if (pport_dev == last_dev && pport_dev != NULL) { /* && last_dev != NULL */
		/* Nothing to do, just get_next */
	} else {
		last_dev = NULL; /* Erase state info */

		rdev_pinfo = pport_real_dev_info_find(real_dev);
		if (unlikely(!rdev_pinfo))
			return NULL;
		FUNC_LINE_STRING(real_dev->name);

		if (pport_dev == NULL) {
			info = list_first_entry_or_null(&rdev_pinfo->pport_list,
							struct pport_info,
							list);
			if (!info)
				return NULL;
		} else {
			found = false;
			list_for_each_entry(info, &rdev_pinfo->pport_list,
					    list) {
				if (info->pport_dev == pport_dev) {
					found = true;
					break;
				}
			}
			/* device not found */
			if (found == false)
				return NULL;
		}
	}
	/* if not receiving get_first request, then get_next */
	if (pport_dev != NULL) {
		if (list_is_last(&info->list, &rdev_pinfo->pport_list))
			return NULL;
		info = list_next_entry(info, list);
	}

	last_dev = info->pport_dev;
	return last_dev;
}


int pport_pid_add(struct net_device *real_dev,
		  struct net_device *pport_dev, u16 pid)
{
	struct real_dev_pinfo *rdev_pinfo;
	struct pport_info *info;
	bool pport_info_created = false;
	int err;

	ASSERT_RTNL();
	/* If ever false, let's find out and not let this break anything. */
	if (unlikely(!rtnl_is_locked()))
		return -EPERM;

	rdev_pinfo = pport_real_dev_info_find(real_dev);
	if (!rdev_pinfo) {
		rdev_pinfo = pport_real_dev_info_alloc(real_dev);
		if (!rdev_pinfo)
			return -ENOMEM;
		pport_info_created = true;
	}
	info = pport_pid_info_get(rdev_pinfo, pid);
	if (!info) {
		err = __pport_pid_add(rdev_pinfo, pport_dev, pid, &info);
		if (err)
			goto out_free_pport_info;
	}
	info->refcount++;

	if (pport_info_created)
		pport_real_dev_add(rdev_pinfo);

	return 0;

out_free_pport_info:
	if (pport_info_created)
		kfree(rdev_pinfo);
	return err;
}
EXPORT_SYMBOL(pport_pid_add);

static void __pport_pid_del(struct real_dev_pinfo *rdev_pinfo,
			    struct pport_info *info)
{
	list_del(&info->list);
	kfree(info);
	rdev_pinfo->nr_pports--;
}

void pport_pid_del(struct net_device *dev, u16 pid)
{
	struct real_dev_pinfo *rdev_pinfo;
	struct pport_info *info;

	ASSERT_RTNL();
	/* If ever false, let's find out and not let this break anything. */
	if (unlikely(!rtnl_is_locked()))
		return;

	rdev_pinfo = pport_real_dev_info_find(dev);
	if (!rdev_pinfo)
		return;

	info = pport_pid_info_get(rdev_pinfo, pid);
	if (!info)
		return;
	info->refcount--;
	if (info->refcount == 0) {
		__pport_pid_del(rdev_pinfo, info);
		if (rdev_pinfo->nr_pports == 0) {
			pport_real_dev_rem(rdev_pinfo);
			call_rcu(&rdev_pinfo->rcu, pport_info_rcu_free);
		}
	}
}
EXPORT_SYMBOL(pport_pid_del);

bool pport_uses_dev(struct net_device *dev)
{
	struct real_dev_pinfo *rdev_pinfo;

	ASSERT_RTNL();
	/* If ever false, let's find out and not let this break anything. */
	if (unlikely(!rtnl_is_locked()))
		return true;

	rdev_pinfo = pport_real_dev_info_find(dev);
	if (!rdev_pinfo)
		return false;
	return rdev_pinfo->grp.nr_pport_devs ? true : false;
}
EXPORT_SYMBOL(pport_uses_dev);
