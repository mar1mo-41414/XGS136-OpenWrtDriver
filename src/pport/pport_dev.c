// SPDX-License-Identifier: GPL-2.0
/* Copyright (C) 2020 Marvell. */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/module.h>
#include <linux/slab.h>
#include <linux/skbuff.h>
#include <linux/netdevice.h>
#include <linux/net_tstamp.h>
#include <linux/etherdevice.h>
#include <linux/ethtool.h>
#include <linux/phy.h>
#include <net/xfrm.h>
#include <net/arp.h>
#include <net/switchdev.h>

#include "pport.h"
#include "pportproc.h"
#include "if_pport.h"
#include <linux/netpoll.h>

#define PPORT_METADATA_START 0xC0
#define PPORT_LINK_MODE_MASK_NBITS 51

/* pport unsupported features */
#define PPORT_FEAT_DISABLE	(NETIF_F_LOOPBACK | NETIF_F_VLAN_FEATURES)

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0)

/* pport enabled static features: pport is queueless sw_device. */
#ifdef PPORT_XFRM
#define PPORT_FEAT_ENABLE      (NETIF_F_HW_ESP)
#else
#define PPORT_FEAT_ENABLE	(0)
#endif

#else

/* pport enabled static features: pport is queueless sw_device. */
#ifdef PPORT_XFRM
#define PPORT_FEAT_ENABLE      (NETIF_F_LLTX | NETIF_F_HW_ESP)
#else
#define PPORT_FEAT_ENABLE	(NETIF_F_LLTX)
#endif

#endif


#ifdef CONFIG_CUST_STATS

struct pport_cust_stats_cfg  cust_stat_cfg;

int cust_add_stat_config(struct pport_cust_stats_cfg  *cfg)
{
	if (!cfg->cust_get_stat)
		return -EINVAL;
	cust_stat_cfg.cust_names = kmalloc(cfg->num_stats * ETH_GSTRING_LEN,
				   GFP_KERNEL);
	if (!cust_stat_cfg.cust_names)
		return -ENOMEM;

	cust_stat_cfg.cust_get_stat = cfg->cust_get_stat;
	memcpy(cust_stat_cfg.cust_names, cfg->cust_names,
	       cfg->num_stats * ETH_GSTRING_LEN);
	cust_stat_cfg.num_stats = cfg->num_stats;

	return 0;
}
EXPORT_SYMBOL(cust_add_stat_config);

void cust_del_stat_config(void)
{
	cust_stat_cfg.num_stats = 0;
	cust_stat_cfg.cust_get_stat = NULL;
	kfree(cust_stat_cfg.cust_names);
}
EXPORT_SYMBOL(cust_del_stat_config);

static inline u64 cust_num_stats(void)
{
	return cust_stat_cfg.num_stats;
}
static inline char *cust_name(int n)
{
	return &cust_stat_cfg.cust_names[n][0];
}
static inline int cust_stats_get(struct net_device *dev, u64 data[],
				 size_t size)
{
	if (likely(cust_stat_cfg.cust_get_stat))
		return cust_stat_cfg.cust_get_stat(dev, data, size);
	return -1;
}
#endif


static inline netdev_tx_t pport_netpoll_send_skb(struct pport_dev_priv *pport,
						 struct sk_buff *skb)
{
#ifdef CONFIG_NET_POLL_CONTROLLER
	if (pport->netpoll)
		netpoll_send_skb(pport->netpoll, skb);
#else
	BUG();
#endif
	return NETDEV_TX_OK;
}

static netdev_tx_t pport_dev_hard_start_xmit(struct sk_buff *skb,
					    struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	unsigned int tx_bytes;
	int ret;
	int cust_pull;
	u16 *tag_size;

	if (unlikely(skb_shared(skb) || skb_cloned(skb))) {
		struct sk_buff *tmp_skb;

		tmp_skb = skb_realloc_headroom(skb, (CUSTOM_META_TAG_LEN + PPORT_HLEN));
		if (unlikely(!tmp_skb)) {
			ERR_LINE();
			goto tx_error;
		}
		consume_skb(skb);
		skb = tmp_skb;

	} else {
		int extra, headroom;

		headroom = skb_headroom(skb);
		extra = (CUSTOM_META_TAG_LEN + PPORT_HLEN) - headroom;

		if (extra > 0) {
			ret = pskb_expand_head(skb, extra, 0, GFP_ATOMIC);
			if (unlikely(ret)) {
				ERR_LINE();
				goto tx_error;
			}
		}
	}

	/* Count len before header addition */
	tx_bytes = skb->len;

	cust_pull = pport_cust_tx(skb);
	if (unlikely(cust_pull < 0 || cust_pull > CUSTOM_META_TAG_LEN)) {
		ERR_LINE();
		goto tx_error;
	}

	skb_push(skb, (CUSTOM_META_TAG_LEN - cust_pull)); /* Push meta-data */
	tag_size = (u16 *)&skb->cb[SKB_CB_PPORT_TAG_SZ_OFFSET];
	*tag_size = CUSTOM_META_TAG_LEN;

	/* No custom ops registered: metadata carries no information.
	 * Fill with zeros (the 0xC0..0xFF debug ramp reads as md_valid
	 * garbage on the far side). */
	memset(skb->data, 0, (CUSTOM_META_TAG_LEN - cust_pull));


	/* Push port_tag */
	skb_push(skb, PPORT_HLEN);
	*(u16 *)(skb->data) = htons(pport->pport_id);

	*tag_size += PPORT_HLEN;


	print_hex_dump_debug(__func__, DUMP_PREFIX_OFFSET, 16, 1, skb->data,
			     SKB_HDR_DUMP_LEN, true);

	/* Add magic_number */
	*(u32 *)(&skb->cb[SKB_CB_PPORT_MAGIC_OFFSET]) = SKB_CB_PPORT_MAGIC_U32;
	skb->dev = pport->real_dev;
	if (unlikely(netpoll_tx_running(dev)))
		return pport_netpoll_send_skb(pport, skb);

	ret = dev_queue_xmit(skb);

	if (likely(ret == NET_XMIT_SUCCESS || ret == NET_XMIT_CN)) {
		struct pport_pcpu_stats *stats;

		stats = this_cpu_ptr(pport->pport_pcpu_stats);
		u64_stats_update_begin(&stats->syncp);
		stats->tx_packets++;
		stats->tx_bytes += tx_bytes;
		u64_stats_update_end(&stats->syncp);
	} else {
		this_cpu_inc(pport->pport_pcpu_stats->tx_dropped);
	}

	return ret;
tx_error:
	kfree_skb(skb);
	this_cpu_inc(pport->pport_pcpu_stats->tx_dropped);

	return NETDEV_TX_OK; /* pport driver handled the packet */
}

static int pport_dev_change_mtu(struct net_device *dev, int new_mtu)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct net_device *real_dev = pport->real_dev;
	unsigned int max_mtu = real_dev->mtu;
	unsigned int min_mtu = real_dev->min_mtu;
	int err = 0;

	if (new_mtu > max_mtu) {
		netdev_err(dev, "mtu can't be above parent dev mtu:%d\n",
			   max_mtu);
		return -ERANGE;
	}
	if (new_mtu < min_mtu) {
		netdev_err(dev, "mtu can't be below parent dev min_mtu:%d\n",
			   min_mtu);
		return -ERANGE;
	}

	err = pport_hw_mtu_set(pport, pport->pport_id, new_mtu);
	if (err)
		return -EFAULT;
	dev->mtu = new_mtu;

	return err;
}

/* Flags are defined in the pport_flags enum in if_pport.h file. */
int pport_dev_change_flags(const struct net_device *dev, u32 flags, u32 mask)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	u32 old_flags = pport->flags;

	if (mask & ~PPORT_FLAG_LOOSE_BINDING)
		return -EINVAL;

	pport->flags = (old_flags & ~mask) | (flags & mask);

	return 0;
}

void pport_dev_get_realdev_name(const struct net_device *dev, char *result)
{
	strncpy(result, pport_dev_priv(dev)->real_dev->name, 23);
}

bool pport_dev_inherit_address(struct net_device *dev,
			      struct net_device *real_dev)
{
	if (dev->addr_assign_type != NET_ADDR_STOLEN)
		return false;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0)
	eth_hw_addr_inherit(dev, real_dev);
#else
	ether_addr_copy(dev->dev_addr, real_dev->dev_addr);
#endif
	call_netdevice_notifiers(NETDEV_CHANGEADDR, dev);
	return true;
}

static int pport_promisc_set(struct net_device *dev, bool promisc)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	int ret = 0;

	if (pport->hw_promisc != promisc) {
		ret = pport_hw_promisc_set(pport, pport->pport_id, promisc);
		if (!ret)
			pport->hw_promisc = promisc;
	}

	return ret;
}

