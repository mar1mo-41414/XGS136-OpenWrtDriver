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
#include <syslog.h>
#include <time.h>
#include <signal.h>
#include <termios.h>
#include <semaphore.h>
#include <mqueue.h>

#include "xgs_sff.h"
#include "xgs_platform.h"
#include "xgs_spled.h"
#include "xgs_mdio.h"
#include "xgs_reg.h"
#include "xgs_cpld.h"
#include "xgs_led.h"
#include "xgs_i2c.h"

#ifndef BIT
#define BIT(x) (1 << (x))
#endif
static int notdone = 1;
static const char **labels;
static int no_daemonize_opt;

struct xgs_sff_handle *sff_xsh;

static struct xgs_spled_handle *xsplh;
static uint32_t switch_spled_bm;
static int sp3610_spled_bl;
static uint32_t soc_spled_bm;
static int phy_count;
static struct xgs_mdio_handle *switch_spled_xmh;
static int switch_spled_addr;
static uint16_t switch_spled_status[11];
#define SP_STATUS_MASK (BIT(11) | BIT(8) | BIT(9) | BIT(13))

#define MAX_TF_RATE_ENTRY (3)
#define MAX_STATIC_PHY (128)

#define ARMADA_ST_COUNT (9)
struct armada_soc_port_status {
	int phy;
	int link;
	int speed;
	int last_speed;
	uint32_t link_addr;
	int used;
};

static struct armada_soc_port_status soc_port_st[ARMADA_ST_COUNT];

enum led_type {
	none = 0,
	p1543_45,   /* 1543 PHY clause 45 MDIO access */
	p1543_22,   /* 1543 PHY clause 22 MDIO access */
	p41Xc,      /* 412C PHY clause 45 MDIO access */
	p5113,      /* 5113 PHY clause 45 MDIO access */
	s6193,      /* 6193X switch clause 22 MDIO access */
	spgpio,     /* speed only on GPIO pins */
	spcpld,     /* 1UL only speed only by CPLD register access */
	bbcpldsds,  /* serial data stream override through CPLD register access */
	oussds,     /* 1US only serial data stream generated through a UART */
	adm,        /* Armada SoC dm access */
	p3610,      /* 3610 PHY clause 45 MDIO access */
	sp3610      /* Speed from the 3610 PHY to cpld register */
};

enum led_position {
	left,
	right
};

enum led_color {
	off = 0,
	slow,
	fast,
	restore,
	medium
};

struct led_control {
	enum led_type t;
	int identify;
	int disable;
	int under_control;
	enum led_color control_setting;
	int updated;
	uint32_t state;
	int state_saved;
	int mdio_bus;
	int mdio_address;
	int port;
	int slot_name;
	int reg;
	int shift;
	int adm_index;
	uint32_t adm_ca;
};

struct port_led_control {
	struct led_control l;
	struct led_control r;
	struct timespec start;
	int duration;
};

static struct port_led_control *port_lc;
static int led_event_mq = -1;
static char led_event_buffer[XGS_LED_MSG_BUFFER_SIZE];
static struct xgs_mdio_handle *led_phy_xmh;
static int led_phy_mdio_bus;
static int led_change;
static int led_on;
static struct xgs_cpld_handle *led_xch;

struct armada_reg_init_entry {
	uint32_t address;
	uint32_t value;
	uint32_t mask;
};

static struct armada_reg_init_entry armada_soc_10G_led_init[] = {
	{ 0xf212a000, 0x70035, 0xffffffff },
	{ 0xf212a004, 0x3fc01ef, 0xffffffff },
	{ 0xf212a008, 0x00000FFF, 0xffffffff },
	{ 0xf2130e90, 0x19A, 0x0000fc00 },
	{ 0xf2130f30, 0xC, 0xffffffff },
	{ 0xf212a00c, 0x451000, 0xffffffff },
	{ 0xf212a128, 0xffffff, 0xffffffff },
	{ 0, 0, 0 },
};

static struct armada_reg_init_entry armada_soc_1G_led_init[] = {
	{ 0xf212a000, 0x70039, 0xffffffff },
	{ 0xf212a004, 0x03F00137, 0xffffffff },
	{ 0xf212a008, 0x00000F00, 0xffffffff },
	{ 0xf2130e90, 0x19A, 0x0000fc00 },
	{ 0xf2130f30, 0xC, 0xffffffff },
	{ 0xf212a00c, 0x8a2000, 0xffffffff },
	{ 0xf212a128, 0xffff7f, 0xffffffff },
	{ 0, 0, 0 },
};

static struct armada_reg_init_entry armada_soc_on_led_init[] = {
	{ 0xf212a000, 0x70025, 0xffffffff },
	{ 0xf212a00c, 0x3f000000, 0xffffffff },
	{ 0xf212a010, 0xffffffff, 0xffffffff },
	{ 0xf212a014, 0xffffffff, 0xffffffff },
	{ 0xf212a018, 0xffffffff, 0xffffffff },
	{ 0xf212a01c, 0xffffffff, 0xffffffff },
	{ 0xf212a020, 0xffffffff, 0xffffffff },
	{ 0xf212a024, 0xffffffff, 0xffffffff },
	{ 0, 0, 0 },
};

static struct armada_reg_init_entry armada_soc_off_led_init[] = {
	{ 0xf212a000, 0x70025, 0xffffffff },
	{ 0xf212a00c, 0x3f000000, 0xffffffff },
	{ 0xf212a010, 0x00000000, 0xffffffff },
	{ 0xf212a014, 0x00000000, 0xffffffff },
	{ 0xf212a018, 0x00000000, 0xffffffff },
	{ 0xf212a01c, 0x00000000, 0xffffffff },
	{ 0xf212a020, 0x00000000, 0xffffffff },
	{ 0xf212a024, 0x00000000, 0xffffffff },
	{ 0, 0, 0 },
};

struct sff_pin_control {
	uint32_t tx_disable_set:1;
	uint32_t tx_disable_val:1;
	uint32_t rate_select_0_set:1;
	uint32_t rate_select_0_val:1;
	uint32_t rate_select_1_set:1;
	uint32_t rate_select_1_val:1;
	uint32_t lp_mode_set:1;
	uint32_t lp_mode_val:1;
	uint32_t i2c_rate_select_set:1;
	uint32_t i2c_rate_select_val:1;
	uint32_t i2c_pin_support:1;
};

static struct sff_pin_control sff_pc[MAX_STATIC_PHY];

struct redriver_port_tuning {
	uint8_t tv;
	uint8_t rv;
};

struct redriver_phymod_tuning {
	struct redriver_port_tuning p[8];
};

struct redriver_tuning_file_rate_entry {
	struct redriver_phymod_tuning a;
	struct redriver_phymod_tuning b;
	int used;
};

struct redriver_tuning_file {
	struct redriver_tuning_file_rate_entry re[MAX_TF_RATE_ENTRY];
};

struct redriver_tuning_file rtf_a;
struct redriver_tuning_file rtf_b;

struct redriver_port_control {
	int used;
	int ab;
	int sdo;
	int count;
	int trigger;
	int trigger_index;
	int current_index;
	int trigger_lane;
	int current_lane;
	uint8_t bus;
	uint8_t addr;
	uint8_t treg[4];
	uint8_t rreg[4];
};

struct redriver_port_control rdpc[MAX_STATIC_PHY];

static int led_get_xch(void);

static char *get_timestamp(void)
{
	static char ts[30];
	struct timespec tp;

	clock_gettime(CLOCK_MONOTONIC, &tp);
	snprintf(ts, sizeof(ts), "%d.%9.9d ", (int)tp.tv_sec, (int)tp.tv_nsec);

	return ts;
}

#include "xgs_1us_led_bus.c"

