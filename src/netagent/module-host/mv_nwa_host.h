// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (C) 2020 Marvell. */

#include <linux/netdevice.h>

/* NWA_MB_VERSION to be incremented manually on any re-structuring
 * here or in nwa_mailboxlib.h. Keep them in-sync with the ver-number.
 * Passed from side to side for checking over nwa_msg_host_init_ret.mb_magic.
 */
#define NWA_MB_VERSION	((u16)0x0001)

#define NWA_MB_MAGIC			(0xaaaa << 16)
#define NWA_MB_POLLING			BIT(16)
#define NWA_MB_MAGIC_ACCOUNT()		((u32)(NWA_MB_MAGIC | NWA_MB_VERSION))
#define NWA_MB_MAGIC_SET(p_mb_magic)	{ *p_mb_magic = NWA_MB_MAGIC_ACCOUNT(); }
#define NWA_MB_COMPATIBLE(mb_magic)	(((mb_magic) & ~NWA_MB_POLLING) == NWA_MB_MAGIC_ACCOUNT())

#define NWA_IPC_MEM_SIZE    (1024 * 64)
#define NWA_PCI_ALIGNTO	4
#define NWA_PCI_ALIGN(len) \
		(((len) + (NWA_PCI_ALIGNTO - 1)) & ~(NWA_PCI_ALIGNTO - 1))
#define NWA_NUM_DATA_CHUNCK(len)	(NWA_PCI_ALIGN(len) / sizeof(u32))

#define NWA_WQ_DELAY	1000 /*mSec*/

#define NWA_MNG_PORT_FLAG	BIT(0)
#define NWA_LAG_PORT_FLAG	BIT(1)

#define NWA_PPORT_CREATION_PASS	1
#define NWA_PPORT_CREATION_FAIL	2

#define NWA_FEC_MASK			0x7
#define NWA_FEC_ACTIVE_BIT		BIT(7)
#define NWA_FEC_ACTIVE_GET(fec_algo)	(((u8)(fec_algo) >> 4) & NWA_FEC_MASK)
#define NWA_FEC_ACTIVE_SET(fec_active)	((((u8)(fec_active) & NWA_FEC_MASK) << 4) \
					| NWA_FEC_ACTIVE_BIT)

#define nwa_reg_write32(mailbox, reg, val) \
	writel(val, (mailbox)->hw_regs + (reg))
#define nwa_reg_read32(mailbox, reg) \
	readl((mailbox)->hw_regs + (reg))

#define nwa_wait_timeout(cond, waitms) \
({ \
	unsigned long __wait_end = jiffies + msecs_to_jiffies(waitms); \
	bool __wait_ret = false; \
	do { \
		if (cond) { \
			__wait_ret = true; \
			break; \
		} \
		usleep_range(10, 10); \
		cond_resched(); \
	} while (time_before(jiffies, __wait_end)); \
	__wait_ret; \
})

struct nwa_regs {
	u32 fw_ready;
	u32 cmd_offs;
	u32 cmd_len;
	u32 evt_offs;
	u32 evt_len;
	u32 pad;

	u32 cmd_req_ctl;
	u32 cmd_req_len;
	u32 cmd_rcv_ctl;
	u32 cmd_rcv_len;

	u32 evt_rd_idx;
	u32 pad1;
	u32 evt_wr_idx;
};

#define NWA_FW_READY_MAGIC	0xcafebabe
#define NWA_REAL_NETDEV		"mv-pcimux"
#define NWA_REAL_NETDEV_DEV	"mux_dev"

#ifdef	MUX_LAG_SUPPORT
#define NWA_LAG_NETDEV		"mv-muxlag"
#endif

#define NWA_MAX_NUM_PORTS	100

#define NWA_FW_REG_OFFSET(f)	offsetof(struct nwa_regs, f)

/* fw registers */
#define NWA_FW_READY_REG	NWA_FW_REG_OFFSET(fw_ready)

#define NWA_CMD_BUF_OFFS_REG	NWA_FW_REG_OFFSET(cmd_offs)
#define NWA_CMD_BUF_LEN_REG	NWA_FW_REG_OFFSET(cmd_len)
#define NWA_EVT_BUF_OFFS_REG	NWA_FW_REG_OFFSET(evt_offs)
#define NWA_EVT_BUF_LEN_REG	NWA_FW_REG_OFFSET(evt_len)

#define NWA_CMD_REQ_CTL_REG	NWA_FW_REG_OFFSET(cmd_req_ctl)
#define NWA_CMD_REQ_LEN_REG	NWA_FW_REG_OFFSET(cmd_req_len)

