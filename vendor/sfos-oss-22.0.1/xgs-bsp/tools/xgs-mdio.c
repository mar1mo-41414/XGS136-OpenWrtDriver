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
#include <signal.h>

#include "xgs_mdio.h"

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
	printf("Usage for clause 45 is: %s bus addr dev.register [value]\n"
	       "      for clause 22 is: %s bus addr register [value]\n"
	       "\n"
	       "  -h           Display this help information.\n"
	       "  -tbus:addr:dev.reg:mask or bus:addr:reg:mask test connection\n"
	       "     The test will write to masked bits, it just does not compare them.\n"
	       "     The mvl1543 has an LED register scratch at clause 45 3.0x8070\n"
	       "     The mvl1543 has an LED register scratch at paged clause 22 3.16\n"
	       "     The mvl5113 has an LED register scratch at 0X1F.0xF434\n"
	       "     The aqr412c has a scratch pad register at 0x1e.0x0383\n"
	       "     The mvl3610 has a scratch pad register at 1.0xc003 and 1.0xc004\n"
	       "  -k           Locked write/read uio transaction for test.\n"
	       "  -a           Amethyst switch access. Use clause 45 syntax.\n"
	       "  -l           Amethyst switch LED access. Use clause 45 syntax.\n"
	       "  -z           Amethyst switch QUEUE CONTROLLER access. Use clause 45 syntax.\n"
	       "  -c           Amethyst switch QUEUE Counters access. Use clause 45 syntax. Read Only.\n"
	       "  -f           Amethyst switch FLOW CONTROL access. Use clause 45 syntax.\n"
	       "  -d <port>    Amethyst switch dev access. Use clause 45 syntax.\n"
	       "  -y <port>    Amethyst switch phy access. Use clause 45 syntax.\n"
	       "  -p           mvl1543 paged clause 22 access. Use clause 45 syntax.\n"
	       "  -q Test for switch bus queue ready. Does nothing if there are no switch buses.\n"
	       , program, program);
}

void test_mdio(int clause, int bus, int addr, int dev, int reg, int mask)
{
	int rc = 0;
	int i;
	struct xgs_mdio_handle *xmh = NULL;
	uint16_t value;
	uint16_t value2;

	xmh = xgs_mdio_open(bus);
	if (!xmh) {
		fprintf(stderr, "Error opening mdio handle. %s.\n", strerror(errno));
		exit(EXIT_FAILURE);
	}

	xgs_mdio_set_mode(xmh, 1);
	for (i = 0; i < 0x10000; i++) {
		if (clause == 22)
			rc = xgs_mdio_write22(xmh, addr, reg, i & 0xffff);
		else if (clause == 45)
			rc = xgs_mdio_write45(xmh, addr, dev, reg, i & 0xffff);
		else if (clause == 1543)
			rc = xgs_mdio_write22_1543(xmh, addr, dev, reg, i & 0xffff);
		else if (clause == 6193)
			rc = xgs_mdio_write22_read22_uio(xmh, addr, reg, i & 0xffff, &value2);
		else
			rc = -1;
		if (rc < 0) {
			fprintf(stderr, "error with xgs_mdio_write%d %s\n", clause, strerror(errno));
			goto exit;
		}
		if (clause == 22)
			rc = xgs_mdio_read22(xmh, addr, reg, &value);
		else if (clause == 45)
			rc = xgs_mdio_read45(xmh, addr, dev, reg, &value);
		else if (clause == 1543)
			rc = xgs_mdio_read22_1543(xmh, addr, dev, reg, &value);
		else if (clause == 6193)
			value = value2;
		else
			rc = -1;
		if (rc < 0) {
			fprintf(stderr, "error with xgs_mdio_read%d %s\n", clause, strerror(errno));
			goto exit;
		}
		if ((value & mask) != (i & mask)) {
			rc = -1;
			fprintf(stderr, "Error with compare of written vs read value. %d wrote 0x%4.4x read 0x%4.4x\n", i, i & mask, value & mask);
			goto exit;
		}
		if (!notdone) {
			rc = -1;
			goto exit;
		}
	}
	rc = 0;
exit:
	if (xmh) {
		xgs_mdio_set_mode(xmh, 0);
		xgs_mdio_close(xmh);
	}
	if (rc)
		exit(EXIT_FAILURE);
	else
		exit(EXIT_SUCCESS);
}