void usage(const char *program)
{
	printf("Usage %s\n"
	       "\n"
	       "  -d           Do not daemonize.\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static void sigint_handler(int s __attribute__ ((unused)))
{
	static int terminated;

	if (!terminated) {
		notdone = 0;
		terminated = 1;
	}
}

static int load_redriver_tuning_file(const char *filename,
				     struct redriver_tuning_file *rtf)
{
	int rc = 0;
	int wl = 0;
	int index;
	int ab;
	int tv;
	int rv;
	int count;
	FILE *f = NULL;
	char buf[256];
	char *b;

	memset(rtf, 0, sizeof(struct redriver_tuning_file));
	f = fopen(filename, "r");
	if (!f) {
		fprintf(stderr, "Error opening file %s\n", filename);
		rc = -1;
		goto exit;
	}
	b = fgets(buf, sizeof(buf), f);
	while (b) {
		if (wl >= 48)
			goto exit;
		/* Skip comments and blank lines. */
		if ((b[0] == ' ') || (b[0] == '#') || (b[0] == '\n')) {
			b = fgets(buf, sizeof(buf), f);
			continue;
		}
		count = sscanf(b, "%i, %i", &tv, &rv);
		if (count != 2) {
			fprintf(stderr, "Error decoding working line %d %s of file %s\n",
				wl, b, filename);
			rc = -1;
			goto exit;
		}
		index = wl >> 4;
		ab = (wl >> 3) & 1;
		rtf->re[index].used = 1;
		if (ab) {
			rtf->re[index].b.p[wl & 7].tv = tv & 0xff;
			rtf->re[index].b.p[wl & 7].rv = rv & 0xff;
		} else {
			rtf->re[index].a.p[wl & 7].tv = tv & 0xff;
			rtf->re[index].a.p[wl & 7].rv = rv & 0xff;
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

static int find_and_load_redriver_tuning_file(struct xgs_plt_handle *xph, char slot_name, struct redriver_tuning_file *rtf, int *file_found)
{
	int rc = -1;
	const char *me;
	const char *partno;
	const char *revision;
	int rev;
	char key[128];
	char slot_name_key[128];
	char cmd[128];
	char buf[256];
	char frevision[3];
	int frev;
	char *b;
	FILE *f = NULL;
	int found = -1;

	*file_found = 0;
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

	/* we reverse sort the files to get the right file for the board revision. */
	rc = snprintf(cmd, sizeof(cmd), "cd /opt/sophos/plt; ls -1r RT%s*.txt 2> /dev/null", partno);
	if (rc < 0) {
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
	rc = snprintf(cmd, sizeof(cmd), "/opt/sophos/plt/RT%sR%2.2d.txt", partno, found);
	if (rc < 0) {
		fprintf(stderr, "%s Error with cmd truncation\n", __func__);
		goto exit;
	}
	rc = load_redriver_tuning_file(cmd, rtf);
	if (rc < 0)
		fprintf(stderr, "Error with load_redriver_tuning_file file %s %s\n", cmd, strerror(errno));
	*file_found = 1;
	rc = 0;
exit:
	if (f)
		pclose(f);
	return rc;
}

static int led_change_phy_mdio_bus(int bus)
{
	int rc = 0;

	if (led_phy_xmh && led_phy_mdio_bus == bus)
		goto exit;
	if (led_phy_xmh) {
		if (led_phy_mdio_bus >= 8)
			xgs_mdio_set_mode(led_phy_xmh, 0);
		xgs_mdio_close(led_phy_xmh);
		led_phy_xmh = NULL;
	}
	led_phy_xmh = xgs_mdio_open(bus);
	if (!led_phy_xmh) {
		rc = -1;
		goto exit;
	}
	led_phy_mdio_bus = bus;
	if (bus >= 8)
		xgs_mdio_set_mode(led_phy_xmh, 1);
exit:
	return rc;
}

static int led_get_xch(void)
{
	int rc = 0;

	if (led_xch)
		goto exit;
	led_xch = xgs_cpld_open();
	if (!led_xch)
		rc = -1;
exit:
	return rc;
}

static int check_mvl1543(struct xgs_plt_handle *xph, int phy, int *mvl)
{
	int rc = 0;
	int count;
	int bus;
	int addr;
	int clause;
	const char *sff;
	const char *mvl1543;
	char key[128];

	*mvl = 1;
	snprintf(key, sizeof(key), "phy%d.phy", phy);
	sff = xgs_plt_me_get(xph, key);
	if (!sff) {
		*mvl = 0;
		goto exit;
	}
	if (strncmp(sff, "MVL1543", 7)) {
		*mvl = 0;
		goto exit;
	}
	snprintf(key, sizeof(key), "phy%d.MVL1543", phy);
	mvl1543 = xgs_plt_me_get(xph, key);
	if (!mvl1543) {
		rc = -1;
		goto exit;
	}
	clause = 45;
	count = sscanf(mvl1543, "mdio45:%i:%i", &bus, &addr);
	if (count != 2) {
		clause = 22;
		count = sscanf(mvl1543, "mdio22:%i:%i", &bus, &addr);
		if (count != 2) {
			rc = -1;
			goto exit;
		}
	}
	rc = 0;
	port_lc[phy].l.mdio_bus = bus;
	port_lc[phy].r.mdio_bus = bus;
	port_lc[phy].l.mdio_address = addr;
	port_lc[phy].r.mdio_address = addr;
	if (clause == 45) {
		port_lc[phy].l.t = p1543_45;
		port_lc[phy].r.t = p1543_45;
	} else {
		port_lc[phy].l.t = p1543_22;
		port_lc[phy].r.t = p1543_22;
	}
exit:
	return rc;
}

static int check_mvl5113(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int count;
	int bus;
	int addr;
	int port;
	const char *sff;
	const char *mvl5113;
	char key[128];

	snprintf(key, sizeof(key), "phy%d.phy", phy);
	sff = xgs_plt_me_get(xph, key);
	if (!sff)
		goto exit;
	if (strncmp(sff, "MVL5113", 7))
		goto exit;
	snprintf(key, sizeof(key), "phy%d.MVL5113", phy);
	mvl5113 = xgs_plt_me_get(xph, key);
	if (!mvl5113) {
		rc = -1;
		goto exit;
	}
	count = sscanf(mvl5113, "mdio45:%i:%i:%i", &bus, &addr, &port);
	if (count != 3) {
		rc = -1;
		goto exit;
	}
	rc = 0;
	port_lc[phy].l.mdio_bus = bus;
	port_lc[phy].l.mdio_address = addr;
	port_lc[phy].l.port = port;
	port_lc[phy].l.t = p5113;
exit:
	return rc;
}

static int check_aqr41Xc(struct xgs_plt_handle *xph, int phy, int *aqr)
{
	int rc = 0;
	int count;
	int bus;
	int addr;
	const char *sff;
	const char *aqr41X;
	char key[128];

	*aqr = 1;
	snprintf(key, sizeof(key), "phy%d.phy", phy);
	sff = xgs_plt_me_get(xph, key);
	if (!sff) {
		*aqr = 0;
		goto exit;
	}
	if (strncmp(sff, "AQR412", 6) && strncmp(sff, "AQR415", 6)) {
		*aqr = 0;
		goto exit;
	}
	snprintf(key, sizeof(key), "phy%d.AQR412", phy);
	aqr41X = xgs_plt_me_get(xph, key);
	if (!aqr41X) {
		snprintf(key, sizeof(key), "phy%d.AQR415", phy);
		aqr41X = xgs_plt_me_get(xph, key);
	}
	if (!aqr41X) {
		rc = -1;
		goto exit;
	}
	count = sscanf(aqr41X, "mdio45:%i:%i", &bus, &addr);
	if (count != 2) {
		rc = -1;
		goto exit;
	}
	rc = 0;
	port_lc[phy].l.mdio_bus = bus;
	port_lc[phy].r.mdio_bus = bus;
	port_lc[phy].l.mdio_address = addr;
	port_lc[phy].r.mdio_address = addr;
	port_lc[phy].l.t = p41Xc;
	port_lc[phy].r.t = p41Xc;
exit:
	return rc;
}

static int check_soho6193(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int count;
	int bus;
	int addr;
	const char *soho;
	const char *me;
	int eth;
	struct xgs_plt_port port;
	char key[128];

	me = xgs_plt_get_me(xph);
	soho = xgs_plt_me_get(xph, "device1");
	if (!soho)
		goto exit;
	if (strcmp(soho, "88E6193X"))
		goto exit;
	snprintf(key, sizeof(key), "%s.phy%d.eth", me, phy);
	rc = xgs_plt_get_int(xph, key, &eth);
	if (rc < 0)
		goto exit;
	snprintf(key, sizeof(key), "%s.eth%d.port", me, eth);
	rc = xgs_plt_get_port(xph, key, &port);
	if (rc < 0)
		goto exit;
	if (port.device != 1) {
		rc = 0;
		goto exit;
	}
	soho = xgs_plt_me_get(xph, "device1.mdio");
	if (!soho) {
		rc = -1;
		goto exit;
	}
	count = sscanf(soho, "mdio22:%i:%i", &bus, &addr);
	if (count != 2) {
		rc = -1;
		goto exit;
	}
	rc = 0;
	port_lc[phy].l.mdio_bus = bus;
	port_lc[phy].l.mdio_address = addr;
	port_lc[phy].l.port = port.mac_port;
	port_lc[phy].l.t = s6193;
exit:
	return rc;
}

static int check_mvl3610(struct xgs_plt_handle *xph, int phy, int *mvl)
{
	int rc = 0;
	int count;
	int bus;
	int addr;
	int cpld_slot_name;
	int cpld_reg;
	int cpld_shift;
	const char *sff;
	const char *mvl3610;
	const char *spled;
	char key[128];

	*mvl = 1;
	snprintf(key, sizeof(key), "phy%d.phy", phy);
	sff = xgs_plt_me_get(xph, key);
	if (!sff) {
		*mvl = 0;
		goto exit;
	}
	if (strncmp(sff, "MVL3610", 7)) {
		*mvl = 0;
		goto exit;
	}
	snprintf(key, sizeof(key), "phy%d.MVL3610", phy);
	mvl3610 = xgs_plt_me_get(xph, key);
	if (!mvl3610) {
		rc = -1;
		goto exit;
	}
	count = sscanf(mvl3610, "mdio45:%i:%i", &bus, &addr);
	if (count != 2) {
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "phy%d.ledsp3610", phy);
	spled = xgs_plt_me_get(xph, key);
	if (!spled) {
		rc = -1;
		goto exit;
	}
	cpld_slot_name = 0;
	count = sscanf(spled, "cpld:%i.%i", &cpld_reg, &cpld_shift);
	if (count != 2) {
		cpld_slot_name = 'A';
		count = sscanf(spled, "cpldA:%i.%i", &cpld_reg, &cpld_shift);
	}
	if (count != 2) {
		cpld_slot_name = 'B';
		count = sscanf(spled, "cpldB:%i.%i", &cpld_reg, &cpld_shift);
	}
	if (count != 2) {
		rc = -1;
		goto exit;
	}
	port_lc[phy].l.mdio_bus = bus;
	port_lc[phy].r.mdio_bus = bus;
	port_lc[phy].l.mdio_address = addr;
	port_lc[phy].r.mdio_address = addr;
	port_lc[phy].l.t = p3610;
	port_lc[phy].r.t = sp3610;
	port_lc[phy].r.slot_name = cpld_slot_name;
	port_lc[phy].r.reg = cpld_reg;
	port_lc[phy].r.shift = cpld_shift;

	sp3610_spled_bl = 1;

	rc = 0;
exit:
	return rc;
}

static int check_adm(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int count;
	uint32_t adm_ca = 0;
	const char *linkl;
	const char *me;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.phy%d.bit.link", me, phy);
	linkl = xgs_plt_get(xph, key);
	if (!linkl)
		goto exit;
	if (strncmp(linkl, "adm", 3))
		goto exit;
	count = sscanf(linkl, "adm:%i",
		       &adm_ca);
	if (count != 1) {
		rc = -1;
		goto exit;
	}
	port_lc[phy].l.t = adm;
	port_lc[phy].l.adm_ca = adm_ca;
	port_lc[phy].l.adm_index = -1;
	rc = 0;
exit:
	return rc;
}

static int check_1us_sds(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	const char *partno;
	const char *type;
	const char *me;
	char key[128];

	me = xgs_plt_get_me(xph);
	partno = xgs_plt_me_get(xph, "assembly.partno");
	if (!partno) {
		rc = -1;
		goto exit;
	}
	if (strncmp(partno, "AMDA0202", 8))
		goto exit;
	snprintf(key, sizeof(key), "%s.phy%d.type", me, phy);
	type = xgs_plt_get(xph, key);
	if (!type) {
		rc = -1;
		goto exit;
	}
	if (strncmp(type, "SFP", 3))
		goto exit;

	if (port_lc[phy].l.t == p5113)
		port_lc[phy].r.t = oussds;
	if (port_lc[phy].l.t == none) {
		port_lc[phy].l.t = oussds;
		if (strcmp(type, "SFP"))
			port_lc[phy].r.t = oussds;
	}
	rc = 0;
exit:
	return rc;
}

static int check_speed_cpld(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int count;
	int reg;
	int shift;
	const char *ledsp;
	const char *me;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.phy%d.ledspeed", me, phy);
	ledsp = xgs_plt_get(xph, key);
	if (!ledsp)
		goto exit;
	count = sscanf(ledsp, "cpld:%i:%i", &reg, &shift);
	if (count != 2) {
		rc = -1;
		goto exit;
	}

	port_lc[phy].r.t = spcpld;
	port_lc[phy].r.reg = reg;
	port_lc[phy].r.shift = shift;
	rc = 0;
exit:
	return rc;
}

static int check_sds_cpld_override(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int count;
	int reg;
	int shift;
	const char *ledsp;
	const char *me;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.phy%d.ledsdso", me, phy);
	ledsp = xgs_plt_get(xph, key);
	if (!ledsp)
		goto exit;
	count = sscanf(ledsp, "cpld:%i.%i", &reg, &shift);
	if (count != 2) {
		rc = -1;
		goto exit;
	}

	port_lc[phy].r.t = bbcpldsds;
	port_lc[phy].r.reg = reg;
	port_lc[phy].r.shift = shift;
	if (port_lc[phy].l.t == none) {
		port_lc[phy].l.t = bbcpldsds;
		port_lc[phy].l.reg = reg;
		port_lc[phy].l.shift = shift;
	}
	rc = 0;
exit:
	return rc;
}

static int init_2U_10_disable_sfp_led(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int p;
	const char *partno;
	const char *sff;
	const char *phy;
	const char *type;
	const char *me;
	char key[128];

	partno = xgs_plt_me_get(xph, "assembly.partno");
	if (!partno) {
		rc = -1;
		goto exit;
	}
	if (!(!strncmp(partno, "AMDA0225", 8) ||
	      !strncmp(partno, "AMDA0226", 8)))
		goto exit;
	me = xgs_plt_get_me(xph);
	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.sff", me, p);
		sff = xgs_plt_get(xph, key);
		if (!sff)
			continue;
		snprintf(key, sizeof(key), "%s.phy%d.phy", me, p);
		phy = xgs_plt_get(xph, key);
		if (phy)
			continue;
		snprintf(key, sizeof(key), "%s.phy%d.type", me, p);
		type = xgs_plt_get(xph, key);
		if (!type)
			continue;
		if (strncmp(type, "SFP", 3))
			continue;
		port_lc[p].l.disable = 1;
		port_lc[p].r.disable = 1;
		port_lc[p].l.updated = 1;
		port_lc[p].r.updated = 1;
	}
exit:
	return rc;
}

static int init_for_led_commands(void)
{
	int rc = 0;
	struct mq_attr mqa;
	struct xgs_plt_handle *xph = NULL;
	int phy_count;
	int p;
	int test;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_plt_open %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in xgs_plt_open %s\n",
			get_timestamp(), strerror(errno));
		rc = -1;
		goto exit;
	}
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy_count < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_plt_get_phy_count %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in xgs_plt_get_phy_count %s\n",
			get_timestamp(), strerror(errno));
		goto exit;
	}
	port_lc = calloc(phy_count, sizeof(struct port_led_control));
	if (!port_lc) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error calloc failed %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error calloc failed %s\n",
			get_timestamp(), strerror(errno));
		goto exit;
	}

	/* Set up the message queue we receive commands on. */
	memset(&mqa, 0, sizeof(mqa));
	mqa.mq_flags = 0;
	mqa.mq_maxmsg = XGS_LED_MAX_MESSAGES;
	mqa.mq_msgsize = XGS_LED_MAX_MSG_SIZE;
	mqa.mq_curmsgs = 0;
	led_event_mq = mq_open(XGS_LED_MSG_Q_NAME, O_RDONLY | O_CREAT, XGS_LED_QUEUE_PERMISSIONS, &mqa);
	if (led_event_mq == -1) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in mq_open %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in mq_open %s\n",
			get_timestamp(), strerror(errno));
		goto exit;
	}
	memset(&mqa, 0, sizeof(mqa));
	mqa.mq_flags = O_NONBLOCK;
	rc = mq_setattr(led_event_mq, &mqa, NULL);
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with mq_setattr %s\n",
		       get_timestamp(), strerror(errno));
		if (no_daemonize_opt)
			fprintf(stderr, "%s Error with mq_setattr %s\n",
				get_timestamp(), strerror(errno));
		goto exit;
	}

	for (p = 0; p < phy_count; p++) {
		/* Marvell 1543 drives both LEDs. */
		rc = check_mvl1543(xph, p, &test);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with check_mvl1543 for phy %d %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with check_mvl1543 for phy %d %s\n",
				get_timestamp(), p, strerror(errno));
			test = 0;
		}
		if (test)
			continue;
		/* Marvell 3610 drives left LED and gets the speed for the right LED. */
		rc = check_mvl3610(xph, p, &test);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with check_mvl3610 for phy %d %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with check_mvl3610 for phy %d %s\n",
				get_timestamp(), p, strerror(errno));
			test = 0;
		}
		if (test)
			continue;
		/* Aquantia (Marvell) 412C drives both LEDs. */
		rc = check_aqr41Xc(xph, p, &test);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with check_aqr41Xc for phy %d %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with check_aqr41Xc for phy %d %s\n",
				get_timestamp(), p, strerror(errno));
			test = 0;
		}
		if (test)
			continue;
		/* Marvell 5113 drives left link/act LED only. */
		rc = check_mvl5113(xph, p);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with check_mvl5113 for phy %d %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with check_mvl5113 for phy %d %s\n",
				get_timestamp(), p, strerror(errno));
			test = 0;
		}
		/* Marvell 6193 drives left link/act LED only. */
		rc = check_soho6193(xph, p);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with check_soho6193 for phy %d %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with check_soho6193 for phy %d %s\n",
				get_timestamp(), p, strerror(errno));
			test = 0;
		}
		/* GPIO speed LED is right LED only */
		if (xsplh) {
			test = xgs_spled_use(xsplh, p);
			if (test < 0) {
				syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with xgs_spled_use for phy %d %s\n",
				       get_timestamp(), p, strerror(errno));
				fprintf(stderr, "%s Error with xgs_spled_use for phy %d %s\n",
					get_timestamp(), p, strerror(errno));
				test = 0;
			}
			if (test)
				port_lc[p].r.t = spgpio;
		}
		/* Armada SoC ports with link/activity serial bus for SFP */
		rc = check_adm(xph, p);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with check_adm for phy %d %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with check_adm for phy %d %s\n",
				get_timestamp(), p, strerror(errno));
		}
		/* 1US uart driven sds can be both LEDs if nothing else is driving an SFP */
		rc = check_1us_sds(xph, p);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with check_1us_sds for phy %d %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with check_1us_sds for phy %d %s\n",
				get_timestamp(), p, strerror(errno));
		}
		/* 1UL SFP+ speed leds */
		rc = check_speed_cpld(xph, p);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with check_speed_cpld for phy %d %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with check_speed_cpld for phy %d %s\n",
				get_timestamp(), p, strerror(errno));
		}
		/* base board cpld serial data stream override */
		rc = check_sds_cpld_override(xph, p);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with check_sds_cpld_override for phy %d %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with check_sds_cpld_override for phy %d %s\n",
				get_timestamp(), p, strerror(errno));
		}
	}
	/* init 2U-10 SFPs with LEDs in disable state. */
	rc = init_2U_10_disable_sfp_led(xph);
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with init_2U_10_disable_sfp_led %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error with init_2U_10_disable_sfp_led %s\n",
			get_timestamp(), strerror(errno));
	}
	rc = 0;
