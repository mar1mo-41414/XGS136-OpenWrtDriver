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

#include "xgs_i2c.h"

void usage(const char *program)
{
	printf("Usage: %s -b bus -d device_addr register [value]\n"
	       "\n"
	       "  -b           Linux I2C bus to use. 0-15.\n"
	       "  -d           I2C device address without the R/W bit. 0x00-0x7f\n"
	       "  -r count:bus:addr:regstart:size Test read a ROM block\n"
	       "  -s count:bus:addr:reg:mask Test using a scratch register\n"
	       "  -h           Display this help information.\n"
	       , program);
}

int i2c_read(int bus, uint8_t busaddr, uint8_t reg, uint8_t *value)
{
	int rc = 0;
	struct xgs_i2c_handle *xih = NULL;

	xih = xgs_i2c_open(bus);
	if (!xih) {
		rc = -1;
		goto exit;
	}
	rc = xgs_i2c_read(xih, busaddr, reg, value);
	if (rc < 0)
		goto exit;

exit:
	if (xih)
		xgs_i2c_close(xih);
	return rc;
}

int i2c_write(int bus, uint8_t busaddr, uint8_t reg, uint8_t value)
{
	int rc = 0;
	struct xgs_i2c_handle *xih = NULL;

	xih = xgs_i2c_open(bus);
	if (!xih) {
		rc = -1;
		goto exit;
	}
	rc = xgs_i2c_write(xih, busaddr, reg, value);

exit:
	if (xih)
		xgs_i2c_close(xih);
	return rc;
}

void i2c_rom_test(int count, int bus, uint8_t addr, uint8_t regstart, int size)
{
	int rc = 0;
	struct xgs_i2c_handle *xih = NULL;

	xih = xgs_i2c_open(bus);
	if (!xih) {
		fprintf(stderr, "Error with xgs_i2c_open for bus %d %s\n", bus, strerror(errno));
		rc = -1;
		goto exit;
	}
	rc = xgs_i2c_prom_test(xih, count, addr, regstart, size);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_i2c_prom_test for bus %d addr 0x%2.2x start %d size %d %s\n", bus, addr, regstart, size, strerror(errno));
		rc = -1;
		goto exit;
	}

exit:
	if (xih)
		xgs_i2c_close(xih);
	if (rc < 0)
		exit(EXIT_FAILURE);
	else
		exit(EXIT_SUCCESS);
}

void i2c_scratch_test(int count, int bus, uint8_t addr, uint8_t reg, uint8_t mask)
{
	int rc = 0;
	struct xgs_i2c_handle *xih = NULL;

	xih = xgs_i2c_open(bus);
	if (!xih) {
		fprintf(stderr, "Error with xgs_i2c_open for bus %d %s\n", bus, strerror(errno));
		rc = -1;
		goto exit;
	}
	rc = xgs_i2c_scratch_test(xih, count, addr, reg, mask);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_i2c_scratch_test for bus %d addr 0x%2.2x start %d mask 0x%2.2x %s\n", bus, addr, reg, mask, strerror(errno));
		rc = -1;
		goto exit;
	}

exit:
	if (xih)
		xgs_i2c_close(xih);
	if (rc < 0)
		exit(EXIT_FAILURE);
	else
		exit(EXIT_SUCCESS);
}

int main(int argc, char *argv[])
{
	int rc;
	int count;
	int bus = 0;
	int addr;
	int regstart;
	int size;
	int mask;
	uint8_t busaddr = 0;
	uint8_t reg;
	uint8_t value;
	int read_opt = 0;
	int rom_opt = 0;
	int scratch_opt = 0;
	int c;
	int longindex;
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "bus",          1, NULL, 'b' },
		{ "device",       1, NULL, 'd' },
		{ "test-rom",     1, NULL, 'r' },
		{ "test-scratch", 1, NULL, 's' },
	};

	while ((c = getopt_long(argc, argv, "b:d:r:s:h", options, &longindex)) != -1) {
		switch (c) {
		case 'b':
			bus = strtol(optarg, NULL, 0);
			break;
		case 'd':
			busaddr = strtol(optarg, NULL, 0);
			break;
		case 'r':
			rom_opt = 1;
			rc = sscanf(optarg, "%i:%i:%i:%i:%i", &count, &bus, &addr, &regstart, &size);
			if (rc != 5) {
				fprintf(stderr, "test-rom requires count:bus:addr:regstart:size.\n");
				exit(EXIT_FAILURE);
			}
			break;
		case 's':
			scratch_opt = 1;
			rc = sscanf(optarg, "%i:%i:%i:%i:%i", &count, &bus, &addr, &regstart, &mask);
			if (rc != 5) {
				fprintf(stderr, "test-scratch requires count:bus:addr:reg:mask.\n");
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

	if (rom_opt)
		i2c_rom_test(count, bus, addr, regstart, size);

	if (scratch_opt)
		i2c_scratch_test(count, bus, addr, regstart, 0xff);

	if ((argc - optind) < 1 || (argc - optind) > 2) {
		fprintf(stderr, "You must specify a single register and may have an optional value to write.\n");
		exit(EXIT_FAILURE);
	}
	if ((argc - optind) == 1)
		read_opt = 1;
	reg = strtol(argv[optind], NULL, 0) & 0xff;
	if (!read_opt)
		value = strtoll(argv[optind + 1], NULL, 0) & 0xff;
	if (read_opt) {
		rc = i2c_read(bus, busaddr, reg, &value);
		if (rc < 0) {
			fprintf(stderr, "Error reading I2c register %d 0x%2.2x 0x%2.2x %s\n", bus, busaddr, reg, strerror(errno));
		exit(EXIT_FAILURE);
		}
		printf("0x%2.2x\n", value);
	} else {
		rc = i2c_write(bus, busaddr, reg, value);
		if (rc < 0) {
			fprintf(stderr, "Error writing I2C register %d 0x%2.2x 0x%2.2x with 0x%2.2x %s\n", bus, busaddr, reg, value, strerror(errno));
		exit(EXIT_FAILURE);
		}
	}

	exit(EXIT_SUCCESS);
}
