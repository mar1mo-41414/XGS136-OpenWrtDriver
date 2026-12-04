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
	printf("Usage: %s [options] phy_num\n"
	       "\n"
	       "  -l           Use label to specify the port to read PHY temperature for\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int print_phy_temperature(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int temp1;
	int temp2;

	rc = xgs_tmp_read_phy(xph, phy, &temp1, &temp2);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_tmp_read_phy for phy%d %s\n", phy, strerror(errno));
		goto exit;
	}

	printf("phy%d temperatures %d %d\n", phy, temp1, temp2);
	rc = 0;
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	struct xgs_plt_handle *xph = NULL;
	int phy;
	int phy_count;
	int use_label = 0;
	char *label = NULL;
	int c;
	int longindex;
	const char *program = argv[0];
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "label",        0, NULL, 'l' },
	};

	while ((c = getopt_long(argc, argv, "lh", options, &longindex)) != -1) {
		switch (c) {
		case 'l':
			use_label = 1;
			break;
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
	if (use_label) {
		label = strdup(argv[1]);
		phy = -2;
	} else {
		label = "";
		phy = strtol(argv[1], NULL, 0);
	}

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform database. %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	if (use_label) {
		rc = xgs_plt_find_phy_from_label(xph, label, &phy);
		if (rc < 0) {
			fprintf(stderr, "Error with label %s lookup. %s.\n", label, strerror(errno));
			rc = -1;
			goto exit;
		}
	}
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy_count < 0) {
		fprintf(stderr, "Error getting phy count. %s.\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	if (phy < 0 || phy >= phy_count) {
		fprintf(stderr, "Invalid phy number %d must be 0-%d\n", phy, phy_count - 1);
		rc = -1;
		goto exit;
	}
	rc = print_phy_temperature(xph, phy);
	if (rc < 0) {
		fprintf(stderr, "Error with print_phy_temperature. %s\n", strerror(errno));
		goto exit;
	}
exit:
	if (xph)
		xgs_plt_close(xph);
	if (rc < 0)
		exit(EXIT_FAILURE);
	exit(EXIT_SUCCESS);
}
