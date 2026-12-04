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

/* First, so it can be precompiled */
#include "mrvl-remote-glue.h"

#include <stdlib.h>
#include <inttypes.h>
#include <endian.h>
#include <sys/time.h>
#include <stddef.h>
#include <string.h>
#include <unistd.h>
#include "mrvl-remote.h"
#include "mrvl-remote-int.h"
#include "mrvl-remote-bootcmd.h"
#include "mrvl-remote-console.h"

static const cavm_remote_funcs_t *remote_funcs;
cavm_remote_status_t remote_status;

static int lock_count = 0;

/**
 * Lock the remote protocol for exclusive access. This is needed
 * if multiple programs might be accessing the same OcteonTX at the
 * same time.
 */
void cavm_remote_lock(void)
{
    CAVM_REMOTE_DEBUG_CALLED();
    if (!lock_count)
    {
        uint64_t start_time = timing_get_clock();
        if (remote_funcs->lock)
            remote_funcs->lock();
        timing_update(TIME_LOCK, start_time);
    }
    lock_count++;
    CAVM_REMOTE_DEBUG_RETURNED();
}


/**
 * Unlock the remote protocol for exclusive access. This is needed if multiple
 * programs might be accessing the same OcteonTX at the same time.
 */
void cavm_remote_unlock(void)
{
    CAVM_REMOTE_DEBUG_CALLED();
    if (lock_count)
    {
        lock_count--;
        if (lock_count == 0)
        {
            uint64_t start_time = timing_get_clock();
            if (remote_funcs->unlock)
                remote_funcs->unlock();
            timing_update(TIME_UNLOCK, start_time);
        }
    }
    CAVM_REMOTE_DEBUG_RETURNED();
}

/**
 * Determine the byte order mode of a remote Oceton.
 *
 * @return One if OcteonTX is in LE mode.
 */
int cavm_remote_is_le(void)
{
    return remote_status.is_le;
}

/**
 * Determine the byte order mode of a remote Oceton memory model.
 *
 * @return One if OcteonTX memory should be accessed is in LE mode.
 */
int cavm_remote_is_mem_le(void)
{
	return 1; // FIXME
    return remote_status.is_le && remote_status.memory_le;
}

/**
 * Write a 16 bit value into OcteonTX's memory. This code automatically correct
 * for differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to write to. Bits 63-38 should be zero.
 * @param data   Data to write
 */
void cavm_remote_write_mem16(uint64_t physical_address, uint16_t data)
{
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 ", 0x%x", physical_address, (uint32_t)data);
    cavm_remote_lock();
    if (cavm_remote_is_mem_le())
        data = htole16(data);
    else
        data = htobe16(data);
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->write_mem)
	remote_funcs->write_mem(physical_address, &data, sizeof(data));
    timing_update(TIME_WRITE_MEM, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED();
}


/**
 * Write a 32 bit value into OcteonTX's memory. This code automatically correct
 * for differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to write to. Bits 63-38 should be zero.
 * @param data   Data to write
 */
void cavm_remote_write_mem32(uint64_t physical_address, uint32_t data)
{
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 ", 0x%x", physical_address, data);
    cavm_remote_lock();
    if (cavm_remote_is_mem_le())
        data = htole32(data);
    else
        data = htobe32(data);
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->write_mem)
	remote_funcs->write_mem(physical_address, &data, sizeof(data));
    timing_update(TIME_WRITE_MEM, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED();
}


/**
 * Write a 64 bit value into OcteonTX's memory. This code automatically correct
 * for differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to write to. Bits 63-38 should be zero.
 * @param data   Data to write
 */
void cavm_remote_write_mem64(uint64_t physical_address, uint64_t data)
{
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 ", 0x%" PRIx64 "", physical_address, data);
    cavm_remote_lock();
    if (cavm_remote_is_mem_le())
        data = htole64(data);
    else
        data = htobe64(data);
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->write_mem)
	remote_funcs->write_mem(physical_address, &data, sizeof(data));
    timing_update(TIME_WRITE_MEM, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED();
}


/**
 * Read a 16 bit value from OcteonTX's memory. This code automatically correct for
 * differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to read from. Bits 63-38 should be zero.
 *
 * @return Data read
 */
uint16_t cavm_remote_read_mem16(uint64_t physical_address)
{
    uint16_t result;
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 "", physical_address);
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->read_mem)
	remote_funcs->read_mem(&result, physical_address, sizeof(result));
    timing_update(TIME_READ_MEM, start_time);
    if (cavm_remote_is_mem_le())
        result = le16toh(result);
    else
        result = be16toh(result);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED("0x%x", result);
    return result;
}


/**
 * Read a 32 bit value from OcteonTX's memory. This code automatically correct for
 * differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to read from. Bits 63-38 should be zero.
 *
 * @return Data read
 */
uint32_t cavm_remote_read_mem32(uint64_t physical_address)
{
    uint32_t result;
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 "", physical_address);
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->read_mem)
    	remote_funcs->read_mem(&result, physical_address, sizeof(result));
    timing_update(TIME_READ_MEM, start_time);
    if (cavm_remote_is_mem_le())
        result = le32toh(result);
    else
        result = be32toh(result);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED("0x%x", result);
    return result;
}


/**
 * Read a 64 bit value from OcteonTX's memory. This code automatically correct for
 * differences between OcteonTX's endianness and where we are running.
 *
 * @param physical_address
 *               Physical address to read from. Bits 63-38 should be zero.
 *
 * @return Data read
 */
uint64_t cavm_remote_read_mem64(uint64_t physical_address)
{
    uint64_t result;
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 "", physical_address);
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->read_mem)
	remote_funcs->read_mem(&result, physical_address, sizeof(result));
    timing_update(TIME_READ_MEM, start_time);
    if (cavm_remote_is_mem_le())
        result = le64toh(result);
    else
        result = be64toh(result);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED("0x%" PRIx64 "", result);
    return result;
}

