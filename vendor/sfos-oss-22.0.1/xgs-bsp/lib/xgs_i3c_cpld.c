/*
 * Copyright 2025 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <errno.h>
#include <linux/types.h>

#include "xgs_platform.h"
#include "xgs_spi_cpld.h"

#define I3C_BUS "/dev/i3c-rdk"

struct xgs_spi_cpld_handle {
	int fd;
	uint8_t addr;
};

struct gr_i3c_ioctl {
	int type;
	uint64_t data;
	uint16_t len;
	uint8_t  addr;
	uint16_t offset;
	uint8_t  i2cni3c;
	uint8_t  rnw;
	uint8_t  ccc;
};

static int init_i3c_address(struct xgs_spi_cpld_handle *xsch)
{
	int rc = 0;
	struct gr_i3c_ioctl cmd;
	uint8_t work_buf[5];
	uint32_t magic = 0xc020071e;

	/* do the first init transaction */
	memset(&cmd, 0, sizeof(cmd));
	memset(&work_buf, 0, sizeof(work_buf));
	cmd.type = 2;
	cmd.data = (uint64_t)work_buf;
	cmd.len = 0;
	cmd.addr = 0x7e;
	cmd.rnw = 0;
	cmd.ccc = 0x6;
	rc = ioctl(xsch->fd, magic, &cmd);
	if (rc < 0)
		goto exit;

	/* do the second init transaction */
	memset(&cmd, 0, sizeof(cmd));
	memset(&work_buf, 0, sizeof(work_buf));
	work_buf[0] = 0x30;
	cmd.type = 2;
	cmd.data = (uint64_t)work_buf;
	cmd.len = 1;
	cmd.addr = xsch->addr - 1;
	cmd.rnw = 0;
	cmd.ccc = 0x87;
	rc = ioctl(xsch->fd, magic, &cmd);
	if (rc < 0)
		goto exit;

	rc = flock(xsch->fd, LOCK_EX);
	if (rc < 0)
		goto exit;
exit:
		flock(xsch->fd, LOCK_UN);
	return rc;
}

static struct xgs_spi_cpld_handle *xgs_i3c_cpld_open_ll(int bus_addr)
{
	int rc = 0;
	struct xgs_spi_cpld_handle *xsch = NULL;
	int serrno;

	xsch = calloc(1, sizeof(struct xgs_spi_cpld_handle));
	if (!xsch)
		goto error_exit;
	xsch->addr = bus_addr;
	xsch->fd = open(I3C_BUS, O_RDWR);
	if (xsch->fd < 0)
		goto error_exit;
	rc = init_i3c_address(xsch);
	if (rc < 0)
		goto error_exit;
	goto exit;

error_exit:
	serrno = errno;
	if (xsch) {
		if (xsch->fd > -1)
			close(xsch->fd);
		free(xsch);
		xsch = NULL;
		errno = serrno;
	}
exit:
	return xsch;
}

struct xgs_spi_cpld_handle *xgs_spi_cpld_open_wipi(struct xgs_plt_handle *pi_xph)
{
	int bus_addr;
	struct xgs_plt_handle *xph = NULL;
	const char *cpld;
	int count;
	int serrno;

	xph = pi_xph;
	if (!xph)
		xph = xgs_plt_open(O_RDONLY);
	if (!xph)
		goto error_exit;
	cpld = xgs_plt_me_get(xph, "cpld.location");
	if (!cpld) {
		errno = ENODEV;
		goto error_exit;
	}
	count = sscanf(cpld, "i3c:%i", &bus_addr);
	if (count != 1) {
		errno = EINVAL;
		goto error_exit;
	}
	if (!pi_xph)
		xgs_plt_close(xph);
	goto exit;
error_exit:
	serrno = errno;
	if (xph && !pi_xph)
		xgs_plt_close(xph);
	errno = serrno;
	return NULL;
exit:
	return xgs_i3c_cpld_open_ll(bus_addr);
}

struct xgs_spi_cpld_handle *xgs_spi_cpld_open(void)
{
	return xgs_spi_cpld_open_wipi(NULL);
}

void xgs_spi_cpld_close(struct xgs_spi_cpld_handle *xsch)
{
	if (xsch) {
		if (xsch->fd > -1)
			close(xsch->fd);
		free(xsch);
	}
}

int xgs_spi_cpld_read(struct xgs_spi_cpld_handle *xsch, uint8_t reg, uint32_t *data)
{
	int rc = 0;
	struct gr_i3c_ioctl cmd;
	uint8_t work_buf[5];
	uint32_t magic = 0xc020071e;

	if (!xsch) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	work_buf[0] = reg;
	memset(&cmd, 0, sizeof(cmd));
	cmd.data = (uint64_t)work_buf;
	cmd.len = 1;
	cmd.addr = xsch->addr;
	cmd.rnw = 0;
	rc = flock(xsch->fd, LOCK_EX);
	if (rc < 0)
		goto exit;
	/* write the 1 byte address */
	rc = ioctl(xsch->fd, magic, &cmd);
	if (rc < 0)
		goto exit;
	memset(&cmd, 0, sizeof(cmd));
	cmd.data = (uint64_t)work_buf;
	cmd.len = 5;
	cmd.addr = 0x18;
	cmd.rnw = 1;
	/* read the 1 byte register number and the 4 byte register data */
	rc = ioctl(xsch->fd, magic, &cmd);
	if (rc < 0)
		goto exit;
	if (work_buf[0] != reg) {
		rc = -1;
		goto exit;
	}
	/* might need to do swaps of the data */
	*data = work_buf[1];
	*data |= work_buf[2] << 8;
	*data |= work_buf[3] << 16;
	*data |= work_buf[4] << 24;
	rc = 0;

exit:
	if (xsch && xsch->fd >= 0)
		flock(xsch->fd, LOCK_UN);

	return rc;
}

int xgs_spi_cpld_write(struct xgs_spi_cpld_handle *xsch, uint8_t reg, uint32_t data)
{
	int rc = 0;
	struct gr_i3c_ioctl cmd;
	uint8_t work_buf[5];
	uint32_t magic = 0xc020071e;

	if (!xsch) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	work_buf[0] = reg;
	/* might need to do swaps of the data */
	work_buf[1] = data & 0xff;
	work_buf[2] = (data >> 8) & 0xff;
	work_buf[3] = (data >> 16) & 0xff;
	work_buf[4] = (data >> 24) & 0xff;

	memset(&cmd, 0, sizeof(cmd));
	cmd.data = (uint64_t)work_buf;
	cmd.len = 5;
	cmd.addr = xsch->addr;
	cmd.rnw = 0;
	rc = flock(xsch->fd, LOCK_EX);
	if (rc < 0)
		goto exit;
	/* write 1 byte address then 4 bytes data */
	rc = ioctl(xsch->fd, magic, &cmd);
	if (rc < 0)
		goto exit;

exit:
	if (xsch && xsch->fd >= 0)
		flock(xsch->fd, LOCK_UN);

	return rc;
}
