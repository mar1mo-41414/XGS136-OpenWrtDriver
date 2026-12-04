// SPDX-License-Identifier: GPL-2.0
/* Copyright (C) 2020 Marvell. */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/capability.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/skbuff.h>
#include <linux/slab.h>
#include <linux/init.h>
#include <linux/rculist.h>
#include <net/p8022.h>
#include <net/arp.h>
#include <linux/rtnetlink.h>
#include <linux/notifier.h>
#include <net/rtnetlink.h>
#include <net/net_namespace.h>
#include <net/netns/generic.h>
#include <linux/uaccess.h>

#include "if_pport.h"
#include "pport.h"
#include "pportproc.h"


#define DRV_VERSION "0.1"

/* Global PPORT variables */
unsigned int pport_net_id __read_mostly;

const struct pport_hw_ops *pport_def_hw_ops;
struct workqueue_struct *pport_wq;

const char pport_fullname[] = "Physical Port (PPORT) Support";
const char pport_version[] = DRV_VERSION;

#ifdef CUSTOM_FEATURES
struct pport_cust_attrs pport_cust;
#endif


/* End of global variables definitions. */

void register_pport_def_hw_ops(const struct pport_hw_ops *def_ops)
{
	pport_def_hw_ops = def_ops;
}
EXPORT_SYMBOL(register_pport_def_hw_ops);

void unregister_pport_def_hw_ops(void)
{
	pport_def_hw_ops = NULL;
}
EXPORT_SYMBOL(unregister_pport_def_hw_ops);

static int pport_group_prealloc_pid(struct pport_group *vg, u16 pport_id)
{
	struct net_device **array;
	unsigned int group;
	unsigned int size;

	ASSERT_RTNL();

	group = pport_proto_idx(pport_id);

	array = vg->pport_devices_arrays[group];
	if (array != NULL)
		return 0;

	size = sizeof(struct net_device *) * PPORT_GROUP_ARRAY_PART_LEN;
	array = kzalloc(size, GFP_KERNEL);
	if (array == NULL)
		return -ENOBUFS;

	vg->pport_devices_arrays[group] = array;
	return 0;
}

void pport_free_hw_addr_list(struct netdev_hw_addr_list *list)
{
	struct netdev_hw_addr *shadow_ha, *tmp;

	list_for_each_entry_safe(shadow_ha, tmp, &list->list, list) {
		list_del(&shadow_ha->list);
		kfree(shadow_ha);
	}

	list->count = 0;
}

void unregister_pport_dev(struct net_device *dev, struct list_head *head)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct net_device *real_dev = pport->real_dev;
	struct real_dev_pinfo *rdev_pinfo;
	struct pport_group *grp;
	u16 pport_id = pport->pport_id;

	ASSERT_RTNL();
	/* If ever false, let's find out and not let this break anything. */
	if (unlikely(!rtnl_is_locked()))
		return;

	if (!is_pport_dev(dev)) {
		netdev_warn(dev, "is not a pport, skipping netdev unregister\n");
		return;
	}

	cancel_work_sync(&pport->sync_rx_mode);
	pport_free_hw_addr_list(&pport->mc);
	pport_free_hw_addr_list(&pport->uc);

	rdev_pinfo = pport_real_dev_info_find(real_dev);
	if (!rdev_pinfo) {
		netdev_err(dev, "pport_dev is an orphan, can't unregister\n");
		return;
	}

	grp = &rdev_pinfo->grp;

	grp->nr_pport_devs--;

	/* Dereference the pport net_device. */
	pport_group_set_device(grp, pport_id, NULL);

	netdev_upper_dev_unlink(real_dev, dev);
	/* Because unregister_netdevice_queue() makes sure at least one rcu
	 * grace period is respected before device freeing,
	 * we dont need to call synchronize_net() here.
	 */

	/* Switch back to pport created netdev_rx_queue. */
#ifdef CONFIG_SYSFS
	dev->_rx = pport->_rx_created;
#endif
	unregister_netdevice_queue(dev, head);

	pport_pid_del(real_dev, pport_id);


	/* Get rid of the pport's reference to real_dev */
	dev_put(real_dev);
}
EXPORT_SYMBOL(unregister_pport_dev);