exit:
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

static void deinit_for_led_commands(void)
{
	if (led_event_mq > -1) {
		mq_close(led_event_mq);
		mq_unlink(XGS_LED_MSG_Q_NAME);
		led_event_mq = -1;
	}
	if (port_lc) {
		free(port_lc);
		port_lc = NULL;
	}
	if (led_phy_xmh) {
		if (led_phy_mdio_bus >= 8)
			xgs_mdio_set_mode(led_phy_xmh, 0);
		xgs_mdio_close(led_phy_xmh);
		led_phy_xmh = NULL;
	}
	if (led_xch) {
		xgs_cpld_close(led_xch);
		led_xch = NULL;
	}
}

static int load_armada_soc_reg_init(struct armada_reg_init_entry *rie, uint32_t base)
{
	int rc = 0;
	int i;
	uint32_t address;
	uint32_t value;

	i = 0;
	while (rie[i].address) {
		address = rie[i].address & 0x000fffff;
		address |= base & 0xfff00000;
		value = rie[i].value;
		if (rie[i].mask != 0xffffffff) {
			rc = tx_csr_read4_by_paddr(address, &value);
			if (rc < 0)
				goto exit;
			value &= ~rie[i].mask;
			value |= rie[i].value & rie[i].mask;
		}
		rc = tx_csr_write4_by_paddr(address, value);
		if (rc < 0)
			goto exit;
		i++;
	}
exit:
	return rc;
}

static int load_armada_soc_on_led_init(uint32_t base)
{
	return load_armada_soc_reg_init(armada_soc_on_led_init, base);
}

static int load_armada_soc_off_led_init(uint32_t base)
{
	return load_armada_soc_reg_init(armada_soc_off_led_init, base);
}

static int armada_find_st(uint32_t base, int *index)
{
	int rc = 0;
	int i;
	int p;
	struct led_control *lc;

	*index = -1;

	for (i = 0; i < ARMADA_ST_COUNT; i++) {
		if ((soc_port_st[i].link_addr & 0xfff00000) == (base & 0xfff00000))
			*index = i;
	}
	if (*index < 0) {
		rc = -1;
		goto exit;
	}
	for (p = 0; p < phy_count; p++) {
		lc = &port_lc[p].l;
		if (lc->t != adm)
			continue;
		if ((lc->adm_ca & 0xfff00000) != (base & 0xfff00000))
			continue;
		lc->adm_index = *index;
	}
	rc = 0;
exit:
	return rc;
};

static int load_armada_soc_led_init(uint32_t base, int index)
{
	int rc = 0;

	if (index < 0) {
		rc = armada_find_st(base, &index);
		if (rc < 0)
			goto exit;
	}
	if (!soc_port_st[index].link) {
		rc = load_armada_soc_reg_init(armada_soc_off_led_init, base);
		goto exit;
	}
	if (soc_port_st[index].speed == 10000) {
		rc = load_armada_soc_reg_init(armada_soc_10G_led_init, base);
		goto exit;
	}
	if (soc_port_st[index].speed == 1000) {
		rc = load_armada_soc_reg_init(armada_soc_1G_led_init, base);
		goto exit;
	}
	rc = -1;
exit:
	return rc;
}

static int do_one_led_command(void)
{
	int rc = 0;
	int count;
	int phy;
	int left_setting;
	int right_setting;
	int duration;
	int disable;
	int pin_mask;
	int pin_values;
	int rd_idx;
	int rd_lane;

	count = sscanf(led_event_buffer, "ledset %i %i %i", &phy, &left_setting, &right_setting);
	if (count == 3) {
		if (phy < 0 || phy >= phy_count ||
		    left_setting < 0 || left_setting > 3 ||
		    right_setting < 0 || right_setting > 4) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with decode of mq command %s phy %d out of range value\n",
			       get_timestamp(), led_event_buffer, phy);
			fprintf(stderr, "%s Error with decode of mq command %s phy %d out of range value\n",
				get_timestamp(), led_event_buffer, phy);
			goto exit;
		}
		if (left_setting < 3)
			port_lc[phy].l.under_control = 1;
		else
			port_lc[phy].l.under_control = 0;
		if (right_setting != 3)
			port_lc[phy].r.under_control = 1;
		else
			port_lc[phy].r.under_control = 0;
		port_lc[phy].l.control_setting = left_setting;
		port_lc[phy].r.control_setting = right_setting;
		port_lc[phy].l.updated = 1;
		port_lc[phy].r.updated = 1;
		/* Stop any currently running identify commands. */
		port_lc[phy].l.identify = 0;
		port_lc[phy].r.identify = 0;
		goto exit;
	}
	count = sscanf(led_event_buffer, "leddisable %i %i", &phy, &disable);
	if (count == 2) {
		if (phy < 0 || phy >= phy_count ||
		    disable < 0 || disable > 1) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with decode of mq command %s phy %d out of range value\n",
			       get_timestamp(), led_event_buffer, phy);
			fprintf(stderr, "%s Error with decode of mq command %s phy %d out of range value\n",
				get_timestamp(), led_event_buffer, phy);
			goto exit;
		}
		port_lc[phy].l.disable = disable;
		port_lc[phy].r.disable = disable;
		port_lc[phy].l.updated = 1;
		port_lc[phy].r.updated = 1;
		goto exit;
	}
	count = sscanf(led_event_buffer, "ledidentify %i %i", &phy, &duration);
	if (count == 2) {
		if (phy < 0 || phy >= phy_count) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with decode of mq command %s phy %d out of range\n",
			       get_timestamp(), led_event_buffer, phy);
			fprintf(stderr, "%s Error with decode of mq command %s phy %d out of range\n",
				get_timestamp(), led_event_buffer, phy);
			goto exit;
		}
		/* can't do identify if the LED is already under control */
		if (port_lc[phy].l.under_control || port_lc[phy].r.under_control)
			goto exit;
		if (duration < 0)
			duration = 99999;
		if (duration > 0) {
			port_lc[phy].l.identify = 1;
			port_lc[phy].r.identify = 1;
			port_lc[phy].duration = duration;
			clock_gettime(CLOCK_REALTIME, &port_lc[phy].start);
		} else {
			port_lc[phy].l.identify = 0;
			port_lc[phy].r.identify = 0;
		}
		port_lc[phy].l.updated = 1;
		port_lc[phy].r.updated = 1;
		goto exit;
	}
	count = sscanf(led_event_buffer, "sffset %i %i %i", &phy, &pin_mask, &pin_values);
	if (count == 3) {
		if (phy < 0 || phy >= phy_count) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with decode of mq command %s phy %d out of range\n",
			       get_timestamp(), led_event_buffer, phy);
			fprintf(stderr, "%s Error with decode of mq command %s phy %d out of range\n",
				get_timestamp(), led_event_buffer, phy);
			goto exit;
		}
		if (pin_mask & BIT(XGS_SFF_TX_DISABLE)) {
			sff_pc[phy].tx_disable_set = 1;
			if (pin_values & BIT(XGS_SFF_TX_DISABLE))
				sff_pc[phy].tx_disable_val = 1;
			else
				sff_pc[phy].tx_disable_val = 0;
		}
		if (pin_mask & BIT(XGS_SFF_RATE_SELECT_0)) {
			sff_pc[phy].rate_select_0_set = 1;
			if (pin_values & BIT(XGS_SFF_RATE_SELECT_0))
				sff_pc[phy].rate_select_0_val = 1;
			else
				sff_pc[phy].rate_select_0_val = 0;
		}
		if (pin_mask & BIT(XGS_SFF_RATE_SELECT_1)) {
			sff_pc[phy].rate_select_1_set = 1;
			if (pin_values & BIT(XGS_SFF_RATE_SELECT_1))
				sff_pc[phy].rate_select_1_val = 1;
			else
				sff_pc[phy].rate_select_1_val = 0;
		}
		if (pin_mask & BIT(XGS_SFF_LP_MODE)) {
			sff_pc[phy].lp_mode_set = 1;
			if (pin_values & BIT(XGS_SFF_LP_MODE))
				sff_pc[phy].lp_mode_val = 1;
			else
				sff_pc[phy].lp_mode_val = 0;
		}
		goto exit;
	}
	count = sscanf(led_event_buffer, "sffsetrd %i %i %i", &phy, &rd_idx, &rd_lane);
	if (count == 3) {
		if (phy < 0 || phy >= phy_count) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with decode of mq command %s phy %d out of range\n",
			       get_timestamp(), led_event_buffer, phy);
			fprintf(stderr, "%s Error with decode of mq command %s phy %d out of range\n",
				get_timestamp(), led_event_buffer, phy);
			goto exit;
		}
		if (rd_idx < 0 || rd_idx >= MAX_TF_RATE_ENTRY) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with decode of mq command %s rd_idx %d out of range\n",
			       get_timestamp(), led_event_buffer, rd_idx);
			fprintf(stderr, "%s Error with decode of mq command %s rd_idx %d out of range\n",
				get_timestamp(), led_event_buffer, rd_idx);
			goto exit;
		}
		/*
		 * use the redriver hook to change speed for the sff modules that do it trough I2C.
		 */
		if (sff_pc[phy].i2c_pin_support) {
			sff_pc[phy].i2c_rate_select_set = 1;
			sff_pc[phy].i2c_rate_select_val = 0;
			if (rd_idx != 2)
				sff_pc[phy].i2c_rate_select_val = 1;
		}
		/* don't bother to queue if there isn't actually
		 * something to load to a redriver.
		 */
		if (!rdpc[phy].used)
			goto exit;
		if (rdpc[phy].ab) {
			if (!rtf_b.re[rd_idx].used)
				goto exit;
		} else {
			if (!rtf_a.re[rd_idx].used)
				goto exit;
		}
		if (rdpc[phy].current_index == rd_idx && rdpc[phy].current_lane == rd_lane)
			goto exit;
		rdpc[phy].trigger = 1;
		rdpc[phy].trigger_index = rd_idx;
		rdpc[phy].trigger_lane = rd_lane;
		goto exit;
	}
	led_event_buffer[XGS_LED_MSG_BUFFER_SIZE - 1] = 0;
	syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with decode of mq command %s\n",
	       get_timestamp(), led_event_buffer);
	fprintf(stderr, "%s Error with decode of mq command %s\n",
		get_timestamp(), led_event_buffer);
