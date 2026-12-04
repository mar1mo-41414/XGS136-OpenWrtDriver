/***********************license start************************************
 * Copyright (c) 2017 Cavium Inc. (support@cavium.com). All rights
 * reserved.
 *
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *
 *     * Redistributions in binary form must reproduce the above
 *       copyright notice, this list of conditions and the following
 *       disclaimer in the documentation and/or other materials provided
 *       with the distribution.
 *
 *     * Neither the name of Cavium Inc. nor the names of
 *       its contributors may be used to endorse or promote products
 *       derived from this software without specific prior written
 *       permission.
 *
 * TO THE MAXIMUM EXTENT PERMITTED BY LAW, THE SOFTWARE IS PROVIDED "AS IS"
 * AND WITH ALL FAULTS AND CAVIUM NETWORKS MAKES NO PROMISES, REPRESENTATIONS
 * OR WARRANTIES, EITHER EXPRESS, IMPLIED, STATUTORY, OR OTHERWISE, WITH
 * RESPECT TO THE SOFTWARE, INCLUDING ITS CONDITION, ITS CONFORMITY TO ANY
 * REPRESENTATION OR DESCRIPTION, OR THE EXISTENCE OF ANY LATENT OR PATENT
 * DEFECTS, AND CAVIUM SPECIFICALLY DISCLAIMS ALL IMPLIED (IF ANY) WARRANTIES
 * OF TITLE, MERCHANTABILITY, NONINFRINGEMENT, FITNESS FOR A PARTICULAR
 * PURPOSE, LACK OF VIRUSES, ACCURACY OR COMPLETENESS, QUIET ENJOYMENT, QUIET
 * POSSESSION OR CORRESPONDENCE TO DESCRIPTION.  THE ENTIRE RISK ARISING OUT
 * OF USE OR PERFORMANCE OF THE SOFTWARE LIES WITH YOU.
 **********************license end**************************************/

/**
 * @file
 *
 * Utility to output SSO state registers
 */
#include <stdio.h>
#include <endian.h>
#include <assert.h>
#include "mrvl-remote.h"
#include "mrvl-remote-glue.h"

typedef struct sso_ientry_s {
	/* Fields to store registers. */
	cavm_sso_ientx_tag_t tag;
	cavm_sso_ientx_grp_t grp;
	cavm_sso_ientx_pendtag_t pendtag;
	cavm_sso_ientx_links_t links;
	cavm_sso_ientx_qlinks_t qlinks;
	cavm_sso_ientx_wqp_t wqp;
	/* Fields to show the string representation of the ientry. */
	uint8_t name_idx;
	int num_idx;
} sso_ientry_t;

typedef struct ssow_vhws_s {
	cavm_ssow_vhwsx_tag_t tag;
	cavm_ssow_vhwsx_wqp_t wqp;
	cavm_ssow_vhwsx_links_t links;
	cavm_ssow_vhwsx_pendtag_t pendtag;
	cavm_ssow_vhwsx_pendwqp_t pendwqp;
} ssow_vhws_t;

#define SSO_IPL_LIST_NUM 5
#define SSO_MAX_ENTRY_NUM 1024
#define SSO_MAX_QUEUE_NUM 64
#define SSO_MAX_HWS_NUM 32
#define SSO_MAX_VHWS_NUM 32

/* Define structure to dump data for the CN7XXX targets. Since 78XX chip
 * has more queues, cores and entries the values for this chip will be
 * used. */
typedef struct sso_dump_83xx_s {
	struct sso_ientry_s ient[SSO_MAX_ENTRY_NUM];
	cavm_sso_ipl_freex_t ipl_free[SSO_IPL_LIST_NUM];
	cavm_sso_ipl_iaqx_t sso_iaq[SSO_MAX_QUEUE_NUM];
	cavm_sso_ipl_deschedx_t sso_desched[SSO_MAX_QUEUE_NUM];
	cavm_sso_ipl_confx_t sso_conf[SSO_MAX_QUEUE_NUM];
	cavm_sso_hwsx_gmctl_t sso_hws_gmctl[SSO_MAX_HWS_NUM];
	struct ssow_vhws_s vhws[SSO_MAX_VHWS_NUM];
} sso_dump_83xx_t;

