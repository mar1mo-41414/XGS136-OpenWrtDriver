// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2024) Sophos Inc. */

#undef TRACE_SYSTEM
#define TRACE_SYSTEM giu

#if !defined(_GIU_TRACE_H_) || defined(TRACE_HEADER_MULTI_READ)
#define _GIU_TRACE_H_

#include <linux/tracepoint.h>
#include "giu_nic.h"

TRACE_EVENT(refill_retry,
	TP_PROTO(struct agnic_ring *ring),
	TP_ARGS(ring),
	TP_STRUCT__entry(
		__field(u16, q_idx)
		__field(u16, tx_prod_shadow)
		__field(u32, refill_pending)
	),
	TP_fast_assign(
		__entry->q_idx = ring->q_idx;
		__entry->tx_prod_shadow = ring->tx_prod_shadow;
		__entry->refill_pending = ring->refill_pending;
	),
	TP_printk(
		"Q:%u prod:%u pending:%u",
		__entry->q_idx, __entry->tx_prod_shadow,
		__entry->refill_pending
	)
);

TRACE_EVENT(refill_failed,
	TP_PROTO(struct agnic_ring *ring, int num_free),
	TP_ARGS(ring, num_free),
	TP_STRUCT__entry(
		__field(u16, q_idx)
		__field(u16, tx_prod_shadow)
		__field(u32, bp_frag_sz)
		__field(u32, refill_pending)
		__field(int, num_free)
	),
	TP_fast_assign(
		__entry->q_idx = ring->q_idx;
		__entry->tx_prod_shadow = ring->tx_prod_shadow;
		__entry->bp_frag_sz = ring->bp_frag_sz;
		__entry->refill_pending = ring->refill_pending;
		__entry->num_free = num_free;
	),
	TP_printk(
		"Q:%u prod:%u buf_sz:%u pending:%u (num_free:%d)",
		__entry->q_idx, __entry->tx_prod_shadow,
		__entry->bp_frag_sz,
		__entry->refill_pending,
		__entry->num_free
	)
);

#endif /* _GIU_TRACE_H_ */

#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH .
#undef TRACE_INCLUDE_FILE
#define TRACE_INCLUDE_FILE giu_trace

#include <trace/define_trace.h>