int pport_check_real_dev(struct net_device *real_dev, u16 port_id)
{
	/* If ever false, let's find out and not let this break anything. */
	ASSERT_RTNL();
	if (unlikely(!rtnl_is_locked()))
		return -EPERM;

	if (_pport_find_dev(real_dev, port_id) != NULL)
		return -EEXIST;

	return 0;
}

/* Must be invoked with rcu_read_lock or with RTNL. */
struct net_device *_pport_find_dev(struct net_device *real_dev, u16 port_id)
{
	struct real_dev_pinfo *rdev_pinfo = pport_real_dev_info_find(real_dev);

	if (rdev_pinfo)
		return pport_group_get_device(&rdev_pinfo->grp, port_id);

	return NULL;
}


struct net_device *pport_find_dev(struct net_device *real_dev, u16 port_id)
{
	struct net_device *pport_dev;

	ASSERT_RTNL();
	/* If ever false, let's find out and not let this break anything. */
	if (unlikely(!rtnl_is_locked()))
		return NULL;

	pport_dev = _pport_find_dev(real_dev, port_id);
	return pport_dev;
}
EXPORT_SYMBOL(pport_find_dev);



int register_pport_dev(struct net_device *dev)
{
	struct pport_dev_priv *pport = pport_dev_priv(dev);
	struct net_device *real_dev = pport->real_dev;
	u16 pport_id = pport->pport_id;
	struct real_dev_pinfo *rdev_pinfo;
	struct pport_group *grp;
	int err;


	ASSERT_RTNL();
	/* If ever false, let's find out and not let this break anything. */
	if (unlikely(!rtnl_is_locked()))
		return -EPERM;

	err = pport_pid_add(real_dev, dev, pport_id);
	if (err)
		return err;

	rdev_pinfo = pport_real_dev_info_find(real_dev);
	/* rdev_pinfo should be there now. pport_pid_add took care of it */
	WARN_ON(!rdev_pinfo);
	if (!rdev_pinfo)
		return -ENXIO;

	grp = &rdev_pinfo->grp;

	err = pport_group_prealloc_pid(grp, pport_id);
	if (err < 0)
		goto out_pid_del;

#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 4, 0)
	pport->nest_level = dev_get_nest_level(real_dev) + 1;
#endif
	err = register_netdevice(dev);
	if (err < 0)
		goto out_pid_del;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 15, 0)
	err = netdev_upper_dev_link(real_dev, dev, NULL);
#else
	err = netdev_upper_dev_link(real_dev, dev);
#endif

	if (err)
		goto out_unregister_netdev;

	/* Account for reference in struct pport_dev_priv */
	dev_hold(real_dev);

	netif_stacked_transfer_operstate(real_dev, dev);
	linkwatch_fire_event(dev); /* _MUST_ call rfc2863_policy() */

	/* So, got the sucker initialized, now lets place
	 * it into our local structure.
	 */
	pport_group_set_device(grp, pport_id, dev);
	grp->nr_pport_devs++;

	return 0;

out_unregister_netdev:
	unregister_netdevice(dev);
out_pid_del:
	pport_pid_del(real_dev, pport_id);
	return err;
}

void pport_get_device_name(char *name, struct pport_net *vn, u16 port_id)
{
	/* Gotta set up the fields for the device. */
	switch (vn->name_type) {
	case PPORT_NAME_TYPE_PLUS_PID:
		/* Put our pport.PORT_ID in the name.
		 * Name will look like:	 pport_ABCD
		 */
		snprintf(name, IFNAMSIZ, "pport_%.4x", port_id);
		break;
	case PPORT_NAME_TYPE_ALPHA_NUM:
		if (IS_LOCAL(port_id)) {
			snprintf(name, IFNAMSIZ, "pport_l%d",
				 PPORT_EXT_LOCAL_ID(port_id));
		} else  {
			snprintf(name, IFNAMSIZ, "pport_l%ds%d%c%d",
				PPORT_LOCAL_PORT_ID(port_id),
				PPORT_DEV_ID(port_id),
				IS_REM_TRUNK(port_id) ? 't':'p',
				PPORT_REM_PORT_NUM(port_id));
		}
		break;
	default:
		snprintf(name, IFNAMSIZ, "pport_%.4x", port_id);
	}
}

