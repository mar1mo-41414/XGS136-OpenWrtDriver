/***********************license start************************************
 * Copyright (c) 2003-2014 Cavium Inc. (support@cavium.com). All rights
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
 *
 *
 * For any questions regarding licensing please contact marketing@cavium.com
 *
 **********************license end**************************************/

#include <inttypes.h>

#include "mrvl-remote-int.h"

typedef struct
{
    uint64_t count;
    uint64_t total;
    uint64_t min;
    uint64_t max;
} time_record_t;

static time_record_t timing_data[TIME_MAX] = {
    [0 ... TIME_MAX-1] = { 0, 0, -1, 0},
};

static const char *TIMING_NAMES[TIME_MAX] = {
    "Open",
    "Close",
    "Read CSR",
    "Write CSR",
    "Read CSR32",
    "Write CSR32",
    "Read memory",
    "Write memory",
    "Get model",
    "Start cores",
    "Stop cores",
    "Get running cores",
    "Get core state",
    "Set core state",
    "Lock",
    "Unlock",
    "Reset",
    "Read CPU register",
    "Write CPU register",
    "Get sample"
};

void timing_update(time_index_t index, uint64_t start_time)
{
    uint64_t delta = timing_get_clock() - start_time;
    timing_data[index].count++;
    timing_data[index].total += delta;
    if (delta < timing_data[index].min)
        timing_data[index].min = delta;
    if (delta > timing_data[index].max)
        timing_data[index].max = delta;
}

void timing_dump(void)
{
    time_index_t t;

    cavm_remote_debug(2, "%-20s %8s %10s %9s %9s %9s\n", "Function Timing",
                        "Calls", "Total(us)", "Avg(us)", "Min(us)", "Max(us)");
    for (t = 0; t < TIME_MAX; t++)
        cavm_remote_debug(2, "%-20s %8" PRIu64 " %10" PRIu64 " %9" PRIu64 " %9" PRIu64 " %9" PRIu64 "\n",
            TIMING_NAMES[t], timing_data[t].count, timing_data[t].total,
            timing_data[t].total / (timing_data[t].count ? timing_data[t].count : 1),
            (timing_data[t].min != -1ull ? timing_data[t].min : 0), timing_data[t].max);

}
