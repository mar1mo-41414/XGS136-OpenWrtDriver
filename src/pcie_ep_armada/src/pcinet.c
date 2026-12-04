// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#include <linux/etherdevice.h>
#include <linux/version.h>

#include "pcinet.h"
#include "mv_facility.h"
#include "facility_target.h"

#define TXDONE_HRTIMER_PERIOD_NS	1000000UL

static int pcinet_open(struct net_device *netdev);
static int pcinet_stop(struct net_device *netdev);
static int pcinet_free_port(struct pci_net *pcinet, struct pci_net_prv *priv);
static int pcinet_set_mac_address(struct net_device *netdev, void *p);
static int pcinet_start_xmit(struct sk_buff *skb, struct net_device *netdev);
#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 6, 0)
static void pcinet_tx_timeout(struct net_device *netdev);
#else
static void pcinet_tx_timeout(struct net_device *netdev, unsigned int txqueue);
#endif
static struct net_device_stats *pcinet_get_stats(struct net_device *netdev);
static int pcinet_host_init_resources(struct device *dev,
		struct pci_net *pcinet, struct pci_net_prv *priv);
static int pcinet_host_free_resources(struct device *dev,
		struct pci_net *pcinet, struct pci_net_prv *priv);
static int pcinet_target_init_resources(struct device *dev,
		struct pci_net *pcinet, struct pci_net_prv *priv);
static int pcinet_target_free_resources(struct device *dev,
		struct pci_net *pcinet, struct pci_net_prv *priv);

static const struct net_device_ops pcinet_dev_ops = {
	.ndo_open		= pcinet_open,
	.ndo_stop		= pcinet_stop,
	.ndo_set_mac_address	= pcinet_set_mac_address,
	.ndo_change_mtu		= NULL,
	.ndo_start_xmit		= pcinet_start_xmit,
	.ndo_tx_timeout		= pcinet_tx_timeout,
	.ndo_get_stats		= pcinet_get_stats,
};

static u32 pcinet_check_link(struct net_device *dev)
{
	/*
	** This is not a "real" link indication, but we set the carrier to "on"
	** on link-up event, and back to "off" on link-down event.
	*/
	return netif_carrier_ok(dev);
}

static const struct ethtool_ops pcinet_ethtool_ops = {

	.get_link		= pcinet_check_link,
};

static inline bool pcinet_q_empty(struct pci_net_q *q)
{
	if (q->push_idx == q->pop_idx)
		return true;

	return false;
}

static inline bool pcinet_q_full(struct pci_net_q *q)
{
	if (((q->push_idx + 1) == q->pop_idx) ||
	    ((q->push_idx == q->q_last) && (q->pop_idx == 0)))
		return true;

	return false;
}

static inline void pcinet_q_push_inc(struct pci_net_q *q)
{
	if (q->push_idx == q->q_last)
		q->push_idx = 0;
	else
		q->push_idx++;
}

static inline void pcinet_q_pop_inc(struct pci_net_q *q)
{
	if (q->pop_idx == q->q_last)
		q->pop_idx = 0;
	else
		q->pop_idx++;
}

/*
** pcinet_get_stats() - Return network interface statistics.
*/
static struct net_device_stats *pcinet_get_stats(struct net_device *dev)
{
	struct pci_net_prv *priv = netdev_priv(dev);

	return &priv->stats;
}

/*
** pcinet_tx_timeout() - Tx timeout indication.
*/
#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 6, 0)
static void pcinet_tx_timeout(struct net_device *netdev)
{
	struct pci_net_prv *priv = netdev_priv(netdev);
	struct device *dev = priv->pcinet->dev;

	pcinet_dev_err("%s: Tx timeout\n", netdev->name);
}
#else
static void pcinet_tx_timeout(struct net_device *netdev, unsigned int txqueue)
{
	struct pci_net_prv *priv = netdev_priv(netdev);
	struct device *dev = priv->pcinet->dev;

	pcinet_dev_err("%s: Tx timeout on queue %u\n", netdev->name, txqueue);
}
#endif


static int pcinet_tx_done(struct pci_net_prv *priv)
{
	struct pci_net_q *tx_q = priv->tx_q;
	struct device *dev = priv->pcinet->dev;
	struct pci_net_q_entry *q_entry, *q_ptr;
	int count = 0;

	q_ptr = local_virt_addr(priv, tx_q->q_phys_addr, tx_q->queue);

	while (!pcinet_q_empty(tx_q)) {
		q_entry = &(q_ptr[tx_q->pop_idx]);
		q_entry->status = 0;

		if (q_entry->skb == NULL) {
			pcinet_dev_err("%s: Freeing NULL skb (push: %d, pop: %d)\n",
				priv->netdev->name,
				tx_q->push_idx,
				tx_q->pop_idx);
		}
		dev_kfree_skb_any(q_entry->skb);
		q_entry->skb = NULL;

		pcinet_q_pop_inc(tx_q);
		count++;
	}

	return count;
}

