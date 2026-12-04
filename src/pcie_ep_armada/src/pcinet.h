// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#ifndef _PCINET_H_
#define _PCINET_H_

#include <linux/msi.h>
#include <linux/interrupt.h>
#include <linux/netdevice.h>
#include <linux/ethtool.h>

// #define PCINET_DEBUG
#ifdef PCINET_DEBUG
#define pcinet_dbg	pr_warn
#define pcinet_dbg_once	pr_warn_once
#else
#define pcinet_dbg(x...)
#define pcinet_dbg_once(x...)
#endif

#define pcinet_dev_dbg(format, arg...) \
	dev_dbg(dev, "pcinet: Dbg: " format, ## arg)
#define pcinet_dev_info(format, arg...) \
	dev_info(dev, "pcinet: " format, ## arg)
#define pcinet_dev_warn(format, arg...) \
	dev_warn(dev, "pcinet: Warn: " format, ## arg)
#define pcinet_dev_err(format, arg...) \
	dev_err(dev, "pcinet: Error: " format, ## arg)

/* Net-driver config options */
#define PCINET_NET_BUF_SIZE		2048
#define PCINET_NET_MTU_SIZE		1500
#define PCINET_RX_Q_SIZE		1024
#define PCINET_TX_Q_SIZE		1024

#define PCINET_HOST_DEV_COMM_SANITY	0x01234567

/*
** - entry: Holds command and status information
** - size: buffer size
** - phys_ptr: Data pointer physical address.
** - drv_data: driver private information
*/
#define Q_ENTRY_STATUS_HOST_OWN	0x80000000
#define Q_ENTRY_STATUS_FREE_SKB	0x01000000
struct pci_net_q_entry {
	u32		status;
	u32		size;
	u64		pbuf_phys;
	void		*pbuf_virt;
	struct sk_buff	*skb;
};

struct pci_net_q {
	/*
	** In host side - virtual address in local memory.
	** In device side - virtual address of pcie mapped memory.
	*/
	struct pci_net_q_entry	*queue;
	struct pci_net_q_entry	*dev_queue;
	int			q_size;
	int			q_last;
	int			push_idx;
	int			pop_idx;

	u32			sanity_val;
	/* physical address in host's memory. */
	uint64_t		q_phys_addr;
};

struct pci_net;

struct pci_net_prv {
	struct net_device	*netdev;
	struct pci_net		*pcinet;
	struct delayed_work	pcinet_link;
	struct net_device_stats	stats;
	spinlock_t		lock;
	struct napi_struct	napi;
	unsigned long		flags;

	u8			init_done; /* on open */
	u8			init_resources_done; /* on worker */
	u8			pad[2];

	struct timer_list	rx_poll_timer;
	struct hrtimer		tx_done_timer;
	bool			timer_scheduled;
	struct tasklet_struct	tx_done_tasklet;

	bool			host;
	bool			polling;
	bool 			rx_notify;
	u64			host_mem_base;
	size_t			host_mem_size;

	/*
	** Host: allocated locally.
	** Device: Points to structures allocated by host.
	*/
	struct pci_net_q	*rx_q;
	u64			rx_q_phys;
	struct pci_net_q	*tx_q;
	u64			tx_q_phys;
};

/*  routine              status change
 *  -------              -------------
 *  pcinet_init()        -> PCINET_LINK_IS_DOWN                    (Host/Target)
 *  pcinet_open()        * -> PCINET_NETIF_OPEN                    (Host/Target)
 *  pcinet_stop()        * -> PCINET_NETIF_STOP                    (Host/Target)
 *  pcinet_link_worker() PCINET_NETIF_OPEN   -> PCINET_LINK_HOST_UP       (Host)
 *        -"-            PCINET_LINK_HOST_UP                            (Target)
 *        -"-            PCINET_LINK_HOST_UP -> PCINET_LINK_ESTABLISHED (Target)
 *        -"-            PCINET_LINK_ESTABLISHED                   (Host/Target)
 *        -"-            PCINET_NETIF_STOP                         (Host/Target)
 *        -"-            PCINET_LINK_IS_DOWN                       (Host/Target)
 */

/* status                  applies on  action           status change
 * --------------          ----------  --------------   -----------------------
 * PCINET_NETIF_OPEN       Host        init port        PCINET_LINK_HOST_UP
 * PCINET_LINK_HOST_UP     Target      init port+netif  PCINET_LINK_ESTABLISHED
 * PCINET_LINK_ESTABLISHED Host        init netif
 * PCINET_NETIF_STOP       Host/Target stop port+netif  PCINET_LINK_IS_DOWN
 */
enum link_status {
	PCINET_LINK_IS_DOWN	= 0x00,
	PCINET_NETIF_OPEN	= 0x80,
	PCINET_NETIF_STOP	= 0x81,
	PCINET_LINK_HOST_UP	= 0x82,
	PCINET_LINK_ESTABLISHED	= 0x83,
};

struct pci_net_cfg_mac {
	union {
		u64	m_64;
		struct {
			u8	cookie[2];
			u8	mac[ETH_ALEN];
		} m_8;
	};
};

struct pci_net_shared_cfg {
	u64			rx_q_phys;
	u64			tx_q_phys;
	enum link_status	link_status;
	bool			link_change;
	u32			status;
	u32			reserved;	/* align to u64 */
	u64			remote_mac;
};

struct pci_net {
	struct device		*dev;
	void			*cfg_base;   /* struct pcinet_common_cfg */
	struct pci_net_prv	*priv;
	int			fclt_nhdl;
};

enum pcinet_flags {
	__PCINET_RESETTING,
	__PCINET_LINK_STOP,
};

#define local_virt_addr(priv, phys, virt)	\
	((priv->host) ?				\
		(virt) : ((typeof(virt))(priv->host_mem_base + phys)))

int pcinet_init(struct device *dev, struct pci_net *pcinet, bool host_mode);
void pcinet_remove(struct net_device *netdev);
int pcinet_alloc_single_queue(struct device *dev, struct pci_net_q *q_info, int size);
int pcinet_free_single_queue(struct device *dev, struct pci_net_q *q_info);
int pcinet_alloc_queues(struct device *dev, struct pci_net_prv *priv);
int pcinet_free_queues(struct device *dev, struct pci_net_prv *prv);
int pcinet_alloc_q_buffs(struct device *dev, struct pci_net_q *q_info);
int pcinet_free_q_buffs(struct device *dev, struct pci_net_q *q_info);

#endif /* _PCINET_H_ */
