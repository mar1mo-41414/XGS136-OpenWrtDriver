/***********************license start************************************
 * Copyright (c) 2003-2008 Cavium Inc. (support@cavium.com). All rights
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
#ifndef CAVM_REMOTE_H
#define CAVM_REMOTE_H

/**
 * @file cavm-remote.h
 *
 * Interface to OcteonTX remotely using various transports
 *
 * $Id$
 */

#ifdef	__cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stddef.h>

#define CAVM_SDK_VERSION_STRING "1.1"

#ifndef CAVM_REMOTE_DEFAULT
#define CAVM_REMOTE_DEFAULT NULL
#endif

#define CAVM_XMC_CMD_E_LCKL2 (0x1f)

/**
 * Open a connection to a remote OcteonTX.
 *
 * @param remote_spec
 *               Remote protocol spec to use. If NULL, it will be taken from the
 *               CAVM_REMOTE_PROTOCOL environment variable.
 *
 * @return Zero on success, negative on failure.
 */
int cavm_remote_open(const char *remote_spec, int debug);

/**
 * Close a remote connection created by cavm_remote_open()
 */
void cavm_remote_close(void);

/**
 * Read a CSR from a remote OcteonTX
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 *
 * @return 64bit value of the CSR
 */
uint64_t cavm_remote_read_csr(uint64_t physical_address);

/**
 * Write a CSR on a remote OcteonTX
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 * @param value  Value to write
 */
void cavm_remote_write_csr(uint64_t physical_address, uint64_t value);

/**
 * Read a 32bit CSR from a remote OcteonTX
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 *
 * @return 32bit value of the CSR
 */
uint32_t cavm_remote_read_csr32(uint64_t physical_address);

/**
 * Write a 32bit CSR on a remote OcteonTX
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 * @param value  Value to write
 */
void cavm_remote_write_csr32(uint64_t physical_address, uint32_t value);

/**
 * Read data from a physical memory address.
 *
 * @param buffer_ptr Buffer to put the data in
 * @param physical_address
 *                   Physical address to read from. Bits 63-38 should be zero.
 * @param length     Length to read in bytes
 */
void cavm_remote_read_mem(void *buffer, uint64_t physical_address, int length);

/**
 * Write data to a physical memory address
 *
 * @param physical_address
 *                   Physical address to write to. Bits 63-38 should be zero.
 * @param buffer_ptr Buffer containing the data to write
 * @param length     Number of bytes to write
 */
void cavm_remote_write_mem(uint64_t physical_address, const void *buffer, int length);

/**
 * Determine the byte order mode of a remote Oceton.
 *
 * @return One if OcteonTX is in LE mode.
 */
int cavm_remote_is_le(void);

/**
 * Determine the byte order mode of a remote Oceton memory model.
 *
 * @return One if OcteonTX memory should be accessed is in LE mode.
 */
int cavm_remote_is_mem_le(void);

/**
 * Return non-zero of OcteonTX's memory can be accessed.
 *
 * @return True if memory is configured.
 */
int cavm_remote_mem_access_ok(void);

/**
 * Write a 16 bit value into OcteonTX's memory. This code automatically correct
 * for differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to write to. Bits 63-38 should be zero.
 * @param data   Data to write
 */
void cavm_remote_write_mem16(uint64_t physical_address, uint16_t data);

/**
 * Write a 32 bit value into OcteonTX's memory. This code automatically correct
 * for differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to write to. Bits 63-38 should be zero.
 * @param data   Data to write
 */
void cavm_remote_write_mem32(uint64_t physical_address, uint32_t data);

/**
 * Write a 64 bit value into OcteonTX's memory. This code automatically correct
 * for differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to write to. Bits 63-38 should be zero.
 * @param data   Data to write
 */
void cavm_remote_write_mem64(uint64_t physical_address, uint64_t data);

/**
 * Read a 16 bit value from OcteonTX's memory. This code automatically correct for
 * differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to read from. Bits 63-38 should be zero.
 *
 * @return Data read
 */
uint16_t cavm_remote_read_mem16(uint64_t physical_address);

/**
 * Read a 32 bit value from OcteonTX's memory. This code automatically correct for
 * differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to read from. Bits 63-38 should be zero.
 *
 * @return Data read
 */
uint32_t cavm_remote_read_mem32(uint64_t physical_address);

/**
 * Read a 64 bit value from OcteonTX's memory. This code automatically correct for
 * differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to read from. Bits 63-38 should be zero.
 *
 * @return Data read
 */
uint64_t cavm_remote_read_mem64(uint64_t physical_address);

/**
 * Lock the remote protocol for exclusive access. This is needed
 * if multiple programs might be accessing the same OcteonTX at the
 * same time.
 */
