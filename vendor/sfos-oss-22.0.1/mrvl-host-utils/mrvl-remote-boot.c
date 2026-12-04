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

/* For asprintf */
#define _GNU_SOURCE

/* First, so it can be precompiled */
#include "mrvl-remote-glue.h"

#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <getopt.h>
#include <libgen.h>
#include <libfdt.h>

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <endian.h>
#include <ctype.h>

#include "mrvl-remote.h"

static void l2c_setup(int sec)
{
    if (cavm_is_model(OCTEONTX_CN8XXX)) {
	cavm_remote_write_csr(CAVM_L2C_ASC_REGIONX_START(0), 0);
	cavm_remote_write_csr(CAVM_L2C_ASC_REGIONX_END(0), 0x3fffff00000);
	cavm_remote_write_csr(CAVM_L2C_ASC_REGIONX_ATTR(0), sec ? 2 : 1);
	cavm_remote_write_csr(CAVM_L2C_WPAR_PPX(0), 0);
	cavm_remote_read_csr(CAVM_L2C_WPAR_PPX(0));
    } else {
	union cavm_ccs_const ccs_const;
	int i;
	cavm_remote_write_csr(CAVM_CCS_ASC_REGIONX_START(0), 0);
	cavm_remote_write_csr(CAVM_CCS_ASC_REGIONX_END(0), 0x3fffff00000);
	cavm_remote_write_csr(CAVM_L2C_ASC_REGIONX_ATTR(0), sec ? 2 : 1);
	ccs_const.u = cavm_remote_read_csr(CAVM_CCS_CONST);
	for (i = 0; i < ccs_const.s.mpar; i++) {
	    cavm_remote_write_csr(CAVM_CCS_MPARX_MASK(i), 0);
	    cavm_remote_read_csr(CAVM_CCS_MPARX_MASK(i));
	}
    }
}

static unsigned __attribute__((const)) l2c_num_tad(void)
{
    if (cavm_is_model(OCTEONTX_CN81XX)) {
        return 1;
    } else if (cavm_is_model(OCTEONTX_CN83XX)) {
        return 4;
    } else if (cavm_is_model(OCTEONTX_CN9XXX)) {
        return 8;
    } else
        __cavm_csr_fatal("num_tad", 0, 0, 0, 0, 0, 0, 0);
    return 0;
}

static void l2c_lock(int sec, uint64_t start, uint64_t len)
{
    cavm_l2c_cbcx_xmc_cmd_t xmc_cmd;
    cavm_l2c_tadx_int_w1c_t l2c_tadx_int_w1c;
    uint64_t aligned_start, aligned_len;
    unsigned i;

    if (cavm_is_model(OCTEONTX_CN9XXX)) {
	union cavm_ccs_tad_ctl tad_ctl;
	uint8_t buffer[CAVM_CACHE_LINE_SIZE];
	/* CN9XXX LLC doesn't support per cache line locking.  Instead we
	 * use CCS_TAD_CTL[frcnalc] as a replacement as any line in the
	 * cache will not be evicted when CCS_TAD_CTL[frcnalc]=1.
	 * Clear frcnalc first.
	 */
	tad_ctl.u = cavm_remote_read_csr(CAVM_CCS_TAD_CTL);
	tad_ctl.s.frcnalc = 0;
	cavm_remote_write_csr(CAVM_CCS_TAD_CTL, tad_ctl.u);

	start &= ~CAVM_CACHE_LINE_MASK;
	len += CAVM_CACHE_LINE_SIZE - 1;
	len &= ~CAVM_CACHE_LINE_MASK;
	/* Read the entire memory space to make sure it will be available
	 * for locking.
	 */
	while (len) {
	    /* read all addresses in the range */
	    cavm_remote_read_mem(buffer, start, sizeof(uint64_t));
	    len -= CAVM_CACHE_LINE_SIZE;
	    start += CAVM_CACHE_LINE_SIZE;
	}
	/* Prevent any cache lines from being evicted from the last level cache.
	 *
	 * NOTE: Be sure to set this back to 0 later!
	 */
	tad_ctl.u = cavm_remote_read_csr(CAVM_CCS_TAD_CTL);
	tad_ctl.s.frcnalc = 1;
	cavm_remote_write_csr(CAVM_CCS_TAD_CTL, tad_ctl.u);
	return;
    }

    aligned_len = len + (start & CAVM_CACHE_LINE_MASK);
    aligned_start = start - (start & CAVM_CACHE_LINE_MASK);
    aligned_len = (aligned_len + CAVM_CACHE_LINE_MASK) & ~CAVM_CACHE_LINE_MASK;

    while (aligned_len)
    {
        do {
            xmc_cmd.u = cavm_remote_read_csr(CAVM_L2C_CBCX_XMC_CMD(0));
        } while (xmc_cmd.s.inuse);

        xmc_cmd.u = 0;
        xmc_cmd.s.cmd = CAVM_XMC_CMD_E_LCKL2;
        xmc_cmd.s.nonsec = !sec;
        xmc_cmd.s.addr = aligned_start;

        cavm_remote_write_csr(CAVM_L2C_CBCX_XMC_CMD(0), xmc_cmd.u);

        aligned_start += CAVM_CACHE_LINE_SIZE;
        aligned_len -= CAVM_CACHE_LINE_SIZE;
    }

    do {
        xmc_cmd.u = cavm_remote_read_csr(CAVM_L2C_CBCX_XMC_CMD(0));
    } while (xmc_cmd.s.inuse);


    /* Mark all bytes of region as dirty */
    void *mem = calloc(len, 1);
    cavm_remote_write_mem(start, mem, len);
    free(mem);

    /* Clean the TAD interrupt/error status */
    l2c_tadx_int_w1c.u = 0;
    l2c_tadx_int_w1c.s.wrdislmc = 1;
    l2c_tadx_int_w1c.s.rddislmc = 1;
    l2c_tadx_int_w1c.s.rdnxm = 1;

    for (i = 0; i < l2c_num_tad(); i++) {
        cavm_remote_write_csr(CAVM_L2C_TADX_INT_W1C(i), l2c_tadx_int_w1c.u);
    }
}

