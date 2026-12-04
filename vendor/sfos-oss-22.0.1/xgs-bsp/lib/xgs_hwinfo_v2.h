/*
 * Copyright (C) 2019 Sophos
 *
 */

#ifndef XGS_HWINFO_V2_H
#define XGS_HWINFO_V2_H

#include <stdint.h>
#include <string.h>
#include <errno.h>

uint32_t crc32_posix_add(uint32_t crc32, const void *buff, size_t len);
uint32_t crc32_posix_end(uint32_t crc32, size_t total_len);
uint32_t crc32_posix(const void *buff, size_t len);
uint32_t crc32_gb(uint32_t crc, const void *buff, size_t len);

/*
 * The Hardware Info Table defines the properties of the system.
 *
 * HWInfo v1 Table (fixed size)
 *
 * 0x0000: uint32_t version	Hardware Info Table version (1.0)
 * 0x0004: uint32_t size	Total size of the table, including the CRC32 (IEEE 802.3)
 * 0x0008: uint32_t jumptab	Offset of key/value table
 * 0x000c: uint32_t keys	Total number of keys in the key/value table
 * NNNNNN:			Key/value jump table and string data
 * (size - 4): uint32_t crc32	CRC32 (same as IEEE 802.3, POSIX cksum, etc)
 *				CRC32("",0) = ~0, CRC32("a",1) = 0x48C279FE
 *
 * HWInfo v2 Table (variable size)
 *
 * 0x0000: uint32_t version	Hardware Info Table version (2.0)
 * 0x0004: uint32_t size	Current size of the data area, excluding CRC32
 * 0x0008: uint32_t limit	Maximum size of the table
 * 0x000c: uint32_t reserved	Unused, set to zero
 * NNNNNN:			Key/value data
 * (size - 4): uint32_t crc32	CRC32 (same as IEEE 802.3, POSIX cksum, etc)
 *				CRC32("",0) = ~0, CRC32("a",1) = 0x48C279FE
 *
 * If the HWInfo table is in the process of being updated, the low bit
 * of version will be set.
 *
 * HWInfo v1 Key/Value Table
 * -------------------------
 *
 *  The key/value table is a set of offsets to ASCIIZ strings which have
 *  been strcmp(3) sorted (yes, please use bsearch(3) on the table).
 *
 *  All keys are guaranteed to be unique.
 *
 * N+0:	uint32_t key_1		Offset to the first key
 * N+4:	uint32_t val_1		Offset to the first value
 * N+8: uint32_t key_2		Offset to the second key
 * N+c: uint32_t val_2		Offset to the second value
 * ...
 *
 * HWInfo v1 Key/Value Table
 * -------------------------
 *
 * Packed UTF8Z strings, ie 'key1\000value1\000key2\000value2\000'
 *
 * Unsorted.
 */

#define __le32_to_cpu(x) (x)
#define __cpu_to_le32(x) (x)

#define XGS_HWINFO_VERSION_2	(('H' << 24) | ('I' << 16) | (2 << 8) | (0 << 1) | 0)	/* Hardware Info Version 2.0 */
#define XGS_HWINFO_VERSION_UPDATING(ver)	((ver) & 1)

#define XGS_HWINFO_VERSION_in(base)	__le32_to_cpu(((uint32_t *)(base))[0])
#define XGS_HWINFO_VERSION_set(base, val)	(((uint32_t *)(base))[0] = __cpu_to_le32(val))

#define XGS_HWINFO_SIZE_in(base)	__le32_to_cpu(((uint32_t *)(base))[1])
#define XGS_HWINFO_V2_LIMIT_in(base)	__le32_to_cpu(((uint32_t *)(base))[2])
#define XGS_HWINFO_CRC32_in(base)	__le32_to_cpu(((uint32_t *)XGS_HWINFO_DATA_END(base))[0])

#define XGS_HWINFO_SIZE_set(base, val)		(((uint32_t *)(base))[1] = __cpu_to_le32(val))

#define XGS_HWINFO_V2_LIMIT_set(base, val)	(((uint32_t *)(base))[2] = __cpu_to_le32(val))
#define XGS_HWINFO_V2_RESERVED_set(base, val)	(((uint32_t *)(base))[3] = __cpu_to_le32(val))

