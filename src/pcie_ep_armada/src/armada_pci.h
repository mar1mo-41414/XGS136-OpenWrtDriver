// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#ifndef _ARMADA_PCI_H_
#define _ARMADA_PCI_H_

#define ARMADA_PCI_HOST_HEARTBEAT_SEC	1

struct armada_dev {
	struct net_device	*agnic_netdev;
	struct net_device	*pcinet_netdev;
	struct timer_list 	heartbeat_timer;
	int			ctrl_fh;
};

#endif /* _ARMADA_PCI_H_ */
