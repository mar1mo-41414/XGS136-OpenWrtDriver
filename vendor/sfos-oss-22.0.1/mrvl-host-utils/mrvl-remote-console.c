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
#include <unistd.h>
#include <string.h>
#include <getopt.h>
#include <curses.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/time.h>
#include <sys/types.h>
#include "mrvl-remote.h"
#include "mrvl-remote-common.h"
#include "mrvl-remote-console.h"

typedef void (*sighandler_t)(int);

static sighandler_t original_sig_int = NULL;
static sighandler_t original_sig_term = NULL;

static void *handle;

static void octeontx_remote_console_cleanup(int num)
{
    if (handle)
	cavm_remote_close_console(handle);

    endwin();

    if (num == SIGINT && original_sig_int)
	original_sig_int(num);
    if (num == SIGTERM && original_sig_term)
	original_sig_term(num);
    exit(0);
}

static int stdin_avail(void)
{
	fd_set rset;
	struct timeval tv;
	int ready_fds;

	FD_ZERO(&rset);
	FD_SET(fileno(stdin), &rset);

	tv.tv_sec = 0;
	tv.tv_usec = 1000;

	ready_fds = select(fileno(stdin) + 1, &rset, NULL, NULL, &tv);

	return ready_fds > 0;
}

static void usage(const char *argv[])
{
    printf("\n"
	   "Usage: %s options [console number] where:\n"
	   "--force, -f         Force connection (dangerous)\n"
	   "--help, -h          Display help information\n"
	   "--noraw, -n         Disable raw mode\n"
	   "--timeout, -t [sec] Timeout waiting for the console to become available (default 60)\n"
	   "--version, -v       Display version\n"
	   "--console, -c [console] console number to use\n\n"
	   "If no console number is specified then the first in-use console\n"
	   "will be chosen.\n"
	   "If a console was shut down improperly it may require that -f be used\n"
	   "to create a new console.  Make sure no other consoles using that\n"
	   "console number are open, otherwise corruption will occur.  The console\n"
	   "number must also be explicitly specified.\n",
	   argv[0]);
}

int main(int argc, const char *argv[])
{
    int c;
    int raw_flag = 1;
    int force = 0;
    int ret;
    int option_index = 0;
    int cnum = -1;
    int timeout = 60;
    int bytes_written;
    static const struct option long_options[] = {
	{"console", required_argument, 0, 'c'},
	{"force", no_argument, 0, 'f'},
	{"help", no_argument, 0, 'h'},
	{"noraw", no_argument, 0,  'n'},
	{"timeout", required_argument, 0, 't'},
	{"version", no_argument, 0, 'v'},
	{0, 0, 0, 0},
    };
    char buffer[128];

    do {
	c = getopt_long(argc, (char * const *)argv, "c:fhnt:v", long_options,
			&option_index);

	switch (c) {
	    case 0:
		if (long_options[option_index].flag != 0)
		    break;
		break;
	    case 'c':
		cnum = atoi(optarg);
		break;
	    case 'f':
		force = 1;
		break;
	    case 't':
		timeout = atoi(optarg);
		break;
	    case 'n':
		raw_flag = 0;
		break;
	    case 'h':
		usage(argv);
		return 0;
	    case 'v':
		printf("Version %s\n", CAVM_SDK_VERSION_STRING);
		break;
	    case -1:
		break;
	    default:
		usage(argv);
		return 1;
	}
    } while (c >= 0);

    if (optind < argc) {
	if (argc - optind > 1) {
#ifdef DEBUG
            printf ("non-option ARGV-elements: ");
            while (optind < argc)
                printf ("%s ", argv[optind++]);
            putchar ('\n');
#endif
            usage(argv);
            return -1;
	}
	if (cnum >= 0)
	    fprintf(stderr, "Warning: console number %d already configured\n",
		    cnum);
	cnum = atoi(argv[optind]);
    }

    if (cavm_remote_open(NULL, 0)) {
	fprintf(stderr, "Could not connect to remote device\n");
	return -1;
    }

    handle = cavm_remote_open_console(cnum, timeout * 1000, force);
    if (!handle) {
	fprintf(stderr, "Could not open console %d\n", cnum);
	cavm_remote_close();
	exit(-1);
    }

    original_sig_int = signal(SIGINT, octeontx_remote_console_cleanup);
    original_sig_term = signal(SIGTERM, octeontx_remote_console_cleanup);

    if (raw_flag)
	printf("Using raw terminal mode, escape character is ^A, use ^A D to exit, ^A A to send ^A\r\n");
    else
	printf("Using cooked terminal mode (^C to exit).\r\n");

    if (raw_flag) {
	if (!initscr())
	    fprintf(stderr, "Error calling initscr\n");
	else if (ERR == raw())
	    fprintf(stderr, "Error putting terminal in raw mode\n");
    }

    while (1) {
	int i;
	int bytes_read = cavm_remote_console_read(handle, buffer, sizeof(buffer));

	fflush(stdout);
	if (bytes_read > 0) {
	    const char r = '\r';
	    for (i = 0; i < bytes_read; i++) {
		if (buffer[i] == '\n' && (i == 0 || buffer[i - 1] != '\r')) {
		    ret = write(fileno(stdout), &r, 1);
		    if (ret < 0) {
			fprintf(stderr, "Error reading from PCI console\n");
			goto cleanup;
		    }
		}
		ret = write(fileno(stdout), buffer + i, 1);
		if (ret < 0) {
		    fprintf(stderr, "Error reading from PCI console\n");
		    goto cleanup;
		}
	    }
	} else if (bytes_read == 0) {
	    usleep(1000);
	} else {
	    fprintf(stderr, "Error reading from PCI console\n");
	    goto cleanup;
	}

	while (stdin_avail()) {
	    bytes_read = read(fileno(stdin), buffer, 1);
	    if (buffer[0] == 0x1) {	/* ^A */
		char esc_ch;
		if (read(fileno(stdin), &esc_ch, 1)) {
		    if (esc_ch == 'a' || esc_ch == 'A') {
		    /* Fal-through and let ^A go through */
		    } else if (esc_ch == 'd' || esc_ch == 'D' ||
			       esc_ch == 'q' || esc_ch == 'Q') {
			goto cleanup;
		    }
		} else {
		    fprintf(stderr, "Error reading escape sequence from stdin\n");
		}
	    }

	    if (bytes_read > 0) {

		int i = 0;
		while (bytes_read > 0) {
		    bytes_written = cavm_remote_console_write(handle,
							      buffer + i,
							      bytes_read);
		    if (bytes_written < 0) {
			fprintf(stderr, "Error writing to target\n");
			goto cleanup;
		    }
		    bytes_read -= bytes_written;
		    i += bytes_written;
		    if (bytes_read)
			usleep(10000);
		}
	    }
	}
    }

cleanup:
    cavm_remote_close_console(handle);
    endwin();

    return 0;
}
