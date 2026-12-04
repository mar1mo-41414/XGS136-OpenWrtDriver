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
 *       notice, this list of conditions anda the following disclaimer.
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
 * Load a file into memory on the OcteonTX
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "mrvl-remote.h"
#include "mrvl-remote-common.h"
#include "mrvl-remote-int.h"

#define DEFAULT_LOAD_ADDR		0x040080000

void usage(const char *argv[])
{
    printf("\n"
           "Usage: %s <address> <file> [secure|kernel]\n"
           "    Load the file into OcteonTX memory at supplied address.\n"
           "\n"
           "    address     Physical memory address to load the file at.\n"
           "\n"
           "    file        Filename to load.\n"
           "\n"
           "    secure      Specify to load data into secure memory.\n"
           "\n"
	   "    kernel      Send the booti command to boot the kernel\n"
	   "                after loading.\n"
	   "\n"
	   "    If the address is 0 then the default load address 0x%x\n"
	   "    will be used.\n"
	   "\n"
           "Example:\n"
           "    The following is equivalent to loading a file at the\n"
           "    bootloader prompt with either fatload or kermit(loadb).\n"
           "\n"
           "    %s 0x100000 passthrough\n"
	   "\n"
	   "    The following will load a Linux kernel image to the\n"
	   "    default address and boot it with the command\n"
	   "    booti \\$fileaddr - \\$fdtcontroladdr\n"
	   "\n"
	   "    %s 0 Image kernel\n"
           "\n", argv[0], DEFAULT_LOAD_ADDR, argv[0], argv[0]);
}

int main(int argc, const char *argv[])
{
    unsigned long long address, cur_address;
    const char *filename = argv[2];
    FILE *infile;
    char *endptr;
    char command[128];

    uint64_t filesize = 0;
    int retval = 0;
    char buffer[65536];

    int is_secure = 0;
    int boot_kernel = 0;

    if (print_help_message(usage, argv, argc) == -1)
        return -1;

    if (argc == 4 && !strcmp(argv[3], "secure"))
    {
        is_secure = 1;
        argc --;
    }
    else if (argc == 4 && !strcmp(argv[3], "kernel"))
    {
	boot_kernel = 1;
	argc--;
    }

    if (argc != 3)
    {
        usage(argv);
        return -1;
    }

    address = strtoll (argv[1], &endptr, 0);
    if(endptr == argv[1])
    {
        printf("Failed to parse the address\n");
        return -1;
    }

    if (address == 0)
	address = DEFAULT_LOAD_ADDR;

    if (cavm_remote_open(CAVM_REMOTE_DEFAULT, 0))
        return -1;

    if (!cavm_remote_mem_access_ok())
    {
        cavm_remote_close();
        printf("ERROR: DRAM not setup, board needs to be booted\n");
        return -1;
    }

    infile = fopen(filename, "r");
    if (infile == NULL)
    {
        perror("Unable to open file");
        cavm_remote_close();
        return -1;
    }

    /* Explicitly lock access to the bus, otherwise this is done for every
    ** read/write, which slows the load way down.
    */
    cavm_remote_lock();

    if (is_secure)
        cavm_remote_set_secure_access(1);

    cur_address = address;
    while (!feof(infile))
    {
        int count = fread(buffer, 1, sizeof(buffer), infile);
        if (count > 0)
        {
            cavm_remote_debug(1, "Loading chunk %x at %llx\n",
			      count, cur_address);
            cavm_remote_write_mem(cur_address, buffer, count);
            cur_address += count;
            filesize += count;
        }
    }
    cavm_remote_unlock();
    fclose(infile);

    if (!is_secure)
    {
	snprintf(command, sizeof(command),
		 "%csetenv fileaddr 0x%llx\nsetenv filesize 0x%lx",
		 21 /* ^U */, address, filesize);
	cavm_remote_send_bootcmd(command, 200);

	if (boot_kernel)
	    cavm_remote_send_bootcmd("booti $fileaddr - $fdtcontroladdr", 200);
    }

    cavm_remote_close();
    return retval;
}

