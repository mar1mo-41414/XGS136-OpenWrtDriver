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
#include "xgs_cpss_fec.h"

void usage(const char *program)
{
	printf("Usage: %s [options]\n"
	       "\n"
	       "  -b <bp>.<port> Specify the backplane port to read FC FEC counters for\n"
	       "  -h             Display this help information.\n"
	       "\n"
	       , program);
}

static int read_bp_port(struct xgs_plt_handle *xph, int bp, int bp_port, struct xgs_plt_port *port)
{
	int rc = 0;
	const char *me;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.bp%d.port%d", me, bp, bp_port);
	rc = xgs_plt_get_port(xph, key, port);
	if (rc < 0) {
		fprintf(stderr, "Error reading key %s\n", key);
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	struct xgs_plt_handle *xph = NULL;
	int bp;
	int bp_port;
	uint32_t corrected;
	uint32_t uncorrected;
	int count;
	struct xgs_plt_port port;
	int bopt = 0;
	int c;
	int longindex;
	const char *program = argv[0];
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "bp",           1, NULL, 'b' },
	};

	while ((c = getopt_long(argc, argv, "b:h", options, &longindex)) != -1) {
		switch (c) {
		case 'b':
			bopt = 1;
			count = sscanf(optarg, "%i.%i", &bp, &bp_port);
			if (count != 2) {
				fprintf(stderr, "Error parsing back plane entry %s\n", optarg);
				rc = -1;
				goto exit;
			}
			break;
		case 'h':
			usage(program);
			rc = 0;
			goto exit;
		default:
			usage(program);
			rc = -1;
			goto exit;
		}
	}

	if (!bopt) {
		fprintf(stderr, "You must specify -b\n");
		usage(program);
		rc = -1;
		goto exit;
	}

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform database. %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	rc = read_bp_port(xph, bp, bp_port, &port);
	if (rc < 0) {
		fprintf(stderr, "Error with read_bp_port\n");
		goto exit;
	}
	if (port.device) {
		rc = xgs_cpss_fec_read(xph, port.device, port.mac_port, "FC", &corrected, &uncorrected);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_cpss_fec_read %s\n", strerror(errno));
			goto exit;
		}
		printf("corrected %u uncorrected %u\n", corrected, uncorrected);
	} else {
		rc = -1;
		fprintf(stderr, "SoC ports are not supported.\n");
		goto exit;
	}
	rc = 0;
exit:
	if (xph)
		xgs_plt_close(xph);
	if (rc < 0)
		exit(EXIT_FAILURE);
	exit(EXIT_SUCCESS);
}
