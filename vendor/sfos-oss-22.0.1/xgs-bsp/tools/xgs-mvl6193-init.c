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

#include "xgs_platform.h"
#include "xgs_mdio.h"

void usage(const char *program)
{
	printf("Usage %s\n"
	       "\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int mvl6193_load(int bus, int addr)
{
	int rc = 0;
	int i;
	struct xgs_mdio_handle *xmh = NULL;

	xmh = xgs_mdio_open(bus);
	if (!xmh) {
		fprintf(stderr, "Error opening mdio handle. %s.\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	for (i = 0; i < 10; i++) {
		rc = xgs_mdio_write_switch(xmh, addr, i, 4, 0x7f);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mdio_write_switch\n");
			goto exit;
		}
	}
	rc = xgs_mdio_write_switch_dev(xmh, addr, 0, 4, 0xf002, 0x804d);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_mdio_write_switch_dev\n");
		goto exit;
	}
	rc = xgs_mdio_write_switch_dev(xmh, addr, 0, 4, 0x2000, 0x9140);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_mdio_write_switch_dev\n");
		goto exit;
	}
	rc = xgs_mdio_write_switch_phy(xmh, addr, 1, 0, 0, 0x9140);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_mdio_write_switch_phy\n");
		goto exit;
	}

exit:
	if (xmh)
		xgs_mdio_close(xmh);
	return rc;
}

static int mvl6193_init(struct xgs_plt_handle *xph)
{
	int rc = 0;
	const char *me;
	const char *mvl;
	const char *dev;
	char key[128];
	int bus;
	int addr;
	int count;

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.device1", me);
	dev = xgs_plt_get(xph, key);
	if (dev && !strcmp(dev, "88E6193X")) {
		snprintf(key, sizeof(key), "%s.device1.mdio", me);
		mvl = xgs_plt_get(xph, key);
		if (!mvl) {
			fprintf(stderr, "Error reading key %s\n", key);
			rc = -1;
			goto exit;
		}
		count = sscanf(mvl, "mdio22:%i:%i", &bus, &addr);
		if (count != 2) {
			fprintf(stderr, "Error parsing value %s\n", mvl);
			rc = -1;
			goto exit;
		}
		rc = mvl6193_load(bus, addr);
		if (rc < 0)
			goto exit;
	}
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	struct xgs_plt_handle *xph = NULL;
	int c;
	int longindex;
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
	};

	while ((c = getopt_long(argc, argv, "h", options, &longindex)) != -1) {
		switch (c) {
		case 'h':
			usage(argv[0]);
			exit(EXIT_SUCCESS);
		default:
			usage(argv[0]);
			exit(EXIT_FAILURE);
		}
	}

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform handle. %s.\n", strerror(errno));
		exit(EXIT_FAILURE);
	}

	rc = mvl6193_init(xph);
	if (rc < 0) {
		fprintf(stderr, "Error with mvl6193_init. %s.\n", strerror(errno));
		exit(EXIT_FAILURE);
	}

	if (xph)
		xgs_plt_close(xph);

	exit(EXIT_SUCCESS);
}
