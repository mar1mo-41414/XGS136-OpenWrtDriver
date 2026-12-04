/* SPDX-License-Identifier: GPL-2.0 */
/* Copyright (C) 2020 Marvell. */

#ifndef _LINUX_IF_PPORT_H_
#define _LINUX_IF_PPORT_H_

#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/rtnetlink.h>
#include <linux/version.h>
#include <linux/skbuff.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 13, 0)
#include <linux/build_bug.h>
#else
#include <linux/bug.h>
#endif
#include <linux/ethtool.h>
#include "if_pport_uapi.h"

#define CONFIG_PPORT_STATS64_HW_STATS
#define CONFIG_CUST_STATS

#define PPORT_HLEN		2 /* Port Tag length */
#define CUSTOM_META_TAG_LEN	64 /* Customer Metadata length */

#define TOTAL_TAG_LEN		(PPORT_HLEN + CUSTOM_META_TAG_LEN)

/* Magic number added to skb, for verification */
#define SKB_CB_PPORT_MAGIC_U32	0xABBACAFE

/* TAG_SZ offset should be than magic number, so it is protected by it. */
/* FIXME: Modify to structure */
#define SKB_CB_PPORT_MAGIC_OFFSET	40
#define SKB_CB_PPORT_TAG_SZ_OFFSET	44


bool pport_do_receive(struct sk_buff *skb);

int register_pport_device(struct net_device *real_dev, u16 port_id);
void unregister_pport_dev(struct net_device *dev, struct list_head *head);
static inline void unregister_pport_device(struct net_device *dev)
{
	unregister_pport_dev(dev, NULL);
}

extern void *pport_netdev_ops_ptr;
static inline bool is_pport_dev(const struct net_device *dev)
{
	return (dev->netdev_ops == pport_netdev_ops_ptr);
}
struct net_device *pport_find_dev(struct net_device *real_dev, u16 port_id);

int pport_get_port_tag(struct net_device *dev, u16 *tag);


struct pport_hw_features {
	u32 valid_features;	/* relevant hw_features */
	u32 config_features;	/* configurable hw_features */
};

struct pport_hw_ops {
	int (*state_set)(u16 port_id, bool state);
	int (*state_get)(u16 port_id, bool *state);
	int (*cached_state_get)(u16 port_id, bool *state);
	int (*mtu_set)(u16 port_id, u32 mtu);
	int (*max_mtu_get)(u16 port_id);
	int (*mac_set)(u16 port_id, char *mac);
	int (*mac_get)(u16 port_id, char *mac);
	int (*max_mac_filter_get)(u16 port_id, u16 *mac, u16 *unicast,
				  u16 *multicast);
	int (*mc_filter_add)(u16 port_id, char *mac);
	int (*mc_filter_delete)(u16 port_id, char *mac);
	int (*mc_filter_flush)(u16 port_id);
	int (*uc_filter_add)(u16 port_id, char *mac);
	int (*uc_filter_delete)(u16 port_id, char *mac);
	int (*uc_filter_flush)(u16 port_id);
	int (*promisc_set)(u16 port_id, u8 promisc);
	int (*allmulti_set)(u16 port_id, u8 promisc);
	int (*set_pauseparam)(u16 port_id, u32 *autoneg, u32 *rx_pause,
			      u32 *tx_pause);
	int (*get_pauseparam)(u16 port_id, u32 *autoneg, u32 *rx_pause,
			      u32 *tx_pause);
	int (*set_fecparam)(u16 port_id, u32 *active_fec, u32 *fec);
	int (*get_fecparam)(u16 port_id, u32 *active_fec, u32 *fec);
	int (*set_features)(u16 port_id, u32 features);
	int (*get_features)(u16 port_id, struct pport_hw_features *pport_feat);
	int (*get_ethtool_stats)(u16 port_id, u64 *port_stats, size_t size);
	int (*get_ethtool_cached_stats)(u16 port_id, u64 *port_stats, size_t size);
	int (*link_modes_get_supported)(u16 port_id, u64 *supported);
	int (*link_ksettings_set)(u16 port_id, u8 autoneg, u32 speed, u8 duplex);
	int (*link_ksettings_get)(u16 port_id, u8 *autoneg, u32 *speed, u8 *duplex);
	int (*link_speed_set)(u16 port_id, u32 speed);
	int (*link_speed_get)(u16 port_id, u32 *speed);
	int (*link_duplex_set)(u16 port_id, u8 duplex);
	int (*link_duplex_get)(u16 port_id, u8 *duplex);
	int (*link_autoneg_set)(u16 port_id, u8 autoneg);
	int (*link_autoneg_get)(u16 port_id, u8 *autoneg);
	int (*link_type_get)(u16 port_id, u8 *port_type);
	int (*link_advertising_set)(u16 port_id, u64 advertising);
	int (*link_advertising_get)(u16 port_id, u64 *advertising);
	int (*link_lp_advertising_get)(u16 port_id, u64 *lp_advertising);
	int (*eth_tp_mdix_set)(u16 port_id, u8 eth_tp_mdix_ctrl);
	int (*eth_tp_mdix_get)(u16 port_id, u8 *eth_tp_mdix_ctrl);
	int (*set_phys_id)(u16 port_id, u8 state);
	int (*get_module_info)(u16 port_id, u32 *type, u32 *len);
	int (*get_module_eeprom)(u16 port_id, u8 *data, int len);
};

