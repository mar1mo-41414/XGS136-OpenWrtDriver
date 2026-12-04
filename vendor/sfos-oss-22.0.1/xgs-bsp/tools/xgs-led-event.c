/*
 * Copyright 2020 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <errno.h>
#include <memory.h>
#include <net/if.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <linux/rtnetlink.h>
#include <sys/types.h>
#include <unistd.h>
#include <poll.h>
#include <syslog.h>
#include <time.h>
#include <signal.h>
#include <getopt.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <gpiod.h>
#include <libgen.h>

#include "xgs_platform.h"
#include "xgs_iop_ec.h"
#include "xgs_nct_gpio.h"

#ifndef BIT
#define BIT(x) (1 << (x))
#endif

#define DISK_STATUS_FILE "/sys/block/sda/stat"

static uint64_t disk_blocks;
static int disk_led_status;
static int notdone = 1;
static int no_daemonize_opt;
struct xgs_iop_handle *xih;
struct xgs_nct_handle *xnh;
#define MAX_STATIC_PHY (128)

enum led_type {
	none = 0,
	iopec,   /* Topaz C/D EC register */
	ngpio,   /* Topaz A/B NCT GPIO pin */
	gpio,    /* Topaz A/B CPU GPIO pin */
};

struct led_control {
	enum led_type t;
	int inuse;
	char *carrier_file_name;
	char *speed_file_name;
	char *label;
	int reg;
	int dev;
	int pin;
	char *mac;
};

static struct led_control lc[MAX_STATIC_PHY];
static struct led_control hdd_lc;

static char *get_timestamp(void)
{
	static char ts[30];
	struct timespec tp;

	clock_gettime(CLOCK_MONOTONIC, &tp);
	snprintf(ts, sizeof(ts), "%d.%9.9d ", (int)tp.tv_sec, (int)tp.tv_nsec);

	return ts;
}

static char *get_timestamp_df(void)
{
	time_t t;
	struct tm tm;
	static char ts[40];

	time(&t);
	tm = *gmtime(&t);
	snprintf(ts, sizeof(ts), "[%4.4d-%2.2d-%2.2dT%2.2d:%2.2d:%2.2dZ]",
		 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
	return ts;
}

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
	printf("Usage: %s register [value]\n"
	       "\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int update_disk_status(void)
{
	int rc = 0;
	int fd = -1;
	ssize_t len;
	char buf[256];
	uint64_t d1;
	uint64_t d2;
	uint64_t d3;
	uint64_t d4;
	uint64_t d5;
	uint64_t d6;
	uint64_t read_blocks;
	uint64_t write_blocks;

	memset(buf, 0, sizeof(buf));
	fd = open(DISK_STATUS_FILE, O_RDONLY);
	if (fd < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error open status file %s failed %s\n",
		       get_timestamp(), DISK_STATUS_FILE, strerror(errno));
		fprintf(stderr, "%s Error open status file %s failed %s\n",
			get_timestamp(), DISK_STATUS_FILE, strerror(errno));
		rc = -1;
		goto exit;
	}
	len = read(fd, buf, sizeof(buf));
	if (len < 1) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error read status file %s failed %s\n",
		       get_timestamp(), DISK_STATUS_FILE, strerror(errno));
		fprintf(stderr, "%s Error read status file %s failed %s\n",
			get_timestamp(), DISK_STATUS_FILE, strerror(errno));
		rc = -1;
		goto exit;
	}
	sscanf(buf, "%lu %lu %lu %lu %lu %lu %lu %lu",
	       &d1, &d2, &read_blocks, &d3, &d4, &d5, &write_blocks, &d6);
	disk_blocks = read_blocks + write_blocks;
	rc = 0;
exit:
	if (fd > -1)
		close(fd);
	return rc;
}

struct rtattr *parse_rta(int ifla_type, struct rtattr *rta, int len)
{
	while (RTA_OK(rta, len)) {
		if (rta->rta_type <= IFLA_MAX) {
			if (rta->rta_type == ifla_type)
				return rta;
		}
		rta = RTA_NEXT(rta, len);
	}
	return NULL;
}

