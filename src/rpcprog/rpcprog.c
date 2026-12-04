// SPDX-License-Identifier: GPL-2.0-only
/*
 * rpcprog - Stage 2 helper: open the NPU RPC control channel and program
 * the logical-interface (LIF) and port-tag tables on the coprocessor.
 *
 * Protocol follows docs/npuep/rpc.md of the npuforge os-xgs-npu tree:
 *  - rpc facility at BAR2 facilities window + 0x2000
 *  - config quadword written as one 64-bit store, zero first, then
 *    magic 0xD7D3AB00 | revision 0x015f | 1 active high ring
 *  - the high ring MUST be declared (empty) or the target livelocks
 *  - doorbell 0 of the ctrl facility (BAR4 offset/data from ctrl_map)
 *  - commands on the low ring, DMA buffer in host memory
 */
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/dma-mapping.h>
#include <linux/delay.h>
#include <linux/netdevice.h>
#include <linux/io.h>
#include <linux/byteorder/generic.h>
#include <linux/workqueue.h>

#define FACIL_OFF	0xEFC000	/* facilities window offset in BAR2 */
#define FACIL_LEN	0x103000
#define RPC_OFF		0x2000		/* rpc facility within the window */
#define RPC_STATE_SIZE	232
#define RING_LO		0x48
#define RING_HI		0x68
#define DESC_LO_OFF	0x1000
#define DESC_HI_OFF	0x2000
#define DESC_COUNT	32
#define CFG_QUAD	0x0001015FD7D3AB00ULL
#define CMD_BUFSZ	4096

#define CTRL_DBELL_CNT	0x08
#define CTRL_DBELL_MSG	0x10
#define CTRL_DBELL_SIZE	16

#define RPC_CMD_PLATFORM_READ	36	/* vendor version 21 numbering */
#define RPC_CMD_LIF_ADD_UPDATE	3
#define RPC_CMD_PPORT_UPDATE	5
#define RPC_CMD_LO_LIF_READ	37

#define LIF_FLAGS_WANT	0x0009		/* fwd_mode L2 | offload_disabled */
#define LIF_CREATE_MASK	0x00FF
#define LIF_MTU		9000

static struct pci_dev *pdev;
static void __iomem *facil;
static void __iomem *bar4;
static resource_size_t bar4_len;
static void *cmdbuf;
static dma_addr_t cmd_dma;
static u64 posted;
static u32 dbell_addr;
static u32 dbell_data;

static void __iomem *rpcw(void)
{
	return facil + RPC_OFF;
}

static void ring_dbell(void)
{
	writel(dbell_data, bar4 + dbell_addr);
}

static int wait_reconfig(void)
{
	int i;

	for (i = 0; i < 500; i++) {
		if (readb(rpcw() + 7) != 0)
			return 0;
		msleep(10);
		if (i % 50 == 49)
			ring_dbell();
	}
	return -ETIMEDOUT;
}

static int rpc_open(void)
{
	int i, ret;

	for (i = 0; i < RPC_STATE_SIZE; i += 4)
		writel(0, rpcw() + i);
	for (i = 0; i < DESC_COUNT * 16; i += 4) {
		writel(0, rpcw() + DESC_LO_OFF + i);
		writel(0, rpcw() + DESC_HI_OFF + i);
	}
	/* low ring: desc area 0x1000, 32 entries, cfg ring0/fac3/dbell0 */
	writeq(0, rpcw() + RING_LO + 0x00);
	writeq(0, rpcw() + RING_LO + 0x08);
	writel(DESC_LO_OFF, rpcw() + RING_LO + 0x10);
	writel(DESC_LO_OFF, rpcw() + RING_LO + 0x14);
	writel(DESC_COUNT, rpcw() + RING_LO + 0x18);
	writel(0x00000300, rpcw() + RING_LO + 0x1c);
	/* high ring 0: declared empty, shared doorbell - must exist */
	writeq(0, rpcw() + RING_HI + 0x00);
	writeq(0, rpcw() + RING_HI + 0x08);
	writel(DESC_HI_OFF, rpcw() + RING_HI + 0x10);
	writel(DESC_HI_OFF, rpcw() + RING_HI + 0x14);
	writel(DESC_COUNT, rpcw() + RING_HI + 0x18);
	writel(0x01000301, rpcw() + RING_HI + 0x1c);
	wmb();

	writeq(0, rpcw());
	wmb();
	ring_dbell();
	ret = wait_reconfig();
	if (ret) {
		pr_err("rpcprog: empty config not acked (state %08x)\n",
		       readl(rpcw() + 4));
		return ret;
	}
	pr_info("rpcprog: empty config acked\n");

	writeq(CFG_QUAD, rpcw());
	wmb();
	ring_dbell();
	ret = wait_reconfig();
	if (ret) {
		pr_err("rpcprog: config not acked (state %08x)\n",
		       readl(rpcw() + 4));
		return ret;
	}
	pr_info("rpcprog: channel open, revision 0x015f, 1 high ring\n");
	return 0;
}

