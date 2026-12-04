/* SPDX-License-Identifier: GPL-2.0 */
/* Copyright (C) 2020 Marvell. */

#ifndef __BEN_PPORT_802_1Q_INC__
#define __BEN_PPORT_802_1Q_INC__

/* OpenWrt 6.12.112 は CONFIG_XFRM_OFFLOAD 無効のため、xfrm 連携はカーネル設定がある場合のみ有効化する */
#ifdef CONFIG_XFRM_OFFLOAD
#define PPORT_XFRM
#endif

#include "if_pport.h"
#include <linux/u64_stats_sync.h>
#include <linux/list.h>
#include "port_tag.h"

/* FIXME: Q&D Debug section. To be deleted */
#if defined(CONFIG_DYNAMIC_DEBUG)
#define pr_pport		pr_debug
#elif defined(DEBUG)
#define pr_pport		pr_warn
#else
#define pr_pport		pr_debug
#endif


/* Bits in pport_hw_ops proprietary features mask */
#define PPORT_HW_F_RXCSUM	BIT(0)
#define PPORT_HW_F_CSUM_MASK	BIT(1)

/* Mask of all known PPORT_HW features */
#define PPORT_HW_F_MASK		(PPORT_HW_F_RXCSUM | PPORT_HW_F_CSUM_MASK)


/* Mask of Linux features to be derived from pport_hw_ops(),
 * instead of being taken from parent real_dev
 */
#define NETIF_F_PPORT_HW_MASK	(NETIF_F_RXCSUM | NETIF_F_HW_CSUM | NETIF_F_IP_CSUM | NETIF_F_IPV6_CSUM)

#define FUNC_LINE()		pr_pport("%s:%d\n", __func__, __LINE__)
#define FUNC_LINE_HEX(x)	pr_pport("%s:%d: %s=0x%llx\n", __func__, __LINE__, #x, (u64)x)
#define FUNC_LINE_DEC(x)	pr_pport("%s:%d: %s=%d\n", __func__, __LINE__, #x, x)
#define FUNC_LINE_STRING(x)	pr_pport("%s:%d: %20s=%20s\n", __func__, __LINE__, #x, x)
#define FUNC_LINE_NAMED(x)	pr_pport("%s:%d: %.20s\n", __func__, __LINE__, x)
#define ERR_LINE()		pr_pport("ERROR: %s:%d\n", __func__, __LINE__)

#define PPORT_WQ_DELAY	1000 /*mSec*/

#define SKB_HDR_DUMP_LEN	(CUSTOM_META_TAG_LEN + PPORT_HLEN + ETH_HLEN + 2)

/* For remote devices:       256 groups, of 128 ports
 * For extended local_ports:   2 groups of 128 ports (256 local_ports total)
 */
#define PPORT_GROUP_ARRAY_SPLIT_PARTS	(MAX_NUM_REM_DEV + 2)

/* 128 (7bits) is the size of each group */
#define PPORT_GROUP_ARRAY_PART_LEN	(128)


#define p_hw_ops	((pport->cfg_hw_ops) ? \
			pport->cfg_hw_ops : (*(pport->def_hw_ops)))

#define pport_hw_state_set(pport, port_id, state) \
	((p_hw_ops && p_hw_ops->state_set) ?	  \
	 p_hw_ops->state_set(port_id, state) : 0)

#define pport_hw_state_get(pport, port_id, state) \
	((p_hw_ops && p_hw_ops->state_get) ?	  \
	 p_hw_ops->state_get(port_id, state) : 0)

#define pport_hw_cached_state_get(pport, port_id, state) \
	((p_hw_ops && p_hw_ops->state_get) ?		 \
	 p_hw_ops->cached_state_get(port_id, state) : 0)

#define pport_hw_mtu_set(pport, port_id, mtu) \
	((p_hw_ops && p_hw_ops->mtu_set) ?    \
	 p_hw_ops->mtu_set(port_id, mtu) : 0)

#define pport_hw_max_mtu_get(pport, port_id) \
	((p_hw_ops && p_hw_ops->max_mtu_get) ?	\
	 p_hw_ops->max_mtu_get(port_id) : 0)

#define pport_hw_mac_set(pport, port_id, mac) \
	((p_hw_ops && p_hw_ops->mac_set) ?    \
	 p_hw_ops->mac_set(port_id, mac) : 0)

#define pport_hw_max_mac_filter_get(pport, port_id, mac, unicast, multicast) \
	((p_hw_ops && p_hw_ops->max_mac_filter_get) ?			\
	 p_hw_ops->max_mac_filter_get(port_id, mac, unicast, multicast) : 0)

