/*
 * Copyright 2019 Sophos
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
#include <ctype.h>
#include <dirent.h>

#include "xgs_eeprom.h"
#include "xgs_spi_cpld.h"
#include "xgs_platform.h"

#ifdef __x86_64__
#define BREAKOUT_DIR "/tmp/persistent/breakouts"
#else
#define BREAKOUT_DIR "/persistent/breakouts"
#endif
#define DB_FILENAME "/tmp/sophos_platform.bin"

#define VPD_EEPROM_SIZE 256
uint8_t vpd_data[VPD_EEPROM_SIZE];

#define SWAPS_MAX 8

struct phymod_info {
	int phy;
	int eth;
	int bp;
	struct xgs_plt_port port;
	int sd_direction;
	int slot_mdio_bus;
	int slot_name;
	int slot_i2c_port;
	int redriver_i2c_bus;
	int index;
	struct xgs_plt_mac mac_base;
	int mac_pool_size;
	int vpd_i2c_dev;
	int vpd_i2c_bus;
	struct xgs_plt_port bpport0;
	struct xgs_plt_port bpport1;
	int tx_swaps[SWAPS_MAX];
	int rx_swaps[SWAPS_MAX];
	int sdsoreg;
	int sds40gobit;
	int led_slot;
	int led_slot_intf;
	int pid;
	int bundle_id;
};

#define ONEUS_ETH_START 12
static struct phymod_info phymods[] = {
	/* index 0 2U slot A */
	{ .index = 0, .eth = 28, .port = { 2, 52 },
	  .vpd_i2c_bus = 2, .vpd_i2c_dev = 0x50,
	  .slot_mdio_bus = 16, .slot_i2c_port = 32, .slot_name = 'A',
	  .redriver_i2c_bus = 46, .sdsoreg = 0x64, .sds40gobit = 0,
	  .tx_swaps = { 0, 1, 0, 0, 1, 1, 1, 1},
	  .sd_direction = 1,
	  .led_slot = 4, .led_slot_intf = 2,
	  .pid = 'C', .bundle_id = -1,
	},
	/* index 1 2U slot B */
	{ .index = 0, .eth = 36, .port = { 2, 28 },
	  .vpd_i2c_bus = 3, .vpd_i2c_dev = 0x54,
	  .slot_mdio_bus = 17, .slot_i2c_port = 48, .slot_name = 'B',
	  .redriver_i2c_bus = 62, .sdsoreg = 0x65, .sds40gobit = 2,
	  .tx_swaps = { 0, 0, 0, 0, 1, 1, 0, 0},
	  .sd_direction = 1,
	  .led_slot = 4, .led_slot_intf = 3,
	  .pid = 'C', .bundle_id = -1,
	},
	/* index 2 2U slot C */
	{ .index = 0, .eth = 44, .port = { 3, 0 },
	  .vpd_i2c_bus = 4, .vpd_i2c_dev = 0x50,
	  .slot_mdio_bus = 24, .slot_i2c_port = 64, .slot_name = 'C',
	  .bpport0 = { 2, 0 }, .bpport1 = { 3, 0 }, .sds40gobit = -1,
	  .sd_direction = 1,
	  .led_slot = -1,
	  .pid = 'C', .bundle_id = -1,
	},
	/* index 3 2U slot D */
	{ .index = 0, .eth = 60, .port = { 4, 0 },
	  .vpd_i2c_bus = 5, .vpd_i2c_dev = 0x54,
	  .slot_mdio_bus = 32, .slot_i2c_port = 80, .slot_name = 'D',
	  .bpport0 = { 2, 2 }, .bpport1 = { 4, 0 }, .sds40gobit = -1,
	  .sd_direction = 1,
	  .led_slot = -1,
	  .pid = 'C', .bundle_id = -1,
	},
	/* index 4 1US slot A */
	{ .index = 0, .eth = ONEUS_ETH_START, .port = { 0, 0 },
	  .vpd_i2c_bus = 1, .vpd_i2c_dev = 0x50,
	  .slot_mdio_bus = 1, .slot_i2c_port = 32, .slot_name = 'A',
	  .redriver_i2c_bus = 46, .sds40gobit = -1,
	  .sd_direction = 1,
	  .led_slot = -1,
	  .pid = 'A', .bundle_id = 1,
	},
	/* index 5 1UL slot A */
	{ .index = 0, .eth = 16, .port = { 2, 11 },
	  .vpd_i2c_bus = 3, .vpd_i2c_dev = 0x54,
	  .slot_mdio_bus = 16, .slot_i2c_port = 32, .slot_name = 'A',
	  .redriver_i2c_bus = 46, .sdsoreg = 0x64, .sds40gobit = 0,
	  .sd_direction = -1,
	  .led_slot = 4, .led_slot_intf = 0,
	  .pid = 'B', .bundle_id = -1,
	},
	/* index 6 1UL slot B */
	{ .index = 0, .eth = 24, .port = { 3, 11 },
	  .vpd_i2c_bus = 2, .vpd_i2c_dev = 0x50,
	  .slot_mdio_bus = 24, .slot_i2c_port = 48, .slot_name = 'B',
	  .redriver_i2c_bus = 62, .sdsoreg = 0x65, .sds40gobit = 2,
	  .sd_direction = -1,
	  .led_slot = 4, .led_slot_intf = 0,
	  .pid = 'B', .bundle_id = -1,
	},
	/* index 7 2U-10 slot A */
	{ .index = 0, .eth = 28, .port = { 2, 16 },
	  .vpd_i2c_bus = 2, .vpd_i2c_dev = 0x50,
	  .slot_mdio_bus = 16, .slot_i2c_port = 32, .slot_name = 'A',
	  .redriver_i2c_bus = 46, .sdsoreg = 0x64, .sds40gobit = 0,
	  .tx_swaps = { 0, 1, 0, 0, 1, 1, 1, 1},
	  .sd_direction = 1,
	  .led_slot = 4, .led_slot_intf = 1,
	  .pid = 'C', .bundle_id = -1,
	},
	/* index 8 2U-10 slot B */
	{ .index = 0, .eth = 36, .port = { 2, 8 },
	  .vpd_i2c_bus = 3, .vpd_i2c_dev = 0x54,
	  .slot_mdio_bus = 17, .slot_i2c_port = 48, .slot_name = 'B',
	  .redriver_i2c_bus = 62, .sdsoreg = 0x65, .sds40gobit = 2,
	  .tx_swaps = { 0, 0, 0, 0, 1, 1, 0, 0},
	  .sd_direction = 1,
	  .led_slot = 8, .led_slot_intf = 0,
	  .pid = 'C', .bundle_id = -1,
	},
	/* index 9 2U-10 slot C */
	{ .index = 0, .eth = 44, .port = { 3, 0 },
	  .vpd_i2c_bus = 4, .vpd_i2c_dev = 0x50,
	  .slot_mdio_bus = 24, .slot_i2c_port = 64, .slot_name = 'C',
	  .bpport0 = { 2, 56 }, .bpport1 = { 3, 0 }, .sds40gobit = -1,
	  .sd_direction = 1,
	  .led_slot = -1,
	  .pid = 'C', .bundle_id = -1,
	},
	/* index 10 1US-80 slot A */
	{ .index = 0, .eth = 16, .port = { 0, 7 },
	  .vpd_i2c_bus = 14, .vpd_i2c_dev = 0x50,
	  .slot_mdio_bus = 3, .slot_i2c_port = 32, .slot_name = 'A',
	  .redriver_i2c_bus = 46, .sds40gobit = -1,
	  .sd_direction = -1,
	  .led_slot = -1,
	  .pid = 'A', .bundle_id = -1,
	  .sdsoreg = 0xff,
	},
};

int nicmod_serdes_map[16] = { 4, 5, 6, 7, 12, 13, 14, 15, 20, 21, 22, 23, 28, 29, 30, 31 };

static struct phymod_info phymod_info;

struct txconfig_serdes {
	int v[5];
};

struct txconfig_phymods_file {
	struct txconfig_serdes tc[32];
};

static int load_txconfig_file(const char *filename,
			      struct txconfig_phymods_file *tcf)
{
	int rc = 0;
	int wl = 0;
	int count;
	FILE *f = NULL;
	char buf[256];
	char *b;

	memset(tcf, 0, sizeof(struct txconfig_phymods_file));
	f = fopen(filename, "r");
	if (!f) {
		fprintf(stderr, "Error opening file %s\n", filename);
		rc = -1;
		goto exit;
	}
	b = fgets(buf, sizeof(buf), f);
	while (b) {
		if (wl >= 32)
			goto exit;
		/* Skip comments and blank lines. */
		if ((b[0] == ' ') || (b[0] == '#') || (b[0] == '\n')) {
			b = fgets(buf, sizeof(buf), f);
			continue;
		}
		count = sscanf(b, "%i,%i,%i,%i,%i", &tcf->tc[wl].v[0], &tcf->tc[wl].v[1],
			       &tcf->tc[wl].v[2], &tcf->tc[wl].v[3], &tcf->tc[wl].v[4]);
		if (count != 5) {
			fprintf(stderr, "Error decoding working line %d %s of file %s\n",
				wl, b, filename);
			rc = -1;
			goto exit;
		}
		wl++;
		b = fgets(buf, sizeof(buf), f);
	}
	rc = 0;
exit:
	if (f)
		fclose(f);
	return rc;
}