/**
 * Read data from a physical memory address.
 *
 * @param buffer_ptr Buffer to put the data in
 * @param physical_address
 *                   Physical address to read from. Bits 63-38 should be zero.
 * @param length     Length to read in bytes
 */
void cavm_remote_read_mem(void *buffer, uint64_t physical_address, int length)
{
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 ", %d", physical_address, length);
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->read_mem)
	remote_funcs->read_mem(buffer, physical_address, length);
    timing_update(TIME_READ_MEM, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED();
}

/**
 * Write data to a physical memory address
 *
 * @param physical_address
 *                   Physical address to write to. Bits 63-38 should be zero.
 * @param buffer_ptr Buffer containing the data to write
 * @param length     Number of bytes to write
 */
void cavm_remote_write_mem(uint64_t physical_address, const void *buffer, int length)
{
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 ", %d", physical_address, length);
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->write_mem)
	remote_funcs->write_mem(physical_address, buffer, length);
    timing_update(TIME_WRITE_MEM, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED();
}

/**
 * Read a CSR from a remote OcteonTX
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 *
 * @return 64bit value of the CSR
 */
uint64_t cavm_remote_read_csr(uint64_t physical_address)
{
    uint64_t result = 0xbadf00d4deadbeef;
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 "", physical_address);
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->read_csr)
	result = remote_funcs->read_csr(physical_address);
    timing_update(TIME_READ_CSR, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED("0x%" PRIx64 "", result);
    return result;
}

/**
 * Write a CSR on a remote OcteonTX
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 * @param value  Value to write
 */
void cavm_remote_write_csr(uint64_t physical_address, uint64_t value)
{
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 ", 0x%" PRIx64 "", physical_address, value);
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->write_csr)
	remote_funcs->write_csr(physical_address, value);
    timing_update(TIME_WRITE_CSR, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED();
}

/**
 * Read a 32bit CSR from a remote OcteonTX
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 *
 * @return 32bit value of the CSR
 */
uint32_t cavm_remote_read_csr32(uint64_t physical_address)
{
    uint32_t result = 0xbaddf00d;
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 "", physical_address);
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->read_csr32)
	result = remote_funcs->read_csr32(physical_address);
    timing_update(TIME_READ_CSR32, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED("0x%x", result);
    return result;
}

/**
 * Write a 32bit CSR on a remote OcteonTX
 *
 * @param physical_address
 *               Physical address of the CSR. Bits 63-49 should be zero.
 * @param value  Value to write
 */
void cavm_remote_write_csr32(uint64_t physical_address, uint32_t value)
{
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64 ", 0x%x", physical_address, value);
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->write_csr32)
	remote_funcs->write_csr32(physical_address^4, value);
    timing_update(TIME_WRITE_CSR32, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED();
}

/**
 * Return the Processor ID of the OcteonTX.
 *
 * @return Processor ID
 */
uint32_t cavm_remote_get_model(void)
{
    if (!remote_status.model)
    {
        uint64_t start_time = timing_get_clock();
	if (remote_funcs->get_model)
		remote_status.model = remote_funcs->get_model();
        timing_update(TIME_GET_MODEL, start_time);
        cavm_remote_debug(1, "OcteonTX model is 0x%x\n", remote_status.model);
    }
    return remote_status.model;
}

/**
 * Close a remote connection created by cavm_remote_open()
 */
void cavm_remote_close(void)
{
    CAVM_REMOTE_DEBUG_CALLED();

    cavm_remote_set_secure_access(0);

    uint64_t start_time = timing_get_clock();
    if (remote_funcs->close)
	remote_funcs->close();
    timing_update(TIME_CLOSE, start_time);

    timing_dump();

    CAVM_REMOTE_DEBUG_RETURNED();
}

/**
 * Reset a remote OcteonTX. This performs a full chip soft reset.
 *
 * @param stop_core Attempt to stop core 0 from booting, if possible. If the remote
 *                  protocol supports it, core 0 is stopped before executing
 *                  instructions from flash.
 *
 * @return Zero on success, negative on failure.
 */
int cavm_remote_reset(int stop_core)
{
    int result = -1;
    CAVM_REMOTE_DEBUG_CALLED();
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->reset)
	result = remote_funcs->reset(stop_core);
    timing_update(TIME_RESET, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED();
    return result;
}

/**
 * Return non-zero of OcteonTX's memory can be accessed.
 *
 * @return True if memory is configured.
 */
int cavm_remote_mem_access_ok(void)
{
	int result = 0;
	CAVM_REMOTE_DEBUG_CALLED();
	if (remote_funcs->is_ready)
		result = remote_funcs->is_ready();
	CAVM_REMOTE_DEBUG_RETURNED("%d", result);
	return result;
}

/**
 * Determine the byte order mode of a remote Oceton.
 *
 * @param core
 *              Core to query for byte order mode.
 * @return One if the core is in LE mode.
 */
static int cavm_remote_core_is_le(int core)
{
    //cavm_remote_debug(-1, "Your OcteonTX model is not yet fully supported, assuming LE mode\n");
    return 1;
}

/**
 * Take the cores in the bit vector out of the debug exception.
 *
 * @param start_mask Cores to start
 */
void cavm_remote_start_cores(uint64_t start_mask)
{
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64, start_mask);
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->start_cores)
	remote_funcs->start_cores(start_mask);
    timing_update(TIME_START_CORES, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED();
}


/**
 * Cause the cores in the stop mask to take a debug exception
 *
 * @param stop_mask Cores to stop
 */
