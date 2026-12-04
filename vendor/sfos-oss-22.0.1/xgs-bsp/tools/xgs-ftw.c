/*
 * Copyright 2019 Sophos
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <getopt.h>
#include <errno.h>
#include <string.h>

#include <xgs_ftw.h>
#include <xgs_platform.h>

#define OPT_UNSET -1
#define OPT_ALL   -2

#ifndef BIT
#define BIT(x)          (1 << (x))
#endif

static void usage(const char *program)
{
	printf("Usage:\n\n"
	       "%s [options] [<port>]\n"
	       "   <port>                               Any port within a FTW bump pair\n"
	       "\n"
	       "Options:\n"
	       "  -s, --status                          Get FTW status for the FTW bump pair (default)\n"
	       "  -e, --enable-bypass                   Enable bypass on the FTW bump pair\n"
	       "  -d, --disable-bypass                  Disable bypass on the FTW bump pair\n"
	       "  -a, --arm                             Arm the FTW bump pair\n"
	       "  -u, --unarm                           Unarm the FTW bump pair\n"
	       "  -t, --timer {<seconds>|disable|reset} Arm/disable/reset watchdog timer\n"
	       "\nCommands:\n"
	       "  -h, --help                  show this help message and exit\n",
	       program);
}

static int print_port_status(struct xgs_ftw_handle *xfh, const char *port)
{
	const char *arm_status_s;
	const char *bypass_status_s;
	const char *bp_port;
	enum xgs_ftw_arm_status arm_status;
	enum xgs_ftw_bypass_status bypass_status;

	if (xgs_ftw_get_status(xfh, port, &bp_port, &arm_status, &bypass_status)) {
		fprintf(stderr, "Error: xgs_ftw_get_status: %s\n", strerror(errno));
		return -1;
	}

	if (bypass_status == xgs_ftw_bypass_status_not_ftw) {
		fprintf(stderr, "Error: Port %s is not a FTW port\n", port);
		return -1;
	}
	if (arm_status == xgs_ftw_arm_status_armed)
		arm_status_s = "armed";
	else if (arm_status == xgs_ftw_arm_status_unarmed)
		arm_status_s = "unarmed";
	else
		arm_status_s = "error";
	if (bypass_status == xgs_ftw_bypass_status_disabled)
		bypass_status_s = "disabled-bypass";
	else if (bypass_status == xgs_ftw_bypass_status_enabled)
		bypass_status_s = "enabled-bypass";
	else if (bypass_status == xgs_ftw_bypass_status_unknown)
		bypass_status_s = "unknown";
	else if (bypass_status == xgs_ftw_bypass_status_not_ftw)
		bypass_status_s = "no-FTW";
	else
		bypass_status_s = "error";

	/* Print the status */
	if (strcmp(port, bp_port) < 0)
		printf("Port %3s & %-3s: %-15s %-7s\n", port, bp_port,
		       bypass_status_s, arm_status_s);
	else
		printf("Port %3s & %-3s: %-15s %-7s\n", bp_port, port,
		       bypass_status_s, arm_status_s);

	return 0;
}

int check_ftw_port(struct xgs_ftw_handle *xfh, const char *port)
{
	const char *bp_port;
	enum xgs_ftw_arm_status arm_status;
	enum xgs_ftw_bypass_status bypass_status;

	if (!port)
		return 0;

	/* Verify its a port within a bump pair */
	if (xgs_ftw_get_status(xfh, port, &bp_port, &arm_status, &bypass_status)) {
		fprintf(stderr, "Error: xgs_ftw_get_status: %s\n", strerror(errno));
		return -1;
	}
	if (bypass_status == xgs_ftw_bypass_status_not_ftw) {
		fprintf(stderr, "Error: port %s is not within a bump pair\n", port);
		return -1;
	}
	return 0;
}