#define MP 256
static int find_renamed_status_file(char **name)
{
	int rc = 0;
	char *work_name = NULL;
	char *file_name = NULL;
	char *dev_path_name = NULL;
	char *path_name = NULL;
	DIR *d = NULL;
	struct dirent *de;
	char newfilename[MP];

	work_name = strdup(*name);
	if (!work_name) {
		rc = -1;
		goto exit;
	}
	file_name = strdup(basename(work_name));
	if (!file_name) {
		rc = -1;
		goto exit;
	}
	free(work_name);
	work_name = strdup(*name);
	if (!work_name) {
		rc = -1;
		goto exit;
	}
	dev_path_name = strdup(dirname(work_name));
	if (!dev_path_name) {
		rc = -1;
		goto exit;
	}
	path_name = strdup(dirname(dev_path_name));
	if (!path_name) {
		rc = -1;
		goto exit;
	}
	d = opendir(path_name);
	if (!d) {
		rc = -1;
		goto exit;
	}
	de = readdir(d);
	while (de) {
		if (de->d_name[0] != '.') {
			rc = snprintf(newfilename, sizeof(newfilename), "%s/%s/%s", path_name, de->d_name, file_name);
			if (rc >= MP) {
				rc = -1;
				goto exit;
			}
			free(*name);
			*name = strdup(newfilename);
			if (!*name) {
				rc = -1;
				goto exit;
			}
			rc = 0;
			goto exit;
		}
		de = readdir(d);
	}
	rc = -1;
exit:
	if (d)
		closedir(d);
	if (work_name)
		free(work_name);
	if (file_name)
		free(file_name);
	if (dev_path_name)
		free(dev_path_name);
	if (path_name)
		free(path_name);
	return rc;
}

static int read_status_file(char **name, int *value)
{
	int rc = 0;
	int fd = -1;
	ssize_t len;
	char buf[80];

	memset(buf, 0, sizeof(buf));
	fd = open(*name, O_RDONLY);
	if (fd < 0) {
		rc = find_renamed_status_file(name);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error find_renamed_status_file %s failed %s\n",
			       get_timestamp(), *name, strerror(errno));
			fprintf(stderr, "%s Error find_renamed_status_file %s failed %s\n",
				get_timestamp(), *name, strerror(errno));
			goto exit;
		}
	fd = open(*name, O_RDONLY);
	}
	if (fd < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error read status file %s failed %s\n",
		       get_timestamp(), *name, strerror(errno));
		fprintf(stderr, "%s Error read status file %s failed %s\n",
			get_timestamp(), *name, strerror(errno));
		rc = -1;
		goto exit;
	}
	len = read(fd, buf, sizeof(buf));
	if (len < 1) {
		if (errno != EINVAL) {
			rc = -1;
			goto exit;
		}
		strcpy(buf, "0");
	}
	*value = atoi(buf);
exit:
	if (fd > -1)
		close(fd);
	return rc;
}

static int read_status_files(int phy, int *carrier, int *speed)
{
	int rc = 0;

	rc = read_status_file(&lc[phy].carrier_file_name, carrier);
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error PHY%d read status file %s failed %s\n",
		       get_timestamp(), phy, lc[phy].carrier_file_name, strerror(errno));
		fprintf(stderr, "%s Error PHY%d read status file %s failed %s\n",
			get_timestamp(), phy, lc[phy].carrier_file_name, strerror(errno));
		goto exit;
	}
	if (carrier) {
		rc = read_status_file(&lc[phy].speed_file_name, speed);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error PHY%d read status file %s failed %s\n",
			       get_timestamp(), phy, lc[phy].speed_file_name, strerror(errno));
			fprintf(stderr, "%s Error PHY%d read status file %s failed %s\n",
				get_timestamp(), phy, lc[phy].speed_file_name, strerror(errno));
			goto exit;
		}
	}
	rc = 0;
exit:
	return rc;
}

static void update_wifi_led_gpio(int dev, int pin, int value)
{
	struct gpiod_chip *chip = NULL;
	struct gpiod_line *line = NULL;

	chip = gpiod_chip_open_by_number(dev);
	if (!chip)
		goto exit;
	line = gpiod_chip_get_line(chip, pin);
	if (!line)
		goto exit;
	gpiod_line_request_output(line, "wifi_led", value);
exit:
	if (line)
		gpiod_line_release(line);
	if (chip)
		gpiod_chip_close(chip);
}

