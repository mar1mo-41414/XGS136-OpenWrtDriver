/*
 * Copyright Sophos 2020
 */

#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <stdint.h>
#include <fcntl.h>
#include <string.h>
#include <sys/file.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <getopt.h>

#include "xgs_platform.h"
#include "xgs_tmp.h"

void usage(const char *program)
{
	printf("Usage: %s [options] device_num\n"
	       "\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int print_cpss_temperature(struct xgs_plt_handle *xph, int device_num)
{
	int rc = 0;
	int temp;

	rc = xgs_tmp_read_cpss(xph, device_num, &temp);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_tmp_read_cpss device%d %s\n", device_num, strerror(errno));
		goto exit;
	}
	printf("device%d temperature %d\n", device_num, temp);
	rc = 0;
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	struct xgs_plt_handle *xph = NULL;
	int device_num;
	int c;
	int longindex;
	const char *program = argv[0];
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
	};

	while ((c = getopt_long(argc, argv, "h", options, &longindex)) != -1) {
		switch (c) {
		case 'h':
			usage(argv[0]);
			rc = 0;
			goto exit;
		default:
			usage(argv[0]);
			rc = -1;
			goto exit;
		}
	}
	argc -= optind - 1;
	argv += optind - 1;

	if (argc < 2) {
		fprintf(stderr, "%s: Too few arguments specified\n", program);
		rc = -1;
		goto exit;
	}

	if (argc > 2) {
		fprintf(stderr, "%s: Too many arguments specified\n", program);
		rc = -1;
		goto exit;
	}
	device_num = strtol(argv[1], NULL, 0);
	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform database. %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	rc = print_cpss_temperature(xph, device_num);
	if (rc < 0) {
		fprintf(stderr, "Error with print_cpss_temperature. %s\n", strerror(errno));
		goto exit;
	}
exit:
	if (xph)
		xgs_plt_close(xph);
	if (rc < 0)
		exit(EXIT_FAILURE);
	exit(EXIT_SUCCESS);
}