/* Called from link workqueue */
static void pport_wq_dev_link_event(struct work_struct *work)
{
	struct delayed_work *delay = to_delayed_work(work);
	struct pport_dev_priv *pport = container_of(delay,
						    struct pport_dev_priv,
						    wq_task);
	struct net_device *dev = pport->dev;
	u16 wq_delay = (PPORT_WQ_DELAY * HZ) / 2000;
	bool link_is_up = true;
	int err;

	/* Check Link status on ethernet port */
	err = pport_hw_cached_state_get(pport, pport->pport_id, &link_is_up);
	if (err) {
		netdev_err(dev, "failed to get port status\n");
		goto out;
	}

	if (link_is_up) {
		if (netif_carrier_ok(dev))
			goto out;
		if (pport->ksettings.base.port == PORT_FIBRE) {
			err = pport_hw_link_ksettings_get(pport, pport->pport_id,
							  &pport->ksettings.base.autoneg,
							  &pport->ksettings.base.speed,
							  &pport->ksettings.base.duplex);
			if (err) {
				netdev_err(dev, "failed to get port ksettings\n");
				goto out;
			}
			if (pport->ksettings.base.speed == SPEED_UNKNOWN ||
			    pport->ksettings.base.duplex == DUPLEX_UNKNOWN)
				goto out;
		}
		netif_carrier_on(dev);
		pport_hw_state_set(pport, pport->pport_id, 3);
		if (netif_msg_link(pport))
			netdev_info(dev, "link up\n");
	} else {
		if (!netif_carrier_ok(dev))
			goto out;
		pport_hw_state_set(pport, pport->pport_id, 2);
		netif_carrier_off(dev);
		if (netif_msg_link(pport))
			netdev_info(dev, "link down\n");
	}

out:
	queue_delayed_work(pport->pport_wq, &pport->wq_task, wq_delay);
}

/*  Attach a PPORT device to a mac address (ie Ethernet Card).
 *  Returns 0 if the device was created or a negative error code otherwise.
 */
int register_pport_device(struct net_device *real_dev, u16 port_id)
{
	struct net_device *new_dev;
	struct pport_dev_priv *pport;
	struct net *net = dev_net(real_dev);
	struct pport_net *vn = net_generic(net, pport_net_id);
	char name[IFNAMSIZ];
	int err;

	/* FIXME: port_tag_check() */

	err = pport_check_real_dev(real_dev, port_id);
	if (err < 0)
		return err;

	pport_get_device_name(name, vn, port_id);

	new_dev = alloc_netdev(sizeof(struct pport_dev_priv), name,
			       NET_NAME_UNKNOWN, pport_setup);
	if (new_dev == NULL)
		return -ENOBUFS;

	dev_net_set(new_dev, net);
	/* need 4 bytes for extra PPORT header info,
	 * hope the underlying device can handle it.
	 */
	new_dev->mtu = min(real_dev->mtu, ((unsigned int)ETH_DATA_LEN));

	pport = pport_dev_priv(new_dev);
	pport->dev = new_dev;
	pport->pport_id = port_id;
	pport->real_dev = real_dev;
	pport->dent = NULL;
	pport->flags = PPORT_FLAG_LOOSE_BINDING;
	pport->def_hw_ops = &pport_def_hw_ops;
	pport->cfg_hw_ops = NULL;
	pport->msg_enable = NETIF_MSG_LINK;

	pport->pport_wq = pport_wq;
	INIT_DELAYED_WORK(&pport->wq_task, pport_wq_dev_link_event);

	INIT_WORK(&pport->sync_rx_mode, pport_sync_rx_mode);
	pport->sync_rx_mode_sched = false;
	mutex_init(&pport->sync_rx_mode_mtx);

	__hw_addr_init(&pport->mc);
	__hw_addr_init(&pport->uc);

	ratelimit_state_init(&pport->ratelimit, HZ, 1);
	ratelimit_set_flags(&pport->ratelimit, RATELIMIT_MSG_ON_RELEASE);

	new_dev->rtnl_link_ops = &pport_link_ops;
	err = register_pport_dev(new_dev);
	if (err < 0)
		goto out_free_newdev;
	/* Linux works with the real_dev rx_queues. Store the created ones. */
#ifdef CONFIG_SYSFS
	pport->_rx_created = new_dev->_rx;
	new_dev->_rx = real_dev->_rx;
#endif
	return 0;

out_free_newdev:
	if (new_dev->reg_state == NETREG_UNINITIALIZED)
		free_netdev(new_dev);
	return err;
}
EXPORT_SYMBOL(register_pport_device);