static void handle_status_led_update_iopec(int phy)
{
	int rc = 0;
	int carrier;
	int speed;

	rc = read_status_files(phy, &carrier, &speed);
	if (rc < 0)
		goto exit;
	if (!carrier) {
		rc = xgs_iop_ec_write(xih, lc[phy].reg, 0);
	} else {
		if (speed < 1000)
			rc = xgs_iop_ec_write(xih, lc[phy].reg, 0);
		else if (speed == 1000)
			rc = xgs_iop_ec_write(xih, lc[phy].reg, 1);
		else if (speed == 2500)
			rc = xgs_iop_ec_write(xih, lc[phy].reg, 3);
		else
			rc = xgs_iop_ec_write(xih, lc[phy].reg, 0);
	}
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error PHY%d xgs_iop_ec_write failed %s\n",
		       get_timestamp(), phy, strerror(errno));
		fprintf(stderr, "%s Error PHY%d xgs_iop_ec_write failed %s\n",
			get_timestamp(), phy, strerror(errno));
	}
exit:
	return;
}

static void handle_status_led_update_ngpio(int phy)
{
	int rc;
	int carrier;
	int speed;
	int value;

	rc = read_status_files(phy, &carrier, &speed);
	if (rc < 0)
		goto exit;
	value = 0;
	if (speed == 2500)
		value = 1;

	xgs_nct_pin_set(xnh, lc[phy].pin, value);
exit:
	return;
}

static void handle_status_led_update_from_label(char *label)
{
	int p;

	for (p = 0; p < MAX_STATIC_PHY; p++) {
		if (!lc[p].inuse)
			continue;
		if (strcmp(label + 4, lc[p].label))
			continue;
		if (lc[p].t == iopec)
			handle_status_led_update_iopec(p);
		if (lc[p].t == ngpio)
			handle_status_led_update_ngpio(p);
		goto exit;
	}
exit:
	return;
}

static void handle_status_led_update_from_mac(unsigned char *mac_addr)
{
	int p;
	char mac_addr_s[18];

	snprintf(mac_addr_s, sizeof(mac_addr_s), "%2.2x:%2.2x:%2.2x:%2.2x:%2.2x:%2.2x",
		 mac_addr[0], mac_addr[1], mac_addr[2], mac_addr[3], mac_addr[4], mac_addr[5]);
	for (p = 0; p < MAX_STATIC_PHY; p++) {
		if (!lc[p].inuse)
			continue;
		if (strcmp(mac_addr_s, lc[p].mac))
			continue;
		if (lc[p].t == iopec)
			handle_status_led_update_iopec(p);
		if (lc[p].t == ngpio)
			handle_status_led_update_ngpio(p);
		goto exit;
	}
exit:
	return;
}

static void handle_message(struct nlmsghdr *h, ssize_t status)
{
	int len;
	int l;
	unsigned char *mac_addr = NULL;
	char *name_addr = NULL;
	struct ifinfomsg *ifin;
	struct rtattr *mac_rta;
	struct rtattr *name_rta;

	while (status >= (ssize_t)sizeof(*h)) {
		len = h->nlmsg_len;
		l = len - sizeof(*h);
		if (l < 0 || len > status)
			continue;

		if (h->nlmsg_type == RTM_NEWLINK) {
			ifin = (struct ifinfomsg *)NLMSG_DATA(h);
			mac_rta = parse_rta(IFLA_ADDRESS, IFLA_RTA(ifin), h->nlmsg_len);
			if (mac_rta)
				mac_addr = (unsigned char *)RTA_DATA(mac_rta);
			name_rta = parse_rta(IFLA_IFNAME, IFLA_RTA(ifin), h->nlmsg_len);
			if (name_rta)
				name_addr = (char *)RTA_DATA(name_rta);
			if (name_addr) {
				if (!strncmp(name_addr, "Port", 4))
					handle_status_led_update_from_label(name_addr);
				else if (mac_addr)
					handle_status_led_update_from_mac(mac_addr);
			} else if (mac_addr) {
				handle_status_led_update_from_mac(mac_addr);
			}
			mac_addr = NULL;
			mac_rta = NULL;
			name_addr = NULL;
			name_rta = NULL;
		}
		status -= NLMSG_ALIGN(len);
		h = (struct nlmsghdr *)((char *)h + NLMSG_ALIGN(len));
	}
}

