 // SPDX-License-Identifier: GPL-2.0-only
 /* Copyright (C) 2020 Marvell. */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/list.h>
#include <linux/io.h>
#include <linux/errno.h>
#include <linux/kobject.h>
#include <linux/atomic.h>
#include <linux/device.h>
#include <linux/resource_ext.h>
#include <linux/rtnetlink.h>

#include "mv_nwa_host.h"
#include "if_pport.h"
#ifndef NWA_LOCAL_NO_PCIE
#include "mv_facility.h"
#endif

#ifdef MUX_LAG_SUPPORT
#include "if_mux_lag.h"
#endif

struct nwa_mailbox npu_mailbox;
static u16 wq_delay = (NWA_WQ_DELAY * HZ) / 1000;
struct net_device *real_dev;

static struct kobject *nwa_kobject;
static int nwa_pports_status;
static int stats_cleared;

static char *mux_ifname;
static char *mux_devname;

#ifdef NWA_LOCAL_NO_PCIE
module_param(mux_ifname, charp, 0444);
MODULE_PARM_DESC(mux_ifname, "Mux if-name (like eth3)");
module_param(mux_devname, charp, 0444);
MODULE_PARM_DESC(mux_devname, "Mux dev-name (like eth)");

static void nwa_pports_set_mux_name(void)
{
	/* Depends upon SoC. May be set over module_param */
	if (!mux_ifname || mux_ifname[0] == '\0')
		mux_ifname = "eth3";
	if (!mux_devname || mux_devname[0] == '\0')
		mux_devname = "eth";
	pr_info("Used mux_ifname=%s mux_devname=%s\n", mux_ifname, mux_devname);
}
#else
static void nwa_pports_set_mux_name(void)
{
	/* Default pcie mux device */
	mux_ifname = NWA_REAL_NETDEV;
	mux_devname = NWA_REAL_NETDEV_DEV;
}
#endif /* NWA_LOCAL_NO_PCIE */

static ssize_t nwa_pports_status_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	return sprintf(buf, "%d\n", nwa_pports_status);
}

static ssize_t nwa_stats_clear(struct kobject *kobj, struct kobj_attribute *attr,
			 const char *buf, size_t len)
{
	int clear, i, ret;

	ret = sscanf(buf, "%d", &clear);
	if (ret < 0)
		return ret;

	if (!clear) {
		stats_cleared = 0;
		return len;
	}

	for (i = 0; i < npu_mailbox.dev.port_count; i++)
		memcpy(npu_mailbox.dev.port[i].stats_cleared, npu_mailbox.dev.port[i].stats,
		       sizeof(npu_mailbox.dev.port[i].stats));

	stats_cleared = 1;

	return len;
}

static struct kobj_attribute nwa_status_attribute = __ATTR(status, 0400, nwa_pports_status_show,
							   NULL);
static struct kobj_attribute nwa_stats_clear_attribute = __ATTR(stats_clear, 0200, NULL,
								nwa_stats_clear);

static struct attribute *pports_attrs[] = {
	&nwa_status_attribute.attr,
	&nwa_stats_clear_attribute.attr,
	NULL
};

static struct attribute_group pports_group = {
	.attrs = pports_attrs,
};

static int nwa_wait_reg32(struct nwa_mailbox *mailbox,
			  u32 reg, u32 val,
			  unsigned int wait)
{
	if (nwa_wait_timeout(nwa_reg_read32(mailbox, reg) == val, wait))
		return 0;

	return -EBUSY;
}

static void nwa_mbox_copy_to(u8 *dst, u8 *src, size_t len)
{
	u32 *dst32 = (u32 *)dst;
	u32 *src32 = (u32 *)src;
	int i;

	for (i = 0; i < NWA_NUM_DATA_CHUNCK(len); dst32++, src32++, i++)
		writel_relaxed(*src32, dst32);
}

static void nwa_mbox_copy_from(u8 *dst, u8 *src, size_t len)
{
	u32 *dst32 = (u32 *)dst;
	u32 *src32 = (u32 *)src;
	int i;

	for (i = 0; i < NWA_NUM_DATA_CHUNCK(len); dst32++, src32++, i++)
		*dst32 = readl_relaxed(src32);
}

static ssize_t nwa_pci_cmd_send(struct nwa_mailbox *mailbox,
				u8 *in_msg, size_t in_size,
				u8 *out_msg, size_t out_size)
{
	u32 ret_size = 0;
	int err = 0;

	if (NWA_PCI_ALIGN(in_size) > mailbox->cmd_mbox_len) {
		pr_err("cmd msg is too long (%zu), max(%zu)\n",
		       in_size, mailbox->cmd_mbox_len);
		return -EMSGSIZE;
	}

	/* wait for finish previous reply from FW */
	err = nwa_wait_reg32(mailbox, NWA_CMD_RCV_CTL_REG, 0, 300);
	if (err) {
		pr_err("finish reply from FW is timed out\n");
		return err;
	}

	nwa_reg_write32(mailbox, NWA_CMD_REQ_LEN_REG, in_size);
	nwa_mbox_copy_to(mailbox->cmd_mbox, in_msg, in_size);

	nwa_reg_write32(mailbox, NWA_CMD_REQ_CTL_REG, NWA_CMD_F_REQ_SENT);

	/* wait for reply from FW */
	err = nwa_wait_reg32(mailbox, NWA_CMD_RCV_CTL_REG, NWA_CMD_F_REPL_SENT,
			     30000);
	if (err) {
		pr_err("reply from FW is timed out\n");
		goto cmd_exit;
	}

	ret_size = nwa_reg_read32(mailbox, NWA_CMD_RCV_LEN_REG);
	if (!ret_size) {
		goto cmd_exit;
	} else if (ret_size > out_size) {
		pr_err("ret_size (%u) > out_len(%zu)\n", ret_size, out_size);
		err = -EMSGSIZE;
		goto cmd_exit;
	}

	nwa_mbox_copy_from(out_msg, mailbox->cmd_mbox + in_size, ret_size);

cmd_exit:
	nwa_reg_write32(mailbox, NWA_CMD_REQ_CTL_REG,
			NWA_CMD_F_REPL_RCVD);
	return ret_size;
}

