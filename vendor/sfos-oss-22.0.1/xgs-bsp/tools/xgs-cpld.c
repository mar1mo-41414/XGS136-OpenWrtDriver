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

#include "xgs_cpld.h"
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
	       "  -t           Run a connection test to the CPLD.\n"
	       "  -mX          Talk to phymod X. it should be A or B.\n"
	       "  -h           Display this help information.\n"
	       , program);
}

int xgs_cpld_test(struct xgs_cpld_handle *xch, int cpld_name)
{
	int rc = 0;
	int work_value;
	uint32_t value;
	uint32_t inv_value;
	int count_limit = 0x1000;

	rc = xgs_cpld_set_mode(xch, cpld_name, 1);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_cpld_set_mode %s\n", strerror(errno));
		goto exit;
	}
	if (cpld_name == 'C' || cpld_name == 'D')
		count_limit = 0x100;
	for (work_value = 0; work_value < count_limit; work_value++) {
		value = work_value;
		if (!cpld_name)
			value = work_value << 16 | work_value;
		inv_value = ~value;
		if (cpld_name)
			inv_value &= count_limit - 1;
		rc = xgs_cpld_write(xch, cpld_name, 2, value);
		if (rc < 0)
			fprintf(stderr, "Error writing 0x%8.8x to CPLD scratch %s\n", value, strerror(errno));
		rc = xgs_cpld_read(xch, cpld_name, 3, &value);
		if (rc < 0)
			fprintf(stderr, "Error reading from CPLD invert scratch %s\n", strerror(errno));
		if (cpld_name)
			value &= count_limit - 1;
		if (value != inv_value) {
			fprintf(stderr, "Error value read 0x%8.8x does not match invert of value written 0x%8.8x\n", value, inv_value);
			rc = -1;
			break;
		}
		if (!notdone) {
			rc = -1;
			break;
		}
	}
exit:
	xgs_cpld_set_mode(xch, cpld_name, 0);
	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	int read_opt = 0;
	int reg;
	uint32_t value;
	int cpld_name = 0;
	struct xgs_cpld_handle *xch;
	int c;
	int longindex;
	int test_opt = 0;
	struct option options[] = {
		{ "test",         0, NULL, 't' },
		{ "module",       0, NULL, 'm' },
		{ "help",         0, NULL, 'h' }
	};

	while ((c = getopt_long(argc, argv, "tm:h", options, &longindex)) != -1) {
		switch (c) {
		case 't':
			test_opt = 1;
			break;
		case 'm':
			cpld_name = optarg[0];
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
	if (!test_opt) {
		if (argc < 1 || argc > 2) {
			fprintf(stderr, "You must specify a single register and may have an optional value to write.\n");
			exit(EXIT_FAILURE);
		}
		if (argc == 1)
			read_opt = 1;
		reg = strtol(argv[optind], NULL, 0);
		if (!read_opt)
			value = strtoll(argv[optind + 1], NULL, 0) & 0xffffffff;
	}
	xch = xgs_cpld_open();
	if (!xch) {
		fprintf(stderr, "Error opening cpld handle. %s.\n", strerror(errno));
		exit(EXIT_FAILURE);
	}
	if (test_opt) {
		rc = xgs_cpld_test(xch, cpld_name);
		if (rc < 0) {
			fprintf(stderr, "Error with cpld test. %s.\n", strerror(errno));
			exit(EXIT_FAILURE);
		}
	} else if (read_opt) {
		rc = xgs_cpld_read(xch, cpld_name, reg, &value);
		if (rc < 0) {
			fprintf(stderr, "Error with cpld read. %s.\n", strerror(errno));
			exit(EXIT_FAILURE);
		}
		printf("0x%8.8x\n", value);
	} else {
		rc = xgs_cpld_write(xch, cpld_name, reg, value);
		if (rc < 0) {
			fprintf(stderr, "Error with cpld write. %s.\n", strerror(errno));
			exit(EXIT_FAILURE);
		}
	}

	xgs_cpld_close(xch);
	exit(EXIT_SUCCESS);
}