/* Declares type of the vector, used to free this instance */
enum oiov_type {
    OIOV_CONST,
    OIOV_MMAP,
    OIOV_ALLOC,
};

struct oiovec {
    void *oiov_base;
    size_t oiov_len;
    enum oiov_type oiov_type;
};

static size_t oiov_len(const struct oiovec *oiov, unsigned oiovcnt)
{
    size_t len = 0;

    for (; oiovcnt != 0; oiovcnt--, oiov++)
        len += oiov->oiov_len;

    return len;
}

static void oiov_free(const struct oiovec *oiov, unsigned oiovcnt)
{
    for (; oiovcnt != 0; oiovcnt--, oiov++)
        switch (oiov->oiov_type) {
            case OIOV_CONST:
                break;
            case OIOV_MMAP:
                munmap(oiov->oiov_base, oiov->oiov_len);
                break;
            case OIOV_ALLOC:
                free(oiov->oiov_base);
                break;
        }
}

static void oiov_remote_write(struct oiovec *oiov, unsigned oiovcnt, uint64_t pos)
{
    for (; oiovcnt != 0; pos += oiov->oiov_len, oiovcnt--, oiov++)
        cavm_remote_write_mem(pos, oiov->oiov_base, oiov->oiov_len);
}

static int oiov_load_file(const char *name, struct oiovec *oiov)
{
    off_t off;
    void *data;
    int fd = open(name, O_RDONLY);

    if (fd == -1) {
        perror("open");
        return -1;
    }

    off = lseek(fd, 0, SEEK_END);
    if (off == (off_t)-1) {
        perror("lseek");
        close(fd);
        return -1;
    }

    data = mmap(NULL, off, PROT_READ, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        perror("lseek");
        close(fd);
        return -1;
    }

    close(fd);

    oiov->oiov_base = data;
    oiov->oiov_len = off;
    oiov->oiov_type = OIOV_MMAP;

    return 0;
}

struct rom_header {
    char magic[6];
    uint16_t name_len;
    uint32_t file_len;
    char name[0];
};

static int oiov_create_rom_header(const struct oiovec *oiov, unsigned oiovcnt, const char *name, struct oiovec *oiov_hdr)
{
    size_t name_len = strlen(name);
    size_t rom_hdr_len;
    struct rom_header *rom_hdr;

    rom_hdr_len = sizeof(*rom_hdr) + name_len;
    rom_hdr = calloc(1, rom_hdr_len);
    if (!rom_hdr) {
        perror("malloc");
        return -1;
    }

    memcpy(rom_hdr->magic, "ROM-FS", 6);
    rom_hdr->name_len = htole16(name_len);
    rom_hdr->file_len = htole32(oiov_len(oiov, oiovcnt));
    memcpy(rom_hdr->name, name, name_len);

    oiov_hdr->oiov_base = rom_hdr;
    oiov_hdr->oiov_len = rom_hdr_len;
    oiov_hdr->oiov_type = OIOV_ALLOC;

    return 0;
}

struct bdk_header
{
    uint32_t    instruction;    /* Raw instruction for skipping header */
    uint32_t    length;         /* Length of the image, includes header */
    uint64_t    magic;          /* Magic string "OCTEONTX" */
    uint32_t    crc32;          /* CRC32 of image + header. These bytes are zero when calculating the CRC */
    uint32_t    reserved1;      /* Zero, reserved for future use */
    char        name[64];       /* ASCII Image name. Must always end in zero */
    char        version[32];    /* ASCII Version. Must always end in zero */
    uint64_t    reserved[17];   /* Zero, reserved for future use */
};