static void pcinet_timer_set(struct pci_net_prv *priv)
{
	ktime_t interval;

	if (!priv->timer_scheduled) {
		priv->timer_scheduled = true;
		interval = ktime_set(0, TXDONE_HRTIMER_PERIOD_NS);
		hrtimer_start(&priv->tx_done_timer, interval,
				HRTIMER_MODE_REL_PINNED);
	}
}

static enum hrtimer_restart pcinet_hr_timer_cb(struct hrtimer *timer)
{
	struct pci_net_prv *priv = container_of(timer,
						struct pci_net_prv,
						tx_done_timer);

	tasklet_schedule(&priv->tx_done_tasklet);

	return HRTIMER_NORESTART;
}

static void pcinet_tx_tasklet_cb(unsigned long data)
{
	struct pci_net_prv *priv = (struct pci_net_prv*)data;

	if (!netif_running(priv->netdev))
		return;

	priv->timer_scheduled = false;

	pcinet_tx_done(priv);
	pcinet_timer_set(priv);
}

static int pcinet_start_xmit(struct sk_buff *skb, struct net_device *netdev)
{
	struct pci_net_prv *priv = netdev_priv(netdev);
	struct pci_net *pcinet = priv->pcinet;
	struct device *dev = pcinet->dev;
	struct pci_net_q *tx_q = priv->tx_q;
	struct pci_net_q_entry *q_entry;

	if (skb_shinfo(skb)->nr_frags != 0) {
		pcinet_dev_err("%s: can't transmit fragmented skb\n",
				netdev->name);
		return 1;
	}

	if (netif_queue_stopped(netdev)) {
		priv->stats.tx_errors++;
		priv->stats.tx_carrier_errors++;
		pcinet_dev_err("%s: transmitting while stopped\n",
				netdev->name);
		return 1;
	}

	if (pcinet_q_full(tx_q)) {
		priv->stats.tx_dropped++;
		pcinet_dbg("%s: Tx queue full (tx_dropped - %ld)\n",
			   netdev->name, priv->stats.tx_dropped);
		return NETDEV_TX_BUSY;
	}

	if (skb_put_padto(skb, 64)) {
		priv->stats.tx_errors++;
		goto out_no_free;
	}

	q_entry = &(local_virt_addr(priv, tx_q->q_phys_addr,
				tx_q->queue)[tx_q->push_idx]);

	if (priv->host) {
		memcpy(q_entry->pbuf_virt, skb->data, skb->len);
	} else {
#ifdef CONFIG_MV_FACILITY_DMA_API
		int ret;
		dma_addr_t dma;

		dma = dma_map_single(pcinet->dev, skb->data,
				     skb->len, DMA_TO_DEVICE);

		if (dma_mapping_error(pcinet->dev, dma)) {
			pcinet_dbg("%s: dma mapping error\n", netdev->name);
			goto dma_err;
		}

		/*
		** Copy the SKB data buffer, into the host's memory.
		** This is done as the host does not have a mapping to
		** the device's memory, and in all cases, the packets
		** will need to be copied to host's memory for local
		** processing.
		*/
		ret = mv_pci_sync_dma(pcinet->fclt_nhdl, NULL,
				      q_entry->pbuf_phys, skb->data, dma,
				      MV_DMA_TO_HOST, skb->len);

		dma_unmap_single(pcinet->dev, dma, skb->len, DMA_TO_DEVICE);

		if (ret) {
			pcinet_dbg("%s: pci_sync_dma err:%d\n",
				   netdev->name, ret);
			goto dma_err;
		}
#endif
	}

	q_entry->size = skb->len;
	q_entry->status |= Q_ENTRY_STATUS_HOST_OWN;
	q_entry->status &= ~Q_ENTRY_STATUS_FREE_SKB;

	pcinet_q_push_inc(tx_q);

	if (!priv->host)
		/* make sure all above is done prior to peer is signalled */
		wmb();

	priv->stats.tx_bytes += skb->len;
	priv->stats.tx_packets++;

	if (priv->rx_notify) {
		pcinet_dbg("%s: ->mv_send_dbell\n", netdev->name);
		mv_send_dbell(pcinet->fclt_nhdl, 0);
	} else {
		pcinet_dbg_once("%s: skip ->mv_send_dbell\n", netdev->name);
	}

	dev_kfree_skb_any(skb);

out_no_free:
	return NETDEV_TX_OK;

#ifdef CONFIG_MV_FACILITY_DMA_API
dma_err:
	priv->stats.tx_dropped++;
	dev_kfree_skb_any(skb);

	return NETDEV_TX_OK;
#endif
}

static inline struct sk_buff *packet_2_skb(struct net_device	*netdev,
					 struct pci_net_prv	*priv,
					 struct pci_net_q	*rx_q,
					 struct pci_net_q_entry	**q_entry_out)
{
	struct sk_buff *skb;
	struct pci_net_q_entry *q_entry;
	struct pci_net *pcinet = priv->pcinet;
	struct device *dev = pcinet->dev;

	if (pcinet_q_empty(rx_q))
		return NULL;

	skb = dev_alloc_skb(PCINET_NET_BUF_SIZE);
	if (unlikely(!skb)) {
		pcinet_dev_err("%s: skb alloc failed\n", netdev->name);
		return NULL;
	}