void cavm_remote_stop_cores(uint64_t stop_mask)
{
    CAVM_REMOTE_DEBUG_CALLED("0x%" PRIx64, stop_mask);
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->stop_cores)
	remote_funcs->stop_cores(stop_mask);
    timing_update(TIME_STOP_CORES, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED();
}

/**
 * Get a mask where each bit represents a running core. If a core
 * is in the debug exception handler, it's bit will be zero.
 *
 * @return Bit set for every running core
 */
uint64_t cavm_remote_get_running_cores(void)
{
    uint64_t result = 0;
    CAVM_REMOTE_DEBUG_CALLED();
    cavm_remote_lock();
    uint64_t start_time = timing_get_clock();
    if (remote_funcs->get_running_cores)
	result = remote_funcs->get_running_cores();
    timing_update(TIME_GET_RUNNING_CORES, start_time);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED("0x%" PRIx64, result);
    return result;
}

/**
 * Switch accessing secure or non-secure world. By default non-secure
 * world should be accessible.
 *
 * @param secure Enable accessing secure world
 *
 * @return True if target has switched to secure accessors
 */
int cavm_remote_set_secure_access(int secure)
{
	if (remote_funcs->set_secure_access)
		return remote_funcs->set_secure_access(secure);
	return 0;
}

/**
 * Open a connection to a remote OcteonTX.
 *
 * @param remote_spec
 *               Remote protocol spec to use. If NULL, it will be taken from the
 *               MRVL_REMOTE_PROTOCOL environment variable.
 *
 * @return Zero on success, negative on failure.
 */
int cavm_remote_open(const char *remote_spec, int debug)
{
    int result = 0;

    CAVM_REMOTE_DEBUG_CALLED("\"%s\"", remote_spec ? remote_spec : "NULL");

    if (remote_spec == NULL)
    {
        remote_spec = getenv("MRVL_REMOTE_PROTOCOL");
        if (remote_spec == NULL)
            remote_spec = "PCI";
    }

    if (debug)
        remote_status.debug = debug;
    else
    {
        const char *debugenv = getenv("MRVL_REMOTE_DEBUG");
        if (debugenv)
            remote_status.debug = atoi(debugenv);
    }

    cavm_remote_debug(1, "Remote protocol is %s\n", remote_spec);
    cavm_remote_debug(1, "Remote debug is %d\n", remote_status.debug);
    cavm_remote_debug(1, "Color can be disabled by adding 256 to the debug level\n");

    if (strncasecmp(remote_spec, "PCIE", 4) == 0)
    {
        extern const cavm_remote_funcs_t pcie_funcs;
        remote_funcs = &pcie_funcs;
    }
    else if (strncasecmp(remote_spec, "PCI", 3) == 0)
    {
        extern const cavm_remote_funcs_t pci_funcs;
        remote_funcs = &pci_funcs;
    }
    else if (strncasecmp(remote_spec, "NEVOX", 5) == 0)
    {
        extern const cavm_remote_funcs_t nevox_funcs;
        remote_funcs = &nevox_funcs;
    }
    else if (strcasecmp(remote_spec, "LINUX") == 0)
    {
        extern const cavm_remote_funcs_t linux_funcs;
        remote_funcs = &linux_funcs;
    }
    else if (strncasecmp(remote_spec, "GDB:", 4) == 0)
    {
        extern const cavm_remote_funcs_t gdbremote_funcs;
        remote_funcs = &gdbremote_funcs;
    }
    else
    {
        result = -1;
        cavm_remote_debug(-1, "Illegal OcteonTX remote protocol\n");
    }

    if (result)
    {
        cavm_remote_debug(0, "    Valid protocols for MRVL_REMOTE_PROTOCOL are:\n");
        cavm_remote_debug(0, "        PCIE:<device> - Use PCI/PCIe for <device> (0 is the first Armada)\n");
        cavm_remote_debug(0, "        PCI:<device> - Use PCI/PCIe for <device> (0 is the first OcteonTX)\n");
        cavm_remote_debug(0, "        LINUX - Assume Linux userspace native with direct access\n");
        cavm_remote_debug(0, "        GDB:<name>,<tcp_port> - Use GDB remote protocol to communicate with OcteonTX.\n");
    }
    else
    {
        uint64_t start_time = timing_get_clock();
	if(remote_funcs->open)
		result = remote_funcs->open(remote_spec);
	else
		result = -1;
        timing_update(TIME_OPEN, start_time);
    }

    if (result == 0)
    {
        remote_status.is_le = cavm_remote_core_is_le(0);
        cavm_remote_debug(1, "Remote host is %s\n", cavm_remote_is_le() ? "LE" : "BE");
        cavm_remote_debug(1, "Remote host memory access is %s\n", cavm_remote_is_mem_le() ? "LE" : "BE");
    }

    CAVM_REMOTE_DEBUG_RETURNED("%d", result);
    return result;
}

static uint64_t cavm_remote_bootcmd_base(void)
{
	if (remote_funcs->get_bootcmd_base)
		return remote_funcs->get_bootcmd_base();

	return cavm_is_model(OCTEONTX_CN8XXX) ?
		NS_BOOTCMD_BASE_8XXX : (cavm_is_model(OCTEONTX_CN98XX)
				? NS_BOOTCMD_BASE_98XX
			        : (cavm_is_model(OCTEONTX_CN96XX)
					? NS_BOOTCMD_BASE
					: NS_BOOTCMD_BASE_F95XX));
}

/**
 * Wait for u-boot to boot and be waiting for a command.
 *
 * @param wait_time_ms
 *               Maximum time to wait in milliseconds
 *
 * @return Zero on success, negative on failure.
 */