#if __BYTE_ORDER == __LITTLE_ENDIAN
# define to_le32(x) (x)
#else
# define to_le32(x) \
	((((x) & 0xff000000u) >> 24) | (((x) & 0x00ff0000u) >>  8) | \
	 (((x) & 0x0000ff00u) <<  8) | (((x) & 0x000000ffu) << 24))
#endif

#define HEADER_MAGIC 0x58544e4f4554434fL


static const uint32_t crc32table[256] = {
    to_le32(0x00000000L), to_le32(0x77073096L), to_le32(0xee0e612cL), to_le32(0x990951baL),
    to_le32(0x076dc419L), to_le32(0x706af48fL), to_le32(0xe963a535L), to_le32(0x9e6495a3L),
    to_le32(0x0edb8832L), to_le32(0x79dcb8a4L), to_le32(0xe0d5e91eL), to_le32(0x97d2d988L),
    to_le32(0x09b64c2bL), to_le32(0x7eb17cbdL), to_le32(0xe7b82d07L), to_le32(0x90bf1d91L),
    to_le32(0x1db71064L), to_le32(0x6ab020f2L), to_le32(0xf3b97148L), to_le32(0x84be41deL),
    to_le32(0x1adad47dL), to_le32(0x6ddde4ebL), to_le32(0xf4d4b551L), to_le32(0x83d385c7L),
    to_le32(0x136c9856L), to_le32(0x646ba8c0L), to_le32(0xfd62f97aL), to_le32(0x8a65c9ecL),
    to_le32(0x14015c4fL), to_le32(0x63066cd9L), to_le32(0xfa0f3d63L), to_le32(0x8d080df5L),
    to_le32(0x3b6e20c8L), to_le32(0x4c69105eL), to_le32(0xd56041e4L), to_le32(0xa2677172L),
    to_le32(0x3c03e4d1L), to_le32(0x4b04d447L), to_le32(0xd20d85fdL), to_le32(0xa50ab56bL),
    to_le32(0x35b5a8faL), to_le32(0x42b2986cL), to_le32(0xdbbbc9d6L), to_le32(0xacbcf940L),
    to_le32(0x32d86ce3L), to_le32(0x45df5c75L), to_le32(0xdcd60dcfL), to_le32(0xabd13d59L),
    to_le32(0x26d930acL), to_le32(0x51de003aL), to_le32(0xc8d75180L), to_le32(0xbfd06116L),
    to_le32(0x21b4f4b5L), to_le32(0x56b3c423L), to_le32(0xcfba9599L), to_le32(0xb8bda50fL),
    to_le32(0x2802b89eL), to_le32(0x5f058808L), to_le32(0xc60cd9b2L), to_le32(0xb10be924L),
    to_le32(0x2f6f7c87L), to_le32(0x58684c11L), to_le32(0xc1611dabL), to_le32(0xb6662d3dL),
    to_le32(0x76dc4190L), to_le32(0x01db7106L), to_le32(0x98d220bcL), to_le32(0xefd5102aL),
    to_le32(0x71b18589L), to_le32(0x06b6b51fL), to_le32(0x9fbfe4a5L), to_le32(0xe8b8d433L),
    to_le32(0x7807c9a2L), to_le32(0x0f00f934L), to_le32(0x9609a88eL), to_le32(0xe10e9818L),
    to_le32(0x7f6a0dbbL), to_le32(0x086d3d2dL), to_le32(0x91646c97L), to_le32(0xe6635c01L),
    to_le32(0x6b6b51f4L), to_le32(0x1c6c6162L), to_le32(0x856530d8L), to_le32(0xf262004eL),
    to_le32(0x6c0695edL), to_le32(0x1b01a57bL), to_le32(0x8208f4c1L), to_le32(0xf50fc457L),
    to_le32(0x65b0d9c6L), to_le32(0x12b7e950L), to_le32(0x8bbeb8eaL), to_le32(0xfcb9887cL),
    to_le32(0x62dd1ddfL), to_le32(0x15da2d49L), to_le32(0x8cd37cf3L), to_le32(0xfbd44c65L),
    to_le32(0x4db26158L), to_le32(0x3ab551ceL), to_le32(0xa3bc0074L), to_le32(0xd4bb30e2L),
    to_le32(0x4adfa541L), to_le32(0x3dd895d7L), to_le32(0xa4d1c46dL), to_le32(0xd3d6f4fbL),
    to_le32(0x4369e96aL), to_le32(0x346ed9fcL), to_le32(0xad678846L), to_le32(0xda60b8d0L),
    to_le32(0x44042d73L), to_le32(0x33031de5L), to_le32(0xaa0a4c5fL), to_le32(0xdd0d7cc9L),
    to_le32(0x5005713cL), to_le32(0x270241aaL), to_le32(0xbe0b1010L), to_le32(0xc90c2086L),
    to_le32(0x5768b525L), to_le32(0x206f85b3L), to_le32(0xb966d409L), to_le32(0xce61e49fL),
    to_le32(0x5edef90eL), to_le32(0x29d9c998L), to_le32(0xb0d09822L), to_le32(0xc7d7a8b4L),
    to_le32(0x59b33d17L), to_le32(0x2eb40d81L), to_le32(0xb7bd5c3bL), to_le32(0xc0ba6cadL),
    to_le32(0xedb88320L), to_le32(0x9abfb3b6L), to_le32(0x03b6e20cL), to_le32(0x74b1d29aL),
    to_le32(0xead54739L), to_le32(0x9dd277afL), to_le32(0x04db2615L), to_le32(0x73dc1683L),
    to_le32(0xe3630b12L), to_le32(0x94643b84L), to_le32(0x0d6d6a3eL), to_le32(0x7a6a5aa8L),
    to_le32(0xe40ecf0bL), to_le32(0x9309ff9dL), to_le32(0x0a00ae27L), to_le32(0x7d079eb1L),
    to_le32(0xf00f9344L), to_le32(0x8708a3d2L), to_le32(0x1e01f268L), to_le32(0x6906c2feL),
    to_le32(0xf762575dL), to_le32(0x806567cbL), to_le32(0x196c3671L), to_le32(0x6e6b06e7L),
    to_le32(0xfed41b76L), to_le32(0x89d32be0L), to_le32(0x10da7a5aL), to_le32(0x67dd4accL),
    to_le32(0xf9b9df6fL), to_le32(0x8ebeeff9L), to_le32(0x17b7be43L), to_le32(0x60b08ed5L),
    to_le32(0xd6d6a3e8L), to_le32(0xa1d1937eL), to_le32(0x38d8c2c4L), to_le32(0x4fdff252L),
    to_le32(0xd1bb67f1L), to_le32(0xa6bc5767L), to_le32(0x3fb506ddL), to_le32(0x48b2364bL),
    to_le32(0xd80d2bdaL), to_le32(0xaf0a1b4cL), to_le32(0x36034af6L), to_le32(0x41047a60L),
    to_le32(0xdf60efc3L), to_le32(0xa867df55L), to_le32(0x316e8eefL), to_le32(0x4669be79L),
    to_le32(0xcb61b38cL), to_le32(0xbc66831aL), to_le32(0x256fd2a0L), to_le32(0x5268e236L),
    to_le32(0xcc0c7795L), to_le32(0xbb0b4703L), to_le32(0x220216b9L), to_le32(0x5505262fL),
    to_le32(0xc5ba3bbeL), to_le32(0xb2bd0b28L), to_le32(0x2bb45a92L), to_le32(0x5cb36a04L),
    to_le32(0xc2d7ffa7L), to_le32(0xb5d0cf31L), to_le32(0x2cd99e8bL), to_le32(0x5bdeae1dL),
    to_le32(0x9b64c2b0L), to_le32(0xec63f226L), to_le32(0x756aa39cL), to_le32(0x026d930aL),
    to_le32(0x9c0906a9L), to_le32(0xeb0e363fL), to_le32(0x72076785L), to_le32(0x05005713L),
    to_le32(0x95bf4a82L), to_le32(0xe2b87a14L), to_le32(0x7bb12baeL), to_le32(0x0cb61b38L),
    to_le32(0x92d28e9bL), to_le32(0xe5d5be0dL), to_le32(0x7cdcefb7L), to_le32(0x0bdbdf21L),
    to_le32(0x86d3d2d4L), to_le32(0xf1d4e242L), to_le32(0x68ddb3f8L), to_le32(0x1fda836eL),
    to_le32(0x81be16cdL), to_le32(0xf6b9265bL), to_le32(0x6fb077e1L), to_le32(0x18b74777L),
    to_le32(0x88085ae6L), to_le32(0xff0f6a70L), to_le32(0x66063bcaL), to_le32(0x11010b5cL),
    to_le32(0x8f659effL), to_le32(0xf862ae69L), to_le32(0x616bffd3L), to_le32(0x166ccf45L),
    to_le32(0xa00ae278L), to_le32(0xd70dd2eeL), to_le32(0x4e048354L), to_le32(0x3903b3c2L),
    to_le32(0xa7672661L), to_le32(0xd06016f7L), to_le32(0x4969474dL), to_le32(0x3e6e77dbL),
    to_le32(0xaed16a4aL), to_le32(0xd9d65adcL), to_le32(0x40df0b66L), to_le32(0x37d83bf0L),
    to_le32(0xa9bcae53L), to_le32(0xdebb9ec5L), to_le32(0x47b2cf7fL), to_le32(0x30b5ffe9L),
    to_le32(0xbdbdf21cL), to_le32(0xcabac28aL), to_le32(0x53b39330L), to_le32(0x24b4a3a6L),
    to_le32(0xbad03605L), to_le32(0xcdd70693L), to_le32(0x54de5729L), to_le32(0x23d967bfL),
    to_le32(0xb3667a2eL), to_le32(0xc4614ab8L), to_le32(0x5d681b02L), to_le32(0x2a6f2b94L),
    to_le32(0xb40bbe37L), to_le32(0xc30c8ea1L), to_le32(0x5a05df1bL), to_le32(0x2d02ef8dL),
};

