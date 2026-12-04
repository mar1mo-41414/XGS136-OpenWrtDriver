/*
 * Copyright 2019 Sophos
 */

#include <stdlib.h>
#include <limits.h>
#include <stdio.h>
#include <stdint.h>
#include <sys/file.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sched.h>
#include <time.h>
#include <dirent.h>

#include "xgs_hwinfo_v2.h"
#include "xgs_platform.h"

struct xgs_plt_handle {
	int fd;
	char *db;
	size_t length;
	int prot;
	int map_flags;
	const char *me;
	int phy_count;
	const char **phy_index;
};

#ifdef __x86_64__
#define BREAKOUT_DIR "/tmp/persistent/breakouts"
#else
#define BREAKOUT_DIR "/persistent/breakouts"
#endif
#define DB_FILENAME "/tmp/sophos_platform.bin"
#define MIN_DB_SIZE 4096

static int extend_file(struct xgs_plt_handle *xph)
{
	int rc = 0;
	ssize_t size;
	off_t cpos;
	char buf[MIN_DB_SIZE];

	memset(buf, 0xff, MIN_DB_SIZE);
	cpos = lseek(xph->fd, 0, SEEK_CUR);
	lseek(xph->fd, 0, SEEK_END);
	size = write(xph->fd, buf, MIN_DB_SIZE);
	if (size != MIN_DB_SIZE) {
		rc = -1;
		goto error_exit;
	}
	xph->length += MIN_DB_SIZE;
	lseek(xph->fd, cpos, SEEK_SET);
error_exit:
	return rc;
}

static int extend_mapping(struct xgs_plt_handle *xph)
{
	int rc = 0;

	if (!xph->db) {
		rc = -1;
		errno = EINVAL;
		goto error_exit;
	}
	msync(xph->db, xph->length, MS_SYNC);
	munmap(xph->db, xph->length);
	xph->db = NULL;
	rc = extend_file(xph);
	if (rc < 0)
		goto error_exit;
	xph->db = mmap(0, xph->length, xph->prot, xph->map_flags, xph->fd, 0);
	if (xph->db == MAP_FAILED) {
		xph->db = NULL;
		rc = -1;
		goto error_exit;
	}
	XGS_HWINFO_V2_LIMIT_set(xph->db, xph->length);

error_exit:
	return rc;
}

static void fill_me(struct xgs_plt_handle *xph)
{
#if (aarch64 == SUBSYSTEM_ARCH)
	xph->me = "npu0";
#else
	xph->me = "cpu0";
#endif
}

struct xgs_plt_handle *xgs_plt_open_name(const char *filename, int flags)
{
	int serrno;
	struct xgs_plt_handle *xph = NULL;
	int rc;
	struct stat st;
	int lock = LOCK_SH;
	uint32_t crc;

	if (flags != O_RDONLY && flags != O_RDWR) {
		errno = EINVAL;
		goto error_exit;
	}
	xph = calloc(1, sizeof(struct xgs_plt_handle));
	if (!xph)
		goto error_exit;
	xph->prot = PROT_READ;
	xph->map_flags = MAP_PRIVATE;
	if (flags == O_RDWR) {
		xph->prot |= PROT_WRITE;
		xph->map_flags = MAP_SHARED;
		flags |= O_CREAT;
		lock = LOCK_EX | LOCK_NB;
	}
	xph->fd = open(filename, flags, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
	if (xph->fd < 0)
		goto error_exit;
	if (flock(xph->fd, lock) == -1)
		goto error_exit;
	rc = fstat(xph->fd, &st);
	if (rc < 0)
		goto error_exit;
	xph->length = st.st_size;
	if (xph->length < MIN_DB_SIZE && flags == (O_RDWR | O_CREAT)) {
		rc = extend_file(xph);
		if (rc < 0)
			goto error_exit;
	}
	xph->db = mmap(0, xph->length, xph->prot, xph->map_flags, xph->fd, 0);
	if (xph->db == MAP_FAILED)
		goto error_exit;
	if (st.st_size == 0)
		hwinfo_v2_init(xph->db, xph->length);

	fill_me(xph);

	/* Verify that the table is consistent for read only databases */
	if (xph->map_flags == MAP_PRIVATE) {
		crc = crc32_posix(xph->db, XGS_HWINFO_SIZE_in(xph->db) - sizeof(uint32_t));
		if (crc != XGS_HWINFO_CRC32_in(xph->db)) {
			errno = EINVAL;
			goto error_exit;
		}
	}

	goto exit;

error_exit:
	serrno = errno;
	if (xph) {
		if (xph->db)
			munmap(xph->db, xph->length);
		if (xph->fd > -1)
			close(xph->fd);
		free(xph);
		xph = NULL;
		errno = serrno;
	}
exit:
	return xph;
}

struct xgs_plt_handle *xgs_plt_open_pointer(uint8_t *db)
{
	int serrno;
	struct xgs_plt_handle *xph = NULL;
	uint32_t crc;