int cavm_remote_wait_for_bootloader(int wait_time_ms)
{
    uint64_t magic;
    uint32_t owner;
    const uint64_t base = cavm_remote_bootcmd_base();
    uint64_t start_time;

    CAVM_REMOTE_DEBUG_CALLED("%d", wait_time_ms);
    if (!cavm_remote_mem_access_ok()) {
	cavm_remote_debug(1, "No memory access\n");
	CAVM_REMOTE_DEBUG_CALLED("%d", -1);
	return -1;
    }
    cavm_remote_debug(1, "Console base address: 0x%lx\n", base);
    start_time = timing_get_clock();
    do {
	owner = 0;
	magic = cavm_remote_read_mem64(base +
				       offsetof(struct octeontx_pci_io_buf, magic));
	cavm_remote_debug(1, "magic: 0x%lx\n\r", magic);
	if (magic == OCTEONTX_PCI_IO_BUF_MAGIC) {
	    cavm_remote_debug(1, "magic match!\n\r");
	    owner = cavm_remote_read_mem32(base +
					   offsetof(struct octeontx_pci_io_buf,
						    owner));
	    cavm_remote_debug(1, "owner: 0x%x\n\r", owner);
	} else {
	    cavm_remote_debug(1, "magic 0x%lx doesn't match 0x%llx!\n\r",
			      magic, OCTEONTX_PCI_IO_BUF_MAGIC);
	}
	if (owner == OCTEONTX_PCI_IO_BUF_OWNER_HOST)
	    break;
	else
	    cavm_remote_debug(1, "owner 0x%x doesn't match 0x%x\n\r",
			      owner, OCTEONTX_PCI_IO_BUF_OWNER_HOST);

	if (timing_get_clock() - start_time > wait_time_ms * 1000000) {
	    CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
	    return -1;
	}
	usleep(1000);
    } while (1);

    CAVM_REMOTE_DEBUG_RETURNED("%d", 0);
    return 0;
}

/**
 * Send a string to u-boot as a command.
 *
 * @param cmd_str String to send
 * @param wait_hundredths
 *                Time to wait for u-boot to accept the command.
 *
 * @return Zero on success, negative on failure.
 */
int cavm_remote_send_bootcmd(const char *cmd_str, int wait_ms)
{
    const uint64_t base = cavm_remote_bootcmd_base();
    uint32_t len = strlen(cmd_str);

    CAVM_REMOTE_DEBUG_CALLED("\"%s\", %d", cmd_str, wait_ms);
    if (len > OCTEONTX_BOOTCMD_BUF_SIZE - 1) {
	cavm_remote_debug(-1, "Command string too long, max length is: %ld\n",
			  OCTEONTX_BOOTCMD_BUF_SIZE - 1);
	CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
	return -1;
    }

    if (cavm_remote_wait_for_bootloader(wait_ms)) {
	cavm_remote_debug(-1, "Timed out waiting for bootloader command prompt.\n");
	CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
	return -1;
    }

    cavm_remote_lock();
    cavm_remote_write_mem(base + offsetof(struct octeontx_pci_io_buf, data),
			  cmd_str, len);
    cavm_remote_write_mem32(base + offsetof(struct octeontx_pci_io_buf, len),
			    len);
    cavm_remote_write_mem32(base + offsetof(struct octeontx_pci_io_buf, owner),
			    OCTEONTX_PCI_IO_BUF_OWNER_OCTEONTX);

    if (cavm_remote_wait_for_bootloader(wait_ms)) {
	cavm_remote_unlock();
	cavm_remote_debug(-1, "Bootloader did not accept command.\n");
	CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
	return -1;
    }

    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED("%d", 0);
    return 0;
}

/**
 * Reads a field from a remote data structure
 *
 * @param	base	base address
 * @param	type	data structure type
 * @param	field	data structure field name
 *
 * @return	little-endian version of data structure field
 */
#define CAVM_READ_FIELD(_base, _type, _field)				\
({									\
    uint64_t __addr = (_base) + offsetof(_type, _field);		\
    typeof(((_type *)0)->_field) __data = 0;				\
    if (sizeof(__data) == sizeof(uint64_t))				\
	    __data = cavm_remote_read_mem64(__addr);			\
    else if (sizeof(__data) == sizeof(uint32_t))			\
	__data = cavm_remote_read_mem32(__addr);			\
    else if (sizeof(__data) == sizeof(uint16_t))			\
	__data = cavm_remote_read_mem16(__addr);			\
    else if (sizeof(__data) == sizeof(uint8_t))				\
	cavm_remote_read_mem(&__data, __addr, 1);			\
    else								\
	cavm_remote_perror(0, "%s: Invalid field size %d\n", __func__,	\
			   sizeof(__data));				\
    __data;								\
})

/**
 * Writes a field to a remote data structure
 *
 * @param	base	base address
 * @param	type	data structure type
 * @param	field	data structure field name
 * @param	data	data to write
 */
#define CAVM_WRITE_FIELD(_base, _type, _field, _data)			\
do {									\
    uint64_t __addr = (_base) + offsetof(_type, _field);		\
    size_t __size = sizeof(typeof(((_type *)0)->_field));		\
    if (__size == sizeof(uint64_t))					\
	cavm_remote_write_mem64(__addr, (_data));			\
    else if (__size == sizeof(uint32_t))				\
	cavm_remote_write_mem32(__addr, (_data));			\
    else if (__size == sizeof(uint16_t))				\
	cavm_remote_write_mem16(__addr, (_data));			\
    else if (__size == sizeof(uint8_t)) {				\
	uint8_t __d = (_data);						\
	cavm_remote_write_mem(__addr, &__d, 1);				\
    } else								\
	cavm_remote_perror(0, "%s: Invalid field size %d\n", __func__,	\
			   __size);					\
} while (0)

/**
 * Reads a field from the octeontx_pcie_console_nexus data structure
 *
 * @param	base	base address
 * @param	field	field to read
 *
 * @return	little-endian value
 */
#define CAVM_READ_CONSOLE_NEXUS(_base, _field)				\
	CAVM_READ_FIELD((_base), struct octeontx_pcie_console_nexus, _field)