enum {
	SSO_LIST_TYPE_UNKNOWN,
	SSO_LIST_TYPE_FREE,
	SSO_LIST_TYPE_INPUT,
	SSO_LIST_TYPE_DESCHED,
	SSO_LIST_TYPE_CONF,
	SSO_LIST_TYPE_VHWS,
	SSO_LIST_TYPE_MAX
};

static char *sso_list_names[] = {
	"Unknown",
	"Free List",
	"Queue",
	"Desched",
	"Conflict",
	"VHWS"
};

enum {
	SSO_TAG_TYPE_ORDERED,
	SSO_TAG_TYPE_ATOMIC,
	SSO_TAG_TYPE_UNTAGGED,
	SSO_TAG_TYPE_EMPTY
};

static char *sso_tag_type_names[] = {
	"ORDERED",
	"ATOMIC",
	"UNTAGGED",
	"EMPTY"
};

/* Return number of queues supported by the chip. The value should not be
 * more than SSO_MAX_QUEUE_NUM. If the target isn't supported, then return
 * 0. */
static int get_num_queues()
{
	if (cavm_is_model(OCTEONTX_CN83XX))
		return 64;
	else if (cavm_is_model(OCTEONTX_CN96XX))
		return 256;
	else
		return 0;
}

/* Return number of entries supported by the chip. The value should not be
 * more than SSO_MAX_ENTRY_NUM. If the target isn't supported, then return
 * 0. */
static int get_num_entries()
{
	if (cavm_is_model(OCTEONTX_CN83XX))
		return 1024;
	else if (cavm_is_model(OCTEONTX_CN96XX))
		return 8192;
	else
		return 0;
}

/* Return number of hardware work slots supported by the chip. The value
 * should not be more than SSO_MAX_HWS_NUM. If the target isn't supported,
 * then return 0. */
static int get_num_hws()
{
	if (cavm_is_model(OCTEONTX_CN83XX))
		return 32;
	else if (cavm_is_model(OCTEONTX_CN96XX))
		return 52;
	else
		return 0;
}

/* Return number of VHWS supported by the chip. The value should not be
 * more than SSO_MAX_HWS_NUM. If the target isn't supported, then
 * return 0. */
static int get_num_vhws()
{
	if (cavm_is_model(OCTEONTX_CN83XX))
		return 32;
	else if (cavm_is_model(OCTEONTX_CN96XX))
		return 52;
	else
		return 0;
}

/* Capture all the SSO state of the target. All SSO registers should be
 * read in this routine.
 * It is recommended to call this function using the CPU lock/unlock pair.
 * This will capture the SSO lists in more consistent state.
 *
 * TODO: Update for CN9XXX
 */