exit:
	return rc;
}

static int do_led_command(void)
{
	int rc = 0;
	int erc = 0;
	int countdown = 3 * XGS_LED_MAX_MESSAGES;

	rc = do_one_led_command();
	if (rc < 0)
		erc = rc;

	while (countdown > 0) {
		rc = mq_receive(led_event_mq, led_event_buffer, XGS_LED_MSG_BUFFER_SIZE, NULL);
		if (rc < 0 && errno != EAGAIN) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with mq_receive %s\n",
			       get_timestamp(), strerror(errno));
			if (no_daemonize_opt)
				fprintf(stderr, "%s Error with mq_receive %s\n",
					get_timestamp(), strerror(errno));
			erc = rc;
		} else if (rc < 0 && errno == EAGAIN) {
			rc = erc;
			goto exit;
		} else {
			rc = do_one_led_command();
			if (rc < 0)
				erc = rc;
		}
		countdown--;
	}
exit:
	return rc;
}

static int mvl3610_get_phy_speed(int phy, int *speed)
{
	int rc = 0;
	uint16_t anctrl;
	uint16_t csr1;
	uint16_t pmac1;
	int speed_code;
	struct led_control *lc;

	*speed = 0;
	lc = &port_lc[phy].r;
	rc = led_change_phy_mdio_bus(lc->mdio_bus);
	if (rc < 0)
		goto exit;
	/* Auto-Negotiation Control Register bit 12 AN enable */
	rc = xgs_mdio_read45(led_phy_xmh, lc->mdio_address, 7, 0, &anctrl);
	if (rc < 0)
		goto exit;
	/* phy not awake yet */
	if (anctrl == 0xffff)
		goto exit;
	/* Copper Status Register 1 */
	rc = xgs_mdio_read45(led_phy_xmh, lc->mdio_address, 3, 0x8008, &csr1);
	if (rc < 0)
		goto exit;
	if (anctrl & BIT(12)) {
		/* AN resolved and link up bits 11 and 10 */
		if (((csr1 >> 10) & 3) != 3)
			goto exit;
		speed_code = ((csr1 >> 14) & 3) | (csr1 & 0xc);
		switch (speed_code) {
		case 0x0:
			*speed = 10;
			break;
		case 0x1:
			*speed = 100;
			break;
		case 0x2:
			*speed = 1000;
			break;
		case 0x3:
			*speed = 10000;
			break;
		case 0x7:
			*speed = 2500;
			break;
		case 0xb:
			*speed = 5000;
			break;
		default:
			rc = -1;
			goto exit;
		}
		goto exit;
	}
	/* if no link just exit */
	if (!(csr1 & BIT(10)))
		goto exit;
	/* PMA Control 1 Register */
	rc = xgs_mdio_read45(led_phy_xmh, lc->mdio_address, 1, 0x0000, &pmac1);
	if (rc < 0)
		goto exit;
	/* check for 10M and 100M only supported forced speeds */
	if (((pmac1 & BIT(6)) == 0) && ((pmac1 & BIT(13)) == 0)) {
		*speed = 10;
		goto exit;
	} else if (((pmac1 & BIT(6)) == 0) && ((pmac1 & BIT(13)) == BIT(13))) {
		*speed = 100;
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int mvl3610_set_speed_from_phy(int phy, int speed)
{
	int rc = 0;
	int sp_code;
	uint32_t data;
	struct led_control *lc;

	lc = &port_lc[phy].r;

	rc = led_get_xch();
	if (rc < 0)
		goto exit;

	switch (speed) {
	case 10:
		sp_code = 0;
		break;
	case 100:
		sp_code = 1;
		break;
	case 1000:
		sp_code = 2;
		break;
	case 2500:
		sp_code = 3;
		break;
	case 5000:
		sp_code = 4;
		break;
	case 10000:
		sp_code = 5;
		break;
	default:
		sp_code = 0;
	}
	rc = xgs_cpld_read(led_xch, lc->slot_name, lc->reg, &data);
	if (rc < 0)
		goto exit;
	data &= ~(0xf << lc->shift);
	data |= sp_code << lc->shift;
	rc = xgs_cpld_write(led_xch, lc->slot_name, lc->reg, data);
exit:
	return rc;
}

static int mvl3610_set_speed_led(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	int speed;
	struct led_control *lc;

	if (pos != right) {
		rc = -1;
		goto exit;
	}
	lc = &port_lc[phy].r;
	rc = led_change_phy_mdio_bus(lc->mdio_bus);
	if (rc < 0)
		goto exit;
	if (setting == restore) {
		rc = mvl3610_get_phy_speed(phy, &speed);
		if (rc < 0)
			goto exit;
		rc = mvl3610_set_speed_from_phy(phy, speed);
		if (rc < 0)
			goto exit;
		lc->state = speed & 0xffff;
	} else if (setting == off) {
		rc = mvl3610_set_speed_from_phy(phy, 0);
		if (rc < 0)
			goto exit;
	} else if (setting == slow) {
		rc = mvl3610_set_speed_from_phy(phy, 100);
		if (rc < 0)
			goto exit;
	} else if (setting == medium) {
		rc = mvl3610_set_speed_from_phy(phy, 1000);
		if (rc < 0)
			goto exit;
	} else if (setting == fast) {
		rc = mvl3610_set_speed_from_phy(phy, 10000);
		if (rc < 0)
			goto exit;
	}
exit:
	return rc;
}

#define CUNIT_LED0_CONTROL        0xF020
#define CUNIT_LED1_CONTROL        0xF021

static int mvl3610_set_led(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	struct led_control *lc;

	if (pos != left) {
		rc = -1;
		goto exit;
	}
	lc = &port_lc[phy].l;
	rc = led_change_phy_mdio_bus(lc->mdio_bus);
	if (rc < 0)
		goto exit;
	if (setting == restore) {
		/* LED 0 Control Register (Copper link) */
		rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, 0x1f, CUNIT_LED0_CONTROL, 0x0028);
		if (rc < 0)
			goto exit;
		/* LED 1 Control Register (activity) */
		rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, 0x1f, CUNIT_LED1_CONTROL, 0x0008);
		if (rc < 0)
			goto exit;
	} else if (setting == off) {
		rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, 0x1f, CUNIT_LED0_CONTROL, 0x0000);
		if (rc < 0)
			goto exit;
		rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, 0x1f, CUNIT_LED1_CONTROL, 0x0000);
		if (rc < 0)
			goto exit;
	} else if (setting == fast || setting == slow)  {
		rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, 0x1f, CUNIT_LED0_CONTROL, 0x0001);
		if (rc < 0)
			goto exit;
		rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, 0x1f, CUNIT_LED1_CONTROL, 0x0000);
		if (rc < 0)
			goto exit;
	}

	rc = 0;
exit:
	return rc;
}

static int mvl1543_set_led_45(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	uint16_t data;
	uint16_t reg = 0x8070;
	uint16_t left_mask = 0xff00;
	uint16_t right_mask = 0x00ff;
	uint16_t left_table[4] = { 0x8800, 0x8900, 0x8900, 0x8177 };
	uint16_t right_table[5] = { 0x0088, 0x0098, 0x0089, 0x8177, 0x0089 };
	uint16_t mask;
	uint16_t table;
	struct led_control *lc;

	if (pos == left) {
		mask = left_mask;
		table = left_table[setting];
		lc = &port_lc[phy].l;
	} else {
		mask = right_mask;
		table = right_table[setting];
		lc = &port_lc[phy].r;
	}
	rc = led_change_phy_mdio_bus(lc->mdio_bus);
	if (rc < 0)
		goto exit;
	rc = xgs_mdio_read45(led_phy_xmh, lc->mdio_address, 3, reg, &data);
	if (rc < 0)
		goto exit;
	data &= ~mask;
	data |= mask & table;
	data &= 0xffff;
	rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, 3, reg, data);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

static int mvl1543_set_led_22(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	uint16_t data;
	uint16_t reg = 16;
	uint16_t left_mask = 0xff00;
	uint16_t right_mask = 0x00ff;
	uint16_t left_table[4] = { 0x8800, 0x8900, 0x8900, 0x8177 };
	uint16_t right_table[5] = { 0x0088, 0x0098, 0x0089, 0x8177, 0x0089 };
	uint16_t mask;
	uint16_t table;
	struct led_control *lc;

	if (pos == left) {
		mask = left_mask;
		table = left_table[setting];
		lc = &port_lc[phy].l;
	} else {
		mask = right_mask;
		table = right_table[setting];
		lc = &port_lc[phy].r;
	}
	rc = led_change_phy_mdio_bus(lc->mdio_bus);
	if (rc < 0)
		goto exit;
	rc = xgs_mdio_read22_1543(led_phy_xmh, lc->mdio_address, 3, reg, &data);
	if (rc < 0)
		goto exit;
	data &= ~mask;
	data |= mask & table;
	data &= 0xffff;
	rc = xgs_mdio_write22_1543(led_phy_xmh, lc->mdio_address, 3, reg, data);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

static int mvl5113_set_led(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	uint16_t led_control_reg[4] = { 0xf437, 0xf439, 0xf43b, 0xf43d };
	uint16_t led_control_data[4] = { 0x6080, 0x6000, 0x6000, 0xa000 };
	struct led_control *lc;

	/* 5113 only supports left LED */
	if (pos != left) {
		rc = -1;
		goto exit;
	}
	lc = &port_lc[phy].l;
	if (lc->port < 0 || lc->port > 3) {
		rc = -1;
		goto exit;
	}
	rc = led_change_phy_mdio_bus(lc->mdio_bus);
	if (rc < 0)
		goto exit;
	rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, 0x1f, led_control_reg[lc->port], led_control_data[setting]);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

static int aqr41Xc_set_led(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	int dev = 0x1e;
	uint16_t left_reg = 0xc432;
	uint16_t right_reg0 = 0xc430;
	uint16_t right_reg1 = 0xc431;
	uint16_t right_reg2 = 0xc437;
	uint16_t left_table[4] = { 0, 0x0100, 0x0100, 0x406f };
	uint16_t right_table0[5] = { 0, 0x0100, 0, 0x0020, 0 };
	uint16_t right_table1[5] = { 0, 0, 0x0100, 0x4040, 0x0100 };
	uint16_t right_table2[5] = { 0, 0, 0, 2, 0 };
	struct led_control *lc;

	if (pos == left)
		lc = &port_lc[phy].l;
	else
		lc = &port_lc[phy].r;
	rc = led_change_phy_mdio_bus(lc->mdio_bus);
	if (rc < 0)
		goto exit;
	if (rc < 0)
		goto exit;
	if (pos == left) {
		rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, dev, left_reg, left_table[setting]);
		if (rc < 0)
			goto exit;
	} else {
		rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, dev, right_reg0, right_table0[setting]);
		if (rc < 0)
			goto exit;
		rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, dev, right_reg1, right_table1[setting]);
		if (rc < 0)
			goto exit;
		rc = xgs_mdio_write45(led_phy_xmh, lc->mdio_address, dev, right_reg2, right_table2[setting]);
		if (rc < 0)
			goto exit;
	}