static int nwa_pci_send_req_resp(struct nwa_mailbox *mailbox, u8 *in_msg,
			  size_t in_size, u8 *out_msg, size_t out_size,
			  size_t *out_data_size)
{
	ssize_t ret = 0;

	might_sleep();

	mutex_lock(&mailbox->cmd_mtx);

	ret = nwa_pci_cmd_send(mailbox, in_msg, in_size,
			       out_msg, out_size);
	if (ret < 0) {
		pr_err("cmd msg sent failed, err=%ld\n", ret);
		*out_data_size = 0;
	} else {
		*out_data_size = ret;
	}

	mutex_unlock(&mailbox->cmd_mtx);

	return ret < 0 ? ret : 0;
}

static int nwa_pci_send_req(struct nwa_mailbox *mailbox, u8 *in_msg, size_t in_size,
		     u8 *out_msg, size_t out_size)
{
	ssize_t ret = 0;

	might_sleep();

	mutex_lock(&mailbox->cmd_mtx);

	ret = nwa_pci_cmd_send(mailbox, in_msg, in_size,
			       out_msg, out_size);
	if (ret < 0)
		pr_err("cmd msg sent failed, err=%ld\n", ret);

	mutex_unlock(&mailbox->cmd_mtx);

	return ret < 0 ? ret : 0;
}

static int nwa_host_mailbox_register_client(struct nwa_mailbox *mailbox)
{
	u8 *base;
	int err;

	err = nwa_wait_reg32(mailbox, NWA_FW_READY_REG,
			     NWA_FW_READY_MAGIC, 100);
	if (err)
		return EPROBE_DEFER;

	err = nwa_wait_reg32(mailbox, NWA_CMD_BUF_OFFS_REG,
			     0x34, 100);
	if (err)
		return EPROBE_DEFER;

	base = mailbox->mem_addr;

	mailbox->cmd_mbox = base + nwa_reg_read32(mailbox,
						  NWA_CMD_BUF_OFFS_REG);
	mailbox->cmd_mbox_len = nwa_reg_read32(mailbox, NWA_CMD_BUF_LEN_REG);
	mutex_init(&mailbox->cmd_mtx);

	mailbox->evt_buf = base + nwa_reg_read32(mailbox, NWA_EVT_BUF_OFFS_REG);
	mailbox->evt_blen = nwa_reg_read32(mailbox, NWA_EVT_BUF_LEN_REG);
	mutex_init(&mailbox->evt_mtx);

	pr_info("Initialized cmd_mbox_len(%zu), evt_buf_len(%zu)\n",
		mailbox->cmd_mbox_len, mailbox->evt_blen);
	return 0;
}

static struct net_device *nwa_netdev_discovery(void)
{
	struct net_device *netdev;
	struct nwa_octnet_priv_t *priv;

	/* search by defined interface name */
	netdev = dev_get_by_name(&init_net, mux_ifname);
	if (netdev) {
		dev_put(netdev);
		goto out;
	}

	/* If fail -> search by defined device name */
	netdev = first_net_device(&init_net);
	while (netdev) {
		if (!strncmp(dev_name(&netdev->dev), mux_devname,
			     sizeof(mux_devname) - 1))
			goto out;
		priv = (struct nwa_octnet_priv_t *)netdev_priv(netdev);
		if (priv && !strncmp(priv->init_name, mux_devname,
				     sizeof(mux_devname) - 1))
			goto out;
		netdev = next_net_device(netdev);
	}

out:
	return netdev;
}

static int nwa_check_resp(struct nwa_msg_ret ret)
{
	int err = 0;

	if (ret.cmd.type != NWA_MSG_TYPE_ACK)
		err = -EBADE;
	else if (ret.status != NWA_MSG_ACK_OK)
		err = -EINVAL;
	return err;
}