#define pport_hw_mc_filter_add(pport, port_id, mac) \
	((p_hw_ops && p_hw_ops->mc_filter_add) ?    \
	 p_hw_ops->mc_filter_add(port_id, mac) : 0)

#define pport_hw_mc_filter_delete(pport, port_id, mac) \
	((p_hw_ops && p_hw_ops->mc_filter_delete) ?    \
	 p_hw_ops->mc_filter_delete(port_id, mac) : 0)

#define pport_hw_mc_filter_flush(pport, port_id) \
	((p_hw_ops && p_hw_ops->mc_filter_flush) ?	\
	 p_hw_ops->mc_filter_flush(port_id) : 0)

#define pport_hw_uc_filter_add(pport, port_id, mac) \
	((p_hw_ops && p_hw_ops->uc_filter_add) ?    \
	 p_hw_ops->uc_filter_add(port_id, mac) : 0)

#define pport_hw_uc_filter_delete(pport, port_id, mac) \
	((p_hw_ops && p_hw_ops->uc_filter_delete) ?    \
	 p_hw_ops->uc_filter_delete(port_id, mac) : 0)

#define pport_hw_uc_filter_flush(pport, port_id) \
	((p_hw_ops && p_hw_ops->uc_filter_flush) ?	\
	 p_hw_ops->uc_filter_flush(port_id) : 0)

#define pport_hw_mac_get(pport, port_id, mac) \
	((p_hw_ops && p_hw_ops->mac_get) ?    \
	 p_hw_ops->mac_get(port_id, mac) : 0)

#define pport_hw_promisc_set(pport, port_id, promisc) \
	((p_hw_ops && p_hw_ops->promisc_set) ?	      \
	 p_hw_ops->promisc_set(port_id, promisc) : 0)

#define pport_hw_allmulti_set(pport, port_id, promisc) \
	((p_hw_ops && p_hw_ops->allmulti_set) ?	       \
	 p_hw_ops->allmulti_set(port_id, promisc) : 0)

#define pport_hw_set_features(pport, port_id, features) \
	((p_hw_ops && p_hw_ops->set_features) ?		\
	 p_hw_ops->set_features(port_id, features) : 0)

#define pport_hw_get_features(pport, port_id, features) \
	((p_hw_ops && p_hw_ops->get_features) ?		\
	 p_hw_ops->get_features(port_id, features) : 0)

#define pport_hw_set_pauseparam(pport, port_id, autoneg, rx_pause, tx_pause) \
	((p_hw_ops && p_hw_ops->get_pauseparam) ?			\
	 p_hw_ops->set_pauseparam(port_id, autoneg, rx_pause, tx_pause) : 0)

#define pport_hw_get_pauseparam(pport, port_id, autoneg, rx_pause, tx_pause) \
	((p_hw_ops && p_hw_ops->get_pauseparam) ?			\
	 p_hw_ops->get_pauseparam(port_id, autoneg, rx_pause, tx_pause) : 0)

#define pport_hw_set_fecparam(pport, port_id, active_fec, fec) \
	((p_hw_ops && p_hw_ops->set_fecparam) ?		       \
	 p_hw_ops->set_fecparam(port_id, active_fec, fec) : 0)

#define pport_hw_get_fecparam(pport, port_id, active_fec, fec) \
	((p_hw_ops && p_hw_ops->get_fecparam) ?		       \
	 p_hw_ops->get_fecparam(port_id, active_fec, fec) : 0)

#define pport_hw_get_ethtool_stats(pport, port_id, port_stats, size) \
	((p_hw_ops && p_hw_ops->get_ethtool_stats) ?		     \
	 p_hw_ops->get_ethtool_stats(port_id, port_stats, size) : 0)

#define pport_hw_get_ethtool_cached_stats(pport, port_id, port_stats, size) \
	((p_hw_ops && p_hw_ops->get_ethtool_cached_stats) ?		\
	 p_hw_ops->get_ethtool_cached_stats(port_id, port_stats, size) : 0)

#define pport_hw_link_modes_get_supported(pport, port_id, supported) \
	((p_hw_ops && p_hw_ops->link_modes_get_supported) ?	     \
	 p_hw_ops->link_modes_get_supported(port_id, supported) : 0)

#define pport_hw_link_speed_set(pport, port_id, speed) \
	((p_hw_ops && p_hw_ops->link_speed_set) ?      \
	 p_hw_ops->link_speed_set(port_id, speed) : 0)

