/*
 * Copyright Sophos 2019
 */

#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <stdint.h>
#include <fcntl.h>
#include <string.h>
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>
#include <sys/file.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <getopt.h>

#include "xgs_eeprom.h"
#include "xgs_platform.h"

void usage(const char *program)
{
	printf("Usage: %s -b bus -d device_addr [-a address_size] [-w file [-p pagesize]] [-r file [-l length]]\n"
	       "\n"
	       "  -b           Linux I2C bus to use. 0-15.\n"
	       "  -d           I2C device address without the R/W bit. 0x00-0x7f\n"
	       "  -a           EEPROM address size. 8 or 16 bit address device. default 8\n"
	       "  -w           File to write to the EEPROM\n"
	       "  -p           Page size for the write. Defaults to 0x10.\n"
	       "  -r           File to read from the EEPROM\n"
	       "  -l           Length of data to read\n"
	       "  -t bus:addr  Test VPD EEPROM for signature and good checksum\n"
	       "  -h           Display this help information.\n"
	       , program);
}

int eeprom_read(int bus, int addr_width, uint8_t busaddr, const char *filename, int length)
{
	int rc = 0;
	int fd;
	uint8_t *buf = NULL;
	int buf_off = 0;
	int len = length;
	struct xgs_eeprom_handle *xih = NULL;
	ssize_t fl;

	fd = open(filename, O_RDWR | O_CREAT, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
	if (fd < 0) {
		rc = -1;
		goto exit;
	}
	buf = calloc(1, length);
	if (!buf) {
		rc = -1;
		goto exit;
	}
	xih = xgs_eeprom_open(bus, addr_width, busaddr);
	if (!xih) {
		rc = -1;
		goto exit;
	}
	while (len > XGS_EEPROM_MAX_PAGE) {
		rc = xgs_eeprom_read(xih, buf + buf_off, buf_off, XGS_EEPROM_MAX_PAGE);
		if (rc < 0)
			goto exit;
		len -= XGS_EEPROM_MAX_PAGE;
		buf_off += XGS_EEPROM_MAX_PAGE;
	}
	if (len > 0) {
		rc = xgs_eeprom_read(xih, buf + buf_off, buf_off, len);
		if (rc < 0)
			goto exit;
	}
	fl = write(fd, buf, length);
	if (fl != length)
		rc = -1;

exit:
	if (xih)
		xgs_eeprom_close(xih);
	if (fd > -1)
		close(fd);
	if (buf)
		free(buf);
	return rc;
}

int eeprom_write(int bus, int addr_width, uint8_t busaddr, const char *filename, int page_size)
{
	int rc = 0;
	int fd;
	uint8_t *buf = NULL;
	int length;
	int buf_off = 0;
	int len;
	struct xgs_eeprom_handle *xih = NULL;
	struct stat st;
	ssize_t fl;

	fd = open(filename, O_RDONLY);
	if (fd < 0) {
		rc = -1;
		goto exit;
	}
	rc = fstat(fd, &st);
	if (rc < 0)
		goto exit;
	length = st.st_size;
	buf = calloc(1, length);
	if (!buf) {
		rc = -1;
		goto exit;
	}
	fl = read(fd, buf, length);
	if (fl != length) {
		rc = -1;
		goto exit;
	}
	xih = xgs_eeprom_open(bus, addr_width, busaddr);
	if (!xih) {
		rc = -1;
		goto exit;
	}
	len = length;
	while (len > page_size) {
		rc = xgs_eeprom_write(xih, buf + buf_off, buf_off, page_size);
		if (rc < 0)
			goto exit;
		len -= page_size;
		buf_off += page_size;
		xgs_usleep(10000);
	}
	if (len > 0) {
		rc = xgs_eeprom_write(xih, buf + buf_off, buf_off, len);
		if (rc < 0)
			goto exit;
	}
exit:
	if (xih)
		xgs_eeprom_close(xih);
	if (fd > -1)
		close(fd);
	if (buf)
		free(buf);
	return rc;
}

void test_vpd(int bus, int addr)
{
	int rc = 0;
	struct xgs_eeprom_handle *xih = NULL;
	uint8_t *buf = NULL;
	struct xgs_plt_handle *xph = NULL;

	buf = calloc(1, 256);
	if (!buf) {
		fprintf(stderr, "Error allocating memory for buffer %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}

	xih = xgs_eeprom_open(bus, 8, addr & 0x7f);
	if (!xih) {
		fprintf(stderr, "Error opening EEPROM %d:0x2.2%x %s\n", bus, addr & 0x7f, strerror(errno));
		rc = -1;
		goto exit;
	}
	rc = xgs_eeprom_read(xih, buf, 0, 256);
	if (rc < 0) {
		fprintf(stderr, "Error reading 256B EEPROM %d:0x%2.2x %s\n", bus, addr & 0x7f, strerror(errno));
		goto exit;
	}
	xph = xgs_plt_open_pointer(buf);
	if (!xph) {
		fprintf(stderr, "Error with VPD data in EEPROM %d:0x%2.2x %s\n", bus, addr & 0x7f, strerror(errno));
		rc = -1;
		goto exit;
	}
	rc = 0;
exit:
	if (xph)
		xgs_plt_close(xph);
	if (xih)
		xgs_eeprom_close(xih);
	if (buf)
		free(buf);
	if (rc)
		exit(EXIT_FAILURE);
	else
		exit(EXIT_SUCCESS);
}

int main(int argc, char *argv[])
{
	int rc;
	int bus = 0;
	int addr_width = 8;
	int addr;
	int count;
	uint8_t busaddr = 0;
	const char *filename = NULL;
	int page_size = 0x10;
	int length = 0;
	int w_opt = 0;
	int r_opt = 0;
	int test_opt = 0;
	int c;
	int longindex;
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "bus",          1, NULL, 'b' },
		{ "device",       1, NULL, 'd' },
		{ "address_size", 1, NULL, 'a' },
		{ "write",        1, NULL, 'w' },
		{ "page_size",    1, NULL, 'p' },
		{ "read",         1, NULL, 'r' },
		{ "length",       1, NULL, 'l' },
		{ "test",         1, NULL, 't' },
	};

	while ((c = getopt_long(argc, argv, "b:d:a:w:p:r:l:t:h", options, &longindex)) != -1) {
		switch (c) {
		case 'b':
			bus = strtol(optarg, NULL, 0);
			break;
		case 'd':
			busaddr = strtol(optarg, NULL, 0);
			break;
		case 'a':
			addr_width = strtol(optarg, NULL, 0);
			break;
		case 'p':
			page_size = strtol(optarg, NULL, 0);
			break;
		case 'l':
			length = strtol(optarg, NULL, 0);
			break;
		case 'r':
			filename = optarg;
			r_opt = 1;
			break;
		case 'w':
			filename = optarg;
			w_opt = 1;
			break;
		case 't':
			test_opt = 1;
			count = sscanf(optarg, "%i:%i", &bus, &addr);
			if (count != 2) {
				fprintf(stderr, "Test option -t must have bus:addr\n");
				exit(EXIT_FAILURE);
			}
			break;
		case 'h':
			usage(argv[0]);
			exit(EXIT_SUCCESS);
		default:
			usage(argv[0]);
			exit(EXIT_FAILURE);
		}
	}

	if (test_opt)
		test_vpd(bus, addr);

	if ((w_opt + r_opt) != 1) {
		fprintf(stderr, "You must use one of -w or -r options.\n");
		exit(EXIT_FAILURE);
	}

	if (w_opt) {
		rc = eeprom_write(bus, addr_width, busaddr, filename, page_size);
		if (rc < 0) {
			fprintf(stderr, "Error writing EEPROM %d 0x%2.2x from %s %s\n", bus, busaddr, filename, strerror(errno));
		exit(EXIT_FAILURE);
		}
	}
	if (r_opt) {
		rc = eeprom_read(bus, addr_width, busaddr, filename, length);
		if (rc < 0) {
			fprintf(stderr, "Error reading EEPROM %d 0x%2.2x to %s %s\n", bus, busaddr, filename, strerror(errno));
		exit(EXIT_FAILURE);
		}
	}

	exit(EXIT_SUCCESS);
}