static int map_status_files_from_mac(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	char *devname = NULL;
	char statusfilename[256];
	const char *me;
	char key[128];
	int nic;

	me = xgs_plt_get_me(xph);
	devname = xgs_plt_find_devname_from_mac(lc[phy].mac);
	if (!devname) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error could not map PHY%d mac to devname %s\n",
		       get_timestamp(), phy, strerror(errno));
		fprintf(stderr, "%s Error could not map PHY%d mac to devname %s\n",
			get_timestamp(), phy, strerror(errno));
		rc = -1;
		goto exit;
	}
	snprintf(statusfilename, sizeof(statusfilename), "/sys/class/net/%s/carrier", devname);
	lc[phy].carrier_file_name = realpath(statusfilename, NULL);
	if (!lc[phy].carrier_file_name) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%sError realpath on %s failed %s\n",
		       get_timestamp(), statusfilename, strerror(errno));
		fprintf(stderr, "%s Error realpath on %s failed %s\n",
			get_timestamp(), statusfilename, strerror(errno));
		rc = -1;
		goto exit;
	}
	snprintf(statusfilename, sizeof(statusfilename), "/sys/class/net/%s/speed", devname);
	lc[phy].speed_file_name = realpath(statusfilename, NULL);
	if (!lc[phy].speed_file_name) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%sError realpath on %s failed %s\n",
		       get_timestamp(), statusfilename, strerror(errno));
		fprintf(stderr, "%s Error realpath on %s failed %s\n",
			get_timestamp(), statusfilename, strerror(errno));
		rc = -1;
		goto exit;
	}

	/* if no nic entry, we're done */
	snprintf(key, sizeof(key), "%s.phy%d.nic", me, phy);
	rc = xgs_plt_get_int(xph, key, &nic);
	if (rc < 0) {
		rc = 0;
		goto exit;
	}
	rc = xgs_plt_check_nic_from_devname(devname, nic);
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%sError xgs_plt_check_nic_from_devname %s phy %d nic %d failed %s\n",
		       get_timestamp(), devname, phy, nic, strerror(errno));
		fprintf(stderr, "%s Error xgs_plt_check_nic_from_devname %s phy %d nic %d failed %s\n",
			get_timestamp(), devname, phy, nic, strerror(errno));
		goto exit;
	}

	rc = 0;

exit:
	if (devname)
		free(devname);
	return rc;
}

static int parse_led(const char *ledline, enum led_type *type, int *reg, int *dev, int *pin)
{
	int rc = 0;
	int count;

	*type = none;
	*reg = 0;
	*dev = 0;
	*pin = 0;
	count = sscanf(ledline, "iopec:%i", reg);
	if (count == 1) {
		*type = iopec;
		if (!xih)
			xih = xgs_iop_open();
	}
	count = sscanf(ledline, "ngpio:%i", pin);
	if (count == 1) {
		*type = ngpio;
		if (!xnh)
			xnh = xgs_nct_open();
	}
	count = sscanf(ledline, "gpio:%i:%i", dev, pin);
	if (count == 2)
		*type = gpio;
	if (*type == none) {
		rc = -1;
		goto exit;
	}
exit:
	return rc;
}

static int init_for_hdd_led(struct xgs_plt_handle *xph)
{
	int rc = 0;
	const char *me;
	char key[128];
	const char *hdd_led;
	enum led_type type;
	int reg;
	int dev;
	int pin;

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.hdd_led", me);
	hdd_led = xgs_plt_get(xph, key);
	if (!hdd_led)
		goto exit;
	rc = parse_led(hdd_led, &type, &reg, &dev, &pin);
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error unknown hdd_led=%s\n",
		       get_timestamp(), hdd_led);
		fprintf(stderr, "%s Error Error unknown hdd_led=%s\n",
			get_timestamp(), hdd_led);
		goto exit;
	}
	if (type == none)
		goto exit;
	hdd_lc.inuse = 1;
	hdd_lc.t = type;
	hdd_lc.reg = reg;
	hdd_lc.dev = dev;
	hdd_lc.pin = pin;

exit:
	return rc;
}

static int init_for_wifi_led(struct xgs_plt_handle *xph)
{
	int rc = 0;
	const char *me;
	char key[128];
	const char *wifi_led;
	enum led_type type;
	int reg;
	int dev;
	int pin;

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.wifi_led", me);
	wifi_led = xgs_plt_get(xph, key);
	if (!wifi_led)
		goto exit;
	rc = parse_led(wifi_led, &type, &reg, &dev, &pin);
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error unknown wifi_led=%s\n",
		       get_timestamp(), wifi_led);
		fprintf(stderr, "%s Error Error unknown wifi_led=%s\n",
			get_timestamp(), wifi_led);
		goto exit;
	}
	if (type == none)
		goto exit;
	/*
	 * We're just going to turn the wifi LED on and leave it.
	 * This matches the behavior of the other xgs models.
	 */
	if (type == gpio) {
		update_wifi_led_gpio(dev, pin, 0);
	} else if (type == iopec) {
		if (!xih)
			xih = xgs_iop_open();
		xgs_iop_ec_write(xih, reg, 1);
	}

	rc = 0;