	if (!db) {
		errno = EINVAL;
		goto error_exit;
	}

	xph = calloc(1, sizeof(struct xgs_plt_handle));
	if (!xph)
		goto error_exit;

	xph->db = (char *)db;
	xph->fd = -1;
	fill_me(xph);

	if ((XGS_HWINFO_VERSION_in(xph->db) & 0xffffff00) != (XGS_HWINFO_VERSION_2 & 0xffffff00)) {
		errno = EINVAL;
		goto error_exit;
	}

	/* hwinfo tables greater than 64k are unsupported
	 */
	if (XGS_HWINFO_SIZE_in(xph->db) < sizeof(uint32_t) || XGS_HWINFO_SIZE_in(xph->db) > 0x10000) {
		errno = EFBIG;
		goto error_exit;
	}

	/* Verify that the table is consistent */
	crc = crc32_posix(xph->db, XGS_HWINFO_SIZE_in(xph->db) - sizeof(uint32_t));
	if (crc != XGS_HWINFO_CRC32_in(xph->db)) {
		errno = EINVAL;
		goto error_exit;
	}

	goto exit;

error_exit:
	serrno = errno;
	if (xph) {
		free(xph);
		xph = NULL;
		errno = serrno;
	}
exit:
	return xph;
}

struct xgs_plt_handle *xgs_plt_open(int flags)
{
	return xgs_plt_open_name(DB_FILENAME, flags);
}

void xgs_plt_close(struct xgs_plt_handle *xph)
{
	int rc;
	off_t size;

	if (xph) {
		if (xph->db && xph->fd > -1) {
			msync(xph->db, xph->length, MS_SYNC);
			size = XGS_HWINFO_SIZE_in(xph->db);
			if (xph->map_flags == MAP_SHARED) {
				XGS_HWINFO_V2_LIMIT_set(xph->db, size);
				hwinfo_v2_finish(xph->db);
			}
			munmap(xph->db, xph->length);
			if (xph->map_flags == MAP_SHARED) {
				rc = ftruncate(xph->fd, size);
				if (rc < 0)
					fprintf(stderr, "%s: ftruncate failed\n", __func__);
			}
		}
		if (xph->fd > -1)
			close(xph->fd);
		if (xph->phy_index)
			free(xph->phy_index);
		free(xph);
	}
}

int xgs_plt_set(struct xgs_plt_handle *xph, const char *key, const char *value)
{
	int rc = 0;

	if (!xph) {
		errno = EINVAL;
		return -1;
	}
	if (hwinfo_v2_avail(xph->db) < 256) {
		rc = extend_mapping(xph);
		if (rc < 0)
			return rc;
	}
	return hwinfo_v2_set(xph->db, key, value);
}

const char *xgs_plt_get(struct xgs_plt_handle *xph, const char *key)
{
	if (!xph) {
		errno = EINVAL;
		return NULL;
	}
	return hwinfo_v2_get(xph->db, key);
}

const char *xgs_plt_key_next(struct xgs_plt_handle *xph, void **ptr)
{
	if (!xph) {
		errno = EINVAL;
		return NULL;
	}
	return hwinfo_v2_key_next(xph->db, ptr);
}

int xgs_plt_get_int(struct xgs_plt_handle *xph, const char *key, int *val)
{
	char *e;
	const char *v;

	v = xgs_plt_get(xph, key);
	if (!v)
		return -1;
	*val = strtol(v, &e, 0);
	return (e == v || *e) ? -1 : 0;
}

int xgs_plt_set_int(struct xgs_plt_handle *xph, const char *key, int val)
{
	int rc;
	char v[80];

	rc = snprintf(v, sizeof(v), "%d", val);
	if (rc < 0 || rc > (int)sizeof(v))
		return -1;
	return xgs_plt_set(xph, key, v);
}

int xgs_plt_get_port(struct xgs_plt_handle *xph, const char *key, struct xgs_plt_port *port)
{
	const char *v;
	int count;

	v = xgs_plt_get(xph, key);
	if (!v)
		return -1;
	count = sscanf(v, "%i:%i", &port->device, &port->mac_port);
	if (count != 2) {
		errno = EINVAL;
		return -1;
	}
	return 0;
}

int xgs_plt_set_port(struct xgs_plt_handle *xph, const char *key, const struct xgs_plt_port *port)
{
	int rc;
	char v[80];

	rc = snprintf(v, sizeof(v), "%d:%d", port->device, port->mac_port);
	if (rc < 0 || rc > (int)sizeof(v))
		return -1;
	return xgs_plt_set(xph, key, v);
}

int xgs_plt_get_mac(struct xgs_plt_handle *xph, const char *key, struct xgs_plt_mac *mac)
{
	const char *v;
	int count;
	int i;
	int imac[6];

	v = xgs_plt_get(xph, key);
	if (!v)
		return -1;
	count = sscanf(v, "%x:%x:%x:%x:%x:%x", &imac[0], &imac[1], &imac[2], &imac[3], &imac[4], &imac[5]);
	if (count != 6) {
		errno = EINVAL;
		return -1;
	}
	for (i = 0; i < 6; i++)
		if (imac[i] < 0 || imac[1] > 255) {
			errno = EINVAL;
			return -1;
		}
	for (i = 0; i < 6; i++)
		mac->b[i] = imac[i] & 0xff;
	return 0;
}

int xgs_plt_set_mac(struct xgs_plt_handle *xph, const char *key, const struct xgs_plt_mac *mac)
{
	int rc;
	char v[80];

	rc = snprintf(v, sizeof(v), "%2.2x:%2.2x:%2.2x:%2.2x:%2.2x:%2.2x",
		      mac->b[0], mac->b[1], mac->b[2], mac->b[3], mac->b[4], mac->b[5]);
	if (rc < 0 || rc > (int)sizeof(v))
		return -1;
	return xgs_plt_set(xph, key, v);
}

const char *xgs_plt_get_me(struct xgs_plt_handle *xph)
{
	return xph->me;
}

const char *xgs_plt_me_get(struct xgs_plt_handle *xph, const char *key)
{
	const char *me;
	char fullkey[80];

	me = xgs_plt_get_me(xph);
	snprintf(fullkey, sizeof(fullkey), "%s.%s", me, key);
	return xgs_plt_get(xph, fullkey);
}

int xgs_create_phy_index(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int p;
	const char *label;
	char key[128];

	if (xph->phy_index)
		free(xph->phy_index);

	xph->phy_index = calloc(128, sizeof(const char *));
	if (!xph->phy_index) {
		rc = -1;
		goto exit;
	}
	p = 0;
	snprintf(key, sizeof(key), "phy%d.label", p);
	label = xgs_plt_me_get(xph, key);
	while (label) {
		xph->phy_index[p] = label;
		p++;
		snprintf(key, sizeof(key), "phy%d.label", p);
		label = xgs_plt_me_get(xph, key);
	}
	xph->phy_count = p;
exit:
	return rc;
}

int xgs_plt_find_phy_from_label(struct xgs_plt_handle *xph, const char *label, int *phy)
{
	int rc = 0;
	int p;
	char *slabel = NULL;
	char *b;

	if (!xph) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	if (!phy) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	*phy = -1;
	if (!label) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	slabel = strdup(label);
	if (!slabel) {
		rc = -1;
		goto exit;
	}
	b = strstr(slabel, "b");
	if (b)
		*b = 0;
	if (!xph->phy_index) {
		rc = xgs_create_phy_index(xph);
		if (rc < 0)
			goto exit;
	}
	for (p = 0; p < xph->phy_count; p++) {
		if (strcmp(slabel, xph->phy_index[p]) == 0) {
			*phy = p;
			goto exit;
		}
	}
	errno = ENXIO;
	rc = -1;
exit:
	if (slabel)
		free(slabel);
	return rc;
}

const char *xgs_plt_find_label_from_phy(struct xgs_plt_handle *xph, int phy)
{
	int rc;

	if (!xph) {
		errno = EINVAL;
		return NULL;
	}
	if (!xph->phy_index) {
		rc = xgs_create_phy_index(xph);
		if (rc < 0)
			return NULL;
	}
	if (phy >= xph->phy_count) {
		errno = EINVAL;
		return NULL;
	}
	return xph->phy_index[phy];
}

int xgs_plt_get_phy_count(struct xgs_plt_handle *xph)
{
	int rc;

	if (!xph)
		return -1;
	if (!xph->phy_index) {
		rc = xgs_create_phy_index(xph);
		if (rc < 0)
			return -1;
	}
	return xph->phy_count;
}

uint64_t xgs_tickcount_us(void)
{
	struct timespec t;

	if (clock_gettime(CLOCK_MONOTONIC_RAW, &t)) {
		fprintf(stderr,
			"clock_gettime [MONOTONIC_RAW] failed. (%d)%s\n", errno,
			strerror(errno));
		return 0;
	}
	return ((uint64_t)t.tv_sec) * 1000000 + (t.tv_nsec / 1000);
}

int xgs_plt_clear_breakout(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int phy_count;
	int e;
	const char *type;
	const char *eth;
	char key[128];

	if (!xph)
		return -1;
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy < 0 || phy >= phy_count) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.phy%d.type", xph->me, phy);
	type = xgs_plt_get(xph, key);
	if (!type) {
		rc = -1;
		goto exit;
	}
	if (strcmp(type, "QSFP") && strcmp(type, "QSFP28")) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.phy%d.eth", xph->me, phy);
	eth = xgs_plt_get(xph, key);
	if (!eth) {
		rc = -1;
		goto exit;
	}
	rc = sscanf(eth, "%i", &e);
	if (rc != 1) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s/%d", BREAKOUT_DIR, e);
	remove(key);
	rc = 0;
exit:
	return rc;
}