	q_entry = &(local_virt_addr(priv, rx_q->q_phys_addr,
			rx_q->queue)[rx_q->pop_idx]);

	skb_reserve(skb, NET_IP_ALIGN + NET_SKB_PAD);
	skb_put(skb, q_entry->size);

	if (priv->host) {
		/* Copy the buffer, release the buffer and the message */
		memcpy(skb->data, q_entry->pbuf_virt, q_entry->size);
	} else {
#ifdef CONFIG_MV_FACILITY_DMA_API
		int ret;
		dma_addr_t dma;

		dma = dma_map_single(pcinet->dev, skb->data,
				     q_entry->size, DMA_FROM_DEVICE);

		if (dma_mapping_error(pcinet->dev, dma)) {
			pcinet_dbg("%s: dma mapping error\n", netdev->name);
			dev_kfree_skb(skb);
			return NULL;
		}

		ret = mv_pci_sync_dma(pcinet->fclt_nhdl, NULL,
				      q_entry->pbuf_phys, skb->data, dma,
				      MV_DMA_FROM_HOST, q_entry->size);

		dma_unmap_single(pcinet->dev, dma,
				 q_entry->size, DMA_FROM_DEVICE);

		if (ret) {
			pcinet_dbg("%s: pci_sync_dma err:%d\n",
				   netdev->name, ret);
			dev_kfree_skb(skb);
			return NULL;
		}
#endif
	}
	pcinet_q_pop_inc(rx_q);

	/* make sure all above is done prior to peer is signalled */
	if (!priv->host)
		wmb();

	*q_entry_out = q_entry;
	return skb;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 14, 0))
#define INIT_TIMER(timer, func, _data)			\
	do {						\
		timer_setup(&timer, func, 0);		\
	} while (0)
#else
#define INIT_TIMER(timer, func, _data)			\
	do {			   			\
		timer.function = func;			\
		timer.data = (unsigned long)_data;	\
 		init_timer(&timer);			\
 	} while (0)
#endif

#ifdef PCINET_DEBUG
static inline void print_skb(const struct sk_buff *skb)
{
	struct ethhdr *ether = eth_hdr(skb);
	size_t len;
	int rowsize = 16;
	int i, l, linelen, remaining;
	int li = 0;
	uint8_t *data, ch;

	printk("Source: %x:%x:%x:%x:%x:%x\n",
		ether->h_source[0], ether->h_source[1], ether->h_source[2],
		ether->h_source[3], ether->h_source[4], ether->h_source[5]);
	printk("Destination: %x:%x:%x:%x:%x:%x\n",
		ether->h_dest[0], ether->h_dest[1], ether->h_dest[2],
		ether->h_dest[3], ether->h_dest[4], ether->h_dest[5]);
	printk("Protocol: %d\n", ether->h_proto);

	printk("Packet hex dump:\n");
	data = (uint8_t *) skb_mac_header(skb);

	if (skb_is_nonlinear(skb)) {
		len = skb->data_len;
	} else {
		len = skb->len;
	}

	remaining = len;
	for (i = 0; i < len; i += rowsize) {
		printk("%06d\t", li);

		linelen = min(remaining, rowsize);
		remaining -= rowsize;

		for (l = 0; l < linelen; l++) {
			ch = data[l];
			printk(KERN_CONT "%02X ", (uint32_t) ch);
		}

		data += linelen;
		li += 10;

		printk(KERN_CONT "\n");
	}
}
#else
static inline void print_skb(const struct sk_buff *skb) {};
#endif

static int pcinet_rx_poll(struct napi_struct *napi, int budget)
{
	struct net_device *netdev = napi->dev;
	struct pci_net_prv *priv = netdev_priv(napi->dev);
	struct pci_net *pcinet = priv->pcinet;
	struct pci_net_q *rx_q = priv->rx_q;
	struct pci_net_q_entry *q_entry;
	struct sk_buff *skb;
	int rx_done = 0;
	u64 rx_bytes = 0;
	int ret;

	while (!pcinet_q_empty(rx_q) && budget) {
		skb = packet_2_skb(netdev, priv, rx_q, &q_entry);
		if (!skb)
			break;

		skb->dev = netdev;
		skb->csum = 0;
		skb->ip_summed = CHECKSUM_UNNECESSARY;
		skb->protocol = eth_type_trans(skb, netdev);

		rx_bytes += q_entry->size;
		q_entry->status &= ~Q_ENTRY_STATUS_HOST_OWN;
		q_entry->status |= Q_ENTRY_STATUS_FREE_SKB;

		ret = netif_receive_skb(skb);
		if (ret != NET_RX_SUCCESS) {
			pcinet_dbg("%s: passing packet to stack skb %p ret %d\n",
				netdev->name, skb, ret);
			print_skb(skb);
		}
		rx_done++;
		budget--;
	}

	if (rx_done) {
		priv->stats.rx_packets += rx_done;
		priv->stats.rx_bytes += rx_bytes;
	}

	if (budget > 0) {
		napi_complete(napi);

		if (priv->polling) {
			/* mod_timer() seems correct but stuck here */
			del_timer(&priv->rx_poll_timer);
			priv->rx_poll_timer.expires = jiffies + (HZ / 100);
			add_timer(&priv->rx_poll_timer);
		} else {
			if (!priv->host)
				mv_dbell_enable(pcinet->fclt_nhdl, 0);
		}
	}

	return rx_done;
}