static void pport_sync_address(struct net_device *dev,
			      struct net_device *pportdev)
{
	struct pport_dev_priv *pport = pport_dev_priv(pportdev);

	/* May be called without an actual change */
	if (ether_addr_equal(pport->real_dev_addr, dev->dev_addr))
		return;

	/* pport continues to inherit address of lower device */
	if (pport_dev_inherit_address(pportdev, dev))
		goto out;

	/* pport address was different from the old address and is equal to
	 * the new address
	 */
	if (!ether_addr_equal(pportdev->dev_addr, pport->real_dev_addr) &&
	    ether_addr_equal(pportdev->dev_addr, dev->dev_addr))
		dev_uc_del(dev, pportdev->dev_addr);

	/* pport address was equal to the old address and is different from
	 * the new address
	 */
	if (ether_addr_equal(pportdev->dev_addr, pport->real_dev_addr) &&
	    !ether_addr_equal(pportdev->dev_addr, dev->dev_addr))
		dev_uc_add(dev, pportdev->dev_addr);

out:
	ether_addr_copy(pport->real_dev_addr, dev->dev_addr);
}

static void pport_transfer_features(struct net_device *dev,
				   struct net_device *pportdev)
{
	/* FIXME: Revisit this code */
	pportdev->hard_header_len = dev->hard_header_len;

#if IS_ENABLED(CONFIG_FCOE)
	pportdev->fcoe_ddp_xid = dev->fcoe_ddp_xid;
#endif

	netdev_update_features(pportdev);
}

static int __pport_device_event(struct net_device *dev, unsigned long event)
{
	int err = 0;

	switch (event) {
	case NETDEV_CHANGENAME:
		pport_proc_rem_dev(dev);
		err = pport_proc_add_dev(dev);
		break;
	case NETDEV_REGISTER:
		err = pport_proc_add_dev(dev);
		break;
	case NETDEV_UNREGISTER:
		pport_proc_rem_dev(dev);
		break;
	}

	return err;
}

static int pport_device_event(struct notifier_block *unused,
			      unsigned long event, void *ptr)
{
	struct net_device *real_dev = netdev_notifier_info_to_dev(ptr);
	struct real_dev_pinfo *rdev_pinfo;
	int flags;
	struct net_device *pport_dev = NULL;
	struct pport_dev_priv *pport;
	bool last = false;
	LIST_HEAD(list);

	if (is_pport_dev(real_dev)) {
		int err = __pport_device_event(real_dev, event);

		if (err)
			return notifier_from_errno(err);
	}

	ASSERT_RTNL();

	/* If rtnl_lock() is false - fail.
	 * But only if the device in question concerns us.
	 */
	if (unlikely(!rtnl_is_locked()))
		rcu_read_lock();

	rdev_pinfo = pport_real_dev_info_find(real_dev);
	if (!rdev_pinfo) {
		if (unlikely(!rtnl_is_locked()))
			rcu_read_unlock();
		goto out;
	}
	if (unlikely(!rtnl_is_locked()))
		return NOTIFY_BAD;

	switch (event) {
	case NETDEV_CHANGE:
		/* For now, propagate real device state to pport devices */
		pport_group_for_each_dev(real_dev, pport_dev)
			netif_stacked_transfer_operstate(real_dev, pport_dev);
		break;

	case NETDEV_CHANGEADDR:
		/* Adjust unicast filters on underlying device */
		pport_group_for_each_dev(real_dev, pport_dev) {
			flags = pport_dev->flags;
			if (!(flags & IFF_UP))
				continue;

			pport_sync_address(real_dev, pport_dev);
		}
		break;

	case NETDEV_CHANGEMTU:
		pport_group_for_each_dev(real_dev, pport_dev) {
			FUNC_LINE_STRING(pport_dev->name);
			if (pport_dev->mtu <= real_dev->mtu)
				continue;

			dev_set_mtu(pport_dev, real_dev->mtu);
		}
		break;

	case NETDEV_FEAT_CHANGE:
		/* Propagate device features to underlying device */
		pport_group_for_each_dev(real_dev, pport_dev)
			pport_transfer_features(real_dev, pport_dev);
		break;

	case NETDEV_DOWN: {
		struct net_device *tmp;
		LIST_HEAD(close_list);

		/* Put all PPORTs for this real_dev in the down state too.  */
		pport_group_for_each_dev(real_dev, pport_dev) {
			flags = pport_dev->flags;
			if (!(flags & IFF_UP))
				continue;

			pport = pport_dev_priv(pport_dev);
			if (!(pport->flags & PPORT_FLAG_LOOSE_BINDING))
				list_add(&pport_dev->close_list, &close_list);
		}

		dev_close_many(&close_list, false);

		list_for_each_entry_safe(pport_dev, tmp, &close_list,
					 close_list) {
			/* Do not transfer operstate from underlying layer */
			list_del_init(&pport_dev->close_list);
		}
		list_del(&close_list);
		break;
	}
	case NETDEV_UP:
		/* Put all PPORTs for this real_dev in the up state too.  */
		pport_group_for_each_dev(real_dev, pport_dev) {
			flags = dev_get_flags(pport_dev);
			if (flags & IFF_UP)
				continue;

			pport = pport_dev_priv(pport_dev);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0)
			if (!(pport->flags & PPORT_FLAG_LOOSE_BINDING))
				dev_change_flags(pport_dev, flags | IFF_UP, NULL);
#else
			if (!(pport->flags & PPORT_FLAG_LOOSE_BINDING))
				dev_change_flags(pport_dev, flags | IFF_UP);
#endif
			/* Do not transfer operstate from underlying layer */
		}
		break;

	case NETDEV_UNREGISTER:
		/* twiddle thumbs on netns device moves */
		if (real_dev->reg_state != NETREG_UNREGISTERING)
			break;

		while ((pport_dev =
			pport_group_get_next_dev(real_dev, NULL))) {
			/* removal of last pport_id destroys rdev_pinfo,
			 * abort afterwards
			 */
			if (rdev_pinfo->nr_pports == 1)
				last = true;

			unregister_pport_dev(pport_dev, &list);
			if (last)
				break;
		}
		unregister_netdevice_many(&list);
		break;

	case NETDEV_PRE_TYPE_CHANGE:
		/* Forbid underlaying device to change its type. */
		if (pport_uses_dev(real_dev))
			return NOTIFY_BAD;
		break;

	case NETDEV_NOTIFY_PEERS:
	case NETDEV_BONDING_FAILOVER:
	case NETDEV_RESEND_IGMP:
		/* Propagate to pport devices */
		pport_group_for_each_dev(real_dev, pport_dev)
			call_netdevice_notifiers(event, pport_dev);
		break;
	}

