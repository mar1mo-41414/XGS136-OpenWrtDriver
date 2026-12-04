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

/* First, so it can be precompiled */
#include "mrvl-remote-glue.h"

#include <stdio.h>
#include <netdb.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <resolv.h>
#include <sys/time.h>
#include <unistd.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include "mrvl-remote.h"
#include "mrvl-remote-int.h"

#define ULL unsigned long long
#define MAX_MEMORY_TRANSFER_SIZE 1016 /* MDI seems to be limited to 1024 including checksum. */
#define BAD_VALUE 0x0bad0bad0bad0badull
#define CORE_IN_MASK(core, mask) ((mask) & (1ull<<(core)))

typedef enum
{
    GDB_PROTOCOL_BASIC,
    GDB_PROTOCOL_BDI3000,
} gdb_protocol_extension_t;

typedef enum
{
    GDB_CORE_DEAD,      /* Core doesn't exist or can't be accessed */
    GDB_CORE_RESET,     /* Core exists but is in reset */
    GDB_CORE_RUNNING,   /* Core is running code */
    GDB_CORE_STOPPED,   /* Core is stopped and under GDB control */
    GDB_CORE_PAUSED     /* Core should be running, but we stopped it temporarily to issue comamnds */
} gdb_core_state_t;

typedef struct
{
    int sock_fd;            /* Socket for talking to the core */
    gdb_core_state_t state; /* Current core state */
    struct sockaddr_in remote_addr;
} gdb_core_info_t;

static gdb_protocol_extension_t gdb_protocol = GDB_PROTOCOL_BASIC;
static gdb_core_info_t gdb_core[64];

static int do_command(const int core, const char *command, char *response,
                      const int response_size);


/**
 * Used by do_command() to open a socket to the gdb stub on
 * demand. Only core zero connects when open is called, the
 * other cores connect on demand.
 *
 * @param core   Core to create a connection for
 *
 * @return Zero on success, negative on failure.
 */
static int open_connection(int core)
{
    char response[1024];

    gdb_core[core].sock_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (gdb_core[core].sock_fd == -1)
    {
        cavm_remote_perror(-1, "socket");
        return -1;
    }

    /* Set NODELAY so round trip times are reduced */
    int i=1;
    setsockopt(gdb_core[core].sock_fd, IPPROTO_TCP, TCP_NODELAY, &i, 4);

    int status = connect(gdb_core[core].sock_fd, (struct sockaddr *)&gdb_core[core].remote_addr, sizeof(struct sockaddr_in));
    if (status == -1)
    {
        cavm_remote_perror(-1, "connect");
        return -1;
    }
    cavm_remote_debug(2, "Socket for core %d established\n", core);

    /* Send an ACK in case the stub is waiting for one */
    send(gdb_core[core].sock_fd, "+", 1, MSG_DONTWAIT);

    /* Throw away any pending output from the stub. Some EJTAGs seem to
        keep unread responses between socket connections */
    usleep(10000);
    do
    {
        i = recv(gdb_core[core].sock_fd, response, sizeof(response), MSG_DONTWAIT);
    } while (i > 0);

    /* Verify the connection */
    i = do_command(core, "?", response, sizeof(response));
    if (i<0)
    {
        cavm_remote_debug(1, "GDB protocol verification failed\n");
        return -1;
    }
    return 0;
}