exit:
	return rc;
}

static int soho6193_set_led(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	uint16_t data;
	struct led_control *lc;

	/* SOHO only supports left LED */
	if (pos != left) {
		rc = -1;
		goto exit;
	}
	lc = &port_lc[phy].l;
	if (!lc->state_saved) {
		rc = xgs_mdio_read_switch_led(switch_spled_xmh, lc->mdio_address, lc->port, 0, &data);
		if (rc < 0)
			goto exit;
		lc->state = data;
		lc->state_saved = 1;
	}

	data = 0xee;
	if (setting != off) {
		if ((lc->state & 0xf0) == 0xe0)
			data = 0xef;
		else
			data = 0xfe;
	}
	if (setting == restore)
		data = lc->state;
	rc = xgs_mdio_write_switch_led(switch_spled_xmh, lc->mdio_address, lc->port, 0, data);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

static int adm_set_led(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	struct led_control *lc;

	if (pos == right) {
		rc = -1;
		goto exit;
	}
	lc = &port_lc[phy].l;
	if (setting == off) {
		rc = load_armada_soc_off_led_init(lc->adm_ca);
		if (rc < 0)
			goto exit;
	}
	if (setting == fast || setting == slow || setting == medium) {
		rc = load_armada_soc_on_led_init(lc->adm_ca);
		if (rc < 0)
			goto exit;
	}
	if (setting == restore) {
		rc = load_armada_soc_led_init(lc->adm_ca, lc->adm_index);
		if (rc < 0)
			goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int speed_cpld_set_led(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	uint32_t data;
	struct led_control *lc;

	/* only supports right LED */
	if (pos != right) {
		rc = -1;
		goto exit;
	}
	lc = &port_lc[phy].r;
	rc = led_get_xch();
	if (rc < 0)
		goto exit;
	rc = xgs_cpld_read(led_xch, 0, lc->reg, &data);
	if (rc < 0)
		goto exit;
	if (!lc->state_saved) {
		lc->state = data;
		lc->state_saved = 1;
	}
	data &= ~(3 << lc->shift);
	if (setting == restore) {
		data |= lc->state & (3 << lc->shift);
		lc->state_saved = 0;
	} else if (setting == fast || setting == medium) {
		data |= (2 << lc->shift);
	} else if (setting == slow) {
		data |= (1 << lc->shift);
	}
	rc = xgs_cpld_write(led_xch, 0, lc->reg, data);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

static int sds_cpld_override_set_led(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	uint32_t data;
	uint32_t mask;
	int left_data[4] = { 2, 1, 1, 0 };
	int right_data[5] = { 8, 4, 12, 0, 12 };
	int lo_data[5] = { 1, 1, 1, 0, 1 };
	int *d;
	int set_link = 0;
	struct led_control *lc;

	if (pos == left) {
		lc = &port_lc[phy].l;
		mask = 0x3;
		d = left_data;
	} else {
		/* For 5113 ports we also have to set the link bits in the serial data stream */
		if (port_lc[phy].l.t == p5113)
			set_link = 1;
		lc = &port_lc[phy].r;
		mask = 0xc;
		d = right_data;
	}
	rc = led_get_xch();
	if (rc < 0)
		goto exit;
	rc = xgs_cpld_read(led_xch, 0, lc->reg, &data);
	if (rc < 0)
		goto exit;
	data &= ~(mask << lc->shift);
	data |= (d[setting] << lc->shift);
	if (set_link) {
		data &= ~(3 << lc->shift);
		data |= (lo_data[setting] << lc->shift);
	}
	rc = xgs_cpld_write(led_xch, 0, lc->reg, data);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

static int speed_gpio_set_led(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	int off = 0;
	struct xgs_plt_port port;
	struct led_control *lcl;

	/* only supports right LED */
	if (pos != right) {
		rc = -1;
		goto exit;
	}
	lcl = &port_lc[phy].l;

	if (setting == medium)
		setting = fast;

	if (setting == restore) {
		rc = xgs_spled_get_port(xsplh, phy, &port);
		if (rc < 0)
			goto exit;
		if (lcl->t == adm) {
			soc_port_st[port.mac_port].last_speed = 1;
			off = 3;
		} else {
			switch_spled_status[port.mac_port] = 0;
		}
		rc = xgs_spled_speed_set(xsplh, phy, off);
		if (rc < 0)
			goto exit;
	} else {
		if (lcl->t == adm && setting == 0)
			setting = 3;
		rc = xgs_spled_speed_set(xsplh, phy, setting & 3);
		if (rc < 0)
			goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int set_led(int phy, enum led_position pos, enum led_color setting)
{
	int rc = 0;
	struct led_control *lc;

	if (pos == left)
		lc = &port_lc[phy].l;
	else
		lc = &port_lc[phy].r;
	switch (lc->t) {
	case none:
		rc = 0;
		break;
	case p1543_45:
		rc = mvl1543_set_led_45(phy, pos, setting);
		break;
	case p1543_22:
		rc = mvl1543_set_led_22(phy, pos, setting);
		break;
	case p41Xc:
		rc = aqr41Xc_set_led(phy, pos, setting);
		break;
	case p5113:
		rc = mvl5113_set_led(phy, pos, setting);
		break;
	case s6193:
		rc = soho6193_set_led(phy, pos, setting);
		break;
	case spgpio:
		rc = speed_gpio_set_led(phy, pos, setting);
		break;
	case spcpld:
		rc = speed_cpld_set_led(phy, pos, setting);
		break;
	case bbcpldsds:
		rc = sds_cpld_override_set_led(phy, pos, setting);
		break;
	case adm:
		rc = adm_set_led(phy, pos, setting);
		break;
	case p3610:
		rc = mvl3610_set_led(phy, pos, setting);
		break;
	case sp3610:
		rc = mvl3610_set_speed_led(phy, pos, setting);
		break;
	case oussds:
		rc = 0;
		break;
	default:
		rc = -1;
	}
	return rc;
}

static int led_control_process_one(int phy, struct timespec now)
{
	int rc = 0;
	struct led_control *lc;
	enum led_color setting;

	setting = off;
	if (led_on)
		setting = fast;
	if (port_lc[phy].l.identify || port_lc[phy].r.identify) {
		if ((port_lc[phy].start.tv_sec + port_lc[phy].duration) < now.tv_sec) {
			port_lc[phy].l.identify = 0;
			port_lc[phy].r.identify = 0;
			port_lc[phy].l.updated = 1;
			port_lc[phy].r.updated = 1;
		} else if (led_change) {
			rc = set_led(phy, left, setting);
			if (rc < 0)
				goto exit;
			rc = set_led(phy, right, setting);
			if (rc < 0)
				goto exit;
		}
	}
	lc = &port_lc[phy].l;
	if (lc->updated && lc->disable && !lc->under_control && !lc->identify) {
		rc = set_led(phy, left, off);
		if (rc < 0)
			goto exit;
	}
	if (lc->updated && lc->under_control) {
		rc = set_led(phy, left, lc->control_setting);
		if (rc < 0)
			goto exit;
	}
	if (lc->updated && !lc->under_control && !lc->identify && !lc->disable) {
		rc = set_led(phy, left, restore);
		if (rc < 0)
			goto exit;
	}
	lc->updated = 0;
	lc = &port_lc[phy].r;
	if (lc->updated && lc->disable && !lc->under_control && !lc->identify) {
		rc = set_led(phy, right, off);
		if (rc < 0)
			goto exit;
	}
	if (lc->updated && lc->under_control) {
		rc = set_led(phy, right, lc->control_setting);
		if (rc < 0)
			goto exit;
	}
	if (lc->updated && !lc->under_control && !lc->identify && !lc->disable) {
		rc = set_led(phy, right, restore);
		if (rc < 0)
			goto exit;
	}
	lc->updated = 0;
exit:
	return rc;
}

static void led_control_processing(void)
{
	int rc = 0;
	int p;
	struct timespec now;
	int on;
	struct led_control *lc;

	clock_gettime(CLOCK_REALTIME, &now);
	on = now.tv_sec & 1;
	if (on != led_on) {
		led_on = on;
		led_change = 1;
	}
	for (p = 0; p < phy_count; p++) {
		lc = &port_lc[p].l;
		if (lc->t == bbcpldsds) {
			rc = led_control_process_one(p, now);
			if (rc < 0) {
				syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in led_control_process_one phy%d %s\n",
				       get_timestamp(), p, strerror(errno));
				if (no_daemonize_opt)
					fprintf(stderr, "%s Error in led_control_process_one phy%d %s\n",
						get_timestamp(), p, strerror(errno));
			}
		}
	}
	for (p = 0; p < phy_count; p++) {
		lc = &port_lc[p].l;
		if (lc->t == p1543_45 || lc->t == p1543_22 || lc->t == p41Xc ||
		    lc->t == p5113 || lc->t == s6193 || lc->t == oussds || lc->t == adm ||
			lc->t == p3610 || lc->t == sp3610) {
			rc = led_control_process_one(p, now);
			if (rc < 0) {
				syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in led_control_process_one phy%d %s\n",
				       get_timestamp(), p, strerror(errno));
				if (no_daemonize_opt)
					fprintf(stderr, "%s Error in led_control_process_one phy%d %s\n",
						get_timestamp(), p, strerror(errno));
			}
		}
	}
	if (led_phy_xmh) {
		if (led_phy_mdio_bus >= 8)
			xgs_mdio_set_mode(led_phy_xmh, 0);
		xgs_mdio_close(led_phy_xmh);
		led_phy_xmh = NULL;
		led_phy_mdio_bus = -1;
	}
	led_change = 0;
}

static int process_event(int present, int phy)
{
	int rc = 0;
	int *present_p;
	struct xgs_sff_select_handle *xssh = NULL;

	if (phy < 0)
		goto exit;
	rc = xgs_sff_get_present_p(sff_xsh, phy, &present_p);
	if (rc < 0)
		goto exit;
	if (present) {
		xgs_sff_event_next(sff_xsh, phy);
		xssh = xgs_sff_select(sff_xsh, phy);
		if (!xssh) {
			if (errno == EAGAIN) {
				*present_p = 0;
				rc = 1;
				goto exit;
			}
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_sff_select phy%d %s\n",
			       get_timestamp(), phy, strerror(errno));
			if (no_daemonize_opt)
				fprintf(stderr, "%s Error in xgs_sff_select phy%d %s\n",
					get_timestamp(), phy, strerror(errno));
			goto exit;
		}
	} else {
		*present_p = 0;
	}
exit:
	if (xssh)
		xgs_sff_select_close(xssh);
	return rc;
}

static void print_event(int present, int phy)
{
	int rc;
	struct xgs_sff_select_handle *xssh = NULL;
	int sff_db_type;
	const char *mes;
	uint8_t *cache;

	if (phy < 0)
		goto exit;
	if (present) {
		xssh = xgs_sff_select_open(sff_xsh, phy);
		if (!xssh) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_sff_open phy%d %s\n",
			       get_timestamp(), phy, strerror(errno));
			if (no_daemonize_opt)
				fprintf(stderr, "%s Error in xgs_sff_open phy%d %s\n",
					get_timestamp(), phy, strerror(errno));
			goto exit;
		}
		syslog(LOG_LOCAL6 | LOG_INFO, "%s SFF insertion to phy%d %s %s %s %s\n",
		       get_timestamp(), phy, labels[phy], xgs_sff_get_vendor_name(xssh),
		       xgs_sff_get_vendor_pn(xssh), xgs_sff_get_vendor_sn(xssh));
		if (no_daemonize_opt)
			fprintf(stderr, "%s SFF insertion to phy%d %s %s %s %s\n",
				get_timestamp(), phy, labels[phy], xgs_sff_get_vendor_name(xssh),
				xgs_sff_get_vendor_pn(xssh), xgs_sff_get_vendor_sn(xssh));
		rc = xgs_sff_db_type(xssh, &sff_db_type);
		if (!rc && (sff_db_type == XGS_SFF_DB_TYPE_SFP28 || sff_db_type == XGS_SFF_DB_TYPE_QSFP28)) {
			rc = xgs_sff_get_cache_p(sff_xsh, phy, &cache);
			if (!rc) {
				mes = xgs_sff_25g_defaults(phy, labels[phy], present, cache);
				if (mes)
					syslog(LOG_LOCAL5 | LOG_INFO, "%s %s\n", get_timestamp(), mes);
			}
		}
	} else {
		syslog(LOG_LOCAL6 | LOG_INFO, "%s SFF removal from phy%d %s\n",
		       get_timestamp(), phy, labels[phy]);
		if (no_daemonize_opt)
			fprintf(stderr, "%s SFF removal from phy%d %s\n",
				get_timestamp(), phy, labels[phy]);
	}
exit:
	if (xssh)
		xgs_sff_select_close(xssh);
}

static void process_sff_pins(int phy)
{
	int rc;
	struct xgs_sff_select_handle *xssh = NULL;

	if (phy < 0)
		goto exit;
	if (sff_pc[phy].tx_disable_set || sff_pc[phy].rate_select_0_set ||
	    sff_pc[phy].rate_select_1_set || sff_pc[phy].lp_mode_set ||
	    sff_pc[phy].i2c_rate_select_set) {
		xgs_sff_event_next(sff_xsh, phy);
		xssh = xgs_sff_select_open(sff_xsh, phy);
		if (!xssh) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_sff_select_open phy%d %s\n",
			       get_timestamp(), phy, strerror(errno));
			if (no_daemonize_opt)
				fprintf(stderr, "%s Error in xgs_sff_select_open phy%d %s\n",
					get_timestamp(), phy, strerror(errno));
			goto exit;
		}
		if (sff_pc[phy].i2c_rate_select_set) {
			sff_pc[phy].i2c_rate_select_set = 0;
			rc = sff_i2c_rs(xssh, sff_pc[phy].i2c_rate_select_val);
			if (rc < 0) {
				syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in sff_i2c_rs phy%d %s\n",
				       get_timestamp(), phy, strerror(errno));
				if (no_daemonize_opt)
					fprintf(stderr, "%s Error in sff_i2c_rs phy%d %s\n",
						get_timestamp(), phy, strerror(errno));
			}
		}
		if (sff_pc[phy].tx_disable_set) {
			sff_pc[phy].tx_disable_set = 0;
			if (sff_pc[phy].tx_disable_val)
				xgs_sff_tx_disable(xssh, 1);
			else
				xgs_sff_tx_disable(xssh, 0);
		}
		if (sff_pc[phy].rate_select_0_set) {
			sff_pc[phy].rate_select_0_set = 0;
			if (sff_pc[phy].rate_select_0_val)
				xgs_sff_rate_select_0(xssh, 1);
			else
				xgs_sff_rate_select_0(xssh, 0);
		}
		if (sff_pc[phy].rate_select_1_set) {
			sff_pc[phy].rate_select_1_set = 0;
			if (sff_pc[phy].rate_select_1_val)
				xgs_sff_rate_select_1(xssh, 1);
			else
				xgs_sff_rate_select_1(xssh, 0);
		}
		if (sff_pc[phy].lp_mode_set) {
			sff_pc[phy].lp_mode_set = 0;
			if (sff_pc[phy].lp_mode_val)
				xgs_sff_lp_mode(xssh, 1);
			else
				xgs_sff_lp_mode(xssh, 0);
		}
	}
