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

static int label_opt;
static int lifport_opt;
static int devname_opt;
static int grandridge_opt;

void usage(const char *program)
{
	printf("Usage: %s option\n"
	       "\n"
	       "  -b           Print port MAC addresses with labels\n"
	       "  -f           Print port MAC addresses with lifport\n"
	       "  -d           Print devnames with labels\n"
	       "  -g           Print grand ridge index with lifport and PCIe id\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int check_nic(struct xgs_plt_handle *xph, char *devname, int eth)
{
	int rc = 0;
	int phy;
	int nic;
	const char *me;
	char key[128];

	me = xgs_plt_get_me(xph);
	rc = snprintf(key, sizeof(key), "%s.eth%d.phy", me, eth);
	if (rc < 0 || rc >= (int)sizeof(key)) {
		fprintf(stderr, "Error with string truncation\n");
		rc = -1;
		goto exit;
	}
	rc = xgs_plt_get_int(xph, key, &phy);
	if (rc < 0) {
		fprintf(stderr, "Error with plt_get of phy for eth%d\n", eth);
		goto exit;
	}
	rc = snprintf(key, sizeof(key), "%s.phy%d.nic", me, phy);
	if (rc < 0 || rc >= (int)sizeof(key)) {
		fprintf(stderr, "Error with string truncation\n");
		rc = -1;
		goto exit;
	}
	/* if no nic entry, we're done */
	rc = xgs_plt_get_int(xph, key, &nic);
	if (rc < 0) {
		rc = 0;
		goto exit;
	}
	rc = xgs_plt_check_nic_from_devname(devname, nic);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_plt_check_nic_from_devname %s phy %d eth %d nic %d\n", devname, phy, eth, nic);
		rc = -1;
		goto exit;
	}

	rc = 0;
exit:
	return rc;
}

static int print_mac_address(struct xgs_plt_handle *xph, int eth, const char *dblabel, const char *lsuf)
{
	int rc = 0;
	const char *me;
	const char *dbmac;
	const char *dblifport = "NA";
	char key[128];
	char label[128];
	char *devname;
	struct xgs_plt_port port;
	int index = 0;
	char *pciei = NULL;

	rc = snprintf(label, sizeof(label), "%s%s", dblabel, lsuf);
	if (rc < 0 || rc >= (int)sizeof(label)) {
		fprintf(stderr, "Error with string truncation\n");
		rc = -1;
		goto exit;
	}
	me = xgs_plt_get_me(xph);
	rc = snprintf(key, sizeof(key), "%s.eth%d.mac", me, eth);
	if (rc < 0 || rc >= (int)sizeof(key)) {
		fprintf(stderr, "Error with string truncation\n");
		rc = -1;
		goto exit;
	}
	dbmac = xgs_plt_get(xph, key);
	if (!dbmac) {
		fprintf(stderr, "Error finding key %s\n", key);
		rc = -1;
		goto exit;
	}
	if (lifport_opt || grandridge_opt) {
		rc = snprintf(key, sizeof(key), "%s.eth%d.lifport", me, eth);
		if (rc < 0 || rc >= (int)sizeof(key)) {
			fprintf(stderr, "Error with string truncation\n");
			rc = -1;
			goto exit;
		}
		dblifport = xgs_plt_get(xph, key);
		if (!dblifport) {
			fprintf(stderr, "Error finding key %s\n", key);
			rc = -1;
			goto exit;
		}
	}
	if (devname_opt) {
		devname = xgs_plt_find_devname_from_mac(dbmac);
		if (!devname) {
			fprintf(stderr, "Error finding port with MAC %s\n", dbmac);
			goto exit;
		}
		rc = check_nic(xph, devname, eth);
		if (rc < 0) {
			fprintf(stderr, "Error with port NIC entry match for %s\n", devname);
			goto exit;
		}
		printf("%s, %s\n", devname, label);
		free(devname);
	}
	if (grandridge_opt) {
		snprintf(key, sizeof(key), "%s.eth%d.port", me, eth);
		rc = xgs_plt_get_port(xph, key, &port);
		if (rc < 0) {
			fprintf(stderr, "Error reading key %s\n", key);
			goto exit;
		}
		index = port.mac_port;
		pciei = xgs_plt_find_pciei_from_index(index);
		if (!pciei) {
			fprintf(stderr, "Error finding pcie id from index %d\n", index);
			goto exit;
		}
	}
	if (label_opt)
		printf("%s, %s\n", dbmac, label);
	if (lifport_opt)
		printf("%s, %s\n", dbmac, dblifport);
	if (grandridge_opt)
		printf("%3d, %3s, %s\n", index, dblifport, pciei);
	rc = 0;
exit:
	return rc;
}

static int print_mac_address_table(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int p;
	int phy_count;
	const char *me;
	const char *dblabel;
	const char *dbeth;
	int eth;
	int eth1;
	int eth2;
	int eth3;
	int count;
	char key[128];

	phy_count = xgs_plt_get_phy_count(xph);
	me = xgs_plt_get_me(xph);
	for (p = 0; p < phy_count; p++) {
		rc = snprintf(key, sizeof(key), "%s.phy%d.label", me, p);
		if (rc < 0 || rc >= (int)sizeof(key)) {
			fprintf(stderr, "Error with string truncation\n");
			rc = -1;
			goto exit;
		}
		dblabel = xgs_plt_get(xph, key);
		if (!dblabel) {
			fprintf(stderr, "Error finding key %s\n", key);
			rc = -1;
			goto exit;
		}
		rc = snprintf(key, sizeof(key), "%s.phy%d.eth", me, p);
		if (rc < 0 || rc >= (int)sizeof(key)) {
			fprintf(stderr, "Error with string truncation\n");
			rc = -1;
			goto exit;
		}
		dbeth = xgs_plt_get(xph, key);
		if (!dbeth) {
			fprintf(stderr, "Error finding key %s\n", key);
			rc = -1;
			goto exit;
		}
		count = sscanf(dbeth, "%i:%i:%i:%i", &eth, &eth1, &eth2, &eth3);
		if (count == 4) {
			rc = print_mac_address(xph, eth, dblabel, "b1");
			if (rc < 0)
				goto exit;
			rc = print_mac_address(xph, eth1, dblabel, "b2");
			if (rc < 0)
				goto exit;
			rc = print_mac_address(xph, eth2, dblabel, "b3");
			if (rc < 0)
				goto exit;
			rc = print_mac_address(xph, eth3, dblabel, "b4");
			if (rc < 0)
				goto exit;
			continue;
		} else if (count == 2) {
			rc = print_mac_address(xph, eth, dblabel, "b1");
			if (rc < 0)
				goto exit;
			rc = print_mac_address(xph, eth1, dblabel, "b2");
			if (rc < 0)
				goto exit;
		} else if (count == 1) {
			rc = print_mac_address(xph, eth, dblabel, "");
			if (rc < 0)
				goto exit;
			continue;
		} else {
			fprintf(stderr, "Error parsing eth entry %s for phy%d\n", dbeth, p);
			rc = -1;
			goto exit;
		}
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
		{ "label",        0, NULL, 'b' },
		{ "lifport",      0, NULL, 'f' },
		{ "devname",      0, NULL, 'd' },
		{ "grandridge",   0, NULL, 'g' },
	};

	while ((c = getopt_long(argc, argv, "gbfdh", options, &longindex)) != -1) {
		switch (c) {
		case 'b':
			label_opt = 1;
			break;
		case 'f':
			lifport_opt = 1;
			break;
		case 'd':
			devname_opt = 1;
			break;
		case 'g':
			grandridge_opt = 1;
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

	if (label_opt + lifport_opt + devname_opt + grandridge_opt != 1) {
		fprintf(stderr, "You must select one of label (-b) or lifport (-f) or devname (-d) or grandridge(-g).\n");
		usage(argv[0]);
		rc = -1;
		goto exit;
	}
	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform database. %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	rc = print_mac_address_table(xph);
	if (rc < 0) {
		fprintf(stderr, "Error searching database. %s\n", strerror(errno));
		goto exit;
	}
exit:
	if (xph)
		xgs_plt_close(xph);
	if (rc < 0)
		exit(EXIT_FAILURE);
	exit(EXIT_SUCCESS);
}