out:
	return NOTIFY_DONE;
}

static struct notifier_block pport_notifier_block __read_mostly = {
	.notifier_call = pport_device_event,
};

/*
 *	PPORT IOCTL handler.
 *	o execute requested action or pass command to the device driver
 *   arg is really a struct pport_ioctl_args __user *.
 */
__attribute__((unused)) static int pport_ioctl_handler(struct net *net, void __user *arg)
{
	int err;
	struct pport_ioctl_args args;
	struct net_device *dev = NULL;

	if (copy_from_user(&args, arg, sizeof(struct pport_ioctl_args)))
		return -EFAULT;

	/* Null terminate this sucker, just in case. */
	args.device1[sizeof(args.device1) - 1] = 0;
	args.u.device2[sizeof(args.u.device2) - 1] = 0;

	rtnl_lock();

	switch (args.cmd) {
	case SET_PPORT_FLAG_CMD:
	case ADD_PPORT_CMD:
	case DEL_PPORT_CMD:
	case GET_PPORT_REALDEV_NAME_CMD:
	case GET_PPORT_VID_CMD:
		err = -ENODEV;
		dev = __dev_get_by_name(net, args.device1);
		if (!dev)
			goto out;

		err = -EINVAL;
		if (args.cmd != ADD_PPORT_CMD && !is_pport_dev(dev))
			goto out;
	}

	switch (args.cmd) {
	case SET_PPORT_FLAG_CMD:
		err = -EPERM;
		if (!ns_capable(net->user_ns, CAP_NET_ADMIN))
			break;
		err = pport_dev_change_flags(dev,
					    args.pport_qos ? args.u.flag : 0,
					    args.u.flag);
		break;

	case SET_PPORT_NAME_TYPE_CMD:
		err = -EPERM;
		if (!ns_capable(net->user_ns, CAP_NET_ADMIN))
			break;
		if (args.u.name_type < PPORT_NAME_TYPE_HIGHEST) {
			struct pport_net *vn;

			vn = net_generic(net, pport_net_id);
			vn->name_type = args.u.name_type;
			err = 0;
		} else {
			err = -EINVAL;
		}
		break;

	case ADD_PPORT_CMD:
		err = -EPERM;
		if (!ns_capable(net->user_ns, CAP_NET_ADMIN))
			break;
		err = register_pport_device(dev, args.u.VID);
		break;

	case DEL_PPORT_CMD:
		err = -EPERM;
		if (!ns_capable(net->user_ns, CAP_NET_ADMIN))
			break;
		unregister_pport_dev(dev, NULL);
		err = 0;
		break;

	case GET_PPORT_REALDEV_NAME_CMD:
		err = 0;
		pport_dev_get_realdev_name(dev, args.u.device2);
		if (copy_to_user(arg, &args, sizeof(struct pport_ioctl_args)))
			err = -EFAULT;
		break;

	case GET_PPORT_VID_CMD:
		err = 0;
		args.u.VID = pport_dev_pport_id(dev);
		if (copy_to_user(arg, &args, sizeof(struct pport_ioctl_args)))
			err = -EFAULT;
		break;

	default:
		err = -EOPNOTSUPP;
		break;
	}
out:
	rtnl_unlock();
	return err;
}