#define NWA_CMD_RCV_CTL_REG	NWA_FW_REG_OFFSET(cmd_rcv_ctl)
#define NWA_CMD_RCV_LEN_REG	NWA_FW_REG_OFFSET(cmd_rcv_len)

/* MVSW_CMD_REQ_CTL_REG flags */
#define NWA_CMD_F_REQ_SENT	BIT(0)
#define NWA_CMD_F_REPL_RCVD	BIT(1)

/* MVSW_CMD_RCV_CTL_REG flags */
#define NWA_CMD_F_REPL_SENT	BIT(0)

#define NWA_EVT_RD_IDX_REG	NWA_FW_REG_OFFSET(evt_rd_idx)
#define NWA_EVT_WR_IDX_REG	NWA_FW_REG_OFFSET(evt_wr_idx)

enum nwa_msg_type {
	NWA_MSG_TYPE_SWITCH_UNSPEC,
	NWA_MSG_TYPE_SWITCH_INIT,
	NWA_MSG_TYPE_AGEING_TIMEOUT_SET,
	NWA_MSG_TYPE_PORT_ATTR_SET,
	NWA_MSG_TYPE_PORT_ATTR_GET,
	NWA_MSG_TYPE_PORT_INFO_GET,
	NWA_MSG_TYPE_VLAN_CREATE,
	NWA_MSG_TYPE_VLAN_DELETE,
	NWA_MSG_TYPE_VLAN_PORT_SET,
	NWA_MSG_TYPE_VLAN_PVID_SET,
	NWA_MSG_TYPE_FDB_ADD,
	NWA_MSG_TYPE_FDB_DELETE,
	NWA_MSG_TYPE_FDB_FLUSH_PORT,
	NWA_MSG_TYPE_FDB_FLUSH_VLAN,
	NWA_MSG_TYPE_FDB_FLUSH_PORT_VLAN,
	NWA_MSG_TYPE_LOG_LEVEL_SET,
	NWA_MSG_TYPE_BRIDGE_CREATE,
	NWA_MSG_TYPE_BRIDGE_DELETE,
	NWA_MSG_TYPE_BRIDGE_PORT_ADD,
	NWA_MSG_TYPE_BRIDGE_PORT_DELETE,
	NWA_MSG_TYPE_ACK,
	NWA_MSG_TYPE_ALL_LINK_STATUS = 64,
	NWA_MSG_TYPE_MDIO_OPERATION,
	NWA_MSG_TYPE_GPIO_OPERATION,
	NWA_MSG_TYPE_GPIO_BLOCK_OPERATION,
	NWA_MSG_TYPE_SET_POLLING_MODE,
	NWA_MSG_TYPE_ALL_COMB_PORT_INFO,
	NWA_MSG_TYPE_MAX
};

enum nwa_msg_port_attr {
	NWA_MSG_PORT_ATTR_STATE,
	NWA_MSG_PORT_ATTR_OPER_STATE,
	NWA_MSG_PORT_ATTR_MTU,
	NWA_MSG_PORT_ATTR_MAC,
	NWA_MSG_PORT_ATTR_SPEED,
	NWA_MSG_PORT_ATTR_ACCEPT_FRAME_TYPE,
	NWA_MSG_PORT_ATTR_LEARNING,
	NWA_MSG_PORT_ATTR_FLOOD,
	NWA_MSG_PORT_ATTR_CAPABILITY,
	NWA_MSG_PORT_ATTR_LINK_MODE,
	NWA_MSG_PORT_ATTR_TYPE,
	NWA_MSG_PORT_ATTR_FEC,
	NWA_MSG_PORT_ATTR_AUTONEG,
	NWA_MSG_PORT_ATTR_DUPLEX,
	NWA_MSG_PORT_ATTR_STATS,