static void sso_capture_83xx(void *buffer)
{
	struct sso_dump_83xx_s *dump;
	int num;
	int index;
	struct sso_ientry_s *ient;
	struct ssow_vhws_s *vhws;

	dump = (struct sso_dump_83xx_s *)buffer;

	/* Initialize free list variables. */
	for (index = 0; index < SSO_IPL_LIST_NUM; index++) {
		dump->ipl_free[index].u = cavm_remote_read_csr(CAVM_SSO_IPL_FREEX(index));
	}

	/* Initialize queues fields. */
	num = get_num_queues();
	assert(num <= SSO_MAX_QUEUE_NUM);
	for (index = 0; index < num; index++) {
		dump->sso_iaq[index].u = cavm_remote_read_csr(CAVM_SSO_IPL_IAQX(index));
		dump->sso_desched[index].u = cavm_remote_read_csr(CAVM_SSO_IPL_DESCHEDX(index));
		dump->sso_conf[index].u = cavm_remote_read_csr(CAVM_SSO_IPL_CONFX(index));
	}

	/* Initialize entry list. */
	num = get_num_entries();
	assert(num <= SSO_MAX_ENTRY_NUM);
	for (index = 0; index < num; index++) {
		ient = &dump->ient[index];
		ient->tag.u = cavm_remote_read_csr(CAVM_SSO_IENTX_TAG(index));
		ient->grp.u = cavm_remote_read_csr(CAVM_SSO_IENTX_GRP(index));
		ient->pendtag.u = cavm_remote_read_csr(CAVM_SSO_IENTX_PENDTAG(index));
		ient->links.u = cavm_remote_read_csr(CAVM_SSO_IENTX_LINKS(index));
		ient->qlinks.u = cavm_remote_read_csr(CAVM_SSO_IENTX_QLINKS(index));
		ient->wqp.u = cavm_remote_read_csr(CAVM_SSO_IENTX_WQP(index));
		ient->name_idx = 0;
		ient->num_idx = -1;
	}

	/* Initialize HWS registers. */
	num = get_num_hws();
	assert(num <= SSO_MAX_HWS_NUM);
	for (index = 0; index < num; index++) {
		dump->sso_hws_gmctl[index].u = cavm_remote_read_csr(CAVM_SSO_HWSX_GMCTL(index));
	}

	/* Initialize VHWS registers. */
	num = get_num_vhws();
	assert(num <= SSO_MAX_VHWS_NUM);
	for (index = 0; index < num; index++) {
		vhws = &dump->vhws[index];
		vhws->tag.u = cavm_remote_read_csr(CAVM_SSOW_VHWSX_TAG(index));
		vhws->wqp.u = cavm_remote_read_csr(CAVM_SSOW_VHWSX_WQP(index));
		vhws->links.u = cavm_remote_read_csr(CAVM_SSOW_VHWSX_LINKS(index));
		vhws->pendtag.u = cavm_remote_read_csr(CAVM_SSOW_VHWSX_PENDTAG(index));
		vhws->pendwqp.u = cavm_remote_read_csr(CAVM_SSOW_VHWSX_PENDWQP(index));
	}
}

/* Display the SSO list fields. */
static void display_list(int name_idx, int num_idx,
		int valid, int has_one, int head, int tail)
{
	assert(name_idx < SSO_LIST_TYPE_MAX);
	printf("%s", sso_list_names[name_idx]);
	if (num_idx >= 0)
		printf(" %d", num_idx);
	printf(": ");
	printf("head=%d(0x%x) tail=%d(0x%x)", head, head, tail, tail);
	if (valid) {
		if (has_one)
			printf(" One element");
		else
			printf(" Multiple elements");
	} else
		printf(" Empty");
	printf("\n");
}

/* Set the ientry string index in the sso_list_names array and the argument
 * for this string. */
static int ientry_set_string(void *buffer, int entry_idx, int name_idx, int num_idx)
{
	struct sso_dump_83xx_s *dump;
	struct sso_ientry_s *ient;

	assert(entry_idx < SSO_MAX_ENTRY_NUM);
	assert(name_idx < SSO_LIST_TYPE_MAX);
	dump = (struct sso_dump_83xx_s *)buffer;
	ient = &dump->ient[entry_idx];
	if (ient->name_idx != 0) {
		printf("\nWARNING: Entry %d already on list %s",
				entry_idx,
				sso_list_names[ient->name_idx]);
		if (ient->num_idx >= 0)
			printf(" %d", ient->num_idx);
		printf(", but tried to add it to %s\n",
				sso_list_names[name_idx]);

		return -1;
	}

	ient->name_idx = name_idx;
	ient->num_idx = num_idx;

	return 0;
}