exit:
	if (xssh)
		xgs_sff_select_close(xssh);
}

static void write_sff_eeprom_files(int phy)
{
	int rc = 0;
	int *present_p;
	uint8_t *cache_p;

	rc = xgs_sff_get_present_p(sff_xsh, phy, &present_p);
	if (rc < 0)
		goto exit;
	rc = xgs_sff_get_cache_p(sff_xsh, phy, &cache_p);
	if (rc < 0)
		goto exit;
	rc = xgs_sff_write_cache_file(phy, *present_p, cache_p);
	if (rc < 0)
		goto exit;
exit:
	return;
}

static void print_events(uint32_t events, uint32_t presence, int count, int *phys, uint32_t *ke)
{
	int rc;
	int i;

	*ke = 0;
	i = 0;
	while (i < count) {
		if ((1 << i) & events) {
			rc = process_event((1 << i) & presence, phys[i]);
			if (rc == 1) {
				*ke |= BIT(i);
				events &= ~BIT(i);
			}
		}
		process_sff_pins(phys[i]);
		i++;
	}
	xgs_sff_event_end(sff_xsh);
	i = 0;
	while (i < count) {
		if ((1 << i) & events) {
			print_event((1 << i) & presence, phys[i]);
			write_sff_eeprom_files(phys[i]);
		}
		i++;
	}
}

static int capture_labels(void)
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;
	int phy_count;
	int p;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_plt_open %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in xgs_plt_open %s\n",
			get_timestamp(), strerror(errno));
		rc = -1;
		goto exit;
	}
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy_count < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_plt_get_phy_count %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in xgs_plt_get_phy_count %s\n",
			get_timestamp(), strerror(errno));
		goto exit;
	}
	labels = calloc(phy_count, sizeof(const char *));
	if (!labels) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in calloc %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in calloc %s\n",
			get_timestamp(), strerror(errno));
		rc = -1;
		goto exit;
	}
	for (p = 0; p < phy_count; p++) {
		labels[p] = strdup(xgs_plt_find_label_from_phy(xph, p));
		if (!labels[p]) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_plt_find_label_from_phy %d %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error in xgs_plt_find_label_from_phy %d %s\n",
				get_timestamp(), p, strerror(errno));
			rc = -1;
			goto exit;
		}
	}
	rc = 0;
exit:
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

static int init_for_armada_soc_spled(void)
{
	int rc = 0;
	int p;
	int count;
	struct xgs_plt_handle *xph = NULL;
	struct xgs_plt_port port;
	const char *linkl = NULL;
	const char *me = NULL;
	char key[128];

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	phy_count = xgs_plt_get_phy_count(xph);
	if (!xsplh)
		xsplh = xgs_spled_open();
	if (!xsplh) {
		rc = -1;
		goto exit;
	}
	me = xgs_plt_get_me(xph);
	for (p = 0; p < phy_count; p++) {
		rc = xgs_spled_use(xsplh, p);
		if (rc < 0)
			goto exit;
		if (!rc)
			continue;
		rc = xgs_spled_get_port(xsplh, p, &port);
		if (rc < 0)
			goto exit;
		if (port.device)
			continue;
		soc_port_st[port.mac_port].phy = p;
		snprintf(key, sizeof(key), "%s.phy%d.bit.link", me, p);
		linkl = xgs_plt_get(xph, key);
		if (!linkl) {
			rc = -1;
			goto exit;
		}
		count = sscanf(linkl, "adm:%i",
			       &soc_port_st[port.mac_port].link_addr);
		if (count != 1) {
			rc = -1;
			goto exit;
		}
		soc_spled_bm |= (1 << port.mac_port);
		soc_port_st[port.mac_port].used = 1;
	}
	if (soc_spled_bm) {
		rc = load_armada_soc_off_led_init(0xf2100000);
		if (rc < 0)
			goto exit;
		rc = load_armada_soc_off_led_init(0xf4100000);
		if (rc < 0)
			goto exit;
	}
	rc = 0;
exit:
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

static int do_armada_soc_spled(void)
{
	int rc = 0;
	int p;
	int sp_val;
	uint16_t status_1g = 0;
	uint16_t status_10g = 0;
	uint16_t status_macmode = 0;
	struct xgs_plt_port port;

	if (!soc_spled_bm)
		goto exit;

	for (p = 0; p < phy_count; p++) {
		rc = xgs_spled_use(xsplh, p);
		if (rc < 0)
			goto exit;
		if (!rc)
			continue;
		rc = xgs_spled_get_port(xsplh, p, &port);
		if (rc < 0)
			goto exit;
		if (port.device)
			continue;
		if (!soc_port_st[port.mac_port].used)
			continue;
		rc = tx_csr_read2_by_paddr(soc_port_st[port.mac_port].link_addr, &status_1g);
		if (rc < 0)
			goto exit;
		rc = tx_csr_read2_by_paddr(soc_port_st[port.mac_port].link_addr + 0xfc, &status_10g);
		if (rc < 0)
			goto exit;
		rc = tx_csr_read2_by_paddr(soc_port_st[port.mac_port].link_addr + 0x10c, &status_macmode);
		if (rc < 0)
			goto exit;
		soc_port_st[port.mac_port].link = 0;
		soc_port_st[port.mac_port].speed = 0;
		if (((status_macmode >> 13) & 7) == 1) {
			if (status_10g & BIT(0)) {
				soc_port_st[port.mac_port].speed = 10000;
				soc_port_st[port.mac_port].link = 1;
			}
		}
		if (((status_macmode >> 13) & 7) == 0) {
			if (status_1g & BIT(0) && status_1g & BIT(13)) {
				soc_port_st[port.mac_port].speed = 1000;
				soc_port_st[port.mac_port].link = 1;
			}
		}
		if (soc_port_st[port.mac_port].speed != soc_port_st[port.mac_port].last_speed) {
			sp_val = 3;
			if (soc_port_st[port.mac_port].speed == 1000)
				sp_val = 1;
			if (soc_port_st[port.mac_port].speed == 10000)
				sp_val = 2;
			/* skip if the LED is being controlled externally */
			if (!port_lc[p].r.identify && !port_lc[p].r.under_control) {
				rc = xgs_spled_speed_set(xsplh, p, sp_val);
				if (rc < 0)
					goto exit;
			}
			/* skip if the LED is being controlled externally */
			if (!port_lc[p].l.identify && !port_lc[p].l.under_control) {
				rc = load_armada_soc_led_init(soc_port_st[port.mac_port].link_addr, port.mac_port);
				if (rc < 0)
					goto exit;
			}
			soc_port_st[port.mac_port].last_speed = soc_port_st[port.mac_port].speed;
		}
	}
exit:
	return rc;
}

static int init_for_switch_spled(void)
{
	int rc = 0;
	int p;
	int bus;
	int count;
	struct xgs_plt_handle *xph = NULL;
	const char *device1;
	const char *present;
	const char *mdio;
	struct xgs_plt_port port;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	phy_count = xgs_plt_get_phy_count(xph);
	device1 = xgs_plt_me_get(xph, "device1");
	if (!device1)
		goto exit;
	if (strcmp(device1, "88E6193X"))
		goto exit;
	present = xgs_plt_me_get(xph, "device1.present");
	if (!present)
		goto exit;
	if (strcmp(present, "1"))
		goto exit;
	mdio = xgs_plt_me_get(xph, "device1.mdio");
	if (!mdio) {
		rc = -1;
		goto exit;
	}
	count = sscanf(mdio, "mdio22:%i:%i", &bus, &switch_spled_addr);
	if (count != 2) {
		rc = -1;
		goto exit;
	}
	if (!xsplh)
		xsplh = xgs_spled_open();
	if (!xsplh) {
		rc = -1;
		goto exit;
	}
	for (p = 0; p < phy_count; p++) {
		rc = xgs_spled_use(xsplh, p);
		if (rc < 0)
			goto exit;
		if (!rc)
			continue;
		rc = xgs_spled_get_port(xsplh, p, &port);
		if (rc < 0)
			goto exit;
		if (port.device != 1)
			continue;
		if (port.mac_port < 0 || port.mac_port > 11) {
			rc = -1;
			goto exit;
		}
		switch_spled_bm |= (1 << port.mac_port);
	}
	if (switch_spled_bm) {
		switch_spled_xmh = xgs_mdio_open(bus);
		if (!switch_spled_xmh) {
			rc = -1;
			goto exit;
		}
	}
exit:
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

static int do_switch_spled(void)
{
	int rc = 0;
	int p;
	uint16_t status;
	struct xgs_plt_port port;

	if (!switch_spled_bm)
		goto exit;

	for (p = 0; p < phy_count; p++) {
		rc = xgs_spled_use(xsplh, p);
		if (rc < 0)
			goto exit;
		if (!rc)
			continue;
		rc = xgs_spled_get_port(xsplh, p, &port);
		if (rc < 0)
			goto exit;
		if (port.device != 1)
			continue;
		/* skip if the LED is being controlled externally */
		if (port_lc[p].l.identify || port_lc[p].l.under_control)
			continue;
		rc = xgs_mdio_read_switch(switch_spled_xmh, switch_spled_addr,
					  port.mac_port, 0, &status);
		if (rc < 0)
			goto exit;
		status &= SP_STATUS_MASK;
		if (switch_spled_status[port.mac_port] != status) {
			switch_spled_status[port.mac_port] = status;
			/* no link */
			if (!(status & BIT(11))) {
				rc = xgs_spled_speed_set(xsplh, p, 0);
				if (rc < 0)
					goto exit;
				continue;
			}
			/* unsupported speed */
			if (status & BIT(13)) {
				rc = xgs_spled_speed_set(xsplh, p, 0);
				if (rc < 0)
					goto exit;
				continue;
			}
			rc = xgs_spled_speed_set(xsplh, p, (status >> 8) & 3);
			if (rc < 0)
				goto exit;
		}
	}
exit:
	return rc;
}

static int do_3610_spled(void)
{
	int rc = 0;
	int p;
	int speed = 0;

	if (!sp3610_spled_bl)
		goto exit;

	for (p = 0; p < phy_count; p++) {
		/* skip if not a sp3610 LED */
		if (port_lc[p].r.t != sp3610)
			continue;
		/* skip if the LED is being controlled externally */
		if (port_lc[p].r.identify || port_lc[p].r.under_control)
			continue;
		rc = mvl3610_get_phy_speed(p, &speed);
		if (rc < 0)
			goto exit;
		if ((port_lc[p].r.state & 0xffff) == (speed & 0xffff))
			continue;
		port_lc[p].r.state = speed & 0xffff;
		if (rc < 0)
			goto exit;
		rc = mvl3610_set_speed_from_phy(p, speed);
	}
	rc = 0;
exit:
	return rc;
}

static int init_for_1us_led_bus(struct xgs_led_state *xgs_leds)
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	rc = xgs_led_bus_init(xph, xgs_leds, 0);
exit:
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

static int init_sff_export(void)
{
	int rc = 0;
	int phy_count;
	int p;
	int present = 0;
	uint8_t cache[XGS_SFF_EEPROM_CACHE_SIZE];
	struct xgs_plt_handle *xph = NULL;
	char key[128];
	const char *me;
	const char *sff;

	rc = system("mkdir -p /tmp/sff");
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in system to create /tmp/sff directory %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in system to create /tmp/sff directory %s\n",
			get_timestamp(), strerror(errno));
		goto exit;
	}
	memset(cache, 0, sizeof(cache));

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	me = xgs_plt_get_me(xph);
	phy_count = xgs_plt_get_phy_count(xph);
	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.sff", me, p);
		sff = xgs_plt_get(xph, key);
		if (sff) {
			rc = xgs_sff_write_cache_file(p, present, cache);
			if (rc < 0) {
				syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_sff_write_cache_file phy%d %s\n",
				       get_timestamp(), p, strerror(errno));
				fprintf(stderr, "%s Error in xgs_sff_write_cache_file phy%d %s\n",
					get_timestamp(), p, strerror(errno));
				goto exit;
			}
		}
	}