	NWA_MSG_PORT_ATTR_SUPP_LINK_MODES = 64,
	NWA_MSG_PORT_ATTR_SUPP_TYPES,
	NWA_MSG_PORT_ATTR_SUPP_FEC,
	NWA_MSG_PORT_ATTR_ADV,
	NWA_MSG_PORT_ATTR_LP_ADV,
	NWA_MSG_PORT_ATTR_PROMISC,
	NWA_MSG_PORT_ATTR_ALLMULTI,
	NWA_MSG_PORT_ATTR_FEATURES,
	NWA_MSG_PORT_ATTR_PAUSE,
	NWA_MSG_PORT_ATTR_MC_ADD,
	NWA_MSG_PORT_ATTR_MC_DELETE,
	NWA_MSG_PORT_ATTR_MC_FLUSH,
	NWA_MSG_PORT_ATTR_UC_ADD,
	NWA_MSG_PORT_ATTR_UC_DELETE,
	NWA_MSG_PORT_ATTR_UC_FLUSH,
	NWA_MSG_PORT_ATTR_MDIX,
	NWA_MSG_PORT_ATTR_PHY_ID,
	NWA_MSG_PORT_ATTR_RATE_LIMIT,
	NWA_MSG_PORT_ATTR_MODULE_INFO,
	NWA_MSG_PORT_ATTR_MODULE_EEPROM,
	NWA_MSG_PORT_ATTR_TX_FFE,
	NWA_MSG_PORT_ATTR_KSETTINGS,
	NWA_MSG_TYPE_FLOW_CONFIG,
	NWA_MSG_TYPE_FLOWS_CONFIG,
	NWA_MSG_PORT_ATTR_MAX
};

enum {
	NWA_PORT_GOOD_OCTETS_RCV_CNT,
	NWA_PORT_BAD_OCTETS_RCV_CNT,
	NWA_PORT_MAC_TRANSMIT_ERR_CNT,
	NWA_PORT_BRDC_PKTS_RCV_CNT,
	NWA_PORT_MC_PKTS_RCV_CNT,
	NWA_PORT_PKTS_64_OCTETS_CNT,
	NWA_PORT_PKTS_65TO127_OCTETS_CNT,
	NWA_PORT_PKTS_128TO255_OCTETS_CNT,
	NWA_PORT_PKTS_256TO511_OCTETS_CNT,
	NWA_PORT_PKTS_512TO1023_OCTETS_CNT,
	NWA_PORT_PKTS_1024TOMAX_OCTETS_CNT,
	NWA_PORT_EXCESSIVE_COLLISIONS_CNT,
	NWA_PORT_MC_PKTS_SENT_CNT,
	NWA_PORT_BRDC_PKTS_SENT_CNT,
	NWA_PORT_FC_SENT_CNT,
	NWA_PORT_GOOD_FC_RCV_CNT,
	NWA_PORT_DROP_EVENTS_CNT,
	NWA_PORT_UNDERSIZE_PKTS_CNT,
	NWA_PORT_FRAGMENTS_PKTS_CNT,
	NWA_PORT_OVERSIZE_PKTS_CNT,
	NWA_PORT_JABBER_PKTS_CNT,
	NWA_PORT_MAC_RCV_ERROR_CNT,
	NWA_PORT_BAD_CRC_CNT,
	NWA_PORT_COLLISIONS_CNT,
	NWA_PORT_LATE_COLLISIONS_CNT,
	NWA_PORT_GOOD_UC_PKTS_RCV_CNT,
	NWA_PORT_GOOD_UC_PKTS_SENT_CNT,
	NWA_PORT_MULTIPLE_PKTS_SENT_CNT,
	NWA_PORT_DEFERRED_PKTS_SENT_CNT,
	NWA_PORT_PKTS_1024TO1518_OCTETS_CNT,
	NWA_PORT_PKTS_1519TOMAX_OCTETS_CNT,
	NWA_PORT_GOOD_OCTETS_SENT_CNT,
	NWA_PORT_CNT_MAX,
};

enum {
	NWA_MSG_ACK_OK,
	NWA_MSG_ACK_FAILED,
	NWA_MSG_ACK_MAX
};

enum {
	FEC_NONE, /* FEC disabled */
	FEC_FC, /* Fire code error correction */
	FEC_RS, /* Reed–Solomon error correction */
	FEC_AUTO,
};

struct nwa_dev_port {
	u16 tag;
	u16 flags;
	u16 max_mtu;
	u16 max_unicast_entries;
	u16 max_multicast_entries;
	u16 max_mac_entries;
	u8  state;
	u32 valid_features;  /* relevant hw_features */
	u32 config_features; /* configurable hw_features */
	u64 stats[NWA_PORT_CNT_MAX];
	u64 stats_cleared[NWA_PORT_CNT_MAX];
} __aligned(4);

struct nwa_msg_port {
	u16 tag;
	u16 flags;
	u16 max_mtu;
	u16 max_unicast_entries;
	u16 max_multicast_entries;
	u16 max_mac_entries;
	u32 valid_features;  /* relevant hw_features */
	u32 config_features; /* configurable hw_features */
} __aligned(4);