static int process_response_packet(const int core, char *response, const int response_size, int length)
{
    /*
     * Handle chatter from the targets here.  These messages can
     * provide useful feedback to the user.  They are displayed
     * without the line prefixes to avoid clutter.
     */
    if ((response[0] == 'O') && (response[1] != 'K'))
    {
        char out_response[response_size * 2];
        char *ptr = out_response;
        char *decode = response + 1; /* Skip 'O' */
        while (*decode && (ptr < response+response_size))
        {
            int v = '.';
            sscanf(decode, "%02x", &v);
            decode+=2;
            *ptr++ = v;
            if (ptr >= response+response_size)
            {
                cavm_remote_debug(4, "GDB monitor reply truncated. (Buffer filled!!)\n");
                *(ptr-1) = 0;
                break;
            }
        }
        *ptr = 0;
        cavm_remote_output(2, "%s", out_response);
    }

#if 0
    if (gdb_protocol == GDB_PROTOCOL_MACRAIGOR)
    {
        if ((response[0] == 'O') && (response[1] == 'K'))
        {
            if (length > 2)
            {
                /*
                 * When we can't anticipate the stopped signal from
                 * the Macraigor probe then we might not read or ack
                 * it before sending another command.  When that
                 * happens Macraigor resends the response combined
                 * with the 'T' signal.  We work around this by
                 * recognizing the OK response and handling any
                 * subsequent data as a separate response. */

                int i;

                /* Shift concatenated response down */
                for (i=2; i<length; ++i)
                {
                    response[i-2] = response[i];
                }
                cavm_remote_debug(-1, "Concatenated response received from probe\n");
                length -= 2;
                response[length] = 0;
            }
        }
    }
#endif

    if (response[0] == 'T')
    {
        int signal;

        sscanf(response+1, "%02x", &signal);
        cavm_remote_debug(4, "GDB Signal Received: %d\n", signal);

        gdb_core[core].state = GDB_CORE_STOPPED;
    }

    /* Some commands return ENN for error. */
    if ((response[0] == 'E') && (length == 3))
    {
        int error;
        sscanf(response+1, "%02x", &error);
        cavm_remote_debug(-1, "GDB Reply Error: %d\n", error);
        return -1;
    }
    return length;
}


/**
 * Read a GDB stub response and return it without any processing.
 * It reads a GDB packet of the form "$data#csum". If an incorrect
 * checksum is read, the response is thrown away and a NAK is sent.
 * If the checksum is correct, an ACK is sent and the response is
 * returned.
 *
 * @param core     Core to read a response for.
 * @param response Buffer for the response.
 * @param response_size
 *                 Length of the response buffer.
 * @param already_got_start
 *                 If non zero, the beginning "$" has already been read and should
 *                 not be looked for. This is useful if you already read the begin
 *                 marker and then determined that you need to read a response.
 *
 * @return Numbr of bytes in the response, or negative on failure.
 */
static int do_read_response(const int core, char *response, const int response_size, int already_got_start)
{
    char c;
    int length;
    int csum;
    int retries = 3;

    if (already_got_start)
        goto skip_start;

retry:
    /* Read the first character of the response */
    if (recv(gdb_core[core].sock_fd, &c, 1, MSG_WAITALL) != 1)
    {
        cavm_remote_perror(-1, "gdbremote read()#1");
        return -1;
    }

    /* The response should always start with a '$' */
    if (c != '$')
    {
        cavm_remote_debug(-1, "GDB didn't send a packet start\n");
        return -1;
    }

skip_start:
    /* Loop reading bytes until we get to '#', marking the checksum */
    length = 0;
    csum = 0;
    while (1)
    {
        if (length >= response_size)
        {
            cavm_remote_debug(-1, "GDB response larger than buffer. len=%d\n", length);
            cavm_remote_debug(4, "GDB response: %*s", response_size, response);
            return -1;
        }
        if (recv(gdb_core[core].sock_fd, response+length, 1, MSG_WAITALL) != 1)
        {
            cavm_remote_perror(-1, "gdbremote read()#2");
            return -1;
        }
        if (response[length] == '$')
        {
            cavm_remote_debug(-1, "GDB sent a packet start unexpectedly\n");
            return -1;
        }
        /* Sum each character until we get the '#' */
        if (response[length] == '#')
            break;
        csum += response[length];
        length++;
    }
    response[length] = 0;       /* Terminate the response */

    /* Read the checksum */
    char csum_str[3];
    if (recv(gdb_core[core].sock_fd, &csum_str, 2, MSG_WAITALL) != 2)
    {
        cavm_remote_perror(-1, "gdbremote read()#3");
        return -1;
    }
    csum_str[2] = 0;

    cavm_remote_debug(4, "GDB Reply: $%s#%s\n", response, csum_str);

    /* Verify the checksum */
    int i = 0;
    sscanf(csum_str, "%02x", &i);
    if (i != (csum & 0xff))
    {
        cavm_remote_debug(4, "GDB reply has wrong CSUM\n");
        if (!retries)
        {
            cavm_remote_debug(-1, "Reply retries exceeded\n");
            return -1;
        }
        retries--;
        /* NAK the reply to the stub and retry */
        send(gdb_core[core].sock_fd, "-", 1, MSG_DONTWAIT);
        goto retry;
    }
    /* ACK the reply to the stub */
    send(gdb_core[core].sock_fd, "+", 1, MSG_DONTWAIT);
    return length;
}