static irqreturn_t pcinet_rx_isr(int irq, void *data)
{
	struct net_device *netdev= (struct net_device *)data;
	struct pci_net_prv *priv = netdev_priv(netdev);
	struct pci_net *pcinet = priv->pcinet;
	struct pci_net_q *rx_q = priv->rx_q;

	if (!pcinet_q_empty(rx_q)) {
		if (!priv->host)
			mv_dbell_disable_nosync(pcinet->fclt_nhdl, 0);
		napi_schedule(&priv->napi);
		return IRQ_HANDLED;
	}

	return IRQ_NONE;
}

/*
** pcinet_rx() - network recieve function.
*/
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 14, 0))
static void pcinet_rx(struct timer_list *t)
{
	struct pci_net_prv *priv = from_timer(priv, t, rx_poll_timer);
#else
static void pcinet_rx(unsigned long data)
{
	struct net_device *netdev= (struct net_device *)data;
	struct pci_net_prv *priv = netdev_priv(netdev);
#endif
	struct pci_net_q *rx_q = priv->rx_q;

	if (!pcinet_q_empty(rx_q)) {
		napi_schedule(&priv->napi);
	} else {
		if (priv->polling) {
			priv->rx_poll_timer.expires = jiffies + (HZ / 100);
 			add_timer(&priv->rx_poll_timer);
		}
	}
}

/*
** pcinet_set_mac_address() - Set new MAC address.
*/
static int pcinet_set_mac_address(struct net_device *netdev, void *p)
{
	struct sockaddr *sa = p;

	if (!is_valid_ether_addr(sa->sa_data))
		return -EADDRNOTAVAIL;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0)
	eth_hw_addr_set(netdev, sa->sa_data);
#else
	ether_addr_copy(netdev->dev_addr, sa->sa_data);
#endif
	return 0;
}

static int __pcinet_stop(struct net_device *netdev)
{
	struct pci_net_prv *priv = netdev_priv(netdev);
	struct pci_net *pcinet = priv->pcinet;

	if (priv->polling)
		del_timer(&priv->rx_poll_timer);
	else {
		if (!priv->host)
			mv_dbell_disable(pcinet->fclt_nhdl, 0);
	}

	netif_tx_disable(netdev);
	napi_disable(&priv->napi);
	netif_carrier_off(netdev);

	return 0;
}


/**
 * pcinet_stop - Disables a network interface
 * @netdev: network interface device structure
 *
 * Returns 0, this is not allowed to fail
 *
 * The close entry point is called when an interface is de-activated
 * by the OS.  The hardware is still under the drivers control, but
 * needs to be disabled. All transmit and receive resources are freed.
 **/
static int pcinet_stop(struct net_device *netdev)
{
	struct pci_net_prv *priv = netdev_priv(netdev);
	struct pci_net *pcinet = priv->pcinet;
	struct device *dev = pcinet->dev;
	struct pci_net_shared_cfg *pcinet_cfg = pcinet->cfg_base;
	bool peer_is_down;
	int retries;

	/* yield for "ifconfig down up" ~ fast down-up-down-up */
	msleep(30);
	if (pcinet_cfg->link_status == PCINET_LINK_HOST_UP)
		msleep(2000);

	cancel_delayed_work_sync(&priv->pcinet_link);

	if (!test_bit(__PCINET_LINK_STOP, &priv->flags)) {
		set_bit(__PCINET_LINK_STOP, &priv->flags);
		__pcinet_stop(netdev);
	}

	if (pcinet_cfg->link_status == PCINET_LINK_IS_DOWN)
		peer_is_down = true;
	else {
		peer_is_down = false;
		pcinet_cfg->link_status = PCINET_NETIF_STOP;
		pcinet_cfg->link_change = true;
	}

	/* wait for peer to notice link change
	 * ifconfig locks the net-stack. Limit wait to prevent total stuck on
	 * infinit wait (recoverable bad-peer-state or dead PCIe or dead peer).
	 */
	if (!peer_is_down) {
		retries = 4 * (MSEC_PER_SEC / 30);
		while (pcinet_cfg->link_status != PCINET_LINK_IS_DOWN && retries--)
			msleep(30);
		if (!retries)
			pcinet_dev_info("%s: wait for peer timeout", netdev->name);
	}

	pcinet_dev_info("%s: stopped", netdev->name);

	return 0;
}

/**
 * pcinet_remove - Device Removal Routine
 * @netdev: network interface device structure
 *
 * pcinet_remove is called by the PCI subsystem to alert the driver
 * that it should release a PCI device. That could be caused by a
 * Hot-Plug event, or because the driver is going to be removed from
 * memory.
 **/
