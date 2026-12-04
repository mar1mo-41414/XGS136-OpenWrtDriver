/*
 * Copyright 2020 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <getopt.h>
#include <signal.h>
#include <termios.h>

#include "xgs_platform.h"
#include "xgs_reg.h"

/* Loop variable, used to kill process with ctrl-C*/
static volatile int notdone = 1;

#define XGS_NO_LED_OVERRIDE 1
#include "xgs_1us_led_bus.c"

/* Signal handler for app */
void intHandler(int dummy)
{
	printf("signal received %d\n", dummy);
	notdone = 0;
}

/* print port status for each port (debug) */
int print_port_stats(struct port_status *ports, int numPorts)
{
	int i;

	for (i = 0; i < numPorts; i++) {
		printf("\tport %d: link -> %d, speed ->  %d, rx_act -> %d, tx_act -> %d, tx_pkt -> 0x%lx, rx_pkt -> 0x%lx\n",
		       i, ports[i].link, ports[i].speed, ports[i].rx_act, ports[i].tx_act, ports[i].tx_act_last, ports[i].rx_act_last);
	}
	printf("\n\n");
	return 0;
}

/* app CLI help output */
void usage(const char *program)
{
	printf("Usage: %s [key]\n"
	       "\n"
	       "  -h           Display this help information.\n"
	       "  -m           Set Mode (MONITOR or TEST)\n"
	       "  -b           Blink Rate for Activity in seconds\n"
	       "  -d           Update cycle divisor\n"
	       "  -c           Blink count for Activity\n"
	       "  -a           Link/Act LED for TEST - 0: off, 1: on 2: blink\n"
	       "  -s           Speed Setting of TEST - 0:10/100M, 1:1G, 2:10G\n"
	       , program);
}

/* sample app main function */
int main(int argc, char *argv[])
{
	struct xgs_plt_handle *xph = NULL;
	int c;
	int longindex;
	int ret = 0;
	struct xgs_led_state xgs_leds;
	int leds_inited = 0;
	int sleepTime = 500000;
	char mode[16] = "MONITOR";
	int action = 0;
	int speed  = 0;
	int bcount = 0;
	int div    = 0;
	const char *system;

	/* Parse Args*/
	struct option options[] = {
		{ "mode",     1, NULL, 'm' },
		{ "action",   1, NULL, 'a' },
		{ "speed",    1, NULL, 's' },
		{ "bcount",   1, NULL, 'c' },
		{ "blink",    1, NULL, 'b' },
		{ "div",      1, NULL, 'd' },
		{ "help",     0, NULL, 'h' }
	};

	while ((c = getopt_long(argc, argv, "m:a:s:b:c:d:h", options, &longindex)) != -1) {
		switch (c) {
		case 'm':
			if (strlen(optarg) > 16) {
				printf("Invalid mode\n");
				return -1;
			}
			snprintf(mode, sizeof(mode), "%s", optarg);
			break;
		case 'a':
			action = (int)atol(optarg);
			break;
		case 's':
			speed = (int)atol(optarg);
			break;
		case 'b':
			sleepTime = ((float)atol(optarg)) * 1000000;
			break;
		case 'c':
			bcount = (int)atol(optarg);
			break;
		case 'd':
			div = (int)atol(optarg);
			break;
		case 'h':
			usage(argv[0]);
			exit(EXIT_SUCCESS);
		default:
			usage(argv[0]);
			exit(EXIT_FAILURE);
		}
	}

	printf("---------------- XGS LED Bus Controller  ----------------------\n");
	signal(SIGINT, intHandler);

	/* Open Platform Database */
	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform db. %s\n", strerror(errno));
		ret = -1;
		goto exit;
	}
	system = xgs_plt_me_get(xph, "assembly.partno");
	if (!system) {
		fprintf(stderr, "error getting assembly type\n");
		ret = -1;
		goto exit;
	}

	if (strncmp(system, "AMDA0202", 8)) {
		fprintf(stderr, "error this can only be used on a 1US\n");
		ret = -1;
		goto exit;
	}

	ret = xgs_led_bus_init(xph, &xgs_leds, div);
	if (ret) {
		fprintf(stderr, "xgs_led_bus_init failed\n");
		goto exit;
	}
	leds_inited = 1;

	if (!strcmp(mode, "MONITOR")) {
		printf("Starting poll loop at %f Hz, with %d skips\n", ((float)sleepTime) / 1000000, div);

		while (notdone) {
			xgs_led_bus_poll(&xgs_leds);
			xgs_usleep(sleepTime);
		}
	} else if (!strcmp(mode, "TEST")) {
		led_set(&xgs_leds, action, speed, bcount);
	} else {
		fprintf(stderr, "Invalid Mode\n");
		ret = -1;
		goto exit;
	}

exit:
	notdone = 1;
	if (leds_inited)
		xgs_led_bus_deinit(&xgs_leds);
	if (xph)
		xgs_plt_close(xph);
	if (ret < 0)
		exit(EXIT_FAILURE);
	else
		exit(EXIT_SUCCESS);
}