/**
 * Issue a low level command to the GDB stub.
 *
 * @param core     Core to issue command for.
 * @param command  GDB stub comamnd. This can be an empry string, which means we
 *                 read a response without issuing a command.
 * @param response Response buffer. If this is NULL, the command is assumed to not
 *                 generate a response.
 * @param response_size
 *                 Length of the response buffer in bytes.
 *
 * @return Length of the response, or negative on error.
 */
static int do_command(const int core, const char *command, char *response,
                      const int response_size)
{
    int command_len = strlen(command);
    char csum_str[4];
    int csum;
    int i;
    char c;
    int retries = 3;
    int length;

    /* Open a socket if we haven't yet */
    if (gdb_core[core].sock_fd == -1)
    {
        if (open_connection(core))
            return -1;
    }

    /* Guarantee that the response is NULL terminated on error */
    if (response_size)
        response[0] = 0;

    if (command[0] == 0)
    {
        /* Don't issue a command */
    }
    /* Control-C is special as it doesn't have the normal packet start and checksum */
    else if (command[0] == '\003')
    {
        cavm_remote_debug(4, "GDB request: ^C\n");
        if (send(gdb_core[core].sock_fd, "\003", 1, MSG_DONTWAIT) != 1)
        {
            cavm_remote_perror(-1, "gdbremote write()");
            return -1;
        }
    }
    else
    {
        /* Calculate the checksum of the command */
        csum = 0;
        for (i=0; i<command_len; i++)
            csum += command[i];
        csum &= 0xff;
        sprintf(csum_str, "#%02x", csum);

        cavm_remote_debug(4, "GDB request: $%s%s\n", command, csum_str);

        /* Retries requried by NAKs start here*/
retry_command:
        /* Send the '$', command, and checksum */
        if (send(gdb_core[core].sock_fd, "$", 1, MSG_MORE) != 1)
        {
            cavm_remote_perror(-1, "gdbremote write()");
            return -1;
        }
        if (send(gdb_core[core].sock_fd, command, command_len, MSG_MORE) != command_len)
        {
            cavm_remote_perror(-1, "gdbremote write()");
            return -1;
        }
        if (send(gdb_core[core].sock_fd, csum_str, 3, MSG_DONTWAIT) != 3)
        {
            cavm_remote_perror(-1, "gdbremote write()");
            return -1;
        }

retry_ack:
        /* Read the target's response to see if the command was accepted */
        if (recv(gdb_core[core].sock_fd, &c, 1, MSG_WAITALL) != 1)
        {
            cavm_remote_perror(-1, "gdbremote read()#1");
            return -1;
        }
        switch (c)
        {
            case '+':
                cavm_remote_debug(4, "GDB ACK\n");
                /* If the command has no reply then we're done */
                if (response_size == 0)
                    return 0;
                break;
            case '-':
                cavm_remote_debug(4, "GDB NAK\n");
                /* Received a NAK, try again */
                if (!retries)
                {
                    cavm_remote_debug(-1, "Command retries exceeded\n");
                    return -1;
                }
                retries--;
                goto retry_command;
            case '$':
                {
                    char unexpected_response[256];
                    cavm_remote_debug(4, "Processing unexpected command response.\n");
                    length = do_read_response(core, unexpected_response, sizeof(unexpected_response), 1);
                    process_response_packet(core, unexpected_response, sizeof(unexpected_response), length);
                    goto retry_ack;
                }
                break;
            default:
                cavm_remote_debug(-1, "Unexpected command reply '%c' (expected +/-)\n", c);
                return -1;
        }
    }

    /* Don't look for a response if we're not expecting one. The read
       could hang. */
    if (response_size == 0)
        return 0;

    length = do_read_response(core, response, response_size, 0);
    if (length > 0)
        return process_response_packet(core, response, response_size, length);
    else
        return length;
}


/**
 * Based on the state of ciu_pp_rst, update which cores are in
 * reset.
 */