static int pport_allmulti_set(struct net_device *dev, bool allmulti)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	int ret = 0;

	/* No need to configure HW allmulti if promisc already set */
	if (dev->flags & IFF_PROMISC)
		return 0;

	if (pport->hw_allmulti != allmulti) {
		ret = pport_hw_allmulti_set(pport, pport->pport_id, allmulti);
		if (!ret)
			pport->hw_allmulti = allmulti;
	}

	return ret;
}

static int pport_dev_open(struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct net_device *real_dev = pport->real_dev;
	u16 wq_delay = (PPORT_WQ_DELAY * HZ) / 1000;
	int err;
	char mac_buff[ETH_ALEN];

	if (!(real_dev->flags & IFF_UP) &&
	    !(pport->flags & PPORT_FLAG_LOOSE_BINDING))
		return -ENETDOWN;

	if (!ether_addr_equal(dev->dev_addr, real_dev->dev_addr) &&
	    !pport_dev_inherit_address(dev, real_dev)) {
		err = dev_uc_add(real_dev, dev->dev_addr);
		if (err < 0)
			goto out;
	}

	if (dev->flags & IFF_ALLMULTI) {
		err = dev_set_allmulti(real_dev, 1);
		if (err < 0)
			goto del_unicast;
	}
	if (dev->flags & IFF_PROMISC) {
		err = dev_set_promiscuity(real_dev, 1);
		if (err < 0)
			goto clear_allmulti;
	}

	ether_addr_copy(pport->real_dev_addr, real_dev->dev_addr);

	err = pport_hw_mtu_set(pport, pport->pport_id, dev->mtu);
	if (err)
		goto clear_allmulti;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0)
	ether_addr_copy(mac_buff, dev->dev_addr);
#else
	memcpy(mac_buff, dev->dev_addr, ETH_ALEN);
#endif
	err = pport_hw_mac_set(pport, pport->pport_id, mac_buff);
	if (err)
		goto clear_allmulti;
	err = pport_hw_state_set(pport, pport->pport_id, 1);
	if (err)
		goto clear_allmulti;
	err = pport_promisc_set(dev, dev->flags & IFF_PROMISC);
	if (err)
		goto clear_allmulti;
	err = pport_allmulti_set(dev, dev->flags & IFF_ALLMULTI);
	if (err)
		goto clear_allmulti;

	queue_delayed_work(pport->pport_wq, &pport->wq_task, wq_delay);
	return 0;

clear_allmulti:
	if (dev->flags & IFF_ALLMULTI)
		dev_set_allmulti(real_dev, -1);
del_unicast:
	if (!ether_addr_equal(dev->dev_addr, real_dev->dev_addr))
		dev_uc_del(real_dev, dev->dev_addr);
out:
	netif_carrier_off(dev);
	return err;
}

static int pport_dev_stop(struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct net_device *real_dev = pport->real_dev;
	int err = 0;

	cancel_delayed_work_sync(&pport->wq_task);

	dev_mc_unsync(real_dev, dev);
	dev_uc_unsync(real_dev, dev);
	if (dev->flags & IFF_ALLMULTI)
		dev_set_allmulti(real_dev, -1);
	if (dev->flags & IFF_PROMISC)
		dev_set_promiscuity(real_dev, -1);

	if (!ether_addr_equal(dev->dev_addr, real_dev->dev_addr))
		dev_uc_del(real_dev, dev->dev_addr);

	//might_sleep();
	pport_hw_state_set(pport, pport->pport_id, 2);
	//msleep(5);

	err = pport_hw_state_set(pport, pport->pport_id, 0);
	if (err)
		return -EFAULT;

	netif_carrier_off(dev);
	return err;
}

static int pport_dev_set_mac_address(struct net_device *dev, void *p)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct net_device *real_dev = pport->real_dev;
	struct sockaddr *addr = p;
	int err;

	if (!is_valid_ether_addr(addr->sa_data))
		return -EADDRNOTAVAIL;

	if (!(dev->flags & IFF_UP))
		goto out;

	if (!ether_addr_equal(addr->sa_data, real_dev->dev_addr)) {
		err = dev_uc_add(real_dev, addr->sa_data);
		if (err < 0)
			return err;
	}

	if (!ether_addr_equal(dev->dev_addr, real_dev->dev_addr))
		dev_uc_del(real_dev, dev->dev_addr);

	err = pport_hw_mac_set(pport, pport->pport_id, addr->sa_data);
	if (err)
		return -EFAULT;

out:
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0)
	eth_hw_addr_set(dev, addr->sa_data);
#else
	ether_addr_copy(dev->dev_addr, addr->sa_data);
#endif
	return 0;
}


#if IS_ENABLED(CONFIG_FCOE)
static int pport_dev_fcoe_ddp_setup(struct net_device *dev, u16 xid,
				   struct scatterlist *sgl, unsigned int sgc)
{
	struct net_device *real_dev = pport_dev_priv(dev)->real_dev;
	const struct net_device_ops *ops = real_dev->netdev_ops;
	int rc = 0;

	if (ops->ndo_fcoe_ddp_setup)
		rc = ops->ndo_fcoe_ddp_setup(real_dev, xid, sgl, sgc);

	return rc;
}

static int pport_dev_fcoe_ddp_done(struct net_device *dev, u16 xid)
{
	struct net_device *real_dev = pport_dev_priv(dev)->real_dev;
	const struct net_device_ops *ops = real_dev->netdev_ops;
	int len = 0;

	if (ops->ndo_fcoe_ddp_done)
		len = ops->ndo_fcoe_ddp_done(real_dev, xid);

	return len;
}

static int pport_dev_fcoe_enable(struct net_device *dev)
{
	struct net_device *real_dev = pport_dev_priv(dev)->real_dev;
	const struct net_device_ops *ops = real_dev->netdev_ops;
	int rc = -EINVAL;

	if (ops->ndo_fcoe_enable)
		rc = ops->ndo_fcoe_enable(real_dev);
	return rc;
}

static int pport_dev_fcoe_disable(struct net_device *dev)
{
	struct net_device *real_dev = pport_dev_priv(dev)->real_dev;
	const struct net_device_ops *ops = real_dev->netdev_ops;
	int rc = -EINVAL;

	if (ops->ndo_fcoe_disable)
		rc = ops->ndo_fcoe_disable(real_dev);
	return rc;
}

static int pport_dev_fcoe_get_wwn(struct net_device *dev, u64 *wwn, int type)
{
	struct net_device *real_dev = pport_dev_priv(dev)->real_dev;
	const struct net_device_ops *ops = real_dev->netdev_ops;
	int rc = -EINVAL;

	if (ops->ndo_fcoe_get_wwn)
		rc = ops->ndo_fcoe_get_wwn(real_dev, wwn, type);
	return rc;
}

static int pport_dev_fcoe_ddp_target(struct net_device *dev, u16 xid,
				    struct scatterlist *sgl, unsigned int sgc)
{
	struct net_device *real_dev = pport_dev_priv(dev)->real_dev;
	const struct net_device_ops *ops = real_dev->netdev_ops;
	int rc = 0;

	if (ops->ndo_fcoe_ddp_target)
		rc = ops->ndo_fcoe_ddp_target(real_dev, xid, sgl, sgc);

	return rc;
}
#endif

static void pport_dev_change_rx_flags(struct net_device *dev, int change)
{
	struct net_device *real_dev = pport_dev_priv(dev)->real_dev;

	if (dev->flags & IFF_UP) {
		if (change & IFF_ALLMULTI)
			dev_set_allmulti(real_dev,
					 dev->flags & IFF_ALLMULTI ? 1 : -1);
		if (change & IFF_PROMISC)
			dev_set_promiscuity(real_dev,
					    dev->flags & IFF_PROMISC ? 1 : -1);
	}
}

/* referencing __hw_addr_create_ex */
static void pport_dev_filter_add_shadow(struct netdev_hw_addr_list *list,
					const unsigned char *addr,
					unsigned char addr_len)
{
	struct netdev_hw_addr *ha;
	int alloc_size;

	alloc_size = sizeof(*ha);
	if (alloc_size < L1_CACHE_BYTES)
		alloc_size = L1_CACHE_BYTES;
	ha = kmalloc(alloc_size, GFP_ATOMIC);
	if (!ha)
		return;
	memcpy(ha->addr, addr, addr_len);
	list_add_tail(&ha->list, &list->list);
	list->count++;
}

static void pport_dev_filter_delete_shadow(struct netdev_hw_addr_list *list,
					   struct netdev_hw_addr *ha)
{
	list_del(&ha->list);
	kfree(ha);
	list->count--;
}