static uint32_t oiov_crc32(const struct oiovec *oiov, unsigned oiovcnt, uint32_t crc)
{
    size_t i;

    for (; oiovcnt != 0; oiovcnt--, oiov++)
        for (i = 0; i < oiov->oiov_len; i++)
# if __BYTE_ORDER == __LITTLE_ENDIAN
            crc = crc32table[((uint8_t *)oiov->oiov_base)[i] ^ (crc & 0xff)] ^ (crc >> 8);
#else
            crc = crc32table[((uint8_t *)oiov->oiov_base)[i] ^ (crc >> 24)] ^ (crc << 8);
#endif

    return crc;
}

static ssize_t oiov_create_bdk_header(const struct oiovec *oiov, unsigned oiovcnt, const char *name, struct oiovec *oiov_hdr)
{
    size_t bdk_hdr_len;
    struct bdk_header *bdk_hdr;
    uint32_t crc;

    bdk_hdr_len = sizeof(*bdk_hdr);
    bdk_hdr = calloc(1, bdk_hdr_len);
    if (!bdk_hdr) {
        perror("malloc");
        return -1;
    }

    bdk_hdr->instruction = htole32(0x14000040);
    bdk_hdr->length = htole32(bdk_hdr_len + oiov_len(oiov, oiovcnt));
    bdk_hdr->magic = htole64(HEADER_MAGIC);
    /* crc32 will be filled later */
    strncpy(bdk_hdr->name, name, sizeof(bdk_hdr->name) - 1);
    strncpy(bdk_hdr->version, "1.0", sizeof(bdk_hdr->version) - 1);

    oiov_hdr->oiov_base = bdk_hdr;
    oiov_hdr->oiov_len = bdk_hdr_len;
    oiov_hdr->oiov_type = OIOV_ALLOC;

    crc = oiov_crc32(oiov_hdr, 1, 0xffffffff);
    crc = oiov_crc32(oiov, oiovcnt, crc);

    bdk_hdr->crc32 = htole32(~crc);

    return 0;
}