exit:
	return rc;
}

static int init_for_ngpio6_blink(struct xgs_plt_handle *xph)
{
	int rc = 0;
	const char *partno;
	struct xgs_nct_handle *xnh = NULL;

	partno = xgs_plt_me_get(xph, "assembly.partno");
	if (!partno) {
		rc = -1;
		goto exit;
	}
	if (!strncmp(partno, "AMDA0220", 8) || !strncmp(partno, "AMDA0221", 8)) {
		xnh = xgs_nct_open();
		if (!xnh) {
			rc = -1;
			goto exit;
		}
		rc = xgs_nct_ia_writeb(xnh, 7, 0x30, 1);
		if (rc < 0)
			goto exit;
		rc = xgs_nct_ia_writeb(xnh, 7, 0xe0, 0);
		if (rc < 0)
			goto exit;
		rc = xgs_nct_ia_writeb(xnh, 8, 0x30, 2);
		if (rc < 0)
			goto exit;
		rc = xgs_nct_ia_writeb(xnh, 8, 0xe0, 0x40);
		if (rc < 0)
			goto exit;
		rc = xgs_nct_ia_writeb(xnh, 0xb, 0xf5, 6);
		if (rc < 0)
			goto exit;
	}

exit:
	if (xnh)
		xgs_nct_close(xnh);
	return rc;
}

static int init_for_leds(void)
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;
	int phy_count;
	int p;
	const char *me;
	char key[128];
	enum led_type type;
	int reg;
	int dev;
	int pin;
	const char *ledsp;
	const char *mac;
	const char *label;
	int eth;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_plt_open %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in xgs_plt_open %s\n",
			get_timestamp(), strerror(errno));
		rc = -1;
		goto exit;
	}
	rc = init_for_ngpio6_blink(xph);
	if (rc < 0)
		goto exit;
	rc = init_for_hdd_led(xph);
	if (rc < 0)
		goto exit;
	rc = init_for_wifi_led(xph);
	if (rc < 0)
		goto exit;

	phy_count = xgs_plt_get_phy_count(xph);
	if (phy_count < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in xgs_plt_get_phy_count %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in xgs_plt_get_phy_count %s\n",
			get_timestamp(), strerror(errno));
		goto exit;
	}
	me = xgs_plt_get_me(xph);

	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.ledspeed", me, p);
		ledsp = xgs_plt_get(xph, key);
		if (!ledsp)
			continue;
		rc = parse_led(ledsp, &type, &reg, &dev, &pin);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error unknown phy%d.ledspeed=%s\n",
			       get_timestamp(), p, ledsp);
			fprintf(stderr, "%s Error Error unknown phy%d.ledspeed=%s\n",
				get_timestamp(), p, ledsp);
			rc = -1;
			goto exit;
		}
		lc[p].inuse = 1;
		lc[p].t = type;
		lc[p].reg = reg;
		lc[p].dev = dev;
		lc[p].pin = pin;
		snprintf(key, sizeof(key), "%s.phy%d.eth", me, p);
		rc = xgs_plt_get_int(xph, key, &eth);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with phy%d.eth %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with phy%d.eth %s\n",
				get_timestamp(), p, strerror(errno));
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.eth%d.mac", me, eth);
		mac = xgs_plt_get(xph, key);
		if (!mac) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with eth%d.mac %s\n",
			       get_timestamp(), eth, strerror(errno));
			fprintf(stderr, "%s Error with eth%d.mac %s\n",
				get_timestamp(), eth, strerror(errno));
			rc = -1;
			goto exit;
		}
		lc[p].mac = strdup(mac);
		if (!lc[p].mac) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with mac strdup %s\n",
			       get_timestamp(), strerror(errno));
			fprintf(stderr, "%s Error with mac strdup %s\n",
				get_timestamp(), strerror(errno));
			rc = -1;
			goto exit;
		}
		rc = map_status_files_from_mac(xph, p);
		if (rc < 0)
			goto exit;
		snprintf(key, sizeof(key), "%s.phy%d.label", me, p);
		label = xgs_plt_get(xph, key);
		if (!label) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with phy%d.label %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with phy%d.label %s\n",
				get_timestamp(), p, strerror(errno));
			rc = -1;
			goto exit;
		}
		lc[p].label = strdup(label);
		if (!lc[p].label) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with label strdup %s\n",
			       get_timestamp(), strerror(errno));
			fprintf(stderr, "%s Error with label strdup %s\n",
				get_timestamp(), strerror(errno));
			rc = -1;
			goto exit;
		}
		/* Set the initial LED state. Probably off */
		if (lc[p].t == iopec)
			handle_status_led_update_iopec(p);
		if (lc[p].t == ngpio)
			handle_status_led_update_ngpio(p);
	}

	rc = 0;
