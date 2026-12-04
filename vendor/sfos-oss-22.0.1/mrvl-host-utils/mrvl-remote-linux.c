/***********************license start************************************
 * Copyright (c) 2003-2017 Cavium Inc. (support@cavium.com). All rights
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

/**
 * @file
 *
 * Interface to OcteonTX natively under Linux
 */

/* First, so it can be precompiled */
#include "mrvl-remote-glue.h"

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include "mrvl-remote.h"
#include "mrvl-remote-int.h"
#include <errno.h>

/**
 * Called when cavm_remote_open() is called using a remote spec
 * for LINUX.
 *
 * @param remote_spec
 *               String specification of the remote to connect to.
 *
 * @return Zero on success, negative on failure.
 */
static int linux_open(const char *remote_spec)
{
    /* There is nothing as we are on the same board. */
#ifndef __aarch64__
    cavm_remote_debug(-1, "LINUX remote protocol is only supported when running natively on OcteonTX\n");
    return -1;
#else
    return 0;
#endif
}


/**
 * Called when cavm_remote_close() is called.
 */
static void linux_close(void)
{
    //cavm_remote_debug_handler_remove();
}


/**
 * Read a 64bit CSR by mmapping the register address
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 *
 * @return 64bit value of the CSR
 */
static uint64_t linux_read_csr_mmap(uint64_t physical_address)
{
    uint64_t result;
    cavm_remote_map_cookie_t cookie;
    uint64_t *ptr = cavm_remote_map(physical_address, 8, &cookie);
    result = *ptr;
    cavm_remote_unmap(&cookie);
    return result;
}


/**
 * Write a 64bit CSR by mmapping the register address
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 * @param value  Value to write
 */
static void linux_write_csr_mmap(uint64_t physical_address, uint64_t value)
{
    cavm_remote_map_cookie_t cookie;
    uint64_t *ptr = cavm_remote_map(physical_address, 8, &cookie);
    *ptr = value;
    cavm_remote_unmap(&cookie);
}


/**
 * Read a 32bit CSR by mmapping the register address
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 *
 * @return 32bit value of the CSR
 */
static uint32_t linux_read_csr32_mmap(uint64_t physical_address)
{
    uint32_t result;
    cavm_remote_map_cookie_t cookie;
    uint32_t *ptr = cavm_remote_map(physical_address, 4, &cookie);
    result = *ptr;
    cavm_remote_unmap(&cookie);
    return result;
}


/**
 * Write a 32bit CSR by mmapping the register address
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 * @param value  Value to write
 */
static void linux_write_csr32_mmap(uint64_t physical_address, uint32_t value)
{
    cavm_remote_map_cookie_t cookie;
    uint32_t *ptr = cavm_remote_map(physical_address, 4, &cookie);
    *ptr = value;
    cavm_remote_unmap(&cookie);
}


/**
 * Read data from a physical memory address by mmapping the memory address
 *
 * @param buffer_ptr Buffer to put the data in
 * @param physical_address
 *                   Physical address to read from. Bits 63-38 should be zero.
 * @param length     Length to read in bytes
 */
static void linux_read_mem_mmap(void *buffer, uint64_t physical_address,
                                int length)
{
    cavm_remote_map_cookie_t cookie;
    uint8_t *ptr = cavm_remote_map(physical_address, length, &cookie);
    /* Special case some common sizes as IO blocks may only allow certain
        size accesses. Unfortunately memcpy() seem to do silly things, like
        byte copies, for the most common operations */
    if (length == 1)
        *(uint8_t *)buffer = *(uint8_t *)ptr;
    else if (length == 2)
        *(uint16_t *)buffer = *(uint16_t *)ptr;
    else if (length == 4)
        *(uint32_t *)buffer = *(uint32_t *)ptr;
    else if (length == 8)
        *(uint64_t *)buffer = *(uint64_t *)ptr;
    else
        memcpy(buffer,  ptr,  length);
    cavm_remote_unmap(&cookie);
}


/**
 * Write data to a physical memory address by mmapping the memory address
 *
 * @param physical_address
 *                   Physical address to write to. Bits 63-38 should be zero.
 * @param buffer_ptr Buffer containing the data to write
 * @param length     Number of bytes to write
 */
static void linux_write_mem_mmap(uint64_t physical_address, const void *buffer,
                                 int length)
{
    cavm_remote_map_cookie_t cookie;
    uint8_t *ptr = cavm_remote_map(physical_address, length, &cookie);
    /* Special case some common sizes as IO blocks may only allow certain
        size accesses. Unfortunately memcpy() seem to do silly things, like
        byte copies, for the most common operations */
    if (length == 1)
        *(uint8_t *)ptr = *(uint8_t *)buffer;
    else if (length == 2)
        *(uint16_t *)ptr = *(uint16_t *)buffer;
    else if (length == 4)
        *(uint32_t *)ptr = *(uint32_t *)buffer;
    else if (length == 8)
        *(uint64_t *)ptr = *(uint64_t *)buffer;
    else
        memcpy(ptr,  buffer,  length);
    cavm_remote_unmap(&cookie);
}


/**
 * Return the Processor ID of the OcteonTX.
 *
 * @return Processor ID
 */
uint32_t cavm_remote_linux_get_model(void)
{
    /* FIXME */
    return OCTEONTX_CN83XX_PASS1_0;
}


/**
 * Take the cores in the bit vector out of the debug exception.
 *
 * @param start_mask Cores to start
 */
static void linux_start_cores(uint64_t start_mask __attribute__ ((unused)))
{
    /* We only support the profiling debug handler, so cores automatically
        restart */
}


/**
 * Cause the cores in the stop mask to take a debug exception
 *
 * @param stop_mask Cores to stop
 */
static void linux_stop_cores(uint64_t stop_mask)
{
    cavm_remote_debug(1, "Debug handler is unsupported\n");
#if 0
    if (cavm_remote_debug_handler_install(OCTEON_REMOTE_SAVE_HANDLER, 0))
        return;
    cavm_remote_write_csr(CVMX_CIU_DINT, stop_mask);
#endif
}


/**
 * Get a mask where each bit represents a running core. If a core
 * is in the debug exception handler, it's bit will be zero.
 *
 * @return Bit set for every running core
 */
static uint64_t linux_get_running_cores(void)
{
    cavm_rst_pp_reset_t pp_reset;
    cavm_rst_pp_available_t pp_available;
    uint64_t mask;

    pp_reset.u = cavm_remote_read_csr(CAVM_RST_PP_RESET);
    pp_available.u = cavm_remote_read_csr(CAVM_RST_PP_AVAILABLE);

    if (cavm_is_model(OCTEONTX_CN83XX))
    {
        mask = (pp_reset.cn8.rst << 1) | pp_reset.cn8.rst0;
    }
    else
    {
        printf("Only OCTEONTX_CN83XX target is supported.\n");
        exit(1);
    }

    return pp_available.s.present & ~mask;
}

const cavm_remote_funcs_t linux_funcs = {
    .read_csr = linux_read_csr_mmap,
    .write_csr = linux_write_csr_mmap,
    .read_csr32 = linux_read_csr32_mmap,
    .write_csr32 = linux_write_csr32_mmap,
    .read_mem = linux_read_mem_mmap,
    .write_mem = linux_write_mem_mmap,
    .open = linux_open,
    .close = linux_close,
    .get_model = cavm_remote_linux_get_model,
    .start_cores = linux_start_cores,
    .stop_cores = linux_stop_cores,
    .get_running_cores = linux_get_running_cores,
    .lock = cavm_remote_default_lock,
    .unlock = cavm_remote_default_unlock,
};
