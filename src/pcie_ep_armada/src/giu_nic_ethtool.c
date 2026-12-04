// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#include <linux/jiffies.h>
#include <linux/phy.h>
#include <linux/uaccess.h>
#include <linux/version.h>
#include "giu_nic.h"
#include "giu_nic_ethtool.h"


#define AGNIC_STATS_LEN		ARRAY_SIZE(agnic_gstrings_stats)
#define AGNIC_NUM_RX_COUNT	3
#define AGNIC_NUM_TX_COUNT	5
static const char agnic_gstrings_stats[][ETH_GSTRING_LEN] = {
	/* Currently empty */
};

static char *agnic_gstring_q_stats[AGNIC_NUM_RX_COUNT * AGNIC_MAX_RXQ_COUNT +
				   AGNIC_NUM_TX_COUNT * AGNIC_MAX_TXQ_COUNT];
static int   gstring_q_num_lines;


static int agnic_get_swq_stats(struct net_device *netdev, u64 *data)
{
	struct agnic_adapter *adapter = netdev_priv(netdev);
	struct agnic_ring *ring;
	unsigned int start;
	int pos = 0, i;

	//TODO: rcu_lock ???
	for (i = 0; i < adapter->num_rx_queues; i++) {
		ring = adapter->rx_ring[i];
		do {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0))
			start = u64_stats_fetch_begin(&ring->syncp);
#else
			start = u64_stats_fetch_begin_irq(&ring->syncp);
#endif
			data[pos++] = ring->stats.packets;
			data[pos++] = ring->stats.bytes;
			data[pos++] = ring->stats.errors;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0))
		} while (u64_stats_fetch_retry(&ring->syncp, start));
#else
		} while (u64_stats_fetch_retry_irq(&ring->syncp, start));
#endif

	}
	for (i = 0; i < adapter->num_tx_queues; i++) {
		ring = adapter->tx_ring[i];
		do {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0))
			start = u64_stats_fetch_begin(&ring->syncp);
#else
			start = u64_stats_fetch_begin_irq(&ring->syncp);
#endif
			data[pos++] = ring->stats.packets;
			data[pos++] = ring->stats.bytes;
			data[pos++] = ring->stats.dropped_packets;
			data[pos++] = ring->stats.dropped_bytes;
			data[pos++] = ring->stats.errors;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0))
		} while (u64_stats_fetch_retry(&ring->syncp, start));
#else
		} while (u64_stats_fetch_retry_irq(&ring->syncp, start));
#endif
	}

	return pos;
}


static void agnic_get_ethtool_stats(struct net_device *netdev,
				    struct ethtool_stats *stats, u64 *data)
{
	int len, pos = 0;

	len = agnic_get_swq_stats(netdev, data + pos);
	if (len < 0) {
		pr_err("%s - failed to get queues statistics\n", __func__);
		return;
	}
}

static void agnic_get_strings(struct net_device *netdev, u32 stringset,
			      u8 *data)
{
	int i;
	switch (stringset) {
	case ETH_SS_STATS:
		memcpy(data, *agnic_gstrings_stats, sizeof(agnic_gstrings_stats));
		for (i = 0 ; i < gstring_q_num_lines ; i++)
			memcpy(data + sizeof(agnic_gstrings_stats) + (i * ETH_GSTRING_LEN),
				   agnic_gstring_q_stats[i], ETH_GSTRING_LEN);
		break;
	default:
		break;
	}
}

static int agnic_get_sset_count(struct net_device *dev, int sset)
{
	switch (sset) {
	case ETH_SS_STATS:
		return AGNIC_STATS_LEN + gstring_q_num_lines;
	default:
		return -EOPNOTSUPP;
	}
}

static const struct ethtool_ops agnic_ethtool_ops = {
	.get_strings		= agnic_get_strings,
	.get_ethtool_stats	= agnic_get_ethtool_stats,
	.get_sset_count		= agnic_get_sset_count,
};

static void agnic_set_ethtool_ops(struct net_device *netdev)
{
	netdev->ethtool_ops = &agnic_ethtool_ops;
}

void agnic_ethtool_release(void)
{
	int i;

	for (i = 0 ; i < gstring_q_num_lines ; i++) {
		kfree(agnic_gstring_q_stats[i]);
		agnic_gstring_q_stats[i] = NULL;
	}
}

static int agnic_init_q_gstring(struct net_device *netdev)
{
	struct agnic_adapter *adapter = netdev_priv(netdev);
	int q_idx;
	int line = 0, i;

	/* allocate the dynamic part of ethtool's gstring */
	gstring_q_num_lines = adapter->num_rx_queues * AGNIC_NUM_RX_COUNT +
			      adapter->num_tx_queues * AGNIC_NUM_TX_COUNT;
	for (i = 0 ; i < gstring_q_num_lines; i++) {
		agnic_gstring_q_stats[i] = kmalloc(ETH_GSTRING_LEN, GFP_KERNEL);
		if (!agnic_gstring_q_stats[i]) {
			agnic_ethtool_release();
			return -ENOMEM;
		}
	}

	for (q_idx = 0 ; q_idx < adapter->num_rx_queues; q_idx++) {
		snprintf(agnic_gstring_q_stats[line++], ETH_GSTRING_LEN, "%s_rxq%d_pkts", netdev->name, q_idx);
		snprintf(agnic_gstring_q_stats[line++], ETH_GSTRING_LEN, "%s_rxq%d_bytes", netdev->name, q_idx);
		snprintf(agnic_gstring_q_stats[line++], ETH_GSTRING_LEN, "%s_rxq%d_errors", netdev->name, q_idx);
	}

	for (q_idx = 0 ; q_idx < adapter->num_tx_queues; q_idx++) {
		snprintf(agnic_gstring_q_stats[line++], ETH_GSTRING_LEN, "%s_txq%d_pkts", netdev->name, q_idx);
		snprintf(agnic_gstring_q_stats[line++], ETH_GSTRING_LEN, "%s_txq%d_bytes", netdev->name, q_idx);
		snprintf(agnic_gstring_q_stats[line++], ETH_GSTRING_LEN, "%s_txq%d_dropped_pkts",
			netdev->name, q_idx);
		snprintf(agnic_gstring_q_stats[line++], ETH_GSTRING_LEN, "%s_txq%d_dropped_bytes",
			netdev->name, q_idx);
		snprintf(agnic_gstring_q_stats[line++], ETH_GSTRING_LEN, "%s_txq%d_errors",
			netdev->name, q_idx);
	}

	return 0;
}

int agnic_ethtool_init(struct net_device *netdev)
{
	int ret;

	/* Supports just single netdev */
	if (agnic_gstring_q_stats[0]) {
		pr_err("%s: gsting init failed, already in use\n", __func__);
		return -EEXIST;
	}

	/* Allocate string array */
	ret = agnic_init_q_gstring(netdev);
	if (ret) {
		pr_err("%s: gsting init failed (%d)\n", __func__, ret);
		return ret;
	}

	/* Register ethtool ops */
	agnic_set_ethtool_ops(netdev);

	return 0;
}

