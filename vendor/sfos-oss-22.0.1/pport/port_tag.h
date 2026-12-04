/* SPDX-License-Identifier: GPL-2.0 */
/* Copyright (C) 2020 Marvell. */

#ifndef _PPORT_TAG_H_
#define _PPORT_TAG_H_

#include <linux/version.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 13, 0)
#include <linux/build_bug.h>
#else
#include <linux/bug.h>
#endif

/************************/
/*** Basic Tag fields ***/
/************************/

/* Additional bytes required by PPORT */
#define PPORT_HLEN		2

/* local port_num */
#define PPORT_LOCAL_PORT_SHIFT		0
#define PPORT_LOCAL_PORT_MASK		0x1f

/* extended local port_num */
#define PPORT_EXT_LOCAL_PORT_SHIFT	0
#define PPORT_EXT_LOCAL_PORT_MASK	0xff

/* remote device_num */
#define PPORT_REM_DEV_SHIFT		5
#define PPORT_REM_DEV_SIZE		3
#define PPORT_REM_DEV_MASK		0xe0

/* remote port_num/trunk_num */
#define PPORT_REM_PORT_SHIFT		8
#define PPORT_REM_PORT_MASK		0x3f00

/* remote trunk indicator */
#define PPORT_REM_TRUNK_IND_SHIFT	14
#define PPORT_REM_TRUNK_IND_MASK	0x4000

/* remote port indicator */
#define PPORT_REM_PORT_IND_SHIFT	15
#define PPORT_REM_PORT_IND_MASK		0x8000


/******************************/
/*** Additional derivatives ***/
/******************************/

#define IS_LOCAL(t)		(!(t & PPORT_REM_PORT_IND_MASK))
#define IS_REMOTE(t)		(!(IS_LOCAL(t)))

/* extended local port MSB */
#define PPORT_EXT_LOCAL_PORT_MSB	0x80

/* Which 128_size group is extended local_port in */
#define IS_LOCAL_MSB(t)	((t & PPORT_EXT_LOCAL_PORT_MSB) && IS_LOCAL(t))

/* local port_id */
#define PPORT_LOCAL_PORT_ID(t)	((t & PPORT_LOCAL_PORT_MASK) >> PPORT_LOCAL_PORT_SHIFT)

/* extended local port_id */
#define PPORT_EXT_LOCAL_ID(t)	((t & PPORT_EXT_LOCAL_PORT_MASK) >> PPORT_EXT_LOCAL_PORT_SHIFT)

/* remote port_num/trunk_num */
#define PPORT_REM_PORT_NUM(t)	((t & PPORT_REM_PORT_MASK) >> PPORT_REM_PORT_SHIFT)

/* remote port_id = <remote trunk indicator><remote port_num> */
#define PPORT_REM_PORT_ID_SHIFT	PPORT_REM_PORT_SHIFT
#define PPORT_REM_PORT_ID_MASK	(PPORT_REM_TRUNK_IND_MASK | PPORT_REM_PORT_MASK)
#define PPORT_REM_PORT_ID(t)	((t & PPORT_REM_PORT_ID_MASK) >> PPORT_REM_PORT_ID_SHIFT)

/* Validating tag IS_REMOTE() may be redundant, added out of caution. */
#define IS_REM_TRUNK(t)	((t & PPORT_REM_TRUNK_IND_MASK) && IS_REMOTE(t))


/* Remote device_id = <local port_num><remote device_num> (0-255) */
#define PPORT_DEV_ID(t)		((t & PPORT_REM_DEV_MASK) >> PPORT_REM_DEV_SHIFT)
#define PPORT_DEV_SZ		PPORT_REM_DEV_SIZE
#define PPORT_REM_DEV_ID(t)	((PPORT_LOCAL_PORT_ID(t) << PPORT_DEV_SZ) | PPORT_DEV_ID(t))


#define MAX_NUM(mask, shift)	((mask >> shift) + 1)

/* Max number of local ports that are physical (16) */
#define MAX_NUM_LOCAL_PHY_PORTS	\
		MAX_NUM(PPORT_LOCAL_PORT_MASK, PPORT_LOCAL_PORT_SHIFT)


/* Max number of remote devices per local physical pport (16) */
#define MAX_NUM_PPORT_REM_DEV	\
		MAX_NUM(PPORT_REM_DEV_MASK, PPORT_REM_DEV_SHIFT)

/* Max number of remote devices total, for all local physical pports (256) */
#define MAX_NUM_REM_DEV	(MAX_NUM_LOCAL_PHY_PORTS * MAX_NUM_PPORT_REM_DEV)


/* Max number of extended local ports - physical+logical (256) */
#define MAX_NUM_LOCAL_EXT_PORTS	\
	MAX_NUM(PPORT_EXT_LOCAL_PORT_MASK, PPORT_EXT_LOCAL_PORT_SHIFT)



#endif /* !(_PPORT_TAG_H_) */