static int nwa_get_pports_info(struct nwa_mailbox *mailbox)
{
	struct nwa_msg_init_ret *resp;
	struct nwa_msg_common_request req;
	size_t size;
	int err, i;

	resp = kzalloc(sizeof(*resp), GFP_KERNEL);

	req.cmd.type = NWA_MSG_TYPE_SWITCH_INIT;
	err = nwa_pci_send_req_resp(mailbox, (u8 *)&req, sizeof(req),
				    (u8 *)resp, sizeof(*resp), &size);
	if (err)
		return err;

	err = nwa_check_resp(resp->ret);
	if (err)
		goto out;

	if (!NWA_MB_COMPATIBLE(resp->mb_magic))
		pr_warn("nwa: HOST-TARGET MailBox versions are different\n");

	/* Check if Network Agent has ports */
	if (!resp->port_count || !size) {
		err = -EINVAL;
		goto out;
	}

	mailbox->dev.num_mux_interfaces = resp->num_mux_interfaces;

	mailbox->dev.port_count = resp->port_count;
	for (i = 0; i < resp->port_count; i++) {
		mailbox->dev.port[i].tag = resp->port[i].tag;
		mailbox->dev.port[i].flags = resp->port[i].flags;
		mailbox->dev.port[i].max_mtu = resp->port[i].max_mtu;
		mailbox->dev.port[i].max_mac_entries =
				resp->port[i].max_mac_entries;
		mailbox->dev.port[i].max_unicast_entries =
				resp->port[i].max_unicast_entries;
		mailbox->dev.port[i].max_multicast_entries =
				resp->port[i].max_multicast_entries;
		mailbox->dev.port[i].valid_features =
				resp->port[i].valid_features;
		mailbox->dev.port[i].config_features =
				resp->port[i].config_features;
	}

out:
	kfree(resp);
	return err;
}

static int nwa_get_ports_comb_port_info(void)
{
	struct nwa_msg_comb_ports_info_ret *resp;
	struct nwa_msg_comb_ports_info_cmd *req;
	size_t size = 0;
	int err, i;

	resp = kzalloc(sizeof(*resp), GFP_KERNEL);
	req = kzalloc(sizeof(*req), GFP_KERNEL);

	req->cmd.type = NWA_MSG_TYPE_ALL_COMB_PORT_INFO;
	req->port_count = npu_mailbox.dev.port_count;
	for (i = 0; i < npu_mailbox.dev.port_count; i++)
		req->port_info[i].port_id = npu_mailbox.dev.port[i].tag;

	err = nwa_pci_send_req_resp(&npu_mailbox, (u8 *)req, sizeof(*req),
				    (u8 *)resp, sizeof(*resp), &size);
	if (err)
		goto out;

	err = nwa_check_resp(resp->ret);
	if (err)
		goto out;

	for (i = 0; i < npu_mailbox.dev.port_count; i++) {
		req->port_info[i].port_id = npu_mailbox.dev.port[i].tag;
		npu_mailbox.dev.port[i].state = resp->port_info[i].state;
		memcpy(npu_mailbox.dev.port[i].stats, resp->port_info[i].stats,
		       sizeof(resp->port_info[i].stats));
	}

out:
	kfree(resp);
	kfree(req);
	return err;
}

static int nwa_pport_init(struct nwa_mailbox *mailbox)
{
	return nwa_get_pports_info(mailbox);
}

static int nwa_init(struct nwa_mailbox *mailbox)
{
	int err;

	err = nwa_host_mailbox_register_client(&npu_mailbox);
	if (err)
		return err;

	err = nwa_pport_init(&npu_mailbox);
	return err;
}

#ifdef MUX_LAG_SUPPORT
struct net_device *nwa_multi_netdev_discovery(int i)
{
	struct net_device *netdev;
	struct nwa_octnet_priv_t *priv;
	char name[16];

	sprintf(name, "%s%d", mux_devname, i);
	/* If fail -> search by defined device name */
	netdev = first_net_device(&init_net);
	while (netdev) {
		if (!strcmp(dev_name(&netdev->dev), name))
			goto out;
		priv = (struct nwa_octnet_priv_t *)netdev_priv(netdev);
		if (priv && !strncmp(priv->init_name, mux_devname,
				     sizeof(mux_devname))) /* with Numb, like ethN */
			goto out;
		netdev = next_net_device(netdev);
	}
	pr_info_once("nwa: waiting for net device %s\n", name);
out:
	return netdev;
}

static struct net_device *nwa_create_lag(void)
{
	struct net_device *netdev;
	int ret;

	ret = mux_lag_create(&init_net, NWA_LAG_NETDEV);
	if (ret) {
		pr_err("nwa: can't create mux lag error code %x\n", ret);
		return NULL;
	}

	netdev = dev_get_by_name(&init_net, NWA_LAG_NETDEV);
	dev_put(netdev);

	return netdev;
}
#endif

static void nwa_wq_create_pports(struct work_struct *work)
{
	struct delayed_work *delay = to_delayed_work(work);
	struct nwa_device *dev = container_of(delay, struct nwa_device,
						 registration_task);
	int err;

	if (!npu_mailbox.mem_addr) {
		err = nwa_facility_init();
		/* Wait for core facility initialization */
		if (err) {
			if (err == -EAGAIN)
				queue_delayed_work(dev->dev_wq, &dev->registration_task,
						   wq_delay);
			return;
		}
	}

	if (!npu_mailbox.cmd_mbox) {
		err = nwa_init(&npu_mailbox);
		/* Wait for target mailbox server Network Agen initialization */
		if (err == EPROBE_DEFER) {
			queue_delayed_work(dev->dev_wq, &dev->registration_task,
					   wq_delay);
			return;
		}
	}

#ifdef MUX_LAG_SUPPORT
	if (npu_mailbox.dev.num_mux_interfaces > 1) {
		static int muxs_count;

		/* create and discover lag only if it wasn't created before */
		if (!real_dev) {
			real_dev = nwa_create_lag();
			if (!real_dev) {
				pr_err("nwa: mux lag was not created\n");
				return;
			}
			pr_info_once("nwa: mux lag created\n");
		}

		/* add mux devices */
		while (muxs_count < npu_mailbox.dev.num_mux_interfaces) {
			struct net_device *netdev = nwa_multi_netdev_discovery(muxs_count);

			if (!netdev) {
				queue_delayed_work(dev->dev_wq, &dev->registration_task,
						   wq_delay);
				return;
			}
			if (mux_lag_enslave(real_dev, netdev)) {
				pr_err("nwa: could not enslave device %s%d\n",
					mux_devname, muxs_count);
				return;
			}
			++muxs_count;
		}
	} else
#endif
	{
		if (!real_dev) {
			real_dev = nwa_netdev_discovery();
			if (!real_dev) {
				pr_info_once("nwa: waiting for real device ...\n");
				queue_delayed_work(dev->dev_wq,
						   &dev->registration_task,
						   wq_delay);
				return;
			}
			pr_info_once("nwa: found real device\n");
		}
	}

	nwa_create_pports(dev);

	queue_delayed_work(npu_mailbox.dev.dev_wq, &npu_mailbox.dev.pors_info_task,
			   wq_delay);
}

