/* SPDX-License-Identifier: GPL-2.0 */
/* Copyright (C) 2020 Marvell. */

#ifndef __BEN_PPORT_PROC_INC__
#define __BEN_PPORT_PROC_INC__

#ifdef CONFIG_PROC_FS
struct net;

int pport_proc_init(struct net *net);
void pport_proc_rem_dev(struct net_device *pportdev);
int pport_proc_add_dev(struct net_device *pportdev);
void pport_proc_cleanup(struct net *net);

#else /* No CONFIG_PROC_FS */

#define pport_proc_init(net)	(0)
#define pport_proc_cleanup(net)	do {} while (0)
#define pport_proc_add_dev(dev)	({(void)(dev), 0; })
#define pport_proc_rem_dev(dev)	do {} while (0)
#endif

#endif /* !(__BEN_PPORT_PROC_INC__) */