#define pport_hw_link_speed_get(pport, port_id, speed) \
	((p_hw_ops && p_hw_ops->link_speed_get) ?      \
	 p_hw_ops->link_speed_get(port_id, speed) : 0)

#define pport_hw_link_duplex_set(pport, port_id, duplex) \
	((p_hw_ops && p_hw_ops->link_duplex_set) ?	 \
	 p_hw_ops->link_duplex_set(port_id, duplex) : 0)

#define pport_hw_link_duplex_get(pport, port_id, duplex) \
	((p_hw_ops && p_hw_ops->link_duplex_get) ?	 \
	 p_hw_ops->link_duplex_get(port_id, duplex) : 0)

#define pport_hw_link_autoneg_set(pport, port_id, autoneg) \
	((p_hw_ops && p_hw_ops->link_autoneg_set) ?	   \
	 p_hw_ops->link_autoneg_set(port_id, autoneg) : 0)

#define pport_hw_link_autoneg_get(pport, port_id, autoneg) \
	((p_hw_ops && p_hw_ops->link_autoneg_get) ?	   \
	 p_hw_ops->link_autoneg_get(port_id, autoneg) : 0)

#define pport_hw_link_type_get(pport, port_id, port_type) \
	((p_hw_ops && p_hw_ops->link_type_get) ?	  \
	 p_hw_ops->link_type_get(port_id, port_type) : 0)

#define pport_hw_link_advertising_set(pport, port_id, advertising) \
	((p_hw_ops && p_hw_ops->link_advertising_set) ?		   \
	 p_hw_ops->link_advertising_set(port_id, advertising) : 0)

#define pport_hw_link_advertising_get(pport, port_id, advertising) \
	((p_hw_ops && p_hw_ops->link_advertising_get) ?		   \
	 p_hw_ops->link_advertising_get(port_id, advertising) : 0)

#define pport_hw_link_lp_advertising_get(pport, port_id, lp_advertising) \
	((p_hw_ops && p_hw_ops->mac_set) ?				\
	 p_hw_ops->link_lp_advertising_get(port_id, lp_advertising) : 0)

#define pport_hw_eth_tp_mdix_set(pport, port_id, eth_tp_mdix_ctrl) \
	((p_hw_ops && p_hw_ops->eth_tp_mdix_set) ?		   \
	 p_hw_ops->eth_tp_mdix_set(port_id, eth_tp_mdix_ctrl) : 0)

#define pport_hw_eth_tp_mdix_get(pport, port_id, eth_tp_mdix_ctrl) \
	((p_hw_ops && p_hw_ops->eth_tp_mdix_get) ?		   \
	 p_hw_ops->eth_tp_mdix_get(port_id, eth_tp_mdix_ctrl) : 0)

#define pport_hw_set_phys_id(pport, port_id, state) \
	((p_hw_ops && p_hw_ops->set_phys_id) ?	    \
	 p_hw_ops->set_phys_id(port_id, state) : 0)

#define pport_hw_get_module_info(pport, port_id, type, len) \
	((p_hw_ops && p_hw_ops->get_module_info) ?	    \
	 p_hw_ops->get_module_info(port_id, type, len) : 0)

#define pport_hw_get_module_eeprom(pport, port_id, data, len) \
	((p_hw_ops && p_hw_ops->get_module_eeprom) ?	      \
	 p_hw_ops->get_module_eeprom(port_id, data, len) : 0)

#define pport_hw_link_ksettings_set(pport, port_id, autoneg, speed, duplex) \
	((p_hw_ops && p_hw_ops->link_ksettings_set) ?			\
	 p_hw_ops->link_ksettings_set(port_id, autoneg, speed, duplex) : 0)

#define pport_hw_link_ksettings_get(pport, port_id, autoneg, speed, duplex) \
	((p_hw_ops && p_hw_ops->link_ksettings_get) ?			\
	 p_hw_ops->link_ksettings_get(port_id, autoneg, speed, duplex) : 0)

struct pport_pauseparam {
	u32	autoneg;
	u32	rx_pause;
	u32	tx_pause;
};

struct max_mac_filter_entries {
	u16	mac;		/* Number of mac entries in HW(including MAC2ME) */
	u16	unicast;	/* Number of unicast entries in HW */
	u16	multicast;	/* Number of multicast entries in HW */
};

/* hw_ops features in Linux terms */
struct pport_hw_ops_features_t {
	netdev_features_t valid_features; /* supported hw_features */
	netdev_features_t cfg_features;	  /* configurable hw_features */
};