exit:
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

char *find_devname_from_nic(int nic)
{
	int rc = 0;
	DIR *d = NULL;
	struct dirent *de;
	int fd = -1;
	const char *name;
	char mac_string[18];
	char macfilename[256];
	ssize_t len;
	char *devname = NULL;

	memset(mac_string, 0, sizeof(mac_string));
	d = opendir("/sys/class/net");
	if (!d) {
		rc = -1;
		goto exit;
	}
	de = readdir(d);
	while (de) {
		if (de->d_name[0] != '.') {
			name = de->d_name;
			rc = snprintf(macfilename, sizeof(macfilename), "/sys/class/net/%s/address", name);
			if (rc < 0 || rc >= (int)sizeof(macfilename)) {
				fprintf(stderr, "Error creating macfilename\n");
				goto exit;
			}
			fd = open(macfilename, O_RDONLY);
			if (fd >= 0) {
				len = read(fd, mac_string, sizeof(mac_string) - 1);
				close(fd);
				if (len == sizeof(mac_string) - 1) {
					rc = xgs_plt_check_nic_from_devname(name, nic);
					if (rc >= 0) {
						devname = strdup(name);
						closedir(d);
						goto exit;
					}
				}
			}
		}
		de = readdir(d);
	}
	closedir(d);
exit:
	return devname;
}

char *get_mac_from_devname(const char *devname)
{
	int rc = 0;
	int fd;
	char *mac = NULL;
	char mac_string[18];
	char macfilename[256];
	ssize_t len;

	memset(mac_string, 0, sizeof(mac_string));

	rc = snprintf(macfilename, sizeof(macfilename), "/sys/class/net/%s/address", devname);
	if (rc < 0 || rc >= (int)sizeof(macfilename)) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error creating macfilename from %s %s\n",
		       get_timestamp(), devname, strerror(errno));
		fprintf(stderr, "%s Error creating macfilename from %s %s\n",
			get_timestamp(), devname, strerror(errno));
		goto exit;
	}
	fd = open(macfilename, O_RDONLY);
	if (fd >= 0) {
		len = read(fd, mac_string, sizeof(mac_string) - 1);
		close(fd);
		if (len == sizeof(mac_string) - 1)
			mac = strdup(mac_string);
	}
	if (!mac) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error reading mac from %s %s\n",
		       get_timestamp(), macfilename, strerror(errno));
		fprintf(stderr, "%s Error reading mac from %s %s\n",
			get_timestamp(), macfilename, strerror(errno));
	}
exit:
	return mac;
}

