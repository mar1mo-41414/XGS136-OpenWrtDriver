/***********************license start************************************
 * Copyright (c) 2003-2018 Cavium Inc. (support@cavium.com). All rights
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
 * Utility to read or write memory over a remote interface
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <getopt.h>
#include <endian.h>
#include <string.h>
#include "mrvl-remote.h"
#include "bdk.h"

#define MAX_CORE_NUM 24

enum {
	CSR_32BIT = 4,
	CSR_64BIT = 8
};

struct csr_rw_options_s
{
    int access_width;
    int do_write;
    int decode;
    uint64_t address;
    uint64_t value;
    int inf_id[4];
    char *reg_name;
};

/* Function prototype from the txcsr API sources. */
const __bdk_csr_db_type_t *__bdk_csr_lookup(const char *name, int inf_id[]);
int bdk_csr_decode(const char *name, uint64_t value, int inf_id[]);

static uint64_t convert_number(const char *str)
{
    unsigned long long result;
    if ((str[0] == '0') && (str[1] == 'x'))
    {
        if (sscanf(str+2, "%llx", &result) != 1)
            result = 0;
    }
    else
    {
        if (sscanf(str, "%lli", &result) != 1)
            result = 0;
    }
    return result;
}

static void usage(char * const *argv)
{
    printf("\n"
           "Usage: %s [-a arg0] [-b arg1] [-c arg2] [-d arg3] [-w width] [-p core_num] [-x] reg_address [value]\n"
           "    Read or write bytes to/from internal register(s).\n"
           "\n"
           "    width       Width of the access. Must be 8 or 4. Default is 8 bytes.\n"
           "    core_num    The core number (0..23) to use to read/write system (AP_*) registers.\n"
           "    reg_address Memory address or register name to read or write.\n"
           "    value       If present, write this value to the address. Otherwise do a read.\n"
           "    arg0..arg3  The arguments to pass for the register name.\n"
           "    -x          Decode the register value, can be used only for the read using register names.\n"
           "\n"
           "\n", argv[0]);
}

static int parse_options(int argc, char * const *argv, struct csr_rw_options_s *csr_rw)
{
    int i;
    int *inf_id;
    char csrdb_path[80];
    const struct option long_options[] =
    {
        {"width", 1, 0, 'w'},
        {"processor", 1, 0, 'p'},
        {"decode", 0, 0, 'x'},
        {"help", 0, 0, 'h'},
        {"version", 0, 0, 'v'},
        {NULL, 0, 0, 0}
    };
    char *reg_name;
    int core;
    const __bdk_csr_db_type_t *db;

    inf_id = csr_rw->inf_id;
    for (i = 0; i < 4; i++)
        inf_id[i] = -1;

    core = 0;
    csr_rw->access_width = CSR_64BIT;
    while (1)
    {
        char option = getopt_long(argc, argv, "a:b:c:d:w:p:xhv", long_options, NULL);
        if (option <= 0)
            break;

        switch (option)
        {
            case 'a':
                inf_id[0] = (int)strtol(optarg, NULL, 0);
                break;
            case 'b':
                inf_id[1] = (int)strtol(optarg, NULL, 0);
                break;
            case 'c':
                inf_id[2] = (int)strtol(optarg, NULL, 0);
                break;
            case 'd':
                inf_id[3] = (int)strtol(optarg, NULL, 0);
                break;
            case 'w':
                csr_rw->access_width = convert_number(optarg);
                if ((csr_rw->access_width != CSR_64BIT) && (csr_rw->access_width != CSR_32BIT))
                {
                    printf("Illegal width. Must be 8 or 4.\n");
                    return -1;
                }
                break;
            case 'p':
                core = (int)strtol(optarg, NULL, 10);
                if ((core < 0) || (core >= MAX_CORE_NUM))
                {
                    printf("Illegal core number. Must be between 0 and 23.\n");
                    return -1;
                }
                break;
            case 'x':
                csr_rw->decode = 1;
                break;
            default:
                usage(argv);
		/* fallthrough */
            case 'v':
                printf("SDK version: %s\n", CAVM_SDK_VERSION_STRING);
                return -1;
        }
    }

    if (optind >= argc)
    {
        usage(argv);
        return -1;
    }

    sprintf(csrdb_path, "%s/csr.db", getenv("TXCSR_PATH"));
    reg_name = argv[optind];
    if ((reg_name[0] == '0') && (reg_name[1] == 'x'))
    {
        /* Use direct memory address. */
        csr_rw->address = convert_number(reg_name);
    }
    else
    {
        if ((reg_name[0] == 'A' && reg_name[1] == 'P' && reg_name[2] == '_') ||
                (reg_name[0] == 'a' && reg_name[1] == 'p' && reg_name[2] == '_'))
        {
            /* This is the system register. */
            csr_rw->address = bdk_sysreg_read(reg_name, inf_id, core, csrdb_path);
        }
        else
        {
            /* Other registers. */
            csr_rw->address = bdk_csr_read_by_name(reg_name, inf_id, csrdb_path);
        }
        db = __bdk_csr_lookup(reg_name, inf_id);
        if (db)
            csr_rw->access_width = db->width;
    }
    csr_rw->reg_name = reg_name;

    if (optind + 1 < argc)
    {
        csr_rw->value = convert_number(argv[optind+1]);
        csr_rw->do_write = 1;
    }

    return 0;
}


/**
 * Main
 *
 * @param argc
 * @param argv
 * @return
 */
int main(int argc, char * const *argv)
{
    struct csr_rw_options_s csr_rw;
    uint64_t val;

    /* Open a connection */
    if (cavm_remote_open(CAVM_REMOTE_DEFAULT, 0))
        return -1;

    /* Parse options routine should be called after remote connection,
     * to get the model of the remote target. */
    memset(&csr_rw, 0, sizeof(csr_rw));
    if (parse_options(argc, argv, &csr_rw))
        return -1;

    /* Determine if we're doing a read or a write */
    if (csr_rw.do_write)
    {
        switch (csr_rw.access_width)
        {
        case CSR_64BIT:
            cavm_remote_write_csr(csr_rw.address, csr_rw.value);
            break;
        case CSR_32BIT:
            cavm_remote_write_csr32(csr_rw.address, csr_rw.value);
            break;
        }
    }
    else
    {
        switch (csr_rw.access_width)
        {
        case CSR_64BIT:
            {
                val = cavm_remote_read_csr(csr_rw.address);
                printf("Address 0x%016llx = 0x%016llx\n",
                        (unsigned long long)csr_rw.address,
                        (unsigned long long)val);
                break;
            }
        case CSR_32BIT:
            {
                uint32_t v = cavm_remote_read_csr32(csr_rw.address);
                printf("Address 0x%016llx = 0x%08x\n",
                        (unsigned long long)csr_rw.address, v);
                val = v;
                break;
            }
        }

        if (csr_rw.decode)
            bdk_csr_decode(csr_rw.reg_name, val, csr_rw.inf_id);
    }
    cavm_remote_close();

    return 0;
}
