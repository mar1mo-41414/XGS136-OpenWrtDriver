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
#include <linux/spi/spidev.h>
#include <getopt.h>
#include <signal.h>

#include "xgs_sgpio.h"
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
	printf("Usage: %s device pin [value]\n"
	       "\n"
	       "  -b           Bulk write of multiple pins.\n"
	       "  -h           Display this help information.\n"
	       , program);
}

int main(int argc, char *argv[])
{
	int rc;
	int read_opt = 0;
	int chip_num;
	uint32_t pin;
	uint32_t value;
	struct xgs_sgpio_handle *xsgh;
	int c;
	int longindex;
	int bulk_opt = 0;
	struct option options[] = {
		{ "bulk",         0, NULL, 'b' },
		{ "help",         0, NULL, 'h' }
	};

	while ((c = getopt_long(argc, argv, "bh", options, &longindex)) != -1) {
		switch (c) {
		case 'b':
			bulk_opt = 1;
			break;
		case 'h':
			usage(argv[0]);
			exit(EXIT_SUCCESS);
		default:
			usage(argv[0]);
			exit(EXIT_FAILURE);
		}
	}

	signal(SIGINT, sigint_handler);
	signal(SIGTERM, sigint_handler);

	argc = argc - optind;
	if (argc < 2 || argc > 3) {
		fprintf(stderr, "You must specify a single pin and may have an optional value to write.\n");
		exit(EXIT_FAILURE);
	}
	if (argc == 2)
		read_opt = 1;
	chip_num = strtol(argv[optind], NULL, 0);
	pin = strtol(argv[optind + 1], NULL, 0)  & 0xffffffff;
	if (!read_opt)
		value = strtoll(argv[optind + 2], NULL, 0) & 0xffffffff;
	if (!bulk_opt && pin > 31) {
		fprintf(stderr, "pin must be in the range 0 -31\n");
		exit(EXIT_FAILURE);
	}
	if (bulk_opt && read_opt) {
		fprintf(stderr, "You must specify a value to write for bulk writes.\n");
		exit(EXIT_FAILURE);
	}
	xsgh = xgs_sgpio_open(chip_num);
	if (!xsgh) {
		fprintf(stderr, "Error opening sgpio handle. %s.\n", strerror(errno));
		exit(EXIT_FAILURE);
	}
	if (bulk_opt) {
		rc = xgs_sgpio_write_pins(xsgh, pin, value);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_sgpio_write_pins. %s.\n", strerror(errno));
			exit(EXIT_FAILURE);
		}
	} else if (read_opt) {
		rc = xgs_sgpio_read_pin(xsgh, pin, (int *)&value);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_sgpio_read_pin. %s.\n", strerror(errno));
			exit(EXIT_FAILURE);
		}
		printf("%d %d=%d\n", chip_num, pin, value);
	} else {
		rc = xgs_sgpio_write_pin(xsgh, pin, value);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_sgpio_write_pin. %s.\n", strerror(errno));
			exit(EXIT_FAILURE);
		}
	}

	xgs_sgpio_close(xsgh);
	exit(EXIT_SUCCESS);
}
