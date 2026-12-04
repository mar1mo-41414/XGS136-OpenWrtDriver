/*
 * Copyright Sophos 2023
 */

#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <stdint.h>
#include <fcntl.h>
#include <string.h>
#include <sys/io.h>
#include <errno.h>
#include <semaphore.h>

#include "xgs_platform.h"
#include "xgs_iop_ec.h"

#define IOP_RESOURCE "/xgs-iop-ec"

struct xgs_iop_handle {
	sem_t *sem_iop;
};

#define SMIMA0  (0xa04)
#define SMIMA1  (0xa05)
#define SMIMA2  (0xa06)
#define SMIMDL  (0xa07)
#define SMIMDH  (0xa08)
#define SMIMCTL (0xa09)
#define SMIMAD1 (0x00)
#define SMIMAD2 (0x01)

struct xgs_iop_handle *xgs_iop_open(void)
{
	int serrno;
	int rc;
	struct xgs_iop_handle *xih = NULL;

	xih = calloc(1, sizeof(struct xgs_iop_handle));
	if (!xih)
		goto error_exit;
	rc = ioperm(SMIMA0, 6, 1);
	if (rc < 0)
		goto error_exit;
	xih->sem_iop = sem_open(IOP_RESOURCE, O_CREAT | O_RDWR, S_IRWXU | S_IRWXG | S_IRWXO, 1);
	if (xih->sem_iop == SEM_FAILED)
		goto error_exit;
	goto exit;

error_exit:
	serrno = errno;
	if (xih) {
		free(xih);
		xih = NULL;
		errno = serrno;
	}
exit:
	return xih;
}

void xgs_iop_close(struct xgs_iop_handle *xih)
{
	ioperm(SMIMA0, 6, 0);
	if (xih->sem_iop && xih->sem_iop != SEM_FAILED)
		sem_close(xih->sem_iop);
	if (xih)
		free(xih);
}

static void _iop_ec_read(struct xgs_iop_handle *xih, uint8_t reg, uint8_t *data)
{
	outb(reg, SMIMA0);
	outb(SMIMAD1, SMIMA1);
	outb(SMIMAD2, SMIMA2);
	*data = inb(SMIMDL);
}

int xgs_iop_ec_read(struct xgs_iop_handle *xih, uint8_t reg, uint8_t *data)
{
	int rc = 0;

	rc = sem_wait(xih->sem_iop);
	if (rc < 0)
		goto exit;
	_iop_ec_read(xih, reg, data);
	sem_post(xih->sem_iop);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

static void _iop_ec_write(struct xgs_iop_handle *xih, uint8_t reg, uint8_t data)
{
	outb(reg, SMIMA0);
	outb(SMIMAD1, SMIMA1);
	outb(SMIMAD2, SMIMA2);
	outb(data, SMIMDL);
}

#define EC_SLEEP (10000)

int xgs_iop_ec_write(struct xgs_iop_handle *xih, uint8_t reg, uint8_t data)
{
	int rc = 0;

	rc = sem_wait(xih->sem_iop);
	if (rc < 0)
		goto exit;
	if (reg == 0xF2) {
		_iop_ec_write(xih, 0xF3, 0);
		xgs_usleep(EC_SLEEP);
	} else if (reg == 0xF3) {
		_iop_ec_write(xih, 0xF2, 0);
		xgs_usleep(EC_SLEEP);
	}
	_iop_ec_write(xih, reg, data);
	xgs_usleep(EC_SLEEP);
	sem_post(xih->sem_iop);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}
