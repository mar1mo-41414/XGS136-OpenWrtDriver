/*
 * Copyright 2019 Sophos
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
	printf("Usage: %s [options] phy_num|all left_setting right_setting\n"
	       "\n"
	       "Settings are 0 for off, 1 for low speed color, 2 for high speed color,\n"
	       "    3 for resume normal operation, 4 for medium speed\n"
	       "1G RJ45 LED low speed color is green, high speed color is amber\n"
	       "2.5G RJ45 left LED is green, right LED low speed color is green, high speed color is amber\n"
	       "10G RJ45 left LED is green, right LED low speed color is green, medium speed color is amber,\n"
	       "    high speed color is blue\n"
	       "SFP/SFP+/QSFP left LED low speed/high speed color is green\n"
	       "SFP+ right LED low speed color is amber, high speed color is blue\n"
	       "You must have the left LED lit on SFP+ to turn on right LED\n"
	       "SFP right LED is off\n"
	       "QSFP right LED is off\n"
	       "A number of port's LEDs may be ganged for testing. All LEDs in the gang will change.\n"
	       "Requires xgs-sff-event daemon to be running along with NetAgent and switch agent.\n"
	       "\n"
	       "Options:\n"
	       "  -l --label  Use label rather than phy number\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int phy_led(int mq, int phy, int left_setting, int right_setting)
{
	int rc = 0;
	int count;
	char led_event_buffer[XGS_LED_MSG_BUFFER_SIZE];

	memset(led_event_buffer, 0, sizeof(led_event_buffer));
	count = snprintf(led_event_buffer, XGS_LED_MAX_MSG_SIZE, "ledset %d %d %d", phy, left_setting, right_setting);
	if (count < 0) {
		rc = count;
		goto exit;
	}
	rc = mq_send(mq, led_event_buffer, count + 1, 0);
exit:
	return rc;
}

static int all_phy_led(struct xgs_plt_handle *xph, int mq, int left_setting, int right_setting)
{
	int rc = 0;
	int phy_count;
	int p;

	phy_count = xgs_plt_get_phy_count(xph);
	if (phy_count < 0) {
		fprintf(stderr, "Error getting phy_count. %s.\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	for (p = 0; p < phy_count; p++) {
		rc = phy_led(mq, p, left_setting, right_setting);
		if (rc < 0)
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
	int phy;
	int left_setting = 0;
	int right_setting = 0;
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

	if (argc < 4) {
		fprintf(stderr, "%s: Too few arguments specified\n", program);
		goto error_exit;
	}

	if (argc > 4) {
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
	sscanf(argv[2], "%i", &left_setting);
	if (left_setting < 0 || left_setting > 3) {
		fprintf(stderr, "%s: setting must be 0 - 3\n", program);
		goto error_exit;
	}
	sscanf(argv[3], "%i", &right_setting);
	if (right_setting < 0 || right_setting > 4) {
		fprintf(stderr, "%s: setting must be -1 - 2\n", program);
		goto error_exit;
	}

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
	if (phy >= phy_count) {
		fprintf(stderr, "Invalid phy number %d must be 0-%d\n", phy, phy_count);
		goto error_exit;
	}
	if (use_label && phy == -2) {
		rc = xgs_plt_find_phy_from_label(xph, label, &phy);
		if (rc < 0) {
			fprintf(stderr, "Error with label %s lookup. %s.\n", label, strerror(errno));
			goto error_exit;
		}
	}
	if (phy == -1) {
		rc = all_phy_led(xph, led_event_mq, left_setting, right_setting);
		if (rc < 0) {
			fprintf(stderr, "Error with all_phy_led. %s.\n", strerror(errno));
			goto error_exit;
		}
	} else {
		rc = phy_led(led_event_mq, phy, left_setting, right_setting);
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