/**
 * Writes a field to the octeontx_pcie_console_nexus data structure
 *
 * @param	base	base address
 * @param	field	field to read
 * @param	data	data to write
 */
#define CAVM_WRITE_CONSOLE_NEXUS(_base, _field, _data)			\
	CAVM_WRITE_FIELD((_base), struct octeontx_pcie_console_nexus,	\
			 _field, (_data))

/**
 * Reads a field from the octeontx_pcie_console data structure
 *
 * @param	base	base address
 * @param	field	field to read
 *
 * @return	little-endian value
 */
#define CAVM_READ_CONSOLE(_base, _field)				\
	CAVM_READ_FIELD((_base), struct octeontx_pcie_console, _field)

/**
 * Wrutes a field to the octeontx_pcie_console data structure
 *
 * @param	base	base address
 * @param	field	field to read
 * @param	data	data to write
 */
#define CAVM_WRITE_CONSOLE(_base, _field, _data)			\
	CAVM_WRITE_FIELD((_base), struct octeontx_pcie_console,		\
			 _field, (_data))

/**
 * Returns the elapsed time in milliseconds since start
 *
 * @param	start	starting time from gettimeofday()
 *
 * @return	Number of milliseconds since start
 */
static long elapsed_time_ms(const struct timeval *start)
{
	struct timeval now;
	long elapsed;

	CAVM_REMOTE_DEBUG_CALLED("%p (%lu, %lu)", start,
				 start->tv_sec, start->tv_usec);
	gettimeofday(&now, NULL);

	elapsed = (now.tv_sec - start->tv_sec) * 1000 +
		    (now.tv_usec - start->tv_usec) / 1000;

	CAVM_REMOTE_DEBUG_RETURNED("%lu", elapsed);

	return elapsed;
}

/**
 * Check if a console is valid and optionally connect to it
 *
 * @param	handle		console handle
 * @param	connect		non-zero to connect host to console
 * @param	force		connect even if already connected
 *
 * @return	0 for success, -1 if console is unavailable or invalid
 */
int cavm_remote_check_console(void *handle, int connect, int force)
{
    struct cavm_remote_console_handle *cons =
		(struct cavm_remote_console_handle *)handle;
    uint64_t magic;
    int connected;
    const uint64_t base = cons->console_base;

    CAVM_REMOTE_DEBUG_CALLED("%p (%d), %d, %d", handle, cons->cnum,
			     connect, force);
    magic = CAVM_READ_CONSOLE(base, magic);
    if (magic != OCTEONTX_PCIE_CONSOLE_MAGIC) {
	cavm_remote_perror(0, "No magic header for console at %#" PRIx64 "\n\r",
			   base);
	CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
	return -1;
    }
    connected = CAVM_READ_CONSOLE(base, host_console_connected);
    if (connected && !force) {
	cavm_remote_perror(0,
			   "Console at %#" PRIx64 " already connected, connected PID: %d\n\r",
			   base, connected);
	CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
	return -1;
    }
    if (connect) {
	cavm_remote_debug(1, "Connecting to console at %#" PRIx64 "\n\r", base);
	CAVM_WRITE_CONSOLE(base, host_console_connected, getpid());
    }

    CAVM_REMOTE_DEBUG_RETURNED("%d", 0);
    return 0;
}

/**
 * Wait for u-boot to boot and be waiting for a command.
 *
 * @param wait_time_hundredths
 *               Maximum time to wait
 *
 * @return console number success, negative on failure.
 */
int cavm_remote_wait_for_console(void *handle, int wait_time_ms)
{
    struct cavm_remote_console_handle *cons =
		(struct cavm_remote_console_handle *)handle;
    uint64_t magic;
    uint8_t ver_maj, ver_min, num_consoles;
    const uint64_t base = cons->nexus_base;
    struct timeval start;
    uint64_t caddr;
    int cnum = cons->cnum;
    uint32_t in_use, last_in_use = 0;

    CAVM_REMOTE_DEBUG_CALLED("%p (%d), %d", handle, cons->cnum,
			     wait_time_ms);
    if (!cavm_remote_mem_access_ok()) {
	CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
	return -1;
    }
    gettimeofday(&start, NULL);
    /* Wait for the nexus to become available */
    do {
	magic = CAVM_READ_CONSOLE_NEXUS(base, magic);
	cavm_remote_debug(1, "nexus magic: 0x%lx\n\r", magic);
	if (magic == OCTEONTX_PCIE_CONSOLE_NEXUS_MAGIC) {
	    cavm_remote_debug(1, "magic match!\n\r");
	    ver_maj = CAVM_READ_CONSOLE_NEXUS(base, major_version);
	    ver_min = CAVM_READ_CONSOLE_NEXUS(base, minor_version);
	    num_consoles = CAVM_READ_CONSOLE_NEXUS(base, num_consoles);

	    if ((ver_maj == OCTEONTX_PCIE_CONSOLE_MAJOR &&
		 ver_min >= OCTEONTX_PCIE_CONSOLE_MINOR) ||
		ver_maj > OCTEONTX_PCIE_CONSOLE_MAJOR) {
		cavm_remote_debug(1, "console version %u.%u supported\n\r",
				  ver_maj, ver_min);
	    } else {
		cavm_remote_debug(-1, "console version %u.%u not supported\n\r",
				  ver_maj, ver_min);
		CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
		return -1;
	    }
	    if (num_consoles == 0) {
		cavm_remote_debug(-1, "No consoles present\n\r");
		CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
		return -1;
	    }
	    if (cnum >= num_consoles) {
		cavm_remote_debug(-1, "Console %d out of range of 0..%d\n\r",
				  cnum, num_consoles - 1);
		CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
		return -1;
	    } else {
		break;
	    }
	} else {
	    cavm_remote_debug(1, "magic 0x%lx doesn't match 0x%llx!\n\r",
			      magic, OCTEONTX_PCI_IO_BUF_MAGIC);
	}
	usleep(10000);
    } while (elapsed_time_ms(&start) < wait_time_ms);

    cavm_remote_debug(1,
		      "Found valid console nexus header with %d consoles\n\r",
		      num_consoles);

    /* Now wait for the console to become available */
    do {
	in_use = CAVM_READ_CONSOLE_NEXUS(base, in_use);
	if (in_use != last_in_use) {
	    cavm_remote_debug(1, "consoles in use: %#x\n\r", in_use);
	    last_in_use = in_use;
	}
	if (!in_use) {
	    usleep(10000);
	    continue;
	}

	if (cnum >= 0) {
	    if (in_use & (1 << cnum)) {
		caddr = CAVM_READ_CONSOLE_NEXUS(base, console_addr[cnum]);
		if (!caddr) {
		    cavm_remote_perror(0, "No console address for console %d\n\r",
				       cnum);
		    CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
		    return -1;
		}
		cons->console_base = caddr;
		cavm_remote_debug(1, "Console %d is available\n\r", cnum);
		cons->cnum = cnum;
		CAVM_REMOTE_DEBUG_RETURNED("%d", cnum);
		return cnum;
	    }
	} else {
	    cnum = __builtin_ffs(CAVM_READ_CONSOLE_NEXUS(base, in_use)) - 1;
	    if (cnum >= 0) {
		caddr = CAVM_READ_CONSOLE_NEXUS(base, console_addr[cnum]);
		if (!caddr) {
		    cavm_remote_perror(0, "No console address for console %d\n\r",
				       cnum);
		    return -1;
		}
		cons->console_base = caddr;
		cons->cnum = cnum;
		cavm_remote_debug(1, "Console %d is available\n\r", cnum);
		CAVM_REMOTE_DEBUG_RETURNED("%d", cnum);
		return cnum;
	    }
	}
    } while (elapsed_time_ms(&start) < wait_time_ms);

    cavm_remote_perror(0, "Timed out waiting for console to become available\n\r");
    CAVM_REMOTE_DEBUG_RETURNED("%d", -1);
    return -1;

}