#define XGS_HWINFO_CRC32_set(base, val)	(((uint32_t *)XGS_HWINFO_DATA_END(base))[0] = __cpu_to_le32(val))

#define XGS_HWINFO_DATA_START(base)	((void *)&(((uint32_t *)base)[4]))
#define XGS_HWINFO_DATA_END(base)	((void *)(((char *)(base)) + XGS_HWINFO_SIZE_in(base) - sizeof(uint32_t)))

/* Hardware information database */
static inline void hwinfo_v2_init(void *hwinfo_db, size_t db_len)
{
	memset(hwinfo_db, 0xff, db_len);

	XGS_HWINFO_VERSION_set(hwinfo_db, XGS_HWINFO_VERSION_2 | 1);
	XGS_HWINFO_SIZE_set(hwinfo_db, (4 + 1) * sizeof(uint32_t));
	XGS_HWINFO_V2_LIMIT_set(hwinfo_db, db_len);
	XGS_HWINFO_V2_RESERVED_set(hwinfo_db, 0);
	XGS_HWINFO_CRC32_set(hwinfo_db, 0);
}

static inline void hwinfo_v2_finish(void *hwinfo_db)
{
	uint32_t version;
	uint32_t crc;

	/* Calculate the CRC, assuming the new version
	 */
	XGS_HWINFO_VERSION_set(&version, XGS_HWINFO_VERSION_2);
	crc = crc32_posix_add(0, &version, sizeof(version));
	crc = crc32_posix_add(crc, (char *)hwinfo_db + sizeof(version),
			      XGS_HWINFO_SIZE_in(hwinfo_db) - sizeof(uint32_t) * 2);
	crc = crc32_posix_end(crc, XGS_HWINFO_SIZE_in(hwinfo_db) - sizeof(uint32_t));
	XGS_HWINFO_CRC32_set(hwinfo_db, crc);

	/* Finally, place in the new version ID */
	XGS_HWINFO_VERSION_set(hwinfo_db, XGS_HWINFO_VERSION_2);
}

static inline int hwinfo_v2_set_at(void *hwinfo_db,
				   const char *prefix,
				   const char *key,
				   const char *value)
{
	char *kv_start = XGS_HWINFO_DATA_START(hwinfo_db);
	char *kv_end = XGS_HWINFO_DATA_END(hwinfo_db);
	char *k;
	char *next_k;
	char *v;
	uint32_t version;
	uint32_t matched;
	const unsigned int base_size = sizeof(uint32_t) * (4 + 1);
	int p_len;
	int rv = 0;

	p_len = (prefix && prefix[0]) ? (strlen(prefix) + 1) : 0;

	/* Mark hwinfo as modified (CRC32 invalid) */
	version = XGS_HWINFO_VERSION_in(hwinfo_db);
	if ((version & 1) == 0)
		XGS_HWINFO_VERSION_set(hwinfo_db, version | 1);

	k = kv_start;
	while (*k != 0 && k < kv_end) {
		v = k + strlen(k) + 1;
		next_k = v + strlen(v) + 1;
		if ((prefix) && (strncmp(k, prefix, p_len - 1) == 0) && (k[p_len - 1] == '.') &&
		    (strcmp(&k[p_len], key) == 0))
			matched = 1;
		else
			matched = ((!prefix) && (strcmp(k, key) == 0)) ? 1 : 0;
		if (matched) {
			memmove(k, next_k, kv_end - next_k);
			kv_end -= (next_k - k);
			next_k = k;
		}
		k = next_k;
	}
	kv_end = k;

	if (value && value[0]) {
		int k_len = strlen(key);
		int v_len = strlen(value);

		/* Make sure it'll fit */
		if (XGS_HWINFO_V2_LIMIT_in(hwinfo_db) >=
		    (base_size + (kv_end - kv_start) + p_len + k_len + 1 + v_len + 1 + 1)) {
			if (p_len) {
				memcpy(k, prefix, p_len - 1);
				k += p_len - 1;
				*(k++) = '.';
			}

			memcpy(k, key, k_len + 1);
			k += k_len + 1;
			memcpy(k, value, v_len + 1);
			kv_end += k_len + 1 + p_len + v_len + 1;
			/* Zero-pad */
			*(kv_end++) = 0;
		} else {
			rv = -1;
		}
	}
	*(kv_end++) = 0;

	/* Zero-pad until word aligned */
	while ((kv_end - kv_start) & 3)
		*(kv_end++) = 0;

	if (!*kv_start)
		kv_end = kv_start;

	/* Adjust the size */
	XGS_HWINFO_SIZE_set(hwinfo_db, base_size + (kv_end - kv_start));

	/* Rebuild the key table if opened, crc32 is closed */
	if ((version & 1) == 0)
		hwinfo_v2_finish(hwinfo_db);

	return rv;
}

