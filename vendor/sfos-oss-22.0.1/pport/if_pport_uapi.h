/* SPDX-License-Identifier: GPL-2.0+ WITH Linux-syscall-note */
/*
 * PPORT		An implementation of 802.1Q PPORT tagging.
 *
 * Authors:	Ben Greear <greearb@candelatech.com>
 *
 *		This program is free software; you can redistribute it and/or
 *		modify it under the terms of the GNU General Public License
 *		as published by the Free Software Foundation; either version
 *		2 of the License, or (at your option) any later version.
 *
 */

#ifndef _UAPI_LINUX_IF_PPORT_H_
#define _UAPI_LINUX_IF_PPORT_H_


/* PPORT IOCTLs are found in sockios.h */

/* Passed in pport_ioctl_args structure to determine behaviour. */
enum pport_ioctl_cmds {
	ADD_PPORT_CMD,
	DEL_PPORT_CMD,
	SET_PPORT_INGRESS_PRIORITY_CMD,
	SET_PPORT_EGRESS_PRIORITY_CMD,
	GET_PPORT_INGRESS_PRIORITY_CMD,
	GET_PPORT_EGRESS_PRIORITY_CMD,
	SET_PPORT_NAME_TYPE_CMD,
	SET_PPORT_FLAG_CMD,
	/* If this works, you know it's a PPORT device, btw */
	GET_PPORT_REALDEV_NAME_CMD,
	GET_PPORT_VID_CMD /* Get the VID of this PPORT (specified by name) */
};

enum pport_flags {
	PPORT_FLAG_REORDER_HDR	= 0x1,
	PPORT_FLAG_GVRP		= 0x2,
	PPORT_FLAG_LOOSE_BINDING	= 0x4,
	PPORT_FLAG_MVRP		= 0x8,
};

enum pport_name_types {
	PPORT_NAME_TYPE_PLUS_PID, /* Name will look like:  pport_0005 */
	PPORT_NAME_TYPE_ALPHA_NUM, /* name will look like: pport_l5s2p31 */
	/* PPORT_NAME_TYPE_PLUS_VID_NO_PAD,
	 * PPORT_NAME_TYPE_RAW_PLUS_VID_NO_PAD,
	 */
	PPORT_NAME_TYPE_HIGHEST
};

struct pport_ioctl_args {
	int cmd; /* Should be one of the pport_ioctl_cmds enum above. */
	char device1[24];

	union {
		char device2[24];
		int VID;
		unsigned int skb_priority;
		unsigned int name_type;
		unsigned int bind_type;
		unsigned int flag; /* Matches pport_dev_priv flags */
	} u;

	short pport_qos;
};

#endif /* _UAPI_LINUX_IF_PPORT_H_ */
