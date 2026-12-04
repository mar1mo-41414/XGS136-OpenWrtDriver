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
	printf("Dump DIMM Temperatures (If Supported)\n"
			"Usage: %s -b bus -d device_addr\n"
			"\n"
			"-b           Linux I2C bus to use. 0-15.\n"
			"-d           DIMM Temperature Sensor I2C device address without the R/W bit.Typical addresses are in the 0x18 - 0x1d range\n"
			"-c           Number of DIMMs with sequential addresses, will dump all temperatures\n"
			"-h           Display this help information.\n"
			"Per Platform Usage\n"
			"If Running on the NPU:\n"
			"\tXGS DT1: NOT SUPPORTED\n"
			"\tXGS DT2: NOT SUPPORTED\n"
			"\tXGS 1US: xgs-dimm-temperature -b0 -d0x18 -c1\n"
			"\tXGS 1UL: xgs-dimm-temperature -b0 -d0x18 -c2\n"
			"\tXGS 2Ua: xgs-dimm-temperature -b0 -d0x18 -c3\n"
			"\tXGS 2Ub: xgs-dimm-temperature -b0 -d0x18 -c6\n"
			"If Running on the x86:\n"
			"\tXGS DT1: NOT SUPPORTED\n"
			"\tXGS DT2: NOT SUPPORTED\n"
			"\tXGS 1US: NOT SUPPORTED\n"
			"\tXGS 1UL: xgs-dimm-temperature -b0 -d0x18 -c2\n"
			"\tXGS 2Ua: NOT SUPPORTED (Use Ipmitool)\n"
			"\tXGS 2Ub: NOT SUPPORTED (Use Ipmitool)\n"
			, program);
}

struct dimm_temp {
	uint16_t raw_temp;
	float    temp_res;
	float    temp;
	uint16_t raw_data[8];
};

int dimm_temp_read(int bus, int addr_width, uint8_t busaddr, struct dimm_temp *result)
{
	int rc = 0;
	int i = 0;
	uint8_t *buf = NULL;
	struct xgs_eeprom_handle *xih = NULL;

	//default resolution set to 0.25C per bit, 10 bit resolution, bit 12 sign
	float    res   = 0.25;
	uint16_t mask  = 0x01ff;
	int      shift = 3;

	float   signed_temp;

	memset(result, 0, sizeof(struct dimm_temp));

	//max read size is two bytes
	buf = calloc(1, 2);
	if (!buf) {
		rc = -1;
		goto exit;
	}

	xih = xgs_eeprom_open(bus, addr_width, busaddr);
	if (!xih) {
		rc = -1;
		goto exit;
	}

    //read all raw registers
	//all DIMMs that support temperaure reads use the same address space
	for (i = 0; i < 8; i++) {
		rc = xgs_eeprom_smbus_read_word(xih, i, (uint16_t *)buf);
		if (rc < 0)
			goto exit;

		result->raw_data[i] = (buf[0] << 8) | buf[1];
	}

    //Read temperature resolution register
	rc = xgs_eeprom_smbus_read(xih, 8, buf);
	if (rc < 0)
		goto exit;

	if ((buf[0] & 0x3) == 0) {
		res   = 0.5;
		mask  = 0x1ff;
		shift = 3;
	}

	else if ((buf[0] & 0x3) == 1) {
		res   = 0.25;
		mask  = 0x3ff;
		shift = 2;
	}

	else if ((buf[0] & 0x3) == 2) {
		res   = 0.125;
		mask  = 0x7ff;
		shift = 1;
	}

	else if ((buf[0] & 0x3) == 3) {
		res   = 0.0625;
		mask  = 0x0fff;
		shift = 0;
	}

	result->temp_res = res;

	result->raw_temp = result->raw_data[5];

    //if bit 12 is 0, then positive
	if (((result->raw_temp >> 12) & 0x1) == 0)
		signed_temp = (float)((result->raw_temp >> shift) & mask) * res;
	else
		signed_temp = -(float)((result->raw_temp >> shift) & mask) * res;

	result->temp = signed_temp;

exit:
	if (xih)
		xgs_eeprom_close(xih);
	if (buf)
		free(buf);

	return rc;
}

int main(int argc, char *argv[])
{
	int rc = 0;
	int bus = -1;
	uint8_t busaddr = 0xff;
	int c;
	int longindex;
	int num_dimms = 1;
	int i;
	struct dimm_temp dtemp;

	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "bus",          1, NULL, 'b' },
		{ "device",       1, NULL, 'd' },
		{ "count",        1, NULL, 'd' },
	};
	while ((c = getopt_long(argc, argv, "b:d:c:h", options, &longindex)) != -1) {
		switch (c) {
		case 'b':
			bus = strtol(optarg, NULL, 0);
			break;
		case 'd':
			busaddr = strtol(optarg, NULL, 0);
			break;
		case 'c':
			num_dimms = strtol(optarg, NULL, 0);
			break;
		case 'h':
			usage(argv[0]);
			exit(EXIT_SUCCESS);
		default:
			usage(argv[0]);
			exit(EXIT_FAILURE);
		}
	}

	if (bus == -1 || busaddr == 0xff) {
		printf("Invalid Bus or Bus Address\n");
		exit(EXIT_FAILURE);
	}

	for (i = 0; i < num_dimms; i++) {
		rc = dimm_temp_read(bus, 8, busaddr + i, &dtemp);
		if (rc < 0) {
			fprintf(stderr, "Error with dimm_temp_read bus %d busaddr 0x%2.2x\n", bus, busaddr + i);
			exit(EXIT_FAILURE);
		}
		printf("DIMM Slot: %d, Temperature (C): %f, Raw Value: 0x%x, Resolution (C): %f\n", i, dtemp.temp, dtemp.raw_temp, dtemp.temp_res);
	}

	exit(EXIT_SUCCESS);
}
