/*
 * Copyright 2019 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <ctype.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <errno.h>
#include <linux/types.h>

#include "xgs_cpld.h"
#include "xgs_spi_cpld.h"
#include "xgs_mdio_cpld.h"
#include "xgs_eeprom.h"

struct xgs_cpld_handle {
	struct xgs_spi_cpld_handle *xsch;
	struct xgs_mdio_cpld_handle *xmchA;
	struct xgs_mdio_cpld_handle *xmchB;
	struct xgs_eeprom_handle *xehC;
	struct xgs_eeprom_handle *xehD;
};

static struct xgs_eeprom_handle *i2c_cpld_open(int slot_name)
{
	int rc = 0;
	int bus;
	int addr;
	int count;
	struct xgs_eeprom_handle *xeh = NULL;
	struct xgs_plt_handle *xph = NULL;
	const char *i2c;
	char key[128];

	xph = xgs_plt_open(O_RDONLY);
	snprintf(key, sizeof(key), "cpld%c.location", slot_name);
	i2c = xgs_plt_me_get(xph, key);
	if (!i2c)
		goto exit;
	count = sscanf(i2c, "i2c4:%i:%i", &bus, &addr);
	if (count != 2)
		goto exit;
	xeh = xgs_eeprom_open(bus, 8, addr);
	if (!xeh)
		goto exit;
	rc = xgs_eeprom_smbus_read_i2c_select(xeh, xph, slot_name);
	if (rc < 0) {
		xgs_eeprom_close(xeh);
		xeh = NULL;
		goto exit;
	}
exit:
	if (xph)
		xgs_plt_close(xph);
	return xeh;
}

static int cpld_presence(int *present)
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;
	char slot_name[4] = { 'A', 'B', 'C', 'D' };
	int i;
	char key[128];
	const char *cpld;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	for (i = 0; i < 4; i++) {
		present[i] = 0;
		snprintf(key, sizeof(key), "cpld%c.location", slot_name[i]);
		cpld = xgs_plt_me_get(xph, key);
		if (cpld)
			present[i] = 1;
	}
exit:
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

void xgs_cpld_close(struct xgs_cpld_handle *xch)
{
	if (xch) {
		if (xch->xsch)
			xgs_spi_cpld_close(xch->xsch);
		if (xch->xmchA)
			xgs_mdio_cpld_close(xch->xmchA);
		if (xch->xmchB)
			xgs_mdio_cpld_close(xch->xmchB);
		if (xch->xehC)
			xgs_eeprom_close(xch->xehC);
		if (xch->xehD)
			xgs_eeprom_close(xch->xehD);
		free(xch);
	}
}

struct xgs_cpld_handle *xgs_cpld_open(void)
{
	int rc;
	struct xgs_cpld_handle *xch = NULL;
	int serrno;
	int present[4];

	rc = cpld_presence(present);
	if (rc < 0)
		goto error_exit;
	xch = calloc(1, sizeof(struct xgs_cpld_handle));
	if (!xch)
		goto error_exit;
	xch->xsch = xgs_spi_cpld_open();
	xch->xmchA = xgs_mdio_cpld_open('A');
	xch->xmchB = xgs_mdio_cpld_open('B');
	xch->xehC = i2c_cpld_open('C');
	xch->xehD = i2c_cpld_open('D');
	if (!xch->xsch ||
	    (present[0] && !xch->xmchA) ||
	    (present[1] && !xch->xmchB) ||
	    (present[2] && !xch->xehC) ||
	    (present[3] && !xch->xehD))
		goto error_exit;
	goto exit;
error_exit:
	serrno = errno;
	xgs_cpld_close(xch);
	xch = NULL;
	errno = serrno;
exit:
	return xch;
}

int xgs_cpld_read(struct xgs_cpld_handle *xch, int cpld_name, uint8_t reg, uint32_t *data)
{
	int rc = 0;
	uint16_t ldata;

	if (!xch) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	switch (cpld_name) {
	case 0:
		if (xch->xsch) {
			rc = xgs_spi_cpld_read(xch->xsch, reg, data);
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	case 'A':
		if (xch->xmchA) {
			rc = xgs_mdio_cpld_read(xch->xmchA, reg, &ldata);
			*data = ldata;
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	case 'B':
		if (xch->xmchB) {
			rc = xgs_mdio_cpld_read(xch->xmchB, reg, &ldata);
			*data = ldata;
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	case 'C':
		if (xch->xehC) {
			rc = xgs_eeprom_smbus_read4(xch->xehC, reg, data);
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	case 'D':
		if (xch->xehD) {
			rc = xgs_eeprom_smbus_read4(xch->xehD, reg, data);
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	default:
		rc = -1;
		errno = ENODEV;
		break;
	}
exit:
	return rc;
}

int xgs_cpld_write(struct xgs_cpld_handle *xch, int cpld_name, uint8_t reg, uint32_t data)
{
	int rc = 0;

	if (!xch) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	switch (cpld_name) {
	case 0:
		if (xch->xsch) {
			rc = xgs_spi_cpld_write(xch->xsch, reg, data);
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	case 'A':
		if (xch->xmchA) {
			rc = xgs_mdio_cpld_write(xch->xmchA, reg, data & 0xffff);
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	case 'B':
		if (xch->xmchB) {
			rc = xgs_mdio_cpld_write(xch->xmchB, reg, data & 0xffff);
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	case 'C':
		if (xch->xehC) {
			rc = xgs_eeprom_smbus_write4(xch->xehC, reg, data);
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	case 'D':
		if (xch->xehD) {
			rc = xgs_eeprom_smbus_write4(xch->xehD, reg, data);
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	default:
		rc = -1;
		errno = ENODEV;
		break;
	}
exit:
	return rc;
}

int xgs_cpld_set_mode(struct xgs_cpld_handle *xch, int cpld_name, uint8_t mode)
{
	int rc = 0;

	if (!xch) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	switch (cpld_name) {
	case 0:
		break;
	case 'A':
		if (xch->xmchA) {
			rc = xgs_mdio_cpld_set_mode(xch->xmchA, mode);
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	case 'B':
		if (xch->xmchB) {
			rc = xgs_mdio_cpld_set_mode(xch->xmchB, mode);
		} else {
			rc = -1;
			errno = ENODEV;
		}
		break;
	case 'C':
		break;
	case 'D':
		break;
	default:
		rc = -1;
		errno = ENODEV;
		break;
	}
exit:
	return rc;
}
