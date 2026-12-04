/*
 * Copyright 2019 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <semaphore.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <errno.h>
#include <linux/types.h>
#include <linux/spi/spidev.h>

#include "xgs_platform.h"
#include "xgs_spi_cpld.h"

#define SPI_RESOURCE "/spi.cpld"

struct xgs_spi_cpld_handle {
	int fd;
	uint8_t mode;
	sem_t *sem_spi;
};

static struct xgs_spi_cpld_handle *xgs_spi_cpld_open_ll(int bus, int cs, uint8_t mode)
{
	char spi_dev[40];
	struct xgs_spi_cpld_handle *xsch = NULL;
	int serrno;

	snprintf(spi_dev, sizeof(spi_dev), "/dev/spidev%d.%d", bus, cs);
	xsch = calloc(1, sizeof(struct xgs_spi_cpld_handle));
	if (!xsch)
		goto error_exit;
	xsch->fd = open(spi_dev, O_RDWR);
	if (xsch->fd < 0)
		goto error_exit;
	xsch->mode = mode;
	xsch->sem_spi = sem_open(SPI_RESOURCE, O_CREAT | O_RDWR, S_IRWXU | S_IRWXG | S_IRWXO, 1);
	if (xsch->sem_spi == SEM_FAILED)
		goto error_exit;
	goto exit;

error_exit:
	serrno = errno;
	if (xsch) {
		if (xsch->fd > -1)
			close(xsch->fd);
		if (xsch->sem_spi && xsch->sem_spi != SEM_FAILED)
			sem_close(xsch->sem_spi);
		free(xsch);
		xsch = NULL;
		errno = serrno;
	}
exit:
	return xsch;
}

struct xgs_spi_cpld_handle *xgs_spi_cpld_open_wipi(struct xgs_plt_handle *pi_xph)
{
	int bus;
	int cs;
	uint8_t mode;
	int imode;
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
	count = sscanf(cpld, "spi:%i:%i:%i", &bus, &cs, &imode);
	if (count != 3) {
		errno = EINVAL;
		goto error_exit;
	}
	if (!pi_xph)
		xgs_plt_close(xph);
	mode = imode & 0xff;
	goto exit;
error_exit:
	serrno = errno;
	if (xph && !pi_xph)
		xgs_plt_close(xph);
	errno = serrno;
	return NULL;
exit:
	return xgs_spi_cpld_open_ll(bus, cs, mode);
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
		if (xsch->sem_spi && xsch->sem_spi != SEM_FAILED)
			sem_close(xsch->sem_spi);
		free(xsch);
	}
}

static int set_spi_operation(struct xgs_spi_cpld_handle *xsch)
{
	int rc = 0;
	uint32_t speed = 3000000;

	rc = ioctl(xsch->fd, SPI_IOC_WR_MODE, &xsch->mode);
	if (rc < 0)
		goto exit;

	rc = ioctl(xsch->fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed);
	if (rc < 0)
		goto exit;

exit:
	return rc;
}

int xgs_spi_cpld_read(struct xgs_spi_cpld_handle *xsch, uint8_t reg, uint32_t *data)
{
	int rc = 0;
	struct spi_ioc_transfer xfer[2];
	uint8_t rbuf[4];
	uint8_t wbuf;

	if (!xsch) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	memset(xfer, 0, sizeof(xfer));
	memset(rbuf, 0, sizeof(rbuf));

	rc = sem_wait(xsch->sem_spi);
	if (rc < 0)
		goto exit;

	rc = set_spi_operation(xsch);
	if (rc < 0)
		goto exit;

	wbuf = reg | 0x80;
	xfer[0].tx_buf = (unsigned long)&wbuf;
	xfer[0].len = 1;
	xfer[1].rx_buf = (unsigned long)rbuf;
	xfer[1].len = 4;
	rc = ioctl(xsch->fd, SPI_IOC_MESSAGE(2), xfer);
	if (rc < 0)
		goto exit;
	rc = 0;
	*data = 0;
	*data |= rbuf[3];
	*data |= rbuf[2] << 8;
	*data |= rbuf[1] << 16;
	*data |= rbuf[0] << 24;

exit:
	if (xsch)
		sem_post(xsch->sem_spi);

	return rc;
}

int xgs_spi_cpld_write(struct xgs_spi_cpld_handle *xsch, uint8_t reg, uint32_t data)
{
	int rc = 0;
	uint8_t buf[5];
	ssize_t count;

	if (!xsch) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = sem_wait(xsch->sem_spi);
	if (rc < 0)
		goto exit;

	rc = set_spi_operation(xsch);
	if (rc < 0)
		goto exit;

	buf[0] = reg & 0x7f;
	buf[4] = data & 0xff;
	buf[3] = (data >> 8) & 0xff;
	buf[2] = (data >> 16) & 0xff;
	buf[1] = (data >> 24) & 0xff;
	count = write(xsch->fd, buf, sizeof(buf));
	if (count != sizeof(buf)) {
		rc = -1;
		goto exit;
	}

exit:
	if (xsch)
		sem_post(xsch->sem_spi);

	return rc;
}