static ssize_t write_file(uint64_t pos, const char *filename)
{
    size_t len;
    int ret;
    struct oiovec oiov[1] = {};

    ret = oiov_load_file(filename, &oiov[0]);
    if (ret < 0)
        return ret;

    len = oiov_len(oiov, 1);
    l2c_lock(1, pos, len);
    oiov_remote_write(oiov, 1, pos);

    return len;
}

static ssize_t write_file_rom_mem(uint64_t pos, void *data, size_t size, const char *romname)
{
    size_t len;
    int ret;
    struct oiovec oiov[2] = {};

    oiov[1].oiov_base = data;
    oiov[1].oiov_len = size;
    oiov[1].oiov_type = OIOV_CONST;

    ret = oiov_create_rom_header(&oiov[1], 1, romname, &oiov[0]);
    if (ret < 0) {
        oiov_free(oiov, 2);
        return ret;
    }

    len = oiov_len(oiov, 2);
    l2c_lock(1, pos, len);
    oiov_remote_write(oiov, 2, pos);

    return len;
}

static ssize_t write_file_rom(uint64_t pos, const char *filename, const char *romname)
{
    size_t len;
    int ret;
    struct oiovec oiov[2] = {};

    ret = oiov_load_file(filename, &oiov[1]);
    if (ret < 0)
        return ret;

    ret = oiov_create_rom_header(&oiov[1], 1, romname, &oiov[0]);
    if (ret < 0) {
        oiov_free(oiov, 2);
        return ret;
    }

    len = oiov_len(oiov, 2);
    l2c_lock(1, pos, len);
    oiov_remote_write(oiov, 2, pos);

    return len;
}

static ssize_t write_file_bdk_rom(uint64_t pos, const char *filename, const char *romname)
{
    size_t len;
    int ret;
    struct oiovec oiov[3] = {};

    ret = oiov_load_file(filename, &oiov[2]);
    if (ret < 0)
        return ret;

    ret = oiov_create_bdk_header(&oiov[2], 1, romname, &oiov[1]);
    if (ret < 0) {
        oiov_free(oiov, 3);
        return ret;
    }

    ret = oiov_create_rom_header(&oiov[1], 2, romname, &oiov[0]);
    if (ret < 0) {
        oiov_free(oiov, 3);
        return ret;
    }

    len = oiov_len(oiov, 3);
    l2c_lock(1, pos, len);
    oiov_remote_write(oiov, 3, pos);

    return len;
}