void pcinet_remove(struct net_device *netdev)
{
	struct pci_net_prv *priv = netdev_priv(netdev);
	struct pci_net *pcinet = priv->pcinet;

	if (!priv->polling)
		mv_free_dbell_irq(priv->pcinet->fclt_nhdl, 0, netdev);

	pcinet_free_port(pcinet, priv);

	unregister_netdev(netdev);

	free_netdev(netdev);
}

static int pcinet_free_port(struct pci_net *pcinet, struct pci_net_prv *priv)
{
	if (!priv->init_resources_done)
		return 0;

	pcinet_dbg("releasing port, freeing memory\n");

	if (priv->host) {
		pcinet_host_free_resources(pcinet->dev, pcinet, priv);
	} else {
		pcinet_target_free_resources(pcinet->dev, pcinet, priv);
	}

	return 0;
}

static int pcinet_init_port(struct pci_net *pcinet, struct pci_net_prv *priv)
{
	struct net_device *netdev = pcinet->priv->netdev;
	struct device *dev = pcinet->dev;
	int ret = 0;

	if (priv->init_resources_done)
		return ret;

	if (priv->host) {
		pcinet_dbg("Running in host-mode, allocating memory\n");
		ret = pcinet_host_init_resources(pcinet->dev, pcinet, priv);

		/* no offset to access local memory. */
		priv->host_mem_base = 0;
		priv->host_mem_size = 0;
	} else {
		/* Descriptors and buffers where already allocated by host,
		** need to translate relevant pointers.
		*/
		pcinet_dbg("Running in target-mode\n");
		ret = pcinet_target_init_resources(pcinet->dev, pcinet, priv);
	}

	priv->init_resources_done = (ret == 0);
	if (ret)
		pcinet_dev_err("%s: Failed to allocate resources\n",
				netdev->name);

	return ret;
}

static void pcinet_worker_link_up(struct pci_net_prv *priv)
{
	if (test_bit(__PCINET_LINK_STOP, &priv->flags))
		return;

	napi_enable(&priv->napi);

	if (priv->polling) {
		priv->rx_poll_timer.expires = jiffies + (HZ / 100);
		del_timer(&priv->rx_poll_timer);
		add_timer(&priv->rx_poll_timer);
	} else {
		if (!priv->host)
			mv_dbell_enable(priv->pcinet->fclt_nhdl, 0);
	}
	netif_tx_start_all_queues(priv->netdev);
	netif_carrier_on(priv->netdev);
}

/*
** pcinet_link_worker(): worker thread: handles link status changes for host
** and target.
*/
static void pcinet_link_worker(struct work_struct *work)
{
	struct pci_net_prv *priv = container_of(work, struct pci_net_prv,
			pcinet_link.work);
	struct pci_net *pcinet = priv->pcinet;
	struct pci_net_shared_cfg *pcinet_cfg = pcinet->cfg_base;

	if (pcinet_cfg->link_change == false)
		goto restart;

	if (priv->host) {
		switch (pcinet_cfg->link_status) {
		case PCINET_NETIF_STOP:
			pcinet_dbg("%s - stop -> down\n", __func__);
			__pcinet_stop(priv->netdev);
			pcinet_cfg->link_status = PCINET_LINK_IS_DOWN;
			pcinet_cfg->link_change = false;
			break;

		case PCINET_NETIF_OPEN:
			pcinet_dbg("%s - open\n", __func__);
			pcinet_init_port(priv->pcinet, priv);
			pcinet_cfg->link_status = PCINET_LINK_HOST_UP;
			break;

		case PCINET_LINK_HOST_UP:
			pcinet_dbg("%s - host up\n", __func__);
			break;

		case PCINET_LINK_ESTABLISHED:
			pcinet_dbg("%s - est\n", __func__);
			pcinet_cfg->link_change = false;
			pcinet_worker_link_up(priv);
			break;

		case PCINET_LINK_IS_DOWN:
			pcinet_dbg("%s - down\n", __func__);
			break;
		}
	} else {
		switch (pcinet_cfg->link_status) {
		case PCINET_NETIF_STOP:
			pcinet_dbg("%s - stop -> down\n", __func__);
			__pcinet_stop(priv->netdev);
			pcinet_cfg->link_status = PCINET_LINK_IS_DOWN;
			pcinet_cfg->link_change = false;
			break;

		case PCINET_NETIF_OPEN:
			pcinet_dbg("%s - open\n", __func__);
			break;

		case PCINET_LINK_HOST_UP:
			pcinet_dbg("%s - host up -> est\n", __func__);
			pcinet_init_port(priv->pcinet, priv);
			pcinet_worker_link_up(priv);
			pcinet_cfg->link_status = PCINET_LINK_ESTABLISHED;
			break;

		case PCINET_LINK_ESTABLISHED:
			pcinet_dbg("%s - est\n", __func__);
			break;

		case PCINET_LINK_IS_DOWN:
			pcinet_dbg("%s - down\n", __func__);
			break;
		}
	}

restart:
	schedule_delayed_work(&priv->pcinet_link, HZ / 2);
}