static void nwa_wq_pors_info(struct work_struct *work)
{
	struct delayed_work *delay = to_delayed_work(work);
	struct nwa_device *dev = container_of(delay, struct nwa_device,
					      pors_info_task);

	nwa_get_ports_comb_port_info();

	queue_delayed_work(dev->dev_wq, &dev->pors_info_task,
			   wq_delay);
}

static int nwa_send_req_resp_common(struct nwa_msg_port_attr_cmd *req,
				    struct nwa_msg_port_attr_ret *resp,
				    u32 type)
{
	size_t msg_size = 0;
	int err;

	req->cmd.type = type;

	err = nwa_pci_send_req_resp(&npu_mailbox, (u8 *)req,
				    sizeof(struct nwa_msg_port_attr_cmd),
				    (u8 *)resp,
				    sizeof(struct nwa_msg_port_attr_ret),
				    &msg_size);
	if (!err)
		err = nwa_check_resp(resp->ret);
	if (err)
		return err;

	if (!msg_size)
		err = -EINVAL;

	return err;
}

static int nwa_send_req_common(struct nwa_msg_port_attr_cmd *req,
			       struct nwa_msg_common_response *resp, u32 type)
{
	int err;

	req->cmd.type = type;

	err = nwa_pci_send_req(&npu_mailbox, (u8 *)req,
			       sizeof(struct nwa_msg_port_attr_cmd), (u8 *)resp,
			       sizeof(struct nwa_msg_port_attr_ret));
	if (!err)
		err = nwa_check_resp(resp->ret);

	return err;
}

static int nwa_port_state_set(u16 port_id, int state)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_STATE,
		.port = port_id,
		.param = {.state = state ? 1 : 0}
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_state_get(u16 port_id, bool *state)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_STATE,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*state = resp.param.state;

	return err;
}

static int nwa_port_cached_state_get(u16 port_id, bool *state)
{
	int i;

	for (i = 0; i < npu_mailbox.dev.port_count; i++) {
		if (npu_mailbox.dev.port[i].tag == port_id) {
			*state = npu_mailbox.dev.port[i].state;
			return 0;
		}
	}

	return -1;
}

static int nwa_int_port_state_get(u16 port_id, bool *state)
{
	/* Always off to prevent from xmit on internal ports */
	*state = 0;

	return 0;
}

static int nwa_port_mtu_set(u16 port_id, u32 mtu)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_MTU,
		.port = port_id,
		.param = {.mtu = mtu}
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_max_mtu_get(u16 port_id)
{
	int i;

	for (i = 0; i < npu_mailbox.dev.port_count; i++)
		if (npu_mailbox.dev.port[i].tag == port_id)
			return npu_mailbox.dev.port[i].max_mtu;

	return -1;
}

static int nwa_port_mac_set(u16 port_id, char *mac)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_MAC,
		.port = port_id,
	};
	struct nwa_msg_common_response resp;

	memcpy(&req.param.mac_addr, mac, sizeof(req.param.mac_addr));

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_max_mac_filter_get(u16 port_id, u16 *mac, u16 *unicast,
							u16 *multicast)
{
	int i;

	for (i = 0; i < npu_mailbox.dev.port_count; i++)
		if (npu_mailbox.dev.port[i].tag == port_id) {
			*mac = npu_mailbox.dev.port[i].max_mac_entries;
			*unicast = npu_mailbox.dev.port[i].max_unicast_entries;
			*multicast =
				npu_mailbox.dev.port[i].max_multicast_entries;
			return 0;
		}

	return -1;
}

static int nwa_port_mc_filter_add(u16 port_id, char *mac)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_MC_ADD,
		.port = port_id,
	};
	struct nwa_msg_common_response resp;

	memcpy(&req.param.mac_addr, mac, sizeof(req.param.mac_addr));

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_mc_filter_delete(u16 port_id, char *mac)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_MC_DELETE,
		.port = port_id,
	};
	struct nwa_msg_common_response resp;

	memcpy(&req.param.mac_addr, mac, sizeof(req.param.mac_addr));

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_mc_filter_flush(u16 port_id)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_MC_FLUSH,
		.port = port_id,
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_uc_filter_add(u16 port_id, char *mac)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_UC_ADD,
		.port = port_id,
	};
	struct nwa_msg_common_response resp;

	memcpy(&req.param.mac_addr, mac, sizeof(req.param.mac_addr));

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_uc_filter_delete(u16 port_id, char *mac)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_UC_DELETE,
		.port = port_id,
	};
	struct nwa_msg_common_response resp;

	memcpy(&req.param.mac_addr, mac, sizeof(req.param.mac_addr));

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_uc_filter_flush(u16 port_id)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_UC_FLUSH,
		.port = port_id,
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_mac_get(u16 port_id, char *mac)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_MAC,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	memcpy(mac, &resp.param.mac_addr, sizeof(req.param.mac_addr));

	return err;
}