static int set_breakout(struct xgs_plt_handle *xph, int phy, char bot)
{
	int rc = 0;
	ssize_t wrc;
	int fd;
	int e;
	const char *eth;
	char key[128];

	snprintf(key, sizeof(key), "%s.phy%d.eth", xph->me, phy);
	eth = xgs_plt_get(xph, key);
	if (!eth) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	rc = sscanf(eth, "%i", &e);
	if (rc != 1) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s/%d", BREAKOUT_DIR, e);
	fd = open(key, O_RDWR | O_CREAT, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
	if (fd < 0)
		goto exit;
	wrc = write(fd, &bot, sizeof(bot));
	if (wrc != sizeof(bot))
		rc = -1;
	close(fd);
exit:
	return rc;
}

int xgs_plt_set_breakout(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int phy_count;
	const char *type;
	char key[128];
	char bot = '4';

	if (!xph)
		return -1;
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy < 0 || phy >= phy_count) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.phy%d.type", xph->me, phy);
	type = xgs_plt_get(xph, key);
	if (!type || (strcmp(type, "QSFP") && strcmp(type, "QSFP28"))) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	rc = set_breakout(xph, phy, bot);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_plt_set_two_breakout(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int phy_count;
	const char *type;
	const char *ratecap;
	char key[128];
	char bot = '2';

	if (!xph)
		return -1;
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy < 0 || phy >= phy_count) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.phy%d.type", xph->me, phy);
	type = xgs_plt_get(xph, key);
	if (!type || strcmp(type, "QSFP28")) {
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.phy%d.ratecap", xph->me, phy);
	ratecap = xgs_plt_get(xph, key);
	if (ratecap) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	rc = set_breakout(xph, phy, bot);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_plt_clear_all_breakouts(struct xgs_plt_handle *xph)
{
	int rc = 0;
	int count;
	char cmd[128];

	if (!xph)
		return -1;
	count = snprintf(cmd, sizeof(cmd), "rm -f %s/*", BREAKOUT_DIR);
	if (rc < 0) {
		rc = -1;
		goto exit;
	}
	if ((unsigned int)count >= sizeof(cmd)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = system(cmd);
	if (rc) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

int xgs_usleep(unsigned int usec)
{
	int rc;
	struct timespec req;
	struct timespec rem;

	memset(&req, 0, sizeof(struct timespec));
	memset(&rem, 0, sizeof(struct timespec));

	req.tv_nsec = usec * 1000;
	rc = nanosleep(&req, &rem);
	while (rc == -1 && errno == EINTR) {
		req = rem;
		rc = nanosleep(&req, &rem);
	}

	return rc;
}

/* like strstr but last instead of first, not a true reverse of strstr */
static char *last_strstr(char *haystack, char *needle)
{
	char *rets = NULL;
	char *ret2;

	if (!haystack)
		goto exit;
	if (!needle)
		goto exit;
	rets = strstr(haystack, needle);
	if (!rets)
		goto exit;
	while (1) {
		ret2 = strstr(rets + 1, needle);
		if (!ret2)
			goto exit;
		rets = ret2;
	}
exit:
	return rets;
}

int xgs_plt_check_nic_from_devname(const char *devname, int nic)
{
	int rc = 0;
	char filename[256];
	char *realfilename = NULL;
	char *pci;
	char *usb;
	char *slash;
	int pcinic;

	if (nic < 0)
		goto exit;
	snprintf(filename, sizeof(filename), "/sys/class/net/%s", devname);
	realfilename = realpath(filename, NULL);
	if (!realfilename) {
		rc = -1;
		goto exit;
	}
	pci = strstr(realfilename, "pci");
	if (!pci) {
		rc = -1;
		goto exit;
	}
	usb = strstr(realfilename, "usb");
	if (usb) {
		rc = -1;
		goto exit;
	}
	slash = last_strstr(realfilename, "/");
	if (!slash) {
		rc = -1;
		goto exit;
	}
	*slash = 0;
	slash = last_strstr(realfilename, "/");
	if (!slash) {
		rc = -1;
		goto exit;
	}
	*slash = 0;
	slash = last_strstr(realfilename, "/");
	if (!slash) {
		rc = -1;
		goto exit;
	}
	slash = strstr(slash, ":");
	if (!slash) {
		rc = -1;
		goto exit;
	}
	slash++;
	pcinic = strtol(slash, NULL, 16);
	if (pcinic != nic) {
		rc = -1;
		goto exit;
	}

exit:
	if (realfilename)
		free(realfilename);
	return rc;
}

char *xgs_plt_find_devname_from_mac(const char *dbmac)
{
	int rc = 0;
	DIR *d = NULL;
	struct dirent *de;
	int fd = -1;
	const char *name;
	char mac_string[18];
	char macfilename[256];
	char mactypefilename[256];
	ssize_t len;
	char *devname = NULL;
	int type;

	memset(mac_string, 0, sizeof(mac_string));
	d = opendir("/sys/class/net");
	if (!d)
		goto exit;
	de = readdir(d);
	while (de) {
		if (de->d_name[0] != '.') {
			name = de->d_name;
			rc = snprintf(macfilename, sizeof(macfilename), "/sys/class/net/%s/address", name);
			if (rc < 0 || rc >= (int)sizeof(macfilename)) {
				fprintf(stderr, "Error creating macfilename\n");
				goto exit;
			}
			rc = snprintf(mactypefilename, sizeof(mactypefilename), "/sys/class/net/%s/addr_assign_type", name);
			if (rc < 0 || rc >= (int)sizeof(macfilename)) {
				fprintf(stderr, "Error creating mactypefilename\n");
				goto exit;
			}
			fd = open(mactypefilename, O_RDONLY);
			if (fd >= 0) {
				len = read(fd, mac_string, sizeof(mac_string) - 1);
				close(fd);
				if (len < 1) {
					de = readdir(d);
					continue;
				}
				type = strtol(mac_string, NULL, 0);
				if (type) {
					de = readdir(d);
					continue;
				}
			}
			fd = open(macfilename, O_RDONLY);
			if (fd >= 0) {
				len = read(fd, mac_string, sizeof(mac_string) - 1);
				close(fd);
				if ((len == sizeof(mac_string) - 1) && (!strcasecmp(mac_string, dbmac))) {
					devname = strdup(name);
					closedir(d);
					goto exit;
				}
			}
		}
		de = readdir(d);
	}
	closedir(d);
exit:
	return devname;
}

char *xgs_plt_find_pciei_from_index(int index)
{
	int rc = 0;
	DIR *d = NULL;
	struct dirent *de;
	int fd = -1;
	const char *name;
	int pa;
	char index_string[64];
	char pafilename[256];
	ssize_t len;
	char *pciei = NULL;
	char *rp;

	memset(index_string, 0, sizeof(index_string));
	d = opendir("/sys/bus/pci/devices");
	if (!d)
		goto exit;
	de = readdir(d);
	while (de) {
		if (de->d_name[0] != '.') {
			name = de->d_name;
			rc = snprintf(pafilename, sizeof(pafilename), "/sys/bus/pci/devices/%s/port_association", name);
			if (rc < 0 || rc >= (int)sizeof(pafilename))
				goto exit;
			rp = realpath(pafilename, NULL);
			if (!rp) {
				de = readdir(d);
				continue;
			}
			fd = open(rp, O_RDONLY);
			if (fd >= 0) {
				len = read(fd, index_string, sizeof(index_string) - 1);
				if (len < 1) {
					de = readdir(d);
					continue;
				}
				close(fd);
				pa = strtol(index_string, NULL, 0);
				if (pa == index) {
					pciei = strdup(name);
					closedir(d);
					goto exit;
				}
			}
		}
		de = readdir(d);
	}
	closedir(d);
exit:
	return pciei;
}