static int pport_dev_uc_filter_add(struct pport_dev_priv *pport,
				   struct netdev_hw_addr *ha,
				   unsigned char addr_len)
{
	struct netdev_hw_addr *shadow_ha;
	bool ha_exist = false;
	int ret = 0;

	netdev_hw_addr_list_for_each(shadow_ha, &pport->uc) {
		if (!memcmp(ha->addr, shadow_ha->addr, addr_len)) {
			ha_exist = true;
			break;
		}
	}

	if (!ha_exist) {
		ret = pport_hw_uc_filter_add(pport, pport->pport_id, ha->addr);
		if (!ret)
			pport_dev_filter_add_shadow(&pport->uc, ha->addr,
						    addr_len);
	}

	return ret;
}

static bool pport_dev_uc_filter_delete(struct pport_dev_priv *pport,
				       struct netdev_hw_addr *shadow_ha,
				       unsigned char addr_len)
{
	struct netdev_hw_addr *ha;
	bool ha_exist = false;
	int ret;

	/* check if netdev has mc entry */
	netif_addr_lock_bh(pport->dev);
	netdev_for_each_uc_addr(ha, pport->dev) {
		if (!memcmp(ha->addr, shadow_ha->addr, addr_len)) {
			ha_exist = true;
			break;
		}
	}
	netif_addr_unlock_bh(pport->dev);

	if (!ha_exist) {
		ret = pport_hw_uc_filter_delete(pport, pport->pport_id,
						shadow_ha->addr);
		if (ret)
			netdev_err(pport->dev,
				   "MAC[%2x:%2x:%2x:%2x:%2x:%2x] unicast delete failed\n",
				   ha->addr[0], ha->addr[1],
				   ha->addr[2], ha->addr[3],
				   ha->addr[4], ha->addr[5]);
		pport_dev_filter_delete_shadow(&pport->uc, shadow_ha);
	}

	return !ha_exist;
}

static void pport_dev_add_new_uc(struct net_device *pport_dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(pport_dev);
	struct netdev_hw_addr_list loc_list;
	struct netdev_hw_addr *ha;
	int ret;

	__hw_addr_init(&loc_list);

	netif_addr_lock_bh(pport_dev);
	netdev_for_each_uc_addr(ha, pport_dev)
		pport_dev_filter_add_shadow(&loc_list, ha->addr, pport_dev->addr_len);
	netif_addr_unlock_bh(pport_dev);

	netdev_hw_addr_list_for_each(ha, &loc_list) {
		ret = pport_dev_uc_filter_add(pport, ha, pport_dev->addr_len);
		if (ret)
			netdev_err(pport_dev,
				   "MAC[%2x:%2x:%2x:%2x:%2x:%2x] unicast add failed\n",
				   ha->addr[0], ha->addr[1],
				   ha->addr[2], ha->addr[3],
				   ha->addr[4], ha->addr[5]);
	}

	pport_free_hw_addr_list(&loc_list);
}

static void pport_dev_delete_old_uc(struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct netdev_hw_addr *shadow_ha;

	netdev_hw_addr_list_for_each(shadow_ha, &pport->uc)
		if (pport_dev_uc_filter_delete(pport, shadow_ha,
					       dev->addr_len))
			break;
}

static int pport_dev_mc_filter_add(struct pport_dev_priv *pport,
				   struct netdev_hw_addr *ha,
				   unsigned char addr_len)
{
	struct netdev_hw_addr *shadow_ha;
	bool ha_exist = false;
	int ret = 0;

	netdev_hw_addr_list_for_each(shadow_ha, &pport->mc) {
		if (!memcmp(ha->addr, shadow_ha->addr, addr_len)) {
			ha_exist = true;
			break;
		}
	}

	if (!ha_exist) {
		ret = pport_hw_mc_filter_add(pport, pport->pport_id, ha->addr);
		if (!ret)
			pport_dev_filter_add_shadow(&pport->mc, ha->addr,
						    addr_len);
	}

	return ret;
}

static bool pport_dev_mc_filter_delete(struct pport_dev_priv *pport,
				       struct netdev_hw_addr *shadow_ha,
				       unsigned char addr_len)
{
	struct netdev_hw_addr *ha;
	bool ha_exist = false;
	int ret;

	/* check if netdev has mc entry */
	netif_addr_lock_bh(pport->dev);
	netdev_for_each_mc_addr(ha, pport->dev) {
		if (!memcmp(ha->addr, shadow_ha->addr, addr_len)) {
			ha_exist = true;
			break;
		}
	}
	netif_addr_unlock_bh(pport->dev);

	if (!ha_exist) {
		ret = pport_hw_mc_filter_delete(pport, pport->pport_id,
						shadow_ha->addr);
		if (ret)
			netdev_err(pport->dev,
				   "MAC[%2x:%2x:%2x:%2x:%2x:%2x] multicast delete failed\n",
				   ha->addr[0], ha->addr[1],
				   ha->addr[2], ha->addr[3],
				   ha->addr[4], ha->addr[5]);
		pport_dev_filter_delete_shadow(&pport->mc, shadow_ha);
	}

	return !ha_exist;
}

static void pport_dev_add_new_mc(struct net_device *pport_dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(pport_dev);
	struct netdev_hw_addr_list loc_list;
	struct netdev_hw_addr *ha;
	int ret;

	__hw_addr_init(&loc_list);

	netif_addr_lock_bh(pport_dev);
	netdev_for_each_mc_addr(ha, pport_dev)
		pport_dev_filter_add_shadow(&loc_list, ha->addr, pport_dev->addr_len);
	netif_addr_unlock_bh(pport_dev);

	netdev_hw_addr_list_for_each(ha, &loc_list) {
		ret = pport_dev_mc_filter_add(pport, ha, pport_dev->addr_len);
		if (ret)
			netdev_err(pport_dev,
				   "MAC[%2x:%2x:%2x:%2x:%2x:%2x] multicast add failed\n",
				   ha->addr[0], ha->addr[1],
				   ha->addr[2], ha->addr[3],
				   ha->addr[4], ha->addr[5]);
	}

	pport_free_hw_addr_list(&loc_list);
}

static void pport_dev_delete_old_mc(struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct netdev_hw_addr *shadow_ha;

	netdev_hw_addr_list_for_each(shadow_ha, &pport->mc)
		if (pport_dev_mc_filter_delete(pport, shadow_ha,
					       dev->addr_len))
			break;
}

static void pport_dev_configure_hw_filter(struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	int multicast_entries;

	if (dev->flags & IFF_PROMISC) {
		pport_promisc_set(dev, true);
		return;
	}

	multicast_entries = min_t(u16, netdev_mc_count(dev), pport->max_mac_filter.multicast);
	/* Check that HW has enough entries to store all mac addresses */
	if ((netdev_uc_count(dev) + multicast_entries + 1) > pport->max_mac_filter.mac) {
		pport_promisc_set(dev, true);
		return;
	}

	/* Check that HW has enough entries to store all unicast addresses */
	if (netdev_uc_count(dev) > pport->max_mac_filter.unicast) {
		pport_promisc_set(dev, true);
		return;
	}

	pport_promisc_set(dev, false);

	/* Remove old ucast entries from uc list */
	pport_dev_delete_old_uc(dev);
	/* Add new ucast entries to uc list */
	pport_dev_add_new_uc(dev);

	if (dev->flags & IFF_ALLMULTI) {
		pport_allmulti_set(dev, true);
		return;
	}

	/* Check that HW has enough entries to store all multicast addresses */
	if ((netdev_uc_count(dev) + netdev_mc_count(dev) + 1) > pport->max_mac_filter.mac) {
		pport_allmulti_set(dev, true);
		return;
	}

	if (netdev_mc_count(dev) > pport->max_mac_filter.multicast) {
		pport_allmulti_set(dev, true);
		return;
	}

	pport_allmulti_set(dev, false);

	/* Remove old mcast entries from mc list */
	pport_dev_delete_old_mc(dev);
	/* Add new mcast entries to mc list */
	pport_dev_add_new_mc(dev);

}


void pport_sync_rx_mode(struct work_struct *ws)
{
	struct pport_dev_priv *pport = container_of(ws, struct pport_dev_priv,
						  sync_rx_mode);
	struct net_device *pport_dev = pport->dev;

	pport->sync_rx_mode_sched = false;

	mutex_lock(&pport->sync_rx_mode_mtx);
	pport_dev_configure_hw_filter(pport_dev);
	mutex_unlock(&pport->sync_rx_mode_mtx);
}

static void pport_dev_set_rx_mode(struct net_device *pport_dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(pport_dev);

	dev_mc_sync(pport_dev_priv(pport_dev)->real_dev, pport_dev);
	dev_uc_sync(pport_dev_priv(pport_dev)->real_dev, pport_dev);

	if (!pport->sync_rx_mode_sched) {
		schedule_work(&pport->sync_rx_mode);
		pport->sync_rx_mode_sched = true;
	}
}