static void do_update_reset_state(void)
{
    int core;

    /* Read which cores are in reset */
    uint64_t pp_avail = cavm_remote_read_csr(CAVM_RST_PP_AVAILABLE);
    uint64_t pp_rst =  cavm_remote_read_csr(CAVM_RST_PP_RESET);

    for (core=0; core<64; core++)
    {
	if (!CORE_IN_MASK(core, pp_avail))
            gdb_core[core].state = GDB_CORE_DEAD;
        else if (CORE_IN_MASK(core, pp_rst))
            gdb_core[core].state = GDB_CORE_RESET;
        else if ((gdb_core[core].state == GDB_CORE_RESET) ||
                 (gdb_core[core].state == GDB_CORE_DEAD))
            gdb_core[core].state = GDB_CORE_STOPPED;
    }
}


/**
 * Called to stop a core and place it under remote control. Errors
 * will be displayed if the core is DEAD or PAUSED. If a core is
 * already stopped, then nothing is done.
 *
 * A core stopped by this function will be put in the PAUSED state.
 *
 * @param core   Core to stop
 *
 * @return The new state of the core
 */
static gdb_core_state_t do_core_stop(int core)
{
    if (gdb_core[core].state == GDB_CORE_RESET)
        do_update_reset_state();

    switch (gdb_core[core].state)
    {
        case GDB_CORE_DEAD:
            cavm_remote_debug(-1, "Dead core %d told to stop\n", core);
            return gdb_core[core].state;
        case GDB_CORE_RESET:
            cavm_remote_debug(-1, "Core %d, in reset, told to stop\n", core);
            /* All the code treats dead and reset the same, so return dead
                to simplify the if statements */
            return GDB_CORE_DEAD;
        case GDB_CORE_STOPPED:
            return gdb_core[core].state;
        case GDB_CORE_PAUSED:
            cavm_remote_debug(5, "Paused core %d told to stop\n", core);
            return gdb_core[core].state;
        case GDB_CORE_RUNNING:
            cavm_remote_debug(5, "Core %d running -> stopped\n", core);
            break;
    }

    char response[256];
    do_command(core, "\003", response, sizeof(response));
    gdb_core[core].state = GDB_CORE_PAUSED;
    return gdb_core[core].state;
}


/**
 * Called to start a core running after it has been stopped or
 * paused. Calling this in a dead or already running core will
 * print an error message.
 *
 * @param core   Core to start running
 */
static void do_core_continue(int core)
{
    switch (gdb_core[core].state)
    {
        case GDB_CORE_DEAD:
            cavm_remote_debug(-1, "Dead core %d told to continue\n", core);
            return;
        case GDB_CORE_RESET:
            cavm_remote_debug(-1, "Core %d, in reset, told to continue\n", core);
            return;
        case GDB_CORE_RUNNING:
            cavm_remote_debug(-1, "Running core %d told to continue\n", core);
            return;
        case GDB_CORE_STOPPED:
            cavm_remote_debug(5, "Core %d stopped -> running\n", core);
            break;
        case GDB_CORE_PAUSED:
            cavm_remote_debug(5, "Core %d paused -> running\n", core);
            break;
    }
    if (do_command(core, "c", NULL, 0) != 0)
        cavm_remote_debug(-1, "Continue command failed\n");
    gdb_core[core].state = GDB_CORE_RUNNING;
}


/**
 * Issue a monitor to the gdb stub to access extended features
 * supplied by the probe. Request and responses are
 * encoded/decoded from hex. Monitor command can have lots of
 * output, so be sure to give large response buffers.
 *
 * @param core     Core to issue montitor comamnd on.
 * @param command  Monitor command in a NULL terminated C string.
 * @param response Response buffer
 * @param response_size
 *                 Size of the response buffer
 *
 * @return Length of the response, or negative on failure.
 */