static void nwa_port_get_ethtool_cleared_stats(u16 port_id, u64 *port_stats)
{
	struct nwa_dev_port *port = NULL;
	int i;

	for (i = 0; i < npu_mailbox.dev.port_count; i++)
		if (npu_mailbox.dev.port[i].tag == port_id)
			port = &npu_mailbox.dev.port[i];

	if (!port) {
		pr_err("port_id=%d Not found\n", port_id);
		return;
	}

	for (i = 0; i < NWA_PORT_CNT_MAX; i++)
		port_stats[i] = port->stats[i] - port->stats_cleared[i];
}

static int nwa_port_get_ethtool_stats(u16 port_id, u64 *port_stats, size_t size)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_STATS,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	if (stats_cleared) {
		nwa_port_get_ethtool_cleared_stats(port_id, port_stats);
		return 0;
	}

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	memcpy(port_stats, resp.param.stats, size);

	return err;
}

static int nwa_port_get_ethtool_cached_stats(u16 port_id, u64 *port_stats, size_t size)
{
	int i;

	if (stats_cleared) {
		nwa_port_get_ethtool_cleared_stats(port_id, port_stats);
		return 0;
	}

	for (i = 0; i < npu_mailbox.dev.port_count; i++)
		if (npu_mailbox.dev.port[i].tag == port_id) {
			memcpy(port_stats, npu_mailbox.dev.port[i].stats, size);
			return 0;
		}

	return -1;
}

static int nwa_port_link_modes_get_supported(u16 port_id, u64 *supported)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_SUPP_LINK_MODES,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*supported = resp.param.link_mode;

	return err;
}

static int nwa_lag_port_link_modes_get_supported(u16 port_id, u64 *supported)
{
	*supported = 0;
	return 0;
}

static int nwa_port_link_ksettings_set(u16 port_id, u8 autoneg, u32 speed, u8 duplex)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_KSETTINGS,
		.port = port_id,
	};
	struct nwa_msg_common_response resp;

	req.param.ksettings.autoneg = autoneg;
	req.param.ksettings.speed = speed;
	req.param.ksettings.duplex = duplex;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_link_ksettings_get(u16 port_id, u8 *autoneg, u32 *speed, u8 *duplex)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_KSETTINGS,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*autoneg = resp.param.ksettings.autoneg;
	*speed = resp.param.ksettings.speed;
	*duplex = resp.param.ksettings.duplex;

	return err;
}

static int nwa_port_link_speed_set(u16 port_id, u32 speed)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_SPEED,
		.port = port_id,
		.param = {.speed = speed}
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_link_speed_get(u16 port_id, u32 *speed)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_SPEED,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*speed = resp.param.speed;

	return err;
}

static int nwa_port_link_duplex_set(u16 port_id, u8 duplex)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_DUPLEX,
		.port = port_id,
		.param = {.duplex = duplex}
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_link_duplex_get(u16 port_id, u8 *duplex)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_DUPLEX,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*duplex = resp.param.duplex;

	return err;
}

static int nwa_port_link_autoneg_set(u16 port_id, u8 autoneg)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_AUTONEG,
		.port = port_id,
		.param = {.autoneg = autoneg ? 1 : 0}
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_link_autoneg_get(u16 port_id, u8 *autoneg)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_AUTONEG,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*autoneg = resp.param.autoneg;

	return err;
}

static int nwa_port_promisc_set(u16 port_id, u8 promisc)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_PROMISC,
		.port = port_id,
		.param = {.promisc = promisc ? 1 : 0}
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_allmulti_set(u16 port_id, u8 allmulti)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_ALLMULTI,
		.port = port_id,
		.param = {.allmulti = allmulti ? 1 : 0}
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_set_features(u16 port_id, u32 features)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_FEATURES,
		.port = port_id,
		.param = {.features = features}
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_get_features(u16 port_id, struct pport_hw_features *pport_feat)
{
	int i;

	for (i = 0; i < npu_mailbox.dev.port_count; i++) {
		if (npu_mailbox.dev.port[i].tag == port_id) {
			pport_feat->valid_features = npu_mailbox.dev.port[i].valid_features;
			pport_feat->config_features = npu_mailbox.dev.port[i].config_features;
			return 0;
		}
	}

	return -1;
}

static int nwa_port_get_pauseparam(u16 port_id, u32 *autoneg, u32 *rx_pause,
			      u32 *tx_pause)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_PAUSE,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*autoneg = resp.param.pause.autoneg;
	*rx_pause = resp.param.pause.rx_pause;
	*tx_pause = resp.param.pause.tx_pause;

	return err;
}

static int nwa_port_set_pauseparam(u16 port_id, u32 *autoneg, u32 *rx_pause,
			      u32 *tx_pause)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_PAUSE,
		.port = port_id,
	};
	struct nwa_msg_common_response resp;
	int err;

	req.param.pause.autoneg = *autoneg;
	req.param.pause.rx_pause = *rx_pause;
	req.param.pause.tx_pause = *tx_pause;

	err = nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
	if (err)
		return err;

	return nwa_port_get_pauseparam(port_id, autoneg, rx_pause, tx_pause);
}

