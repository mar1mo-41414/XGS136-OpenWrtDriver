/***********************license start************************************
 * Copyright (c) 2003-2009 Cavium Inc. (support@cavium.com). All rights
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

#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

#include <stdio.h>
#include <stdlib.h>

#include "mrvl-remote.h"
#include "mrvl-remote-int.h"

static int lock_fd = -1;

void cavm_remote_default_lock_init(const char *remote_spec)
{
    char lock_file_name[1024] = "\0";

    /* Create the default lockfile name based on the remote spec */
    snprintf(lock_file_name, sizeof(lock_file_name), "/tmp/mrvl-remote-lock-%s", remote_spec);
    lock_fd = open(lock_file_name, O_CREAT|O_WRONLY, 0600);
    if (lock_fd == -1)
    {
        cavm_remote_perror(-1, "%s", lock_file_name);
	exit(1);
    }
}

/**
 * Default lock implementation using a file under /tmp to insure
 * exclusivity.
 */
void cavm_remote_default_lock(void)
{
    CAVM_REMOTE_DEBUG_CALLED();
    if (lock_fd == -1)
    {
        cavm_remote_perror(-1, "lock not initialized");
        exit(1);
    }
    /* Closing the file automatically frees the file lock, so we don't
        need to worry about cleanup after a signal */
    if (lockf(lock_fd, F_LOCK, 0))
    {
        cavm_remote_perror(-1, "%s", "lockf");
        exit(1);
    }
    CAVM_REMOTE_DEBUG_RETURNED();
}


/**
 * Unlock used with the above lock
 */
void cavm_remote_default_unlock(void)
{
    CAVM_REMOTE_DEBUG_CALLED();
    if (lockf(lock_fd, F_ULOCK, 0))
    {
        cavm_remote_perror(-1, "%s", "lockf");
        exit(1);
    }
    CAVM_REMOTE_DEBUG_RETURNED();
}