void cavm_remote_lock(void);

/**
 * Unlock the remote protocol for exclusive access. This is needed if multiple
 * programs might be accessing the same OcteonTX at the same time.
 */
void cavm_remote_unlock(void);

/**
 * Return the Processor ID of the OcteonTX. This should be identical
 * to the value found in the COP0 PRID register
 *
 * @return Processor ID
 */
uint32_t cavm_remote_get_model(void) __attribute__ ((pure));


/**
 * Reset a remote OcteonTX. This performs a full chip soft reset.
 *
 * @param stop_core Attempt to stop core 0 from booting, if possible. If the remote
 *                  protocol supports it, core 0 is stopped before executing
 *                  instructions from flash.
 *
 * @return Zero on success, negative on failure.
 */
int cavm_remote_reset(int stop_core);

/**
 * Take the cores in the bit vector out of the debug exception.
 *
 * @param start_mask Cores to start
 */
void cavm_remote_start_cores(uint64_t start_mask);

/**
 * Cause the cores in the stop mask to take a debug exception
 *
 * @param stop_mask Cores to stop
 */
void cavm_remote_stop_cores(uint64_t stop_mask);

/**
 * Get a mask where each bit represents a running core. If a core
 * is in the debug exception handler, it's bit will be zero.
 *
 * @return Bit set for every running core
 */
uint64_t cavm_remote_get_running_cores(void);

/**
 * Switch accessing secure or non-secure world. By default non-secure
 * world should be accessible.
 *
 * @param secure Enable accessing secure world
 *
 * @return True if target has switched to secure accessors
 */
int cavm_remote_set_secure_access(int secure);

/**
 * Wait for u-boot to boot and be waiting for a command.
 *
 * @param wait_time_hundredths
 *               Maximum time to wait
 *
 * @return Zero on success, negative on failure.
 */
int cavm_remote_wait_for_bootloader(int wait_time_hundredths);

/**
 * Send a string to u-boot as a command.
 *
 * @param cmd_str String to send
 * @param wait_hundredths
 *                Time to wait for u-boot to accept the command.
 *
 * @return Zero on success, negative on failure.
 */
int cavm_remote_send_bootcmd(const char *cmd_str, int wait_hundredths);

/**
 * Open a console instance
 *
 * @param	cnum	console number to open, -1 for first in-use console
 * @param	timeout	timeout in milliseconds
 *
 * @return	console handle or NULL if error
 */
void *cavm_remote_open_console(int cnum, int timeout, int force);

/**
 * Closes a console
 *
 * @param	handle	console handle
 *
 * @return	0 for success, -1 on error
 */
int cavm_remote_close_console(void *handle);

/**
 * Wait for u-boot to boot and be waiting for a command.
 *
 * @param wait_time_hundredths
 *               Maximum time to wait
 *
 * @return console number success, negative on failure.
 */
int cavm_remote_wait_for_console(void *handle, int wait_time_ms);

/**
 * Check if a console is valid and optionally connect to it
 *
 * @param	handle		console handle
 * @param	connect		non-zero to connect host to console
 *
 * @return	0 for success, -1 if console is unavailable or invalid
 */
int cavm_remote_check_console(void *handle, int connect, int force);

/**
 * Given a console handle, return the console number
 *
 * @param	handle	console handle
 *
 * @return	console number associated with handle
 */
int cavm_remote_get_console_number(void *handle);

/**
 * Returns the console input buffer size
 *
 * @param	handle	console handle
 *
 * @return	input buffer size in bytes
 */
int cavm_remote_get_console_input_size(void *handle);

/**
 * Returns the console output buffer size
 *
 * @param	handle	console handle
 *
 * @return	output buffer size in bytes
 */
int cavm_remote_get_console_output_size(void *handle);

/**
 * Return the number of bytes available to be read
 *
 * @param	handle	console handle
 *
 * @return	number of bytes available, or -1 on error
 */
int cavm_remote_console_read_avail(void *handle);

/**
 * Read bytes from the console
 *
 * @param	handle		console handle
 * @param	buffer		buffer to read bytes into
 * @param	buf_size	size of buffer
 *
 * @return	Number of bytes read or -1 on error
 */
int cavm_remote_console_read(void *handle, char *buffer, size_t buf_size);

/**
 * Writes bytes to the target console's input buffer
 *
 * @param	handle		console handle
 * @param[in]	buffer		buffer to write
 * @param	size		number of bytes to write
 *
 * @return	number of bytes actually written or -1 on error
 */
int cavm_remote_console_write(void *handle, const char *buffer, size_t size);

#ifdef	__cplusplus
}
#endif

#endif
