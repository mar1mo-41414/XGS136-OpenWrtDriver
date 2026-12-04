// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#ifndef _FACILITY_CONF_H_
#define _FACILITY_CONF_H_

#include "facility_dma_copy.h"
/* dbell name is cancat with "-dbNN" */
#define DBELL_NAME_LEN		10
#define DBELL_FULL_NAME_LEN	(DBELL_NAME_LEN + 6)

#define ARMADA_FACILITY_COOKIE	0xAFACAFAC	/* facility cookie */

#define MAX_ARMADA_FACILITY_INSTANCES	1

/* Control Facility handshake */
enum fclt_ctrl_status {
	CTRL_FCLT_TRGT_INIT	= BIT(0),	/* target init done	      */
	CTRL_FCLT_HOST_INIT	= BIT(1),	/* host init done	      */
	CTRL_FCLT_TRGT_H2T_DBELL= BIT(2),	/* target h2t dbell init done */
	CTRL_FCLT_HOST_ALIVE	= BIT(3),	/* Host side is alive	      */
};

/* dbell msi structure */
struct dbell_msg {
	u64	address;	/* msi msg low + high 32 bits address	*/
	u32	data;		/* 16 bits of msi msg data		*/
};

/* control facility barmap structure */
struct ctrl_map {
	u32			cookie;		/* mapping cookie	*/
	enum fclt_ctrl_status	handshake;	/* host/target handshake*/
	u32			h2t_dbell_cnt;	/* h2t dbell count	*/
	struct dbell_msg	h2t_dbell_msg[0];/*h2t dbells msg msi	*/
						/* index based		*/
};

/**
 * @brief Facility type
 *
 * Facility type; Each facility is assigned a unique ID
 */

enum mv_facility_type {
	MV_FACILITY_CONTROL,		/* Control module		*/
	MV_FACILITY_MGMT_NETDEV,	/* Management Netdev		*/
	MV_FACILITY_NW_AGENT,		/* Network Agent		*/
	MV_FACILITY_RPC,		/* RPC				*/
	MV_FACILITY_GIU,		/* GIU				*/

	/* Add new Facilities here */
	MV_FACILITY_COUNT		/* Number of facilities		*/
};


#define FACILITY_NAME_LEN			20
#define MV_FACILITY_NAME_CONTROL		"ctrl"
#define MV_FACILITY_NAME_MGMT_NETDEV		"mvmgmt"
#define MV_FACILITY_NAME_NETWORK_AGENT		"nwa"
#define MV_FACILITY_NAME_RPC			"rpc"
#define MV_FACILITY_NAME_GIU			"giu"

#define MV_FACILITY_CONTROL_IRQ_CNT		0
#define MV_FACILITY_MGMT_NETDEV_IRQ_CNT		0
#define MV_FACILITY_NW_AGENT_IRQ_CNT		0
#define MV_FACILITY_RPC_IRQ_CNT			1
#define MV_FACILITY_GIU_IRQ_CNT			4

#define MV_FACILITY_MAX_DBELLS			32

/**
 * @brief Facility flags
 *
 * Facility flags, may include capabilities exchanged between facility
 * modules on host and target
 */
enum mv_facility_flag {
	/* Add new flags here */
	MV_FACILITY_FLAG_MAX		/* Number of facilities */
};

#define MV_FACILITY_FLAG(flag)  (BIT(flag))


/**
 * @brief Facility Configuration
 *
 * Facility Configuration
 */
struct facility_conf {
	/* Facility type */
	int type;

	/* Facility name, must be unique */
	char name[FACILITY_NAME_LEN + 1];

	/* Flags include capabilities */
	uint64_t flags;

	/* Number of doorbells assigned to facility for host to
	 * interrupt its counterpart on target
	 */
	unsigned int num_h2t_dbells;

	/* Number of doorbells assigned to facility for target to
	 * interrupt its counterpart on host
	 */
	unsigned int num_t2h_dbells;

	/* number of DMA engines to allocate for facility,
	 * valid values: 0, 1, 2
	 */
	unsigned int	dma_eng_nr;

	/* selection priority order of dmas by the dma domain ap, cp0 ,cp1
	 * dma priority must be set when when dma_eng_nr > 0
	 */
	enum mv_dma_domain dma_priority[MAX_DMA_DOMAIN];
};


/* this is the facilities definition used by mv_facility_conf_init */
static const struct facility_conf facilities[] = {
	{
		.type = MV_FACILITY_CONTROL,
		.name = MV_FACILITY_NAME_CONTROL,
		.flags = 0,
		.num_h2t_dbells = MV_FACILITY_CONTROL_IRQ_CNT,
		.num_t2h_dbells = MV_FACILITY_CONTROL_IRQ_CNT
	},{
		.type = MV_FACILITY_MGMT_NETDEV,
		.name = MV_FACILITY_NAME_MGMT_NETDEV,
		.flags = 0,
		.num_h2t_dbells = MV_FACILITY_MGMT_NETDEV_IRQ_CNT,
		.num_t2h_dbells = 1, /* Workaround for MSI NMP zero MSIX ID entry issue */
		.dma_eng_nr = 1,
		.dma_priority = {CP1_DMA, AP_DMA, CP0_DMA},
	}, {
		.type = MV_FACILITY_NW_AGENT,
		.name = MV_FACILITY_NAME_NETWORK_AGENT,
		.flags = 0,
		.num_h2t_dbells = MV_FACILITY_NW_AGENT_IRQ_CNT,
		.num_t2h_dbells = MV_FACILITY_NW_AGENT_IRQ_CNT
	}, {
		.type = MV_FACILITY_RPC,
		.name = MV_FACILITY_NAME_RPC,
		.flags = 0,
		.num_h2t_dbells = MV_FACILITY_RPC_IRQ_CNT,
		.num_t2h_dbells = 0,
		.dma_eng_nr = 1,
		.dma_priority = {CP0_DMA, AP_DMA, CP1_DMA},
	}, {
		.type = MV_FACILITY_GIU,
		.name = MV_FACILITY_NAME_GIU,
		.flags = 0,
		.num_h2t_dbells = MV_FACILITY_GIU_IRQ_CNT,
		.num_t2h_dbells = MV_FACILITY_GIU_IRQ_CNT
	},
};

#endif /* _FACILITY_CONF_H_ */