static int rpc_send(u8 cmd, const void *payload, int plen,
		    void *resp, int rlen, u16 *rcout)
{
	u8 *b = cmdbuf;
	u64 want = posted + 1;
	u32 slot = (u32)((want - 1) & (DESC_COUNT - 1));
	void __iomem *desc = rpcw() + DESC_LO_OFF + slot * 16;
	int i;

	memset(b, 0, CMD_BUFSZ);
	*(u16 *)(b + 0) = cpu_to_le16(CMD_BUFSZ / 2);
	b[3] = cmd;
	if (plen > 0)
		memcpy(b + 8, payload, plen);
	wmb();

	writeq(cmd_dma, desc + 0);
	writel((u32)plen | (2u << 16), desc + 8);	/* NO_AGG_DMA, answer wanted */
	writel(0, desc + 12);
	wmb();
	writeq(want, rpcw() + RING_LO + 0x00);
	wmb();
	ring_dbell();

	for (i = 0; i < 2000; i++) {
		if (readq(rpcw() + RING_LO + 0x08) >= want)
			break;
		msleep(1);
	}
	if (i >= 2000) {
		pr_err("rpcprog: cmd %u unanswered (posted %llu, done %llu) - stopping\n",
		       cmd, want, readq(rpcw() + RING_LO + 0x08));
		return -ETIMEDOUT;
	}
	posted = want;
	rmb();
	if (b[2] == 0) {
		pr_err("rpcprog: cmd %u completed without an answer\n", cmd);
		return -EIO;
	}
	if (rcout)
		*rcout = le16_to_cpup((__le16 *)b);
	if (resp && rlen > 0) {
		int rpl = le16_to_cpup((__le16 *)(b + 6));

		if (rpl > rlen)
			rpl = rlen;
		memcpy(resp, b + 8, rpl);
		return rpl;
	}
	return 0;
}

struct port_ent {
	const char *netdev;
	u8 iface;
	u16 tag;
	const char *label;
};

/* label/tag/iface from the npuforge XGS 136 rear-port table;
 * netdev names from the SWITCH_INIT tag table on this unit */
static const struct port_ent ports[] = {
	{ "pport_l0s0p1",	0,	0x8100,	"Port1" },
	{ "pport_l0s0p2",	1,	0x8200,	"Port2" },
	{ "pport_l0s0p3",	2,	0x8300,	"Port3" },
	{ "pport_l0s0p4",	3,	0x8400,	"Port4" },
	{ "pport_l0s0p5",	4,	0x8500,	"Port5" },
	{ "pport_l0s0p6",	5,	0x8600,	"Port6" },
	{ "pport_l0s0p7",	6,	0x8700,	"Port7" },
	{ "pport_l0s0p8",	7,	0x8800,	"Port8" },
	{ "pport_l0s0p10",	8,	0x8a00,	"PortF2" },
	{ "pport_l0s0p9",	9,	0x8900,	"PortF1" },
	{ "pport_l1",		10,	0x0001,	"Port9" },
	{ "pport_l2",		11,	0x0002,	"Port12" },
	{ "pport_l3",		12,	0x0003,	"Port10" },
	{ "pport_l4",		13,	0x0004,	"Port11" },
};