static int do_monitor_command(const int core, const char *command,
    char *response, const int response_size)
{
    int i;
    int command_len = strlen(command);
    char hex_command[6 + command_len*2 + 1];
    char hex_response[response_size * 2];
    char *ptr = hex_command;

    /* Build the monitor request as a hex string */
    cavm_remote_debug(4, "GDB monitor request: \"%s\"\n", command);
    ptr += sprintf(ptr, "qRcmd,");
    for (i=0;i<command_len;i++)
        ptr += sprintf(ptr, "%02x", 0xff & *command++);
    *ptr = 0;

    /* Stop the core if necessary */
    if (do_core_stop(core) == GDB_CORE_DEAD)
        return -1;

    /* Issue the monitor command */
    int hex_response_len = do_command(core, hex_command, hex_response, sizeof(hex_response));
    if (hex_response_len <= 0)
    {
        if (gdb_core[core].state == GDB_CORE_PAUSED)
            do_core_continue(core);
        *response = 0;
        return hex_response_len;
    }

    /* Start processing the monitor response. We can get multiple responses for
        a single monitor command. The final response should be "OK" or a
        hex encoded message not starting with "O" */
    ptr = response;
    while (1)
    {
        if((hex_response[0] == 'O') && (hex_response[1] == 'K'))
            break;
        char *decode = hex_response;
        if (*decode == 'O')
            decode++;
        while (*decode && (ptr < response+response_size))
        {
            int v = '.';
            sscanf(decode, "%02x", &v);
            decode+=2;
            *ptr++ = v;
            if (ptr >= response+response_size)
            {
                cavm_remote_debug(4, "GDB monitor reply truncated. (Buffer filled!!)\n");
                *(ptr-1) = 0;
                break;
            }
        }
        if (hex_response[0] != 'O')
            break;
        hex_response_len = do_command(core, "", hex_response, sizeof(hex_response));
    }
    *ptr = 0;
    cavm_remote_debug(4, "GDB monitor reply len=%d: \"%s\"\n", (int) strlen(response), response);

    /* Restart the core if we paused it */
    if (gdb_core[core].state == GDB_CORE_PAUSED)
        do_core_continue(core);

    return ptr - response;
}


/**
 * Called when cavm_remote_open() is called using a remote spec
 * for gdbremote.
 *
 * @param remote_spec
 *               String specification of the remote to connect to.
 *
 * @return Zero on success, negative on failure.
 */
static int gdbremote_open(const char *remote_spec)
{
    char local_spec[80];
    char response[32768];

    cavm_remote_default_lock_init(remote_spec);

    /* Make a local copy of the remote_spec os we can parse it with strtok */
    strncpy(local_spec,  remote_spec,  sizeof(local_spec));
    local_spec[sizeof(local_spec)-1] = 0;

    /* Parse the spec for the protocol, name, and port */
    /* Remote spec = "gdb:<name>,<tcp_port>" */
    char *save_ptr = NULL;

    cavm_remote_default_lock_init(remote_spec);
    const char *spec_type = strtok_r(local_spec, ":", &save_ptr);
    const char *name = strtok_r(NULL, ",", &save_ptr);
    const char *port_str = strtok_r(NULL, ",", &save_ptr);

    if (!spec_type || !name || !port_str)
    {
        cavm_remote_debug(-1, "Illegal protocol \"%s\"\n", remote_spec);
        return -1;
    }
    int port = atoi(port_str);
    cavm_remote_debug(1, "GDB remote %s:%d\n", name, port);

    /* Convert the name into an IP address */
    struct hostent *host_info = gethostbyname(name);
    if (!host_info)
    {
        cavm_remote_perror(-1, "hostname lookup failed\n");
        return -1;
    }

    /* Initialize all the cores as DEAD before we start probing */
    int core;
    for (core=0; core<64; core++)
    {
        memset(gdb_core + core, 0, sizeof(gdb_core[0]));
        gdb_core[core].sock_fd = -1;
        gdb_core[core].state = GDB_CORE_DEAD;
        gdb_core[core].remote_addr.sin_family = AF_INET;
        gdb_core[core].remote_addr.sin_addr.s_addr = ((struct in_addr *)(host_info->h_addr))->s_addr;
        gdb_core[core].remote_addr.sin_port = htons(port + core);
        /* Assume cores are in reset. We'll update the state later */
    }

    cavm_remote_debug(1, "IP address of GDB remote: %s\n", inet_ntoa(gdb_core[0].remote_addr.sin_addr));

    /* Core 0 is currently marked in reset. Change it to stopped */
    do_command(0, "\003", NULL, 0);
    gdb_core[0].state = GDB_CORE_STOPPED;

    /* Issue a monitor help and try to determine the gdb remote
        extensions available */
    do_monitor_command(0, "help", response, sizeof(response));
    if (strstr(response, "MDD   [<address>] [<count>]"))
    {
        gdb_protocol = GDB_PROTOCOL_BDI3000;
        cavm_remote_debug(1, "Detected BDI3000 extensions\n");
    }

    /* Now that everything is setup, read the RST and figure out which
        cores are in reset */
    do_update_reset_state();

    /* Leave the core in the running state */
    do_core_continue(0);
    return 0;
}


