// SPDX-License-Identifier: GPL-2.0
/* Copyright (C) 2020 Marvell. */

#include <linux/kernel.h>
#include <linux/netdevice.h>
#include "if_pport.h"
#include <linux/module.h>
#include <net/net_namespace.h>
#include <net/netlink.h>
#include <net/rtnetlink.h>
#include "pport.h"

static const struct nla_policy pport_policy[IFLA_VLAN_MAX + 1] = {
	[IFLA_VLAN_ID]		= { .type = NLA_U16 },
	[IFLA_VLAN_FLAGS]	= { .len = sizeof(struct ifla_vlan_flags) },
	[IFLA_VLAN_EGRESS_QOS]	= { .type = NLA_NESTED },
	[IFLA_VLAN_INGRESS_QOS] = { .type = NLA_NESTED },
	[IFLA_VLAN_PROTOCOL]	= { .type = NLA_U16 },
};


static int pport_validate(struct nlattr *tb[], struct nlattr *data[],
			 struct netlink_ext_ack *extack)
{
	struct ifla_vlan_flags *flags;

	if (tb[IFLA_ADDRESS]) {
		if (nla_len(tb[IFLA_ADDRESS]) != ETH_ALEN)
			return -EINVAL;
		if (!is_valid_ether_addr(nla_data(tb[IFLA_ADDRESS])))
			return -EADDRNOTAVAIL;
	}

	if (!data)
		return -EINVAL;

	if (data[IFLA_VLAN_FLAGS]) {
		flags = nla_data(data[IFLA_VLAN_FLAGS]);
		if ((flags->flags & flags->mask) &
		    ~(PPORT_FLAG_LOOSE_BINDING))
			return -EINVAL;
	}

	return 0;
}

static int pport_changelink(struct net_device *dev, struct nlattr *tb[],
			   struct nlattr *data[],
			   struct netlink_ext_ack *extack)
{
	struct ifla_vlan_flags *flags;

	if (data[IFLA_VLAN_FLAGS]) {
		flags = nla_data(data[IFLA_VLAN_FLAGS]);
		pport_dev_change_flags(dev, flags->flags, flags->mask);
	}

	return 0;
}

static int pport_newlink(struct net *src_net, struct net_device *dev,
			struct nlattr *tb[], struct nlattr *data[],
			struct netlink_ext_ack *extack)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct net_device *real_dev;
	unsigned int max_mtu;
	int err;


	if (!data[IFLA_VLAN_ID])
		return -EINVAL;

	if (!tb[IFLA_LINK])
		return -EINVAL;
	real_dev = __dev_get_by_index(src_net, nla_get_u32(tb[IFLA_LINK]));
	if (!real_dev)
		return -ENODEV;

	pport->pport_id	 = nla_get_u16(data[IFLA_VLAN_ID]);
	pport->real_dev	 = real_dev;
	pport->flags	 = 0;

	/* Must have rtnl_lock() */
	err = pport_check_real_dev(real_dev, pport->pport_id);
	if (err < 0)
		return err;

	max_mtu = real_dev->mtu;
	if (!tb[IFLA_MTU])
		dev->mtu = max_mtu;
	else if (dev->mtu > max_mtu)
		return -EINVAL;

	err = pport_changelink(dev, tb, data, extack);
	if (err < 0)
		return err;

	return register_pport_dev(dev);
}


static size_t pport_get_size(const struct net_device *dev)
{
	return nla_total_size(2) +	/* IFLA_VLAN_PROTOCOL */
	       nla_total_size(2) +	/* IFLA_VLAN_ID */
	       nla_total_size(sizeof(struct ifla_vlan_flags)); /* IFLA_VLAN_FLAGS */
}

static int pport_fill_info(struct sk_buff *skb, const struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct ifla_vlan_flags f;

	if (nla_put_u16(skb, IFLA_VLAN_ID, pport->pport_id))
		goto nla_put_failure;
	if (pport->flags) {
		f.flags = pport->flags;
		f.mask  = ~0;
		if (nla_put(skb, IFLA_VLAN_FLAGS, sizeof(f), &f))
			goto nla_put_failure;
	}

	return 0;

nla_put_failure:
	return -EMSGSIZE;
}

static struct net *pport_get_link_net(const struct net_device *dev)
{
	struct net_device *real_dev = pport_dev_priv(dev)->real_dev;

	return dev_net(real_dev);
}

struct rtnl_link_ops pport_link_ops __read_mostly = {
	.kind		= "pport",
	.maxtype	= IFLA_VLAN_MAX,
	.policy		= pport_policy,
	.priv_size	= sizeof(struct pport_dev_priv),
	.setup		= pport_setup,
	.validate	= pport_validate,
	.newlink	= pport_newlink,
	.changelink	= pport_changelink,
	.dellink	= unregister_pport_dev,
	.get_size	= pport_get_size,
	.fill_info	= pport_fill_info,
	.get_link_net	= pport_get_link_net,
};

int __init pport_netlink_init(void)
{
	return rtnl_link_register(&pport_link_ops);
}

void __exit pport_netlink_fini(void)
{
	rtnl_link_unregister(&pport_link_ops);
}

MODULE_ALIAS_RTNL_LINK("pport");