static void pport_set_link_modes(unsigned long *dst, u64 link_modes)
{
	int bit;

	bitmap_zero(dst, PPORT_LINK_MODE_MASK_NBITS);

	for (bit = 0; bit < PPORT_LINK_MODE_MASK_NBITS; bit++)
		if (BIT(bit) & link_modes)
			__set_bit(bit, dst);
}

static int pport_get_supported_link_modes(struct pport_dev_priv *pport)
{
	u64 supported = 0;
	int err;

	err = pport_hw_link_modes_get_supported(pport, pport->pport_id,
						&supported);
	if (err)
		return err;

	pport_set_link_modes(pport->ksettings.link_modes.supported,
			     supported);
	return 0;
}

static int pport_set_adv_link_modes(struct pport_dev_priv *pport)
{
	u64 adv = 0;
	int err;

	err = pport_hw_link_advertising_get(pport, pport->pport_id, &adv);
	if (err)
		return err;

	pport_set_link_modes(pport->ksettings.link_modes.advertising, adv);
	return 0;
}


int pport_get_port_info(struct pport_dev_priv *pport)
{
	int err;

	err = pport_get_supported_link_modes(pport);
	if (err)
		return -EFAULT;

	err = pport_set_adv_link_modes(pport);
	if (err)
		return -EFAULT;

	err = pport_hw_link_autoneg_get(pport, pport->pport_id,
					&pport->ksettings.base.autoneg);
	if (err)
		return -EFAULT;

	pport->ksettings.base.speed = SPEED_UNKNOWN;
	pport->ksettings.base.duplex = DUPLEX_UNKNOWN;

	err = pport_hw_link_type_get(pport, pport->pport_id,
				     &pport->ksettings.base.port);
	if (err)
		return -EFAULT;

	if (pport->ksettings.base.port == PORT_TP) {
		err = pport_hw_eth_tp_mdix_get(pport, pport->pport_id,
				       &pport->ksettings.base.eth_tp_mdix_ctrl);
		if (err)
			return -EFAULT;
	}

	err = pport_hw_max_mac_filter_get(pport, pport->pport_id,
					  &pport->max_mac_filter.mac,
					  &pport->max_mac_filter.unicast,
					  &pport->max_mac_filter.multicast);
	if (err)
		return -EFAULT;
	return 0;
}

/*
 * pport network devices have devices nesting below it, and are a special
 * "super class" of normal network devices; split their locks off into a
 * separate class since they always nest.
 */
static struct lock_class_key pport_netdev_xmit_lock_key;
static struct lock_class_key pport_netdev_addr_lock_key;

static void pport_dev_set_lockdep_one(struct net_device *dev,
				     struct netdev_queue *txq,
				     void *_subclass)
{
	lockdep_set_class_and_subclass(&txq->_xmit_lock,
				       &pport_netdev_xmit_lock_key,
				       *(int *)_subclass);
}

static void pport_dev_set_lockdep_class(struct net_device *dev, int subclass)
{
	lockdep_set_class_and_subclass(&dev->addr_list_lock,
				       &pport_netdev_addr_lock_key,
				       subclass);
	netdev_for_each_tx_queue(dev, pport_dev_set_lockdep_one, &subclass);
}

static int pport_dev_get_lock_subclass(struct net_device *dev)
{
	return pport_dev_priv(dev)->nest_level;
}


static struct device_type pport_type = {
	.name	= "pport",
};

static const struct net_device_ops pport_netdev_ops;

#ifdef PPORT_XFRM
static const struct xfrmdev_ops pport_xfrm_ops;

void *pport_xfrm_get(struct net_device *netdev)
{
	struct pport_dev_priv *pport;

	if (netdev == NULL)
		return NULL;

	pport = pport_dev_priv(netdev);
	if (pport == NULL)
		return NULL;

	return pport->xfrm_opaque;
}
EXPORT_SYMBOL(pport_xfrm_get);

int pport_xfrm_register(struct net_device *netdev,
			void *opaque, const struct xfrmdev_ops *ops)
{
	struct pport_dev_priv *pport;

	if (netdev == NULL)
		return -ENODEV;

	pport = pport_dev_priv(netdev);
	if (pport == NULL)
		return -ENODEV;

	pport->xfrm_opaque = opaque;
	pport->xfrm_ops = ops;

	return 0;
}
EXPORT_SYMBOL(pport_xfrm_register);


void pport_xfrm_deregister(struct net_device *netdev)
{
	struct pport_dev_priv *pport;

	if (netdev == NULL)
		return;

	pport = pport_dev_priv(netdev);
	if (pport == NULL)
		return;

	pport->xfrm_opaque = NULL;
	pport->xfrm_ops = NULL;
}
EXPORT_SYMBOL(pport_xfrm_deregister);


#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0)
static int pport_xfrm_add_state(struct xfrm_state *x, struct netlink_ext_ack *extack)
#else
static int pport_xfrm_add_state(struct xfrm_state *x)
#endif
{
	struct pport_dev_priv *pport;
	struct net_device *netdev;

	if (x == NULL)
		return -EINVAL;

	netdev = x->xso.dev;
	if (netdev == NULL)
		return -EINVAL;

	pport = pport_dev_priv(netdev);

	if (pport->xfrm_opaque == NULL || pport->xfrm_ops == NULL)
		return 0; // -ENODEV;

	if (pport->xfrm_ops->xdo_dev_state_add == NULL)
		return 0; // -ENODEV;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0)
	return pport->xfrm_ops->xdo_dev_state_add(x, extack);
#else
	return pport->xfrm_ops->xdo_dev_state_add(x);
#endif
}

static void pport_xfrm_del_state(struct xfrm_state *x)
{
	struct pport_dev_priv *pport;
	struct net_device *netdev;

	if (x == NULL)
		return;

	netdev = x->xso.dev;
	if (netdev == NULL)
		return;

	pport = pport_dev_priv(netdev);

	if (pport->xfrm_opaque == NULL || pport->xfrm_ops == NULL)
		return;

	if (pport->xfrm_ops->xdo_dev_state_add == NULL)
		return;

	pport->xfrm_ops->xdo_dev_state_delete(x);
}

static void pport_xfrm_free_state(struct xfrm_state *x)
{
	struct pport_dev_priv *pport;
	struct net_device *netdev;

	if (x == NULL)
		return;

	netdev = x->xso.dev;
	if (netdev == NULL)
		return;

	pport = pport_dev_priv(netdev);

	if (pport->xfrm_opaque == NULL || pport->xfrm_ops == NULL)
		return;

	if (pport->xfrm_ops->xdo_dev_state_add == NULL)
		return;

	pport->xfrm_ops->xdo_dev_state_free(x);
}

/*
 * Per-packet to offload
 */
static bool pport_xfrm_offload_ok(struct sk_buff *skb,
		struct xfrm_state *x)
{
	struct pport_dev_priv *pport;
	struct net_device *netdev;

	if (x == NULL)
		return false;

	netdev = x->xso.dev;
	if (netdev == NULL)
		return false;

	pport = pport_dev_priv(netdev);

	if (pport->xfrm_opaque == NULL || pport->xfrm_ops == NULL)
		return false;

	if (pport->xfrm_ops->xdo_dev_offload_ok == NULL)
		return false;

	return pport->xfrm_ops->xdo_dev_offload_ok(skb, x);
}

static const struct xfrmdev_ops pport_xfrmdev_ops = {
	.xdo_dev_state_add = pport_xfrm_add_state,
	.xdo_dev_state_delete = pport_xfrm_del_state,
	.xdo_dev_state_free = pport_xfrm_free_state,
	.xdo_dev_offload_ok = pport_xfrm_offload_ok,
};

#endif

static int pport_dev_init(struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct net_device *real_dev = pport->real_dev;
	int err = 0;
	static u16 pport_numerator = 1;
	u64 mac_val;
	char mac_buff[ETH_ALEN];
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0)
	u8 mac_val_u8[ETH_ALEN];
#endif

	netif_carrier_off(dev);

	dev->flags  = real_dev->flags & ~(IFF_UP | IFF_PROMISC | IFF_ALLMULTI |
					  IFF_MASTER | IFF_SLAVE);

	/* The pport does not have it's own pport_hw_ops at this stage. It takes
	 * all features from parent real_dev, no features can be set by user (hw_features=0).
	 * Features that are exceptions from parent real_dev, are in following defines.
	 */

	/* Not support loopback & vlan_features */
	dev->features = real_dev->features & ~(PPORT_FEAT_DISABLE);
	dev->vlan_features = real_dev->vlan_features & ~(PPORT_FEAT_DISABLE);

	dev->features |= PPORT_FEAT_ENABLE;