static int lif_read(u8 iface, u8 *entry, u16 *rcout)
{
	u8 req[12];

	memset(req, 0, sizeof(req));
	*(u32 *)(req + 0) = cpu_to_le32((u32)iface << 12);
	*(u16 *)(req + 4) = cpu_to_le16(1);
	return rpc_send(RPC_CMD_LO_LIF_READ, req, sizeof(req),
			entry, 12, rcout);
}

static int program_port(const struct port_ent *p)
{
	struct net_device *dev;
	u8 mac[ETH_ALEN];
	u8 entry[12];
	u16 rc = 0xffff;
	int n, verified = 0, created = 0;

	dev = dev_get_by_name(&init_net, p->netdev);
	if (!dev) {
		pr_err("rpcprog: %s (%s): netdev not found\n", p->label, p->netdev);
		return -ENODEV;
	}
	memcpy(mac, dev->dev_addr, ETH_ALEN);
	dev_put(dev);

	n = lif_read(p->iface, entry, &rc);
	if (n >= 12 && rc == 0 && !memcmp(entry, mac, ETH_ALEN) &&
	    le16_to_cpup((__le16 *)(entry + 8)) == LIF_FLAGS_WANT) {
		verified = 1;
	} else {
		u8 pl[18];

		memset(pl, 0, sizeof(pl));
		*(u32 *)(pl + 0) = cpu_to_le32((u32)p->iface << 12);
		memcpy(pl + 4, mac, ETH_ALEN);
		*(u16 *)(pl + 10) = cpu_to_le16(LIF_MTU);
		*(u16 *)(pl + 12) = cpu_to_le16(LIF_FLAGS_WANT);
		*(u16 *)(pl + 16) = cpu_to_le16(LIF_CREATE_MASK);
		rc = 0xffff;
		n = rpc_send(RPC_CMD_LIF_ADD_UPDATE, pl, sizeof(pl),
			     NULL, 0, &rc);
		if (n < 0)
			return n;
		created = 1;
		pr_info("rpcprog: %s iface %u LIF create rc=%u\n",
			p->label, p->iface, rc);
	}

	{
		u8 pl[4];
		u16 brc = 0xffff;

		pl[0] = p->iface;
		pl[1] = 0;
		*(u16 *)(pl + 2) = cpu_to_le16(p->tag);
		n = rpc_send(RPC_CMD_PPORT_UPDATE, pl, sizeof(pl),
			     NULL, 0, &brc);
		if (n < 0)
			return n;
		pr_info("rpcprog: %s iface %u tag 0x%04x bind rc=%u\n",
			p->label, p->iface, p->tag, brc);
	}

	if (!verified) {
		n = lif_read(p->iface, entry, &rc);
		if (n >= 12 && rc == 0 && !memcmp(entry, mac, ETH_ALEN) &&
		    le16_to_cpup((__le16 *)(entry + 8)) == LIF_FLAGS_WANT)
			verified = 1;
	}
	pr_info("rpcprog: %s iface %u %s\n", p->label, p->iface,
		verified ? "verified" : "NOT verified");
	if (!verified)
		return -EAGAIN;
	return created ? 1 : 0;
}

/* One full programming pass over all ports. Returns 0 when every port
 * is verified, -EAGAIN when some are not, or a fatal error code when
 * the channel stalled (callers must stop writing in that case). */
static int program_all(const char *tag)
{
	int p, present = 0, created = 0, missing = 0;

	for (p = 0; p < (int)ARRAY_SIZE(ports); p++) {
		int ret = program_port(&ports[p]);

		if (ret == -ETIMEDOUT || ret == -EIO)
			return ret;
		if (ret == 1)
			created++;
		else if (ret == 0)
			present++;
		else
			missing++;
	}
	pr_info("rpcprog: %s pass: %d present, %d (re)created, %d missing\n",
		tag, present, created, missing);
	return missing ? -EAGAIN : 0;
}

static int program_with_retries(const char *tag)
{
	int i, ret = -EAGAIN;

	for (i = 0; i < 3 && ret == -EAGAIN; i++) {
		ret = program_all(tag);
		if (ret == -EAGAIN)
			msleep(2000);
	}
	return ret;
}

/* The target zeroes its LIF table shortly after usfp starts (about
 * 13 s after the facility handshake). Programming that lands before
 * the wipe is lost silently, so re-verify well after the window and
 * reprogram any port whose LIF did not survive. */