static int nwa_port_get_fecparam(u16 port_id, u32 *active_fec, u32 *fec)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_FEC,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	/* convert ethtool fec value to nwa enum value */
	switch (resp.param.fec_algo & NWA_FEC_MASK) {
	case FEC_NONE:
		*fec = ETHTOOL_FEC_OFF;
		break;
	case FEC_RS:
		*fec = ETHTOOL_FEC_RS;
		break;
	case FEC_FC:
		*fec = ETHTOOL_FEC_BASER;
		break;
	case FEC_AUTO:
		*fec = ETHTOOL_FEC_AUTO;
		break;
	default:
		return -EINVAL;
	}

	*active_fec = *fec;
	if (!(resp.param.fec_algo & NWA_FEC_ACTIVE_BIT))
		return 0; /* "active" is not filled but equal to configured */

	switch (NWA_FEC_ACTIVE_GET(resp.param.fec_algo)) {
	case FEC_NONE:
		*active_fec = ETHTOOL_FEC_OFF;
		break;
	case FEC_RS:
		*active_fec = ETHTOOL_FEC_RS;
		break;
	case FEC_FC:
		*active_fec = ETHTOOL_FEC_BASER;
		break;
	case FEC_AUTO:
		*active_fec = ETHTOOL_FEC_AUTO;
		break;
	default:
		break;
	}
	return 0;
}

static int nwa_port_set_fecparam(u16 port_id, u32 *active_fec, u32 *fec)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_FEC,
		.port = port_id,
	};
	struct nwa_msg_common_response resp;

	/* convert ethtool fec value to nwa enum value */
	switch (*fec) {
	case ETHTOOL_FEC_OFF:
		req.param.fec_algo = FEC_NONE;
		break;
	case ETHTOOL_FEC_RS:
		req.param.fec_algo = FEC_RS;
		break;
	case ETHTOOL_FEC_BASER:
		req.param.fec_algo = FEC_FC;
		break;
	case ETHTOOL_FEC_AUTO:
		req.param.fec_algo = FEC_AUTO;
		break;
	default:
		return -EINVAL;
	}

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);

}

static int nwa_port_link_type_get(u16 port_id, u8 *port_type)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_TYPE,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*port_type = resp.param.port_type;

	return err;
}

static int nwa_lag_port_link_type_get(u16 port_id, u8 *port_type)
{
	*port_type = 0;
	return 0;
}

static int nwa_port_link_advertising_set(u16 port_id, u64 advertising)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_ADV,
		.port = port_id,
		.param = {.link_mode = advertising}
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_link_advertising_get(u16 port_id, u64 *advertising)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_ADV,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*advertising = resp.param.link_mode;

	return err;
}

static int nwa_lag_port_link_advertising_get(u16 port_id, u64 *advertising)
{
	*advertising = 0;
	return 0;
}

static int nwa_port_link_lp_advertising_get(u16 port_id, u64 *lp_advertising)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_LP_ADV,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*lp_advertising = resp.param.link_mode;

	return err;
}

static int nwa_lag_port_link_lp_advertising_get(u16 port_id,
						u64 *lp_advertising)
{
	*lp_advertising = 0;
	return 0;
}

static int nwa_port_eth_tp_mdix_set(u16 port_id, u8 eth_tp_mdix_ctrl)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_MDIX,
		.port = port_id,
		.param = {.eth_tp_mdix_ctrl = eth_tp_mdix_ctrl}
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_eth_tp_mdix_get(u16 port_id, u8 *eth_tp_mdix_ctrl)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_MDIX,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*eth_tp_mdix_ctrl = resp.param.eth_tp_mdix_ctrl;

	return err;
}

static int nwa_port_set_phys_id(u16 port_id, u8 state)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_PHY_ID,
		.port = port_id,
		.param = {.state = state}
	};
	struct nwa_msg_common_response resp;

	return nwa_send_req_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_SET);
}

static int nwa_port_get_module_info(u16 port_id, u32 *type, u32 *len)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_MODULE_INFO,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	*type = resp.param.sff.type;
	*len = resp.param.sff.len;

	return err;
}

static int nwa_port_get_module_eeprom(u16 port_id, u8 *data, int len)
{
	struct nwa_msg_port_attr_cmd req = {
		.attr = NWA_MSG_PORT_ATTR_MODULE_EEPROM,
		.port = port_id,
	};
	struct nwa_msg_port_attr_ret resp;
	int err;

	err = nwa_send_req_resp_common(&req, &resp, NWA_MSG_TYPE_PORT_ATTR_GET);
	if (err)
		return err;

	memcpy(data, resp.param.eeprom, len);

	return err;
}