/**
 * Called when cavm_remote_close() is called.
 */
static void gdbremote_close(void)
{
    int core;
    for (core=0; core<64; core++)
    {
        if (gdb_core[core].sock_fd != -1)
        {
            close(gdb_core[core].sock_fd);
            gdb_core[core].sock_fd = -1;
        }
        gdb_core[core].state = GDB_CORE_DEAD;
    }
}


/**
 * Read data from a physical memory address.
 *
 * @param buffer_ptr Buffer to put the data in
 * @param physical_address
 *                   Physical address to read from. Bits 63-38 should be zero.
 * @param length     Length to read in bytes
 */
static void gdbremote_read_mem(void *buffer, uint64_t physical_address, int length)
{
    uint8_t *data = buffer;
    char command[1 + 16 + 1 + 4 + 1];
    char response[MAX_MEMORY_TRANSFER_SIZE*2 + 1];
    int core = 0;
    int i;

    /* Stop the core if it is currently running */
    if (do_core_stop(core) == GDB_CORE_DEAD)
        return;

    while (length)
    {
        /* Limit each transfer */
        int seg_length = length;
        if (seg_length > MAX_MEMORY_TRANSFER_SIZE)
            seg_length = MAX_MEMORY_TRANSFER_SIZE;
        sprintf(command, "m%llx,%x", (ULL)physical_address, seg_length);
        int rlength = do_command(core, command, response, sizeof(response));
        if (rlength != seg_length*2)
            cavm_remote_debug(-1, "Memory read: Unexpected response length %d\n", rlength);
        for (i=0; i<seg_length; i++)
        {
            int v;
            sscanf(response + i*2, "%02x", &v);
            *data++ = v;
        }
        physical_address += seg_length;
        length -= seg_length;
    }

    /* Restart the core if it should be running */
    if (gdb_core[core].state == GDB_CORE_PAUSED)
        do_core_continue(core);
}


/**
 * Write data to a physical memory address
 *
 * @param physical_address
 *                   Physical address to write to. Bits 63-38 should be zero.
 * @param buffer_ptr Buffer containing the data to write
 * @param length     Number of bytes to write
 */
static void gdbremote_write_mem(uint64_t physical_address, const void *buffer, int length)
{
    const uint8_t *data = buffer;
    char command[1 + 16 + 1 + 4 + 1 + MAX_MEMORY_TRANSFER_SIZE*2 + 1];
    char response[64];
    int core = 0;
    int i;

    /* Stop the core if it is currently running */
    if (do_core_stop(core) == GDB_CORE_DEAD)
        return;

    while (length)
    {
        /* Limit each transfer */
        int seg_length = length;
        if (seg_length > MAX_MEMORY_TRANSFER_SIZE)
            seg_length = MAX_MEMORY_TRANSFER_SIZE;
        char *ptr = command;
        ptr += sprintf(ptr, "M%llx,%x:", (ULL)physical_address, seg_length);
        for (i=0; i<seg_length; i++)
            ptr += sprintf(ptr, "%02x", 0xff & *data++);
        int rlength = do_command(core, command, response, sizeof(response));
        /* Response is suppose to be "OK", but Macraigor returns "OKOK" */
        if ((rlength != 2) && (rlength != 4))
            cavm_remote_debug(-1, "Memory write: Unexpected response length %d\n", rlength);
        physical_address += seg_length;
        length -= seg_length;
    }

    /* Restart the core if it should be running */
    if (gdb_core[core].state == GDB_CORE_PAUSED)
        do_core_continue(core);
}