/*
** pcinet_open(): start network interface.
*/
static int pcinet_open(struct net_device *netdev)
{
	struct pci_net_prv *priv = netdev_priv(netdev);
	struct pci_net *pcinet = priv->pcinet;
	struct device *dev = pcinet->dev;
	struct pci_net_shared_cfg *pcinet_cfg = pcinet->cfg_base;

	int ret;

	pcinet_dbg("%s: starting interface\n", netdev->name);

	/* in default link is down */
	netif_carrier_off(netdev);

	/* Stop the TX queue - it will be enabled after link-up */
	netif_stop_queue(netdev);

	/* If you want to request irq - do it here */

	/* CLear statistics */
	memset(&priv->stats, 0, sizeof(priv->stats));

	/* Init Rx polling timer */
	if (!priv->polling) {
		if (!priv->init_done) {
			ret = mv_request_dbell_irq(pcinet->fclt_nhdl,
						   0, pcinet_rx_isr,
						   netdev, NULL);
			if (ret)
				pcinet_dev_err("%s Failed to request rx irq %d\n",
						netdev->name, ret);
		}
	} else {
		INIT_TIMER(priv->rx_poll_timer, pcinet_rx, netdev);
	}

	if (!priv->init_done) {
		spin_lock_init(&priv->lock);
		INIT_DELAYED_WORK(&priv->pcinet_link, pcinet_link_worker);
	}

	clear_bit(__PCINET_LINK_STOP, &priv->flags);

	pcinet_cfg->link_status = PCINET_NETIF_OPEN;
	pcinet_cfg->link_change = true;

	del_timer(&priv->rx_poll_timer);
	schedule_delayed_work(&priv->pcinet_link, HZ / 2);

	pcinet_dev_info("%s: started\n", netdev->name);

	priv->init_done = 1;

	return 0;
}

int pcinet_alloc_single_queue(struct device	*dev,
			      struct pci_net_q	*q_info,
			      int		size)
{
	q_info->queue = dma_alloc_coherent(dev,
			sizeof(struct pci_net_q_entry) * size,
			&q_info->q_phys_addr, GFP_KERNEL);

	if (!q_info->queue) {
		pcinet_dev_err("Failed to allocate queue memory\n");
		return -ENOMEM;
	}

	q_info->push_idx = 0;
	q_info->pop_idx = 0;
	q_info->q_size = size;
	q_info->q_last = size - 1;
	return 0;
}

int pcinet_free_single_queue(struct device	*dev,
			     struct pci_net_q	*q_info)
{
	if (q_info->queue)
		dma_free_coherent(dev,
			sizeof(struct pci_net_q_entry) * q_info->q_size,
			q_info->queue, q_info->q_phys_addr);
	q_info->push_idx = 0;
	q_info->pop_idx = 0;
	q_info->q_size = 0;
	q_info->q_last = 0;
	return 0;
}

int pcinet_alloc_queues(struct device *dev, struct pci_net_prv *priv)
{
	int ret;

	/* Rx */
	priv->rx_q = dma_alloc_coherent(dev, sizeof(struct pci_net_q),
			&priv->rx_q_phys, GFP_KERNEL);
	if (!priv->rx_q) {
		pcinet_dev_err("Failed to allocate RxQ control structure\n");
		goto alloc_fail;
	}

	ret = pcinet_alloc_single_queue(dev, priv->rx_q, PCINET_RX_Q_SIZE);
	if (ret) {
		pcinet_dev_err("Cannot allocate Rx-Queue memory\n");
		goto alloc_fail;
	}

	/* Tx */
	priv->tx_q = dma_alloc_coherent(dev, sizeof(struct pci_net_q),
			&priv->tx_q_phys, GFP_KERNEL);
	if (!priv->tx_q) {
		pcinet_dev_err("Failed to allocate TxQ control structure\n");
		goto alloc_fail;
	}

	ret = pcinet_alloc_single_queue(dev, priv->tx_q, PCINET_TX_Q_SIZE);
	if (ret) {
		pcinet_dev_err("Cannot allocate Tx-Queue memory\n");
		goto alloc_fail;
	}

	return 0;

alloc_fail:
	if (priv->rx_q) {
		pcinet_free_single_queue(dev, priv->rx_q);
		dma_free_coherent(dev, sizeof(struct pci_net_q), priv->rx_q,
				priv->rx_q_phys);
	}

	if (priv->tx_q) {
		pcinet_free_single_queue(dev, priv->tx_q);
		dma_free_coherent(dev, sizeof(struct pci_net_q), priv->tx_q,
				priv->tx_q_phys);
	}

	return -ENOMEM;
}

int pcinet_free_queues(struct device *dev, struct pci_net_prv *prv)
{
	/* Rx */
	pcinet_free_single_queue(dev, prv->rx_q);
	dma_free_coherent(dev, sizeof(struct pci_net_q), prv->rx_q,
			prv->rx_q_phys);

	/* Tx */
	pcinet_free_single_queue(dev, prv->tx_q);
	dma_free_coherent(dev, sizeof(struct pci_net_q), prv->tx_q,
			prv->tx_q_phys);
	return 0;
}