static const struct pport_hw_ops nwa_pport_ext_port_ops = {
	.state_set = nwa_port_state_set,
	.state_get = nwa_port_state_get,
	.cached_state_get = nwa_port_cached_state_get,
	.mtu_set = nwa_port_mtu_set,
	.max_mtu_get = nwa_port_max_mtu_get,
	.mac_set = nwa_port_mac_set,
	.mac_get = nwa_port_mac_get,
	.max_mac_filter_get = nwa_port_max_mac_filter_get,
	.mc_filter_add = nwa_port_mc_filter_add,
	.mc_filter_delete = nwa_port_mc_filter_delete,
	.mc_filter_flush = nwa_port_mc_filter_flush,
	.uc_filter_add = nwa_port_uc_filter_add,
	.uc_filter_delete = nwa_port_uc_filter_delete,
	.uc_filter_flush = nwa_port_uc_filter_flush,
	.promisc_set = nwa_port_promisc_set,
	.allmulti_set = nwa_port_allmulti_set,
	.set_features = nwa_port_set_features,
	.get_features = nwa_port_get_features,
	.set_pauseparam = nwa_port_set_pauseparam,
	.get_pauseparam = nwa_port_get_pauseparam,
	.set_fecparam = nwa_port_set_fecparam,
	.get_fecparam = nwa_port_get_fecparam,
	.get_ethtool_stats = nwa_port_get_ethtool_stats,
	.get_ethtool_cached_stats = nwa_port_get_ethtool_cached_stats,
	.link_modes_get_supported = nwa_port_link_modes_get_supported,
	.link_ksettings_get = nwa_port_link_ksettings_get,
	.link_ksettings_set = nwa_port_link_ksettings_set,
	.link_speed_set = nwa_port_link_speed_set,
	.link_speed_get = nwa_port_link_speed_get,
	.link_duplex_set = nwa_port_link_duplex_set,
	.link_duplex_get = nwa_port_link_duplex_get,
	.link_autoneg_set = nwa_port_link_autoneg_set,
	.link_autoneg_get = nwa_port_link_autoneg_get,
	.link_type_get = nwa_port_link_type_get,
	.link_advertising_set = nwa_port_link_advertising_set,
	.link_advertising_get = nwa_port_link_advertising_get,
	.link_lp_advertising_get = nwa_port_link_lp_advertising_get,
	.eth_tp_mdix_set = nwa_port_eth_tp_mdix_set,
	.eth_tp_mdix_get = nwa_port_eth_tp_mdix_get,
	.set_phys_id = nwa_port_set_phys_id,
	.get_module_info = nwa_port_get_module_info,
	.get_module_eeprom = nwa_port_get_module_eeprom,
};

static const struct pport_hw_ops nwa_pport_int_port_ops = {
	.state_get = nwa_int_port_state_get,
	.cached_state_get = nwa_int_port_state_get,
	.mac_get = nwa_port_mac_get,
	.max_mtu_get = nwa_port_max_mtu_get,
	.set_pauseparam = nwa_port_set_pauseparam,
	.get_pauseparam = nwa_port_get_pauseparam,
	.get_ethtool_stats = nwa_port_get_ethtool_stats,
	.get_ethtool_cached_stats = nwa_port_get_ethtool_cached_stats,
	.link_modes_get_supported = nwa_port_link_modes_get_supported,
	.link_ksettings_get = nwa_port_link_ksettings_get,
	.link_speed_get = nwa_port_link_speed_get,
	.link_duplex_get = nwa_port_link_duplex_get,
	.link_autoneg_get = nwa_port_link_autoneg_get,
	.link_type_get = nwa_port_link_type_get,
	.link_advertising_get = nwa_port_link_advertising_get,
	.link_lp_advertising_get = nwa_port_link_lp_advertising_get,
};

static const struct pport_hw_ops nwa_pport_lag_port_ops = {
	.state_get = nwa_int_port_state_get,
	.cached_state_get = nwa_int_port_state_get,
	.max_mtu_get = nwa_port_max_mtu_get,
	.get_ethtool_stats = nwa_port_get_ethtool_stats,
	.get_ethtool_cached_stats = nwa_port_get_ethtool_cached_stats,
	.link_modes_get_supported = nwa_lag_port_link_modes_get_supported,
	.link_type_get = nwa_lag_port_link_type_get,
	.link_advertising_get = nwa_lag_port_link_advertising_get,
	.link_lp_advertising_get = nwa_lag_port_link_lp_advertising_get,
};

static int nwa_create_pports(struct nwa_device *dev)
{
	int i, ret = -EINVAL;

	for (i = 0; i < dev->port_count; i++) {
		rtnl_lock();
		ret = register_pport_device(real_dev, dev->port[i].tag);
		if (ret) {
			pr_err("Fail register pport %x\n", dev->port[i].tag);
			rtnl_unlock();
			break;
		}
		if (dev->port[i].flags & NWA_LAG_PORT_FLAG)
			ret = register_pport_hw_ops(real_dev, dev->port[i].tag,
						    &nwa_pport_lag_port_ops);
		else if (dev->port[i].flags & NWA_MNG_PORT_FLAG)
			ret = register_pport_hw_ops(real_dev, dev->port[i].tag,
						    &nwa_pport_ext_port_ops);
		else
			ret = register_pport_hw_ops(real_dev, dev->port[i].tag,
						    &nwa_pport_int_port_ops);
		rtnl_unlock();
		if (ret) {
			pr_err("Fail register internal pport %x ops\n",
			       dev->port[i].tag);
			break;
		}
	}

	if (ret)
		nwa_pports_status = NWA_PPORT_CREATION_FAIL;
	else
		nwa_pports_status = NWA_PPORT_CREATION_PASS;

	return ret;
}

static void nwa_delete_pports(struct nwa_device *dev)
{
	int i;
	struct net_device *pport_dev;

	if (!dev || !real_dev)
		return;

	for (i = 0; i < dev->port_count; i++) {
		rtnl_lock();
		pport_dev = pport_find_dev(real_dev, dev->port[i].tag);
		if (pport_dev)
			unregister_pport_device(pport_dev);
		rtnl_unlock();
	}
}