#ifdef CUSTOM_FEATURES
/* API’s for Set & Get the callback functions structure */
void cust_set_ops(const struct custom_ops *ops)
{
	pport_cust.cust_ops = ops;
}
EXPORT_SYMBOL(cust_set_ops);

void cust_get_ops(const struct custom_ops **ops)
{
	*ops = pport_cust.cust_ops;
}
EXPORT_SYMBOL(cust_get_ops);

/* API’s to set and get the cookie, that is given to the callback functions */
void cust_set_def_cookie(void *cookie)
{
	pport_cust.cookie = cookie;
}
EXPORT_SYMBOL(cust_set_def_cookie);

void cust_get_def_cookie(void **cookie)
{
	*cookie = pport_cust.cookie;
}
EXPORT_SYMBOL(cust_get_def_cookie);

#endif


static int __net_init pport_init_net(struct net *net)
{
	struct pport_net *vn = net_generic(net, pport_net_id);
	int err;

	vn->name_type = PPORT_NAME_TYPE_ALPHA_NUM;

	err = pport_proc_init(net);

	return err;
}

static void __net_exit pport_exit_net(struct net *net)
{
	pport_proc_cleanup(net);
}

static struct pernet_operations pport_net_ops = {
	.init = pport_init_net,
	.exit = pport_exit_net,
	.id   = &pport_net_id,
	.size = sizeof(struct pport_net),
};

static int __init pport_proto_init(void)
{
	int err;

	pr_info("%s v%s\n", pport_fullname, pport_version);

	err = register_pernet_subsys(&pport_net_ops);
	if (err < 0)
		goto err0;

	err = register_netdevice_notifier(&pport_notifier_block);
	if (err < 0)
		goto err2;

	err = pport_netlink_init();
	if (err < 0)
		goto err3;

	/* Following call replaces 'vlan' with 'pport', as the receiver of vlan ioctl's.
	 * Allows to create pports in shell by use of the 'vconfig' utility.
	 */
#ifdef CONFIG_PPORT_VLAN_IOCTL_STEAL
	vlan_ioctl_set(pport_ioctl_handler);
#endif

	/* mv_pport workqueue used for link events */
	pport_wq = create_singlethread_workqueue("mv_pport");
	if (!pport_wq)
		return -ENOMEM;

	return 0;

err3:
	unregister_netdevice_notifier(&pport_notifier_block);
err2:
	unregister_pernet_subsys(&pport_net_ops);
err0:
	return err;
}

static void __exit pport_cleanup_module(void)
{

#ifdef CONFIG_PPORT_VLAN_IOCTL_STEAL
	vlan_ioctl_set(NULL);
#endif

	pport_netlink_fini();

	unregister_netdevice_notifier(&pport_notifier_block);

	unregister_pernet_subsys(&pport_net_ops);

	flush_workqueue(pport_wq);
	destroy_workqueue(pport_wq);
	pport_wq = NULL;

	rcu_barrier(); /* Wait for completion of call_rcu()'s */
}

module_init(pport_proto_init);
module_exit(pport_cleanup_module);

MODULE_LICENSE("GPL");
MODULE_VERSION(DRV_VERSION);