exit:
		if (xph)
			xgs_plt_close(xph);
	return rc;
}

static int init_40G_sds_override(void)
{
	int rc = 0;
	int phy_count;
	int p;
	int count;
	int e1;
	int e2;
	int e3;
	int e4;
	int reg;
	int bit;
	int fg;
	uint32_t data;
	struct xgs_plt_handle *xph = NULL;
	struct xgs_cpld_handle *xch = NULL;
	struct xgs_sff_select_handle *xssh;
	char key[128];
	const char *me;
	const char *type;
	const char *eth;
	const char *sdso;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	me = xgs_plt_get_me(xph);
	phy_count = xgs_plt_get_phy_count(xph);
	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.type", me, p);
		type = xgs_plt_get(xph, key);
		if (!type) {
			rc = -1;
			goto exit;
		}
		if (strncmp(type, "QSFP", 4))
			continue;
		xssh = xgs_sff_select_open(sff_xsh, p);
		if (!xssh) {
			rc = -1;
			goto exit;
		}
		xgs_sff_lp_mode(xssh, 0);
		xgs_sff_select_close(xssh);
		snprintf(key, sizeof(key), "%s.phy%d.eth", me, p);
		eth = xgs_plt_get(xph, key);
		if (!eth) {
			rc = -1;
			goto exit;
		}
		fg = 0;
		count = sscanf(eth, "%i:%i:%i:%i", &e1, &e2, &e3, &e4);
		if (count == 2)
			fg = 1;
		if (count == 4)
			fg = 2;
		snprintf(key, sizeof(key), "%s.phy%d.sds40go", me, p);
		sdso = xgs_plt_get(xph, key);
		if (!sdso)
			continue;
		count = sscanf(sdso, "cpld:%i:%i", &reg, &bit);
		if (count != 2)
			continue;
		if (!xch) {
			xch = xgs_cpld_open();
			if (!xch) {
				rc = -1;
				goto exit;
			}
		}
		rc = xgs_cpld_read(xch, 0, reg, &data);
		if (rc < 0)
			goto exit;
		data &= ~(3 << bit);
		data |= fg << bit;
		rc = xgs_cpld_write(xch, 0, reg, data);
		if (rc < 0)
			goto exit;
	}
exit:
	if (xph)
		xgs_plt_close(xph);
	if (xch)
		xgs_cpld_close(xch);
	return rc;
}

static int write_redriver(int phy, int index, int lane)
{
	int rc = 0;
	int i;
	uint8_t value;
	struct xgs_i2c_handle *xih = NULL;
	struct redriver_tuning_file *rtf;
	struct redriver_phymod_tuning *rpt;

	if (!rdpc[phy].used)
		goto exit;
	rtf = &rtf_a;
	if (rdpc[phy].ab)
		rtf = &rtf_b;
	if (!rtf->re[index].used)
		goto exit;
	rpt = &rtf->re[index].a;
	if (rdpc[phy].ab)
		rpt = &rtf->re[index].b;
	xih = xgs_i2c_open(rdpc[phy].bus);
	if (!xih) {
		fprintf(stderr, "Error with xgs_i2c_open(%d)\n", rdpc[phy].bus);
		rc = -1;
		goto exit;
	}
	for (i = 0; i < rdpc[phy].count; i++) {
		if (lane & BIT(i)) {
			value = rpt->p[rdpc[phy].sdo + i].tv;
			rc = xgs_i2c_write(xih, rdpc[phy].addr, rdpc[phy].treg[i], value);
			if (rc < 0) {
				fprintf(stderr, "Error with xgs_i2c_write %d 0x%2.2x %d %d\n",
					rdpc[phy].bus, rdpc[phy].addr, rdpc[phy].treg[i], value);
				goto exit;
			}
			value = rpt->p[rdpc[phy].sdo + i].rv;
			rc = xgs_i2c_write(xih, rdpc[phy].addr, rdpc[phy].rreg[i], value);
			if (rc < 0) {
				fprintf(stderr, "Error with xgs_i2c_write %d 0x%2.2x %d %d\n",
					rdpc[phy].bus, rdpc[phy].addr, rdpc[phy].rreg[i], value);
				goto exit;
			}
		}
	}
	rc = 0;
exit:
	if (xih)
		xgs_i2c_close(xih);
	return rc;
}

void redriver_control_processing(void)
{
	int rc;
	int phy;

	for (phy = 0; phy < MAX_STATIC_PHY; phy++) {
		if (!rdpc[phy].used)
			continue;
		if (!rdpc[phy].trigger)
			continue;
		rc = write_redriver(phy, rdpc[phy].trigger_index, rdpc[phy].trigger_lane);
		if (rc < 0)
			continue;
		rdpc[phy].current_index = rdpc[phy].trigger_index;
		rdpc[phy].current_lane = rdpc[phy].trigger_lane;
		rdpc[phy].trigger = 0;
	}
}

static int decode_redriver(int phy, const char *line, int transmit, int ab, int *index)
{
	int rc = 0;
	int i;
	int count;
	int bus;
	int addr;
	int reg[4];

	count = sscanf(line, "i2c1:%i:%i:%i,%i,%i,%i", &bus, &addr, &reg[0], &reg[1], &reg[2], &reg[3]);
	if (count != 3 && count != 6) {
		fprintf(stderr, "Error decoding redriver line %s\n", line);
		rc = -1;
		goto exit;
	}
	count = count - 2;
	rdpc[phy].used = 1;
	rdpc[phy].ab = ab;
	rdpc[phy].count = count;
	rdpc[phy].bus = bus;
	rdpc[phy].addr = addr;
	rdpc[phy].sdo = *index;
	for (i = 0; i < count; i++) {
		if (transmit)
			rdpc[phy].treg[i] = reg[i];
		else
			rdpc[phy].rreg[i] = reg[i];
	}
	if (!transmit)
		(*index) += count;
	rc = 0;
exit:
	return rc;
}

static int init_10908_redrivers_slot(struct xgs_plt_handle *xph, int slot_name)
{
	int rc = 0;
	int file_found;
	char key[128];
	const char *me;
	const char *mod;
	const char *rd;
	int phy_count;
	int p;
	int rti = 0;
	int ab = 0;
	int lane;
	struct redriver_tuning_file *rtf;

	rtf = &rtf_a;
	if (slot_name == 'B') {
		ab = 1;
		rtf = &rtf_b;
	}
	me = xgs_plt_get_me(xph);
	phy_count = xgs_plt_get_phy_count(xph);
	rc = find_and_load_redriver_tuning_file(xph, slot_name, rtf, &file_found);
	if (rc < 0)
		goto exit;
	if (!file_found)
		goto exit;
	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.mod", me, p);
		mod = xgs_plt_get(xph, key);
		if (!mod)
			continue;
		if (mod[0] != slot_name)
			continue;
		snprintf(key, sizeof(key), "%s.phy%d.redriver10908T", me, p);
		rd = xgs_plt_get(xph, key);
		if (rd) {
			rc = decode_redriver(p, rd, 1, ab, &rti);
			if (rc < 0)
				goto exit;
		}
		snprintf(key, sizeof(key), "%s.phy%d.redriver10908R", me, p);
		rd = xgs_plt_get(xph, key);
		if (rd) {
			rc = decode_redriver(p, rd, 0, ab, &rti);
			if (rc < 0)
				goto exit;
		}
		lane = 1;
		if (rdpc[p].count == 4)
			lane = 0xf;
		rc = write_redriver(p, 0, lane);
		if (rc < 0)
			goto exit;
	}
exit:
	return rc;
}