#ifdef NWA_LOCAL_NO_PCIE
static int nwa_facility_init(void)
{
	int ret = 0;

	if (!pcie_mailbox_addr) {
		pcie_mailbox_addr = kzalloc(NWA_PCIE_MAILBOX_SZ, GFP_KERNEL);
		if (!pcie_mailbox_addr)
			ret = -ENOMEM;
		pcie_mailbox_addr = PTR_ALIGN(pcie_mailbox_addr, 5);
	}
	npu_mailbox.mem_addr = pcie_mailbox_addr;
	npu_mailbox.mem_len = NWA_PCIE_MAILBOX_SZ;
	npu_mailbox.ldr_regs = npu_mailbox.mem_addr;
	npu_mailbox.hw_regs = npu_mailbox.mem_addr;
	npu_mailbox.cmd_mbox = NULL;

	if (ret)
		pr_err("HOST fake-pcie mailbox failed\n");
	else
		pr_info("NWA-HOST fake pcie mailbox initialized %p\n", pcie_mailbox_addr);
	return ret;
}

#else
static int nwa_facility_init(void)
{
	int ret;
	mv_bar_map_t bar_map;

	ret = mv_get_facility_handle("nwa");
	if (ret < 0) {
		if (ret == -EAGAIN)
			pr_info_once("nwa: waiting for facility config availability\n");
		else
			pr_info("nwa facility not supported; reason=%d\n", ret);
		return ret;
	}
	npu_mailbox.facility_hndl = ret;

	ret = mv_get_bar_mem_map(npu_mailbox.facility_hndl, &bar_map);
	if (ret) {
		pr_err("nwa bar_mem_map failed, reason=%d\n", ret);
		return ret;
	}

	if (!bar_map.addr.host_addr) {
		pr_err("nwa bar_map.addr.host_addr wasn't set\n");
		return -ENOMEM;
	}

	pr_info("nwa facility initialized\n");
	npu_mailbox.mem_addr = bar_map.addr.host_addr;
	npu_mailbox.mem_len = bar_map.memsize;
	npu_mailbox.ldr_regs = npu_mailbox.mem_addr;
	npu_mailbox.hw_regs = npu_mailbox.mem_addr;
	npu_mailbox.cmd_mbox = NULL;

	return 0;
}
#endif /* NWA_LOCAL_NO_PCIE */

static int __init nwa_host_module_init(void)
{
	int err;

	pr_info("Loading Marvell Network Agent Driver\n");

	nwa_pports_set_mux_name();

	npu_mailbox.mem_addr = 0;
	npu_mailbox.dev.dev_wq = create_singlethread_workqueue("mv_nwa");
	if (!npu_mailbox.dev.dev_wq)
		return -ENOMEM;

	npu_mailbox.dev.port = kcalloc(NWA_MAX_NUM_PORTS,
				       sizeof(struct nwa_dev_port),
				       GFP_KERNEL);
	if (!npu_mailbox.dev.port)
		return -ENOMEM;

	INIT_DELAYED_WORK(&npu_mailbox.dev.registration_task, nwa_wq_create_pports);
	INIT_DELAYED_WORK(&npu_mailbox.dev.pors_info_task, nwa_wq_pors_info);

	queue_delayed_work(npu_mailbox.dev.dev_wq, &npu_mailbox.dev.registration_task,
			   wq_delay);

	nwa_kobject = kobject_create_and_add("nwa_pports",
					     kernel_kobj);
	if (!nwa_kobject)
		return -ENOMEM;

	err = sysfs_create_group(nwa_kobject, &pports_group);
	if (err)
		pr_err("failed to create the nwa_ports group in /sys/kernel/nwa_pports\n");

	return err;
}

static void __exit nwa_host_module_exit(void)
{
	kobject_put(nwa_kobject);
	nwa_delete_pports(&npu_mailbox.dev);
#ifdef MUX_LAG_SUPPORT
	if (npu_mailbox.dev.num_mux_interfaces > 1) {
		struct net_device *dev;
		int i;

		for (i = 0; i < npu_mailbox.dev.num_mux_interfaces; ++i) {
			dev = nwa_multi_netdev_discovery(i);
			if (dev) {
				if (mux_lag_release(real_dev, dev))
					pr_err("nwa: can't release device %s%d\n",
					       mux_devname, i);
			} else {
				pr_err("nwa: can't find device %s%d\n",
				       mux_devname, i);
			}
		}
		if (mux_lag_destroy(real_dev))
			pr_err("nwa: can't destroy mux_lag\n");
	}
#endif
	cancel_delayed_work_sync(&npu_mailbox.dev.registration_task);
	cancel_delayed_work_sync(&npu_mailbox.dev.pors_info_task);
	flush_workqueue(npu_mailbox.dev.dev_wq);
	destroy_workqueue(npu_mailbox.dev.dev_wq);
	kfree(npu_mailbox.dev.port);
	pr_info("Unloading Marvell Network Agent Driver\n");
}

#if defined NWA_LOCAL_NO_PCIE
/* Fake-host running locally on target as part of NWA-TARGET-module */
#else
/* HOST-PCIE-TARGET architecture with separated modules */
module_init(nwa_host_module_init);
module_exit(nwa_host_module_exit);

MODULE_AUTHOR("MARVELL");
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Marvell Network Agent");
#endif