/**
 * Open a console instance
 *
 * @param	cnum	console number to open, -1 for first in-use console
 * @param	timeout	timeout in milliseconds
 * @param	force	force connection even if already connected (cnum != -1)
 *
 * @return	console handle or NULL if error
 */
void *cavm_remote_open_console(int cnum, int timeout, int force)
{
    struct cavm_remote_console_handle *cons;
    uint64_t base;
    int ret;

    CAVM_REMOTE_DEBUG_CALLED("%d, %d, %d", cnum, timeout, force);

    if (sizeof(pid_t) != sizeof(uint32_t)) {
	cavm_remote_perror(0, "ERROR: Invalid size for PID!\n");
	CAVM_REMOTE_DEBUG_RETURNED("%p", NULL);
	return NULL;
    }

    cons = calloc(sizeof(*cons), 1);
    if (!cons) {
	cavm_remote_perror(0, "Out of memory\n");
	CAVM_REMOTE_DEBUG_RETURNED("%p", cons);
	return cons;
    }

    cons->nexus_base = (cavm_is_model(OCTEONTX_LOKI)
                        ? NS_CONSOLE_NEXUS_BASE_F95N
                        : NS_CONSOLE_NEXUS_BASE);

    cons->cnum = cnum;
    if (cnum < 0)
	force = 0;

    ret = cavm_remote_wait_for_console(cons, timeout);
    if (ret < 0) {
	cavm_remote_perror(0, "Timeout waiting for console\n\r");
	goto error;
    }
    cons->cnum = ret;

    ret = cavm_remote_check_console(cons, 1, force);
    if (ret < 0) {
	cavm_remote_perror(0, "Could not connect to console %d\n\r",
			    cons->cnum);
	goto error;
    }

    base = cons->console_base;
    cons->rx_buf_addr = CAVM_READ_CONSOLE(base, output_base_addr);
    cons->tx_buf_addr = CAVM_READ_CONSOLE(base, input_base_addr);
    cons->rx_buf_size = CAVM_READ_CONSOLE(base, output_buf_size);
    cons->tx_buf_size = CAVM_READ_CONSOLE(base, input_buf_size);

    cavm_remote_unlock();
    cavm_remote_debug(1, "rx buf address: %#" PRIx64 ", size: %u\n\r",
		      cons->rx_buf_addr, cons->rx_buf_size);
    cavm_remote_debug(1, "tx buf address: %#" PRIx64 ", size: %u\n\r",
		      cons->tx_buf_addr, cons->tx_buf_size);

    CAVM_REMOTE_DEBUG_RETURNED("%p", cons);
    return cons;

error:
    cavm_remote_unlock();
    free(cons);
    CAVM_REMOTE_DEBUG_RETURNED("%p", NULL);
    return NULL;
}

/**
 * Closes a console
 *
 * @param	handle	console handle
 *
 * @return	0 for success, -1 on error
 */
int cavm_remote_close_console(void *handle)
{
    struct cavm_remote_console_handle *cons = handle;
    pid_t pid;
    pid_t our_pid = getpid();

    CAVM_REMOTE_DEBUG_CALLED("%p (%d)", handle, cons ? cons->cnum : -1);

    if (!cons) {
	CAVM_REMOTE_DEBUG_RETURNED("%d", 0);
	return 0;
    }

    cavm_remote_lock();
    pid = CAVM_READ_CONSOLE(cons->console_base, host_console_connected);
    if (pid != our_pid && pid != -1)
	cavm_remote_perror(0, "Expected our PID %d but got PID %d for closing\n",
			   our_pid, pid);
    CAVM_WRITE_CONSOLE(cons->console_base, host_console_connected, 0);
    cavm_remote_unlock();
    free(cons);

    return 0;
}