int register_pport_hw_ops(struct net_device *real_dev, u16 port_id,
				 const struct pport_hw_ops *hw_ops);
int unregister_pport_hw_ops(struct net_device *real_dev, u16 port_id,
				 const struct pport_hw_ops *hw_ops);

void register_pport_def_hw_ops(const struct pport_hw_ops *def_ops);
void unregister_pport_def_hw_ops(void);

/* FIXME: Current support only with CUSTOM_FEATURES, therefore hardcode */
#define CUSTOM_FEATURES

#ifdef CUSTOM_FEATURES
/* callback functions used in pport data path */
struct custom_ops {
	/* return bytes pulled, failure - negative return_code */
	int (*cst_set_rx_meta)(void *cookie, struct net_device *dev,
			       struct sk_buff *skb);
	/* return bytes pushed, failure - negative return_code */
	int (*cst_set_tx_meta)(void *cookie, struct sk_buff *skb);
};

#define MAX_CUST_DATA_LEN	1

/* API’s for Set & Get the callback functions structure */
void cust_set_ops(const struct custom_ops *ops);
void cust_get_ops(const struct custom_ops **ops);

/* API’s to set and get the cookie, that is given to the callback functions */
void cust_set_def_cookie(void *cookie);
void cust_get_def_cookie(void **cookie);

/* API’s to set and get the per pport custom_data */
/* len : number of u32 */
int cust_set_dev_data(struct net_device *dev, int len, u32 data[]);
int cust_get_dev_data(struct net_device *dev, int len, u32 data[]);
#endif /* CUSTOM_FEATURES */


