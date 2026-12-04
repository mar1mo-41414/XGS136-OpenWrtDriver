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

#include "xgs_mdio_cpld.h"
#include "xgs_mdio.h"
#include "xgs_platform.h"

struct xgs_mdio_cpld_handle {
	int bus;
	int addr;
	int clause;
	struct xgs_mdio_handle *xmh;
};

struct xgs_mdio_cpld_handle *xgs_mdio_cpld_open(int cpld_name)
{
	int serrno;
	int bus;
	int addr;
	int clause;
	struct xgs_mdio_cpld_handle *xmch = NULL;
	struct xgs_plt_handle *xph = NULL;
	const char *cpld;
	int count;
	char key[128];

	if (!isupper(cpld_name)) {
		errno = EINVAL;
		goto error_exit;
	}
	xmch = calloc(1, sizeof(struct xgs_mdio_cpld_handle));
	if (!xmch)
		goto error_exit;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph)
		goto error_exit;

	snprintf(key, sizeof(key), "cpld%c.location", cpld_name);
	cpld = xgs_plt_me_get(xph, key);
	if (!cpld)
		goto error_exit;
	clause = 22;
	count = sscanf(cpld, "mdio22:%i:%i", &bus, &addr);
	if (count != 2) {
		clause = 45;
		count = sscanf(cpld, "mdio45:%i:%i", &bus, &addr);
		if (count != 2) {
			errno = EINVAL;
			goto error_exit;
		}
	}
	xgs_plt_close(xph);
	xph = NULL;
	xmch->bus = bus;
	xmch->addr = addr;
	xmch->clause = clause;
	xmch->xmh = xgs_mdio_open(bus);
	if (!xmch->xmh)
		goto error_exit;
	goto exit;
error_exit:
	serrno = errno;
	if (xmch) {
		if (xmch->xmh)
			xgs_mdio_close(xmch->xmh);
		free(xmch);
		xmch = NULL;
	}
	if (xph)
		xgs_plt_close(xph);
	errno = serrno;
	return NULL;
exit:
	return xmch;
}

void xgs_mdio_cpld_close(struct xgs_mdio_cpld_handle *xmch)
{
	if (xmch) {
		if (xmch->xmh)
			xgs_mdio_close(xmch->xmh);
		free(xmch);
	}
}

int xgs_mdio_cpld_read(struct xgs_mdio_cpld_handle *xmch, uint8_t reg, uint16_t *data)
{
	int rc = 0;

	if (!xmch) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	if (xmch->clause == 22) {
		rc = xgs_mdio_read22(xmch->xmh, xmch->addr & 0xff, reg, data);
		if (rc < 0)
			goto exit;
	} else if (xmch->clause == 45) {
		rc = xgs_mdio_read45(xmch->xmh, xmch->addr & 0xff, 8, reg, data);
		if (rc < 0)
			goto exit;
	} else {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

int xgs_mdio_cpld_write(struct xgs_mdio_cpld_handle *xmch, uint8_t reg, uint16_t data)
{
	int rc = 0;

	if (!xmch) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	if (xmch->clause == 22) {
		rc = xgs_mdio_write22(xmch->xmh, xmch->addr & 0xff, reg, data);
		if (rc < 0)
			goto exit;
	} else if (xmch->clause == 45) {
		rc = xgs_mdio_write45(xmch->xmh, xmch->addr & 0xff, 8, reg, data);
		if (rc < 0)
			goto exit;
	} else {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}

	rc = 0;
exit:
	return rc;
}

int xgs_mdio_cpld_set_mode(struct xgs_mdio_cpld_handle *xmch, uint8_t mode)
{
	int rc = 0;

	if (!xmch) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	if (xmch->bus < 8)
		goto exit;
	rc = xgs_mdio_set_mode(xmch->xmh, mode);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}