void *bfdt;
int bfdt_offset;

static int boardcfg_create(void)
{
    size_t size = 4096;
    int ret;

    bfdt = malloc(size);

    ret = fdt_create_empty_tree(bfdt, size);
    if (ret != 0)
    {
        return 1;
    }

    bfdt_offset = fdt_path_offset(bfdt, "/");
    bfdt_offset = fdt_add_subnode(bfdt, bfdt_offset, "cavium,bdk");

    ret = fdt_setprop_string(bfdt, bfdt_offset, "BDK-CONFIG-BOOT-NEXT-STAGE-INIT", "/rom/bl1.bin");
    if (ret != 0)
    {
        return 1;
    }

    ret = fdt_setprop_string(bfdt, bfdt_offset, "BOARD-REVISION", "1.0");
    if (ret != 0)
    {
        return 1;
    }

    ret = fdt_setprop_string(bfdt, bfdt_offset, "BOARD-SERIAL", "0000-1.0-00000");
    if (ret != 0)
    {
        return 1;
    }

    ret = fdt_setprop_string(bfdt, bfdt_offset, "BOARD-MAC-ADDRESS", "0xfb711885e");
    if (ret != 0)
    {
        return 1;
    }

    ret = fdt_setprop_string(bfdt, bfdt_offset, "BOARD-MAC-ADDRESS-NUM", "8");
    if (ret != 0)
    {
        return 1;
    }

    return 0;
}

static const char *get_basename(const char *filename)
{
    const char *p = rindex(filename, '/');

    return p ? p + 1 : filename;
}

static char *get_filename(const char *filename)
{
    const char *p = rindex(filename, '=');

    return p ? strndup(filename, p - filename) : strdup(filename);
}

static const char *get_romname(const char *filename)
{
    const char *p = rindex(filename, '=');

    return p ? p + 1 : get_basename(filename);
}

size_t load_default_images(const char *model, uint64_t pos, char *progname,
			   int nonsecure)
{
    char *lmodel = strdup(model);
    unsigned i;
    char *root = getenv("OCTEONTX_ROOT");
    int free_root = 0;
    char buf[1024];
    size_t buf_len = sizeof(buf);
    ssize_t slen;
    size_t offset = 0;
    const char *soc;

    if (!root) {
        int ret;
        if (index(progname, '/')) {
            ret = asprintf(&root, "%s/../..", dirname(progname));
        } else {
            readlink("/proc/self/exe", buf, sizeof(buf));
            ret = asprintf(&root, "%s/../..", dirname(buf));
        }
        if (ret < 0)
            return ret;
        printf("SDK directory autodetected to '%s'.\n"
               "Please set the OCTEONTX_ROOT environment variable if it is incorrect\n",
               root);
    }

    for (i = 0; lmodel[i]; i++)
        lmodel[i] = tolower(lmodel[i]);

    snprintf(buf, buf_len, "%s/target/bin/init.bin", root);
    slen = write_file(pos + offset, buf);
    if (slen < 0) {
        printf("Error loading file %s!\n", buf);
        offset = -1;
        goto out;
    }
    offset += slen;

    snprintf(buf, buf_len, "%s/target/dtb/%s.dtb", root, lmodel);
    slen = write_file_rom(pos + offset, buf, get_romname(buf));
    if (slen < 0) {
        printf("Error loading file %s!\n", buf);
        return -1;
    }
    offset += slen;

    snprintf(buf, buf_len, "%s/dts/%s-linux.dtb", root, lmodel);
    slen = write_file_rom(pos + offset, buf, get_romname(buf));
    if (slen < 0) {
        printf("Error loading file %s!\n", buf);
        offset = -1;
        goto out;
    }
    offset += slen;

    if (cavm_is_model(OCTEONTX_CN81XX))
        soc = "t81";
    else if (cavm_is_model(OCTEONTX_CN83XX))
        soc = "t83";
    else if (cavm_is_model(OCTEONTX_CN96XX))
	soc = "t96";
    else if (cavm_is_model(OCTEONTX_CNF95XX))
	soc = "f95";
    else if (cavm_is_model(OCTEONTX_CN98XX))
	soc = "t98";
    else if (cavm_is_model(OCTEONTX_LOKI))
	soc = "loki";
    else if (cavm_is_model(OCTEONTX_F95O))
	soc = "f95o";
    else {
        printf("Can't guess image filename for this model\n");
        offset = -1;
        goto out;
    }

    if (nonsecure)
	snprintf(buf, buf_len, "%s/target/images/octeontx-bootfs-uboot-%s.img",
		 root, soc);
    else
	snprintf(buf, buf_len, "%s/target/images/fip-octeontx-bootfs-uboot-%s.img",
		 root, soc);
    slen = write_file_rom(pos + offset, buf, "fip.bin");
    if (slen < 0) {
        printf("Error loading file %s!\n", buf);
        offset = -1;
        goto out;
    }
    offset += slen;

    snprintf(buf, buf_len, "%s/target/bin/bl1.bin", root);
    slen = write_file_bdk_rom(pos + offset, buf, "bl1.bin");
    if (slen < 0) {
        printf("Error loading file %s!\n", buf);
        offset = -1;
        goto out;
    }
    offset += slen;

out:
    if (free_root)
        free(root);

    return offset;
}