#ifdef PPORT_XFRM
	/* Figure out if we NETIF_F_HW_ESP_TX_CSUM_BIT is worth it */
	dev->xfrmdev_ops = &pport_xfrmdev_ops;
	dev->hw_enc_features |= NETIF_F_HW_ESP;
	dev->hw_features |= NETIF_F_HW_ESP;
#else
	/* No user feature changes.*/
	dev->hw_features = 0;
#endif

	dev->gso_max_size = real_dev->gso_max_size;
	dev->gso_max_segs = real_dev->gso_max_segs;

	/* ipv6 shared card related stuff */
	dev->dev_id = real_dev->dev_id;

	/* NOTE!!!!!!!!!!!!!
	 * pport_hw_mac_get will do _NOTHING_ if there is no
	 * hwops backing the device, to avoid using stack memory
	 * in dev_addr we prepop with the previous value
	 */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0)
	ether_addr_copy(mac_buff, dev->dev_addr);
#else
	memcpy(mac_buff, dev->dev_addr, sizeof(mac_buff));
#endif
	err = pport_hw_mac_get(pport, pport->pport_id, mac_buff);
	if (err)
		return -EFAULT;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0)
	dev_addr_set(dev, mac_buff);
#else
	memcpy(dev->dev_addr, mac_buff, sizeof(mac_buff));
#endif
	/* If no hw_addr, set predictable mac_address, use real_mac_addr as base */
	if (is_zero_ether_addr(dev->dev_addr)) {
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0)
		eth_hw_addr_inherit(dev, real_dev);
#else
		ether_addr_copy(dev->dev_addr, real_dev->dev_addr);
#endif

		mac_val = ether_addr_to_u64(dev->dev_addr) + pport_numerator;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0)
		u64_to_ether_addr(mac_val, mac_val_u8);
		eth_hw_addr_set(dev, mac_val_u8);
#else
		u64_to_ether_addr(mac_val, dev->dev_addr);
#endif
		pport_numerator++;
	}
	if (is_zero_ether_addr(dev->broadcast))
		memcpy(dev->broadcast, real_dev->broadcast, dev->addr_len);

#if IS_ENABLED(CONFIG_FCOE)
	dev->fcoe_ddp_xid = real_dev->fcoe_ddp_xid;
#endif

	dev->needed_headroom = real_dev->needed_headroom + CUSTOM_META_TAG_LEN + PPORT_HLEN;
	dev->hard_header_len = real_dev->hard_header_len;

	dev->netdev_ops = &pport_netdev_ops;

	SET_NETDEV_DEVTYPE(dev, &pport_type);

	pport_dev_set_lockdep_class(dev, pport_dev_get_lock_subclass(dev));

	pport->pport_pcpu_stats =
		netdev_alloc_pcpu_stats(struct pport_pcpu_stats);
	if (!pport->pport_pcpu_stats)
		return -ENOMEM;

	err = pport_get_port_info(pport);
	if (err)
		return -EFAULT;
	return err;
}

static int pport_dev_set_features(struct net_device *dev,
	netdev_features_t features)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	netdev_features_t changed = dev->features ^ features;
	u32 hw_feat = 0;
	int ret = 0;

	/* dev->features is not changed, or changes are irrelevant  */
	if (!(changed & NETIF_F_PPORT_HW_MASK))
		return 0;

	/* hw_feat is not to be confused with dev->hw_features ! */
	if (features & NETIF_F_RXCSUM)
		hw_feat |= PPORT_HW_F_RXCSUM;

	if (features & NETIF_F_CSUM_MASK)
		hw_feat |= PPORT_HW_F_CSUM_MASK;

	ret = pport_hw_set_features(pport, pport->pport_id, hw_feat);
	return ret;
}

/* Because the nature of pport is to imitate parent real_dev, this 'fix_features'
 * function in fact 'sets' features according to its own logic,
 * and does not consider the received 'feature' parameter.
 */
static netdev_features_t pport_dev_fix_features(struct net_device *dev,
	netdev_features_t features)
{
	struct net_device *real_dev = pport_dev_priv(dev)->real_dev;
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct pport_hw_ops_features_t *ops_feat = pport->ops_feat;

	/* Resync features from real_dev, adding own constraints */
	features = (real_dev->features & ~PPORT_FEAT_DISABLE);
	features |= PPORT_FEAT_ENABLE;

	/* If port has hw_feature_ops, synch according to own feature_ops */
	if (ops_feat) {
		features &= ~NETIF_F_PPORT_HW_MASK;
		/* Add own fixed features */
		features |= ops_feat->valid_features & ~ops_feat->cfg_features;
		/* wanted_features are for hw_ops, since default pport hw_feature=0 */
		features |= dev->wanted_features;
	}

	return features;
}

static int pport_ethtool_set_link_ksettings(struct net_device *dev,
				       const struct ethtool_link_ksettings *cmd)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	u8 tp_mdix_ctrl = cmd->base.eth_tp_mdix_ctrl;
	unsigned long adv = 0;
	u32 speed = 0;
	u8 hw_autoneg;
	u8 hw_duplex;
	int err;

	//might_sleep();

	/* set mdix only if supported */
	if (tp_mdix_ctrl &&
	    tp_mdix_ctrl != pport->ksettings.base.eth_tp_mdix_ctrl) {
		err = pport_hw_eth_tp_mdix_set(pport, pport->pport_id,
					       tp_mdix_ctrl);
		if (err)
			return -EOPNOTSUPP;

		pport->ksettings.base.eth_tp_mdix_ctrl = tp_mdix_ctrl;
	}

	if (cmd->base.speed == SPEED_UNKNOWN) {
		/* Get initial speed
		 *
		 * this happens when ethtool set command is run
		 * before "ifconfig <iface> up" or link is down
		 */
		err = pport_hw_link_speed_get(pport, pport->pport_id, &speed);
		if (err)
			return -EOPNOTSUPP;
	} else {
		speed = cmd->base.speed;
	}

	/* Check autoneg off config */
	if (cmd->base.autoneg == AUTONEG_DISABLE &&
	    (!cmd->base.speed ||
	     (cmd->base.duplex != DUPLEX_HALF &&
	      cmd->base.duplex != DUPLEX_FULL)))
		return -EINVAL;

	if (!(*pport->ksettings.link_modes.supported & SUPPORTED_Autoneg) &&
	    cmd->base.autoneg == AUTONEG_ENABLE)
		return -EOPNOTSUPP;

	if (speed > 100 && cmd->base.duplex == DUPLEX_HALF)
		return -EOPNOTSUPP;

	pport_set_link_modes(&adv, *cmd->link_modes.advertising);

	/* if the port also supports 2.5G then it's an NBaseT port */
	if ((speed == 10000 || speed == 40000) &&
	    !(ethtool_link_ksettings_test_link_mode(&(pport->ksettings), supported, 2500baseT_Full)) &&
	    cmd->base.autoneg == AUTONEG_ENABLE) {
		hw_autoneg = 0;
		hw_duplex = DUPLEX_FULL;
	} else {
		hw_autoneg = cmd->base.autoneg;
		hw_duplex = cmd->base.duplex;
	}

	pport_hw_state_set(pport, pport->pport_id, 2);
	//msleep(5);

	err = pport_hw_link_ksettings_set(pport, pport->pport_id, hw_autoneg,
					  speed, hw_duplex);
	if (err)
		return -EOPNOTSUPP;

	pport->ksettings.base.autoneg = cmd->base.autoneg;
	pport->ksettings.base.speed = speed;
	pport->ksettings.base.duplex = cmd->base.duplex;
	pport_get_supported_link_modes(pport);

	/* check if advertise changed */
	if (!adv)
		return 0;

	/* We make sure that we don't pass unsupported values in to the PHY */
	adv &= *pport->ksettings.link_modes.supported;
	adv |= ADVERTISED_Autoneg;

	if (adv != *pport->ksettings.link_modes.advertising) {
		err = pport_hw_link_advertising_set(pport, pport->pport_id,
						    adv);
		if (err)
			return -EOPNOTSUPP;

		pport_set_link_modes(pport->ksettings.link_modes.advertising,
				     adv);
	}

	return 0;
}

static int pport_ratelimit_link_ksettings(struct pport_dev_priv *pport,
					   struct ethtool_link_ksettings *cmd)
{
	u64 lp_adv = 0;
	int err;

