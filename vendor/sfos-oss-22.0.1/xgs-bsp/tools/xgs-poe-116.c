/*
 * Copyright Sophos 2022
 */

#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <stdint.h>
#include <errno.h>
#include <string.h>
#include <getopt.h>
#include "xgs_eeprom.h"

int mcu_bus = 4;
int mcu_addr = 0x40;
int mcu_poe = 0xf5;
int mcu_version = 0xf1;

void usage(const char *program)
{
	printf("Usage:\n"
	       "%s [options] [commands]\n"
	       "\n"
	       "Options:\n"
	       "  -e, --all                            display information\n"
	       "\nCommands:\n"
	       "  -a, --max-power=VALUE                set max power to AT or AF.\n\n"
	       "  -h, --help                           show this help message and exit\n",
	       program);
}

static int mcu_i2c_read(uint8_t reg, uint8_t *data)
{
	int rc = 0;
	struct xgs_eeprom_handle *xeh = NULL;

	*data = 0;
	xeh = xgs_eeprom_open(mcu_bus, 8, mcu_addr);
	if (!xeh) {
		mcu_bus -= 2;
		xeh = xgs_eeprom_open(mcu_bus, 8, mcu_addr);
		if (!xeh) {
			rc = -1;
			goto exit;
		}
	}
	rc = xgs_eeprom_smbus_read(xeh, reg, data);
	if (rc < 0) {
		rc = 0;
		goto exit;
	}
	rc = 0;
exit:
	if (xeh)
		xgs_eeprom_close(xeh);

	return rc;
}

static int mcu_i2c_write(uint8_t reg, uint8_t data)
{
	int rc = 0;
	struct xgs_eeprom_handle *xeh = NULL;

	xeh = xgs_eeprom_open(mcu_bus, 8, mcu_addr);
	if (!xeh) {
		mcu_bus -= 2;
		xeh = xgs_eeprom_open(mcu_bus, 8, mcu_addr);
		if (!xeh) {
			rc = -1;
			goto exit;
		}
	}
	rc = xgs_eeprom_smbus_write(xeh, reg, data);
	if (rc < 0) {
		rc = 0;
		goto exit;
	}
	rc = 0;
exit:
	if (xeh)
		xgs_eeprom_close(xeh);

	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	int a_opt = 0;
	int e_opt = 0;
	uint8_t power_mode = 0;
	uint8_t version = 0;
	int c;
	int longindex;
	struct option options[] = {
		{ "all",             0, NULL, 'e' },
		{ "max-power",       1, NULL, 'a' },
		{ "help",            0, NULL, 'h' }
	};

	while ((c = getopt_long(argc, argv, "a:eh", options, &longindex)) != -1) {
		switch (c) {
		case 'e':
			e_opt = 1;
			break;
		case 'a':
			if (!strcasecmp(optarg, "AT")) {
				power_mode = 1;
			} else if (!strcasecmp(optarg, "AF")) {
				power_mode = 0;
			} else {
				fprintf(stderr, "Value must be AT or AF\n");
				goto error_exit;
			}
			a_opt = 1;
			break;
		case 'h':
			usage(argv[0]);
			exit(EXIT_SUCCESS);
		default:
			usage(argv[0]);
			exit(EXIT_FAILURE);
		}
	}

	if (a_opt) {
		rc = mcu_i2c_write(mcu_poe, power_mode);
		if (rc < 0) {
			fprintf(stderr, "Error with mcu_i2c_write %s\n", strerror(errno));
			goto error_exit;
		}
	}
	if (e_opt) {
		rc = mcu_i2c_read(mcu_version, &version);
		if (rc < 0) {
			fprintf(stderr, "Error with mcu_i2c_read %s\n", strerror(errno));
			goto error_exit;
		}
		printf("MCU version 0x%2.2x\n", version);
		rc = mcu_i2c_read(mcu_poe, &power_mode);
		if (rc < 0) {
			fprintf(stderr, "Error with mcu_i2c_read %s\n", strerror(errno));
			goto error_exit;
		}
		if (!power_mode)
			printf("MCU PoE power setting AF\n");
		else if (power_mode == 1)
			printf("MCU PoE power setting AT\n");
		else
			printf("MCU PoE power setting Invalid\n");
	}
	goto exit;
error_exit:
	exit(EXIT_FAILURE);
exit:
	exit(EXIT_SUCCESS);
}