/* Parse the SSO list fields and the entries used by this list. */
static void display_list_and_walk(void *buffer, int name_idx, int num_idx,
		int valid, int has_one, int head, int tail)
{
	struct sso_dump_83xx_s *dump;

	assert(name_idx < SSO_LIST_TYPE_MAX);
	dump = (struct sso_dump_83xx_s *)buffer;
	display_list(name_idx, num_idx, valid, has_one, head, tail);
	if (!valid)
		return;
	if (has_one) {
		ientry_set_string(dump, head, name_idx, num_idx);
		return;
	}

	while (head != tail) {
		ientry_set_string(dump, head, name_idx, num_idx);
		head = dump->ient[head].links.s.prev_index;
	}
	ientry_set_string(dump, tail, name_idx, num_idx);
}

/* Show the free list structure. Mark the entries used by free list.
 *
 * TODO: Make function for CN9XXX
 */
static void sso_free_list_show_83xx(struct sso_dump_83xx_s *dump)
{
	int index;
	int end_idx;
	int cur[SSO_IPL_LIST_NUM];

	printf("Free List: qnum_head=%d, qnum_tail=%d\n",
			dump->ipl_free[0].s.qnum_head,
			dump->ipl_free[0].s.qnum_tail);
	for (index = 0; index < SSO_IPL_LIST_NUM; index++) {
		cur[index] = dump->ipl_free[index].s.queue_head;
		printf("Free List%d: valid:%d, head:%d, tail:%d\n",
				index,
				dump->ipl_free[index].s.queue_val,
				dump->ipl_free[index].s.queue_head,
				dump->ipl_free[index].s.queue_tail);
	}
	printf("\n");

	/* Get the end value for the free list loop. All free list registers
	 * contain the same value for qnum_tail and qnum_head. So use 0
	 * index.*/
	index = (dump->ipl_free[0].s.qnum_tail + (SSO_IPL_LIST_NUM - 1)) % SSO_IPL_LIST_NUM;
	end_idx = dump->ipl_free[index].s.queue_tail;
	/* Set the start index. */
	index = dump->ipl_free[0].s.qnum_head;
	while (1) {
		if (ientry_set_string(dump, cur[index], SSO_LIST_TYPE_FREE, -1))
			break;
		if (cur[index] == end_idx)
			break;
		cur[index] = dump->ient[cur[index]].links.s.prev_index;
		index = (index + 1) % SSO_IPL_LIST_NUM;
	}
}

/* Output the fields for the entry.
 * TODO: Make function for CN9XXX
 */
static void sso_ientry_list_show_83xx(void *buffer)
{
	struct sso_dump_83xx_s *dump;
	struct sso_ientry_s *ient;
	int num;
	int index;

	dump = (struct sso_dump_83xx_s *)buffer;
	num = get_num_entries();
	for (index = 0; index < num; index++) {
		ient = &dump->ient[index];
		printf("Entry %d(%-10s", index, sso_list_names[ient->name_idx]);
		if (ient->num_idx >= 0) {
			printf(" %d", ient->num_idx);
		}
		printf("): tag=%s,0x%08x",
				sso_tag_type_names[ient->tag.s.tt],
				ient->tag.s.tag);
		printf(" wqp=0x%016lx", ient->wqp.s.wqp);
		printf(" next_index=%d", ient->links.s.next_index);
		printf(" fwd_index=%d", ient->links.s.prev_index);
		if (ient->tag.s.tail)
			printf(" tail");
		if (ient->pendtag.s.pend_switch) {
			printf(" pending tag=%s,0x%08x",
					sso_tag_type_names[ient->pendtag.s.pend_tt],
					ient->pendtag.s.pend_tag);
		}
		if (ient->grp.s.nosched)
			printf(" nosched");
		printf("\n");
	}
}

/* Output the fields for each VHWS.
 *
 * TODO: Make function for CN9XXX
 */