enum {
	PPORT_PORT_GOOD_OCTETS_RCV_CNT,
	PPORT_PORT_BAD_OCTETS_RCV_CNT,
	PPORT_PORT_MAC_TRANSMIT_ERR_CNT,
	PPORT_PORT_BRDC_PKTS_RCV_CNT,
	PPORT_PORT_MC_PKTS_RCV_CNT,
	PPORT_PORT_PKTS_64_OCTETS_CNT,
	PPORT_PORT_PKTS_65TO127_OCTETS_CNT,
	PPORT_PORT_PKTS_128TO255_OCTETS_CNT,
	PPORT_PORT_PKTS_256TO511_OCTETS_CNT,
	PPORT_PORT_PKTS_512TO1023_OCTETS_CNT,
	PPORT_PORT_PKTS_1024TOMAX_OCTETS_CNT,
	PPORT_PORT_EXCESSIVE_COLLISIONS_CNT,
	PPORT_PORT_MC_PKTS_SENT_CNT,
	PPORT_PORT_BRDC_PKTS_SENT_CNT,
	PPORT_PORT_FC_SENT_CNT,
	PPORT_PORT_GOOD_FC_RCV_CNT,
	PPORT_PORT_DROP_EVENTS_CNT,
	PPORT_PORT_UNDERSIZE_PKTS_CNT,
	PPORT_PORT_FRAGMENTS_PKTS_CNT,
	PPORT_PORT_OVERSIZE_PKTS_CNT,
	PPORT_PORT_JABBER_PKTS_CNT,
	PPORT_PORT_MAC_RCV_ERROR_CNT,
	PPORT_PORT_BAD_CRC_CNT,
	PPORT_PORT_COLLISIONS_CNT,
	PPORT_PORT_LATE_COLLISIONS_CNT,
	PPORT_PORT_GOOD_UC_PKTS_RCV_CNT,
	PPORT_PORT_GOOD_UC_PKTS_SENT_CNT,
	PPORT_PORT_MULTIPLE_PKTS_SENT_CNT,
	PPORT_PORT_DEFERRED_PKTS_SENT_CNT,
	PPORT_PORT_PKTS_1024TO1518_OCTETS_CNT,
	PPORT_PORT_PKTS_1519TOMAX_OCTETS_CNT,
	PPORT_PORT_GOOD_OCTETS_SENT_CNT,
	PPORT_PORT_HW_CNT_MAX,
};

static const char pport_gstrings_stats[PPORT_PORT_HW_CNT_MAX][ETH_GSTRING_LEN]
				      = {
	[PPORT_PORT_GOOD_OCTETS_RCV_CNT] = {"good_octets_received"},
	[PPORT_PORT_BAD_OCTETS_RCV_CNT] = {"bad_octets_received"},
	[PPORT_PORT_MAC_TRANSMIT_ERR_CNT] = {"mac_trans_error"},
	[PPORT_PORT_BRDC_PKTS_RCV_CNT] = {"broadcast_frames_received"},
	[PPORT_PORT_MC_PKTS_RCV_CNT] = {"multicast_frames_received"},
	[PPORT_PORT_PKTS_64_OCTETS_CNT] = {"frames_64_octets"},
	[PPORT_PORT_PKTS_65TO127_OCTETS_CNT] = {"frames_65_to_127_octets"},
	[PPORT_PORT_PKTS_128TO255_OCTETS_CNT] = {"frames_128_to_255_octets"},
	[PPORT_PORT_PKTS_256TO511_OCTETS_CNT] = {"frames_256_to_511_octets"},
	[PPORT_PORT_PKTS_512TO1023_OCTETS_CNT] = {"frames_512_to_1023_octets"},
	[PPORT_PORT_PKTS_1024TOMAX_OCTETS_CNT] = {"frames_1024_to_max_octets"},
	[PPORT_PORT_PKTS_1024TO1518_OCTETS_CNT] = {
						 "frames_1024_to_1518_octets"},
	[PPORT_PORT_PKTS_1519TOMAX_OCTETS_CNT] = {"frames_1519_to_max_octets"},
	[PPORT_PORT_EXCESSIVE_COLLISIONS_CNT] = {"excessive_collision"},
	[PPORT_PORT_MC_PKTS_SENT_CNT] = {"multicast_frames_sent"},
	[PPORT_PORT_BRDC_PKTS_SENT_CNT] = {"broadcast_frames_sent"},
	[PPORT_PORT_FC_SENT_CNT] = {"fc_sent"},
	[PPORT_PORT_GOOD_FC_RCV_CNT] = {"fc_received"},
	[PPORT_PORT_DROP_EVENTS_CNT] = {"rx_drop"},
	[PPORT_PORT_UNDERSIZE_PKTS_CNT] = {"undersize"},
	[PPORT_PORT_FRAGMENTS_PKTS_CNT] = {"fragments"},
	[PPORT_PORT_OVERSIZE_PKTS_CNT] = {"oversize"},
	[PPORT_PORT_JABBER_PKTS_CNT] = {"jabber"},
	[PPORT_PORT_MAC_RCV_ERROR_CNT] = {"rx_error_frame_received"},
	[PPORT_PORT_BAD_CRC_CNT] = {"bad_crc"},
	[PPORT_PORT_COLLISIONS_CNT] = {"collisions"},
	[PPORT_PORT_LATE_COLLISIONS_CNT] = {"late_collision"},
	[PPORT_PORT_GOOD_UC_PKTS_RCV_CNT] = {"unicast_frames_received"},
	[PPORT_PORT_GOOD_UC_PKTS_SENT_CNT] = {"unicast_frames_sent"},
	[PPORT_PORT_MULTIPLE_PKTS_SENT_CNT] = {"sent_multiple"},
	[PPORT_PORT_DEFERRED_PKTS_SENT_CNT] = {"sent_deferred"},
	[PPORT_PORT_GOOD_OCTETS_SENT_CNT] = {"good_octets_sent"}
};