static struct delayed_work reverify_work;
static int reverify_round;
static int channel_dead;

static void reverify_fn(struct work_struct *w)
{
	int ret;

	if (channel_dead)
		return;
	reverify_round++;
	ret = program_with_retries("reverify");
	pr_info("rpcprog: reverify round %d done (ret %d)\n",
		reverify_round, ret);
	if (ret == -ETIMEDOUT || ret == -EIO) {
		channel_dead = 1;
		return;
	}
	if (reverify_round < 2)
		schedule_delayed_work(&reverify_work,
				      msecs_to_jiffies(60000));
}

static int __init rpcprog_init(void)
{
	u32 cnt;
	u8 plat[256];
	u16 rc;
	int ret;

	pdev = pci_get_device(0x11ab, 0x7080, NULL);
	if (!pdev) {
		pr_err("rpcprog: NPU endpoint 11ab:7080 not found\n");
		return -ENODEV;
	}
	facil = ioremap(pci_resource_start(pdev, 2) + FACIL_OFF, FACIL_LEN);
	bar4_len = pci_resource_len(pdev, 4);
	bar4 = ioremap(pci_resource_start(pdev, 4), bar4_len);
	if (!facil || !bar4) {
		pr_err("rpcprog: ioremap failed\n");
		ret = -ENOMEM;
		goto out;
	}

	cnt = readl(facil + CTRL_DBELL_CNT);
	dbell_addr = (u32)readq(facil + CTRL_DBELL_MSG + 0);
	dbell_data = readl(facil + CTRL_DBELL_MSG + 8);
	pr_info("rpcprog: h2t doorbells=%u, dbell0 addr=0x%x data=0x%x, rpc state %08x %08x\n",
		cnt, dbell_addr, dbell_data,
		readl(rpcw() + 0), readl(rpcw() + 4));
	if (cnt < 1 || dbell_addr == 0 || (dbell_addr & 3) ||
	    dbell_addr >= bar4_len) {
		pr_err("rpcprog: doorbell 0 not armed - refusing to write anything\n");
		ret = -ENXIO;
		goto out;
	}

	cmdbuf = dma_alloc_coherent(&pdev->dev, CMD_BUFSZ, &cmd_dma, GFP_KERNEL);
	if (!cmdbuf) {
		ret = -ENOMEM;
		goto out;
	}
	pr_info("rpcprog: cmd buffer dma %pad\n", &cmd_dma);

	ret = rpc_open();
	if (ret)
		goto out;

	memset(plat, 0, sizeof(plat));
	rc = 0xffff;
	ret = rpc_send(RPC_CMD_PLATFORM_READ, NULL, 0, plat, sizeof(plat), &rc);
	if (ret < 0)
		goto out;
	pr_info("rpcprog: PLATFORM_READ rc=%u len=%d: %64ph\n", rc, ret, plat);

	ret = program_with_retries("initial");
	if (ret == -ETIMEDOUT || ret == -EIO)
		goto out;	/* channel stalled: stop */
	pr_info("rpcprog: programming pass done (ret %d)\n", ret);

	INIT_DELAYED_WORK(&reverify_work, reverify_fn);
	schedule_delayed_work(&reverify_work, msecs_to_jiffies(30000));
	return 0;

out:
	if (cmdbuf)
		dma_free_coherent(&pdev->dev, CMD_BUFSZ, cmdbuf, cmd_dma);
	if (bar4)
		iounmap(bar4);
	if (facil)
		iounmap(facil);
	if (pdev)
		pci_dev_put(pdev);
	return ret;
}

static void __exit rpcprog_exit(void)
{
	/* the channel is left open on purpose */
	cancel_delayed_work_sync(&reverify_work);
	pr_info("rpcprog: unloaded, channel left open\n");
	if (cmdbuf)
		dma_free_coherent(&pdev->dev, CMD_BUFSZ, cmdbuf, cmd_dma);
	if (bar4)
		iounmap(bar4);
	if (facil)
		iounmap(facil);
	if (pdev)
		pci_dev_put(pdev);
}

module_init(rpcprog_init);
module_exit(rpcprog_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("NPU RPC channel open + LIF/port table programming (Stage 2)");