/**
 * Given a console handle, return the console number
 *
 * @param	handle	console handle
 *
 * @return	console number associated with handle
 */
int cavm_remote_get_console_number(void *handle)
{
    struct cavm_remote_console_handle *cons = handle;

    return cons->cnum;
}

static int _cavm_remote_console_free_bytes(size_t buf_size, uint32_t wr_idx,
					   uint32_t rd_idx)
{
    if (rd_idx  >= buf_size || wr_idx >= buf_size) {
	cavm_remote_debug(0,
			  "Error: rd_idx %#x >= buf_size %#lx or wr_idx %#x >= buf_size %#lx\n",
			  rd_idx, buf_size, wr_idx, buf_size);
	return -1;
    }
    if (rd_idx <= wr_idx)
	return buf_size - (wr_idx - (rd_idx - 1));
    else
	return wr_idx - rd_idx - 1;
}

static int _cavm_remote_console_avail_bytes(size_t buf_size,
					    uint32_t wr_idx, uint32_t rd_idx)
{
    if (rd_idx  >= buf_size || wr_idx >= buf_size)
	return -1;

    return buf_size - 1 - _cavm_remote_console_free_bytes(buf_size,
							  wr_idx, rd_idx);
}

/**
 * Returns the console input buffer size
 *
 * @param	handle	console handle
 *
 * @return	input buffer size in bytes
 */
int cavm_remote_get_console_input_size(void *handle)
{
    struct cavm_remote_console_handle *cons = handle;

    return cons->rx_buf_size;
}

/**
 * Returns the console output buffer size
 *
 * @param	handle	console handle
 *
 * @return	output buffer size in bytes
 */
int cavm_remote_get_console_output_size(void *handle)
{
    struct cavm_remote_console_handle *cons = handle;

    return cons->tx_buf_size;
}

/**
 * Return the number of bytes available to be read
 *
 * @param	handle	console handle
 *
 * @return	number of bytes available, or -1 on error
 */
int cavm_remote_console_read_avail(void *handle)
{
    struct cavm_remote_console_handle *cons = handle;
    uint64_t base = cons->console_base;
    int avail;
    uint32_t in_size = CAVM_READ_CONSOLE(base, output_buf_size);
    uint32_t in_wr_idx = CAVM_READ_CONSOLE(base, output_write_index);
    uint32_t in_rd_idx = CAVM_READ_CONSOLE(base, output_read_index);

    CAVM_REMOTE_DEBUG_CALLED("%p (%d)", handle, cons->cnum);

    cavm_remote_debug(1, "%p (%d)", handle, cons->cnum);
    avail = _cavm_remote_console_avail_bytes(in_size, in_wr_idx, in_rd_idx);
    CAVM_REMOTE_DEBUG_RETURNED("%d", avail);
    return avail;
}

/**
 * Read bytes from the console
 *
 * @param	handle		console handle
 * @param	buffer		buffer to read bytes into
 * @param	buf_size	size of buffer
 *
 * @return	Number of bytes read or -1 on error
 */
int cavm_remote_console_read(void *handle, char *buffer, size_t buf_size)
{
    struct cavm_remote_console_handle *cons = handle;
    uint64_t base = cons->console_base;
    uint64_t rx_buf_addr = cons->rx_buf_addr;
    size_t rx_buf_size = cons->rx_buf_size;
    size_t avail, end_size;
    uint32_t rd_idx, wr_idx;
    size_t num_read;
    uint32_t in_use;
    uint64_t magic;

    CAVM_REMOTE_DEBUG_CALLED("%p (%d), %p, %zu", handle,
			     cons->cnum, buffer, buf_size);
    magic = CAVM_READ_CONSOLE_NEXUS(cons->nexus_base, magic);
    in_use = CAVM_READ_CONSOLE_NEXUS(cons->nexus_base, in_use);


    cavm_remote_debug(2, "in_use: %#x, magic: %#" PRIx64 ", excl_lock: %#x\n\r",
		      in_use, magic, CAVM_READ_CONSOLE(base, excl_lock));

    /* Make sure the console is still in use. */
    if (magic != OCTEONTX_PCIE_CONSOLE_NEXUS_MAGIC ||
	!(in_use & 1ULL << cons->cnum)) {
	cavm_remote_debug(1,
			  "Console %d not in use or invalid nexus magic %#" PRIx64 "\n\r",
			  cons->cnum, magic);
	usleep(100000);
	CAVM_REMOTE_DEBUG_RETURNED("%d", 0);
	return 0;
    }

    cavm_remote_lock();

    rd_idx = CAVM_READ_CONSOLE(base, output_read_index);
    wr_idx = CAVM_READ_CONSOLE(base, output_write_index);
    /* Always check magic last! */
    magic = CAVM_READ_CONSOLE(base, magic);
    if (magic != OCTEONTX_PCIE_CONSOLE_MAGIC) {
	cavm_remote_unlock();
	cavm_remote_debug(1,
			  "Console %d not in use or invalid magic %#" PRIx64 "\n\r",
			  cons->cnum, magic);
	usleep(100000);
	CAVM_REMOTE_DEBUG_RETURNED("%d", 0);
	return 0;
    }

    cavm_remote_debug(2, "rd_idx: %#x, wr_idx: %#x\n", rd_idx, wr_idx);
    if (rd_idx == wr_idx) {
	cavm_remote_unlock();
	cavm_remote_debug(2, "Read buffer empty\n");
	CAVM_REMOTE_DEBUG_RETURNED("%d", 0);
	return 0;
    } else if (rd_idx < wr_idx) {
	avail = wr_idx - rd_idx;
	if (avail > buf_size)
	    avail = buf_size;
	cavm_remote_read_mem(buffer, rx_buf_addr + rd_idx, avail);

	rd_idx += avail;
	num_read = avail;
    } else {
	/* Buffer wraps */
	end_size = rx_buf_size - rd_idx;
	if (end_size > buf_size) {
	    cavm_remote_read_mem(buffer, rx_buf_addr + rd_idx, buf_size);
	    num_read = buf_size;
	    rd_idx += buf_size;
	    /* Input buffer is full now */
	} else {
	    /* Read until the end of the buffer */
	    cavm_remote_read_mem(buffer, rx_buf_addr + rd_idx, end_size);
	    num_read = end_size;

	    /* Bytes available is beginning to write index */
	    avail = wr_idx;
	    /* Truncate if needed */
	    if (avail > buf_size - num_read)
		avail = buf_size - num_read;

	    if (avail > 0)
		cavm_remote_read_mem(buffer + num_read, rx_buf_addr,
				     avail);
	    rd_idx = avail;
	    num_read += avail;
	}
    }
    CAVM_WRITE_CONSOLE(base, output_read_index, rd_idx);
    cavm_remote_unlock();

    CAVM_REMOTE_DEBUG_RETURNED("%zu", num_read);
    return num_read;
}