int fix_out_of_order_mac_addresses(void)
{
	int rc = 0;
	int i;
	struct xgs_plt_handle *xph = NULL;
	int phy_count;
	int p;
	const char *me;
	char key[128];
	const char *mac;
	char *devmac = NULL;
	char *devname = NULL;
	int eth;
	int nic;
	int count;
	int s = -1;
	struct ifreq ifreq_dev;
	int imac[6];

	s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error opening socket %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error opening socket %s\n",
			get_timestamp(), strerror(errno));
		rc = -1;
		goto exit;
	}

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
	me = xgs_plt_get_me(xph);

	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.nic", me, p);
		rc = xgs_plt_get_int(xph, key, &nic);
		if (nic < 0)
			continue;
		devname = find_devname_from_nic(nic);
		if (!devname) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error nic %d not found for phy%d %s\n",
			       get_timestamp(), nic, p, strerror(errno));
			fprintf(stderr, "%s Error nic %d not found for phy%d %s\n",
				get_timestamp(), nic, p, strerror(errno));
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.phy%d.eth", me, p);
		rc = xgs_plt_get_int(xph, key, &eth);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with phy%d.eth %s\n",
			       get_timestamp(), p, strerror(errno));
			fprintf(stderr, "%s Error with phy%d.eth %s\n",
				get_timestamp(), p, strerror(errno));
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s.eth%d.mac", me, eth);
		mac = xgs_plt_get(xph, key);
		if (!mac) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error with eth%d.mac %s\n",
			       get_timestamp(), eth, strerror(errno));
			fprintf(stderr, "%s Error with eth%d.mac %s\n",
				get_timestamp(), eth, strerror(errno));
			rc = -1;
			goto exit;
		}
		devmac = get_mac_from_devname(devname);
		if (!devmac) {
			rc = -1;
			goto exit;
		}
		if (!strcmp(mac, devmac)) {
			free(devmac);
			devmac = NULL;
			free(devname);
			devname = NULL;
			continue;
		}
		syslog(LOG_LOCAL6 | LOG_INFO, "%s MAC address mismatch. Attempting to renumber phy%d %s from %s to %s\n",
		       get_timestamp(), p, devname, devmac, mac);
		fprintf(stderr, "%s MAC address mismatch. Attempting to renumber phy%d %s from %s to %s\n",
			get_timestamp(), p, devname, devmac, mac);
		memset(&ifreq_dev, 0, sizeof(ifreq_dev));
		strncpy(ifreq_dev.ifr_name, devname, sizeof(ifreq_dev.ifr_name));
		count = sscanf(mac, "%x:%x:%x:%x:%x:%x", &imac[0], &imac[1], &imac[2], &imac[3], &imac[4], &imac[5]);
		if (count != 6) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error parsing eth%d.mac %s\n",
			       get_timestamp(), eth, strerror(errno));
			fprintf(stderr, "%s Error parsing eth%d.mac %s\n",
				get_timestamp(), eth, strerror(errno));
			rc = -1;
			goto exit;
		}
		rc = ioctl(s, SIOCGIFHWADDR, &ifreq_dev);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error setting name eth%d.mac %s %s\n",
			       get_timestamp(), eth, devname, strerror(errno));
			fprintf(stderr, "%s Error setting name eth%d.mac %s %s\n",
				get_timestamp(), eth, devname, strerror(errno));
			goto exit;
		}
		for (i = 0; i < 6; i++)
			ifreq_dev.ifr_hwaddr.sa_data[i] = imac[i] & 0xff;
		rc = ioctl(s, SIOCSIFHWADDR, &ifreq_dev);
		if (rc < 0) {
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Error setting address eth%d.mac %s %s\n",
			       get_timestamp(), eth, devname, strerror(errno));
			fprintf(stderr, "%s Error setting address eth%d.mac %s %s\n",
				get_timestamp(), eth, devname, strerror(errno));
			goto exit;
		}
		if (devname)
			free(devname);
		devname = NULL;
		if (devmac)
			free(devmac);
		devmac = NULL;
	}

	rc = 0;
exit:
	if (s > -1)
		close(s);
	if (devmac)
		free(devmac);
	if (devname)
		free(devname);
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

static void update_disk_led_gpio(void)
{
	struct gpiod_chip *chip = NULL;
	struct gpiod_line *line = NULL;
	int value = 0;

	chip = gpiod_chip_open_by_number(hdd_lc.dev);
	if (!chip)
		goto exit;
	line = gpiod_chip_get_line(chip, hdd_lc.pin);
	if (!line)
		goto exit;
	if (!disk_led_status)
		value = 1;
	gpiod_line_request_output(line, "hdd_led", value);
exit:
	if (line)
		gpiod_line_release(line);
	if (chip)
		gpiod_chip_close(chip);
}

static void update_disk_led_iopec(void)
{
	xgs_iop_ec_write(xih, hdd_lc.reg, disk_led_status & 1);
}

static void update_disk_led(void)
{
	int rc = 0;
	uint64_t old_count = disk_blocks;

	rc = update_disk_status();
	if (rc < 0)
		goto exit;
	if (old_count == disk_blocks && !disk_led_status)
		goto exit;
	if (old_count != disk_blocks && disk_led_status)
		goto exit;
	disk_led_status = 0;
	if (old_count != disk_blocks)
		disk_led_status = 1;
	if (hdd_lc.t == iopec)
		update_disk_led_iopec();
	if (hdd_lc.t == gpio)
		update_disk_led_gpio();
exit:
	return;
}

