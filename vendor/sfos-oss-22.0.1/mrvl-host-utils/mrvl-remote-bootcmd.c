/*
 * Copyright (C) 2019 Marvell International Ltd.
 *
 * SPDX-License-Identifier:     BSD-3-Clause
 * https://spdx.org/licenses
 */

/**
 * @file
 *
 * Send a command to U-Boot
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "mrvl-remote.h"
#include "mrvl-remote-common.h"
#include "mrvl-remote-bootcmd.h"

void usage(const char *argv[])
{
	printf("\nUsage: %s \"[command]\"\n"
	       "Example:\n"
	       "%s \"booti \\$fileaddr - \\$fdtaddr\"\n\n", argv[0], argv[0]);
}

int main(int argc, const char *argv[])
{
	int retval;

	if (print_help_message(usage, argv, argc) == -1)
	    return -1;

	if (argc != 2) {
	    usage(argv);
	    return -1;
	}

	if (cavm_remote_open(NULL, 0))
	    return -1;

	retval = cavm_remote_send_bootcmd(argv[1], 60000);
	if (retval)
	    printf("ERROR sending command to bootloader\n");

	cavm_remote_close();

	return retval;
}
