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

#include "xgs_nct_gpio.h"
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
	printf("Usage: %s device register [value]\n"
	       "       %s -g pin [value]\n"
	       "  -g           GPIO pin access.\n"
	       "  -h           Display this help information.\n"
	       , program, program);
}

int main(int argc, char *argv[])
{
	int rc;
	int read_opt = 0;
	int reg;
	int pin;
	uint8_t device;
	uint8_t value;
	int ivalue;
	struct xgs_nct_handle *xnh = NULL;
	int g_opt = 0;
	int c;
	int longindex;
	struct option options[] = {
		{ "gpio",         0, NULL, 'g' },
		{ "help",         0, NULL, 'h' }
	};

	while ((c = getopt_long(argc, argv, "gh", options, &longindex)) != -1) {
		switch (c) {
		case 'g':
			g_opt = 1;
			break;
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
	if (g_opt) {
		if (argc < 1 || argc > 2) {
			fprintf(stderr, "You must specify a single pin and may have an optional value to write.\n");
			goto error_exit;
		}
		if (argc == 1)
			read_opt = 1;
		pin = strtol(argv[optind], NULL, 0);
		if (!read_opt)
			ivalue = strtoll(argv[optind + 1], NULL, 0) & 1;
	} else {
		if (argc < 2 || argc > 3) {
			fprintf(stderr, "You must specify a device and register and may have an optional value to write.\n");
			goto error_exit;
		}
		if (argc == 2)
			read_opt = 1;
		device = strtol(argv[optind], NULL, 0);
		reg = strtol(argv[optind + 1], NULL, 0);
		if (!read_opt)
			value = strtoll(argv[optind + 2], NULL, 0) & 0xff;
	}

	xnh = xgs_nct_open();
	if (!xnh) {
		fprintf(stderr, "Error opening nct handle. %s.\n", strerror(errno));
		goto error_exit;
	}
	if (g_opt) {
		if (read_opt) {
			rc = xgs_nct_pin_get(xnh, pin, &ivalue);
			if (rc < 0) {
				fprintf(stderr, "Error with xgs_nct_pin_get. %s.\n", strerror(errno));
				goto error_exit;
			}
			printf("%d\n", ivalue);
		} else {
			rc = xgs_nct_pin_set(xnh, pin, ivalue);
			if (rc < 0) {
				fprintf(stderr, "Error with xgs_nct_pin_set. %s.\n", strerror(errno));
				goto error_exit;
			}
		}
	} else {
		if (read_opt) {
			rc = xgs_nct_ia_readb(xnh, device, reg, &value);
			if (rc < 0) {
				fprintf(stderr, "Error with xgs_nct_ia_readb. %s.\n", strerror(errno));
				goto error_exit;
			}
			printf("0x%2.2x\n", value);
		} else {
			rc = xgs_nct_ia_writeb(xnh, device, reg, value);
			if (rc < 0) {
				fprintf(stderr, "Error with xgs_nct_ia_writeb. %s.\n", strerror(errno));
				goto error_exit;
			}
		}
	}
	goto exit;
error_exit:
	if (xnh)
		xgs_nct_close(xnh);
	exit(EXIT_FAILURE);
exit:
	if (xnh)
		xgs_nct_close(xnh);
	exit(EXIT_SUCCESS);
}