	if (__ratelimit(&pport->ratelimit)) {
		err = pport_hw_link_ksettings_get(pport, pport->pport_id, &cmd->base.autoneg,
					  &cmd->base.speed, &cmd->base.duplex);
		if (!err && cmd->base.autoneg) {
			err = pport_hw_link_lp_advertising_get(pport, pport->pport_id, &lp_adv);
			if (err)
				return err;
			pport_set_link_modes(cmd->link_modes.lp_advertising, lp_adv);
			bitmap_copy(pport->ksettings.link_modes.advertising,
				    (unsigned long *)cmd->link_modes.advertising,
				    PPORT_LINK_MODE_MASK_NBITS);
		}
		return err;
	}

	cmd->base.autoneg = pport->ksettings.base.autoneg;
	cmd->base.speed  = pport->ksettings.base.speed;
	cmd->base.duplex = pport->ksettings.base.duplex;

	if (cmd->base.autoneg)
		bitmap_copy((unsigned long *)cmd->link_modes.advertising,
			    pport->ksettings.link_modes.advertising,
			    PPORT_LINK_MODE_MASK_NBITS);

	return 0;
}

static int pport_ethtool_get_link_ksettings(struct net_device *dev,
					   struct ethtool_link_ksettings *cmd)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	int err;

	bitmap_copy((unsigned long *)cmd->link_modes.supported,
		    pport->ksettings.link_modes.supported,
		    PPORT_LINK_MODE_MASK_NBITS);
	cmd->base.port = pport->ksettings.base.port;
	cmd->base.eth_tp_mdix_ctrl = pport->ksettings.base.eth_tp_mdix_ctrl;

	if (!netif_running(dev) || !netif_carrier_ok(dev)) {
		cmd->base.speed = SPEED_UNKNOWN;
		cmd->base.duplex = DUPLEX_UNKNOWN;
		cmd->base.autoneg = pport->ksettings.base.autoneg;
		return 0;
	}
	/* can't skip if the speed or duplex isn't set */
	if (pport->ksettings.base.speed == SPEED_UNKNOWN ||
	    pport->ksettings.base.duplex == DUPLEX_UNKNOWN) {
		err = pport_hw_link_ksettings_get(pport, pport->pport_id,
						  &cmd->base.autoneg,
						  &cmd->base.speed,
						  &cmd->base.duplex);
		if (err) {
			netdev_err(dev, "failed to get port ksettings\n");
			return -EOPNOTSUPP;
		}
	} else {
		err = pport_ratelimit_link_ksettings(pport, cmd);
		if (err)
			return -EOPNOTSUPP;
	}

	pport->ksettings.base.autoneg = cmd->base.autoneg;
	pport->ksettings.base.speed = cmd->base.speed;
	pport->ksettings.base.duplex = cmd->base.duplex;
	/* no speed or duplex treat as link down */
	if (pport->ksettings.base.speed == SPEED_UNKNOWN ||
	    pport->ksettings.base.duplex == DUPLEX_UNKNOWN) {
		pport_hw_state_set(pport, pport->pport_id, 2);
		netif_carrier_off(dev);
		if (netif_msg_link(pport))
			netdev_info(dev, "link down\n");
	}

	return 0;
}

static void pport_ethtool_get_drvinfo(struct net_device *dev,
				     struct ethtool_drvinfo *info)
{
	strscpy(info->driver, pport_fullname, sizeof(info->driver));
	strscpy(info->version, pport_version, sizeof(info->version));
	strscpy(info->fw_version, "N/A", sizeof(info->fw_version));
}

static int pport_ethtool_get_module_info(struct net_device *dev,
					 struct ethtool_modinfo *modinfo)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	int err;

	if (pport->ksettings.base.port != PORT_FIBRE)
		return -EOPNOTSUPP;

	err = pport_hw_get_module_info(pport, pport->pport_id, &modinfo->type,
				       &modinfo->eeprom_len);
	if (err)
		return -EOPNOTSUPP;

	pport->sff_type = modinfo->type;

	return 0;
}

static int pport_ethtool_get_module_eeprom(struct net_device *dev,
					   struct ethtool_eeprom *ee,
					   u8 *data)
{
	const struct pport_dev_priv *pport = pport_dev_priv(dev);
	int err;
	u8 data2[256] = {0};

	if (!pport->sff_type)
		return -EOPNOTSUPP;

	err = pport_hw_get_module_eeprom(pport, pport->pport_id,
					 data2, 256);
	if (err)
		return -EOPNOTSUPP;
	/* lie to ethtool about diags being available on page 3 for QSFPs */
	if (pport->sff_type == ETH_MODULE_SFF_8436 ||
	    pport->sff_type == ETH_MODULE_SFF_8636)
	  data2[2] |= BIT(2);
	memcpy(data, data2 + ee->offset, ee->len);

	return 0;
}

static int pport_ethtool_get_ts_info(struct net_device *dev,
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 11, 0)
				    struct kernel_ethtool_ts_info *info)
#else
				    struct ethtool_ts_info *info)
#endif
{
	info->so_timestamping = SOF_TIMESTAMPING_RX_SOFTWARE |
				SOF_TIMESTAMPING_SOFTWARE;
	info->phc_index = -1;

	return 0;
}

static void pport_ethtool_get_strings(struct net_device *dev,
					 u32 stringset, u8 *data)
{
	switch (stringset) {
	case ETH_SS_STATS:
		memcpy(data, *pport_gstrings_stats,
		       sizeof(pport_gstrings_stats));
		data += sizeof(pport_gstrings_stats);
#ifdef CONFIG_PPORT_STATS64_HW_STATS
		memcpy(data, *pport_sw_gstrings_stats,
		       sizeof(pport_sw_gstrings_stats));
		data += sizeof(pport_sw_gstrings_stats);
#endif
#ifdef CONFIG_CUST_STATS
		memcpy(data, cust_name(0),
		       cust_num_stats() * CUST_STAT_NAME_SZ);
#endif

		break;
	default:
		break;
	}

}

static int pport_set_pauseparam(struct net_device *dev,
				  struct ethtool_pauseparam *pause)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	int ret;

	ret = pport_hw_set_pauseparam(pport, pport->pport_id,
				      &pause->autoneg, &pause->rx_pause,
				      &pause->tx_pause);
	if (ret)
		return ret;

	return 0;
}

static void pport_get_pauseparam(struct net_device *dev,
				  struct ethtool_pauseparam *pause)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);

	pport_hw_get_pauseparam(pport, pport->pport_id,
				&pause->autoneg, &pause->rx_pause,
				&pause->tx_pause);
}

static int pport_get_fecparam(struct net_device *dev,
				struct ethtool_fecparam *fec_algo)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);

	return pport_hw_get_fecparam(pport, pport->pport_id,
			      &fec_algo->active_fec, &fec_algo->fec);
}

static int pport_set_fecparam(struct net_device *dev,
				 struct ethtool_fecparam *fec_algo)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);

	return pport_hw_set_fecparam(pport, pport->pport_id,
				    &fec_algo->active_fec, &fec_algo->fec);
}

static int pport_ethtool_set_phys_id(struct net_device *netdev,
			    enum ethtool_phys_id_state state)
{
	struct pport_dev_priv *pport = pport_dev_priv(netdev);

	switch (state) {
	case ETHTOOL_ID_ACTIVE:
		return 1;	/* cycle on/off once per second */
	case ETHTOOL_ID_INACTIVE:
	case ETHTOOL_ID_ON:
	case ETHTOOL_ID_OFF:
		return pport_hw_set_phys_id(pport, pport->pport_id, state);
	}

	return 0;
}

static int pport_ethtool_get_sset_count(struct net_device *dev, int sset)
{
	switch (sset) {
	case ETH_SS_STATS:
#ifdef CONFIG_CUST_STATS
	return (PPORT_PORT_CNT_MAX + cust_num_stats());
#else
		return PPORT_PORT_CNT_MAX;
#endif
	default:
		return -EOPNOTSUPP;
	}
}

static void _pport_dev_get_stats64(struct net_device *dev,
				 struct rtnl_link_stats64 *stats)
{
	struct pport_pcpu_stats *p;
	u32 rx_errors = 0, tx_dropped = 0;
	int i;

	for_each_possible_cpu(i) {
		u64 rxpackets, rxbytes, txpackets, txbytes;
		unsigned int start;

		p = per_cpu_ptr(pport_dev_priv(dev)->pport_pcpu_stats, i);
		do {
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0)
			start = u64_stats_fetch_begin(&p->syncp);
#else
			start = u64_stats_fetch_begin_irq(&p->syncp);
#endif
			rxpackets	= p->rx_packets;
			rxbytes		= p->rx_bytes;
			txpackets	= p->tx_packets;
			txbytes		= p->tx_bytes;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0)
		} while (u64_stats_fetch_retry(&p->syncp, start));
#else
		} while (u64_stats_fetch_retry_irq(&p->syncp, start));

