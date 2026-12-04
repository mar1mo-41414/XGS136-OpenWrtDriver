/*
 * Copyright 2025 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <getopt.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>

#include "xgs_platform.h"
#include "xgs_sff.h"

#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#define BIT(bit) (1 << (bit))

static void usage(const char *program)
{
	printf("Usage: %s [options] phy_num on|off\n"
	       "\n"
	       "Options:\n"
	       "  -l --label  Use label rather than phy number\n"
	       "  -h           Display this help information.\n"
	       , program);
}

int main(int argc, char *argv[])
{
	int rc;
	struct xgs_plt_handle *xph = NULL;
	int phy;
	int disable = 0;
	int use_label = 0;
	char *label = NULL;
	int phy_count;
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
			goto exit;
		default:
			usage(argv[0]);
			goto error_exit;
		}
	}
	argc -= optind - 1;
	argv += optind - 1;

	if (argc < 3) {
		fprintf(stderr, "%s: Too few arguments specified\n", program);
		goto error_exit;
	}

	if (argc > 3) {
		fprintf(stderr, "%s: Too many arguments specified\n", program);
		goto error_exit;
	}
	if (use_label) {
		label = strdup(argv[1]);
		phy = -2;
	} else {
		label = "";
		phy = strtol(argv[1], NULL, 0);
	}
	if (!strcmp(argv[2], "on")) {
		disable = 0;
	} else if (!strcmp(argv[2], "off")) {
		disable = 1;
	} else {
		fprintf(stderr, "%s: setting must be on or off\n", program);
		goto error_exit;
	}

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform handle. %s.\n", strerror(errno));
		goto error_exit;
	}
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy_count < 0) {
		fprintf(stderr, "Error getting phy count. %s.\n", strerror(errno));
		goto error_exit;
	}
	if (use_label && phy == -2) {
		rc = xgs_plt_find_phy_from_label(xph, label, &phy);
		if (rc < 0) {
			fprintf(stderr, "Error with label %s lookup. %s.\n", label, strerror(errno));
			goto error_exit;
		}
	}
	if (phy >= phy_count) {
		fprintf(stderr, "Invalid phy number %d must be 0-%d\n", phy, phy_count - 1);
		goto error_exit;
	}
	rc = xgs_sff_leddisable(phy, disable);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_sff_leddisable for phy %d. %s.\n", phy, strerror(errno));
		goto error_exit;
	}
	goto exit;

error_exit:
	if (xph)
		xgs_plt_close(xph);
	exit(EXIT_FAILURE);
exit:
	if (xph)
		xgs_plt_close(xph);
	exit(EXIT_SUCCESS);
}