int pcinet_alloc_q_buffs(struct device *dev, struct pci_net_q *q_info)
{
	int i;

	for (i = 0; i < q_info->q_size; i++) {
		q_info->queue[i].pbuf_virt = dma_alloc_coherent(dev,
				PCINET_NET_BUF_SIZE, &q_info->queue[i].pbuf_phys,
				GFP_KERNEL);
		if (!q_info->queue[i].pbuf_virt)
			break;
		q_info->queue[i].status = 0;
		q_info->queue[i].size = 0;
	}

	if (i != q_info->q_size) {
		while (i > 0) {
			i--;
			dma_free_coherent(dev, PCINET_NET_BUF_SIZE,
					q_info->queue[i].pbuf_virt,
					q_info->queue[i].pbuf_phys);
		}
		goto alloc_fail;
	}

	/* If allocation succeeds, align all buffers according to
	** NET_IP_ALIGN
	*/
	for (i = 0; i < q_info->q_size; i++) {
		q_info->queue[i].pbuf_virt += NET_IP_ALIGN;
		q_info->queue[i].pbuf_phys += NET_IP_ALIGN;
	}

	return 0;
alloc_fail:
	return -ENOMEM;
}

int pcinet_free_q_buffs(struct device *dev, struct pci_net_q *q_info)
{
	int i;

	for (i = 0; i < q_info->q_size; i++) {
		q_info->queue[i].pbuf_virt -= NET_IP_ALIGN;
		q_info->queue[i].pbuf_phys -= NET_IP_ALIGN;
		dma_free_coherent(dev, PCINET_NET_BUF_SIZE,
				q_info->queue[i].pbuf_virt,
				q_info->queue[i].pbuf_phys);
		q_info->queue[i].status = 0;
		q_info->queue[i].size = 0;
	}

	return 0;
}

/*
** pcinet_host_init_resources() - Initialize host side descriptors and
** buffers.
*/
static int pcinet_host_init_resources(struct device	*dev,
				      struct pci_net	*pcinet,
				      struct pci_net_prv *priv)
{
	struct pci_net_shared_cfg *common_cfg;
	int ret;

	/* Need to allocate queues, Rx and Tx buffers. */
	ret = pcinet_alloc_queues(dev, priv);
	if (ret) {
		pcinet_dev_err("Failed to allocate pcinet network queues\n");
		goto alloc_fail;
	}

	ret = pcinet_alloc_q_buffs(dev, priv->rx_q);
	if (ret) {
		pcinet_dev_err("Failed to allocate pcinet network Rx buffers\n");
		goto alloc_fail;
	}

	ret = pcinet_alloc_q_buffs(dev, priv->tx_q);
	if (ret) {
		pcinet_dev_err("Failed to allocate pcinet network Tx buffers\n");
		goto alloc_fail;
	}

	common_cfg = pcinet->cfg_base;
	common_cfg->rx_q_phys = priv->rx_q_phys;
	common_cfg->tx_q_phys = priv->tx_q_phys;
	common_cfg->status = 0;

	/* Write a sanity value on each Q */
	priv->rx_q->sanity_val = PCINET_HOST_DEV_COMM_SANITY;
	priv->tx_q->sanity_val = PCINET_HOST_DEV_COMM_SANITY;

	return 0;

alloc_fail:
	return -ENOMEM;
}

/*
** pcinet_host_free_resources() - Free host side descriptors and
** buffers.
*/
static int pcinet_host_free_resources(struct device	*dev,
				      struct pci_net	*pcinet,
				      struct pci_net_prv *priv)
{
	struct pci_net_shared_cfg *common_cfg;

	pcinet_dbg("Freeing RX Queue.\n");
	pcinet_free_q_buffs(dev, priv->rx_q);
	pcinet_dbg("Freeing TX Queue.\n");
	pcinet_free_q_buffs(dev, priv->tx_q);
	pcinet_dbg("Free Queues.\n");
	pcinet_free_queues(dev, priv);

	common_cfg = pcinet->cfg_base;
	common_cfg->status = 0;

	priv->rx_q->sanity_val = 0x0;
	priv->tx_q->sanity_val = 0x0;

	return 0;
}

/*
** pcinet_target_init_resources() - Initialize device side resources, by
** translating the addresses and data-structures provided by the host side.
*/
static int pcinet_target_init_resources(struct device		*dev,
					struct pci_net		*pcinet,
					struct pci_net_prv	*priv)
{
	int ret;
	struct pci_net_shared_cfg *common_cfg = pcinet->cfg_base;

	ret = mv_get_host_mapped_mem_base(&priv->host_mem_base,
					  &priv->host_mem_size);
	if (ret)
		return -EFAULT;

	/* Need to translate all host pointers to local pointers,
	** The formula is:
	** local_ptr = host_ptr - host_mem_virt_base
	** Important: device's rx-q should point to host's tx-q, and
	** vice-versa.
	*/
	priv->rx_q = (struct pci_net_q *)(priv->host_mem_base +
			common_cfg->tx_q_phys);
	pcinet_dbg("Remapping host memory from 0x%llx to %p.\n",
			common_cfg->rx_q_phys, priv->rx_q);