static int init_10908_redrivers(void)
{
	int rc = 0;
	int s;
	struct xgs_plt_handle *xph = NULL;
	char key[128];
	const char *me;
	const char *mod_present;
	const char slot_name[2] = { 'A', 'B' };

	memset(rdpc, 0, sizeof(rdpc));
	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	me = xgs_plt_get_me(xph);
	for (s = 0; s < 2; s++) {
		snprintf(key, sizeof(key), "%s.slot%c.present", me, slot_name[s]);
		mod_present = xgs_plt_get(xph, key);
		if (!mod_present)
			continue;
		if (mod_present[0] != '1')
			continue;
		rc = init_10908_redrivers_slot(xph, slot_name[s]);
		if (rc < 0)
			goto exit;
	}
	rc = 0;
exit:
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

static int enable_sds_decode(void)
{
	int rc = 0;
	int count;
	int reg;
	int bit;
	uint32_t data;
	struct xgs_plt_handle *xph = NULL;
	struct xgs_cpld_handle *xch = NULL;
	char key[128];
	const char *me;
	const char *sdsd;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.sdsenable", me);
	sdsd = xgs_plt_get(xph, key);
	if (!sdsd)
		goto exit;
	count = sscanf(sdsd, "cpld:%i:%i", &reg, &bit);
	if (count != 2) {
		fprintf(stderr, "Error decoding sdsenable line %s\n", sdsd);
		rc = -1;
		goto exit;
	}
	xch = xgs_cpld_open();
	if (!xch) {
		rc = -1;
		goto exit;
	}
	rc = xgs_cpld_read(xch, 0, reg, &data);
	if (rc < 0)
		goto exit;
	data &= ~(1 << bit);
	rc = xgs_cpld_write(xch, 0, reg, data);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	if (xch)
		xgs_cpld_close(xch);
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

static int init_5113_leds(void)
{
	int rc = 0;
	int count;
	int phy_count;
	int p;
	int i;
	int bus;
	int addr;
	int port;
	uint16_t data;
	struct xgs_plt_handle *xph = NULL;
	struct xgs_mdio_handle *xmh = NULL;
	char key[128];
	const char *me;
	const char *mvl;
	uint16_t gc = 0xf437;
	uint16_t lc = 0xf438;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	me = xgs_plt_get_me(xph);
	phy_count = xgs_plt_get_phy_count(xph);
	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.MVL5113", me, p);
		mvl = xgs_plt_get(xph, key);
		if (!mvl)
			continue;
		count = sscanf(mvl, "mdio45:%i:%i:%i", &bus, &addr, &port);
		if (count != 3) {
			fprintf(stderr, "Error decoding %s=%s line\n", key, mvl);
			rc = -1;
			goto exit;
		}
		if (port)
			continue;
		xmh = xgs_mdio_open(bus);
		/* Set the blink rate */
		rc = xgs_mdio_read45(xmh, addr, 0x1f, 0xf435, &data);
		if (rc < 0)
			goto exit;
		data &= ~((7 << 4) | (7 << 8));
		data |= (2 << 4) | (2 << 8);
		rc = xgs_mdio_write45(xmh, addr, 0x1f, 0xf435, data);
		if (rc < 0)
			goto exit;
		for (i = 0; i < 8; i += 2) {
			rc = xgs_mdio_write45(xmh, addr, 0x1f, gc + i, 0x8000);
			if (rc < 0)
				goto exit;
			rc = xgs_mdio_write45(xmh, addr, 0x1f, lc + i, 0x0164);
			if (rc < 0)
				goto exit;
		}
		xgs_mdio_close(xmh);
		xmh = NULL;
	}
	rc = 0;
exit:
	if (xmh)
		xgs_mdio_close(xmh);
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

static int init_6193_temp_sensors(void)
{
	int rc = 0;
	int count;
	int phy_count;
	int p;
	int bus;
	int last_bus = -1;
	int addr;
	int eth;
	struct xgs_plt_port port;
	uint16_t value;
	struct xgs_plt_handle *xph = NULL;
	struct xgs_mdio_handle *xmh = NULL;
	char key[128];
	const char *me;
	const char *mvl;
	const char *dbeth;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	me = xgs_plt_get_me(xph);
	phy_count = xgs_plt_get_phy_count(xph);
	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.phy", me, p);
		mvl = xgs_plt_get(xph, key);
		if (!mvl)
			continue;
		if (strcmp(mvl, "MVL6193"))
			continue;
		snprintf(key, sizeof(key), "%s.phy%d.eth", me, p);
		dbeth = xgs_plt_get(xph, key);
		if (!dbeth) {
			rc = -1;
			goto exit;
		}
		eth = strtol(dbeth, NULL, 0);
		snprintf(key, sizeof(key), "%s.eth%d.port", me, eth);
		rc = xgs_plt_get_port(xph, key, &port);
		if (rc < 0)
			goto exit;
		snprintf(key, sizeof(key), "%s.device%d.mdio", me, port.device);
		mvl = xgs_plt_get(xph, key);
		if (!mvl) {
			rc = -1;
			goto exit;
		}
		count = sscanf(mvl, "mdio22:%i:%i", &bus, &addr);
		if (count != 2) {
			fprintf(stderr, "Error decoding %s=%s line\n", key, mvl);
			rc = -1;
			goto exit;
		}
		if (last_bus != bus) {
			if (xmh)
				xgs_mdio_close(xmh);
			xmh = xgs_mdio_open(bus);
			last_bus = bus;
		}
		if (!xmh) {
			rc = -1;
			goto exit;
		}
		rc = xgs_mdio_read_switch_phy(xmh, addr, port.mac_port, 6, 27, &value);
		if (rc < 0)
			goto exit;
		value &= ~(3 << 14);
		rc = xgs_mdio_write_switch_phy(xmh, addr, port.mac_port, 6, 27, value);
		if (rc < 0)
			goto exit;
	}
	rc = 0;
exit:
	if (xmh)
		xgs_mdio_close(xmh);
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

static int mark_sff_i2c_pins(void)
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;
	int phy_count;
	int p;
	char key[128];
	const char *pin;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_plt_open %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in xgs_plt_open %s\n",
			get_timestamp(), strerror(errno));
		rc = -1;
		goto exit;
	}
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy_count < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_plt_get_phy_count %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in xgs_plt_get_phy_count %s\n",
			get_timestamp(), strerror(errno));
		rc = -1;
		goto exit;
	}
	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "phy%d..pin.i2c_rate_select", p);
		pin = xgs_plt_me_get(xph, key);
		if (pin && pin[0] == '1')
			sff_pc[p].i2c_pin_support = 1;
	}
	rc = 0;
exit:
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	int rd;
	uint32_t old_events[3];
	uint32_t old_presence[3];
	uint32_t events = 0;
	uint32_t presence = 0;
	uint32_t initial_events;
	uint32_t keep_events;
	int first_events = 1;
	int count = 0;
	int *phys;
	int i;
	const char *program;
	struct xgs_sff_event_handle *xseh = NULL;
	struct xgs_led_state xgs_leds;
	int c;
	int longindex;
	struct option options[] = {
		{ "help",          0, NULL, 'h' },
		{ "no_daemonize",  0, NULL, 'd' },
	};

	program = argv[0];
	while ((c = getopt_long(argc, argv, "dh", options, &longindex)) != -1) {
		switch (c) {
		case 'd':
			no_daemonize_opt = 1;
			break;
		case 'h':
			usage(program);
			exit(EXIT_SUCCESS);
		default:
			usage(program);
			exit(EXIT_FAILURE);
		}
	}

	syslog(LOG_LOCAL6 | LOG_INFO, "%s %s starting\n",
	       get_timestamp(), program);

	/* turn ourselves into a daemon with no terminal or files */
	if (!no_daemonize_opt) {
		rc = daemon(0, 0);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in daemon %s\n",
			       get_timestamp(), strerror(errno));
			fprintf(stderr, "%s Error in daemon %s\n",
				get_timestamp(), strerror(errno));
			exit(EXIT_FAILURE);
		}
	}

	rc = xgs_mdio_wait_for_switch_bus_ready(0);
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_mdio_wait_for_switch_bus_ready %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in xgs_mdio_wait_for_switch_bus_ready %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	/* catch signals so we can always unlock semephores */
	signal(SIGINT, sigint_handler);
	signal(SIGTERM, sigint_handler);
	rc = capture_labels();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in capture_labels %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in capture_labels %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	rc = mark_sff_i2c_pins();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in mark_sff_i2c_pins %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in mark_sff_i2c_pins %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	rc = init_10908_redrivers();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in init_10908_redrivers %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in init_10908_redrivers %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	rc = init_5113_leds();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in init_5113_leds %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in init_5113_leds %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	rc = init_6193_temp_sensors();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in init_6193_temp_sensors %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in init_6193_temp_sensors %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	rc = init_sff_export();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in init_sff_export %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in init_sff_export %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	rc = enable_sds_decode();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in enable_sds_decode %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in enable_sds_decode %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	rc = init_for_switch_spled();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in speed LED init %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in speed LED init %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	rc = init_for_1us_led_bus(&xgs_leds);
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in 1US LED BUS init %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in 1US LED BUS init %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	rc = init_for_armada_soc_spled();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in SoC speed LED init %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in SoC speed LED init %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	rc = init_for_led_commands();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in init_for_led_commands %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in init_for_led_commands %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	xseh = xgs_sff_start_event_monitoring();
	if (!xseh) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_sff_start_event_monitoring %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in xgs_sff_start_event_monitoring %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	sff_xsh = xgs_sff_open();
	if (!sff_xsh) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_sff_open %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in xgs_sff_open %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}
	rc = init_40G_sds_override();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in init_40G_sds_override %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in init_40G_sds_override %s\n",
			get_timestamp(), strerror(errno));
		exit(EXIT_FAILURE);
	}

	old_events[0] = 0;
	old_events[1] = 0;
	old_events[2] = 0;
	old_presence[0] = 0;
	old_presence[1] = 0;
	old_presence[2] = 0;
	/* start the processing loop. */
	while (notdone) {
		for (rd = 0; rd < 3; rd++) {
			rc = xgs_sff_read_events(xseh, rd, &events, &presence, &count, &phys);
			if (rc < 0) {
				syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_sff_read_events %s\n",
				       get_timestamp(), strerror(errno));
				if (no_daemonize_opt)
					fprintf(stderr, "%s Error in xgs_sff_read_events %s\n",
						get_timestamp(), strerror(errno));
			} else {
				if (first_events) {
					initial_events = 0xffffffff;
					for (i = 31; i >= count; i--)
						initial_events &= ~BIT(i);
				}
				events |= initial_events;
				initial_events = 0;
				/* delay the printing of the event to allow I2C to come up. */
				print_events(old_events[rd], old_presence[rd], count, phys, &keep_events);
				old_events[rd] = events | keep_events;
				old_presence[rd] = presence;
			}
		}
		first_events = 0;
		rc = do_switch_spled();
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in speed LED events %s\n",
			       get_timestamp(), strerror(errno));
			if (no_daemonize_opt)
				fprintf(stderr, "%s Error in speed LED events %s\n",
					get_timestamp(), strerror(errno));
		}
		rc = do_3610_spled();
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in 3610 speed LED events %s\n",
			       get_timestamp(), strerror(errno));
			if (no_daemonize_opt)
				fprintf(stderr, "%s Error in 3610 speed LED events %s\n",
					get_timestamp(), strerror(errno));
		}
		rc = do_armada_soc_spled();
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in SoC speed LED events %s\n",
			       get_timestamp(), strerror(errno));
			if (no_daemonize_opt)
				fprintf(stderr, "%s Error in speed SoC LED events %s\n",
					get_timestamp(), strerror(errno));
		}
		rc = xgs_led_bus_poll(&xgs_leds);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in 1US LED BUS events %s\n",
			       get_timestamp(), strerror(errno));
			if (no_daemonize_opt)
				fprintf(stderr, "%s Error in 1US LED BUS events %s\n",
					get_timestamp(), strerror(errno));
		}
		rc = mq_receive(led_event_mq, led_event_buffer, XGS_LED_MSG_BUFFER_SIZE, NULL);
		if (rc < 0 && errno != EAGAIN) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with mq_receive %s\n",
			       get_timestamp(), strerror(errno));
			if (no_daemonize_opt)
				fprintf(stderr, "%s Error with mq_receive %s\n",
					get_timestamp(), strerror(errno));
		} else if (rc >= 0) {
			rc = do_led_command();
			if (rc < 0) {
				syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with do_led_command %s\n",
				       get_timestamp(), strerror(errno));
				if (no_daemonize_opt)
					fprintf(stderr, "%s Error with do_led_command %s\n",
						get_timestamp(), strerror(errno));
			}
		}
		led_control_processing();
		redriver_control_processing();
		xgs_usleep(200000);
	}

	xgs_sff_stop_event_monitoring(xseh);
	xgs_led_bus_deinit(&xgs_leds);
	deinit_for_led_commands();
	xgs_sff_close(sff_xsh);
	syslog(LOG_LOCAL6 | LOG_INFO, "%s %s terminating\n",
	       get_timestamp(), program);

	exit(EXIT_SUCCESS);
}