static void sso_vhws_show_83xx(void *buffer)
{
	struct sso_dump_83xx_s *dump;
	struct ssow_vhws_s *vhws;
	int num;
	int index;

	dump = (struct sso_dump_83xx_s *)buffer;
	num = get_num_vhws();
	for (index = 0; index < num; index++) {
		vhws = &dump->vhws[index];
		if (vhws->tag.s.tt != SSO_TAG_TYPE_EMPTY) {
			if (ientry_set_string(dump, vhws->tag.s.index, SSO_LIST_TYPE_VHWS, index))
				break;
		}
		printf("VHWS %lu State: tag=%s,0x%08x",
				(long unsigned int)index,
				sso_tag_type_names[vhws->tag.s.tt],
				vhws->tag.s.tag);
		printf(" ggrp=%d", vhws->tag.s.ggrp);
		printf(" wqp=0x%016lx", (long unsigned int)vhws->wqp.s.wqp);
		printf(" index=%d", vhws->tag.s.index);
		if (vhws->tag.s.head)
			printf(" head");
		if (vhws->tag.s.tail)
			printf(" tail");
		if (vhws->pendtag.s.pend_switch) {
			printf(" pend_switch=%d", vhws->pendtag.s.pend_switch);
			printf(" pending tag=%s,0x%08x",
					sso_tag_type_names[vhws->pendtag.s.pend_tt],
					vhws->pendtag.s.pend_tag);
		}
		if (vhws->pendtag.s.pend_desched) {
			printf(" pend_desched=%d", vhws->pendtag.s.pend_desched);
			printf(" pend_nosched=%d", vhws->pendtag.s.pend_nosched);
		}
		if (vhws->pendtag.s.pend_nosched_clr) {
			printf(" pend_nosched_clr=%d", vhws->pendtag.s.pend_nosched_clr);
			printf(" pend_index=%d", vhws->pendtag.s.pend_index);
			printf(" pend_wqp=0x%016lx", (long unsigned int)vhws->pendwqp.s.pend_wqp);
		}
		printf("\n");
	}
}

/* Show the captured information for the 83xx target.
 * TODO: Make function for CN9XXX
 */
static void sso_show_83xx(void *buffer)
{
	struct sso_dump_83xx_s *dump;
	int num;
	int index;

	dump = (struct sso_dump_83xx_s *)buffer;
	sso_free_list_show_83xx(dump);

	num = get_num_queues();
	/* Print out the status for the internal admission queues. */
	for (index = 0; index < num; index++) {
		display_list_and_walk(dump, SSO_LIST_TYPE_INPUT, index,
				dump->sso_iaq[index].s.queue_val,
				dump->sso_iaq[index].s.queue_one,
				dump->sso_iaq[index].s.queue_head,
				dump->sso_iaq[index].s.queue_tail);
	}
	printf("\n");

	/* Print out the status of the deschedule lists. */
	for (index = 0; index < num; index++) {
		display_list_and_walk(dump, SSO_LIST_TYPE_DESCHED, index,
				dump->sso_desched[index].s.queue_val,
				dump->sso_desched[index].s.queue_one,
				dump->sso_desched[index].s.queue_head,
				dump->sso_desched[index].s.queue_tail);
	}
	printf("\n");

	/* Print out the status of the conflicte lists. */
	for (index = 0; index < num; index++) {
		display_list_and_walk(dump, SSO_LIST_TYPE_CONF, index,
				dump->sso_conf[index].s.queue_val,
				dump->sso_conf[index].s.queue_one,
				dump->sso_conf[index].s.queue_head,
				dump->sso_conf[index].s.queue_tail);
	}
	printf("\n");

	/* Print the HWS and VHWS info. */
	num = get_num_hws();
	for (index = 0; index < num; index++) {
		printf("HWS %d: gmid=%d\n", index, dump->sso_hws_gmctl[index].s.gmid);
	}
	printf("\n");
	sso_vhws_show_83xx(dump);
	printf("\n");

	sso_ientry_list_show_83xx(dump);
}

int main(int argc, char *argv[])
{
	struct sso_dump_83xx_s dump;

	/* Open a connection */
	if (cavm_remote_open(CAVM_REMOTE_DEFAULT, 0))
		return -1;

	sso_capture_83xx(&dump);
	sso_show_83xx(&dump);

	cavm_remote_close();

	return 0;
}