struct nwa_device {
	const char *name;
	struct nwa_bus *bus;
	int (*recv_msg)(struct nwa_device *dev, u8 *msg, size_t size);
	struct workqueue_struct *dev_wq;
	struct delayed_work registration_task;
	struct delayed_work pors_info_task;
	int port_count;
	u8 num_mux_interfaces;
	struct nwa_dev_port *port;
	void *priv;
};

struct nwa_bus {
	const char *type;
	u32 timeout;		/* usec */
	int (*send_req)(struct nwa_device *dev, int mode, u8 *in_msg,
			size_t in_size, u8 *out_msg, size_t out_size,
			size_t *out_data_size);
};

struct nwa_mailbox {
	struct nwa_device dev;
	struct list_head event_handlers;
	u8 __iomem *mem_addr;
	size_t mem_len;
	int facility_hndl;

	u8 *ldr_regs;
	u8 *hw_regs;

	u8 *ldr_ring_buf;
	u32 ldr_buf_len;
	u32 ldr_wr_idx;

	struct mutex cmd_mtx; /* command mailbox mutex */
	size_t cmd_mbox_len;
	u8 *cmd_mbox;

	struct work_struct evt_work;
	struct mutex evt_mtx; /* event queue mutex */
	size_t evt_blen;
	u8 *evt_buf;
};

struct nwa_msg_cmd {
	u32 type;
} __aligned(4);

struct nwa_msg_ret {
	struct nwa_msg_cmd cmd;
	u32 status;
} __aligned(4);

struct nwa_msg_init_ret {
	struct nwa_msg_ret ret;
	u32 port_count;
	struct nwa_msg_port port[NWA_MAX_NUM_PORTS];
	u8 num_mux_interfaces;
	uint32_t mb_magic; /* Keep field last in struct */
} __aligned(4);

struct nwa_msg_common_request {
	struct nwa_msg_cmd cmd;
} __aligned(4);

struct nwa_msg_common_response {
	struct nwa_msg_ret ret;
} __aligned(4);

struct nwa_pauseparam {
	u32	autoneg;
	u32	rx_pause;
	u32	tx_pause;
} __aligned(4);

struct nwa_ksettings {
	u8	autoneg;
	u32	speed;
	u8	duplex;
} __aligned(4);

union nwa_msg_cmd_param {
	u8	state;
	u8	port_id;
	u64	link_mode;
	u16	type;
	u32	mtu;
	u32	speed;
	u8	duplex;
	u8	autoneg;
	u8	promisc;
	u8	allmulti;
	u8	fec_algo;
	u8	eth_tp_mdix_ctrl;
	u32	features;
	struct nwa_pauseparam pause;
	unsigned char mac_addr[ETH_ALEN];
	struct nwa_ksettings ksettings;
};

struct module_info {
	u32	type;
	u32	len;
} __aligned(4);

union nwa_msg_ret_param {
	u8 state;
	u8 port_type;
	u32 mtu;
	u32 speed;
	u8 duplex;
	u8 autoneg;
	u8 fec_algo;
	u8 eth_tp_mdix_ctrl;
	struct nwa_pauseparam pause;
	unsigned char mac_addr[ETH_ALEN];
	u64 link_mode;
	u64 stats[NWA_PORT_CNT_MAX];
	u8  eeprom[256];
	struct module_info sff;
	struct nwa_ksettings ksettings;
};

struct nwa_msg_port_attr_ret {
	struct nwa_msg_ret ret;
	union nwa_msg_ret_param param;
} __aligned(4);

struct nwa_msg_port_attr_cmd {
	struct nwa_msg_cmd cmd;
	u32 attr;
	u32 port;
	u32 dev_id;
	union nwa_msg_cmd_param param;
} __aligned(4);

struct comb_port_info_cmd {
	u32 dev_id;
	u32 port_id;
} __aligned(4);

struct nwa_msg_comb_ports_info_cmd {
	struct nwa_msg_cmd cmd;
	u32 port_count;
	struct comb_port_info_cmd port_info[NWA_MAX_NUM_PORTS];
} __aligned(4);

struct comb_port_info_ret {
	u8	state;
	u32 speed;
	u64 stats[NWA_PORT_CNT_MAX];
} __aligned(4);

struct nwa_msg_comb_ports_info_ret {
	struct nwa_msg_ret ret;
	struct comb_port_info_ret port_info[NWA_MAX_NUM_PORTS];
} __aligned(4);

/* Partial clone of host-pcie-ep struct octnet_priv_t */
struct nwa_octnet_priv_t {
	void *dev;
	char init_name[64];
};

static int nwa_create_pports(struct nwa_device *dev);
static int nwa_facility_init(void);
