/*
 * Copyright 2020 Sophos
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
#include <mqueue.h>

#include "xgs_platform.h"
#include "xgs_led.h"

#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#define BIT(bit) (1 << (bit))

static void usage(const char *program)
{
	printf("Usage: %s [options] phy_num|all duration\n"
	       "\n"
	       "Options:\n"
	       "  -l --label  Use label rather than phy number\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int phy_led(int mq, int phy, int duration)
{
	int rc = 0;
	int count;
	char led_event_buffer[XGS_LED_MSG_BUFFER_SIZE];

	memset(led_event_buffer, 0, sizeof(led_event_buffer));
	count = snprintf(led_event_buffer, XGS_LED_MAX_MSG_SIZE, "ledidentify %d %d", phy, duration);
	if (count < 0) {
		rc = count;
		goto exit;
	}
	rc = mq_send(mq, led_event_buffer, count + 1, 0);
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	struct xgs_plt_handle *xph = NULL;
	int phy;
	int duration = 0;
	int use_label = 0;
	char *label = NULL;
	int phy_count;
	struct mq_attr attr;
	int led_event_mq = -1;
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
	if (strncmp(argv[1], "all", 3)) {
		if (use_label) {
			label = strdup(argv[1]);
			phy = -2;
		} else {
			label = "";
			phy = strtol(argv[1], NULL, 0);
		}
	} else {
		phy = -1;
	}
	sscanf(argv[2], "%i", &duration);

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform handle. %s.\n", strerror(errno));
		goto error_exit;
	}
	led_event_mq = mq_open(XGS_LED_MSG_Q_NAME, O_WRONLY, XGS_LED_QUEUE_PERMISSIONS, &attr);
	if (led_event_mq == -1) {
		fprintf(stderr, "Error in mq_open %s\n", strerror(errno));
		fprintf(stderr, "Is xgs-sff-event running?\n");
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
	if (phy == -1) {
		for (phy = 0; phy < phy_count; phy++) {
			rc = phy_led(led_event_mq, phy, duration);
			if (rc < 0) {
				fprintf(stderr, "Error with phy_led for phy %d. %s.\n", phy, strerror(errno));
				goto error_exit;
			}
		}
	} else {
		rc = phy_led(led_event_mq, phy, duration);
		if (rc < 0) {
			fprintf(stderr, "Error with phy_led for phy %d. %s.\n", phy, strerror(errno));
			goto error_exit;
		}
	}
	goto exit;

error_exit:
	if (xph)
		xgs_plt_close(xph);
	if (led_event_mq > -1)
		mq_close(led_event_mq);
	exit(EXIT_FAILURE);
exit:
	if (xph)
		xgs_plt_close(xph);
	if (led_event_mq > -1)
		mq_close(led_event_mq);
	exit(EXIT_SUCCESS);
}