static int find_and_load_txconfig_file(struct xgs_plt_handle *xph,
				       struct txconfig_phymods_file *tcf,
				       int *file_found)
{
	int rc = -1;
	const char *me;
	const char *partno;
	const char *revision;
	int rev;
	char key[128];
	char cmd[128];
	char buf[256];
	char frevision[3];
	int frev;
	char *b;
	FILE *f = NULL;
	int found = -1;

	*file_found = 0;
	me = xgs_plt_get_me(xph);
	rc = snprintf(key, sizeof(key), "%s.assembly.partno", me);
	if (rc < 0 || rc >= (int)sizeof(key)) {
		fprintf(stderr, "%s Error with key truncation\n", __func__);
		goto exit;
	}
	partno = xgs_plt_get(xph, key);
	if (!partno) {
		fprintf(stderr, "Did not find an assembly.partno in the VPD %s\n", key);
		rc = -1;
		goto exit;
	}
	rc = snprintf(key, sizeof(key), "%s.assembly.revision", me);
	if (rc < 0 || rc >= (int)sizeof(key)) {
		fprintf(stderr, "%s Error with key truncation\n", __func__);
		goto exit;
	}
	revision = xgs_plt_get(xph, key);
	if (!revision) {
		fprintf(stderr, "Did not find an assembly.revision in the VPD %s\n", key);
		rc = -1;
		goto exit;
	}
	rev = strtol(revision, NULL, 10);

	/* we reverse sort the files to get the right file for the board revision. */
	rc = snprintf(cmd, sizeof(cmd), "cd /opt/sophos/plt; ls -1r TC%s*.txt 2> /dev/null", partno);
	if (rc < 0 || rc >= (int)sizeof(cmd)) {
		fprintf(stderr, "%s Error with cmd truncation\n", __func__);
		goto exit;
	}
	f = popen(cmd, "r");
	if (!f) {
		rc = 0;
		goto exit;
	}

	b = fgets(buf, sizeof(buf), f);
	while (b) {
		frevision[0] = b[16];
		frevision[1] = b[17];
		frevision[2] = 0;
		frev = strtol(frevision, NULL, 10);
		if (frev <= rev) {
			found = frev;
			b = NULL;
			continue;
		}
		b = fgets(buf, sizeof(buf), f);
	}
	pclose(f);
	f = NULL;
	if (found < 0)
		goto exit;
	rc = snprintf(cmd, sizeof(cmd), "/opt/sophos/plt/TC%sR%2.2d.txt", partno, found);
	if (rc < 0 || rc >= (int)sizeof(cmd)) {
		fprintf(stderr, "%s Error with cmd truncation\n", __func__);
		goto exit;
	}
	rc = load_txconfig_file(cmd, tcf);
	if (rc < 0) {
		fprintf(stderr, "Error with load_txconfig_file file %s %s\n", cmd, strerror(errno));
		goto exit;
	}
	*file_found = 1;
	rc = 0;
exit:
	if (f)
		pclose(f);
	return rc;
}

static int find_phymod_info(struct xgs_plt_handle *xph, char slot_name, struct phymod_info **pi)
{
	int rc = 0;
	const char *partno;

	*pi = &phymod_info;

	partno = xgs_plt_me_get(xph, "assembly.partno");
	if (!partno) {
		rc = -1;
		goto exit;
	}

	/* 1US has a single phymod slot */
	if (!strncmp(partno, "AMDA0202", 8) && slot_name == 'A') {
		memcpy(*pi, &phymods[4], sizeof(struct phymod_info));
		goto exit;
	}
	/* 1US-80 has a single phymod slot */
	if (!strncmp(partno, "AMDA0004", 8) && slot_name == 'A') {
		memcpy(*pi, &phymods[10], sizeof(struct phymod_info));
		goto exit;
	}
	/* 1UL has two phymod slots */
	if (!strncmp(partno, "AMDA0203", 8) || !strncmp(partno, "AMDA0228", 8)) {
		if (slot_name == 'A') {
			memcpy(*pi, &phymods[5], sizeof(struct phymod_info));
			goto exit;
		}
		if (slot_name == 'B') {
			memcpy(*pi, &phymods[6], sizeof(struct phymod_info));
			goto exit;
		}
	}
	/* 2U has two phymod slots and up to two nicmod slots */
	if (!strncmp(partno, "AMDA0204", 8) || !strncmp(partno, "AMDA0205", 8)) {
		if (slot_name == 'A') {
			memcpy(*pi, &phymods[0], sizeof(struct phymod_info));
			goto exit;
		}
		if (slot_name == 'B') {
			memcpy(*pi, &phymods[1], sizeof(struct phymod_info));
			goto exit;
		}
		if (slot_name == 'C') {
			memcpy(*pi, &phymods[2], sizeof(struct phymod_info));
			goto exit;
		}
		if (slot_name == 'D') {
			memcpy(*pi, &phymods[3], sizeof(struct phymod_info));
			goto exit;
		}
	}
	/* 2U-10 has two phymod slots and up to one nicmod slots */
	if (!strncmp(partno, "AMDA0225", 8) || !strncmp(partno, "AMDA0226", 8)) {
		if (slot_name == 'A') {
			memcpy(*pi, &phymods[7], sizeof(struct phymod_info));
			goto exit;
		}
		if (slot_name == 'B') {
			memcpy(*pi, &phymods[8], sizeof(struct phymod_info));
			goto exit;
		}
		if (slot_name == 'C') {
			memcpy(*pi, &phymods[9], sizeof(struct phymod_info));
			goto exit;
		}
	}
	rc = -1;
	fprintf(stderr, "Could not find correct module info for %s slot %c\n", partno, slot_name);
exit:
	return rc;
}

static void mac_add(struct xgs_plt_mac *mac, struct xgs_plt_mac *mac_base, int val);

