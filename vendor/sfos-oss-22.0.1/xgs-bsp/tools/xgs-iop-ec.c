/*
 * Copyright 2019 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <errno.h>
#include <linux/types.h>
#include <getopt.h>
#include <signal.h>

#include "xgs_iop_ec.h"
#include "xgs_platform.h"

static int notdone = 1;

static void sigint_handler(int s __attribute__ ((unused)))
{
	static int terminated;

	if (!terminated) {
		notdone = 0;
		terminated = 1;
	}
}

void usage(const char *program)
{
	printf("Usage: %s register [value]\n"
	       "\n"
	       "  -h           Display this help information.\n"
	       , program);
}

int main(int argc, char *argv[])
{
	int rc;
	int read_opt = 0;
	int reg;
	uint8_t value;
	struct xgs_iop_handle *xih = NULL;
	int c;
	int longindex;
	struct option options[] = {
		{ "help",         0, NULL, 'h' }
	};

	while ((c = getopt_long(argc, argv, "h", options, &longindex)) != -1) {
		switch (c) {
		case 'h':
			usage(argv[0]);
			goto exit;
		default:
			usage(argv[0]);
			goto error_exit;
		}
	}

	signal(SIGINT, sigint_handler);
	signal(SIGTERM, sigint_handler);

	argc = argc - optind;
	if (argc < 1 || argc > 2) {
		fprintf(stderr, "You must specify a single register and may have an optional value to write.\n");
		goto error_exit;
	}
	if (argc == 1)
		read_opt = 1;
	reg = strtol(argv[optind], NULL, 0);
	if (!read_opt)
		value = strtoll(argv[optind + 1], NULL, 0) & 0xffffffff;
	xih = xgs_iop_open();
	if (!xih) {
		fprintf(stderr, "Error opening iop handle. %s.\n", strerror(errno));
		goto error_exit;
	}
	if (read_opt) {
		rc = xgs_iop_ec_read(xih, reg, &value);
		if (rc < 0) {
			fprintf(stderr, "Error with iop read. %s.\n", strerror(errno));
			goto error_exit;
		}
		printf("0x%2.2x\n", value);
	} else {
		rc = xgs_iop_ec_write(xih, reg, value);
		if (rc < 0) {
			fprintf(stderr, "Error with iop write. %s.\n", strerror(errno));
			goto error_exit;
		}
	}
	goto exit;
error_exit:
	if (xih)
		xgs_iop_close(xih);
	exit(EXIT_FAILURE);
exit:
	if (xih)
		xgs_iop_close(xih);
	exit(EXIT_SUCCESS);
}