/**
 * Writes bytes to the target console's input buffer
 *
 * @param	handle		console handle
 * @param[in]	buffer		buffer to write
 * @param	size		number of bytes to write
 *
 * @return	number of bytes actually written or -1 on error
 */
int cavm_remote_console_write(void *handle, const char *buffer, size_t size)
{
    struct cavm_remote_console_handle *cons = handle;
    uint64_t base = cons->console_base;
    uint64_t tx_buf_addr = cons->tx_buf_addr;
    ssize_t avail, end_size;
    uint32_t rd_idx, wr_idx, con_buf_size;
    size_t num_written = 0;
    uint32_t offset = 0;
    uint32_t in_use;
    uint64_t magic;

    CAVM_REMOTE_DEBUG_CALLED("%p (%d), %p, %zu", handle, cons->cnum,
			     buffer, size);
    cavm_remote_lock();
    rd_idx = CAVM_READ_CONSOLE(base, input_read_index);
    wr_idx = CAVM_READ_CONSOLE(base, input_write_index);
    in_use = CAVM_READ_CONSOLE_NEXUS(cons->nexus_base, in_use);
    /* Always check magic last */
    magic = CAVM_READ_CONSOLE_NEXUS(cons->nexus_base, magic);
    con_buf_size = cons->tx_buf_size;

    /* Make sure the console is still in use. */
    if (magic != OCTEONTX_PCIE_CONSOLE_NEXUS_MAGIC ||
	!(in_use & 1ULL << cons->cnum)) {
	cavm_remote_unlock();
	cavm_remote_debug(1,
			  "Console %d not in use or invalid nexus magic %#" PRIx64 "\n\r",
			  cons->cnum, magic);
	usleep(100000);
	CAVM_REMOTE_DEBUG_RETURNED("%d", 0);
	return 0;
    }

    magic = CAVM_READ_CONSOLE(base, magic);
    if (magic != OCTEONTX_PCIE_CONSOLE_MAGIC) {
	cavm_remote_unlock();
	cavm_remote_debug(1, "Console %d invalid magic %#" PRIx64 "\n\r",
			  cons->cnum, magic);
	usleep(100000);
	CAVM_REMOTE_DEBUG_RETURNED("%d", 0);
	return 0;
    }

    if (rd_idx == (uint32_t)-1 || wr_idx == (uint32_t)-1) {
	cavm_remote_unlock();
	cavm_remote_debug(1,
			  "Console read pointer %#x or write pointer %#x out of range 0x0..%#x\n",
			  rd_idx, wr_idx, con_buf_size);
	usleep(100000);
	return 0;
    }
    /* Find our free space and truncate what is written if needed */
    avail = _cavm_remote_console_free_bytes(con_buf_size, wr_idx, rd_idx);
    if (avail < 0) {
	cavm_remote_debug(0, "Error: free bytes %#lx < 0\n", avail);
	return -1;
    }
    if (!avail) {
	cavm_remote_debug(1, "Output buffer full\n");
	return 0;
    }
    if (size > avail)
	size = avail;
    cavm_remote_debug(2, "wr: rd_idx: %u, wr_idx: %u, avail: %zu, buf size: %u, size: %zu\n\r",
		      rd_idx, wr_idx, avail, con_buf_size, size);
    if (wr_idx >= rd_idx) {	/* Empty */
	/* Do we wrap? */
	if (wr_idx + size >= con_buf_size) {
	    end_size = con_buf_size - wr_idx;
	    cavm_remote_write_mem(tx_buf_addr + wr_idx, buffer, end_size);
	    size -= end_size;
	    wr_idx = 0;
	    offset += end_size;
	    num_written = end_size;
	}
	if (size) {
	    cavm_remote_write_mem(tx_buf_addr + wr_idx, buffer + offset, size);
	    wr_idx += size;
	    num_written += size;
	}
    } else {
	cavm_remote_write_mem(tx_buf_addr + wr_idx, buffer, size);
	wr_idx += size;
	num_written = size;
    }
    CAVM_WRITE_CONSOLE(base, input_write_index, wr_idx);
    cavm_remote_unlock();
    CAVM_REMOTE_DEBUG_RETURNED("%zu", num_written);
    if (num_written < 0) {
	    cavm_remote_debug(0,
			      "%s: Error: num_written: %#lx, wr_idx: %#x, rd_idx: %#x, size: %#lx. con_buf_size: %#x, offset: %#x, end_size: %#lx, avail: %#lx\n",
			      __func__, num_written, wr_idx, rd_idx, size,
			      con_buf_size, offset, end_size, avail);
    }
    return num_written;
}