#endif
		stats->rx_packets	+= rxpackets;
		stats->rx_bytes		+= rxbytes;
		stats->tx_packets	+= txpackets;
		stats->tx_bytes		+= txbytes;
		/* rx_errors & tx_dropped are u32 */
		rx_errors	+= p->rx_errors;
		tx_dropped	+= p->tx_dropped;
	}
	stats->rx_errors  = rx_errors;
	stats->tx_dropped = tx_dropped;
}

static void pport_ethtool_get_ethtool_stats(struct net_device *dev,
					    struct ethtool_stats *stats,
					    u64 *data)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	u64 port_stats[PPORT_PORT_HW_CNT_MAX];
	size_t size = sizeof(port_stats);
#ifdef CONFIG_PPORT_STATS64_HW_STATS
	struct rtnl_link_stats64 nl_stats = {0};
	u64 port_sw_stats[PPORT_PORT_SW_CNT_MAX];
#endif
#ifdef CONFIG_CUST_STATS
	u64 *port_cust_stats;
	size_t csize = cust_num_stats() * sizeof(u64);
	int err;
#endif

	if (pport_hw_get_ethtool_stats(pport, pport->pport_id, port_stats,
				       size)) {
		pr_err("fail get stats for port %d\n", pport->pport_id);
		return;
	}
	memcpy(data, port_stats, sizeof(port_stats));
	data += PPORT_PORT_HW_CNT_MAX;

#ifdef CONFIG_PPORT_STATS64_HW_STATS
	_pport_dev_get_stats64(dev, &nl_stats);
	port_sw_stats[PPORT_SW_RX_PKTS_CNT]    = nl_stats.rx_packets;
	port_sw_stats[PPORT_SW_RX_OCTETS_CNT]  = nl_stats.rx_bytes;
	port_sw_stats[PPORT_SW_TX_PKTS_CNT]    = nl_stats.tx_packets;
	port_sw_stats[PPORT_SW_TX_OCTETS_CNT]  = nl_stats.tx_bytes;
	port_sw_stats[PPORT_SW_RX_ERRS_CNT]    = nl_stats.rx_errors;
	port_sw_stats[PPORT_SW_TX_DROPPED_CNT] = nl_stats.tx_dropped;

	memcpy(data, port_sw_stats, sizeof(port_sw_stats));
	data += PPORT_PORT_SW_CNT_MAX;
#endif

#ifdef CONFIG_CUST_STATS
	if (!cust_num_stats())
		return;
	port_cust_stats = kmalloc(csize, GFP_KERNEL);
	if (!port_cust_stats) {
		netdev_err(dev, "eth_get_stats: out of memory failure, set zeros\n");
		goto fail;
	}
	err = cust_stats_get(dev, port_cust_stats, csize);
	if (err)
		goto fail;
	memcpy(data, port_cust_stats, csize);
	return;
fail:
	memset(data, 0, csize);
#endif
}

#ifndef CONFIG_PPORT_STATS64_HW_STATS
static void pport_dev_get_stats64(struct net_device *dev,
				 struct rtnl_link_stats64 *stats)
{
	_pport_dev_get_stats64(dev, stats);
}
#else
static void pport_dev_get_stats64(struct net_device *dev,
				 struct rtnl_link_stats64 *stats)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	u64 port_hw_stats[PPORT_PORT_HW_CNT_MAX];
	size_t size = sizeof(port_hw_stats);

	memset(port_hw_stats, 0, size);

	if (pport_hw_get_ethtool_cached_stats(pport, pport->pport_id, port_hw_stats,
				       size)) {
		pr_err("fail get stats for port %d\n", pport->pport_id);
		return;
	}
	stats->rx_packets  = port_hw_stats[PPORT_PORT_GOOD_UC_PKTS_RCV_CNT] +
			     port_hw_stats[PPORT_PORT_MC_PKTS_RCV_CNT] +
			     port_hw_stats[PPORT_PORT_BRDC_PKTS_RCV_CNT];

	stats->rx_bytes    = port_hw_stats[PPORT_PORT_GOOD_OCTETS_RCV_CNT];

	stats->tx_packets  = port_hw_stats[PPORT_PORT_GOOD_UC_PKTS_SENT_CNT] +
			     port_hw_stats[PPORT_PORT_MC_PKTS_SENT_CNT] +
			     port_hw_stats[PPORT_PORT_BRDC_PKTS_SENT_CNT];

	stats->tx_bytes    = port_hw_stats[PPORT_PORT_GOOD_OCTETS_SENT_CNT];

	stats->rx_errors   = port_hw_stats[PPORT_PORT_UNDERSIZE_PKTS_CNT] +
			     port_hw_stats[PPORT_PORT_FRAGMENTS_PKTS_CNT] +
			     port_hw_stats[PPORT_PORT_OVERSIZE_PKTS_CNT] +
			     port_hw_stats[PPORT_PORT_JABBER_PKTS_CNT] +
			     port_hw_stats[PPORT_PORT_MAC_RCV_ERROR_CNT] +
			     port_hw_stats[PPORT_PORT_BAD_CRC_CNT];

	stats->rx_dropped  = port_hw_stats[PPORT_PORT_DROP_EVENTS_CNT];

	stats->tx_dropped  = port_hw_stats[PPORT_PORT_MAC_TRANSMIT_ERR_CNT] +
			     port_hw_stats[PPORT_PORT_EXCESSIVE_COLLISIONS_CNT];
}

#endif

#ifdef CONFIG_NET_POLL_CONTROLLER
static void pport_dev_poll_controller(struct net_device *dev)
{
}

static int pport_dev_netpoll_setup(struct net_device *dev,
				   struct netpoll_info *npinfo)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct net_device *real_dev = pport->real_dev;
	struct netpoll *netpoll;
	int err = 0;

	netpoll = kzalloc(sizeof(*netpoll), GFP_KERNEL);
	err = -ENOMEM;
	if (!netpoll)
		goto out;

	err = __netpoll_setup(netpoll, real_dev);
	if (err) {
		kfree(netpoll);
		goto out;
	}

	pport->netpoll = netpoll;

out:
	return err;
}

static void pport_dev_netpoll_cleanup(struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct netpoll *netpoll = pport->netpoll;

	if (!netpoll)
		return;

	pport->netpoll = NULL;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0)
	__netpoll_free(netpoll);
#else
	__netpoll_free_async(netpoll);
#endif
}
#endif /* CONFIG_NET_POLL_CONTROLLER */

static int pport_dev_get_iflink(const struct net_device *dev)
{
	struct net_device *real_dev = pport_dev_priv(dev)->real_dev;

	return real_dev->ifindex;
}

static u32 pport_ethtool_get_msglevel(struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);

	return pport->msg_enable;
}

static void pport_ethtool_set_msglevel(struct net_device *dev, u32 val)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);

	pport->msg_enable = val;
}

static const struct ethtool_ops pport_ethtool_ops = {
	.set_link_ksettings	= pport_ethtool_set_link_ksettings,
	.get_link_ksettings	= pport_ethtool_get_link_ksettings,
	.get_drvinfo	        = pport_ethtool_get_drvinfo,
	.get_link		= ethtool_op_get_link,
	.get_module_info	= pport_ethtool_get_module_info,
	.get_module_eeprom	= pport_ethtool_get_module_eeprom,
	.get_ts_info		= pport_ethtool_get_ts_info,
	.get_strings		= pport_ethtool_get_strings,
	.get_sset_count		= pport_ethtool_get_sset_count,
	.get_pauseparam		= pport_get_pauseparam,
	.set_pauseparam		= pport_set_pauseparam,
	.get_fecparam		= pport_get_fecparam,
	.set_fecparam		= pport_set_fecparam,
	.set_phys_id		= pport_ethtool_set_phys_id,
	.get_ethtool_stats	= pport_ethtool_get_ethtool_stats,
	.get_msglevel		= pport_ethtool_get_msglevel,
	.set_msglevel		= pport_ethtool_set_msglevel,
};