/**
 * Return the Processor ID of the OcteonTX.
 *
 * @return Processor ID
 */
static uint32_t gdbremote_get_model(void)
{
    uint64_t midr = cavm_remote_read_csr(CAVM_DBGX_MIDR_EL1(0));
    return (midr & 0xfff0) << 4;
}


/**
 * Take the cores in the bit vector out of the debug exception.
 *
 * @param start_mask Cores to start
 */
static void gdbremote_start_cores(uint64_t start_mask)
{
    int core;

    for (core=0;core<64; core++)
    {
        if (CORE_IN_MASK(core, start_mask) &&
            (gdb_core[core].state == GDB_CORE_STOPPED))
            do_core_continue(core);
    }
}


/**
 * Cause the cores in the stop mask to take a debug exception
 *
 * @param stop_mask Cores to stop
 */
static void gdbremote_stop_cores(uint64_t stop_mask)
{
    int core;

    for (core=0;core<64; core++)
    {
        if (CORE_IN_MASK(core, stop_mask) &&
            (gdb_core[core].state == GDB_CORE_RUNNING))
        {
            do_core_stop(core);
            /* State will be paused, change it to stopped */
            gdb_core[core].state = GDB_CORE_STOPPED;
        }
    }
}


/**
 * Get a mask where each bit represents a running core. If a core
 * is in the debug exception handler, it's bit will be zero.
 *
 * @return Bit set for every running core
 */
static uint64_t gdbremote_get_running_cores(void)
{
    uint64_t mask = 0;
    int core;

    for (core=0; core<64; core++)
        if (gdb_core[core].state == GDB_CORE_RUNNING)
            mask |= 1ull<<core;

    return mask;
}

/**
 * Reset the core/chip
 *
 * @param stop_core Stop core 0 from booting.
 *
 * @return Zero on success, negative on failure
 */
static int gdbremote_reset(int stop_core)
{
    int i;
    int core = 0;
    char response[256];

    if (do_core_stop(core) == GDB_CORE_DEAD)
        return -1;
    gdb_core[core].state = GDB_CORE_STOPPED;

    switch (gdb_protocol)
    {
        case GDB_PROTOCOL_BASIC:
            cavm_remote_debug(-1, "GDB stub doesn't support reset\n");
            break;
        case GDB_PROTOCOL_BDI3000:
            do_monitor_command(core, "reset halt", response, sizeof(response));
            break;
    }

    /* Wait for possible response */
    usleep(500000);
    do
    {
        i = recv(gdb_core[core].sock_fd, response, sizeof(response), MSG_DONTWAIT);
    } while (i > 0);

    /* Issues a query command to make sure stub is working */
    do_command(core, "?", response, sizeof(response));

    for (core=1; core<64; core++)
        if (gdb_core[core].state != GDB_CORE_DEAD)
            gdb_core[core].state = GDB_CORE_RESET;

    /* Leave the core in the running state */
    if (!stop_core)
        do_core_continue(0);
    return 0;
}

static int gdb_is_mem_ready(void)
{
	/* Check to make sure a DDR interface is enabled */
	cavm_lmcx_reset_ctl_t lmcx_reset_ctl;

	lmcx_reset_ctl.u = cavm_remote_read_mem64(CAVM_LMCX_RESET_CTL(0));

	return lmcx_reset_ctl.cn8.ddr3rst;
}


const cavm_remote_funcs_t gdbremote_funcs = {
    .open = gdbremote_open,
    .close = gdbremote_close,
    .read_mem = gdbremote_read_mem,
    .write_mem = gdbremote_write_mem,

    .set_secure_access = cavm_remote_default_set_secure_access,

    .lock = cavm_remote_default_lock,
    .unlock = cavm_remote_default_unlock,

    .read_csr = cavm_remote_read_mem64,
    .write_csr = cavm_remote_write_mem64,
    .read_csr32 = cavm_remote_read_mem32,
    .write_csr32 = cavm_remote_write_mem32,
    .get_model = gdbremote_get_model,
    .reset = gdbremote_reset,
    .is_ready = gdb_is_mem_ready,
    .start_cores = gdbremote_start_cores,
    .stop_cores = gdbremote_stop_cores,
    .get_running_cores = gdbremote_get_running_cores,
};
