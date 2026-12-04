// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#ifndef _ARMADA_EP_H_
#define _ARMADA_EP_H_

#include <linux/if_ether.h>
#include <linux/miscdevice.h>

struct armada_ep_dev {
	struct net_device	*pcinet_netdev;
	struct platform_device	*pdev;
	struct miscdevice	mdev;
	int			ctrl_fh;
	uint8_t			host_mac[ETH_ALEN];
};

#endif /* _ARMADA_EP_H_ */

