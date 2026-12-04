/*
 * Copyright Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/file.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <gpiod.h>

#include "xgs_spled.h"
#include "xgs_platform_internal.h"

struct spled_data {
	int spled;
	int chip;
	int pin1;
	int pin2;
	struct xgs_plt_port port;
};

struct xgs_spled_handle {
	int phy_count;
	struct spled_data *spld;
};

static int spled_init(struct xgs_spled_handle *xsplh, struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int eth;
	char key[128];
	const char *me;
	const char *spled_line;

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.phy%d.pin.speed", me, phy);
	spled_line = xgs_plt_get(xph, key);
	if (!spled_line) {
		rc = 0;
		goto exit;
	}
	xsplh->spld[phy].spled = 1;
	rc = sscanf(spled_line, "gpio:%i:%i:%i", &xsplh->spld[phy].chip,
		    &xsplh->spld[phy].pin1, &xsplh->spld[phy].pin2);
	if (rc != 3) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.phy%d.eth", me, phy);
	rc = xgs_plt_get_int(xph, key, &eth);
	if (rc < 0)
		goto exit;
	snprintf(key, sizeof(key), "%s.eth%d.port", me, eth);
	rc = xgs_plt_get_port(xph, key, &xsplh->spld[phy].port);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

struct xgs_spled_handle *xgs_spled_open(void)
{
	int rc;
	int serrno;
	int p;
	struct xgs_spled_handle *xsplh = NULL;
	struct xgs_plt_handle *xph = NULL;

	xsplh = calloc(1, sizeof(struct xgs_spled_handle));
	if (!xsplh)
		goto error_exit;
	xph = xgs_plt_open(O_RDONLY);
	if (!xph)
		goto error_exit;
	xsplh->phy_count = xgs_plt_get_phy_count(xph);
	if (xsplh->phy_count < 0)
		goto error_exit;
	xsplh->spld = calloc(xsplh->phy_count, sizeof(struct spled_data));
	if (!xsplh->spld)
		goto error_exit;
	for (p = 0; p < xsplh->phy_count; p++) {
		rc = spled_init(xsplh, xph, p);
		if (rc < 0)
			goto error_exit;
	}
	xgs_plt_close(xph);
	goto exit;
error_exit:
	serrno = errno;
	if (xph)
		xgs_plt_close(xph);
	if (xsplh) {
		if (xsplh->spld)
			free(xsplh->spld);
		free(xsplh);
		xsplh = NULL;
	}
	errno = serrno;
exit:
	return xsplh;
}

void xgs_spled_close(struct xgs_spled_handle *xsplh)
{
	if (xsplh) {
		if (xsplh->spld)
			free(xsplh->spld);
		free(xsplh);
	}
}

int xgs_spled_speed_set(struct xgs_spled_handle *xsplh, int phy, int value)
{
	int rc = 0;
	struct gpiod_chip *chip = NULL;
	struct gpiod_line *line1 = NULL;
	struct gpiod_line *line2 = NULL;
	int defval1 = value & 1;
	int defval2 = (value >> 1) & 1;

	if (!xsplh) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (phy < 0 || phy >= xsplh->phy_count) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	chip = gpiod_chip_open_by_number(xsplh->spld[phy].chip);
	if (!chip) {
		rc = -1;
		goto exit;
	}
	line1 = gpiod_chip_get_line(chip, xsplh->spld[phy].pin1);
	if (!line1) {
		rc = -1;
		goto exit;
	}
	line2 = gpiod_chip_get_line(chip, xsplh->spld[phy].pin2);
	if (!line2) {
		rc = -1;
		goto exit;
	}
	rc = gpiod_line_request_output(line1, "xgs_speed", defval1);
	if (rc < 0)
		goto exit;
	rc = gpiod_line_request_output(line2, "xgs_speed", defval2);
	if (rc < 0)
		goto exit;
	rc = 0;

exit:
	if (line1)
		gpiod_line_release(line1);
	if (line2)
		gpiod_line_release(line2);
	if (chip)
		gpiod_chip_close(chip);

	return rc;
}

int xgs_spled_get_port(struct xgs_spled_handle *xsplh, int phy, struct xgs_plt_port *port)
{
	int rc = 0;

	if (!xsplh) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (phy < 0 || phy >= xsplh->phy_count) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	*port = xsplh->spld[phy].port;
exit:
	return rc;
}

int xgs_spled_use(struct xgs_spled_handle *xsplh, int phy)
{
	int rc = 0;

	if (!xsplh) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (phy < 0 || phy >= xsplh->phy_count) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xsplh->spld[phy].spled;
exit:
	return rc;
}
