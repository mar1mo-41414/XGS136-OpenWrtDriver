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

void usage(const char *program)
{
	printf("Usage: %s option phy\n"
	       "\n"
	       "  -s phy       Set 4x breakout on QSFP or QSFP28 phy\n"
	       "  -t phy       Set 2x breakout on QSFP28 phy\n"
	       "  -c phy       Clear breakout on QSFP or QSFP28 phy\n"
	       "  -r           Clear all breakouts on all QSFP or QSFP28 phys\n"
	       "  -h           Display this help information.\n"
	       , program);
}

int main(int argc, char *argv[])
{
	int rc;
	int phy = 0;
	int set_opt = 0;
	int set_two_opt = 0;
	int clear_opt = 0;
	int clear_all_opt = 0;
	struct xgs_plt_handle *xph = NULL;
	int c;
	int longindex;
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "set",          1, NULL, 's' },
		{ "two",          1, NULL, 't' },
		{ "clear",        1, NULL, 'd' },
		{ "clear-all",    1, NULL, 'r' },
	};

	while ((c = getopt_long(argc, argv, "s:t:c:rh", options, &longindex)) != -1) {
		switch (c) {
		case 's':
			set_opt = 1;
			phy = strtol(optarg, NULL, 0);
			break;
		case 't':
			set_two_opt = 1;
			phy = strtol(optarg, NULL, 0);
			break;
		case 'c':
			clear_opt = 1;
			phy = strtol(optarg, NULL, 0);
			break;
		case 'r':
			clear_all_opt = 1;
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

	if ((set_opt + clear_opt + set_two_opt + clear_all_opt) != 1) {
		fprintf(stderr, "You must only select one of set (-s), two (-t) or clear (-c) clear-all (-r).");
		rc = -1;
		goto exit;
	}
	if (!set_opt && !clear_opt && !set_two_opt && !clear_all_opt) {
		fprintf(stderr, "You must select one of set (-s), two (-t) or clear (-c) clear-all (-r).");
		rc = -1;
		goto exit;
	}
	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform database. %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	if (set_opt) {
		rc = xgs_plt_set_breakout(xph, phy);
		if (rc < 0) {
			fprintf(stderr, "Error setting breakout. %s\n", strerror(errno));
			goto exit;
		}
	}
	if (set_two_opt) {
		rc = xgs_plt_set_two_breakout(xph, phy);
		if (rc < 0) {
			fprintf(stderr, "Error setting breakout. %s\n", strerror(errno));
			goto exit;
		}
	}
	if (clear_opt) {
		rc = xgs_plt_clear_breakout(xph, phy);
		if (rc < 0) {
			fprintf(stderr, "Error clearing breakout. %s\n", strerror(errno));
			goto exit;
		}
	}
	if (clear_all_opt) {
		rc = xgs_plt_clear_all_breakouts(xph);
		if (rc < 0) {
			fprintf(stderr, "Error clearing all breakouts. %s\n", strerror(errno));
			goto exit;
		}
	}
exit:
	if (xph)
		xgs_plt_close(xph);
	if (rc < 0)
		exit(EXIT_FAILURE);
	exit(EXIT_SUCCESS);
}