	priv->rx_q_phys = common_cfg->tx_q_phys;
	priv->tx_q = (struct pci_net_q *)(priv->host_mem_base +
			common_cfg->rx_q_phys);
	priv->tx_q_phys = common_cfg->rx_q_phys;

	/* Check sanity value in all queues. */
	pcinet_dbg("pcinet: Rx-sanity: 0x%x.\n", priv->rx_q->sanity_val);
	pcinet_dbg("pcinet: Tx-sanity: 0x%x.\n", priv->tx_q->sanity_val);

	return 0;
}


static int pcinet_target_free_resources(struct device		*dev,
					struct pci_net		*pcinet,
					struct pci_net_prv	*priv)
{
	priv->rx_q = NULL;
	priv->rx_q_phys = 0x0;
	priv->tx_q = NULL;
	priv->tx_q_phys = 0x0;

	return 0;
}

int pcinet_init(struct device *dev, struct pci_net *pcinet, bool host)
{
	struct net_device *netdev;
	struct pci_net_prv *priv;
	int i, ret;
	u64 features;
	char name[16] = {'\0'};
	enum mv_target dbell_target;
	int dbell_nr;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5,18,0)
	unsigned char	hw_addr[ETH_ALEN+2];
#endif

	/* Allocate a network device */
	netdev = alloc_etherdev(sizeof(struct pci_net_prv));
	if (!netdev) {
		pcinet_dev_err("netdev alloc failed\n");
		return -ENOMEM;
	}

	/* Initialize the device structure. */
	netdev->irq = 0;
	netdev->tx_queue_len = PCINET_TX_Q_SIZE;
	netdev->watchdog_timeo = 5 * HZ;
	netdev->mtu = PCINET_NET_MTU_SIZE;
	netdev->netdev_ops = &pcinet_dev_ops;
	netdev->flags &= ~IFF_MULTICAST;
	snprintf(name, sizeof(name), "mvmgmt%d", netdev->ifindex);
	strscpy(netdev->name, name, sizeof(netdev->name));

	/* Initialize the private device structure */
	priv = netdev_priv(netdev);

	memset(priv, 0, sizeof(*priv));
	priv->netdev = netdev;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5,18,0)
    hw_addr[0] = 0;
    hw_addr[1] = 0;
    for (i = 2; i < ETH_ALEN; i++)
        hw_addr[i] = i | (host ? 0x10 : 0x0);
    eth_hw_addr_set(netdev, (u8 *)&hw_addr);
#else
    /* Set a static MAC address*/
    netdev->dev_addr[0] = 0;
    netdev->dev_addr[1] = 0;
    for (i = 2; i < ETH_ALEN; i++)
        netdev->dev_addr[i] = i | (host ? 0x10 : 0x0);
#endif

	priv->host = host;

	/* set the polling mode */
	dbell_target = (host) ? MV_TARGET_HOST : MV_TARGET_EP;
	ret = mv_get_num_dbell(pcinet->fclt_nhdl, dbell_target, &dbell_nr);
	if (ret) {
		pcinet_dev_err("%s: get RX dbell failed, err = %d\n",
				netdev->name, ret);
		goto open_fail;
	}

	dbell_nr = 0;
	priv->polling = (dbell_nr) ? 0 : 1;

	/* set the peer notification mode */
	dbell_target = (host) ? MV_TARGET_EP : MV_TARGET_HOST;
	ret = mv_get_num_dbell(pcinet->fclt_nhdl, dbell_target, &dbell_nr);
	if (ret) {
		pcinet_dev_err("%s: get TX dbell failed, err = %d\n",
				netdev->name, ret);
		goto open_fail;
	}

	dbell_nr = 0;
	priv->rx_notify = (dbell_nr) ? 1 : 0;

	hrtimer_init(&priv->tx_done_timer, CLOCK_MONOTONIC,
			HRTIMER_MODE_REL_PINNED);
	priv->tx_done_timer.function = pcinet_hr_timer_cb;
	priv->timer_scheduled = false;
	tasklet_init(&priv->tx_done_tasklet, pcinet_tx_tasklet_cb, (unsigned long)priv);

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5,19,0)
	netif_napi_add(netdev, &priv->napi, pcinet_rx_poll);
#else
	netif_napi_add(netdev, &priv->napi, pcinet_rx_poll, NAPI_POLL_WEIGHT);
#endif
	features = NETIF_F_RXCSUM;
	netdev->features = features;
	netdev->hw_features = features;
	netdev->ethtool_ops = &pcinet_ethtool_ops;

	pcinet->priv = priv;
	priv->pcinet = pcinet;
	priv->pcinet->dev = dev;

	ret = register_netdev(netdev);
	if (ret) {
		pcinet_dev_err("%s: netdev register failed, err = %d\n",
				netdev->name, ret);
		goto open_fail;
	} else {
		pcinet_dev_info("%s: netdev registered, ifindex = %d\n",
				netdev->name, netdev->ifindex);
	}

	return 0;

open_fail:
	free_netdev(netdev);
	return -1;
}