void usage(const char *program)
{
	printf("Usage: %s [-m filename] [-d filename]\n"
	       "\n"
	       "  -m filename  Generate platform database from mockup file.\n"
	       "  -d filename  Database filename to use. Used for VPD file generation.\n"
	       "  -p           Probe for VPD EEPROMs to initialize the database.\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static void phymod_end_of_module(struct phymod_info *pi, const char *li, char *lo, int size, int eth_next)
{
	int mac_index;
	struct xgs_plt_mac mac;

	mac_index = strtol(li, NULL, 10);
	if (mac_index >= pi->mac_pool_size)
		fprintf(stderr, "MAC index exceeds MAC pool size for slot %c\n", pi->slot_name);
	mac_add(&mac, &pi->mac_base, mac_index);
	snprintf(lo, size, "%2.2x:%2.2x:%2.2x:%2.2x:%2.2x:%2.2x",
		 mac.b[0], mac.b[1], mac.b[2], mac.b[3], mac.b[4], mac.b[5]);

	pi->phy++;
	pi->eth += eth_next;
	pi->port.mac_port += eth_next * pi->sd_direction;
	pi->slot_i2c_port++;
	if (pi->led_slot > -1) {
		pi->led_slot += eth_next;
		if (pi->led_slot == 12) {
			pi->led_slot = 0;
			pi->led_slot_intf++;
		}
	}
	if (pi->index >= 0)
		pi->index += eth_next;
	if (pi->sds40gobit > -1)
		pi->sds40gobit++;
}

static int phymod_fix_line(struct phymod_info *pi, const char *linein, char *lineout, int size)
{
	int rc = 0;
	int eth_next = 1;
	const char *line;
	int function;
	int swap;
	int i;

	function = linein[0];
	if (isalpha(function) && !islower(function)) {
		line = &linein[1];
	} else {
		line = linein;
		function = 'A';
	}

	switch (function) {
	case 'A':
		strncpy(lineout, line, size);
		break;
	case 'B':
		snprintf(lineout, size, line, pi->phy);
		break;
	case 'C':
		snprintf(lineout, size, line, pi->eth);
		break;
	case 'D':
		snprintf(lineout, size, line, pi->bp);
		break;
	case 'E':
		snprintf(lineout, size, line, pi->slot_mdio_bus);
		break;
	case 'F':
		snprintf(lineout, size, line, pi->slot_name);
		break;
	case 'G':
		snprintf(lineout, size, line, pi->slot_i2c_port);
		break;
	case 'H':
		swap = (line[0] - '0') & 1;
		if (pi->index >= 0 && pi->index < SWAPS_MAX)
			swap = swap ^ pi->tx_swaps[pi->index];
		snprintf(lineout, size, "%d", swap);
		break;
	case 'I':
		snprintf(lineout, size, line, pi->bpport0.device, pi->bpport0.mac_port);
		break;
	case 'J':
		snprintf(lineout, size, line, pi->port.device, pi->port.mac_port);
		break;
	case 'K':
		snprintf(lineout, size, line, pi->redriver_i2c_bus);
		break;
	case 'L':
		snprintf(lineout, size, line, pi->vpd_i2c_bus);
		break;
	case 'M':
		snprintf(lineout, size, line, pi->bpport1.device, pi->bpport1.mac_port);
		break;
	case 'N':
		swap = (line[0] - '0') & 1;
		if (pi->index >= 0 && pi->index < SWAPS_MAX)
			swap = swap ^ pi->rx_swaps[pi->index];
		snprintf(lineout, size, "%d", swap);
		break;
	case 'O':
		swap = strtol(line, NULL, 16) & 0xf;
		for (i = 0; i < 4; i++)
			if (pi->index + i >= 0 && pi->index + i < SWAPS_MAX)
				swap = swap ^ (pi->tx_swaps[pi->index + i] << i);
		snprintf(lineout, size, "%x", swap);
		break;
	case 'P':
		swap = strtol(line, NULL, 16) & 0xf;
		for (i = 0; i < 4; i++)
			if (pi->index + i >= 0 && pi->index + i < SWAPS_MAX)
				swap = swap ^ (pi->rx_swaps[pi->index + i] << i);
		snprintf(lineout, size, "%x", swap);
		break;
	case 'Q':
		if (pi->sdsoreg == 0xff) {
			if (strstr(line, "%x"))
				lineout[0] = 0;
			else
				strncpy(lineout, line, size);
		} else if (pi->sdsoreg) {
			if (!strstr(line, "%x"))
				lineout[0] = 0;
			else
				snprintf(lineout, size, line, pi->sdsoreg);
		} else {
			lineout[0] = 0;
		}
		break;
	case 'R':
		if (pi->sds40gobit > -1)
			snprintf(lineout, size, line, pi->sds40gobit);
		else
			lineout[0] = 0;
		break;
	case 'S':
		snprintf(lineout, size, line, pi->port.device, nicmod_serdes_map[pi->port.mac_port]);
		break;
	case 'T':
		if (pi->led_slot > -1)
			snprintf(lineout, size, line, pi->led_slot_intf, pi->led_slot);
		else
			lineout[0] = 0;
		break;
	case 'U':
		if (pi->pid == line[0])
			strncpy(lineout, line + 1, size);
		else
			lineout[0] = 0;
		break;
	case 'V':
		if (pi->bundle_id >= 0)
			snprintf(lineout, size, line, pi->bundle_id);
		else
			lineout[0] = 0;
		break;
	case 'W':
		pi->port.mac_port &= ~3;
		lineout[0] = 0;
		break;
	case 'X':
		lineout[0] = 0;
		if (line[0] == '4')
			eth_next = 4;
		if (pi->led_slot > -1) {
			pi->led_slot += eth_next;
			if (pi->led_slot == 12) {
				pi->led_slot = 0;
				pi->led_slot_intf++;
			}
		}
		pi->slot_i2c_port++;
		if (pi->index >= 0)
			pi->index += eth_next;
		pi->port.mac_port += pi->sd_direction * eth_next;
		break;
	case 'Y':
		eth_next = 4;
		phymod_end_of_module(pi, line, lineout, size, eth_next);
		break;
	case 'Z':
		phymod_end_of_module(pi, line, lineout, size, eth_next);
		break;
	default:
		strncpy(lineout, "ERROR", size);
		fprintf(stderr, "%s Error with fixup type %c\n", __func__, function);
		rc = -1;
		break;
	}
	return rc;
}

static int get_next_phy(struct xgs_plt_handle *xph)
{
	char key[32];
	int i;

	for (i = 0; ; i++) {
		snprintf(key, sizeof(key), "phy%d.label", i);
		if (!xgs_plt_me_get(xph, key))
			break;
	}
	return i;
}

static int get_next_bp(struct xgs_plt_handle *xph)
{
	char key[32];
	int i;

	for (i = 0; ; i++) {
		snprintf(key, sizeof(key), "bp%d.init_speed", i);
		if (!xgs_plt_me_get(xph, key))
			break;
	}
	return i;
}

static int apply_phymod_hwinfo(struct xgs_plt_handle *xph, struct phymod_info *pi)
{
	int rc = 0;
	char key[128];
	const char *me;

	pi->phy = get_next_phy(xph);
	pi->bp = get_next_bp(xph);
	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.slot%c.eth.mac", me, pi->slot_name);
	rc = xgs_plt_get_mac(xph, key, &pi->mac_base);
	if (rc < 0) {
		fprintf(stderr, "Error with module MAC address pool %s %s\n", key, strerror(errno));
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.slot%c.eth.macs", me, pi->slot_name);
	rc = xgs_plt_get_int(xph, key, &pi->mac_pool_size);
	if (rc < 0) {
		fprintf(stderr, "Error with module MAC address pool size %s %s\n", key, strerror(errno));
		goto exit;
	}
exit:
	return rc;
}

int plt_module_set(struct xgs_plt_handle *xph, const char *key, const char *val, struct phymod_info *pi)
{
	int rc = 0;
	char fk[128];
	char fv[128];
	char keyo[128];
	const char *me;

	if (!key || !key[0] || !val || !val[0])
		goto exit;

	rc = phymod_fix_line(pi, key, fk, sizeof(fk));
	if (rc < 0)
		goto exit;
	rc = phymod_fix_line(pi, val, fv, sizeof(fv));
	if (rc < 0)
		goto exit;
	if (!fk[0] || !fv[0])
		goto exit;
	me = xgs_plt_get_me(xph);
	rc = snprintf(keyo, sizeof(keyo), "%s.%s", me, fk);
	if (rc < 0) {
		fprintf(stderr, "%s Error with key creation.\n", __func__);
		goto exit;
	}
	rc = xgs_plt_set(xph, keyo, fv);
	if (rc < 0) {
		fprintf(stderr, "%s Error with key insertion. %s=%s\n", __func__, keyo, fv);
		goto exit;
	}
exit:
	return rc;
}

static int load_plt_db(struct xgs_plt_handle *xph, const char *filename, char slot_name)
{
	int rc = 0;
	char *key;
	char *val;
	char *p;
	FILE *f = NULL;
	char buf[256];
	char *b;
	struct phymod_info *pi;

	if (slot_name) {
		rc = find_phymod_info(xph, slot_name, &pi);
		if (rc < 0)
			goto exit;
		rc = apply_phymod_hwinfo(xph, pi);
		if (rc < 0)
			goto exit;
	}

	f = fopen(filename, "r");
	if (!f) {
		rc = -1;
		goto exit;
	}
	b = fgets(buf, sizeof(buf), f);
	while (b) {
		key = b;
		/* Skip comments and blank lines. */
		if ((key[0] == ' ') || (key[0] == '#') || (key[0] == '\n')) {
			b = fgets(buf, sizeof(buf), f);
			continue;
		}
		p = strstr(b, "=");
		if (!p) {
			fprintf(stderr, "equal sign (=) not found\n");
			fprintf(stderr, "%s\n", b);
			rc = -1;
			goto exit;
		}
		*p = 0;
		val = p + 1;
		p = strstr(val, "\n");
		if (p)
			*p = 0;
		if (slot_name)
			rc = plt_module_set(xph, key, val, pi);
		else
			rc = xgs_plt_set(xph, key, val);
		if (rc < 0)
			fprintf(stderr, "Error setting %s=%s %s\n", key, val, strerror(errno));
		b = fgets(buf, sizeof(buf), f);
	}

exit:
	if (f)
		fclose(f);
	return rc;
}

/* do an extended probe (1 byte then 4 bytes then the whole rom) looking for a VPD database */
static struct xgs_plt_handle *test_eeprom_for_vpd(struct xgs_eeprom_handle *xeh, uint8_t *data)
{
	int i;
	int rc;
	struct xgs_plt_handle *xph = NULL;

	/* read the first byte and check it */
	rc = xgs_eeprom_smbus_read(xeh, 0, &data[0]);
	if (rc < 0)
		goto exit;
	if (data[0] != 0)
		goto exit;
	/* read the first 4 bytes and check them */
	for (i = 1; i < 4; i++) {
		rc = xgs_eeprom_smbus_read(xeh, i, &data[i]);
		if (rc < 0)
			goto exit;
	}
	if (data[1] != 2)
		goto exit;
	if (data[2] != 0x49)
		goto exit;
	if (data[3] != 0x48)
		goto exit;
	/* read the whole EEPROM and check the checksum */
	for (i = 4; i < VPD_EEPROM_SIZE; i++) {
		rc = xgs_eeprom_smbus_read(xeh, i, &data[i]);
		if (rc < 0)
			goto exit;
	}
	xph = xgs_plt_open_pointer(data);
exit:
	return xph;
}

/* search the first 8 I2C busses for a VPD prom at 0x57 */
static struct xgs_plt_handle *find_baseboard_vpd(void)
{
	int bus;
	struct xgs_eeprom_handle *xeh;
	struct xgs_plt_handle *xph = NULL;

	memset(vpd_data, 0xFF, sizeof(vpd_data));
	for (bus = 0; bus < 8; bus++) {
		xeh = xgs_eeprom_open(bus, 8, 0x57);
		if (xeh) {
			xph = test_eeprom_for_vpd(xeh, vpd_data);
			xgs_eeprom_close(xeh);
			if (xph)
				goto exit;
		}
	}
	fprintf(stderr, "Did not find a baseboard VPD EEPROM on I2C busses 0-7 at address 0x57\n");
exit:
	return xph;
}

static int load_baseboard_vpd_to_plt_db(struct xgs_plt_handle *xph)
{
	int rc = -1;
	struct xgs_plt_handle *vpd_xph;
	const char *key;
	const char *val;
	void *ptr = NULL;
	const char *me;
	char fullkey[128];

	vpd_xph = find_baseboard_vpd();
	if (!vpd_xph)
		goto exit;
	me = xgs_plt_get_me(xph);

	key = xgs_plt_key_next(vpd_xph, &ptr);
	while (key) {
		val = xgs_plt_get(vpd_xph, key);
		snprintf(fullkey, sizeof(fullkey), "%s.%s", me, key);
		rc = xgs_plt_set(xph, fullkey, val);
		if (rc < 0)
			goto exit;
		key = xgs_plt_key_next(vpd_xph, &ptr);
	}

	rc = 0;
exit:
	if (vpd_xph)
		xgs_plt_close(vpd_xph);

	return rc;
}

static int find_and_load_db_file(struct xgs_plt_handle *xph, char slot_name)
{
	int rc = -1;
	const char *me;
	const char *partno;
	const char *revision;
	const char *class = NULL;
	int rev;
	char key[128];
	char slot_name_key[128];
	char cmd[128];
	char buf[256];
	char frevision[3];
	char fclass[2];
	int frev;
	char *b;
	FILE *f = NULL;
	int found = -1;

	slot_name_key[0] = '\0';
	if (slot_name)
		snprintf(slot_name_key, sizeof(slot_name_key), "slot%c.", slot_name);
	me = xgs_plt_get_me(xph);
	rc = snprintf(key, sizeof(key), "%s.%sassembly.partno", me, slot_name_key);
	if (rc < 0) {
		fprintf(stderr, "%s Error with key truncation\n", __func__);
		goto exit;
	}
	partno = xgs_plt_get(xph, key);
	if (!partno) {
		fprintf(stderr, "Did not find an assembly.partno in the VPD %s\n", key);
		rc = -1;
		goto exit;
	}
	rc = snprintf(key, sizeof(key), "%s.%sassembly.revision", me, slot_name_key);
	if (rc < 0) {
		fprintf(stderr, "%s Error with key truncation\n", __func__);
		goto exit;
	}
	revision = xgs_plt_get(xph, key);
	if (!revision) {
		fprintf(stderr, "Did not find an assembly.revision in the VPD %s\n", key);
		rc = -1;
		goto exit;
	}
	rev = strtol(revision, NULL, 10);
	memset(fclass, 0, sizeof(fclass));
	if (!slot_name) {
		rc = snprintf(key, sizeof(key), "%s.class", me);
		if (rc < 0) {
			fprintf(stderr, "%s Error with key truncation\n", __func__);
			goto exit;
		}
		class = xgs_plt_get(xph, key);
		if (class)
			fclass[0] = class[0];
	}

	/* we reverse sort the files to get the right file for the board revision. */
	rc = snprintf(cmd, sizeof(cmd), "cd /opt/sophos/plt; ls -1r %s%s*.txt", partno, fclass);
	if (rc < 0) {
		fprintf(stderr, "%s Error with cmd truncation\n", __func__);
		goto exit;
	}
	f = popen(cmd, "r");
	if (!f) {
		fprintf(stderr, "Did not find /opt/sophos/plt data\n");
		rc = -1;
		goto exit;
	}

	b = fgets(buf, sizeof(buf), f);
	while (b) {
		frevision[0] = b[14];
		frevision[1] = b[15];
		frevision[2] = 0;
		frev = strtol(frevision, NULL, 10);
		if (frev <= rev) {
			found = frev;
			b = NULL;
			continue;
		}
		b = fgets(buf, sizeof(buf), f);
	}
	pclose(f);
	f = NULL;
	if (found < 0)
		goto exit;
	rc = snprintf(cmd, sizeof(cmd), "/opt/sophos/plt/%s%sR%2.2d.txt", partno, fclass, found);
	if (rc < 0) {
		fprintf(stderr, "%s Error with cmd truncation\n", __func__);
		goto exit;
	}
	rc = load_plt_db(xph, cmd, slot_name);
	if (rc < 0)
		fprintf(stderr, "Error loading plt db file %s %s\n", cmd, strerror(errno));
exit:
	if (f)
		pclose(f);
	return rc;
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

static int write_eth_mac_address(struct xgs_plt_handle *xph, int eth, struct xgs_plt_mac *base_mac, int macs)
{
	int rc = -1;
	struct xgs_plt_mac mac;
	const char *me;
	int mac_off;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.eth%d.mac", me, eth);
	rc = xgs_plt_get_int(xph, key, &mac_off);
	if (rc < 0) {
		fprintf(stderr, "Error getting the MAC index for %s\n", key);
		goto exit;
	}
	if (mac_off >= macs) {
		fprintf(stderr, "Error with index %d from key %s is larger than MAC pool size %d\n",
			mac_off, key, macs);
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	mac_add(&mac, base_mac, mac_off);
	rc = xgs_plt_set_mac(xph, key, &mac);
exit:
	return rc;
}

static int write_backplane_mac_address(struct xgs_plt_handle *xph, int bp, struct xgs_plt_mac *base_mac, int macs)
{
	int rc = -1;
	struct xgs_plt_mac mac;
	const char *me;
	int mac_off;
	char key[128];
	int port;

	me = xgs_plt_get_me(xph);
	for (port = 0; port < 2; port++) {
		snprintf(key, sizeof(key), "%s.bp%d.port%d.mac", me, bp, port);
		rc = xgs_plt_get_int(xph, key, &mac_off);
		if (rc < 0) {
			fprintf(stderr, "Error getting the MAC index for %s\n", key);
			goto exit;
		}
		if (mac_off >= macs) {
			fprintf(stderr, "Error with index %d from key %s is larger than MAC pool size %d\n",
				mac_off, key, macs);
			rc = -1;
			goto exit;
		}
		mac_add(&mac, base_mac, mac_off);
		rc = xgs_plt_set_mac(xph, key, &mac);
		if (rc < 0)
			goto exit;
	}
exit:
	return rc;
}

static int assign_baseboard_mac_addresses(struct xgs_plt_handle *xph)
{
	int rc = -1;
	const char *me;
	const char *eth;
	const char *init_speed;
	char key[128];
	struct xgs_plt_mac base_mac;
	int macs;
	int phy_count;
	int p;
	int eth_count;
	int eth0;
	int eth1;
	int eth2;
	int eth3;

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.eth.mac", me);
	rc = xgs_plt_get_mac(xph, key, &base_mac);
	if (rc < 0) {
		fprintf(stderr, "Error getting the base MAC address for the MAC pool %s\n", key);
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.eth.macs", me);
	rc = xgs_plt_get_int(xph, key, &macs);
	if (rc < 0) {
		fprintf(stderr, "Error getting the MAC address pool size %s\n", key);
		goto exit;
	}
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy_count < 0) {
		fprintf(stderr, "Error getting the phyX plt db count\n");
		goto exit;
	}
	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.eth", me, p);
		eth = xgs_plt_get(xph, key);
		if (!eth) {
			fprintf(stderr, "Error getting the eth entry %s\n", key);
			goto exit;
		}
		eth_count = sscanf(eth, "%i:%i:%i:%i", &eth0, &eth1, &eth2, &eth3);
		if (eth_count != 1 && eth_count != 4) {
			fprintf(stderr, "Error parsing %s=%s for eth entries\n", key, eth);
			goto exit;
		}
		rc = write_eth_mac_address(xph, eth0, &base_mac, macs);
		if (rc < 0)
			goto exit;
		if (eth_count == 4) {
			rc = write_eth_mac_address(xph, eth1, &base_mac, macs);
			if (rc < 0)
				goto exit;
			rc = write_eth_mac_address(xph, eth2, &base_mac, macs);
			if (rc < 0)
				goto exit;
			rc = write_eth_mac_address(xph, eth3, &base_mac, macs);
			if (rc < 0)
				goto exit;
		}
	}
	/* do backplane ports */
	for (p = 0; p < 9; p++) {
		snprintf(key, sizeof(key), "%s.bp%d.init_speed", me, p);
		init_speed = xgs_plt_get(xph, key);
		if (!init_speed)
			break;
		rc = write_backplane_mac_address(xph, p, &base_mac, macs);
		if (rc < 0)
			goto exit;
	}

exit:
	return rc;
}

static int detect_module(struct xgs_plt_handle *xph, char slot_name, struct xgs_spi_cpld_handle *xsch, int *nicmod_detection)
{
	int rc = -1;
	int count;
	int reg;
	int bit;
	uint32_t value;
	const char *me;
	const char *presdet;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "slot%c.presdet", slot_name);
	presdet = xgs_plt_me_get(xph, key);
	if (!presdet) {
		fprintf(stderr, "Did not find %s in platform database\n", key);
		rc = -1;
		goto exit;
	}
	count = sscanf(presdet, "cpld:%i:%i", &reg, &bit);
	if (count != 2) {
		fprintf(stderr, "Error parsing presdet %s\n", presdet);
		rc = -1;
		goto exit;
	}
	rc = xgs_spi_cpld_read(xsch, reg, &value);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_spi_cpld_read reg %d %s\n", reg, strerror(errno));
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.slot%c.present", me, slot_name);
	rc = xgs_plt_set_int(xph, key, (value >> bit) & 1);
	if (rc < 0)
		goto exit;
	if (slot_name == 'C' || slot_name == 'D') {
		snprintf(key, sizeof(key), "%s.device%d.present", me, slot_name - 'A' + 1);
		rc = xgs_plt_set_int(xph, key, (value >> bit) & 1);
		if (rc < 0)
			goto exit;
		if (slot_name == 'C' && (value >> bit) & 1)
			*nicmod_detection |= 1;
		if (slot_name == 'D' && (value >> bit) & 1)
			*nicmod_detection |= 2;
	}
exit:
	return rc;
}

static int load_module_plt_data(struct xgs_plt_handle *xph, char slot_name)
{
	int rc = 0;
	char key[128];
	char fullkey[128];
	int present;
	const char *vpd;
	const char *me;
	const char *k;
	const char *v;
	int bus;
	int addr;
	struct xgs_plt_handle *vpd_xph = NULL;
	struct xgs_eeprom_handle *xeh = NULL;
	void *ptr = NULL;
	int count;

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.slot%c.present", me, slot_name);
	rc = xgs_plt_get_int(xph, key, &present);
	if (rc < 0)
		goto exit;
	if (!present) {
		rc = 0;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.slot%c.vpd", me, slot_name);
	vpd = xgs_plt_get(xph, key);
	if (!vpd) {
		fprintf(stderr, "Error reading vpd %s\n", key);
		rc = -1;
		goto exit;
	}
	count = sscanf(vpd, "i2c1:%i:%i", &bus, &addr);
	if (count != 2) {
		fprintf(stderr, "Error parsing vpd %s=%s\n", key, vpd);
		rc = -1;
		goto exit;
	}
	memset(vpd_data, 0xFF, sizeof(vpd_data));
	xeh = xgs_eeprom_open(bus, 8, addr);
	if (!xeh) {
		fprintf(stderr, "Error opening I2C bus %d at address 0x%2.2x\n", bus, addr);
		rc = -1;
		goto exit;
	}
	rc = xgs_eeprom_smbus_read_i2c_select(xeh, xph, slot_name);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_eeprom_smbus_read_i2c_select\n");
		goto exit;
	}
	vpd_xph = test_eeprom_for_vpd(xeh, vpd_data);
	xgs_eeprom_close(xeh);
	if (!vpd_xph) {
		fprintf(stderr, "Did not find a VPD EEPROM on I2C bus %d at address 0x%2.2x\n", bus, addr);
		rc = -1;
		goto exit;
	}

	me = xgs_plt_get_me(xph);

	k = xgs_plt_key_next(vpd_xph, &ptr);
	while (k) {
		v = xgs_plt_get(vpd_xph, k);
		snprintf(fullkey, sizeof(fullkey), "%s.slot%c.%s", me, slot_name, k);
		rc = xgs_plt_set(xph, fullkey, v);
		if (rc < 0)
			goto exit;
		k = xgs_plt_key_next(vpd_xph, &ptr);
	}
	rc = find_and_load_db_file(xph, slot_name);
	if (rc < 0) {
		fprintf(stderr, "Error loading db file for slot %c\n", slot_name);
		goto exit;
	}
exit:
	if (vpd_xph)
		xgs_plt_close(vpd_xph);

	return rc;
}

static int fix_2u_device_ids(struct xgs_plt_handle *xph, int nicmod_detection)
{
	int rc = 0;
	int d;
	int sel = nicmod_detection & 3;
	int ids[4][4] = { { 1, 0, 2, 3 },
			  { 1, 0, 2, 3 },
			  { 1, 0, 3, 2 },
			  { 1, 0, 2, 3 } };
	char key[128];
	const char *me;

	me = xgs_plt_get_me(xph);
	for (d = 0; d < 4; d++) {
		snprintf(key, sizeof(key), "%s.device%d.id", me, d + 1);
		rc = xgs_plt_set_int(xph, key, ids[sel][d]);
		if (rc < 0)
			goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int check_for_modules(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int modules = 0;
	int nicmod_detection;
	const char *partno;
	struct xgs_spi_cpld_handle *xsch = NULL;
	int i;
	char slot_names[4] = { 'A', 'B', 'C', 'D' };

	partno = xgs_plt_me_get(xph, "assembly.partno");
	if (!partno) {
		rc = -1;
		goto exit;
	}
	/* 1US has a single phymod slot */
	if (!strncmp(partno, "AMDA0202", 8) || !strncmp(partno, "AMDA0004", 8))
		modules = 1;
	/* 1UL has two phymod slots */
	if (!strncmp(partno, "AMDA0203", 8) || !strncmp(partno, "AMDA0228", 8))
		modules = 2;
	/* 2U has two phymod slots and up to two nicmod slots */
	if (!strncmp(partno, "AMDA0204", 8) || !strncmp(partno, "AMDA0205", 8) ||
	    !strncmp(partno, "AMDA0225", 8) || !strncmp(partno, "AMDA0226", 8))
		modules = 4;
	if (!modules) {
		rc = 0;
		goto exit;
	}
	xsch = xgs_spi_cpld_open_wipi(xph);
	if (!xsch) {
		fprintf(stderr, "Error with xgs_spi_cpld_open %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	nicmod_detection = 0;
	for (i = 0; i < modules; i++) {
		rc = detect_module(xph, slot_names[i], xsch, &nicmod_detection);
		if (rc < 0)
			goto exit;
	}
	xgs_spi_cpld_close(xsch);
	if (!strncmp(partno, "AMDA0204", 8) || !strncmp(partno, "AMDA0205", 8) ||
	    !strncmp(partno, "AMDA0225", 8) || !strncmp(partno, "AMDA0226", 8)) {
		rc = fix_2u_device_ids(xph, nicmod_detection);
		if (rc < 0)
			goto exit;
	}
	xsch = NULL;
	for (i = 0; i < modules; i++) {
		rc = load_module_plt_data(xph, slot_names[i]);
		if (rc < 0)
			goto exit;
	}
exit:
	if (xsch)
		xgs_spi_cpld_close(xsch);
	return rc;
}

static int free_leftover_mac_addresses(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int u;
	int m;
	const char *used;
	const char *macs;
	const char *me;
	char key[128];
	char value[128];
	struct xgs_plt_mac mac_base;
	struct xgs_plt_mac mac;

	me = xgs_plt_get_me(xph);
	used = xgs_plt_me_get(xph, "eth.macs.used");
	if (!used)
		goto exit;
	macs = xgs_plt_me_get(xph, "eth.macs");
	if (!macs) {
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.eth.mac", me);
	rc = xgs_plt_get_mac(xph, key, &mac_base);
	if (rc < 0)
		goto exit;
	u = strtol(used, NULL, 0);
	m = strtol(macs, NULL, 0);
	mac_add(&mac, &mac_base, u);
	rc = xgs_plt_set_mac(xph, "cpu0.eth.mac", &mac);
	if (rc < 0)
		goto exit;
	snprintf(value, sizeof(value), "%d", m - u);
	rc = xgs_plt_set(xph, "cpu0.eth.macs", value);
exit:
	return rc;
}

static int change_to_breakout(struct xgs_plt_handle *xph, int phy, int eth_start)
{
	int rc = 0;
	ssize_t wrc = 0;
	int i;
	char key[128];
	char value[128];
	const char *me;
	struct xgs_plt_mac mac_base;
	struct xgs_plt_mac mac;
	struct xgs_plt_port port;
	const char *tx_swap;
	const char *rx_swap;
	const char *type;
	const char *ratecap;
	const char *boflip;
	const char *txconfig;
	char *txconfigd = NULL;
	const char *txconfig1;
	const char *txconfig10;
	const char *txconfig25;
	int txsw = 0;
	int rxsw = 0;
	int count;
	struct txconfig_serdes sd1[4];
	struct txconfig_serdes sd10[4];
	struct txconfig_serdes sd25[4];
	int lanes;
	int speed;
	int swap_mask;
	int fd;
	char bot;
	int sin[4] = { 0, 1, 2, 3 };
	int sif[4] = { 3, 2, 1, 0 };
	int *si = sin;

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.phy%d.type", me, phy);
	type = xgs_plt_get(xph, key);
	if (!type) {
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.phy%d.ratecap", me, phy);
	ratecap = xgs_plt_get(xph, key);
	snprintf(key, sizeof(key), "%s.phy%d.boflip", me, phy);
	boflip = xgs_plt_get(xph, key);
	if (boflip && boflip[0] == '1')
		si = sif;
	snprintf(key, sizeof(key), "%s/%d", BREAKOUT_DIR, eth_start);
	fd = open(key, O_RDONLY);
	if (fd < 0)
		goto exit;
	wrc = read(fd, &bot, sizeof(bot));
	if (wrc < 0) {
		rc = -1;
		goto exit;
	}
	close(fd);
	lanes = 1;
	speed = 10;
	swap_mask = 1;
	if (!strcmp(type, "QSFP28")) {
		speed = 25;
		if (bot == '2') {
			speed = 50;
			lanes = 2;
			swap_mask = 3;
		}
	}
	snprintf(key, sizeof(key), "%s.phy%d.eth", me, phy);
	if (lanes == 1)
		snprintf(value, sizeof(value), "%d:%d:%d:%d", eth_start, eth_start + 1, eth_start + 2, eth_start + 3);
	else
		snprintf(value, sizeof(value), "%d:%d", eth_start, eth_start + 2);
	rc = xgs_plt_set(xph, key, value);
	if (rc < 0)
		goto exit;
	if (ratecap) {
		snprintf(key, sizeof(key), "%s.phy%d.ratecap", me, phy);
		snprintf(value, sizeof(value), "%d000", speed);
		rc = xgs_plt_set(xph, key, value);
		if (rc < 0)
			goto exit;
	}
	if (bot == '2') {
		snprintf(key, sizeof(key), "%s.phy%d.802_3ap.speed", me, phy);
		rc = xgs_plt_set(xph, key, "50000");
		if (rc < 0)
			goto exit;
	} else if (bot == '4') {
		snprintf(key, sizeof(key), "%s.phy%d.802_3ap.speed", me, phy);
		rc = xgs_plt_set(xph, key, "25000");
		if (rc < 0)
			goto exit;
	}
	snprintf(key, sizeof(key), "%s.eth%d.txpnsw", me, eth_start);
	tx_swap = xgs_plt_get(xph, key);
	if (tx_swap)
		txsw = strtol(tx_swap, NULL, 16) & 0xf;
	snprintf(key, sizeof(key), "%s.eth%d.rxpnsw", me, eth_start);
	rx_swap = xgs_plt_get(xph, key);
	if (rx_swap)
		rxsw = strtol(rx_swap, NULL, 16) & 0xf;
	snprintf(key, sizeof(key), "%s.eth%d.txconfig", me, eth_start);
	txconfig = xgs_plt_get(xph, key);
	if (txconfig) {
		txconfigd = strdup(txconfig);
		if (!txconfigd) {
			rc = -1;
			goto exit;
		}
	}
	snprintf(key, sizeof(key), "%s.eth%d.txconfig1000", me, eth_start);
	txconfig1 = xgs_plt_get(xph, key);
	if (txconfig1) {
		count = sscanf(txconfig1, "%i,%i,%i,%i,%i:%i,%i,%i,%i,%i:%i,%i,%i,%i,%i:%i,%i,%i,%i,%i",
			       &sd1[0].v[0], &sd1[0].v[1], &sd1[0].v[2], &sd1[0].v[3], &sd1[0].v[4],
			       &sd1[1].v[0], &sd1[1].v[1], &sd1[1].v[2], &sd1[1].v[3], &sd1[1].v[4],
			       &sd1[2].v[0], &sd1[2].v[1], &sd1[2].v[2], &sd1[2].v[3], &sd1[2].v[4],
			       &sd1[3].v[0], &sd1[3].v[1], &sd1[3].v[2], &sd1[3].v[3], &sd1[3].v[4]);
		if (count != 20) {
			fprintf(stderr, "Error decoding entry %s=%s\n", key, txconfig1);
			rc = -1;
			goto exit;
		}
	}
	snprintf(key, sizeof(key), "%s.eth%d.txconfig10000", me, eth_start);
	txconfig10 = xgs_plt_get(xph, key);
	if (txconfig10) {
		count = sscanf(txconfig10, "%i,%i,%i,%i,%i:%i,%i,%i,%i,%i:%i,%i,%i,%i,%i:%i,%i,%i,%i,%i",
			       &sd10[0].v[0], &sd10[0].v[1], &sd10[0].v[2], &sd10[0].v[3], &sd10[0].v[4],
			       &sd10[1].v[0], &sd10[1].v[1], &sd10[1].v[2], &sd10[1].v[3], &sd10[1].v[4],
			       &sd10[2].v[0], &sd10[2].v[1], &sd10[2].v[2], &sd10[2].v[3], &sd10[2].v[4],
			       &sd10[3].v[0], &sd10[3].v[1], &sd10[3].v[2], &sd10[3].v[3], &sd10[3].v[4]);
		if (count != 20) {
			fprintf(stderr, "Error decoding entry %s=%s\n", key, txconfig10);
			rc = -1;
			goto exit;
		}
	}
	snprintf(key, sizeof(key), "%s.eth%d.txconfig25000", me, eth_start);
	txconfig25 = xgs_plt_get(xph, key);
	if (txconfig25) {
		count = sscanf(txconfig25, "%i,%i,%i,%i,%i:%i,%i,%i,%i,%i:%i,%i,%i,%i,%i:%i,%i,%i,%i,%i",
			       &sd25[0].v[0], &sd25[0].v[1], &sd25[0].v[2], &sd25[0].v[3], &sd25[0].v[4],
			       &sd25[1].v[0], &sd25[1].v[1], &sd25[1].v[2], &sd25[1].v[3], &sd25[1].v[4],
			       &sd25[2].v[0], &sd25[2].v[1], &sd25[2].v[2], &sd25[2].v[3], &sd25[2].v[4],
			       &sd25[3].v[0], &sd25[3].v[1], &sd25[3].v[2], &sd25[3].v[3], &sd25[3].v[4]);
		if (count != 20) {
			fprintf(stderr, "Error decoding entry %s=%s\n", key, txconfig25);
			rc = -1;
			goto exit;
		}
	}

	snprintf(key, sizeof(key), "%s.eth%d.mac", me, eth_start);
	rc = xgs_plt_get_mac(xph, key, &mac_base);
	if (rc < 0)
		goto exit;
	snprintf(key, sizeof(key), "%s.eth%d.port", me, eth_start);
	rc = xgs_plt_get_port(xph, key, &port);
	if (rc < 0)
		goto exit;
	for (i = 0; i < 4; i += lanes) {
		snprintf(key, sizeof(key), "%s.eth%d.phy", me, eth_start + si[i]);
		rc = xgs_plt_set_int(xph, key, phy);
		if (rc < 0)
			goto exit;
		snprintf(key, sizeof(key), "%s.eth%d.port", me, eth_start + si[i]);
		rc = xgs_plt_set_port(xph, key, &port);
		if (rc < 0)
			goto exit;
		port.mac_port += lanes;
		snprintf(key, sizeof(key), "%s.eth%d.init_speed", me, eth_start + si[i]);
		snprintf(value, sizeof(value), "%dG", speed);
		rc = xgs_plt_set(xph, key, value);
		if (rc < 0)
			goto exit;
		snprintf(key, sizeof(key), "%s.eth%d.lifport", me, eth_start + si[i]);
		rc = xgs_plt_set_int(xph, key, eth_start + i);
		if (rc < 0)
			goto exit;
		snprintf(key, sizeof(key), "%s.eth%d.lane", me, eth_start + si[i]);
		rc = xgs_plt_set_int(xph, key, i);
		if (rc < 0)
			goto exit;
		snprintf(key, sizeof(key), "%s.eth%d.lanes", me, eth_start + si[i]);
		rc = xgs_plt_set_int(xph, key, lanes);
		if (rc < 0)
			goto exit;
		if (tx_swap) {
			snprintf(key, sizeof(key), "%s.eth%d.txpnsw", me, eth_start + si[i]);
			rc = xgs_plt_set_int(xph, key, (txsw >> i) & swap_mask);
			if (rc < 0)
				goto exit;
		}
		if (rx_swap) {
			snprintf(key, sizeof(key), "%s.eth%d.rxpnsw", me, eth_start + si[i]);
			rc = xgs_plt_set_int(xph, key, (rxsw >> i) & swap_mask);
			if (rc < 0)
				goto exit;
		}
		if (txconfig) {
			snprintf(key, sizeof(key), "%s.eth%d.txconfig", me, eth_start + si[i]);
			rc = xgs_plt_set(xph, key, txconfigd);
			if (rc < 0)
				goto exit;
		}
		if (txconfig1) {
			if (lanes == 2) {
				snprintf(key, sizeof(key), "%s.eth%d.txconfig1000", me, eth_start + si[i]);
				snprintf(value, sizeof(value), "%d,%d,%d,%d,%d:%d,%d,%d,%d,%d",
					 sd1[i].v[0], sd1[i].v[1], sd1[i].v[2], sd1[i].v[3], sd1[i].v[4],
					 sd1[i + 1].v[0], sd1[i + 1].v[1], sd1[i + 1].v[2], sd1[i + 1].v[3], sd1[i + 1].v[4]);
				rc = xgs_plt_set(xph, key, value);
				if (rc < 0)
					goto exit;
			} else {
				snprintf(key, sizeof(key), "%s.eth%d.txconfig1000", me, eth_start + si[i]);
				snprintf(value, sizeof(value), "%d,%d,%d,%d,%d",
					 sd1[i].v[0], sd1[i].v[1], sd1[i].v[2], sd1[i].v[3], sd1[i].v[4]);
				rc = xgs_plt_set(xph, key, value);
				if (rc < 0)
					goto exit;
			}
		}
		if (txconfig10) {
			if (lanes == 2) {
				snprintf(key, sizeof(key), "%s.eth%d.txconfig10000", me, eth_start + si[i]);
				snprintf(value, sizeof(value), "%d,%d,%d,%d,%d:%d,%d,%d,%d,%d",
					 sd10[i].v[0], sd10[i].v[1], sd10[i].v[2], sd10[i].v[3], sd10[i].v[4],
					 sd10[i + 1].v[0], sd10[i + 1].v[1], sd10[i + 1].v[2], sd10[i + 1].v[3], sd10[i + 1].v[4]);
				rc = xgs_plt_set(xph, key, value);
				if (rc < 0)
					goto exit;
			} else {
				snprintf(key, sizeof(key), "%s.eth%d.txconfig10000", me, eth_start + si[i]);
				snprintf(value, sizeof(value), "%d,%d,%d,%d,%d",
					 sd10[i].v[0], sd10[i].v[1], sd10[i].v[2], sd10[i].v[3], sd10[i].v[4]);
				rc = xgs_plt_set(xph, key, value);
				if (rc < 0)
					goto exit;
			}
		}
		if (txconfig25) {
			if (lanes == 2) {
				snprintf(key, sizeof(key), "%s.eth%d.txconfig25000", me, eth_start + si[i]);
				snprintf(value, sizeof(value), "%d,%d,%d,%d,%d:%d,%d,%d,%d,%d",
					 sd25[i].v[0], sd25[i].v[1], sd25[i].v[2], sd25[i].v[3], sd25[i].v[4],
					 sd25[i + 1].v[0], sd25[i + 1].v[1], sd25[i + 1].v[2], sd25[i + 1].v[3], sd25[i + 1].v[4]);
				rc = xgs_plt_set(xph, key, value);
				if (rc < 0)
					goto exit;
			} else {
				snprintf(key, sizeof(key), "%s.eth%d.txconfig25000", me, eth_start + si[i]);
				snprintf(value, sizeof(value), "%d,%d,%d,%d,%d",
					 sd25[i].v[0], sd25[i].v[1], sd25[i].v[2], sd25[i].v[3], sd25[i].v[4]);
				rc = xgs_plt_set(xph, key, value);
				if (rc < 0)
					goto exit;
			}
		}
		snprintf(key, sizeof(key), "%s.eth%d.mac", me, eth_start + si[i]);
		mac_add(&mac, &mac_base, i);
		rc = xgs_plt_set_mac(xph, key, &mac);
		if (rc < 0)
			goto exit;
	}
	rc = 0;
exit:
	if (txconfigd)
		free(txconfigd);
	return rc;
}

static int write_1us_breakout_partition(int stat)
{
	int rc = 0;
	FILE *f;
	char *mode;

	if (stat != 0x11 && stat != 0x44 && stat != 0x14 && stat != 0x41) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	f = fopen("/tmp/qlm_config.txt", "w");
	if (!f) {
		rc = -1;
		goto exit;
	}
	mode = "ERROR";
	if ((stat & 0xf) == 1)
		mode = "XFI";
	if ((stat & 0xf) == 4)
		mode = "XLAUI";
	fprintf(f, "QLM=2 MODE=%s\n", mode);
	mode = "ERROR";
	if ((stat & 0xf0) == 0x10)
		mode = "XFI";
	if ((stat & 0xf0) == 0x40)
		mode = "XLAUI";
	fprintf(f, "QLM=3 MODE=%s\n", mode);
	fclose(f);
	rc = system("flashcp /tmp/qlm_config.txt /dev/mtd1");
	if (rc)
		rc = -1;
exit:
	return rc;
}

static int read_1us_breakout_partition(int *stat)
{
	int rc = 0;
	FILE *f = NULL;
	int i;
	int qlm;
	char buf[128];
	char *b;
	char mode;
	int shift;
	int modei;

	*stat = 0;
	/* if no mtd2 partition we can't support breakouts */
	rc = access("/dev/mtd2", F_OK);
	if (rc) {
		rc = -1;
		goto exit;
	}
	f = fopen("/dev/mtd1", "r");
	if (!f) {
		rc = -1;
		goto exit;
	}
	*stat = 0x11;
	for (i = 0; i < 2; i++) {
		b = fgets(buf, sizeof(buf), f);
		if (!b) {
			fclose(f);
			f = NULL;
			rc = write_1us_breakout_partition(*stat);
			goto exit;
		}
		rc = sscanf(b, "QLM=%d MODE=X%c", &qlm, &mode);
		if (rc != 2) {
			fclose(f);
			f = NULL;
			rc = write_1us_breakout_partition(*stat);
			goto exit;
		}
		if (qlm == 2) {
			shift = 0;
		} else if (qlm == 3) {
			shift = 4;
		} else {
			rc = -1;
			goto exit;
		}
		if (mode == 'L') {
			modei = 4;
		} else if (mode == 'F') {
			modei = 1;
		} else {
			rc = -1;
			goto exit;
		}
		*stat &= ~(0xf << shift);
		*stat |= (modei << shift);
	}
	rc = 0;
exit:
	if (f)
		fclose(f);
	return rc;
}

static int manage_1us_breakout_partition(struct xgs_plt_handle *xph)
{
	int rc = 0;
	const char *partno;
	int stat;
	int wanted_stat;
	int eth = ONEUS_ETH_START;
	const char *val;
	int lanes;
	char key[128];

	partno = xgs_plt_me_get(xph, "assembly.partno");
	if (!partno) {
		rc = -1;
		goto exit;
	}
	/* if not a 1US nothing needed. */
	if (strncmp(partno, "AMDA0202", 8)) {
		rc = 0;
		goto exit;
	}
	rc = read_1us_breakout_partition(&stat);
	if (rc < 0)
		goto exit;
	wanted_stat = 0x11;
	rc = snprintf(key, sizeof(key), "eth%d.lanes", eth);
	if (rc < 0 || rc >= (int)sizeof(key)) {
		fprintf(stderr, "Error with string truncation\n");
		rc = -1;
		goto exit;
	}
	val = xgs_plt_me_get(xph, key);
	if (val) {
		lanes = strtol(val, NULL, 0);
		if (lanes == 4) {
			wanted_stat &= ~0xf;
			wanted_stat |= 4;
		}
	}
	rc = snprintf(key, sizeof(key), "eth%d.lanes", eth + 4);
	if (rc < 0 || rc >= (int)sizeof(key)) {
		fprintf(stderr, "Error with string truncation\n");
		rc = -1;
		goto exit;
	}
	val = xgs_plt_me_get(xph, key);
	if (val) {
		lanes = strtol(val, NULL, 0);
		if (lanes == 4) {
			wanted_stat &= ~0xf0;
			wanted_stat |= 0x40;
		}
	}
	if (stat != wanted_stat) {
		rc = write_1us_breakout_partition(wanted_stat);
		if (!rc) {
			rc = system("reboot");
			if (rc < 0)
				fprintf(stderr, "Error trying to run reboot\n");
		}
	}
exit:
	return rc;
}

static int manage_breakouts(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int eth;
	int p;
	char cmd[128];
	char key[128];
	DIR *d = NULL;
	struct dirent *de;
	const char *type;
	const char *phy;
	const char *name;

	rc = xgs_create_phy_index(xph);
	if (rc < 0)
		goto exit;

	rc = snprintf(cmd, sizeof(cmd), "mkdir -p %s", BREAKOUT_DIR);
	if (rc < 0 || rc >= (int)sizeof(cmd)) {
		fprintf(stderr, "Error with string truncation\n");
		rc = -1;
		goto exit;
	}
	rc = system(cmd);
	if (rc < 0)
		goto exit;
	d = opendir(BREAKOUT_DIR);
	if (!d) {
		rc = -1;
		goto exit;
	}
	de = readdir(d);
	while (de) {
		if (de->d_name[0] != '.') {
			name = de->d_name;
			if (strspn(de->d_name, "0123456789") != strlen(name)) {
				rc = snprintf(cmd, sizeof(cmd), "%s/%s", BREAKOUT_DIR, name);
				if (rc < 0 || rc >= (int)sizeof(cmd)) {
					rc = -1;
					goto exit;
				}
				rc = remove(cmd);
				if (rc < 0)
					goto exit;
			}
		}
		de = readdir(d);
	}
	closedir(d);
	d = opendir(BREAKOUT_DIR);
	if (!d) {
		rc = -1;
		goto exit;
	}
	de = readdir(d);
	while (de) {
		if (de->d_name[0] != '.') {
			name = de->d_name;
			eth = strtol(name, NULL, 0);
			rc = snprintf(key, sizeof(key), "eth%d.phy", eth);
			if (rc < 0 || rc >= (int)sizeof(key)) {
				fprintf(stderr, "Error with string truncation\n");
				rc = -1;
				goto exit;
			}
			phy = xgs_plt_me_get(xph, key);
			rc = snprintf(cmd, sizeof(cmd), "%s/%s", BREAKOUT_DIR, name);
			if (rc < 0 || rc >= (int)sizeof(cmd)) {
				fprintf(stderr, "Error with string truncation\n");
				rc = -1;
				goto exit;
			}
			if (!phy) {
				rc = remove(cmd);
				if (rc < 0)
					goto exit;
				de = readdir(d);
				continue;
			}
			p = strtol(phy, NULL, 0);
			rc = snprintf(key, sizeof(key), "phy%s.type", phy);
			if (rc < 0 || rc >= (int)sizeof(key)) {
				fprintf(stderr, "Error with string truncation\n");
				rc = -1;
				goto exit;
			}
			type = xgs_plt_me_get(xph, key);
			if (!type) {
				rc = remove(cmd);
				if (rc < 0)
					goto exit;
				de = readdir(d);
				continue;
			}
			if (strcmp(type, "QSFP") && strcmp(type, "QSFP28")) {
				rc = remove(cmd);
				if (rc < 0)
					goto exit;
				de = readdir(d);
				continue;
			}
			rc = change_to_breakout(xph, p, eth);
			if (rc < 0)
				goto exit;
		}
		de = readdir(d);
	}
	rc = manage_1us_breakout_partition(xph);
exit:
	if (d)
		closedir(d);
	return rc;
}

static int load_txconfig_values(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int file_found;
	struct txconfig_phymods_file tcf;
	char key[128];
	char value[128];
	const char *me;
	const char *mod;
	const char *eth;
	const char *phy;
	const char *init_speed;
	int eths[4];
	int phy_count;
	int p;
	int eth_start = 0;
	int count;
	int e;
	int ethi;

	rc = find_and_load_txconfig_file(xph, &tcf, &file_found);
	if (rc < 0)
		goto exit;
	if (!file_found) {
		rc = 0;
		goto exit;
	}
	phy_count = xgs_plt_get_phy_count(xph);
	me = xgs_plt_get_me(xph);
	for (p = 0; p < phy_count; p++) {
		/* if it's not a module ignore it. */
		rc = snprintf(key, sizeof(key), "%s.phy%d.mod", me, p);
		if (rc < 0 || rc >= (int)sizeof(key)) {
			fprintf(stderr, "Error with string truncation\n");
			rc = -1;
			goto exit;
		}
		mod = xgs_plt_get(xph, key);
		if (!mod)
			continue;
		if (mod[0] != 'A' && mod[0] != 'B')
			continue;
		/* if it has a phy attached ignore it. */
		rc = snprintf(key, sizeof(key), "%s.phy%d.phy", me, p);
		if (rc < 0 || rc >= (int)sizeof(key)) {
			fprintf(stderr, "Error with string truncation\n");
			rc = -1;
			goto exit;
		}
		phy = xgs_plt_get(xph, key);
		if (phy)
			continue;
		rc = snprintf(key, sizeof(key), "%s.phy%d.eth", me, p);
		if (rc < 0 || rc >= (int)sizeof(key)) {
			fprintf(stderr, "Error with string truncation\n");
			rc = -1;
			goto exit;
		}
		eth = xgs_plt_get(xph, key);
		if (!eth) {
			fprintf(stderr, "Entry %s not found\n", key);
			rc = -1;
			goto exit;
		}
		count = sscanf(eth, "%i:%i:%i:%i", &eths[0], &eths[1], &eths[2], &eths[3]);
		if (count != 1 && count != 4) {
			fprintf(stderr, "Error decoding entry %s=%s\n", key, eth);
			rc = -1;
			goto exit;
		}
		if (!eth_start)
			eth_start = eths[0];
		for (e = 0; e < count; e++) {
			snprintf(key, sizeof(key), "%s.eth%d.init_speed", me, eths[e]);
			init_speed = xgs_plt_get(xph, key);
			if (!init_speed) {
				fprintf(stderr, "Error missing entry %s\n", key);
				rc = -1;
				goto exit;
			}
			snprintf(key, sizeof(key), "%s.eth%d.txconfig", me, eths[e]);
			rc = xgs_plt_set(xph, key, "1000;10000");
			if (rc < 0) {
				fprintf(stderr, "Error setting %s=%s\n", key, "1000;10000");
				goto exit;
			}
			snprintf(key, sizeof(key), "%s.eth%d.txconfig10000", me, eths[e]);
			ethi = eths[e] - eth_start;
			if (!strcmp(init_speed, "10G") || !strcmp(init_speed, "1G")) {
				snprintf(value, sizeof(value), "%d,%d,%d,%d,%d",
					 tcf.tc[ethi].v[0], tcf.tc[ethi].v[1], tcf.tc[ethi].v[2],
					 tcf.tc[ethi].v[3], tcf.tc[ethi].v[4]);
				rc = xgs_plt_set(xph, key, value);
				if (rc < 0) {
					fprintf(stderr, "Error setting %s=%s\n", key, value);
					goto exit;
				}
			}
			if (!strcmp(init_speed, "40G")) {
				snprintf(value, sizeof(value), "%d,%d,%d,%d,%d:%d,%d,%d,%d,%d:%d,%d,%d,%d,%d:%d,%d,%d,%d,%d",
					 tcf.tc[ethi].v[0], tcf.tc[ethi].v[1], tcf.tc[ethi].v[2], tcf.tc[ethi].v[3], tcf.tc[ethi].v[4],
					 tcf.tc[ethi + 1].v[0], tcf.tc[ethi + 1].v[1], tcf.tc[ethi + 1].v[2], tcf.tc[ethi + 1].v[3], tcf.tc[ethi + 1].v[4],
					 tcf.tc[ethi + 2].v[0], tcf.tc[ethi + 2].v[1], tcf.tc[ethi + 2].v[2], tcf.tc[ethi + 2].v[3], tcf.tc[ethi + 2].v[4],
					 tcf.tc[ethi + 3].v[0], tcf.tc[ethi + 3].v[1], tcf.tc[ethi + 3].v[2], tcf.tc[ethi + 3].v[3], tcf.tc[ethi + 3].v[4]);
				rc = xgs_plt_set(xph, key, value);
				if (rc < 0) {
					fprintf(stderr, "Error setting %s=%s\n", key, value);
					goto exit;
				}
			}
			snprintf(key, sizeof(key), "%s.eth%d.txconfig1000", me, eths[e]);
			ethi = eths[e] - eth_start;
			if (!strcmp(init_speed, "10G") || !strcmp(init_speed, "1G")) {
				snprintf(value, sizeof(value), "%d,%d,%d,%d,%d",
					 tcf.tc[ethi + 16].v[0], tcf.tc[ethi + 16].v[1], tcf.tc[ethi + 16].v[2],
					 tcf.tc[ethi + 16].v[3], tcf.tc[ethi + 16].v[4]);
				rc = xgs_plt_set(xph, key, value);
				if (rc < 0) {
					fprintf(stderr, "Error setting %s=%s\n", key, value);
					goto exit;
				}
			}
			if (!strcmp(init_speed, "40G")) {
				snprintf(value, sizeof(value), "%d,%d,%d,%d,%d:%d,%d,%d,%d,%d:%d,%d,%d,%d,%d:%d,%d,%d,%d,%d",
					 tcf.tc[ethi + 16].v[0], tcf.tc[ethi + 16].v[1], tcf.tc[ethi + 16].v[2], tcf.tc[ethi + 16].v[3], tcf.tc[ethi + 16].v[4],
					 tcf.tc[ethi + 1 + 16].v[0], tcf.tc[ethi + 1 + 16].v[1], tcf.tc[ethi + 1 + 16].v[2], tcf.tc[ethi + 1 + 16].v[3], tcf.tc[ethi + 1 + 16].v[4],
					 tcf.tc[ethi + 2 + 16].v[0], tcf.tc[ethi + 2 + 16].v[1], tcf.tc[ethi + 2 + 16].v[2], tcf.tc[ethi + 2 + 16].v[3], tcf.tc[ethi + 2 + 16].v[4],
					 tcf.tc[ethi + 3 + 16].v[0], tcf.tc[ethi + 3 + 16].v[1], tcf.tc[ethi + 3 + 16].v[2], tcf.tc[ethi + 3 + 16].v[3], tcf.tc[ethi + 3 + 16].v[4]);
				rc = xgs_plt_set(xph, key, value);
				if (rc < 0) {
					fprintf(stderr, "Error setting %s=%s\n", key, value);
					goto exit;
				}
			}
		}
	}
exit:
	return rc;
}

static int probe_and_create_plt_db(struct xgs_plt_handle *xph)
{
	int rc = -1;

	rc = load_baseboard_vpd_to_plt_db(xph);
	if (rc < 0)
		goto exit;
	rc = find_and_load_db_file(xph, 0);
	if (rc < 0)
		goto exit;
	rc = assign_baseboard_mac_addresses(xph);
	if (rc < 0)
		goto exit;
	rc = check_for_modules(xph);
	if (rc < 0)
		goto exit;
	rc = free_leftover_mac_addresses(xph);
	if (rc < 0)
		goto exit;
	rc = manage_breakouts(xph);
	if (rc < 0)
		goto exit;
	rc = load_txconfig_values(xph);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	struct xgs_plt_handle *xph;
	int c;
	int longindex;
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "mockup",       1, NULL, 'm' },
		{ "database",     1, NULL, 'd' },
		{ "probe",        0, NULL, 'p' }
	};
	char *mockup_filename = NULL;
	char *database_filename = NULL;
	int probe_opt = 0;

	while ((c = getopt_long(argc, argv, "m:d:ph", options, &longindex)) != -1) {
		switch (c) {
		case 'm':
			mockup_filename = optarg;
			break;
		case 'd':
			database_filename = optarg;
			break;
		case 'p':
			probe_opt = 1;
			break;
		case 'h':
			usage(argv[0]);
			exit(EXIT_SUCCESS);
		default:
			usage(argv[0]);
			exit(EXIT_FAILURE);
		}
	}

	if (optind < argc) {
		fprintf(stderr, "Unexpected argument after options\n");
		exit(EXIT_FAILURE);
	}
	if (!mockup_filename && !probe_opt) {
		fprintf(stderr, "You must use one of -m or -p\n");
		exit(EXIT_FAILURE);
	}
	if (probe_opt)
		remove(DB_FILENAME);

	if (database_filename)
		xph = xgs_plt_open_name(database_filename, O_RDWR);
	else
		xph = xgs_plt_open(O_RDWR);
	if (!xph) {
		fprintf(stderr, "Error opening platform db. %s\n", strerror(errno));
		exit(EXIT_FAILURE);
	}
	if (mockup_filename) {
		load_plt_db(xph, mockup_filename, 0);
		goto exit;
	}
	if (probe_opt) {
		rc = probe_and_create_plt_db(xph);
		if (rc < 0) {
			fprintf(stderr, "Error with probe_and_create_plt_db. %s\n", strerror(errno));
			exit(EXIT_FAILURE);
		}
		goto exit;
	}
exit:
	xgs_plt_close(xph);

	exit(EXIT_SUCCESS);
}