int main(int argc, char *argv[])
{
	int rc;
	int read_opt = 0;
	int bus;
	int addr;
	int dev;
	int reg;
	int mask;
	int port = 0;
	uint16_t value;
	int clause = 0;
	struct xgs_mdio_handle *xmh = NULL;
	int count;
	int test_opt = 0;
	int amethyst_opt = 0;
	int amethyst_led_opt = 0;
	int amethyst_queue_opt = 0;
	int amethyst_queue_cnt_opt = 0;
	int amethyst_flow_ctrl_opt = 0;
	int amethyst_dev_opt = 0;
	int amethyst_phy_opt = 0;
	int page22_opt = 0;
	int queue_opt = 0;
	int locked_opt = 0;
	int c;
	int longindex;
	struct option options[] = {
		{ "help",               0, NULL, 'h' },
		{ "amethyst",           0, NULL, 'a' },
		{ "amethyst-led",       0, NULL, 'l' },
		{ "amethyst-queue",     0, NULL, 'z' },
		{ "amethyst-queue-ctr", 0, NULL, 'c' },
		{ "amethyst-flow-ctrl", 0, NULL, 'f' },
		{ "amethyst-dev",       1, NULL, 'd' },
		{ "amethyst-phy",       1, NULL, 'y' },
		{ "test",               1, NULL, 't' },
		{ "queue",              0, NULL, 'q' },
		{ "locked",             0, NULL, 'k' },
	};

	while ((c = getopt_long(argc, argv, "t:alzcfd:y:pqkh", options, &longindex)) != -1) {
		switch (c) {
		case 'q':
			queue_opt = 1;
			break;
		case 'k':
			locked_opt = 1;
			break;
		case 'a':
			amethyst_opt = 1;
			break;
		case 'l':
			amethyst_led_opt = 1;
			break;
		case 'z':
			amethyst_queue_opt = 1;
			break;
		case 'c':
			amethyst_queue_cnt_opt = 1;
			break;
		case 'f':
			amethyst_flow_ctrl_opt = 1;
			break;
		case 'd':
			port = strtol(optarg, NULL, 0);
			amethyst_dev_opt = 1;
			break;
		case 'y':
			port = strtol(optarg, NULL, 0);
			amethyst_phy_opt = 1;
			break;
		case 'p':
			page22_opt = 1;
			break;
		case 't':
			test_opt = 1;
			clause = 45;
			count = sscanf(optarg, "%i:%i:%i.%i:%i", &bus, &addr, &dev, &reg, &mask);
			if (count != 5) {
				clause = 22;
				count = sscanf(optarg, "%i:%i:%i:%i", &bus, &addr, &reg, &mask);
				if (count != 4) {
					fprintf(stderr, "The -t option requires bus:addr:dev.reg:mask or bus:addr:reg:mask\n");
					goto error_exit;
				}
			}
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

	if (page22_opt)
		clause = 1543;
	if (locked_opt)
		clause = 6193;
	if (test_opt)
		test_mdio(clause, bus, addr, dev, reg, mask);
	if (queue_opt) {
		fprintf(stderr, "Waiting for switch bus message queue ready\n");
		rc = xgs_mdio_wait_for_switch_bus_ready(300);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mdio_wait_for_switch_bus_ready %s\n", strerror(errno));
			goto error_exit;
		}
		goto exit;
	}
	argc = argc - optind + 1;
	if (argc < 4 || argc > 5) {
		fprintf(stderr, "You must specify a single register and may have an optional value to write.\n");
		usage(argv[0]);
		goto error_exit;
	}
	if (argc == 4)
		read_opt = 1;
	bus = strtol(argv[optind], NULL, 0);
	addr = strtol(argv[optind + 1], NULL, 0);
	clause = 45;
	rc = sscanf(argv[optind + 2], "%i.%i", &dev, &reg);
	if (rc == 1) {
		reg = dev;
		dev = 0;
		clause = 22;
	} else if (rc != 2) {
		fprintf(stderr, "You must specify a single register and may have an optional value to write.\n");
		usage(argv[0]);
		goto error_exit;
	}
	if (page22_opt)
		clause = 1543;
	if (!read_opt)
		value = strtoll(argv[optind + 3], NULL, 0) & 0xffff;

	xmh = xgs_mdio_open(bus);
	if (!xmh) {
		fprintf(stderr, "Error opening mdio handle. %s.\n", strerror(errno));
		goto error_exit;
	}
	if (read_opt) {
		if (clause == 22)
			rc = xgs_mdio_read22(xmh, addr, reg, &value);
		else if (amethyst_opt)
			rc = xgs_mdio_read_switch(xmh, addr, dev, reg, &value);
		else if (amethyst_led_opt)
			rc = xgs_mdio_read_switch_led(xmh, addr, dev, reg, &value);
		else if (amethyst_queue_opt)
			rc = xgs_mdio_read_switch_queue(xmh, addr, dev, reg, &value);
		else if (amethyst_queue_cnt_opt)
			rc = xgs_mdio_read_switch_queue_counters(xmh, addr, dev, reg, &value);
		else if (amethyst_flow_ctrl_opt)
			rc = xgs_mdio_read_switch_fc(xmh, addr, dev, reg, &value);
		else if (amethyst_dev_opt)
			rc = xgs_mdio_read_switch_dev(xmh, addr, port, dev, reg, &value);
		else if (amethyst_phy_opt)
			rc = xgs_mdio_read_switch_phy(xmh, addr, port, dev, reg, &value);
		else if (page22_opt)
			rc = xgs_mdio_read22_1543(xmh, addr, dev, reg, &value);
		else
			rc = xgs_mdio_read45(xmh, addr, dev, reg, &value);
		if (rc < 0) {
			fprintf(stderr, "Error with mdio read. %s.\n", strerror(errno));
			goto error_exit;
		}
		printf("0x%4.4x\n", value);
	} else {
		if (clause == 22)
			rc = xgs_mdio_write22(xmh, addr, reg, value);
		else if (amethyst_opt)
			rc = xgs_mdio_write_switch(xmh, addr, dev, reg, value);
		else if (amethyst_led_opt)
			rc = xgs_mdio_write_switch_led(xmh, addr, dev, reg, value);
		else if (amethyst_queue_opt)
			rc = xgs_mdio_write_switch_queue(xmh, addr, dev, reg, value);
		else if (amethyst_flow_ctrl_opt)
			rc = xgs_mdio_write_switch_fc(xmh, addr, dev, reg, value);
		else if (amethyst_dev_opt)
			rc = xgs_mdio_write_switch_dev(xmh, addr, port, dev, reg, value);
		else if (amethyst_phy_opt)
			rc = xgs_mdio_write_switch_phy(xmh, addr, port, dev, reg, value);
		else if (page22_opt)
			rc = xgs_mdio_write22_1543(xmh, addr, dev, reg, value);
		else
			rc = xgs_mdio_write45(xmh, addr, dev, reg, value);
		if (rc < 0) {
			fprintf(stderr, "Error with mdio write. %s.\n", strerror(errno));
			goto error_exit;
		}
	}
	goto exit;

error_exit:
	if (xmh)
		xgs_mdio_close(xmh);
	exit(EXIT_FAILURE);
exit:
	xgs_mdio_close(xmh);
	exit(EXIT_SUCCESS);
}