/**
 *	struct pport_dev_priv - PPORT private device data
 *	@pport_id: PPORT identifier
 *	@flags: device flags
 *	@real_dev: underlying netdevice
 *	@real_dev_addr: address of underlying netdevice
 *	@dev: pport netdevice
 *	@dent: proc dir entry
 *	@pport_pcpu_stats: ptr to percpu rx stats
 *	@hw_ops: port netdev/ethtool related HW ops
 *	@pport_wq: workqueue used by all pports
 *	@wq_task: port workqueue link poll task
 */
struct pport_dev_priv {
	u16				pport_id;
	u16				flags; /* PPORT_FLAG_LOOSE_BINDING */

	struct net_device		*real_dev;
	unsigned char			real_dev_addr[ETH_ALEN];

	struct net_device *dev;

	struct proc_dir_entry		*dent;
	struct pport_pcpu_stats __percpu *pport_pcpu_stats;
#ifdef CONFIG_NET_POLL_CONTROLLER
	struct netpoll			*netpoll;
#endif
	unsigned int			nest_level;
#ifdef CONFIG_SYSFS
	struct netdev_rx_queue	*_rx_created;
#endif
	const struct pport_hw_ops **def_hw_ops;
	const struct pport_hw_ops *cfg_hw_ops;

#ifdef CUSTOM_FEATURES
	struct cust_attrs {
		u32 data[MAX_CUST_DATA_LEN];
	} cust;
#endif
	struct ethtool_link_ksettings ksettings;
	bool hw_promisc;
	bool hw_allmulti;

	struct max_mac_filter_entries	max_mac_filter;
	struct netdev_hw_addr_list	mc;
	struct netdev_hw_addr_list	uc;

	struct workqueue_struct *pport_wq;
	struct delayed_work wq_task;

	struct work_struct sync_rx_mode;
	bool sync_rx_mode_sched;
	struct mutex sync_rx_mode_mtx; /* Hw rx_mode sync mutex */

	struct pport_hw_ops_features_t *ops_feat;

	u32 msg_enable;

	u32 sff_type;

	struct ratelimit_state ratelimit;
#ifdef PPORT_XFRM
	const struct xfrmdev_ops *xfrm_ops;
	void *xfrm_opaque;
#endif
};


struct pport_group {
	unsigned int		nr_pport_devs;

	struct net_device **pport_devices_arrays[PPORT_GROUP_ARRAY_SPLIT_PARTS];
};

struct real_dev_pinfo {
	struct net_device	*real_dev; /* The ethernet(like) device
					    * the pport is attached to.
					    */
	struct pport_group	grp;
	struct list_head	pport_list;
	unsigned int		nr_pports;
	struct rcu_head		rcu;
	struct list_head	list;
};

#ifdef CUSTOM_FEATURES

struct pport_cust_attrs {
	void *cookie;
	const struct custom_ops *cust_ops;
};
extern struct pport_cust_attrs pport_cust;

static inline int pport_cust_rx(struct net_device *dev, struct sk_buff *skb)
{
	int ret = 0;

	if (likely(pport_cust.cust_ops))
		ret = pport_cust.cust_ops->cst_set_rx_meta(pport_cust.cookie,
							   dev, skb);

	return ret;
}
static inline int pport_cust_tx(struct sk_buff *skb)
{
	int ret = 0;

	if (likely(pport_cust.cust_ops))
		ret = pport_cust.cust_ops->cst_set_tx_meta(pport_cust.cookie,
							   skb);

	return ret;
}
#endif

static inline unsigned int pport_proto_idx(u16 port_id)
{
	unsigned int group;

	/* One of following two additions _always_ amounts to zero */

	/* remote_dev groups 0-255 */
	group  = IS_REMOTE(port_id) * PPORT_REM_DEV_ID(port_id);
	/* local groups 256,257 */
	group += IS_LOCAL(port_id) * (MAX_NUM_REM_DEV + IS_LOCAL_MSB(port_id));

	return group;
}

static inline unsigned int pport_grp_entry(u16 port_id)
{
	unsigned int entry;

	/* One of following two additions is always zero */
	entry = IS_REMOTE(port_id) *
		(PPORT_REM_PORT_ID(port_id) % PPORT_GROUP_ARRAY_PART_LEN);
	entry += IS_LOCAL(port_id) *
		 (PPORT_EXT_LOCAL_ID(port_id) % PPORT_GROUP_ARRAY_PART_LEN);

	return entry;
}

