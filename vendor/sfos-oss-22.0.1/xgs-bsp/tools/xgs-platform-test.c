/*
 * Copyright Sophos
 */

#define _GNU_SOURCE
#include <stdlib.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <getopt.h>
#include <syslog.h>

#include "xgs_platform.h"

#define DB_FILENAME "/tmp/sophos_platform.bin"
#define UBUNTU_TEST_FILENAME "/etc/os-release"

void usage(const char *program)
{
	printf("Usage: %s\n"
	       "\n"
	       "  -h           Display this help information.\n"
	       "  -u           Start up tests.\n"
	       , program);
}

static void mac_add(struct xgs_plt_mac *mac, struct xgs_plt_mac *mac_base, int val)
{
	int i;
	uint32_t tmp;
	uint32_t carry = val;

	memcpy(mac->b, mac_base->b, 6);
	for (i = 0; carry && i < 6; i++) {
		tmp = mac->b[5 - i] + carry;
		carry = tmp >> 8;
		tmp &= 0xff;
		mac->b[5 - i] = tmp;
	}
}

static int test_mac_pool(struct xgs_plt_handle *xph, char slotid, struct xgs_plt_mac *mac)
{
	int rc = 0;
	int error = 0;
	static char last_slotid = -1;
	static int pool_size;
	char slots[20];
	static struct xgs_plt_mac mac_base;
	static struct xgs_plt_mac mac_end;
	const char *me;
	char key[128];

	slots[0] = 0;
	if (slotid)
		snprintf(slots, sizeof(slots), "slot%c.", slotid);
	if (last_slotid != slotid) {
		me = xgs_plt_get_me(xph);
		snprintf(key, sizeof(key), "%s.%seth.mac", me, slots);
		rc = xgs_plt_get_mac(xph, key, &mac_base);
		if (rc < 0) {
			fprintf(stderr, "Error getting MAC address base %s\n", key);
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.%seth.macs", me, slots);
		rc = xgs_plt_get_int(xph, key, &pool_size);
		if (rc < 0) {
			fprintf(stderr, "Error getting MAC pool size %s\n", key);
			rc = -1;
			goto exit;
		}
		mac_add(&mac_end, &mac_base, pool_size - 1);
		last_slotid = slotid;
	}
	if (memcmp(mac->b, mac_base.b, sizeof(mac_base.b)) < 0)
		error = 1;
	if (memcmp(mac->b, mac_end.b, sizeof(mac_base.b)) > 0)
		error = 1;
	if (error) {
		fprintf(stderr, "MAC address %2.2x:%2.2x:%2.2x:%2.2x:%2.2x:%2.2x is outside of %spool\n        %2.2x:%2.2x:%2.2x:%2.2x:%2.2x:%2.2x - %2.2x:%2.2x:%2.2x:%2.2x:%2.2x:%2.2x\n",
			mac->b[0], mac->b[1], mac->b[2], mac->b[3], mac->b[4], mac->b[5],
			slots,
			mac_base.b[0], mac_base.b[1], mac_base.b[2], mac_base.b[3], mac_base.b[4], mac_base.b[5],
			mac_end.b[0], mac_end.b[1], mac_end.b[2], mac_end.b[3], mac_end.b[4], mac_end.b[5]);
		rc = -1;
		goto exit;
	}
exit:
	return rc;
}

static int insert_string(const char **labels, const char *label, int count)
{
	int rc = 0;
	int i;

	i = 0;
	while (labels[i] && i < count) {
		if (!strcmp(labels[i], label)) {
			fprintf(stderr, "Error duplicate string %s\n", label);
			rc = -1;
			goto exit;
		}
		i++;
	}
	if (i == count) {
		fprintf(stderr, "%s: exceeded count\n", __func__);
		rc = -1;
		goto exit;
	}
	labels[i] = label;
exit:
	return rc;
}

static int plt_test_for_labels(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int phy_count;
	int p;
	int val;
	int count;
	int clause;
	int dummy1;
	int dummy2;
	int dummy3;
	const char *me;
	const char *label;
	const char **labels = NULL;
	const char *test;
	const char *phy_chip = NULL;
	char key[128];

	phy_count = xgs_plt_get_phy_count(xph);
	me = xgs_plt_get_me(xph);
	labels = calloc(sizeof(const char *), phy_count);
	if (!labels) {
		fprintf(stderr, "%s: Error allocating memory\n", __func__);
		rc = -1;
		goto exit;
	}
	for (p = 0; p < phy_count; p++) {
		phy_chip = NULL;
		snprintf(key, sizeof(key), "%s.phy%d.label", me, p);
		label = xgs_plt_get(xph, key);
		if (!label) {
			fprintf(stderr, "Missing label for phy%d\n", p);
			rc = -1;
			goto exit;
		}
		rc = insert_string(labels, label, phy_count);
		if (rc < 0) {
			fprintf(stderr, "Label error phy%d.label entry\n", p);
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.phy%d.lanes", me, p);
		test = xgs_plt_get(xph, key);
		if (!test) {
			fprintf(stderr, "Missing phy%d.lanes entry\n", p);
			rc = -1;
			goto exit;
		}
		rc = xgs_plt_get_int(xph, key, &val);
		if (rc < 0) {
			fprintf(stderr, "Incorrect lanes entry for %s.phy%d.lanes=%s\n", me, p, test);
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.phy%d.type", me, p);
		test = xgs_plt_get(xph, key);
		if (!test) {
			fprintf(stderr, "Missing phy%d.type entry\n", p);
			rc = -1;
			goto exit;
		}
		if (strcmp(test, "RJ45") && strcmp(test, "SFP") &&
		    strcmp(test, "SFP+") && strcmp(test, "QSFP") &&
		    strcmp(test, "SFP28") && strcmp(test, "QSFP28")) {
			fprintf(stderr, "Invalid phy%d.type=%s entry\n", p, test);
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.phy%d.phy", me, p);
		test = xgs_plt_get(xph, key);
		if (!test) {
			snprintf(key, sizeof(key), "%s.phy%d.sff", me, p);
			test = xgs_plt_get(xph, key);
			if (!test) {
				fprintf(stderr, "Missing phy%d.phy or phy%d.sff entry\n", p, p);
				rc = -1;
				goto exit;
			}
		}
		snprintf(key, sizeof(key), "%s.phy%d.phy", me, p);
		test = xgs_plt_get(xph, key);
		if (test) {
			phy_chip = test;
			if (strcmp(test, "MVL6193") && strcmp(test, "I210") && strcmp(test, "I226")) {
				snprintf(key, sizeof(key), "%s.phy%d.%s", me, p, test);
				test = xgs_plt_get(xph, key);
				if (!test) {
					fprintf(stderr, "Missing %s\n", key);
					rc = -1;
					goto exit;
				}
			}
			if (!strcmp(test, "MVL1543")) {
				count = sscanf(test, "mdio%i:%i:%i", &clause, &dummy1, &dummy2);
				if (count != 3) {
					fprintf(stderr, "Decode error for %s=%s\n", key, test);
					rc = -1;
					goto exit;
				}
				if (clause != 22 && clause != 45) {
					fprintf(stderr, "Decode error for %s=%s\n", key, test);
					rc = -1;
					goto exit;
				}
			}
			if (!strcmp(test, "MVL5113")) {
				count = sscanf(test, "mdio45:%i:%i:%i", &dummy1, &dummy2, &dummy3);
				if (count != 3) {
					fprintf(stderr, "Decode error for %s=%s\n", key, test);
					rc = -1;
					goto exit;
				}
			}
			if (!strcmp(test, "AQR412")) {
				count = sscanf(test, "mdio45:%i:%i", &dummy1, &dummy2);
				if (count != 2) {
					fprintf(stderr, "Decode error for %s=%s\n", key, test);
					rc = -1;
					goto exit;
				}
			}
			if (!strcmp(test, "AQR415")) {
				count = sscanf(test, "mdio45:%i:%i", &dummy1, &dummy2);
				if (count != 2) {
					fprintf(stderr, "Decode error for %s=%s\n", key, test);
					rc = -1;
					goto exit;
				}
			}
			if (!strcmp(test, "MVL3610")) {
				count = sscanf(test, "mdio45:%i:%i", &dummy1, &dummy2);
				if (count != 2) {
					fprintf(stderr, "Decode error for %s=%s\n", key, test);
					rc = -1;
					goto exit;
				}
			}
		}
		if (!phy_chip || (phy_chip && strcmp(phy_chip, "I210") && strcmp(phy_chip, "I226"))) {
			snprintf(key, sizeof(key), "%s.phy%d.FC.AUTONEG", me, p);
			test = xgs_plt_get(xph, key);
			if (!test) {
				fprintf(stderr, "Missing phy%d.FC.AUTONEG entry\n", p);
				rc = -1;
				goto exit;
			}
			snprintf(key, sizeof(key), "%s.phy%d.FC.TX", me, p);
			test = xgs_plt_get(xph, key);
			if (!test) {
				fprintf(stderr, "Missing phy%d.FC.TX entry\n", p);
				rc = -1;
				goto exit;
			}
			snprintf(key, sizeof(key), "%s.phy%d.FC.RX", me, p);
			test = xgs_plt_get(xph, key);
			if (!test) {
				fprintf(stderr, "Missing phy%d.FC.RX entry\n", p);
				rc = -1;
				goto exit;
			}
		}
		if (!phy_chip || (phy_chip && strcmp(phy_chip, "I210"))) {
			snprintf(key, sizeof(key), "%s.phy%d.sff", me, p);
			test = xgs_plt_get(xph, key);
			if (test) {
				snprintf(key, sizeof(key), "%s.phy%d.SFF-%s", me, p, test);
				test = xgs_plt_get(xph, key);
				if (!test) {
					fprintf(stderr, "Missing %s\n", key);
					rc = -1;
					goto exit;
				}
				count = sscanf(test, "i2c1:%i:%i", &dummy1, &dummy2);
				if (count != 2) {
					fprintf(stderr, "Decode error for %s=%s\n", key, test);
					rc = -1;
					goto exit;
				}
			}
		}
	}
exit:
	if (labels)
		free(labels);
	return rc;
}

static int plt_test_phy_eth_links(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int phy_count;
	int p;
	int e;
	int eth[4];
	int count;
	int val;
	const char *me;
	const char *phy_eth;
	const char *eth_phy;
	const char *test;
	const char *txconfig;
	const char *device0;
	char key[128];
	struct xgs_plt_mac mac_base;
	struct xgs_plt_port port;

	phy_count = xgs_plt_get_phy_count(xph);
	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.device0", me);
	device0 = xgs_plt_get(xph, key);
	if (!device0) {
		fprintf(stderr, "Missing eth entry for device0\n");
		rc = -1;
		goto exit;
	}
	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.eth", me, p);
		phy_eth = xgs_plt_get(xph, key);
		if (!phy_eth) {
			fprintf(stderr, "Missing eth entry for phy%d\n", p);
			rc = -1;
			goto exit;
		}
		count = sscanf(phy_eth, "%i:%i:%i:%i", &eth[0], &eth[1], &eth[2], &eth[3]);
		if (count != 1 && count != 4 && count != 2) {
			fprintf(stderr, "Error parsing phy%d.eth=%s\n", p, phy_eth);
			rc = -1;
			goto exit;
		}
		for (e = 0; e < count; e++) {
			snprintf(key, sizeof(key), "%s.eth%d.phy", me, eth[e]);
			eth_phy = xgs_plt_get(xph, key);
			if (!eth_phy) {
				fprintf(stderr, "Missing phy entry for eth%d from phy%d=%s\n", eth[e], p, phy_eth);
				rc = -1;
				goto exit;
			}
			snprintf(key, sizeof(key), "%s.eth%d.port", me, eth[e]);
			test = xgs_plt_get(xph, key);
			if (!test) {
				fprintf(stderr, "Missing port entry for eth%d from phy%d=%s\n", eth[e], p, phy_eth);
				rc = -1;
				goto exit;
			}
			rc = xgs_plt_get_port(xph, key, &port);
			if (rc < 0) {
				fprintf(stderr, "Error decoding port entry for %s.eth%d.port=%s from phy%d=%s\n", me, eth[e], test, p, phy_eth);
				rc = -1;
				goto exit;
			}
			snprintf(key, sizeof(key), "%s.eth%d.init_speed", me, eth[e]);
			test = xgs_plt_get(xph, key);
			if (!test) {
				fprintf(stderr, "Missing init_speed entry for eth%d from phy%d=%s\n", eth[e], p, phy_eth);
				rc = -1;
				goto exit;
			}
			if (strcmp(test, "1G") && strcmp(test, "10G") &&
			    strcmp(test, "50G") && strcmp(test, "2.5G") &&
			    strcmp(test, "40G") && strcmp(test, "25G") &&
			    strcmp(test, "100G")) {
				fprintf(stderr, "Incorrect init_speed entry for %s.eth%d.init_speed=%s from phy%d=%s\n", me, eth[e], test, p, phy_eth);
				rc = -1;
				goto exit;
			}
			if (strcmp(device0, "IAB")) {
				snprintf(key, sizeof(key), "%s.eth%d.lifport", me, eth[e]);
				test = xgs_plt_get(xph, key);
				if (!test) {
					fprintf(stderr, "Missing lifport entry for eth%d from phy%d=%s\n", eth[e], p, phy_eth);
					rc = -1;
					goto exit;
				}
				rc = xgs_plt_get_int(xph, key, &val);
				if (rc < 0) {
					fprintf(stderr, "Incorrect lifport entry for %s.eth%d.lifport=%s from phy%d=%s\n", me, eth[e], test, p, phy_eth);
					rc = -1;
					goto exit;
				}
			}
			snprintf(key, sizeof(key), "%s.eth%d.lane", me, eth[e]);
			test = xgs_plt_get(xph, key);
			if (!test) {
				fprintf(stderr, "Missing lane entry for eth%d from phy%d=%s\n", eth[e], p, phy_eth);
				rc = -1;
				goto exit;
			}
			rc = xgs_plt_get_int(xph, key, &val);
			if (rc < 0) {
				fprintf(stderr, "Incorrect lane entry for %s.eth%d.lane=%s from phy%d=%s\n", me, eth[e], test, p, phy_eth);
				rc = -1;
				goto exit;
			}
			snprintf(key, sizeof(key), "%s.eth%d.lanes", me, eth[e]);
			test = xgs_plt_get(xph, key);
			if (!test) {
				fprintf(stderr, "Missing lanes entry for eth%d from phy%d=%s\n", eth[e], p, phy_eth);
				rc = -1;
				goto exit;
			}
			rc = xgs_plt_get_int(xph, key, &val);
			if (rc < 0) {
				fprintf(stderr, "Incorrect lanes entry for %s.eth%d.lanes=%s from phy%d=%s\n", me, eth[e], test, p, phy_eth);
				rc = -1;
				goto exit;
			}
			snprintf(key, sizeof(key), "%s.eth%d.mac", me, eth[e]);
			test = xgs_plt_get(xph, key);
			if (!test) {
				fprintf(stderr, "Missing mac entry for eth%d from phy%d=%s\n", eth[e], p, phy_eth);
				rc = -1;
				goto exit;
			}
			if (strlen(test) != 17) {
				fprintf(stderr, "MAC entry incorrect for for %s.eth%d.mac=%s\n", me, eth[e], test);
				rc = -1;
				goto exit;
			}
			rc = xgs_plt_get_mac(xph, key, &mac_base);
			if (rc < 0) {
				fprintf(stderr, "MAC entry incorrect for for %s.eth%d.mac=%s\n", me, eth[e], test);
				rc = -1;
				goto exit;
			}
			snprintf(key, sizeof(key), "%s.eth%d.txconfig", me, eth[e]);
			test = xgs_plt_get(xph, key);
			if (test) {
				if (strstr(test, "1000;")) {
					snprintf(key, sizeof(key), "%s.eth%d.txconfig1000", me, eth[e]);
					txconfig = xgs_plt_get(xph, key);
					if (!txconfig) {
						fprintf(stderr, "Missing txconfig1000 entry for eth%d from phy%d=%s\n", eth[e], p, phy_eth);
						rc = -1;
						goto exit;
					}
				}
				if (strstr(test, "10000")) {
					snprintf(key, sizeof(key), "%s.eth%d.txconfig10000", me, eth[e]);
					txconfig = xgs_plt_get(xph, key);
					if (!txconfig) {
						fprintf(stderr, "Missing txconfig10000 entry for eth%d from phy%d=%s\n", eth[e], p, phy_eth);
						rc = -1;
						goto exit;
					}
				}
				if (strstr(test, "25000")) {
					snprintf(key, sizeof(key), "%s.eth%d.txconfig25000", me, eth[e]);
					txconfig = xgs_plt_get(xph, key);
					if (!txconfig) {
						fprintf(stderr, "Missing txconfig25000 entry for eth%d from phy%d=%s\n", eth[e], p, phy_eth);
						rc = -1;
						goto exit;
					}
				}
			}
		}
	}
exit:
	return rc;
}

static int plt_test_eth_phy_links(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int phy;
	int e;
	int ec;
	int eth[4];
	int count;
	const char *me;
	const char *phy_eth;
	const char *eth_phy;
	char key[128];

	me = xgs_plt_get_me(xph);
	for (e = 0; e < 128; e++) {
		snprintf(key, sizeof(key), "%s.eth%d.phy", me, e);
		eth_phy = xgs_plt_get(xph, key);
		if (!eth_phy)
			continue;
		phy = strtol(eth_phy, NULL, 0);
		snprintf(key, sizeof(key), "%s.phy%d.eth", me, phy);
		phy_eth = xgs_plt_get(xph, key);
		if (!phy_eth) {
			fprintf(stderr, "Missing eth entry for phy%d from eth%d.phy=%s\n", phy, e, eth_phy);
			rc = -1;
			goto exit;
		}
		count = sscanf(phy_eth, "%i:%i:%i:%i", &eth[0], &eth[1], &eth[2], &eth[3]);
		if (count != 1 && count != 2 && count != 4) {
			fprintf(stderr, "Error parsing phy%d.eth=%s\n", phy, phy_eth);
			rc = -1;
			goto exit;
		}
		for (ec = 0; ec < count; ec++) {
			snprintf(key, sizeof(key), "%s.eth%d.phy", me, eth[ec]);
			eth_phy = xgs_plt_get(xph, key);
			if (!eth_phy) {
				fprintf(stderr, "Missing phy entry for eth%d from phy%d=%s\n", eth[ec], phy, phy_eth);
				rc = -1;
				goto exit;
			}
		}
	}
exit:
	return rc;
}

static int plt_test_1vpd(struct xgs_plt_handle *xph, char slotid)
{
	int rc = 0;
	const char *me;
	const char *test;
	char key[128];
	char slots[20];
	struct xgs_plt_mac mac_base;

	slots[0] = 0;
	if (slotid)
		snprintf(slots, sizeof(slots), "slot%c.", slotid);
	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.%sassembly.partno", me, slots);
	test = xgs_plt_get(xph, key);
	if (!test) {
		fprintf(stderr, "Missing %s.%sassembly.partno\n", me, slots);
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.%sassembly.revision", me, slots);
	test = xgs_plt_get(xph, key);
	if (!test) {
		fprintf(stderr, "Missing %s.%sassembly.revision\n", me, slots);
		rc = -1;
		goto exit;
	}
	if (strlen(test) != 2) {
		fprintf(stderr, "Error %s.%sassembly.revision=%s should be 2 digits.\n", me, slots, test);
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.%sassembly.serial", me, slots);
	test = xgs_plt_get(xph, key);
	if (!test) {
		fprintf(stderr, "Missing %s.%sassembly.serial\n", me, slots);
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.%sassembly.vendor", me, slots);
	test = xgs_plt_get(xph, key);
	if (!test) {
		fprintf(stderr, "Missing %s.%sassembly.vendor\n", me, slots);
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.%seth.mac", me, slots);
	test = xgs_plt_get(xph, key);
	if (!test) {
		fprintf(stderr, "Missing vpd mac entry for %s\n", key);
		rc = -1;
		goto exit;
	}
	if (strlen(test) != 17) {
		fprintf(stderr, "MAC entry incorrect for for %s.%seth.mac=%s\n", me, slots, test);
		rc = -1;
		goto exit;
	}
	rc = xgs_plt_get_mac(xph, key, &mac_base);
	if (rc < 0) {
		fprintf(stderr, "MAC entry incorrect for for %s.%seth.mac=%s\n", me, slots, test);
		rc = -1;
		goto exit;
	}
exit:
	return rc;
}

static int plt_test_vpd(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int s;
	const char *me;
	const char *test;
	char key[128];
	char slots[4] = { 'A', 'B', 'C', 'D' };

	me = xgs_plt_get_me(xph);
	rc = plt_test_1vpd(xph, 0);
	if (rc < 0)
		goto exit;
	for (s = 0; s < 4; s++) {
		snprintf(key, sizeof(key), "%s.slot%c.present", me, slots[s]);
		test = xgs_plt_get(xph, key);
		if (test && !strcmp(test, "1")) {
			rc = plt_test_1vpd(xph, slots[s]);
			if (rc < 0)
				goto exit;
		}
	}
	rc = 0;
exit:
	return rc;
}

static int plt_test_duplicate_mac(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int e;
	int b;
	const char *me;
	const char *phy;
	const char *mac;
	const char **macs = NULL;
	const char *mod;
	char key[128];
	struct xgs_plt_mac maca;
	char slotid;

	me = xgs_plt_get_me(xph);
	macs = calloc(sizeof(const char *), 128);
	if (!macs) {
		fprintf(stderr, "%s: Error allocating memory\n", __func__);
		rc = -1;
		goto exit;
	}
	for (e = 0; e < 128; e++) {
		snprintf(key, sizeof(key), "%s.eth%d.phy", me, e);
		phy = xgs_plt_get(xph, key);
		if (!phy)
			continue;
		snprintf(key, sizeof(key), "%s.eth%d.mac", me, e);
		mac = xgs_plt_get(xph, key);
		if (!mac) {
			fprintf(stderr, "Missing mac entry for %s.eth%d.mac\n", me, e);
			rc = -1;
			goto exit;
		}
		rc = insert_string(macs, mac, 128);
		if (rc < 0) {
			fprintf(stderr, "MAC address error (duplicate) %s.eth%d.mac=%s\n", me, e, mac);
			goto exit;
		}
		rc = xgs_plt_get_mac(xph, key, &maca);
		if (rc < 0) {
			fprintf(stderr, "MAC address error decoding %s=%s\n", key, mac);
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.phy%s.mod", me, phy);
		mod = xgs_plt_get(xph, key);
		slotid = 0;
		if (mod)
			slotid = mod[0];
		rc = test_mac_pool(xph, slotid, &maca);
		if (rc < 0)
			goto exit;
	}
	for (b = 0; b < 16; b++) {
		snprintf(key, sizeof(key), "%s.bp%d.init_speed", me, b);
		phy = xgs_plt_get(xph, key);
		if (!phy)
			continue;
		snprintf(key, sizeof(key), "%s.bp%d.mod", me, b);
		mod = xgs_plt_get(xph, key);
		slotid = 0;
		if (mod)
			slotid = mod[0];
		snprintf(key, sizeof(key), "%s.bp%d.port0.mac", me, b);
		mac = xgs_plt_get(xph, key);
		if (!mac) {
			fprintf(stderr, "Missing mac entry for %s.bp%d.port0.mac\n", me, b);
			rc = -1;
			goto exit;
		}
		rc = insert_string(macs, mac, 128);
		if (rc < 0) {
			fprintf(stderr, "MAC address error (duplicate) %s.bp%d.port0.mac=%s\n", me, b, mac);
			goto exit;
		}
		rc = xgs_plt_get_mac(xph, key, &maca);
		if (rc < 0) {
			fprintf(stderr, "MAC address error decoding %s=%s\n", key, mac);
			goto exit;
		}
		rc = xgs_plt_get_mac(xph, key, &maca);
		if (rc < 0) {
			fprintf(stderr, "MAC address error decoding %s=%s\n", key, mac);
			goto exit;
		}
		rc = test_mac_pool(xph, slotid, &maca);
		if (rc < 0)
			goto exit;
		snprintf(key, sizeof(key), "%s.bp%d.port1.mac", me, b);
		mac = xgs_plt_get(xph, key);
		if (!mac) {
			fprintf(stderr, "Missing mac entry for %s.bp%d.port1.mac\n", me, b);
			rc = -1;
			goto exit;
		}
		rc = insert_string(macs, mac, 128);
		if (rc < 0) {
			fprintf(stderr, "MAC address error (duplicate) %s.bp%d.port1.mac=%s\n", me, b, mac);
			goto exit;
		}
		rc = xgs_plt_get_mac(xph, key, &maca);
		if (rc < 0) {
			fprintf(stderr, "MAC address error decoding %s=%s\n", key, mac);
			goto exit;
		}
		rc = xgs_plt_get_mac(xph, key, &maca);
		if (rc < 0) {
			fprintf(stderr, "MAC address error decoding %s=%s\n", key, mac);
			goto exit;
		}
		rc = test_mac_pool(xph, slotid, &maca);
		if (rc < 0)
			goto exit;
	}
exit:
	if (macs)
		free(macs);
	return rc;
}

static int plt_test_bp(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int b;
	int val;
	int sequence = 0;
	const char *me;
	const char *test;
	char key[128];
	struct xgs_plt_mac mac_base;
	struct xgs_plt_port port;

	me = xgs_plt_get_me(xph);
	for (b = 0; b < 16; b++) {
		snprintf(key, sizeof(key), "%s.bp%d.init_speed", me, b);
		test = xgs_plt_get(xph, key);
		if (!test) {
			sequence = 1;
			continue;
		}
		if (sequence) {
			fprintf(stderr, "Sequence discontinuity in bp entries at bp%d\n", b);
			rc = -1;
			goto exit;
		}
		if (strcmp(test, "1G") && strcmp(test, "10G") &&
		    strcmp(test, "5G") &&
		    strcmp(test, "50G") && strcmp(test, "2.5G") &&
		    strcmp(test, "40G") && strcmp(test, "25G") &&
		    strcmp(test, "100G")) {
			fprintf(stderr, "Incorrect init_speed entry for %s=%s\n", key, test);
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.bp%d.port0", me, b);
		test = xgs_plt_get(xph, key);
		if (!test) {
			fprintf(stderr, "Missing port entry for %s\n", key);
			rc = -1;
			goto exit;
		}
		rc = xgs_plt_get_port(xph, key, &port);
		if (rc < 0) {
			fprintf(stderr, "Error decoding port entry for %s=%s\n", key, test);
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.bp%d.port0.mac", me, b);
		test = xgs_plt_get(xph, key);
		if (!test) {
			fprintf(stderr, "Missing mac entry for %s\n", key);
			rc = -1;
			goto exit;
		}
		rc = xgs_plt_get_mac(xph, key, &mac_base);
		if (rc < 0) {
			fprintf(stderr, "MAC entry incorrect for for %s=%s\n", key, test);
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.bp%d.port1", me, b);
		test = xgs_plt_get(xph, key);
		if (!test) {
			fprintf(stderr, "Missing port entry for %s\n", key);
			rc = -1;
			goto exit;
		}
		rc = xgs_plt_get_port(xph, key, &port);
		if (rc < 0) {
			fprintf(stderr, "Error decoding port entry for %s=%s\n", key, test);
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.bp%d.port1.mac", me, b);
		test = xgs_plt_get(xph, key);
		if (!test) {
			fprintf(stderr, "Missing mac entry for %s\n", key);
			rc = -1;
			goto exit;
		}
		rc = xgs_plt_get_mac(xph, key, &mac_base);
		if (rc < 0) {
			fprintf(stderr, "MAC entry incorrect for for %s=%s\n", key, test);
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.bp%d.lane", me, b);
		test = xgs_plt_get(xph, key);
		if (!test) {
			fprintf(stderr, "Missing lane entry for %s\n", key);
			rc = -1;
			goto exit;
		}
		rc = xgs_plt_get_int(xph, key, &val);
		if (rc < 0) {
			fprintf(stderr, "Incorrect lane entry for %s=%s\n", key, test);
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.bp%d.lanes", me, b);
		test = xgs_plt_get(xph, key);
		if (!test) {
			fprintf(stderr, "Missing lanes entry for %s\n", key);
			rc = -1;
			goto exit;
		}
		rc = xgs_plt_get_int(xph, key, &val);
		if (rc < 0) {
			fprintf(stderr, "Incorrect lanes entry for %s=%s\n", key, test);
			rc = -1;
			goto exit;
		}
	}
	rc = 0;
exit:
	return rc;
}

static int plt_test_integrity(struct xgs_plt_handle *xph)
{
	int rc = 0;

	rc = plt_test_vpd(xph);
	if (rc < 0)
		goto exit;
	rc = plt_test_for_labels(xph);
	if (rc < 0)
		goto exit;
	rc = plt_test_phy_eth_links(xph);
	if (rc < 0)
		goto exit;
	rc = plt_test_eth_phy_links(xph);
	if (rc < 0)
		goto exit;
	rc = plt_test_bp(xph);
	if (rc < 0)
		goto exit;
	rc = plt_test_duplicate_mac(xph);
	if (rc < 0)
		goto exit;

exit:
	return rc;
}

static int test_for_ubuntu(void)
{
	FILE *f = NULL;
	int ub_found = 0;
	char buf[80];
	char *frc;
	char *found;

	f = fopen(UBUNTU_TEST_FILENAME, "r");
	if (!f)
		goto exit;
	while (!ub_found) {
		memset(buf, 0, sizeof(buf));
		frc = fgets(buf, sizeof(buf), f);
		if (frc != buf)
			goto exit;
		found = strcasestr(buf, "ubuntu");
		if (found)
			ub_found = 1;
	}
exit:
	if (f)
		fclose(f);
	return ub_found;
}

static int plt_start_up_test(struct xgs_plt_handle *xph)
{
	int rc = 0;
	const char *me;
	char key[128];
	const char *amda;
	const char *class;
	const char *rev;
	const char *sn;
	int class_used = 0;
	int class_error = 0;

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.assembly.partno", me);
	amda = xgs_plt_get(xph, key);
	if (!amda) {
		fprintf(stderr, "Error retrieving part number.\n");
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.class", me);
	class = xgs_plt_get(xph, key);
	snprintf(key, sizeof(key), "%s.assembly.revision", me);
	rev = xgs_plt_get(xph, key);
	if (!rev) {
		fprintf(stderr, "Error retrieving revision.\n");
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.assembly.serial", me);
	sn = xgs_plt_get(xph, key);
	if (!sn) {
		fprintf(stderr, "Error retrieving serial number.\n");
		rc = -1;
		goto exit;
	}
	if (class && (class[0] == 'a' || class[0] == 'b'))
		class_used = 1;
	if (class_used) {
		printf("%s %s %s %s\n", amda, rev, class, sn);
		syslog(LOG_LOCAL6 | LOG_INFO, "%s %s %s %s\n", amda, rev, class, sn);
	} else {
		printf("%s %s %s\n", amda, rev, sn);
		syslog(LOG_LOCAL6 | LOG_INFO, "%s %s %s\n", amda, rev, sn);
	}
	/* original 2Ub */
	if (!strcmp(amda, "AMDA0205-0001") && !class_used)
		class_error = 1;
	/* 2U-80 */
	if (!strcmp(amda, "AMDA0226-0001") && !class_used)
		class_error = 1;
	/* 1UL-80 high end models */
	if (!strcmp(amda, "AMDA0228-0003") && !class_used)
		class_error = 1;
	/* 1US-80 medium models */
	if (!strcmp(amda, "AMDA0004-0002") && !class_used)
		class_error = 1;
	/* 1US-80 high end models */
	if (!strcmp(amda, "AMDA0004-0003") && !class_used)
		class_error = 1;
	if (!class_error)
		goto exit;
	printf("Error %s %s %s requires class a or b to be set\n", amda, rev, sn);
	syslog(LOG_LOCAL6 | LOG_ERR, "Error %s %s %s requires class a or b to be set", amda, rev, sn);
	/* class not set on boxes that need it is catastrophic when not in test OS. */
	if (!test_for_ubuntu()) {
		unlink(DB_FILENAME);
		rc = -1;
	}
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;
	int c;
	int longindex;
	int start_up_opt = 0;
	struct option options[] = {
		{ "start-up", 0, NULL, 'u' },
		{ "help",     0, NULL, 'h' }
	};
	while ((c = getopt_long(argc, argv, "uh", options, &longindex)) != -1) {
		switch (c) {
		case 'u':
			start_up_opt = 1;
			break;
		case 'h':
			usage(argv[0]);
			exit(EXIT_SUCCESS);
		default:
			usage(argv[0]);
			exit(EXIT_FAILURE);
		}
	}

	argc -= optind - 1;

	if (argc > 1) {
		fprintf(stderr, "Unexpected argument after options\n");
		rc = -1;
		goto exit;
	}

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform db. %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	if (start_up_opt) {
		rc = plt_start_up_test(xph);
		goto exit;
	}
	rc = plt_test_integrity(xph);
	if (rc < 0)
		goto exit;

exit:
	if (xph)
		xgs_plt_close(xph);
	if (rc < 0)
		exit(EXIT_FAILURE);
	exit(EXIT_SUCCESS);
}
