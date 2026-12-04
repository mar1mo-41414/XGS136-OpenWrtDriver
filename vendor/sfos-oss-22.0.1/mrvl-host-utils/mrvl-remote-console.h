/*
 * Copyright (C) 2019 Marvell International Ltd.
 *
 * SPDX-License-Identifier:     BSD-3-Clause
 * https://spdx.org/licenses
 */
#ifndef __CAVM_REMOTE_CONSOLE_H__
#define __CAVM_REMOTE_CONSOLE_H__

/* Address of console nexus data structure */
#define NS_CONSOLE_NEXUS_BASE		0x70000000
#define NS_CONSOLE_NEXUS_BASE_F95N 	0x40000000
#define NS_CONSOLE_NEXUS_SIZE		0x100

/*
 * Most of the following comes from serial_octeontx_pcie_console.h in
 * U-Boot.
 */

/** CONSOLE! converted to little-endian */
#define OCTEONTX_PCIE_CONSOLE_MAGIC		0x21454C4F534E4F43

/** CONDSCR! converted to little-endian */
#define OCTEONTX_PCIE_CONSOLE_NEXUS_MAGIC	0x21524353444E4F43

#define OCTEONTX_PCIE_CONSOLE_MAJOR		1
#define OCTEONTX_PCIE_CONSOLE_MINOR		0

#define TURN_HOST				0
#define TURN_TARGET				1

/** Maximum number of supported consoles */
#define OCTEONTX_PCIE_MAX_CONSOLES		16

/** Set if writes should not block if the buffer is full */
#define OCTEONTX_PCIE_CONSOLE_FLAG_NONBLOCK	BIT(0)

/** Set if the PCIE console cannot be shared */
#define OCTEONTX_PCIE_CONSOLE_FLAG_EXCLUSIVE	BIT(1)

#define OCTEONTX_PCIE_CONSOLE_NAME_LEN		16

#define OCTEONTX_PCIE_CONSOLE_NAME		"U-Boot"

#define OCTEONTX_PCIE_CONSOLE_OWNER_UNUSED	0
#define OCTEONTX_PCIE_CONSOLE_OWNER_UBOOT	1

/**
 * Use Peterson's algorithm since atomics aren't supported by
 * most PCIe hosts (i.e. X86)
 *
 * @param	turn		Set to whoever is modifying it
 * @param	host_lock	Set if the host has it
 * @param	target_lock	Set if the target has it
 * @param	pad		padding
 *
 * NOTE: This data structure is 64-bits for endian purposes and alignment.
 */
struct octeontx_pcie_lock {
#ifdef __LITTLE_ENDIAN
	uint8_t		turn;
	uint8_t		host_lock;
	uint8_t		target_lock;
	uint8_t		pad[5];
#else
	uint8_t		pad[5];
	uint8_t		target_lock;
	uint8_t		host_lock;
	uint8_t		turn;
#endif
};

/**
 * Structure that defines a single console.
 *
 * Note: when read_index == write_index, the buffer is empty.
 * The actual usable size  of each console is console_buf_size -1;
 *
 * There are two different types of locks.  pcie_lock is for locking
 * between the host and target.  excl_lock should always be acquired
 * before pcie_lock is acquired and released after pcie_lock is released.
 *
 * excl_lock is a spinlock held between different tasks, such as u-boot
 * and atf or the atf and the Linux kernel.  It should be held whenever
 * any of the indices are changed or when the pcie_lock is held.
 *
 * @param magic		console magic number OCTEONTX_PCIE_CONSOLE_MAGIC
 * @param name		name assigned to the console, i.e. "ATF" or "U-Boot"
 * @param flags		flags associated with console, see
 *			OCTEONTX_PCIE_CONSOLE_FLAG_...
 * @param owner_id		owning task id of last user, 0 if unused.
 * @param input_buf_size	Input buffer size in bytes
 * @param output_buf_size	Output buffer size in bytes
 * @param input_base_addr	Base address of input buffer
 * @param input_read_index	index target begins reading data from
 * @param input_write_index	index host starts writing from
 * @param output_base_addr	Base address of output buffer
 * @param host_console_connected	non-zero if host console is connected
 * @param output_read_index	index host reads from
 * @param output_write_index	index target writes to
 * @param pcie_lock		lock held whenever the indices are updated
 *				using Peterson's algorithm.  Use
 *				octeontx_pcie_target_lock() and
 *				octeontx_pcie_target_unlock() to lock and
 *				unlock this data structure.
 * @param user			User-defined pointer
 *				(octeontx_pcie_console_priv *) for U-Boot
 * @param excl_lock		cpu core lock.  This lock should be held
 *				whenever this data structure is updated by
 *				the target since it can be shared by multiple
 *				targets.
 * @param pad			pads header to 128 bytes
 *
 * Typically the input and output buffers immediately follow this data
 * structure, however, this is not a requirement.
 *
 * Note that the host_console_connected and output_read_index MUST be
 * next to each other and should be 64-bit aligned. This is due to the
 * fact that if the output buffer fills up and no host is connected that
 * the read pointer must be modified atomically in case the host should
 * connect within that window.
 */