int set_port(struct xgs_ftw_handle *xfh, const char *port, int arm, int unarm, int enable, int disable, int status)
{
	if (arm && xgs_ftw_arm(xfh, port, xgs_ftw_arm_action_arm)) {
		fprintf(stderr, "Error arming port %s: %s\n", port, strerror(errno));
		return -1;
	} else if (unarm && xgs_ftw_arm(xfh, port, xgs_ftw_arm_action_unarm)) {
		fprintf(stderr, "Error unarming port %s: %s\n", port, strerror(errno));
		return -1;
	}
	if (disable && xgs_ftw_mode(xfh, port, xgs_ftw_bypass_mode_disable)) {
		fprintf(stderr, "Error setting port %s disabled: %s\n", port, strerror(errno));
		return -1;
	} else if (enable && xgs_ftw_mode(xfh, port, xgs_ftw_bypass_mode_enable)) {
		fprintf(stderr, "Error setting port %s active: %s\n", port, strerror(errno));
		return -1;
	}
	if (status) {
		if (arm || unarm || enable || disable)
			sleep(1); /* Let transition take effect */
		if (print_port_status(xfh, port))
			return -1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	const char *program = argv[0];
	int opt_arm = 0;
	int opt_unarm = 0;
	int opt_enable = 0;
	int opt_disable = 0;
	int opt_status = 0;
	int opt_timer = 0;
	int c;
	int option;
	struct xgs_ftw_handle *xfh = NULL;
	struct xgs_plt_handle *xph;
	int nports;
	int p;
	int bp_phy;
	const char *bp_port;
	const char *port;
	uint32_t ftw_trigger;
	int ftw_ports;
	const char *watchdog_timer_s;
	enum xgs_ftw_arm_status arm_status;
	enum xgs_ftw_bypass_status bypass_status;
	enum xgs_ftw_watchdog_timer_status watchdog_timer;
	const struct option options[] = {
		// Name      has_arg  flag  val
		{ "arm",            0, NULL, 'a'},
		{ "unarm",          0, NULL, 'u'},
		{ "enable-bypass",  0, NULL, 'e'},
		{ "disable-bypass", 0, NULL, 'd'},
		{ "status",         0, NULL, 's'},
		{ "timer",          1, NULL, 't'},
		{ "help",           0, NULL, 'h'},
		{NULL},
	};

	/* Parse the arguments and put into the cmd_list array */
	while ((c = getopt_long(argc, argv, "auedst:h", options, &option)) >= 0) {
		switch (c) {
		case 'a':
			opt_arm = 1;
			break;
		case 'u':
			opt_unarm = 1;
			break;
		case 'e':
			opt_enable = 1;
			break;
		case 'd':
			opt_disable = 1;
			break;
		case 's':
			opt_status = 1;
			break;
		case 't':
			if (strncmp(optarg, "res", 3) == 0) {
				opt_timer = -1; /* reset */
			} else if (strncmp(optarg, "dis", 3) == 0) {
				opt_timer = -2; /* disable */
			} else {
				opt_timer = strtol(optarg, NULL, 0);
				if (opt_timer <= 0) {
					fprintf(stderr, "Error: timer must be > 0\n");
					goto exit_failure;
				}
				if (opt_timer > 31) {
					fprintf(stderr, "Error: timer must be <= 31 seconds\n");
					goto exit_failure;
				}
			}
			break;
		case 'h':
			usage(program);
			goto exit;
		default:
			usage(program);
			goto exit_failure;
		}
	}

	if (argc - optind > 1) {
		fprintf(stderr, "Too many arguments\n");
		goto exit_failure;
	}
	if (opt_arm && opt_unarm) {
		fprintf(stderr, "--arm and --unarm flags are mutually exclusive\n");
		goto exit_failure;
	}
	if (opt_enable && opt_disable) {
		fprintf(stderr, "--enable-bypass and --disable-bypass flags are mutually exclusive\n");
		goto exit_failure;
	}
	if (!opt_arm && !opt_unarm && !opt_enable && !opt_disable && !opt_timer && !opt_status)
		opt_status = 1; /* default action */

	xfh = xgs_ftw_open();
	if (!xfh) {
		fprintf(stderr, "Error: xgs_ftw_open: %s\n", strerror(errno));
		goto exit_failure;
	}
	xph = xgs_ftw_get_platform_handle(xfh);

	if (argc - optind == 1) { /* [<port>] */
		port = argv[optind];
		if (check_ftw_port(xfh, port))
			goto exit_failure;
		if (set_port(xfh, port, opt_arm, opt_unarm, opt_enable, opt_disable, opt_status))
			goto exit_failure;
	} else {
		nports = xgs_plt_get_phy_count(xgs_ftw_get_platform_handle(xfh));
		ftw_ports = 0;
		for (p = 0; p < nports; p++) {
			port = xgs_plt_find_label_from_phy(xph, p);
			if (xgs_ftw_get_status(xfh, port, &bp_port, &arm_status, &bypass_status)) {
				fprintf(stderr, "Error: xgs_ftw_get_status: %s\n", strerror(errno));
				goto exit_failure;
			}
			if (bypass_status == xgs_ftw_bypass_status_not_ftw)
				continue; // Not a FTW port
			if (xgs_plt_find_phy_from_label(xph, bp_port, &bp_phy) < 0)
				goto exit_failure;
			if (p > bp_phy)
				continue; // port with its partner already done

			ftw_ports++;
			if (set_port(xfh, port, opt_arm, opt_unarm, opt_enable, opt_disable, opt_status))
				goto exit_failure;
		}
		if (ftw_ports == 0) {
			fprintf(stderr, "No FTW ports found\n");
			goto exit_failure;
		}
	}

	if (opt_timer == -1 && xgs_ftw_tickle_watchdog_timer(xfh)) {
		/* tickle timer */
		fprintf(stderr, "Error resetting watchdog timer: %s\n", strerror(errno));
		goto exit_failure;
	} else if (opt_timer == -2 && xgs_ftw_disable_watchdog_timer(xfh)) {
		/* disable timer */
		fprintf(stderr, "Error disabling watchdog timer: %s\n", strerror(errno));
		goto exit_failure;
	} else if (opt_timer > 0 && xgs_ftw_arm_watchdog_timer(xfh, opt_timer)) {
		fprintf(stderr, "Error setting watchdog timer of %d seconds: %s\n", opt_timer, strerror(errno));
		goto exit_failure;
	}
	if (opt_status) {
		if (xgs_ftw_watchdog_timer_status(xfh, &watchdog_timer, &ftw_trigger)) {
			fprintf(stderr, "Error: xgs_ftw_watchdog_timer_status: %s\n", strerror(errno));
			goto exit_failure;
		}
		if (watchdog_timer == xgs_ftw_watchdog_timer_status_armed)
			watchdog_timer_s = "armed";
		else if (watchdog_timer == xgs_ftw_watchdog_timer_status_disabled)
			watchdog_timer_s = "disabled";
		else if (watchdog_timer == xgs_ftw_watchdog_timer_status_timedout)
			watchdog_timer_s = "expired";
		else
			watchdog_timer_s = "error";
		printf("Watchdog timer: %s\n", watchdog_timer_s);
		if (ftw_trigger == 0)
			printf("FTW trigger   : OK\n");
		else if (ftw_trigger & BIT(0))
			printf("FTW trigger   : watchdog-timer-expired\n");
		else
			printf("FTW trigger   : power-fault\n");
	}
	goto exit;

exit_failure:
	if (xfh)
		xgs_ftw_close(xfh);
	return EXIT_FAILURE;
exit:
	if (xfh)
		xgs_ftw_close(xfh);
	return EXIT_SUCCESS;
}