#ifdef CONFIG_PPORT_STATS64_HW_STATS

enum {
	PPORT_SW_RX_PKTS_CNT,
	PPORT_SW_RX_OCTETS_CNT,
	PPORT_SW_TX_PKTS_CNT,
	PPORT_SW_TX_OCTETS_CNT,
	PPORT_SW_RX_ERRS_CNT,
	PPORT_SW_TX_DROPPED_CNT,
	PPORT_PORT_SW_CNT_MAX
};

static const char pport_sw_gstrings_stats[PPORT_PORT_SW_CNT_MAX]
					 [ETH_GSTRING_LEN] = {
	[PPORT_SW_RX_PKTS_CNT] = {"sw_good_pkts_received"},
	[PPORT_SW_RX_OCTETS_CNT] = {"sw_good_octets_received"},
	[PPORT_SW_TX_PKTS_CNT] = {"sw_good_pkts_sent"},
	[PPORT_SW_TX_OCTETS_CNT] = {"sw_good_octets_sent"},
	[PPORT_SW_RX_ERRS_CNT] = {"sw_rx_drop"},
	[PPORT_SW_TX_DROPPED_CNT] = {"sw_tx_drop"},
};

#define PPORT_PORT_CNT_MAX	(PPORT_PORT_HW_CNT_MAX + PPORT_PORT_SW_CNT_MAX)
#else
#define PPORT_PORT_CNT_MAX	PPORT_PORT_HW_CNT_MAX
#endif


/**
 *	struct pport_pcpu_stats - PPORT percpu rx/tx stats
 *	@rx_packets: number of received packets
 *	@rx_bytes: number of received bytes
 *	@tx_packets: number of transmitted packets
 *	@tx_bytes: number of transmitted bytes
 *	@syncp: synchronization point for 64bit counters
 *	@rx_errors: number of rx errors
 *	@tx_dropped: number of tx drops
 */
struct pport_pcpu_stats {
	u64			rx_packets;
	u64			rx_bytes;
	u64			tx_packets;
	u64			tx_bytes;
	struct u64_stats_sync	syncp;
	u32			rx_errors;
	u32			tx_dropped;
};


#ifdef CONFIG_CUST_STATS
#define CUST_STAT_NAME_SZ	ETH_GSTRING_LEN
struct pport_cust_stats_cfg {
	u64	num_stats;
	char (*cust_names)[CUST_STAT_NAME_SZ];
	int (*cust_get_stat)(struct net_device *dev, u64 data[], size_t size);
};

int cust_add_stat_config(struct pport_cust_stats_cfg  *cfg);
void cust_del_stat_config(void);
#endif


#endif /* !(_LINUX_IF_PPORT_H_) */