static void free_table_mem(void)
{
	int i;

	for (i = 0; i < MAX_STATIC_PHY; i++) {
		lc[i].inuse = 0;
		if (lc[i].carrier_file_name) {
			free(lc[i].carrier_file_name);
			lc[i].carrier_file_name = NULL;
		}
		if (lc[i].speed_file_name) {
			free(lc[i].speed_file_name);
			lc[i].speed_file_name = NULL;
		}
		if (lc[i].mac) {
			free(lc[i].mac);
			lc[i].mac = NULL;
		}
		if (lc[i].label) {
			free(lc[i].label);
			lc[i].label = NULL;
		}
	}
}

int main(int argc, char *argv[])
{
	int rc;
	int fd = -1;
	struct sockaddr_nl  net_event;
	char buf[8192];
	struct iovec iov;
	struct msghdr msg;
	ssize_t status;
	struct pollfd pfds[1];
	int poll_wait = 500;
	const char *program;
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
			goto exit;
		default:
			usage(program);
			goto error_exit;
		}
	}

	syslog(LOG_LOCAL6 | LOG_INFO, "%s %s starting %s\n",
	       get_timestamp(), program, get_timestamp_df());
	printf("%s %s starting %s\n",
	       get_timestamp(), program, get_timestamp_df());

	/* catch signals so we can always unlock semephores */
	signal(SIGINT, sigint_handler);
	signal(SIGTERM, sigint_handler);

	rc = fix_out_of_order_mac_addresses();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in fix_out_of_order_mac_addresses %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in fix_out_of_order_mac_addresses %s\n",
			get_timestamp(), strerror(errno));
		goto error_exit;
	}
	rc = init_for_leds();
	if (rc < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Error in init_for_leds %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Error in init_for_leds %s\n",
			get_timestamp(), strerror(errno));
		goto error_exit;
	}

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

	fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_ROUTE);
	if (fd < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Failed to create netlink socket: %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Failed to create netlink socket: %s\n",
			get_timestamp(), strerror(errno));
		goto error_exit;
	}

	iov.iov_base = buf;
	iov.iov_len = sizeof(buf);

	memset(&net_event, 0, sizeof(net_event));
	net_event.nl_family = AF_NETLINK;
	net_event.nl_groups =   RTMGRP_LINK;
	net_event.nl_pid = getpid();

	memset(&msg, 0, sizeof(msg));
	msg.msg_name = &net_event;
	msg.msg_namelen = sizeof(net_event);
	msg.msg_iov = &iov;
	msg.msg_iovlen = 1;

	if (bind(fd, (struct sockaddr *)&net_event, sizeof(net_event)) < 0) {
		syslog(LOG_LOCAL6 | LOG_ERR, "%s Failed to bind netlink socket: %s\n",
		       get_timestamp(), strerror(errno));
		fprintf(stderr, "%s Failed to bind netlink socket: %s\n",
			get_timestamp(), strerror(errno));
		close(fd);
		goto error_exit;
	}

	pfds[0].fd = fd;
	pfds[0].events = POLLIN;
	if (hdd_lc.t == none)
		poll_wait = -1;
	while (notdone) {
		poll(pfds, 1, poll_wait);
		update_disk_led();
		status = recvmsg(fd, &msg, MSG_DONTWAIT);
		if (status < 0) {
			if (errno == EINTR || errno == EAGAIN)
				continue;
			syslog(LOG_LOCAL6 | LOG_ERR, "%s Failed to read netlink message: %s\n",
			       get_timestamp(), strerror(errno));
			fprintf(stderr, "%s Failed to read netlink message %s\n",
				get_timestamp(), strerror(errno));
			continue;
		}
		if (msg.msg_namelen != sizeof(net_event))
			continue;
		handle_message((struct nlmsghdr *)buf, status);
	}
	goto exit;

error_exit:
	free_table_mem();
	if (fd > -1)
		close(fd);
	if (xih)
		xgs_iop_close(xih);
	syslog(LOG_LOCAL6 | LOG_INFO, "%s %s error shutdown\n",
	       get_timestamp(), program);
	printf("%s %s error shutdown\n",
	       get_timestamp(), program);
	exit(EXIT_FAILURE);
exit:
	free_table_mem();
	if (fd > -1)
		close(fd);
	if (xih)
		xgs_iop_close(xih);
	if (xnh)
		xgs_nct_close(xnh);
	syslog(LOG_LOCAL6 | LOG_INFO, "%s %s clean shutdown\n",
	       get_timestamp(), program);
	printf("%s %s clean shutdown\n",
	       get_timestamp(), program);
	exit(EXIT_SUCCESS);
}