static inline struct net_device *_pport_group_get_device(struct pport_group *vg,
							 unsigned int pidx,
							 u16 port_id)
{
	struct net_device **array;

	array = vg->pport_devices_arrays[pidx];
	return array ? array[pport_grp_entry(port_id)] : NULL;
}

static inline struct net_device *pport_group_get_device(struct pport_group *vg,
						       u16 port_id)
{
	return _pport_group_get_device(vg, pport_proto_idx(port_id), port_id);
}

static inline void pport_group_set_device(struct pport_group *vg,
					 u16 port_id, struct net_device *dev)
{
	struct net_device **array;

	if (!vg)
		return;
	array = vg->pport_devices_arrays[pport_proto_idx(port_id)];
	array[pport_grp_entry(port_id)] = dev;
}

struct net_device *pport_group_get_next_dev(struct net_device *real_dev,
					    struct net_device *pport_dev);

#define pport_group_for_each_dev(real_dev, pport_dev) \
	for (pport_dev = pport_group_get_next_dev(real_dev, NULL); pport_dev; \
	     pport_dev = pport_group_get_next_dev(real_dev, pport_dev)) \

/* found in pport_dev.c */
int pport_dev_change_flags(const struct net_device *dev, u32 flag, u32 mask);
void pport_dev_get_realdev_name(const struct net_device *dev, char *result);

struct net_device *_pport_find_dev(struct net_device *real_dev, u16 port_id);
int pport_check_real_dev(struct net_device *real_dev, u16 port_id);
void pport_setup(struct net_device *dev);
int register_pport_dev(struct net_device *dev);
void unregister_pport_dev(struct net_device *dev, struct list_head *head);
bool pport_dev_inherit_address(struct net_device *dev,
			      struct net_device *real_dev);
struct net_device *pport_dev_real_dev(const struct net_device *dev);
u16 pport_dev_pport_id(const struct net_device *dev);

struct real_dev_pinfo *pport_real_dev_info_find(struct net_device *dev);

int pport_pid_add(struct net_device *real_dev, struct net_device *pport_dev,
		  u16 pid);
void pport_pid_del(struct net_device *dev, u16 pid);

void pport_sync_rx_mode(struct work_struct *ws);

/* FIXME : Put back const, and deal with it. Not sure these will be required */
bool pport_uses_dev(struct net_device *dev);


int pport_get_port_info(struct pport_dev_priv *pport);

static inline struct pport_dev_priv *pport_dev_priv(const struct net_device
						    *dev)
{
	return netdev_priv(dev);
}

static inline netdev_features_t pport_ops_to_linux_feat(u32 pport_feat)
{
	netdev_features_t feat = 0;

	if (pport_feat & PPORT_HW_F_RXCSUM)
		feat |= NETIF_F_RXCSUM;

	if (pport_feat & PPORT_HW_F_CSUM_MASK)
		feat |= NETIF_F_HW_CSUM;

	return feat;
}

static inline u32 linux_to_pport_ops_feat(netdev_features_t feat)
{
	u32 pport_feat = 0;

	if (feat & NETIF_F_RXCSUM)
		pport_feat |= PPORT_HW_F_RXCSUM;

	if (feat & NETIF_F_HW_CSUM)
		pport_feat |= PPORT_HW_F_CSUM_MASK;

	return pport_feat;
}


extern const char pport_fullname[];
extern const char pport_version[];
int pport_netlink_init(void);
void pport_netlink_fini(void);

extern struct rtnl_link_ops pport_link_ops;

extern unsigned int pport_net_id;

struct proc_dir_entry;

struct pport_net {
	/* /proc/net/pport */
	struct proc_dir_entry *proc_pport_dir;
	/* /proc/net/pport/config */
	struct proc_dir_entry *proc_pport_conf;
	/* Determines interface naming scheme. */
	unsigned short name_type;
};

void pport_get_device_name(char *name, struct pport_net *vn, u16 port_id);

/* found in socket.c */
void vlan_ioctl_set(int (*hook)(struct net *, void __user *));

void pport_free_hw_addr_list(struct netdev_hw_addr_list *list);

#ifdef PPORT_XFRM
void *pport_xfrm_get(struct net_device *netdev);

int pport_xfrm_register(struct net_device *netdev,
			void *opaque, const struct xfrmdev_ops *ops);


void pport_xfrm_deregister(struct net_device *netdev);
#endif

#endif /* !(__BEN_PPORT_802_1Q_INC__) */