void usage(char * const *argv)
{
    printf("\n"
           "Usage: %s -m model -a 0xMAC -n mac-num -r revision -s serial -i init.bin -1 bl1.bin [-f file.bin]...\n"
           "    Remotely boot the board.\n"
           "\n"
           "    model       board model [required]\n"
           "    MAC         mac address as a single hex number [recommended]\n"
           "    mac-num     amount of mac addresses to be used for this board [defaults to 8]\n"
           "    revision    board revision\n"
           "    serial      board serial number\n"
           "    init.bin    init application from BDK\n"
           "    bl1.bin     bl1 file from ATF\n"
           "    file.bin    additional file to be provided to boot the board (see README.boot)\n"
           "\n"
           "    Example: %s -i ../target/bin/init.bin  -f ../target/dtb/ebb8304.dtb -f ../dts/ebb8304-linux.dtb -f ../target/images/fip-octeontx-bootfs-uboot-t83.img=fip.bin -1 ../target/bin/bl1.bin -m EBB8304 -r 1.0 -s 1648-1.0-00030\n"
           "\n"
           "\n", argv[0], argv[0]);
}


int main(int argc, char * const *argv)
{
    int nonsecure = 0;

    /* Open a connection */
    if (cavm_remote_open(CAVM_REMOTE_DEFAULT, 0))
        return -1;

    /* The list of supported board for remote booting. */
    if (!cavm_is_model(OCTEONTX_CN83XX))
    {
        printf("Only OCTEONTX_CN83XX model is supported.\n");
        return -1;
    }

    boardcfg_create();

    int ret;

    /* Explicitly lock access to the bus, otherwise this is done for every
     ** read/write, which allows other accesses in while we are booting the chip.
     ** We want to prevent all access until we are done.
     */
    cavm_remote_lock();

    cavm_rst_pp_reset_t pp_reset;
    int retry_count=0;

retry:
    /* Check to see if all cores in reset, and if so, don't do a soft
     ** reset so we cooperate with the device driver. */
    pp_reset.u = cavm_remote_read_csr(CAVM_RST_PP_RESET);
    if (pp_reset.u != cavm_remote_read_csr(CAVM_RST_PP_AVAILABLE))
    {
        cavm_remote_reset(1);
        usleep(10000);

    }
    else
    {
        printf("All cores in reset, skipping soft reset.\n");
    }

    printf("OcteonTX device id: 0x%x\n", cavm_remote_get_model());

    cavm_remote_set_secure_access(1);

    l2c_setup(1);

#define REMOTE_START 0

    uint64_t pos = REMOTE_START;
    ssize_t slen;
    const char *model = NULL;
    int images_loaded = 0;
    int rst0;

    while (1)
    {
        static const struct option long_options[] =
        {
            {"model", 1, 0, 'm'},
            {"revision", 1, 0, 'r'},
            {"serial", 1, 0, 's'},
            {"init", 1, 0, 'i'},
            {"bl1", 1, 0, '1'},
            {"file", 1, 0, 'f'},
            {"mac", 1, 0, 'a'},
	    {"nonsecure", 0, 0, 'o'},
            {"help", 0, 0, 'h'},
            {"version", 0, 0, 'v'},
            {NULL, 0, 0, 0},
        };

        char *filename;
        const char *romname;
        int option = getopt_long(argc, argv, "m:a:n:r:s:i:f:1:hvo", long_options, NULL);
        if (option <= 0)
            break;
        switch (option)
        {
            case 'm':
                model = optarg;
                ret = fdt_setprop_string(bfdt, bfdt_offset, "BOARD-MODEL", optarg);
                if (ret != 0)
                {
                    printf("Error setting model\n");
                    cavm_remote_unlock();
                    cavm_remote_close();
                    exit(1);
                }
                break;
            case 'a':
                ret = fdt_setprop_string(bfdt, bfdt_offset, "BOARD-MAC-ADDRESS", optarg);
                if (ret != 0)
                {
                    printf("Error setting MAC address\n");
                    cavm_remote_unlock();
                    cavm_remote_close();
                    exit(1);
                }
                break;
            case 'n':
                ret = fdt_setprop_string(bfdt, bfdt_offset, "BOARD-MAC-ADDRESS-NUM", optarg);
                if (ret != 0)
                {
                    printf("Error setting MAC addresses number\n");
                    cavm_remote_unlock();
                    cavm_remote_close();
                    exit(1);
                }
                break;
            case 'r':
                ret = fdt_setprop_string(bfdt, bfdt_offset, "BOARD-REVISION", optarg);
                if (ret != 0)
                {
                    printf("Error setting revision\n");
                    cavm_remote_unlock();
                    cavm_remote_close();
                    exit(1);
                }
                break;
            case 's':
                ret = fdt_setprop_string(bfdt, bfdt_offset, "BOARD-SERIAL", optarg);
                if (ret != 0)
                {
                    printf("Error setting serial\n");
                    cavm_remote_unlock();
                    cavm_remote_close();
                    exit(1);
                }
                break;
            case 'i':
                slen = write_file(pos, optarg);
                if (slen < 0) {
                    printf("Error loading file %s!\n", optarg);
                    cavm_remote_unlock();
                    cavm_remote_close();
                    exit(1);
                }

                pos += slen;
                images_loaded = 1;
                break;
            case '1':
                filename = get_filename(optarg);
                romname = get_romname(optarg);
                slen = write_file_bdk_rom(pos, optarg, get_basename(optarg));
                if (slen < 0) {
                    printf("Error loading file %s!\n", optarg);
                    cavm_remote_unlock();
                    cavm_remote_close();
                    exit(1);
                }

                pos += slen;
                free(filename);
                images_loaded = 1;
                break;
            case 'f':
                filename = get_filename(optarg);
                romname = get_romname(optarg);
                slen = write_file_rom(pos, filename, romname);
                if (slen < 0) {
                    printf("Error loading file %s!\n", optarg);
                    cavm_remote_unlock();
                    cavm_remote_close();
                    exit(1);
                }

                pos += slen;
                free(filename);
                images_loaded = 1;
                break;
	    case 'o':
		nonsecure = !0;
		break;

            default:
                usage(argv);
                /* fallthrough */
            case 'v':
                printf("SDK version: %s\n", CAVM_SDK_VERSION_STRING);
                cavm_remote_unlock();
                cavm_remote_close();
                return -1;
        }
    }

    if (!model) {
        printf("Please specify at least the board model!\n");
        cavm_remote_unlock();
        cavm_remote_close();
        exit(1);
    }

    slen = 0;
    if (!images_loaded)
        slen = load_default_images(model, pos, argv[0], nonsecure);
    if (slen < 0) {
        printf("Error loading file!\n");
        cavm_remote_unlock();
        cavm_remote_close();
        exit(1);
    }

    pos += slen;

    fdt_pack(bfdt);
    slen = write_file_rom_mem(pos, bfdt, fdt_totalsize(bfdt), "boardcfg.dtb");
    if (slen < 0) {
        printf("Error loading file!\n");
        cavm_remote_unlock();
        cavm_remote_close();
        exit(1);
    }

    pos += slen;

    if (cavm_is_model(OCTEONTX_CN83XX))
	cavm_remote_write_csr(CAVM_MIO_BOOT_AP_JUMP, REMOTE_START + 0x100);

    pp_reset.u = cavm_remote_read_csr(CAVM_RST_PP_RESET);
    if (cavm_is_model(OCTEONTX_CN83XX) || cavm_is_model(OCTEONTX_CN9XXX))
    {
        rst0 = pp_reset.u & 0x1;
    }
    else
    {
        printf("Only OCTEONTX_CN83XX and OCTEONTX2 targets are supported.\n");
        exit(1);
    }

    if (rst0)
    {
        printf("Taking core 0 out of reset!\n");
    }
    else
    {
        printf("Starting core 0! (Core 0 already running.)\n");
    }
    cavm_remote_start_cores(1);

    sleep(2);

    pp_reset.u = cavm_remote_read_csr(CAVM_RST_PP_RESET);
    if (cavm_is_model(OCTEONTX_CN83XX) || cavm_is_model(OCTEONTX_CN9XXX))
    {
        rst0 = pp_reset.u & 0x1;
    }
    else
    {
        printf("Only OCTEONTX_CN83XX and OCTEONTX2 targets are supported.\n");
        exit(1);
    }

    if (rst0 != 0) {
        printf("Warning: OcteonTX performed a soft reset!\n");
        if (retry_count < 2) {
            retry_count++;
            goto retry;
        } else {
            printf("Bailing out!\n");
            exit(1);
        }
    }

    cavm_remote_set_secure_access(0);

    cavm_remote_unlock();
    cavm_remote_close();

    return 0;
}