struct octeontx_pcie_console {
	uint64_t		magic;
	char			name[OCTEONTX_PCIE_CONSOLE_NAME_LEN];
#ifdef __LITTLE_ENDIAN
	uint32_t		flags;
	uint32_t		owner_id;
	uint32_t		input_buf_size;
	uint32_t		output_buf_size;
	uint64_t		input_base_addr;
	uint32_t		input_read_index;
	uint32_t		input_write_index;
	uint64_t		output_base_addr;
	uint32_t		host_console_connected;
	uint32_t		output_read_index;
	uint32_t		output_write_index;
	uint32_t		excl_lock;
	void			*user;
	struct octeontx_pcie_lock	pcie_lock;
#else
	uint32_t		owner_id;
	uint32_t		flags;
	uint32_t		output_buf_size;
	uint32_t		input_buf_size;
	uint64_t		input_base_addr;
	uint32_t		input_write_index;
	uint32_t		input_read_index;
	uint64_t		output_base_addr;
	uint32_t		output_read_index;
	uint32_t		host_console_connected;
	uint32_t		excl_lock;
	uint32_t		output_write_index;
	void			*user;
	uint32_t		pad0;
	struct octeontx_pcie_lock	pcie_lock;
#endif
	uint32_t		pad[8];
} __attribute__((packed));

/**
 * This is the main container structure that contains all the information
 * about all PCI consoles.  The address of this structure is passed to
 * various routines that operation on PCI consoles.
 *
 * @param magic		console descriptor magic number
 * @param major_version	major version of console data structure
 * @param minor_version	minor version of console data structure
 * @param flags		flags applied to all consoles
 * @param num_consoles	number of console data structures available
 * @param excl_lock	lock between cores for this data structure
 * @param in_use	Set if the console is claimed by anyone (shared or not)
 * @param exclusive	bitmap of consoles exclusively used
 * @param pad		padding for header for future versions
 * @param console_addr	array of addresses for each console, 0 if unavailable.
 *
 * Note that in_use and exclusive need to be next to each other and that
 * they must remain in the same cacheline due to the need for atomic operations.
 */
struct octeontx_pcie_console_nexus {
#ifdef __LITTLE_ENDIAN
	uint64_t	magic;
	uint8_t		major_version;
	uint8_t		minor_version;
	uint8_t		flags;
	uint8_t		num_consoles;
	uint32_t	excl_lock;
	uint32_t	in_use;
	uint32_t	exclusive;
#else
	uint64_t	magic;
	uint32_t	excl_lock;
	uint8_t		major_version;
	uint8_t		minor_version;
	uint8_t		flags;
	uint8_t		num_consoles;
	uint32_t	exclusive;
	uint32_t	in_use;
#endif
	uint64_t	pad[13];
	/* Starts at offset 128 */
	uint64_t	console_addr[OCTEONTX_PCIE_MAX_CONSOLES];
} __attribute__((packed));

struct cavm_remote_console_handle {
	uint64_t nexus_base;	/** Base address of nexus data structure */
	uint64_t console_base;	/** Base address of console data structure */
	uint64_t rx_buf_addr;	/** host rx, target output */
	uint64_t tx_buf_addr;	/** host tx, target input */
	uint32_t rx_buf_size;
	uint32_t tx_buf_size;
	int cnum;		/** console number */
};

/**
 * This is basically the algorithm that should be called on the PCIe host
 */
void octeontx_pcie_host_lock(struct octeontx_pcie_lock *lock);

/**
 * This is basically the algorithm that should be called on the PCIe host
 */
void octeontx_pcie_host_unlock(struct octeontx_pcie_lock *lock);

#endif /* __CAVM_REMOTE_CONSOLE_H__ */