static inline int hwinfo_v2_set(void *hwinfo_db, const char *key, const char *value)
{
	return hwinfo_v2_set_at(hwinfo_db, NULL, key, value);
}

static inline const char *hwinfo_v2_get(const void *hwinfo_db, const char *key)
{
	char *kv_start = XGS_HWINFO_DATA_START(hwinfo_db);
	char *kv_end = XGS_HWINFO_DATA_END(hwinfo_db);
	char *k;
	char *v;

	k = kv_start;
	while (*k != 0 && k < kv_end) {
		v = k + strlen(k) + 1;
		if (strcmp(k, key) == 0)
			return v;
		k = v + strlen(v) + 1;
	}

	return NULL;
}

static inline const char *hwinfo_v2_key_next(const void *hwinfo_db, void **ptr)
{
	const char *cp;

	if (!*ptr) {
		*ptr = XGS_HWINFO_DATA_START(hwinfo_db);
		return (*ptr >= XGS_HWINFO_DATA_END(hwinfo_db)) ? NULL : *ptr;
	}

	if (*ptr == 0 || *ptr >= XGS_HWINFO_DATA_END(hwinfo_db))
		return NULL;

	/* Skip past current attr/value */
	cp = (char *)(*ptr) + strlen(*ptr) + 1;
	cp += strlen(cp) + 1;

	*ptr = (void *)cp;

	return (*cp) ? cp : NULL;
}

static inline unsigned int hwinfo_v2_avail(const void *hwinfo_db)
{
	return XGS_HWINFO_V2_LIMIT_in(hwinfo_db) - XGS_HWINFO_SIZE_in(hwinfo_db);
}

static inline int hwinfo_v2_load_at(void *hwinfo_db, const void *def, const char *prefix)
{
	uint32_t crc;
	const char *k;

	if (!def)
		return -EFAULT;

	/* Both HWInfo v1 and HWInfo v2 can be loaded in with the same code.
	 * HWInfo v2 drops the key/value table.
	 */
	if ((XGS_HWINFO_VERSION_in(def) & 0xffffff00) != (XGS_HWINFO_VERSION_2 & 0xffffff00))
		return -EINVAL;

	/* hwinfo tables greater than 64k are unsupported
	 */
	if (XGS_HWINFO_SIZE_in(def) < sizeof(uint32_t) || XGS_HWINFO_SIZE_in(def) > 0x10000)
		return -EFBIG;

	/* Verify that the table is consistent */
	crc = crc32_posix(def, XGS_HWINFO_SIZE_in(def) - sizeof(uint32_t));
	if (crc != XGS_HWINFO_CRC32_in(def))
		return -EINVAL;

	/* Only checking? Then don't try to load. */
	if (!hwinfo_db)
		return 0;

	/* Load the old keys into the new table */
	for (k = XGS_HWINFO_DATA_START(def); *k && k < (const char *)XGS_HWINFO_DATA_END(def);) {
		const char *v = k + strlen(k) + 1;

		hwinfo_v2_set_at(hwinfo_db, prefix, k, v);
		k = v + strlen(v) + 1;
	}

	return 0;
}

static inline int hwinfo_v2_load(void *hwinfo_db, const void *def)
{
	return hwinfo_v2_load_at(hwinfo_db, def, NULL);
}

#endif