static const struct net_device_ops pport_netdev_ops = {
	.ndo_change_mtu		= pport_dev_change_mtu,
	.ndo_init		= pport_dev_init,
	/*.ndo_uninit		= pport_dev_uninit, - deleted, not needed */
	.ndo_open		= pport_dev_open,
	.ndo_stop		= pport_dev_stop,
	.ndo_start_xmit         = pport_dev_hard_start_xmit,
	.ndo_validate_addr	= eth_validate_addr,
	.ndo_set_mac_address	= pport_dev_set_mac_address,
	.ndo_set_rx_mode	= pport_dev_set_rx_mode,
	.ndo_change_rx_flags	= pport_dev_change_rx_flags,
	/*.ndo_do_ioctl		= pport_dev_ioctl, - deleted, irrelevant */
	.ndo_get_stats64	= pport_dev_get_stats64,
#if IS_ENABLED(CONFIG_FCOE)
	.ndo_fcoe_ddp_setup	= pport_dev_fcoe_ddp_setup,
	.ndo_fcoe_ddp_done	= pport_dev_fcoe_ddp_done,
	.ndo_fcoe_enable	= pport_dev_fcoe_enable,
	.ndo_fcoe_disable	= pport_dev_fcoe_disable,
	.ndo_fcoe_get_wwn	= pport_dev_fcoe_get_wwn,
	.ndo_fcoe_ddp_target	= pport_dev_fcoe_ddp_target,
#endif
#ifdef CONFIG_NET_POLL_CONTROLLER
	.ndo_poll_controller	= pport_dev_poll_controller,
	.ndo_netpoll_setup	= pport_dev_netpoll_setup,
	.ndo_netpoll_cleanup	= pport_dev_netpoll_cleanup,
#endif
	.ndo_set_features	= pport_dev_set_features,
	.ndo_fix_features	= pport_dev_fix_features,
#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0)
	.ndo_get_lock_subclass  = pport_dev_get_lock_subclass,
#endif
	.ndo_get_iflink		= pport_dev_get_iflink,
};

void *pport_netdev_ops_ptr = (void *) &pport_netdev_ops;
EXPORT_SYMBOL(pport_netdev_ops_ptr);

static void pport_dev_free(struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);

	free_percpu(pport->pport_pcpu_stats);
	pport->pport_pcpu_stats = NULL;
}

#ifdef CUSTOM_FEATURES
int cust_set_dev_data(struct net_device *dev, int len, u32 data[])
{
	struct pport_dev_priv *priv;
	int i;

	if (!is_pport_dev(dev))
		return -ENODEV;

	priv = pport_dev_priv(dev);
	if (unlikely(len > MAX_CUST_DATA_LEN))
		return -EINVAL;
	for (i = 0; i < len; i++)
		priv->cust.data[i] = data[i];

	return 0;
}
EXPORT_SYMBOL(cust_set_dev_data);

int cust_get_dev_data(struct net_device *dev, int len, u32 data[])
{
	struct pport_dev_priv *priv;
	int i;

	if (!is_pport_dev(dev))
		return -ENODEV;
	priv = pport_dev_priv(dev);
	if (unlikely(len > MAX_CUST_DATA_LEN))
		return -EINVAL;
	for (i = 0; i < len; i++)
		data[i] = priv->cust.data[i];

	return 0;
}
EXPORT_SYMBOL(cust_get_dev_data);
#endif

int pport_get_port_tag(struct net_device *dev, u16 *tag)
{
	struct pport_dev_priv *priv;

	if (!is_pport_dev(dev))
		return -ENODEV;

	priv = pport_dev_priv(dev);
	*tag = priv->pport_id;

	return 0;
}
EXPORT_SYMBOL(pport_get_port_tag);

int register_pport_hw_ops(struct net_device *real_dev, u16 port_id,
			  const struct pport_hw_ops *hw_ops)
{
	struct pport_dev_priv *pport;
	struct net_device *netdev;
	int err, max_mtu;
	struct pport_hw_features hw_features = {0};
	struct pport_hw_ops_features_t *ops_feat;
	u32 pport_hw_features;

	ASSERT_RTNL();
	if (unlikely(!rtnl_is_locked()))
		return -EPERM;

	netdev = _pport_find_dev(real_dev, port_id);
	if (!netdev)
		return -EINVAL;

	if (netdev->flags & IFF_UP) {
		netdev_err(netdev, "Can't register hw_ops in admin=IFF_UP\n");
		return -EACCES;
	}

	pport  = pport_dev_priv(netdev);
	pport->cfg_hw_ops = hw_ops;

	err = pport_get_port_info(pport);
	if (err)
		return -EFAULT;

	err = pport_hw_mac_get(pport, pport->pport_id,
			       netdev->perm_addr);
	if (err)
		return -EFAULT;

	/* If mac_addr was not explicitly set, update to new hw_mac_addr */
	if (netdev->addr_assign_type != NET_ADDR_SET)
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0)
		eth_hw_addr_set(netdev, netdev->perm_addr);
#else
		ether_addr_copy(netdev->dev_addr, netdev->perm_addr);
#endif

	/* Fetch max_mtu supported by HW */
	max_mtu = pport_hw_max_mtu_get(pport, pport->pport_id);
	if (max_mtu > ETH_MIN_MTU)
		netdev->max_mtu = max_mtu;
	else
		netdev_warn(netdev, "Invalid HW max_mtu, max_mtu set to %d\n",
			    netdev->max_mtu);
	if (hw_ops->get_features) {
		err = pport_hw_get_features(pport, pport->pport_id, &hw_features);
		if (err)
			return -EFAULT;
		if (hw_features.valid_features & ~PPORT_HW_F_MASK) {
			pr_err("pport_hw_get_features returned invalid mask: 0x%x\n",
			       hw_features.valid_features);
			return -EFAULT;
		}

		pport->ops_feat = kmalloc(sizeof(struct pport_hw_ops_features_t), GFP_KERNEL);
		if (!pport->ops_feat)
			return -ENOMEM;
		ops_feat = pport->ops_feat;

		/* Translate from pport_features to linux_features */
		ops_feat->valid_features = pport_ops_to_linux_feat(hw_features.valid_features);
		ops_feat->cfg_features   = pport_ops_to_linux_feat(hw_features.config_features);

		/* Updating hw_features is not supported by linux_features functions */
		netdev->hw_features &= ~NETIF_F_PPORT_HW_MASK;
		netdev->hw_features |= ops_feat->cfg_features;

		/* Update fixed features, also handled out of linux_features framework */
		netdev->features &= ~NETIF_F_PPORT_HW_MASK;
		netdev->features |= ops_feat->valid_features & ~ops_feat->cfg_features;

		/* As in most drivers, start optional features in 'UP' state */
		netdev->wanted_features &= ~NETIF_F_PPORT_HW_MASK;
		netdev->wanted_features |= ops_feat->cfg_features;
		netdev->features        |= ops_feat->cfg_features;

		/* Trigger features update */
		netdev_update_features(netdev);

		/* There are cases where above call will not trigger pport_hw_set_features(),
		 * there may not have been a feature change at all, or, the change was in fixed features,
		 * it will not be updated in pport_hw_set_features(). Synch hw here.
		 */
		pport_hw_features = linux_to_pport_ops_feat(netdev->features);
		pport_hw_set_features(pport, pport->pport_id, pport_hw_features);

	}


	return 0;
}
EXPORT_SYMBOL(register_pport_hw_ops);

int unregister_pport_hw_ops(struct net_device *real_dev, u16 port_id,
			  const struct pport_hw_ops *hw_ops)
{
	struct pport_dev_priv *pport;
	struct net_device *netdev;

	ASSERT_RTNL();
	if (unlikely(!rtnl_is_locked()))
		return -EPERM;

	netdev = _pport_find_dev(real_dev, port_id);
	if (!netdev)
		return -EINVAL;

	if (netdev->flags & IFF_UP) {
		netdev_err(netdev, "Can't unregister hw_ops in admin=IFF_UP\n");
		return -EACCES;
	}
	netdev->mtu = min(real_dev->mtu, ((unsigned int)ETH_DATA_LEN));
	netdev->max_mtu = ETH_MAX_MTU;

	pport  = pport_dev_priv(netdev);

	pport->cfg_hw_ops = NULL;

	if (pport->ops_feat) {
		/* Roll back configurable features derived from pport_ops. */
		netdev->hw_features     &= ~pport->ops_feat->cfg_features;
		netdev->wanted_features &= ~pport->ops_feat->cfg_features;
		kfree(pport->ops_feat);
		/* Trigger features update w/o hw_ops, features are synched back to real_dev features. */
		netdev_update_features(netdev);
	}

	return 0;
}
EXPORT_SYMBOL(unregister_pport_hw_ops);

void pport_setup(struct net_device *dev)
{
	ether_setup(dev);

	dev->priv_flags		|= IFF_NO_QUEUE;
	dev->priv_flags		|= IFF_UNICAST_FLT;
	dev->priv_flags		&= ~IFF_TX_SKB_SHARING;
	netif_keep_dst(dev);

	dev->netdev_ops		= &pport_netdev_ops;
	dev->ethtool_ops	= &pport_ethtool_ops;
	dev->needs_free_netdev	= true;
	dev->priv_destructor	= pport_dev_free;
	dev->min_mtu		= 0;
	dev->max_mtu		= ETH_MAX_MTU;
	#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0)
	dev->lltx = true;
	#endif

	eth_zero_addr(dev->broadcast);
}
